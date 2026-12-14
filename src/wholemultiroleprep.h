#pragma once
#include "core/edits.h"
#include "core/sourceunderstanding.h"
#include "core/sourceunderstandingtimedtext.h"
#include "scopeevidence.h"
#include <QSet>
#include <functional>
#include <initializer_list>
#include <limits>

// Host-private, non-persisting native shadow operation. This is not a
// command grammar, provider-facing schema, source recognizer or grant issuer.
namespace WholeMultirolePrep {
using namespace AuthoredTimedText;
inline constexpr qint64 maxMs=std::numeric_limits<qint32>::max();
struct Hooks {
    // Must compare exact independently persisted owner authorization, current
    // project head, generation/lease, cancellation and unused round. Neither
    // callback may derive authority from the candidate or provider response.
    std::function<bool(const QJsonObject&,const QJsonObject&)> ownerCurrent;
    // Must return FULL physical current byte SHA256, not metadata contentId,
    // under a host-held immutable source/stamp guard. Empty on failure.
    std::function<QByteArray(const QJsonObject&)> actualSha256;
};
struct Prepared {
    QJsonObject shadow;
    QJsonObject sourceAssociations; // private cue ordinal -> native row provenance
    explicit operator bool()const{return !shadow.isEmpty();}
};
inline bool keys(const QJsonObject&o,std::initializer_list<const char*> ks){
    if(o.size()!=qsizetype(ks.size()))return false;
    for(auto k:ks)if(!o.contains(k))return false;return true;
}
inline bool digest(const QString&s){
    static const QRegularExpression re(QStringLiteral("^[0-9a-f]{64}$"));return s.size()==64&&re.match(s).hasMatch();
}
inline bool interval(qint64 a,qint64 b){return a>=0&&b>a&&b<=maxMs;}
inline bool covers(const QJsonArray&r,qint64 a,qint64 b){
    if(r.isEmpty()||!interval(a,b))return false;bool covered=false;
    for(auto v:r){auto x=v.toObject();auto lo=x.value("startMs").toInteger(-1),hi=x.value("endMs").toInteger(-1);
        if(!keys(x,{"startMs","endMs"})||!interval(lo,hi))return false;
        covered|=lo<=a&&hi>=b;
    }
    return covered;
}
inline QJsonObject baseRow(QString id,QString asset,QString role,qint64 start,qint64 in,qint64 duration,double gain){
    return {{"id",id},{"assetId",asset},{"track",role},{"startMs",start},{"inMs",in},{"durationMs",duration},{"volume",gain}};
}
inline QJsonObject captionRow(QString id,const Cue&c){
    auto row=baseRow(id,{},"subtitle",c.interval.start,0,c.interval.end-c.interval.start,1);
    row["color"]="#ffffff";row["outlineEnabled"]=true;row["outlineColor"]="#000000";
    row["outlineWidth"]=3;row["outlineJoin"]="round";row["backplate"]=false;row["text"]=c.literal;
    return row;
}
// Only interpreted after the host-approved candidate check. The host
// chooses the exact schema; a missing SRT field can never select WAV-only.
inline bool validOrdinaryReview(const QJsonObject&r,bool wavOnly=false){
    if(wavOnly){
        if(!keys(r,{"version","authorityHash","batch","candidateHash","project","revision","epoch","audioAsset","audioReceipt",
                   "audioMode","sourceAudioAssets","trackProfile","captionMode"})||
           r["version"]!=2||r["trackProfile"]!="wav_only_v1"||r["captionMode"]!="absent")return false;
    }else{
        if(!keys(r,{"version","authorityHash","batch","candidateHash","project","revision","epoch","audioAsset","audioReceipt",
                   "audioMode","sourceAudioAssets","subtitleAsset","subtitleReceipt","captionMode","subtitleRisk","requiresVisualNoDoubleReview"})||
           r["version"]!=1||r["subtitleAsset"].toString().isEmpty()||r["audioAsset"]==r["subtitleAsset"]||
           !digest(r["subtitleReceipt"].toString()))return false;
        const bool enabled=r["captionMode"]=="editable_enabled";
        const auto risk=r["subtitleRisk"].toString();
        if((!enabled&&r["captionMode"]!="editable_disabled")||
           !QStringList{"matching_hard_text_candidate","authored_duplicate_candidate","visible_text_overlap_candidate",
                        "authored_overlapping_cues","unknown_between_samples","no_intersecting_cue"}.contains(risk)||
           (enabled&&(risk=="matching_hard_text_candidate"||risk=="authored_duplicate_candidate"))||
           r["requiresVisualNoDoubleReview"]!=(enabled&&risk!="no_intersecting_cue"))return false;
    }
    if(r["project"].toString().isEmpty()||!r["revision"].isDouble()||!r["epoch"].isDouble()||
       r["audioAsset"].toString().isEmpty()||!r["sourceAudioAssets"].isArray())return false;
    for(auto key:{"authorityHash","batch","candidateHash","audioReceipt"})
        if(!digest(r[key].toString()))return false;
    const bool zero=r["audioMode"]=="selected_wav_zero_video_gain";
    const auto assets=r["sourceAudioAssets"].toArray();
    if(zero?(assets.isEmpty()||assets.size()>2):(r["audioMode"]!="selected_wav_no_extra_track"||!assets.isEmpty()))return false;
    QSet<QString> seen;
    for(auto v:assets){
        const auto id=v.toString();if(id.isEmpty()||seen.contains(id)||v==r["audioAsset"]||(!wavOnly&&v==r["subtitleAsset"]))return false;
        seen.insert(id);
    }
    return true;
}
// Grant schema: exact native owner-issued plan (not a response candidate).
// All asset row hashes use SourceUnderstanding::hash; audio is one explicit
// existing WAV over the entire output duration. v1/v2 require an authored
// SRT paired to that exact WAV at source clock zero. v3 forbids both a
// text grant and a receipt, and requires a separate WAV-only native review.
// Explicit picture timeline starts must be contiguous. Ranges are half-open.
inline Prepared prepareTracks(const QJsonObject&doc,const QJsonObject&grant,const Receipt*receipt,const Hooks&hooks){
    const auto owner=[&](){return hooks.ownerCurrent&&hooks.ownerCurrent(grant,doc);};
    const bool wavOnly=grant["version"]==3,ordinary=wavOnly||grant["version"]==2;
    const bool exact=wavOnly?
        keys(grant,{"version","project","job","turn","ownerHash","epoch","revision","beforeHash","sources","picture","audio","trackProfile","ordinaryReview"}):
        ordinary?keys(grant,{"version","project","job","turn","ownerHash","epoch","revision","beforeHash","sources","picture","audio","text","ordinaryReview"}):
        keys(grant,{"version","project","job","turn","ownerHash","epoch","revision","beforeHash","sources","picture","audio","text"});
    if(!exact||wavOnly!=(receipt==nullptr)||
       (!ordinary&&grant["version"]!=1)||grant["project"]!=doc["id"]||grant["project"].toString().isEmpty()||
       grant["job"].toString().isEmpty()||grant["turn"].toString().isEmpty()||!digest(grant["ownerHash"].toString())||
       grant["revision"]!=doc["revision"]||!doc["revision"].isDouble()||
       !digest(grant["beforeHash"].toString())||grant["beforeHash"]!=ScopeEvidence::snapshotHash(doc)||
       doc["internalTimelineDraft"].toBool()||!doc["assets"].isArray()||!doc["clips"].isArray()||!doc["clips"].toArray().isEmpty()||
       !doc["markers"].toArray().isEmpty()||!doc["workRange"].toObject().isEmpty()||
       !doc["exportSegments"].toArray().isEmpty()||!hooks.actualSha256||!owner())return {};
    bool epochOk=false;const auto epoch=grant["epoch"].toString().toULongLong(&epochOk);
    if(!epochOk||grant["epoch"]!=QString::number(epoch))return {};
    const auto sources=grant["sources"].toObject(),audio=grant["audio"].toObject(),text=grant["text"].toObject();
    const auto pictures=grant["picture"].toArray();
    if(!grant["sources"].isObject()||!grant["picture"].isArray()||pictures.isEmpty()||pictures.size()>120||sources.size()<3||sources.size()>122||
       !keys(audio,{"assetId","track","startMs","inMs","durationMs","volume"}))return {};
    if(wavOnly){
        if(sources.size()!=3||audio["volume"]!=1)return {};
    }else if(!keys(text,{"assetId","pairedAudioAssetId","offsetMs"})||
             text["offsetMs"].toInteger(-1)!=0||text["pairedAudioAssetId"]!=audio["assetId"])return {};
    const auto review=grant["ordinaryReview"].toObject();
    QSet<QString> zeroGain;
    const bool hiddenCaption=ordinary&&review["captionMode"]=="editable_disabled";
    if(ordinary){
        if(!validOrdinaryReview(review,wavOnly)||review["project"]!=grant["project"]||review["revision"]!=grant["revision"]||
           review["epoch"].toInteger(-1)<0||quint64(review["epoch"].toInteger())!=epoch||
           review["audioAsset"]!=audio["assetId"]||
           (wavOnly?review["trackProfile"]!=grant["trackProfile"]:review["subtitleAsset"]!=text["assetId"])||
           (review["audioMode"]=="selected_wav_zero_video_gain"&&audio["volume"].toDouble(-1)<=0))return {};
        for(auto v:review["sourceAudioAssets"].toArray())zeroGain.insert(v.toString());
    }
    QHash<QString,QJsonObject> rows;
    for(auto v:doc["assets"].toArray()){
        const auto row=v.toObject();const auto id=row["id"].toString();
        if(id.isEmpty()||rows.contains(id))return {};rows.insert(id,row);
    }
    const auto validSource=[&](const QString&id,const QString&role,qint64 a,qint64 b){
        const auto row=rows.value(id),s=sources.value(id).toObject();
        const QFileInfo path(row["path"].toString());
        if(!keys(s,{"role","rowHash","sha256","ranges"})||s["role"]!=role||row.isEmpty()||
           !path.isAbsolute()||!path.isFile()||path.isSymLink()||row["imported"]!=true||!Edit::isImportedAsset(row)||!digest(s["sha256"].toString())||
           s["sha256"]!=row["contentId"]||s["rowHash"]!=SourceUnderstanding::hash(row)||
           !covers(s["ranges"].toArray(),a,b))return false;
        return true;
    };
    QSet<QString> used;
    QJsonArray nativeSegments,expected;
    qint64 total=0;
    for(auto v:pictures){
        const auto p=v.toObject();const auto id=p["assetId"].toString();
        const auto start=p["startMs"].toInteger(-1),in=p["inMs"].toInteger(-1),n=p["durationMs"].toInteger(-1);
        const auto row=rows.value(id);
        const auto sourceGain=zeroGain.contains(id)?0:1;
        if(!(ordinary?keys(p,{"assetId","startMs","inMs","durationMs","sourceGain"}):keys(p,{"assetId","startMs","inMs","durationMs"}))||
           (ordinary&&(row["kind"]!="video"||p["sourceGain"]!=sourceGain||(sourceGain==0&&row["hasAudio"]!=true)))||
           (wavOnly&&(!row["hasAudio"].isBool()||row["hasAudio"].toBool()!=zeroGain.contains(id)))||
           start!=total||in<0||in>maxMs||n<=0||n>maxMs||!interval(in,in+n)||
           !interval(total,total+n)||!validSource(id,"picture",in,in+n)||
           (row["kind"]=="video"?in+n>row["durationMs"].toInteger(-1):row["kind"]!="image"||in!=0))return {};
        used.insert(id);
        nativeSegments.append(QJsonObject{{"assetId",id},{"inMs",in},{"durationMs",n}});
        expected.append(baseRow({},id,"video",total,in,n,sourceGain));total+=n;
    }
    for(const auto&id:zeroGain)if(!used.contains(id))return {};
    const auto aid=audio["assetId"].toString(),sid=text["assetId"].toString(),role=audio["track"].toString();
    const auto gain=audio["volume"].toDouble(-1);
    const auto ar=rows.value(aid);
    if(used.contains(aid)||(role!="audio"&&role!="voice")||
       !std::isfinite(gain)||gain<0||gain>4||audio["startMs"].toInteger(-1)!=0||
       audio["inMs"].toInteger(-1)!=0||audio["durationMs"].toInteger(-1)!=total||
       ar["kind"]!="audio"||ar["durationMs"].toInteger(-1)<total||
       QFileInfo(ar["path"].toString()).suffix().compare("wav",Qt::CaseInsensitive)!=0||
       !validSource(aid,"audio",0,total))return {};
    if(wavOnly){
        if(used.size()!=2||ar["durationMs"]!=total)return {};
    }else{
        const auto sr=rows.value(sid);
        if(used.contains(sid)||aid==sid||sr["kind"]!="subtitle"||
           QFileInfo(sr["path"].toString()).suffix().compare("srt",Qt::CaseInsensitive)!=0||
           !validSource(sid,"text",0,total))return {};
        used.insert(sid);
    }
    used.insert(aid);
    if(used.size()!=sources.size())return {};
    const auto fresh=[&](){
        if(!owner())return false;
        for(const auto&id:used){
            const auto hash=hooks.actualSha256(rows.value(id));
            if(hash.size()!=32||hash.toHex()!=sources.value(id).toObject()["sha256"].toString().toLatin1())return false;
        }
        return owner();
    };
    if(!fresh()||total>maxClockMs)return {};
    QList<Cue> cues;
    if(receipt){
        if(receipt->maxCueEndMs()>total||!receipt->cueCount()||receipt->cueCount()>1000)return {};
        const Binding binding{grant["project"].toString(),sid,sources.value(sid).toObject()["rowHash"].toString(),
            epoch,QByteArray::fromHex(sources.value(sid).toObject()["sha256"].toString().toLatin1())};
        const Request queryScope{{0,total},{0,total},{}};
        const auto result=query(*receipt,binding,queryScope,[&](const Binding&b,const Request&r){
            return b==binding&&r.allowed.start==0&&r.allowed.end==total&&r.requested.start==0&&
               r.requested.end==total&&r.lexical.isEmpty()&&owner()?Status::Ok:Status::Stale;});
        if(result.status!=Status::Ok||result.cues.size()!=receipt->cueCount())return {};
        cues=result.cues;
    }
    expected.append(baseRow({},aid,role,0,0,total,gain));
    for(const auto&c:cues){
        // Native requiredText trims edge whitespace. Fail closed rather than
        // silently changing authored literal content in this exact-only seam.
        if(c.literal.isEmpty()||c.literal!=c.literal.trimmed()||!interval(c.interval.start,c.interval.end)||c.interval.end>total)return {};
        auto row=captionRow({},c);
        if(hiddenCaption)row["disabled"]=true;
        expected.append(row);
    }
    auto shadow=doc;
    try{
        Edit::apply(shadow,"assembleVideo",{{"segments",nativeSegments}});
        if(!zeroGain.isEmpty()){
            const auto created=shadow.value("clips").toArray();
            if(created.size()!=pictures.size())return {};
            for(auto v:created){
                const auto row=v.toObject();
                if(row["track"]!="video"||row["volume"]!=1||row["audioDetached"].toBool())return {};
                if(zeroGain.contains(row["assetId"].toString()))
                    Edit::apply(shadow,"volume",{{"clipId",row["id"]},{"volume",0}});
            }
        }
        Edit::apply(shadow,"addClip",audio);
        for(const auto&c:cues){
            Edit::apply(shadow,"subtitle",{{"text",c.literal},{"startMs",c.interval.start},{"durationMs",c.interval.end-c.interval.start}});
            if(hiddenCaption){
                const auto created=shadow.value("clips").toArray();
                if(created.isEmpty()||created.last().toObject()["track"]!="subtitle")return {};
                Edit::applyTimelineAction(shadow,"setClipEnabled",{{"clipId",created.last().toObject()["id"]},{"enabled",false}});
            }
        }
    }catch(const std::exception&){return {};}
    // Independent exact whitelist for every native row (including defaults).
    const auto actual=shadow["clips"].toArray();
    if(actual.size()!=expected.size())return {};
    QSet<QString> ids;QJsonObject associations;
    for(qsizetype i=0;i<actual.size();++i){
        const auto row=actual.at(i).toObject();auto wanted=expected.at(i).toObject();const auto id=row["id"].toString();
        if(id.isEmpty()||ids.contains(id)||rows.contains(id))return {};
        ids.insert(id);wanted["id"]=id;if(row!=wanted)return {};
        if(i>pictures.size()){
            const auto c=cues.at(i-pictures.size()-1);
            associations[id]=QJsonObject{{"assetId",sid},{"sha256",sources.value(sid).toObject()["sha256"]},
                {"rowHash",sources.value(sid).toObject()["rowHash"]},{"ordinal",qint64(c.ordinal)},{"authoredIndex",qint64(c.authoredIndex)},
                {"startMs",c.interval.start},{"endMs",c.interval.end},{"pairedAudioAssetId",aid},{"offsetMs",0}};
        }
    }
    // The only permitted document-side deviation apart from clips is the
    // existing native automatic frame-rate policy. Independent computation.
    auto wantedDoc=doc;wantedDoc["clips"]=actual;
    if(doc.value("fpsAutomatic").toBool(!doc.value("formatManual").toBool())){
        int first=0,selected=0;
        for(auto v:doc["assets"].toArray()){
            const auto row=v.toObject();if(row["kind"]!="video")continue;
            const auto rate=row["fps"].toDouble();if(!std::isfinite(rate)||rate<1)continue;
            const auto fps=qRound(qMin(120.,rate));if(!first)first=fps;
            if(used.contains(row["id"].toString()))selected=qMax(selected,fps);
        }
        if(selected||first)wantedDoc["fps"]=selected?selected:first;
    }
    if(shadow!=wantedDoc||Edit::filmEnd(shadow)!=total||!Edit::videoGaps(shadow).isEmpty()||!fresh())return {};
    return {shadow,associations};
}
inline Prepared prepare(const QJsonObject&doc,const QJsonObject&grant,const Receipt&receipt,const Hooks&hooks){
    return prepareTracks(doc,grant,&receipt,hooks);
}
inline Prepared prepareWavOnly(const QJsonObject&doc,const QJsonObject&grant,const Hooks&hooks){
    return prepareTracks(doc,grant,nullptr,hooks);
}
}
