#pragma once
#include <QJsonArray>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSet>
#include <QMap>
#include <QString>
#include <QStringList>
#include <algorithm>
#include <cmath>
#include <limits>

namespace MultimodalEvidence {
// Pure, host-side read catalogue. All inputs must originate from an already
// bound source read. This is not authorization or a pixel/text authenticity proof.
inline constexpr int version = 1;
inline constexpr int maxFrames = 512, maxSpeech = 2048, maxTextRows = 16,
    maxLinks = 8192, maxRangeCount = 128, maxEditable = 2048;
inline constexpr qint64 maxTime = 7LL*24*60*60*1000;
struct Range { qint64 a,b; };
inline bool number(const QJsonValue &v,qint64 &out,qint64 limit=maxTime) {
    if(!v.isDouble())return false;
    const double d=v.toDouble();
    if(!std::isfinite(d)||d<0||d>double(limit)||std::floor(d)!=d)return false;
    out=qint64(d);return true;
}
inline bool span(const QJsonObject &o,Range &r,QString a="startMs",QString b="endMs") {
    return number(o[a],r.a)&&number(o[b],r.b)&&r.a<r.b;
}
inline bool contains(const QList<Range>&rs,Range r) {
    for(const auto &x:rs)if(r.a>=x.a&&r.b<=x.b)return true;
    return false;
}
inline bool intersects(Range a,Range b){return a.a<b.b&&b.a<a.b;}
inline bool txt(const QJsonValue&v,int max) {
    return v.isString()&&v.toString().size()<=max&&!v.toString().trimmed().isEmpty();
}
// No punctuation stripping, fuzzy matching, or number normalization.
inline QString exactKey(QString s){return s.simplified().toCaseFolded();}
inline bool opaque(const QJsonValue&v){
    static const QRegularExpression re("^[A-Za-z0-9_-]{1,128}$");
    return v.isString()&&re.match(v.toString()).hasMatch();
}
inline bool frameDigest(const QJsonValue&v){
    static const QRegularExpression shape("^[0-9a-f]{64}$");
    return v.isString()&&shape.match(v.toString()).hasMatch();
}
inline bool privateLiteral(const QJsonValue&v,const QStringList&markers){
    if(v.isString()){for(const auto&m:markers)if(m.size()>=8&&v.toString().contains(m))return true;}
    if(v.isArray()){for(const auto&x:v.toArray())if(privateLiteral(x,markers))return true;}
    if(v.isObject()){const auto o=v.toObject();for(auto it=o.begin();it!=o.end();++it)if(privateLiteral(it.value(),markers))return true;}
    return false;
}
inline QJsonObject timestampProjection(const QJsonObject&identity){
    const auto t=identity["timestamp"].toObject();
    if(t["status"]!="exact")return {{"status","unavailable"}};
    const auto signedInt=[](const QJsonValue&v){const auto d=v.toDouble();return v.isDouble()&&
        std::isfinite(d)&&std::abs(d)<=9007199254740991.0&&std::floor(d)==d;};
    qint64 num,den;
    if(!signedInt(t["pts"])||!number(t["timeBaseNumerator"],num,1000000000)||num<1||
       !number(t["timeBaseDenominator"],den,1000000000)||den<1||
       (!t["epoch"].isUndefined()&&!signedInt(t["epoch"])))return {{"status","unavailable"}};
    QJsonObject out{{"status","exact"},{"pts",t["pts"]},{"timeBaseNumerator",num},{"timeBaseDenominator",den}};
    if(!t["epoch"].isUndefined())out["epoch"]=t["epoch"];
    return out;
}
inline bool boxValid(const QJsonValue&v) {
    if(v.isNull())return true;
    if(!v.isArray()||v.toArray().size()!=4)return false;
    qint64 n[4]; const auto a=v.toArray();
    for(int i=0;i<4;++i)if(!number(a[i],n[i],1000))return false;
    return n[2]>0&&n[3]>0&&n[0]+n[2]<=1000&&n[1]+n[3]<=1000;
}
inline QJsonObject failure(){return {{"version",version},{"status","unavailable"},{"recommendationsOnly",true}};}

// sourceOrdinal is a host-assigned opaque integer scoped to one planning
// request. Do not pass stored identifiers, file names, hashes, or provider IDs.
// editable rows are optional host-only prior projections, not media observations:
// {sourceStartMs,sourceEndMs,timelineStartMs,timelineEndMs,text,clipOrdinal}.
// They describe a clip mapping already computed by the caller for one source.
// No existing subtitle row is removed, rewritten or suppressed here.
inline QJsonObject build(const QJsonObject&analysis,const QJsonArray&allowedRanges,int sourceOrdinal,
                         const QJsonArray&editable={}) {
    if(sourceOrdinal<0||allowedRanges.isEmpty()||allowedRanges.size()>maxRangeCount||
       (!analysis.value("segments").isUndefined()&&!analysis.value("segments").isArray())||
       editable.size()>maxEditable)return failure();
    QList<Range> ranges;
    for(const auto &v:allowedRanges) {
        Range r;if(!v.isObject()||!span(v.toObject(),r))return failure();
        if(!ranges.isEmpty()&&r.a<ranges.last().b)return failure();
        if(!ranges.isEmpty()&&r.a==ranges.last().b)ranges.last().b=r.b;
        else ranges.append(r);
    }
    const auto segments=analysis.value("segments").toArray();
    const auto audio=analysis.value("audio").toObject();
    if(segments.size()>maxFrames||(!segments.isEmpty()&&analysis.value("visualEvidenceVersion")!=version)||
       (!audio.value("speech").isUndefined()&&!audio.value("speech").isArray())||
       audio.value("speech").toArray().size()>maxSpeech)return failure();
    const QSet<QString> roles{"caption","title","sign","other","unknown"};
    QJsonArray frames,speech,links,edits,samplePoints;
    struct Observation { qint64 sample; int frame,text; QString key,role,digest; bool uncertain; };
    QList<Observation> observations;
    QSet<QString> ids; QSet<qint64> samples; qint64 previousSample=-1;
    QStringList privateMarkers{analysis["path"].toString(),analysis["fileName"].toString(),analysis["contentId"].toString()};
    for(const auto &v:segments) {
        if(!v.isObject())return failure();
        const auto s=v.toObject(),o=s.value("visualObservation").toObject();
        Range window;qint64 at;
        if(!span(s,window)||!contains(ranges,window)||!number(s["sampleMs"],at)||
           at<window.a||at>=window.b||!opaque(o["frameId"])||
           ids.contains(o["frameId"].toString())||samples.contains(at)||at<=previousSample||
           !o["scene"].isString()||o["scene"].toString().size()>400||!txt(s["visualProvider"],128)||
           !o["events"].isArray()||!o["visibleText"].isArray())return failure();
        ids.insert(o["frameId"].toString());samples.insert(at);previousSample=at;
        const auto events=o["events"].toArray(),texts=o["visibleText"].toArray();
        if(events.size()>12||texts.size()>maxTextRows)return failure();
        if(o.size()!=4)return failure();
        const auto identity=s["visualSampleIdentity"].toObject();
        const auto digest=identity["jpegSha256"];
        if(!s["visualSampleIdentity"].isUndefined()&&(!s["visualSampleIdentity"].isObject()||!frameDigest(digest)))return failure();
        if(frameDigest(digest))privateMarkers.append(digest.toString());
        privateMarkers.append(o["frameId"].toString());
        QJsonArray eventRows,visible;
        const int frame=frames.size();
        for(const auto &event:events){if(!txt(event,160))return failure();eventRows.append(event.toString());}
        for(const auto &t:texts){
            if(!t.isObject())return failure();
            const auto row=t.toObject();
            if(row.size()!=4||!txt(row["text"],256)||!row["role"].isString()||!roles.contains(row["role"].toString())||
               !row["uncertain"].isBool()||!boxValid(row["box"]))return failure();
            const int ti=visible.size();
            visible.append(QJsonObject{{"id",ti},{"text",row["text"]},{"role",row["role"]},
                {"box",row["box"]},{"uncertain",row["uncertain"]}});
            observations.append({at,frame,ti,exactKey(row["text"].toString()),row["role"].toString(),digest.toString(),row["uncertain"].toBool()||o["scene"].toString().trimmed().isEmpty()});
        }
        frames.append(QJsonObject{{"id",frame},{"sampleMs",at},{"scene",o["scene"]},{"events",eventRows},
            {"visibleText",visible},{"origin","provider_frame_observation"},{"coverage","sample_point_only"},
            {"timestamp",timestampProjection(identity)}});
        samplePoints.append(at);
    }
    int totalReferences=0;
    for(const auto &v:audio["speech"].toArray()) {
        if(!v.isObject())return failure();
        const auto s=v.toObject();Range r;
        if(!span(s,r)||!contains(ranges,r)||!txt(s["text"],2000)||
           s["origin"]!="local_asr"||(!s["uncertain"].isUndefined()&&!s["uncertain"].isBool()))return failure();
        // Old ASR records omit uncertain when no uncertainty was recorded.
        // Missing confidence still cannot establish that the text is factual.
        const bool uncertain=s["uncertain"].toBool()||s["soundLabel"].toBool()||s["verificationStatus"]=="needs_review";
        const int sid=speech.size();
        speech.append(QJsonObject{{"id",sid},{"startMs",r.a},{"endMs",r.b},{"text",s["text"]},
            {"origin","local_asr"},{"uncertain",uncertain},{"status","estimate_not_verified"}});
        QJsonArray exact,review;
        QSet<int> distinct; QSet<QString> digests; QMap<QString,qint64> latestByDigest;
        bool conflictingCaption=false,nearbyPair=false;
        const auto spokenKey=exactKey(s["text"].toString());
        for(const auto &o:observations) {
            if(o.sample<r.a||o.sample>=r.b)continue;
            const bool same=o.key==spokenKey;
            if(++totalReferences>maxLinks)return failure();
            if(o.role=="caption"&&same&&!o.uncertain&&!uncertain){
                distinct.insert(o.frame);
                if(!o.digest.isEmpty()){
                    for(auto it=latestByDigest.cbegin();it!=latestByDigest.cend();++it)
                        if(it.key()!=o.digest&&it.value()<o.sample&&o.sample-it.value()<=1500)nearbyPair=true;
                    latestByDigest[o.digest]=o.sample;digests.insert(o.digest);
                }
                exact.append(QJsonObject{{"frame",o.frame},{"text",o.text},{"decodedImageIdentityAvailable",!o.digest.isEmpty()}});
            }else{
                if(o.role=="caption"&&(!same||o.uncertain))conflictingCaption=true;
                review.append(QJsonObject{{"frame",o.frame},{"text",o.text},
                    {"relation",o.role!="caption"?"other_text":same?"uncertain_match":"caption_text_differs"}});
            }
        }
        // A conflict in sampled captions is conservative: it prevents promotion
        // even if two other samples matched. Never infer continuous duration.
        if(!exact.isEmpty()||!review.isEmpty()) {
            if(links.size()>=maxLinks)return failure();
            const bool candidate=distinct.size()>=2&&digests.size()>=2&&nearbyPair&&!conflictingCaption&&!uncertain;
            links.append(QJsonObject{{"speech",sid},{"matchingSamples",exact},{"reviewSamples",review},
                {"relation",candidate?"duplicate_candidate":"review_only"},
                {"coverage","sample_points_only"},{"action","review_no_automatic_edit"}});
        }
    }
    QSet<qint64> editIds;
    for(const auto &v:editable){
        const auto e=v.toObject();Range src,timeline;qint64 id;
        if(!v.isObject()||!span(e,src,"sourceStartMs","sourceEndMs")||!contains(ranges,src)||
           !span(e,timeline,"timelineStartMs","timelineEndMs")||!number(e["clipOrdinal"],id,maxEditable)||
           editIds.contains(id)||!txt(e["text"],2000))return failure();
        editIds.insert(id);
        edits.append(QJsonObject{{"clipOrdinal",id},{"sourceStartMs",src.a},{"sourceEndMs",src.b},
            {"timelineStartMs",timeline.a},{"timelineEndMs",timeline.b},{"text",e["text"]},
            {"origin","editable_timeline_caption"},{"action","preserve"}});
    }
    QJsonArray requested;
    for(const auto &r:ranges)requested.append(QJsonObject{{"startMs",r.a},{"endMs",r.b}});
    const QJsonObject projection{{"version",version},{"status","observations_only"},{"source",sourceOrdinal},
        {"frames",frames},{"speech",speech},{"links",links},{"editableCaptions",edits},
        {"requestedRanges",requested},{"samplePointsMs",samplePoints},
        {"visualCoverage",frames.isEmpty()?"no_samples_or_unavailable":"sample_points_only"},
        {"speechCoverage",speech.isEmpty()?"no_cues_or_unavailable":"observed_cue_intervals_only"},
        {"unsampledTime","unknown"},{"recommendationsOnly",true}};
    return privateLiteral(projection,privateMarkers)?failure():projection;
}
}
