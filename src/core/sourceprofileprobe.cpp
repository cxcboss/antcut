#include "sourceprofileprobe.h"
#include <QCryptographicHash>
#include <QDateTime>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QProcess>
#include <QRegularExpression>
#include <QSet>
#include <QStringList>
#include <algorithm>
#include <cmath>
#include <limits>

namespace SourceProfileProbe {
namespace {
constexpr qint64 jsonMax = 9007199254740991LL;
constexpr qint64 maxTimeMs = 7LL * 24 * 60 * 60 * 1000;
constexpr qsizetype maxReportBytes = 512 * 1024;
constexpr qsizetype maxStreams = 256;

QJsonObject failure(const char *status) { return {{"version",1},{"status",status}}; }
bool fingerprint(const QString &text) {
    static const QRegularExpression re(QStringLiteral("^[0-9a-f]{64}$"));
    return re.match(text).hasMatch();
}
QString hash(const QJsonObject &value) {
    return QString::fromLatin1(QCryptographicHash::hash(
        QJsonDocument(value).toJson(QJsonDocument::Compact), QCryptographicHash::Sha256).toHex());
}
bool integer(const QJsonValue &value, qint64 &out, qint64 low, qint64 high) {
    if (!value.isDouble()) return false;
    const double n = value.toDouble();
    if (!std::isfinite(n) || std::floor(n) != n || n < double(low) || n > double(high)) return false;
    out = qint64(n); return true;
}
QJsonValue integerOrNull(const QJsonValue &v, qint64 lo = -jsonMax, qint64 hi = jsonMax) {
    qint64 n;
    return integer(v,n,lo,hi) ? QJsonValue(n) : QJsonValue(QJsonValue::Null);
}
QJsonValue token(const QJsonValue &v, int limit=64) {
    static const QRegularExpression allowed(QStringLiteral("^[A-Za-z0-9_.+,/-]+$"));
    if (!v.isString()) return QJsonValue(QJsonValue::Null);
    const auto s=v.toString();
    // An allowlist of enum-like tokens, not paths. FFmpeg codec/format names
    // use letters/digits/underscore/comma/dash and version may use +/dot.
    if (s.isEmpty() || s.size()>limit || s.contains('/') || !allowed.match(s).hasMatch())
        return QJsonValue(QJsonValue::Null);
    return s;
}
QJsonObject rational(const QJsonValue &value, bool allowZero=false) {
    if (!value.isString()) return {};
    static const QRegularExpression re(QStringLiteral("^([0-9]{1,10})/([0-9]{1,10})$"));
    const auto match=re.match(value.toString());
    if (!match.hasMatch()) return {};
    bool a=false,b=false;
    const auto n=match.captured(1).toLongLong(&a), d=match.captured(2).toLongLong(&b);
    if (!a||!b||n<0||(!allowZero&&n==0)||d<=0||n>1000000000||d>1000000000) return {};
    return {{"numerator",n},{"denominator",d}};
}
// FFprobe AV_TIME_BASE fields are printed as signed seconds with up to 6
// decimal places. Keep the reported microseconds, not floating-point guesses.
QJsonValue micros(const QJsonValue &value, bool nonnegative=false) {
    if (!value.isString()) return QJsonValue(QJsonValue::Null);
    static const QRegularExpression re(QStringLiteral("^(-?)([0-9]{1,12})(?:\\.([0-9]{1,6}))?$"));
    const auto m=re.match(value.toString());
    if (!m.hasMatch()) return QJsonValue(QJsonValue::Null);
    bool ok=false;
    const auto sec=m.captured(2).toLongLong(&ok);
    if (!ok || sec>jsonMax/1000000) return QJsonValue(QJsonValue::Null);
    const auto frac=m.captured(3).leftJustified(6,QLatin1Char('0')).toLongLong(&ok);
    if (!ok || (m.captured(1)=="-" && nonnegative)) return QJsonValue(QJsonValue::Null);
    qint64 result=sec*1000000+frac;
    if (result>jsonMax) return QJsonValue(QJsonValue::Null);
    return m.captured(1)=="-" ? -result : result;
}
qint64 floorDiv(qint64 x,qint64 d) {
    const auto q=x/d;
    return x%d<0 ? q-1 : q;
}
// Exact conservative floor. Overflow/unsupported enormous times are known
// unknown rather than approximating near millisecond boundaries.
QJsonValue ticksMicrosFloor(const QJsonValue &ticks, const QJsonObject &tb) {
    qint64 t,n,d;
    if (!integer(ticks,t,-jsonMax,jsonMax) || !integer(tb["numerator"],n,1,1000000000) ||
        !integer(tb["denominator"],d,1,1000000000)) return QJsonValue(QJsonValue::Null);
    const qint64 max=std::numeric_limits<qint64>::max();
    if (qAbs(t)>max/n/1000000) return QJsonValue(QJsonValue::Null);
    const auto us=floorDiv(t*n*1000000,d);
    return qAbs(us)<=jsonMax ? QJsonValue(us) : QJsonValue(QJsonValue::Null);
}
QJsonObject selected(const QJsonArray &tracks,const QString &kind,Selection choice) {
    QList<QJsonObject> available;
    for (const auto &v:tracks) {
        const auto row=v.toObject();
        if (row["type"]==kind) available.append(row);
    }
    if (choice.mode==SelectionMode::Omitted)
        return {{"status","omitted_by_scope"}};
    if (choice.mode==SelectionMode::NoStream)
        return {{"status",available.isEmpty()?"confirmed_absent":"selection_conflict"}};
    if (choice.mode==SelectionMode::Unconfirmed)
        return {{"status",available.isEmpty()?"inventory_no_stream":"selection_unconfirmed"}};
    if (choice.index<0) return {{"status","selection_conflict"}};
    for (const auto &r:available) {
        const auto field=choice.mode==SelectionMode::AbsoluteIndex?"index":"demuxTypeOrdinal";
        if (r[field].toInteger(-1)!=choice.index) continue;
        if (kind=="video" && r["attachedPicture"]!=false)
            return {{"status","selection_conflict"}};
        return {{"status","confirmed_selection_metadata"},{"stream",r},
                {"selectionKind",choice.mode==SelectionMode::AbsoluteIndex?"absolute_index":"demux_type_ordinal"}};
    }
    return {{"status","selection_conflict"}};
}
bool isCancelled(const Options &o) {
    try { return o.cancelled && o.cancelled(); } catch (...) { return true; }
}
bool current(const Options &o) {
    try { return !isCancelled(o)&&o.current&&o.current(); } catch (...) {return false;}
}

QString shaFile(const QString &program,const Options &options) {
    QFile f(program);
    const QFileInfo before(program);
    if (!before.isFile()||before.size()<=0||before.size()>256LL*1024*1024||!f.open(QIODevice::ReadOnly)) return {};
    QCryptographicHash h(QCryptographicHash::Sha256);
    while (!f.atEnd()) {
        if (isCancelled(options)) return {};
        const auto part=f.read(128*1024);
        if (part.isEmpty()) return {};
        h.addData(part);
    }
    const QFileInfo after(program);
    if (f.error()!=QFileDevice::NoError || before.size()!=after.size() ||
        before.lastModified()!=after.lastModified()) return {};
    return QString::fromLatin1(h.result().toHex());
}
} // namespace

QJsonObject inventory(const QByteArray &bytes, Selection video, Selection audio) {
    if (bytes.isEmpty()||bytes.size()>maxReportBytes) return failure("invalid_report");
    QJsonParseError err;
    const auto doc=QJsonDocument::fromJson(bytes,&err);
    if (err.error!=QJsonParseError::NoError||!doc.isObject()) return failure("invalid_report");
    const auto root=doc.object();
    if (!root["streams"].isArray()||root["streams"].toArray().size()>maxStreams||!root["format"].isObject())
        return failure("invalid_report");
    const auto format=root["format"].toObject();
    const auto origin=micros(format["start_time"]);
    const auto duration=micros(format["duration"],true);
    QList<QJsonObject> rows;
    QSet<qint64> seen;
    for (const auto &v:root["streams"].toArray()) {
        const auto row=v.toObject();
        qint64 index;
        if (!v.isObject()||!integer(row["index"],index,0,1000000000)||seen.contains(index)||
            !row["codec_type"].isString()) return failure("invalid_stream_inventory");
        seen.insert(index);
        if (row["codec_type"]!="video"&&row["codec_type"]!="audio") continue;
        const auto tb=rational(row["time_base"]);
        const auto start=integerOrNull(row["start_pts"]);
        const auto len=integerOrNull(row["duration_ts"],0);
        const auto startUs=ticksMicrosFloor(start,tb), lenUs=ticksMicrosFloor(len,tb);
        const auto reportedStart=micros(row["start_time"]);
        const auto reportedDuration=micros(row["duration"],true);
        const bool startConflict=startUs.isDouble()&&reportedStart.isDouble()&&
            qAbs(startUs.toInteger()-reportedStart.toInteger())>1;
        const bool durationConflict=lenUs.isDouble()&&reportedDuration.isDouble()&&
            qAbs(lenUs.toInteger()-reportedDuration.toInteger())>1;
        QJsonValue offset(QJsonValue::Null);
        if (!startConflict&&origin.isDouble()&&startUs.isDouble()) {
            // Compare stream timestamps to the reported demux presentation
            // origin. Negative offsets are valid. Never assume an origin of
            // zero for missing metadata.
            const auto x=floorDiv(startUs.toInteger()-origin.toInteger(),1000);
            if (qAbs(x)<=maxTimeMs) offset=x;
        }
        qint64 cover;
        const auto attached=integer(row["disposition"].toObject()["attached_pic"],cover,0,1)
                           ?QJsonValue(cover==1):QJsonValue(QJsonValue::Null);
        QJsonObject r{{"index",index},{"type",row["codec_type"]},{"codec",token(row["codec_name"])},
                      {"timeBase",tb.isEmpty()?QJsonValue(QJsonValue::Null):QJsonValue(tb)},
                      {"startPts",start},{"durationPts",len},
                      {"startTimeReportedMicros",reportedStart},{"durationReportedMicros",reportedDuration},
                      {"startPtsMicrosFloor",startUs},{"durationPtsMicrosFloor",lenUs},
                      {"startOffsetMs",offset},
                      {"offsetProvenance",offset.isDouble()?"stream_start_pts_minus_reported_format_origin_floor_ms":startConflict?"timestamp_conflict":"unknown"},
                      {"durationStatus",durationConflict?"timestamp_conflict":lenUs.isDouble()?"reported_pts":reportedDuration.isDouble()?"reported_decimal_only":"unknown"}};
        if (row["codec_type"]=="video") {
            const auto avg=rational(row["avg_frame_rate"],true), nominal=rational(row["r_frame_rate"],true);
            r["attachedPicture"]=attached;
            r["width"]=integerOrNull(row["width"],1,100000);
            r["height"]=integerOrNull(row["height"],1,100000);
            r["averageFrameRate"]=avg.isEmpty()?QJsonValue(QJsonValue::Null):QJsonValue(avg);
            r["nominalFrameRate"]=nominal.isEmpty()?QJsonValue(QJsonValue::Null):QJsonValue(nominal);
            // Disagreement is a hint, not proof of VFR/CFR. Only real frame
            // timestamps can establish varying frame intervals.
            r["frameRateMode"]="unknown_without_frame_pts";
            if (!avg.isEmpty()&&!nominal.isEmpty()) {
                const auto a=avg["numerator"].toInteger(),b=avg["denominator"].toInteger(),
                           c=nominal["numerator"].toInteger(),d=nominal["denominator"].toInteger();
                r["declaredRatesDiffer"] = a*d!=b*c;
            }
        } else {
            bool ok=false;
            const auto rate=row["sample_rate"].toString().toLongLong(&ok);
            r["sampleRate"]=ok&&rate>0&&rate<=1000000?QJsonValue(rate):QJsonValue(QJsonValue::Null);
            r["channels"]=integerOrNull(row["channels"],1,1024);
        }
        rows.append(r);
    }
    std::sort(rows.begin(),rows.end(),[](const auto &a,const auto &b){
        return a["index"].toInteger()<b["index"].toInteger();
    });
    QJsonArray tracks;
    int vOrdinal=0,aOrdinal=0;
    for (auto r:rows) {
        r["demuxTypeOrdinal"]=r["type"]=="video"?vOrdinal++:aOrdinal++;
        tracks.append(r);
    }
    return {{"version",1},{"status","metadata_observed"},
            {"formatName",token(format["format_name"],128)},
            {"formatOriginMicros",origin},{"formatDurationMicros",duration},
            {"durationProvenance",duration.isDouble()?"ffprobe_container_reported":"unknown"},
            {"probeVersion",token(root["program_version"].toObject()["version"],128)},
            {"streams",tracks},{"video",selected(tracks,"video",video)},{"audio",selected(tracks,"audio",audio)}};
}

QJsonObject select(const QJsonObject &report,Selection video,Selection audio) {
    if (report["version"]!=1||report["status"]!="metadata_observed"||
        !report["streams"].isArray()||report["streams"].toArray().size()>maxStreams)
        return failure("invalid_report");
    auto out=report;
    const auto tracks=report["streams"].toArray();
    out["video"]=selected(tracks,"video",video);
    out["audio"]=selected(tracks,"audio",audio);
    return out;
}

QJsonObject inspect(const QString &path,const Options &o,Selection video,Selection audio) {
    if (isCancelled(o)) return failure("cancelled");
    if (!current(o)) return failure("scope_or_source_changed");
    const QFileInfo file(path), program(o.ffprobe);
    if (!file.isAbsolute()||!file.isFile()||!file.isReadable()||!program.isAbsolute()||!program.isFile()||
        !program.isExecutable()||!fingerprint(o.ffprobeSha256)||!fingerprint(o.sourceSha256)||
        o.timeoutMs<1||o.timeoutMs>15000||o.maxOutputBytes<1||o.maxOutputBytes>maxReportBytes)
        return failure("invalid_or_unqualified_input");
    const QString binary=program.canonicalFilePath();
    if (binary.isEmpty()||shaFile(binary,o)!=o.ffprobeSha256)
        return failure(isCancelled(o)?"cancelled":"unqualified_probe");
    if (!current(o)) return failure("scope_or_source_changed");
    // No remote/nested playlist demuxers, no shell, no input from stdin.
    // Only ordinary self-contained audiovisual containers; unsupported
    // metadata is reported unknown rather than trying a more permissive path.
    const QStringList args{
        "-v","error","-protocol_whitelist","file,pipe",
        "-format_whitelist","mov,mp4,m4a,3gp,3g2,mj2,matroska,webm,mpegts,avi,flv,ogg,wav,mp3,aac,flac,aiff,caf",
        "-probesize","5242880","-analyzeduration","5000000","-show_streams","-show_format","-show_program_version",
        "-show_entries","stream=index,codec_type,codec_name,time_base,start_pts,start_time,duration_ts,duration,avg_frame_rate,r_frame_rate,width,height,sample_rate,channels:stream_disposition=attached_pic:format=format_name,start_time,duration:program_version=version",
        "-of","json","-i","file:"+file.absoluteFilePath()};
    QProcess child;
    child.setStandardErrorFile(QProcess::nullDevice()); // path/errors are private
    child.setReadChannel(QProcess::StandardOutput);
    QElapsedTimer clock; clock.start();
    child.start(binary,args,QIODevice::ReadOnly);
    QByteArray data;
    bool tooLarge=false;
    const auto drain=[&](){
        const auto room=o.maxOutputBytes-data.size();
        const auto chunk=child.read(room+1);
        if (chunk.size()>room||child.bytesAvailable()>room-chunk.size()) {tooLarge=true;return;}
        data+=chunk;
    };
    while (child.state()!=QProcess::NotRunning && clock.elapsed()<o.timeoutMs &&
           !isCancelled(o) && !tooLarge) {
        child.waitForReadyRead(int(qMax<qint64>(1,qMin<qint64>(50,o.timeoutMs-clock.elapsed()))));
        drain();
    }
    if (child.state()!=QProcess::NotRunning) {
        child.kill(); child.waitForFinished(2000);
        return failure(isCancelled(o)?"cancelled":tooLarge?"output_limit":"timeout");
    }
    if (isCancelled(o)) return failure("cancelled");
    drain();
    if (tooLarge) return failure("output_limit");
    if (child.error()==QProcess::FailedToStart||child.exitStatus()!=QProcess::NormalExit||child.exitCode()!=0)
        return failure("probe_failed");
    if (shaFile(binary,o)!=o.ffprobeSha256) return failure(isCancelled(o)?"cancelled":"unqualified_probe");
    if (!current(o)) return failure("scope_or_source_changed");
    auto out=inventory(data,video,audio);
    if (out["status"]!="metadata_observed") return out;
    // These fields are private provenance, not provider input.
    if (!out["probeVersion"].isString()) return failure("probe_version_unknown");
    out["sourceSha256"]=o.sourceSha256;
    out["probeFingerprint"]=hash({{"schema",1},{"binarySha256",o.ffprobeSha256},
                                   {"observedVersion",out["probeVersion"]}});
    out["hostFreshnessObserved"]=true;
    return out;
}

QJsonObject profile(const QJsonObject &report,const QString &source,const QJsonObject &modalities) {
    if (report["version"]!=1||report["status"]!="metadata_observed"||report["hostFreshnessObserved"]!=true||
        !fingerprint(source)||report["sourceSha256"]!=source||
        !fingerprint(report["probeFingerprint"].toString())||modalities.size()!=7) return {};
    QJsonObject p{{"version",1}};
    for (const auto *key:{"decoderFingerprint","samplingFingerprint","visualFingerprint","asrFingerprint",
                         "asrParamsFingerprint","diarizerFingerprint","resampleFingerprint"}) {
        if (!modalities[key].isString()||!fingerprint(modalities[key].toString())) return {};
        p[key]=modalities[key];
    }
    bool has=false;
    for (const auto &kind:{QString("video"),QString("audio")}) {
        const auto pick=report[kind].toObject();
        if (pick["status"]=="confirmed_absent"||pick["status"]=="omitted_by_scope") {
            if (pick["status"]=="confirmed_absent") for (const auto &entry:report["streams"].toArray())
                if (entry.toObject()["type"]==kind) return {};
            for (const auto &suffix:{"Stream","TimebaseNumerator","TimebaseDenominator","StartOffsetMs"})
                p[kind+suffix]=QJsonValue(QJsonValue::Null);
            continue;
        }
        if (pick["status"]!="confirmed_selection_metadata") return {};
        const auto r=pick["stream"].toObject(), tb=r["timeBase"].toObject();
        bool found=false;
        for (const auto &entry:report["streams"].toArray()) {
            if (entry.toObject()==r && r["type"]==kind) {if (found) return {}; found=true;}
        }
        qint64 index,n,d,offset;
        if (!found||!integer(r["index"],index,0,1000000000)||
            !integer(tb["numerator"],n,1,1000000000)||!integer(tb["denominator"],d,1,1000000000)||
            !integer(r["startOffsetMs"],offset,-maxTimeMs,maxTimeMs)||
            r["offsetProvenance"]!="stream_start_pts_minus_reported_format_origin_floor_ms"||
            (kind=="video"&&r["attachedPicture"]!=false)) return {};
        const auto startUs=ticksMicrosFloor(r["startPts"],tb);
        qint64 origin;
        if (!startUs.isDouble()||!integer(report["formatOriginMicros"],origin,-jsonMax,jsonMax)||
            floorDiv(startUs.toInteger()-origin,1000)!=offset||
            (r["startTimeReportedMicros"].isDouble()&&qAbs(startUs.toInteger()-r["startTimeReportedMicros"].toInteger())>1))
            return {};
        p[kind+"Stream"]=index; p[kind+"TimebaseNumerator"]=n; p[kind+"TimebaseDenominator"]=d;
        p[kind+"StartOffsetMs"]=offset; has=true;
    }
    if (!has) return {};
    // Includes selected metadata and omitted/absent distinctions, probe
    // identity and source clock origin; no path, filename, token or tags.
    p["streamDescriptorFingerprint"]=hash({{"schema",1},{"probe",report["probeFingerprint"]},
        {"formatOriginMicros",report["formatOriginMicros"]},{"formatDurationMicros",report["formatDurationMicros"]},
        {"video",report["video"]},{"audio",report["audio"]}});
    return p;
}
} // namespace SourceProfileProbe
