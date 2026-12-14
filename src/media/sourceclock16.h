#pragma once

#include "sourceaudiocache.h"
#include "core/sourceprofileprobe.h"
#include <QElapsedTimer>
#include <QJsonParseError>
#include <QMap>
#include <QProcess>
#include <QProcessEnvironment>
#include <QRegularExpression>
#include <QStringView>
#include <QTemporaryDir>
#include <QtEndian>
#include <optional>
#include <numeric>
#include <limits>
#include <utility>

// Private native PCM clock. FIRST narrow admission: one actual pcm_s16le,
// mono 16000Hz audio stream and one video in Matroska, zero origin, exact
// 1/1000 source PTS convertible to 1/16000 sample ticks, <=65s. No ASR,
// guessed coverage, timestamp repair, fallback stream, or provider output.
namespace SourceClock16 {
inline constexpr qint64 rate=16000,maxSamples=65*rate,chunkSamples=30*rate;
inline constexpr qsizetype maxRows=12000,maxPcmBytes=2*maxSamples,maxText=8*1024*1024;
using Current=std::function<bool()>;
inline bool live(const Current&f){try{return f&&f();}catch(...){return false;}}
inline QString configured(){
    const auto d=qEnvironmentVariable("ANTCUT_SOURCE_CLOCK16_RUNTIME_SHA256");
    return qEnvironmentVariableIntValue("ANTCUT_SOURCE_CLOCK16_ENABLE")==1&&SourceAudioCache::digestValid(d)?d:QString{};
}
inline bool canonicalFile(const QString&p){
    const QFileInfo f(p);
    return f.isAbsolute()&&f.isFile()&&!f.isSymLink()&&f.canonicalFilePath()==p;
}
struct Pins {
    QString manifest,identity,ffmpeg,probe;
    QMap<QString,QString> hashes,stamps;
    bool current(const Current&active)const{
        if(!live(active)||configured()!=identity||qEnvironmentVariable("ANTCUT_SOURCE_CLOCK16_RUNTIME_MANIFEST")!=manifest)return false;
        for(auto i=stamps.cbegin();i!=stamps.cend();++i)
            if(!canonicalFile(i.key())||SourceAudioCache::strongFileStamp(i.key())!=i.value())return false;
        return live(active);
    }
    bool verify(const Current&active)const{
        if(!current(active))return false;
        for(auto i=hashes.cbegin();i!=hashes.cend();++i)
            if(!live(active)||SourceAudioCache::fileDigest(i.key(),[&]{return !live(active);})!=i.value())return false;
        return current(active);
    }
};
inline std::optional<Pins> load(const QString&expected,const Current&active){
    Pins p;p.identity=expected;p.manifest=qEnvironmentVariable("ANTCUT_SOURCE_CLOCK16_RUNTIME_MANIFEST");
    if(!live(active)||expected.isEmpty()||configured()!=expected||!canonicalFile(p.manifest))return {};
    const auto stamp=SourceAudioCache::strongFileStamp(p.manifest);
    QFile f(p.manifest);
    if(stamp.isEmpty()||!f.open(QIODevice::ReadOnly)||f.size()<=0||f.size()>256*1024)return {};
    const auto bytes=f.read(256*1024+1);
    if(!f.atEnd()||f.error()!=QFileDevice::NoError||SourceAudioCache::hash(bytes)!=expected||
       SourceAudioCache::strongFileStamp(p.manifest)!=stamp)return {};
    QJsonParseError error;const auto json=QJsonDocument::fromJson(bytes,&error);const auto m=json.object();
    // Canonical trusted independent inventory. Does not assert runtime loader
    // completeness (W50's actual dyld observations are separate evidence).
    if(error.error!=QJsonParseError::NoError||!json.isObject()||json.toJson(QJsonDocument::Compact)!=bytes||
       m.size()!=7||m["version"]!=1||m["policy"]!="explicit_non_system_loader_inventory_v1"||
       !m["dependencies"].isObject()||m["dependencies"].toObject().isEmpty()||m["dependencies"].toObject().size()>256)return {};
    p.ffmpeg=m["ffmpeg"].toString();p.probe=m["ffprobe"].toString();
    if(p.ffmpeg==p.probe||p.ffmpeg==p.manifest||p.probe==p.manifest)return {};
    p.hashes[p.manifest]=expected;p.hashes[p.ffmpeg]=m["ffmpegSha256"].toString();p.hashes[p.probe]=m["ffprobeSha256"].toString();
    const auto deps=m["dependencies"].toObject();
    for(auto i=deps.constBegin();i!=deps.constEnd();++i){
        if(p.hashes.contains(i.key()))return {};
        p.hashes[i.key()]=i.value().toString();
    }
    for(auto i=p.hashes.cbegin();i!=p.hashes.cend();++i){
        if(!canonicalFile(i.key())||!SourceAudioCache::digestValid(i.value()))return {};
        const auto s=SourceAudioCache::strongFileStamp(i.key());
        if(s.isEmpty())return {};
        p.stamps[i.key()]=s;
    }
    if(p.stamps.value(p.manifest)!=stamp||!QFileInfo(p.ffmpeg).isExecutable()||!QFileInfo(p.probe).isExecutable()||!p.verify(active))return {};
    return p;
}
inline std::optional<qint64> exact(const QJsonValue&v,qint64 max=maxSamples){
    if(!v.isDouble())return {};
    const auto n=v.toInteger(-1);
    return n>=0&&n<=max&&double(n)==v.toDouble()?std::optional<qint64>{n}:std::nullopt;
}
inline std::optional<qint64> decimal(QStringView s,qint64 max=maxSamples){
    if(s.isEmpty()||s.size()>10||(s.size()>1&&s.front()=='0'))return {};
    qint64 n=0;
    for(const auto c:s){if(c<'0'||c>'9')return {};n=n*10+c.unicode()-'0';if(n>max)return {};}
    return n;
}
struct Profile {int index=-1;qint64 durationSamples=0;QString probeFingerprint;};
inline std::optional<Profile> profile(const QJsonObject&r,const QString&digest){
    if(r["version"]!=1||r["status"]!="metadata_observed"||r["hostFreshnessObserved"]!=true||
       r["sourceSha256"]!=digest||!SourceAudioCache::digestValid(digest)||
       !SourceAudioCache::digestValid(r["probeFingerprint"].toString())||r["formatName"]!="matroska,webm"||
       r["formatOriginMicros"]!=0||!r["streams"].isArray()||r["streams"].toArray().size()!=2)return {};
    const auto us=exact(r["formatDurationMicros"],65000000);
    if(!us||*us==0||(*us*rate)%1000000)return {};
    QJsonObject audio,video;
    for(auto v:r["streams"].toArray()){
        auto obj=v.toObject();
        if(obj["type"]=="audio"&&audio.isEmpty())audio=obj;
        else if(obj["type"]=="video"&&video.isEmpty())video=obj;
        else return {};
    }
    const auto idx=exact(audio["index"],1000000),vid=exact(video["index"],1000000);
    const auto selected=r["audio"].toObject(),selectedVideo=r["video"].toObject(),tb=audio["timeBase"].toObject();
    if(!idx||!vid||idx==vid||audio["startPts"]!=0||audio["startPtsMicrosFloor"]!=0||
       audio["startOffsetMs"]!=0||audio["offsetProvenance"]=="timestamp_conflict"||
       audio["durationStatus"]=="timestamp_conflict"||video["startPts"]!=0||video["attachedPicture"]!=false||
       audio["codec"]!="pcm_s16le"||audio["sampleRate"]!=rate||audio["channels"]!=1||
       tb["numerator"]!=1||tb["denominator"]!=1000||
       selected["status"]!="confirmed_selection_metadata"||selected["selectionKind"]!="absolute_index"||selected["stream"]!=audio||
       selectedVideo["status"]!="confirmed_selection_metadata"||selectedVideo["selectionKind"]!="absolute_index"||selectedVideo["stream"]!=video)return {};
    return Profile{int(*idx),*us*rate/1000000,r["probeFingerprint"].toString()};
}
struct Interval {qint64 start=0,end=0;bool operator==(const Interval&)const=default;};
inline bool append(QList<Interval>&rows,qint64 start,qint64 count,qint64 duration){
    if(start<0||count<=0||start>duration||count>duration-start||rows.size()>=maxRows||
       (!rows.isEmpty()&&start<rows.last().end))return false;
    rows.append({start,start+count});return true;
}
// Shared bounded ledger mechanics. A caller must independently admit its
// exact codec/stream/origin/time base; this pure object has no authority.
struct LedgerSpec {
    int index=-1;
    qint64 durationSamples=0,rate=16000,numerator=1,denominator=1000,maxPts=65000;
    bool mov=false;
    qint64 maxSamples()const{return rate==16000||rate==48000?65*rate:0;}
    bool valid()const{
        return index>=0&&(rate==16000||rate==48000)&&durationSamples>0&&durationSamples<=maxSamples()&&
            numerator>0&&numerator<=1000000&&denominator>0&&denominator<=1000000000&&maxPts>0&&maxPts<=1000000000&&
            (mov?(numerator==1&&denominator==rate):(rate!=16000||(numerator==1&&denominator==1000&&maxPts==65000)));
    }
};
inline LedgerSpec ledger(const Profile&p){return {p.index,p.durationSamples,16000,1,1000,65000};}
inline std::optional<qint64> exactSampleTick(qint64 pts,const LedgerSpec&p){
    if(!p.valid()||pts<0||pts>p.maxPts)return {};
    // Cancel denominator factors before checked multiplication. No rounded
    // rescale, no timestamp repair, and no implicit zeroing.
    qint64 den=p.denominator,n=p.numerator,r=p.rate,t=pts;
    for(auto *factor:{&t,&n,&r}){const auto g=std::gcd(*factor,den);*factor/=g;den/=g;}
    if(den!=1)return {};
    const auto limit=p.maxSamples();
    if(t&&n>limit/t)return {};
    const auto tn=t*n;
    if(tn&&r>limit/tn)return {};
    return tn*r;
}
inline bool appendExact(QList<Interval>&rows,qint64 pts,qint64 count,const LedgerSpec&p){
    const auto t=exactSampleTick(pts,p);
    return t&&append(rows,*t,count,p.durationSamples);
}
inline std::optional<QList<Interval>> sourceRowsFor(const QByteArray&bytes,const LedgerSpec&p){
    if(!p.valid()||bytes.isEmpty()||bytes.size()>maxText)return {};
    QJsonParseError e;const auto j=QJsonDocument::fromJson(bytes,&e);const auto obj=j.object();
    if(e.error!=QJsonParseError::NoError||!j.isObject()||obj.size()!=1||!obj["frames"].isArray())return {};
    QList<Interval> rows;
    for(auto v:obj["frames"].toArray()){
        const auto f=v.toObject();
        const auto pts=exact(f["pts"],p.maxPts),n=exact(f["nb_samples"],p.maxSamples());
        if(!v.isObject()||f["media_type"]!="audio"||f["stream_index"]!=p.index||f["sample_fmt"]!="s16"||f["channels"]!=1||
           (f.contains("sample_rate")&&f["sample_rate"]!=p.rate&&f["sample_rate"]!=QString::number(p.rate))||
           !pts||!n||(f.contains("best_effort_timestamp")&&f["best_effort_timestamp"]!=f["pts"])||
           !appendExact(rows,*pts,*n,p))return {};
    }
    return rows.isEmpty()?std::nullopt:std::optional<QList<Interval>>{rows};
}
inline std::optional<QList<Interval>> filterRowsFor(const QByteArray&bytes,const LedgerSpec&p){
    if(!p.valid()||bytes.isEmpty()||bytes.size()>maxText)return {};
    QList<Interval> rows;
    const auto value=[](const QString&line,const QString&key)->QString{
        const QRegularExpression r(QStringLiteral("\\b")+key+QStringLiteral(":([^ ]+)"));
        const auto m=r.match(line);return m.hasMatch()?m.captured(1):QString{};
    };
    for(const auto&b:bytes.split('\n')){
        if(!b.contains("ashowinfo")||!b.contains(" n:"))continue;
        const auto line=QString::fromUtf8(b).trimmed();
        const auto i=decimal(value(line,"n"),maxRows),pts=decimal(value(line,"pts"),p.maxSamples()),n=decimal(value(line,"nb_samples"),p.maxSamples());
        if(!i||*i!=rows.size()||!pts||!n||value(line,"fmt")!="s16"||value(line,"rate")!=QString::number(p.rate)||value(line,"chlayout")!="mono"||
           !append(rows,*pts,*n,p.durationSamples))return {};
    }
    return rows.isEmpty()?std::nullopt:std::optional<QList<Interval>>{rows};
}
inline std::optional<QList<Interval>> sourceRows(const QByteArray&bytes,const Profile&p){return sourceRowsFor(bytes,ledger(p));}
inline std::optional<QList<Interval>> filterRows(const QByteArray&bytes,const Profile&p){return filterRowsFor(bytes,ledger(p));}
// Reconcile independent source frames, same-process filter timestamps and
// packet hashes against each raw PCM byte. Unknown gaps are not samples.
inline QJsonObject reconcileFor(const LedgerSpec&p,const QByteArray&source,const QByteArray&filter,
                              const QByteArray&packets,const QByteArray&pcm){
    if(!p.valid()||pcm.isEmpty()||pcm.size()>2*p.maxSamples()||
       packets.isEmpty()||packets.size()>maxText)return {};
    const auto pre=sourceRowsFor(source,p),post=filterRowsFor(filter,p);
    if(!pre||!post||*pre!=*post)return {};
    bool tb=false,algorithm=false;qsizetype offset=0,index=0;
    QJsonArray spans,packetsOut;
    struct Acc {qint64 count=0,squares=0,peak=0;QList<Interval> spans;};
    QList<Acc> chunks;
    for(qint64 a=0;a<p.durationSamples;a+=30*p.rate)chunks.append(Acc{});
    for(const auto &raw:packets.split('\n')){
        const auto l=QString::fromLatin1(raw).trimmed();if(l.isEmpty())continue;
        if(l.startsWith('#')){
            if(l.startsWith("#tb")){if(tb||l!=QString("#tb 0: 1/%1").arg(p.rate))return {};tb=true;}
            if(l.startsWith("#hash")){if(algorithm||l!="#hash: SHA256")return {};algorithm=true;}
            continue;
        }
        const auto c=l.split(',');
        if(!tb||!algorithm||c.size()!=6||index>=pre->size())return {};
        QList<qint64> n;
        for(int k=0;k<5;++k){const auto x=decimal(c.at(k).trimmed(),k==4?2*p.maxSamples():p.maxSamples());if(!x)return {};n.append(*x);}
        const auto span=pre->at(index++);
        const auto h=c.at(5).trimmed().toLower();
        if(n[0]!=0||n[1]!=n[2]||n[2]!=span.start||n[3]!=span.end-span.start||n[4]!=2*n[3]||
           offset>pcm.size()-n[4]||!SourceAudioCache::digestValid(h)||
           SourceAudioCache::hash(pcm.mid(offset,n[4]))!=h)return {};
        packetsOut.append(QJsonObject{{"startSample",span.start},{"endSampleExclusive",span.end},{"sha256",h}});
        if(!spans.isEmpty()&&spans.last().toObject()["endSampleExclusive"]==span.start){
            const auto a=spans.last().toObject();spans.replace(spans.size()-1,QJsonObject{{"startSample",a["startSample"]},{"endSampleExclusive",span.end}});
        }else spans.append(QJsonObject{{"startSample",span.start},{"endSampleExclusive",span.end}});
        for(qint64 at=span.start;at<span.end;){
            auto &acc=chunks[int(at/(30*p.rate))];const auto end=qMin(span.end,(at/(30*p.rate)+1)*(30*p.rate));
            if(!acc.spans.isEmpty()&&acc.spans.last().end==at)acc.spans.last().end=end;
            else acc.spans.append({at,end});
            for(qint64 s=at;s<end;++s){
                const auto v=qint64(qFromLittleEndian<qint16>(pcm.constData()+offset));
                acc.count++;acc.squares+=v*v;acc.peak=qMax(acc.peak,qAbs(v));offset+=2;
            }
            at=end;
        }
    }
    if(index!=pre->size()||offset!=pcm.size())return {};
    QJsonArray outChunks;
    for(qsizetype i=0;i<chunks.size();++i){
        const qint64 a=qint64(i)*(30*p.rate),b=qMin(p.durationSamples,a+30*p.rate);const auto &acc=chunks.at(i);
        QJsonArray intervals;for(const auto&v:acc.spans)intervals.append(QJsonObject{{"startSample",v.start},{"endSampleExclusive",v.end}});
        outChunks.append(QJsonObject{{"startSample",a},{"endSampleExclusive",b},{"decodedSamples",acc.count},
            {"status",acc.count==b-a?"decoded_interval_complete":"partial_or_unknown"},
            {"intervals",intervals},{"exactSumSquares",acc.count?QJsonValue(acc.squares):QJsonValue(QJsonValue::Null)},
            {"absolutePeak",acc.count?QJsonValue(acc.peak):QJsonValue(QJsonValue::Null)}});
    }
    // Private immutable digest/clock facts only, no raw audio bytes/path.
    return {{"version",p.rate==16000&&!p.mov?1:2},{"kind",p.mov?"native_mov_pcm_clock":p.rate==16000?"native_matroska_pcm16_clock":"native_matroska_pcm48_clock"},{"sampleRate",p.rate},{"sourceTimeBase",QJsonObject{{"numerator",p.numerator},{"denominator",p.denominator}}},
            {"streamIndex",p.index},{"durationSamplesReported",p.durationSamples},{"decodedSamples",qint64(pcm.size()/2)},
            {"sampleSpans",spans},{"chunks",outChunks},{"packets",packetsOut},{"sourceFramesSha256",SourceAudioCache::hash(source)},
            {"framehashSha256",SourceAudioCache::hash(packets)},{"decodedPcmSha256",SourceAudioCache::hash(pcm)},
            {"coverageBasis","observed_pcm_intervals_only"},{"speechTiming","not_observed"}};
}
inline QJsonObject reconcile(const Profile&p,const QByteArray&source,const QByteArray&filter,
                              const QByteArray&packets,const QByteArray&pcm){
    return reconcileFor(ledger(p),source,filter,packets,pcm);
}
namespace Detail {
inline QProcessEnvironment environment(const QString&scratch,const Pins&p){
    QProcessEnvironment env;
    for(const auto*k:{"HOME","USERPROFILE","LOCALAPPDATA","APPDATA","TMP","TEMP","TMPDIR"})env.insert(k,scratch);
    env.insert("LC_ALL","C");env.insert("LANG","C");
    env.insert("PATH",QFileInfo(p.ffmpeg).absolutePath()+QString(QDir::listSeparator())+QFileInfo(p.probe).absolutePath());
#ifdef Q_OS_WIN
    const auto root=qEnvironmentVariable("SystemRoot");
    if(!QFileInfo(root).isAbsolute())return {};
    env.insert("SystemRoot",root);
#endif
    return env;
}
// Check buffer membership before copying and cap each individual read.
// Qt may buffer OS pipe data internally; this is a bound on our retained
// byte arrays and on individual pull size, NOT an absolute process RSS cap.
inline bool boundedRead(QIODevice&channel,QByteArray&retained,qsizetype cap){
    if(cap<0||retained.size()>cap)return false;
    for(;;){
        const qint64 available=channel.bytesAvailable(),room=cap-retained.size();
        if(available<0||available>room)return false;
        if(available==0)return true;
        const auto n=qMin<qint64>(available,64*1024);
        const auto part=channel.read(n);
        if(part.isEmpty()||part.size()>n||part.size()>room)return false;
        retained+=part;
    }
}
inline bool boundedDrain(QProcess&child,QByteArray&out,QByteArray&err,qsizetype outputCap,qsizetype errorCap=maxText){
    child.setReadChannel(QProcess::StandardOutput);
    if(!boundedRead(child,out,outputCap))return false;
    child.setReadChannel(QProcess::StandardError);
    if(!boundedRead(child,err,errorCap))return false;
    child.setReadChannel(QProcess::StandardOutput);
    return true;
}
inline bool run(const QString&program,const QStringList&args,const QString&dir,const Pins&p,const Current&current,
                QElapsedTimer&deadline,qsizetype outputCap,QByteArray&out,QByteArray&err,const QString&ledger={}){
    if(!p.verify(current)||deadline.elapsed()>=90000)return false;
    QProcess child;const auto env=environment(dir,p);if(env.isEmpty())return false;
    child.setWorkingDirectory(dir);child.setProcessEnvironment(env);child.setStandardInputFile(QProcess::nullDevice());
    child.start(program,args,QIODevice::ReadOnly);
    QElapsedTimer step;step.start();bool good=true;
    const auto drain=[&]{
        const QFileInfo packet(ledger);
        return boundedDrain(child,out,err,outputCap)&&
            (ledger.isEmpty()||!packet.exists()||(!packet.isSymLink()&&packet.isFile()&&packet.size()<=maxText));
    };
    while(child.state()!=QProcess::NotRunning){
        if(!live(current)||!p.current(current)||deadline.elapsed()>=90000||step.elapsed()>=40000||!drain()){good=false;break;}
        child.waitForReadyRead(30);
    }
    if(child.state()!=QProcess::NotRunning){child.kill();child.waitForFinished(2000);return false;}
    return good&&drain()&&child.error()!=QProcess::FailedToStart&&child.exitStatus()==QProcess::NormalExit&&child.exitCode()==0&&
        p.verify(current)&&deadline.elapsed()<90000;
}
}
class Result {
    QJsonObject evidence_;
    std::optional<Pins> pins_;
    QString staged_,stamp_;
    Result(QJsonObject e,Pins p,QString staged,QString stamp):evidence_(std::move(e)),pins_(std::move(p)),staged_(std::move(staged)),stamp_(std::move(stamp)){}
    friend Result observe(const QString&,const QString&,const QJsonObject&,const QString&,const QString&,const QString&,qint64,const Current&);
public:
    Result()=default;
    const QJsonObject &evidence()const{return evidence_;}
    bool current(const Current&active)const{
        return !evidence_.isEmpty()&&pins_&&!stamp_.isEmpty()&&!QFileInfo(staged_).isSymLink()&&
            SourceAudioCache::strongFileStamp(staged_)==stamp_&&pins_->current(active);
    }
    bool verify(const Current&active)const{
        return current(active)&&SourceAudioCache::fileDigest(staged_,[&]{return !current(active);})==evidence_.value("sourceSha256").toString()&&
            pins_->verify(active)&&current(active);
    }
};
inline Result observe(const QString&staged,const QString&digest,const QJsonObject&selectedReport,
                      const QString&actualProbe,const QString&actualProbeSha,const QString&expectedRuntime,qint64 authorizedMs,const Current&current){
    const auto scope=profile(selectedReport,digest);
    if(!scope||authorizedMs<=0||authorizedMs>65000||scope->durationSamples!=authorizedMs*16||!live(current)||!QFileInfo(staged).isAbsolute()||!QFileInfo(staged).isFile()||QFileInfo(staged).isSymLink())return {};
    const auto stamp=SourceAudioCache::strongFileStamp(staged);
    const auto still=[&]{return live(current)&&!stamp.isEmpty()&&SourceAudioCache::strongFileStamp(staged)==stamp;};
    if(!still()||SourceAudioCache::fileDigest(staged,[&]{return !still();})!=digest)return {};
    auto pins=load(expectedRuntime,still);if(!pins||pins->probe!=actualProbe||pins->hashes.value(pins->probe)!=actualProbeSha)return {};
    // Existing SourceProfileProbe observation comes from the current host,
    // not the provider. Bind its binary/version, then independently repeat
    // metadata inspection below in the constrained private process environment.
    const auto probeIdentity=SourceAudioCache::hash(QJsonObject{{"schema",1},{"binarySha256",actualProbeSha},
        {"observedVersion",selectedReport["probeVersion"]}});
    if(probeIdentity!=scope->probeFingerprint||!pins->verify(still))return {};
    QTemporaryDir temp(QDir::temp().filePath("antcut-clock16-XXXXXX"));
    if(!temp.isValid())return {};
    const auto path="file:"+QFileInfo(staged).absoluteFilePath(),ledger=temp.filePath("packets.framehash");
    const QStringList local{"-hide_banner","-protocol_whitelist","file,pipe","-format_whitelist","matroska,webm"};
    QElapsedTimer deadline;deadline.start();QByteArray inventoryBytes,inventoryErr,source,probeErr,pcm,filter;
    const auto inventoryArgs=local+QStringList{"-v","error","-probesize","5242880","-analyzeduration","5000000",
        "-show_streams","-show_format","-show_program_version",
        "-show_entries","stream=index,codec_type,codec_name,time_base,start_pts,start_time,duration_ts,duration,avg_frame_rate,r_frame_rate,width,height,sample_rate,channels,sample_fmt:stream_disposition=attached_pic:format=format_name,start_time,duration:program_version=version",
        "-of","json","-i",path};
    if(!Detail::run(pins->probe,inventoryArgs,temp.path(),*pins,still,deadline,512*1024,inventoryBytes,inventoryErr))return {};
    using SM=SourceProfileProbe::SelectionMode;
    const auto vid=selectedReport["video"].toObject()["stream"].toObject()["index"].toInt(-1);
    QJsonParseError inventoryError;const auto rawInventory=QJsonDocument::fromJson(inventoryBytes,&inventoryError);
    if(inventoryError.error!=QJsonParseError::NoError||!rawInventory.isObject()||
       !rawInventory.object().value("streams").isArray()||rawInventory.object().value("streams").toArray().size()!=2)return {};
    bool exactRawAudio=false,exactRawVideo=false;
    for(auto item:rawInventory.object().value("streams").toArray()){
        const auto row=item.toObject();
        if(row.value("index")==scope->index&&row.value("codec_type")=="audio"&&row.value("sample_fmt")=="s16")exactRawAudio=true;
        if(row.value("index")==vid&&row.value("codec_type")=="video")exactRawVideo=true;
    }
    if(!exactRawAudio||!exactRawVideo)return {};
    const auto independent=SourceProfileProbe::inventory(inventoryBytes,{SM::AbsoluteIndex,vid},{SM::AbsoluteIndex,scope->index});
    auto expectedInventory=selectedReport;
    for(auto key:{"sourceSha256","hostFreshnessObserved","probeFingerprint"})expectedInventory.remove(key);
    if(independent!=expectedInventory)return {};
    const auto probeArgs=local+QStringList{"-v","error","-select_streams",QString::number(scope->index),"-show_frames","-show_entries",
        "frame=media_type,stream_index,pts,best_effort_timestamp,nb_samples,sample_fmt,channels,sample_rate","-of","json","-i",path};
    if(!Detail::run(pins->probe,probeArgs,temp.path(),*pins,still,deadline,maxText,source,probeErr)||!sourceRows(source,*scope))return {};
    const auto decodeArgs=local+QStringList{"-loglevel","info","-nostdin","-copyts","-n","-i",path,"-map",QString("0:%1").arg(scope->index),
        "-af","asettb=1/16000,ashowinfo","-c:a","pcm_s16le","-enc_time_base:a","1/16000","-threads","1","-f","tee",
        "[f=s16le:onfail=abort]pipe:1|[f=framehash:onfail=abort]packets.framehash"};
    if(!Detail::run(pins->ffmpeg,decodeArgs,temp.path(),*pins,still,deadline,maxPcmBytes,pcm,filter,ledger))return {};
    QFile hashFile(ledger);
    if(QFileInfo(ledger).isSymLink()||!hashFile.open(QIODevice::ReadOnly)||hashFile.size()>maxText)return {};
    const auto packet=hashFile.read(maxText+1);if(!hashFile.atEnd()||hashFile.error()!=QFileDevice::NoError)return {};
    const auto ev=reconcile(*scope,source,filter,packet,pcm);
    // No raw PCM file was created; byte array never leaves the worker.
    if(ev.isEmpty()||!still()||SourceAudioCache::fileDigest(staged,[&]{return !still();})!=digest||!pins->verify(still))return {};
    auto out=ev;
    out["sourceSha256"]=digest;out["probeFingerprint"]=scope->probeFingerprint;
    out["independentInventorySha256"]=SourceAudioCache::hash(inventoryBytes);
    out["runtimeManifestSha256"]=pins->identity;out["ffmpegSha256"]=pins->hashes.value(pins->ffmpeg);
    out["ffprobeSha256"]=pins->hashes.value(pins->probe);out["runtimeProof"]="declared_pins_bytes_verified_loader_not_attested";
    return Result(out,std::move(*pins),staged,stamp);
}
} // namespace SourceClock16
