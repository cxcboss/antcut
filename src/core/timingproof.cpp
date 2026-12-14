#include "timingproof.h"
#include "transitions.h"
#include <QJsonArray>
#include <QJsonDocument>
#include <QSet>
#include <QHash>
#include <QStringList>

#include <algorithm>
#include <cmath>
#include <limits>
#ifdef ANTCUT_TYPED_INTENT_PILOT
#include "antcut_intent_v1.h"
#include <memory>
extern "C" AntCutIntentReplyV1 *antcut_timing_prove_v1(const uint8_t *, size_t);
#endif

namespace TimingProof {
namespace {
constexpr qint64 MaxMs=2147483647, Unit=1000000;
constexpr qsizetype MaxRows=10000;
qint64 integer(const QJsonValue &v,qint64 lo=0,qint64 hi=MaxMs){
    if(!v.isDouble())return -1;
    const auto x=v.toDouble();
    if(!std::isfinite(x)||x<lo||x>hi||std::floor(x)!=x)return -1;
    return qint64(x);
}
bool keys(const QJsonObject &v,const QStringList &wanted){
    return v.size()==wanted.size()&&std::all_of(wanted.begin(),wanted.end(),[&](const auto &k){return v.contains(k);});
}
bool id(const QJsonValue &v){return v.isString()&&!v.toString().isEmpty()&&v.toString().size()<=256;}
qint64 ppm(const QJsonObject &row){
    if(!row.contains("speed"))return Unit;
    const auto v=row.value("speed");const double x=v.toDouble(-1);
    if(!v.isDouble()||!std::isfinite(x)||x<.1||x>10)return -1;
    const auto n=qRound64(x*Unit);
    return double(n)/Unit==x?n:-1;
}
qint64 rounded(qint64 n,qint64 d){return (n+d/2)/d;}
struct Rows { QJsonArray clips,assets; QHash<QString,int> clipIndex,assetIndex; };
bool rows(const QJsonObject &doc,Rows &r){
    if(!id(doc.value("id"))||integer(doc.value("revision"))<0||!doc.value("clips").isArray()||!doc.value("assets").isArray())return false;
    r.clips=doc.value("clips").toArray();r.assets=doc.value("assets").toArray();
    if(r.clips.size()>MaxRows||r.assets.size()>MaxRows)return false;
    for(qsizetype i=0;i<r.assets.size();++i){const auto a=r.assets.at(i).toObject();auto k=a.value("id");if(!id(k)||r.assetIndex.contains(k.toString()))return false;r.assetIndex.insert(k.toString(),int(i));}
    for(qsizetype i=0;i<r.clips.size();++i){const auto c=r.clips.at(i).toObject();auto k=c.value("id");const auto s=integer(c.value("startMs")),d=integer(c.value("durationMs"),1);
        if(!id(k)||r.clipIndex.contains(k.toString())||!id(c.value("track"))||s<0||d<0||s>MaxMs-d||
           (c.contains("videoLane")&&!c.value("videoLane").isString()))return false;r.clipIndex.insert(k.toString(),int(i));}
    return true;
}
qint64 start(const QJsonObject &c){return integer(c.value("startMs"));}
qint64 duration(const QJsonObject &c){return integer(c.value("durationMs"),1);}
QJsonObject asset(const Rows &r,const QJsonObject &c){const auto i=r.assetIndex.value(c.value("assetId").toString(),-1);return i<0?QJsonObject{}:r.assets.at(i).toObject();}
bool enabled(const QJsonObject &c){return (!c.contains("disabled")||(c.value("disabled").isBool()&&!c.value("disabled").toBool()))&&(!c.contains("opacity")||(c.value("opacity").isDouble()&&c.value("opacity").toDouble()>0&&c.value("opacity").toDouble()<=1));}
bool absentBool(const QJsonObject &c,const QString &k){return !c.contains(k)||(c.value(k).isBool()&&!c.value(k).toBool());}
bool span(const Rows &r,const QJsonObject &c,qint64 &in,qint64 &len,qint64 &rate){
    const auto a=asset(r,c);const auto d=integer(a.value("durationMs"),1);const auto t=c.value("track").toString();
    if((t!="video"&&t!="audio")||(t=="video"&&a.value("kind")!="video")||(t=="audio"&&a.value("kind")!="audio")||!id(c.value("assetId")))return false;
    in=integer(c.value("inMs"));rate=ppm(c);if(in<0||rate<0||d<0)return false;
    len=c.contains("sourceDurationMs")?integer(c.value("sourceDurationMs"),1):rounded(duration(c)*rate,Unit);
    return len>0&&len<=MaxMs&&in<=d-len&&
        (c.contains("sourceDurationMs")||len==qRound64(duration(c)*(double(rate)/Unit)))&&
        std::max<qint64>(1,rounded(len*Unit,rate))==duration(c)&&
        std::max<qint64>(1,qRound64(len/(double(rate)/Unit)))==duration(c);
}
bool stableSound(const Rows &r,const QJsonObject &c){
    if(!enabled(c)||!absentBool(c,"audioDetached")||c.contains("mixEnvelope")||c.contains("transition"))return false;
    const QStringList linked{"pairId","separatedFrom","sourceClipId","linkedClipId","parentClipId","generatedFrom","transcribedFrom","paragraphVoiceId","voiceClipId","captionClipId","audioStem","generatedState","generatedCaption"};
    for(const auto &k:linked)if(c.contains(k))return false;
    const auto target=c.value("id");for(const auto &v:r.clips){const auto row=v.toObject();if(row.value("transition").toObject().value("fromClipId")==target)return false;for(const auto &k:linked)if(row.value(k)==target)return false;}
    return true;
}
bool fadesFit(const QJsonObject &c,qint64 len){
    for(const auto &p:{QString("fade"),QString("audioFade")}){const auto a=p+"InMs",b=p+"OutMs";const auto in=c.contains(a)?integer(c.value(a)):0,out=c.contains(b)?integer(c.value(b)):0;if(in<0||out<0||in>len||out>len-in)return false;}
    return true;
}
bool overlap(const Rows &r,const QJsonObject &target,qint64 len){
    for(const auto &v:r.clips){auto row=v.toObject();if(row.value("id")==target.value("id")||row.value("track")!=target.value("track")||row.value("videoLane").toString()!=target.value("videoLane").toString())continue;
        if(start(target)<start(row)+duration(row)&&start(row)<start(target)+len)return true;}
    return false;
}
}
QJsonObject prepare(const QJsonObject &before,const QJsonObject &op){
    Rows r;if(!rows(before,r))return {};
    const auto kind=op.value("kind");
    if(kind=="speed"){
        if(!keys(op,{"kind","clipId","sourceInMs","sourceSpanMs","oldRatePpm","ratePpm"})||!id(op.value("clipId")))return {};
        const auto i=r.clipIndex.value(op.value("clipId").toString(),-1);if(i<0)return {};
        auto row=r.clips.at(i).toObject();qint64 in,len,rate;
        const auto requested=integer(op.value("ratePpm"),100000,10000000);
        if(!span(r,row,in,len,rate)||!stableSound(r,row)||requested<0||requested==rate||integer(op.value("sourceInMs"))!=in||integer(op.value("sourceSpanMs"),1)!=len||integer(op.value("oldRatePpm"),100000,10000000)!=rate)return {};
        const auto next=std::max<qint64>(1,rounded(len*Unit,requested));
        if(next==duration(row)||next!=std::max<qint64>(1,qRound64(len/(double(requested)/Unit)))||next>MaxMs-start(row)||overlap(r,row,duration(row))||overlap(r,row,next)||!fadesFit(row,duration(row))||!fadesFit(row,next))return {};
        row["speed"]=double(requested)/Unit;row["sourceDurationMs"]=len;row["durationMs"]=next;r.clips[i]=row;
        auto after=before;after["clips"]=r.clips;return after;
    }
    if(kind=="transition"){
        if(!keys(op,{"kind","leftClipId","rightClipId","atMs","preset","durationMs"})||op.value("preset")!="dissolve"||!id(op.value("leftClipId"))||!id(op.value("rightClipId"))||op.value("leftClipId")==op.value("rightClipId"))return {};
        const auto li=r.clipIndex.value(op.value("leftClipId").toString(),-1),ri=r.clipIndex.value(op.value("rightClipId").toString(),-1);if(li<0||ri<0)return {};
        const auto left=r.clips.at(li).toObject(),right=r.clips.at(ri).toObject();qint64 in,len,rate;
        if(left.value("track")!="video"||right.value("track")!="video"||!left.value("videoLane").toString().isEmpty()||!right.value("videoLane").toString().isEmpty()||!enabled(left)||!enabled(right)||right.contains("transition")||!span(r,left,in,len,rate)||!span(r,right,in,len,rate)||overlap(r,left,duration(left))||overlap(r,right,duration(right)))return {};
        const auto at=integer(op.value("atMs")),dur=integer(op.value("durationMs"),1,1500),fps=before.contains("fps")?integer(before.value("fps"),1,120):30;
        if(fps<0||at!=start(right)||start(left)+duration(left)!=at||dur<std::max<qint64>(80,2000/fps+1)||dur>std::min(duration(left),duration(right)/2))return {};
        // Use the actual native cut selection and implementation only after
        // independent exact IDs, placement and duration have been proven.
        int found=0;for(const auto &cut:Transition::cuts(before))if(cut.leftId==op.value("leftClipId").toString()&&cut.rightId==op.value("rightClipId").toString()&&cut.at==at&&cut.kind==Transition::Kind::None)++found;
        if(found!=1)return {};
        auto after=before;try{Transition::apply(after,{{"rightClipId",op.value("rightClipId")},{"atMs",at},{"transitionId","dissolve"},{"durationMs",dur}});}catch(...){return {};}
        auto expected=before;auto modified=right;modified["transition"]=QJsonObject{{"id","dissolve"},{"fromClipId",op.value("leftClipId")},{"durationMs",dur}};r.clips[ri]=modified;expected["clips"]=r.clips;
        return expected==after?after:QJsonObject{};
    }
    return {};
}
bool verify(const QJsonObject &before,const QJsonObject &op,const QJsonObject &after){
#ifdef ANTCUT_TYPED_INTENT_PILOT
    if(after.isEmpty()||prepare(before,op)!=after)return false;
    const auto bytes=QJsonDocument(QJsonObject{{"before",before},{"operation",op},{"after",after}}).toJson(QJsonDocument::Compact);
    if(bytes.size()>32*1024*1024)return false;
    std::unique_ptr<AntCutIntentReplyV1,decltype(&antcut_intent_reply_free_v1)> r(antcut_timing_prove_v1(reinterpret_cast<const uint8_t*>(bytes.constData()),size_t(bytes.size())),antcut_intent_reply_free_v1);
    size_t n=0;const auto p=r?antcut_intent_reply_bytes_v1(r.get(),&n):nullptr;
    return p&&n<1024&&QJsonDocument::fromJson(QByteArray(reinterpret_cast<const char*>(p),qsizetype(n))).object().value("ok")==true;
#else
    Q_UNUSED(before);Q_UNUSED(op);Q_UNUSED(after);return false;
#endif
}
}
