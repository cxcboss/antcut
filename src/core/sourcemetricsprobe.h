#pragma once

#include <QByteArray>
#include <QCryptographicHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QList>
#include <QRegularExpression>
#include <QSet>
#include <QString>
#include <QtGlobal>
#include <array>
#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>

// Host-private, bounded first-generation source metric contract.
// This file does not open a source, run a process, publish a receipt, or
// establish file/decoder authenticity. The host must bind a real,
// independently verified SourceProfileProbe report/profile and worker
// receipt to its current job/source identity, then recheck before commit.
// Nothing here is directly a provider-facing projection.
namespace SourceMetricsProbe {
enum class Modality { Video, Audio };
inline constexpr qint64 jsonMax=9007199254740991LL;
inline constexpr qint64 maxSourceMs=7LL*24*60*60*1000;
inline constexpr qint64 maxWindowTotalMs=120000;
inline constexpr int maxRanges=8, maxFrames=128, gridW=32, gridH=18, gridPixels=gridW*gridH;
inline constexpr qint64 comparableGapMs=2000;

struct Guard {
    std::function<bool()> current;   // held source identity + current epoch; cheap check during each point
    std::function<bool()> cancelled;
};
struct Frame {
    qint64 pts=-1;                   // actual preserved source stream PTS, not target time
    int width=0, height=0;           // actual worker output grid dimensions
    QString colorRange;              // actual decoded grid code domain: full/limited/unknown
    QByteArray luma;                // decoded Y8 sample grid; no RGB/encoded frame guess
};
struct Range { qint64 start=0,end=0; };

inline bool alive(const Guard &g) {
    try {return g.current&&g.cancelled&&!g.cancelled()&&g.current()&&!g.cancelled();}
    catch(...) {return false;}
}
inline QString fingerprint(const QByteArray &b) {
    return QString::fromLatin1(QCryptographicHash::hash(b,QCryptographicHash::Sha256).toHex());
}
inline QString fingerprint(const QJsonObject &o){return fingerprint(QJsonDocument(o).toJson(QJsonDocument::Compact));}
inline bool isFingerprint(const QJsonValue &v) {
    static const QRegularExpression re(QStringLiteral("^[0-9a-f]{64}$"));
    return v.isString()&&re.match(v.toString()).hasMatch();
}
inline QJsonObject unavailable(const char *status){return {{"version",1},{"status",status}};}
inline bool integer(const QJsonValue &v,qint64 &n,qint64 lo,qint64 hi) {
    if(!v.isDouble())return false;
    const auto d=v.toDouble();
    if(!std::isfinite(d)||std::floor(d)!=d||d<double(lo)||d>double(hi))return false;
    n=v.toInteger();return n>=lo&&n<=hi;
}
inline bool multiply(qint64 a,qint64 b,qint64 &out) {
    if(a<0||b<0||(b&&a>std::numeric_limits<qint64>::max()/b))return false;
    out=a*b;return true;
}
// Exact in-range comparisons without a floating timestamp or a compiler-specific
// 128-bit integer (MSVC support matters). Overflow is unsupported, never rounded.
inline bool scaledPts(qint64 pts,qint64 numerator,qint64 &out) {
    qint64 x;
    return pts>=0&&pts<=jsonMax&&numerator>0&&multiply(pts,numerator,x)&&multiply(x,1000,out);
}
inline bool parseRanges(const QJsonArray &a,qint64 durationPts,qint64 numerator,qint64 denominator,
                        qint64 containerMicros,QList<Range> &out) {
    out.clear();
    qint64 durationScaled,total=0,previousEnd=-1;
    if(a.isEmpty()||a.size()>maxRanges||durationPts<=0||numerator<=0||denominator<=0||
       containerMicros<=0||!scaledPts(durationPts,numerator,durationScaled))return false;
    for(const auto &v:a) {
        const auto o=v.toObject();Range r;qint64 endScaled,endUs;
        if(!v.isObject()||o.size()!=2||!integer(o["startMs"],r.start,0,maxSourceMs)||
           !integer(o["endMs"],r.end,1,maxSourceMs)||r.start>=r.end||r.start<previousEnd||
           !multiply(r.end,denominator,endScaled)||endScaled>durationScaled||
           !multiply(r.end,1000,endUs)||endUs>containerMicros||
           r.end-r.start>maxWindowTotalMs-total){out.clear();return false;}
        total+=r.end-r.start;previousEnd=r.end;out.append(r);
    }
    return true;
}
inline QString modalityName(Modality m){return m==Modality::Video?QStringLiteral("video"):QStringLiteral("audio");}
inline QString methodName(Modality m){return m==Modality::Video?QStringLiteral("fixed_grid_y8_pts_v1"):QStringLiteral("existing_source_levels_v1");}

struct PlanFields {
    qint64 stream=-1,num=0,den=0,durationPts=0,containerUs=0;
    QList<Range> ranges;
};
inline bool planFields(const QJsonObject &p,Modality m,PlanFields &f) {
    if(p.size()!=17||p["version"]!=1||p["modality"]!=modalityName(m)||p["method"]!=methodName(m)||
       p["origin"]!="verified_zero_stream_pts"||!p["ranges"].isArray())return false;
    for(const auto *k:{"sourceSha256","profileFingerprint","streamDescriptorFingerprint","decoderFingerprint","samplingFingerprint"})
        if(!isFingerprint(p[k]))return false;
    if(!integer(p["streamIndex"],f.stream,0,1000000000)||!integer(p["timebaseNumerator"],f.num,1,1000000000)||
       !integer(p["timebaseDenominator"],f.den,1,1000000000)||
       !integer(p["streamDurationPts"],f.durationPts,1,jsonMax)||
       !integer(p["containerDurationMicros"],f.containerUs,1,jsonMax)||
       !parseRanges(p["ranges"].toArray(),f.durationPts,f.num,f.den,f.containerUs,f.ranges))return false;
    if(m==Modality::Video)return p["gridWidth"]==gridW&&p["gridHeight"]==gridH;
    return p["gridWidth"].isNull()&&p["gridHeight"].isNull();
}

// This conservative first pilot excludes ambiguous/multi-track selections,
// nonzero origins, attached pictures and unknown/conflicting durations. The
// absolute index may be nonzero (e.g., audio is the first input stream).
inline QJsonObject makePlan(Modality m,const QJsonObject &report,const QJsonObject &profile,
                            const QString &expectedSourceSha256,const QJsonArray &allowed) {
    if(!isFingerprint(expectedSourceSha256)||report["version"]!=1||report["status"]!="metadata_observed"||
       report["hostFreshnessObserved"]!=true||report["sourceSha256"]!=expectedSourceSha256||
       !isFingerprint(report["probeFingerprint"])||!report["streams"].isArray()||
       report["streams"].toArray().isEmpty()||report["streams"].toArray().size()>256||
       profile["version"]!=1||profile.size()!=17)return {};
    for(const auto *k:{"decoderFingerprint","samplingFingerprint","visualFingerprint","asrFingerprint",
                       "asrParamsFingerprint","diarizerFingerprint","resampleFingerprint","streamDescriptorFingerprint"})
        if(!isFingerprint(profile[k]))return {};
    qint64 origin,containerUs;
    if(!integer(report["formatOriginMicros"],origin,0,0)||
       !integer(report["formatDurationMicros"],containerUs,1,jsonMax)||
       report["durationProvenance"]!="ffprobe_container_reported")return {};
    const auto descriptor=fingerprint(QJsonObject{{"schema",1},{"probe",report["probeFingerprint"]},
        {"formatOriginMicros",report["formatOriginMicros"]},{"formatDurationMicros",report["formatDurationMicros"]},
        {"video",report["video"]},{"audio",report["audio"]}});
    if(profile["streamDescriptorFingerprint"]!=descriptor)return {};
    const auto k=modalityName(m);const auto choice=report[k].toObject();const auto row=choice["stream"].toObject();
    if(choice["status"]!="confirmed_selection_metadata"||row["type"]!=k||
       (choice["selectionKind"]!="absolute_index"&&choice["selectionKind"]!="demux_type_ordinal"))return {};
    int count=0,match=0;QSet<qint64> seen;
    for(const auto &x:report["streams"].toArray()) {
        if(!x.isObject())return {};
        const auto r=x.toObject();qint64 index;
        if(!integer(r["index"],index,0,1000000000)||seen.contains(index)||
           (r["type"]!="video"&&r["type"]!="audio"))return {};
        seen.insert(index);
        if(r["type"]==k){++count;if(r==row)++match;}
    }
    if(count!=1||match!=1||row["demuxTypeOrdinal"]!=0||
       (m==Modality::Video&&row["attachedPicture"]!=false))return {};
    const auto tb=row["timeBase"].toObject();qint64 index,n,d,pts,offset,ptsUs,len;
    if(!integer(row["index"],index,0,1000000000)||!integer(tb["numerator"],n,1,1000000000)||
       !integer(tb["denominator"],d,1,1000000000)||!integer(row["startPts"],pts,0,0)||
       !integer(row["startOffsetMs"],offset,0,0)||!integer(row["startPtsMicrosFloor"],ptsUs,0,0)||
       row["offsetProvenance"]!="stream_start_pts_minus_reported_format_origin_floor_ms"||
       (row["startTimeReportedMicros"].isDouble()&&row["startTimeReportedMicros"]!=0)||
       !integer(row["durationPts"],len,1,jsonMax)||row["durationStatus"]!="reported_pts"||
       profile[k+"Stream"]!=index||profile[k+"TimebaseNumerator"]!=n||
       profile[k+"TimebaseDenominator"]!=d||profile[k+"StartOffsetMs"]!=0)return {};
    if(m==Modality::Video) {
        qint64 w,h;if(!integer(row["width"],w,1,100000)||!integer(row["height"],h,1,100000))return {};
    }
    QJsonObject p{{"version",1},{"modality",k},{"method",methodName(m)},{"sourceSha256",expectedSourceSha256},
        {"profileFingerprint",fingerprint(profile)},{"streamDescriptorFingerprint",descriptor},
        {"decoderFingerprint",profile["decoderFingerprint"]},{"samplingFingerprint",profile["samplingFingerprint"]},
        {"streamIndex",index},{"timebaseNumerator",n},{"timebaseDenominator",d},{"streamDurationPts",len},
        {"containerDurationMicros",containerUs},{"origin","verified_zero_stream_pts"},{"ranges",allowed},
        {"gridWidth",m==Modality::Video?QJsonValue(gridW):QJsonValue(QJsonValue::Null)},
        {"gridHeight",m==Modality::Video?QJsonValue(gridH):QJsonValue(QJsonValue::Null)}};
    PlanFields f;return planFields(p,m,f)?p:QJsonObject{};
}

inline int pointRange(const PlanFields &p,qint64 scaled) {
    for(int i=0;i<p.ranges.size();++i) {
        qint64 a,b;
        if(!multiply(p.ranges[i].start,p.den,a)||!multiply(p.ranges[i].end,p.den,b))return -1;
        if(a<=scaled&&scaled<b)return i;
    }
    return -1;
}
inline bool colorDomain(const QString &s){return s=="full"||s=="limited"||s=="unknown";}
struct GridStats {
    std::array<int,256> bins{};
    double mean=0;
    int low=0,median=0,high=0,min=0,max=0;
};
inline GridStats gridStats(const QByteArray &y) {
    GridStats s;int total=0;
    for(const char x:y){const auto c=static_cast<unsigned char>(x);++s.bins[c];total+=c;}
    s.mean=double(total)/gridPixels;
    auto quantile=[&](int percent) {
        const int rank=std::max(1,(percent*gridPixels+99)/100);int running=0;
        for(int i=0;i<256;++i){running+=s.bins[i];if(running>=rank)return i;}return 255;
    };
    s.low=quantile(10);s.median=quantile(50);s.high=quantile(90);s.min=quantile(0);s.max=quantile(100);
    return s;
}
inline QJsonObject difference(const QByteArray &older,const QByteArray &newer,const GridStats &a,const GridStats &b) {
    double absolute=0,centered=0;int bins=0;const double shift=b.mean-a.mean;
    for(int i=0;i<gridPixels;++i){
        const int dx=int(static_cast<unsigned char>(newer.at(i)))-int(static_cast<unsigned char>(older.at(i)));
        absolute+=std::abs(dx);centered+=std::abs(dx-shift);
    }
    for(int i=0;i<256;++i)bins+=std::abs(b.bins[i]-a.bins[i]);
    return {{"meanAbsoluteYCodeDifference",absolute/gridPixels},{"meanYCodeShift",shift},
            {"meanCenteredYCodeDifference",centered/gridPixels},{"histogramHalfL1",double(bins)/(2*gridPixels)},
            {"sameSampledGrid",older==newer}};
}

// "decoded_points" is a producer assertion from the actual verified local
// decoder. It must not be filled from a model, requested timestamp or stub.
// No inference of motion, optical flow, scene-cut or full interval coverage.
inline QJsonObject videoPoints(const QJsonObject &plan,const QJsonObject &receipt,
                               const QList<Frame> &frames,const Guard &guard) {
    PlanFields f;if(!planFields(plan,Modality::Video,f))return unavailable("invalid_plan");
    if(!alive(guard))return unavailable("stale_or_cancelled");
    qint64 count;
    if(receipt.size()!=4||receipt["binding"]!=plan||receipt["status"]!="decoded_points"||
       receipt["ptsProvenance"]!="preserved_source_pts"||
       !integer(receipt["actualFrameCount"],count,0,maxFrames)||count!=frames.size())
        return unavailable("invalid_producer_receipt");
    if(frames.isEmpty())return unavailable("no_decoded_samples");
    QJsonArray samples;Frame previous;GridStats before;int priorRange=-1;qint64 priorScaled=-1;
    for(const auto &frame:frames) {
        if(!alive(guard))return unavailable("stale_or_cancelled");
        qint64 scaled;
        if(frame.width!=gridW||frame.height!=gridH||frame.luma.size()!=gridPixels||!colorDomain(frame.colorRange)||
           !scaledPts(frame.pts,f.num,scaled)||scaled<=priorScaled)
            return unavailable("invalid_or_nonmonotonic_decoded_point");
        const int range=pointRange(f,scaled);
        if(range<0)return unavailable("point_outside_authorized_ranges");
        const auto s=gridStats(frame.luma);
        QJsonValue normalized(QJsonValue::Null);QString normalization="unavailable";
        if(frame.colorRange=="full"){normalized=s.mean/255.;normalization="full_luma_code_range";}
        else if(frame.colorRange=="limited"&&s.min>=16&&s.max<=235){
            normalized=(s.mean-16.)/219.;normalization="limited_nominal_luma_code_range";
        }
        QJsonObject point{{"sourcePts",frame.pts},{"sourceTimeFloorMs",scaled/f.den},{"rangeIndex",range},
            {"gridFingerprint",fingerprint(frame.luma)},{"decodedGridColorRange",frame.colorRange},
            {"meanYCode",s.mean},{"p10YCode",s.low},{"p50YCode",s.median},{"p90YCode",s.high},
            {"contrastProxyYCodes",s.high-s.low},{"normalizedMeanYCode",normalized},{"normalization",normalization},
            {"comparablePrior",false},{"difference",QJsonValue(QJsonValue::Null)}};
        qint64 maxGap;
        if(priorRange==range&&priorScaled>=0&&previous.colorRange==frame.colorRange&&
           multiply(comparableGapMs,f.den,maxGap)&&scaled-priorScaled<=maxGap) {
            auto delta=difference(previous.luma,frame.luma,before,s);
            delta["previousSourcePts"]=previous.pts;delta["gapPts"]=frame.pts-previous.pts;
            point["comparablePrior"]=true;point["difference"]=delta;
        }
        samples.append(point);previous=frame;before=s;priorRange=range;priorScaled=scaled;
    }
    if(!alive(guard))return unavailable("stale_or_cancelled");
    return {{"version",1},{"status","sampled_points"},{"binding",plan},{"samples",samples},
        {"coverage","sample_points_only"},{"unknownBetweenSamples",true},
        {"metricDomain","decoded_luma_codes_not_perceived_brightness"},
        {"differenceDomain","sampled_grid_difference_not_optical_flow_or_confirmed_cut"}};
}

inline bool existingReceiptCurrent(const Guard &g,const std::function<bool()> &qualified) {
    try{return alive(g)&&qualified&&qualified()&&alive(g);}catch(...){return false;}
}
// Reuse actual AudioTiming::sourceEvidence raw "levels" only, whose exporter
// measures 16kHz mono PCM RMS/peak dBFS. The caller MUST verify the real
// current AudioTiming sourceEvidenceReceiptCurrent(...) and exact single
// audio stream/zero origin; no ASR, cache, PCM decode or loudness added here.
inline QJsonObject audioLevels(const QJsonObject &plan,const QJsonObject &receipt,
                               const QJsonObject &audio,const Guard &guard,
                               const std::function<bool()> &qualifiedExistingReceipt) {
    PlanFields f;if(!planFields(plan,Modality::Audio,f))return unavailable("invalid_plan");
    if(receipt.size()!=2||receipt["binding"]!=plan||receipt["status"]!="qualified_existing_audio_receipt")
        return unavailable("invalid_producer_receipt");
    if(!existingReceiptCurrent(guard,qualifiedExistingReceipt))return unavailable("stale_or_unqualified_audio_receipt");
    const auto status=audio["status"].toString();
    if((status!="transcribed"&&status!="no_clear_words"&&status!="silence")||!audio["levels"].isArray())
        return unavailable("audio_observation_unavailable");
    const auto levels=audio["levels"].toArray();
    if(levels.isEmpty()||levels.size()>maxFrames+maxRanges)return unavailable("audio_observation_incomplete");
    QJsonArray copied;qsizetype pos=0;
    for(const auto &r:f.ranges) {
        auto at=r.start;
        while(at<r.end) {
            if(!alive(guard))return unavailable("stale_or_cancelled");
            if(pos>=levels.size())return unavailable("audio_observation_incomplete");
            const auto v=levels.at(pos++);const auto o=v.toObject();qint64 start,end;
            if(!v.isObject()||o.size()!=4||!integer(o["startMs"],start,at,at)||
               !integer(o["endMs"],end,at+1,r.end)||end-at>1000||
               !o["rmsDbfs"].isDouble()||!o["peakDbfs"].isDouble())
                return unavailable("audio_observation_incomplete");
            const double rms=o["rmsDbfs"].toDouble(),peak=o["peakDbfs"].toDouble();
            if(!std::isfinite(rms)||!std::isfinite(peak)||rms< -120||rms>0||peak< -120||peak>0||rms>peak||
               (status=="silence"&&peak> -55))return unavailable("invalid_audio_metric");
            copied.append(QJsonObject{{"startMs",start},{"endMs",end},{"rmsDbfs",rms},{"peakDbfs",peak}});
            at=end;
        }
    }
    if(pos!=levels.size())return unavailable("audio_observation_outside_ranges");
    if(!existingReceiptCurrent(guard,qualifiedExistingReceipt))return unavailable("stale_or_unqualified_audio_receipt");
    return {{"version",1},{"status","qualified_existing_audio_levels"},{"binding",plan},{"levels",copied},
        {"existingSourceEvidenceStatus",status},{"metricDomain","decoded_16000hz_mono_pcm_dbfs"},
        {"notLufsOrPerceivedLoudness",true},{"tempoNotMeasured",true}};
}
} // namespace SourceMetricsProbe
