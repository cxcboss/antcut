#pragma once
#include "core/edits.h"
#include "core/sourceunderstanding.h"
#include "core/sourceunderstandingplan.h"
#include "scopeevidence.h"
#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QSet>
#include <QStringList>
#include <initializer_list>
#include <QtGlobal>
#include <cmath>

// Private, additive native role schedule. This is a structural gate on an
// ALREADY independently bound owner certificate. It neither extracts natural
// language nor grants authority to candidate/model JSON. Current full byte,
// producer, owner, lease and publication checks remain separate mandatory gates.
// Source time and placement time are intentionally independent, as are authored
// timed text and external audio. V1 mixed planner/commit unchanged.
namespace RoleCompositionPlan {
inline constexpr int version=2;
inline constexpr qsizetype maxPictures=120,maxAudio=8,maxCaptions=4,maxCues=1000,maxSources=24;
inline constexpr qint64 maxTimelineMs=120000,maxMediaMs=600000;
struct Result {
    QJsonObject schedule; // private normalized input, never provider-facing
    QString error;
    explicit operator bool() const {return error.isEmpty()&&!schedule.isEmpty();}
};
inline bool keys(const QJsonObject&o,std::initializer_list<const char*> k){
    if(o.size()!=qsizetype(k.size()))return false;
    for(auto x:k)if(!o.contains(x))return false;
    return true;
}
inline qint64 integer(const QJsonValue&v,qint64 lo,qint64 hi){
    if(!v.isDouble())return -1;
    const auto n=v.toDouble();
    return std::isfinite(n)&&n>=double(lo)&&n<=double(hi)&&std::floor(n)==n?qint64(n):-1;
}
inline bool interval(qint64 s,qint64 n,qint64 limit){
    return s>=0&&n>0&&s<=limit&&n<=limit-s;
}
inline bool digest(const QJsonValue&v){
    return v.isString()&&SourceUnderstanding::fingerprint(v.toString());
}
inline bool nonempty(const QJsonValue&v){return v.isString()&&!v.toString().isEmpty();}
inline bool overlaps(qint64 l,qint64 r,qint64 a,qint64 b){return l<b&&a<r;}
inline QJsonObject sourceRow(const QJsonObject&row,const QString&kind,const QString&receipt){
    if(row.value("kind")!=kind||!digest(row.value("contentId"))||!SourceUnderstanding::fingerprint(receipt)||
        !Edit::isImportedAsset(row)||row.value("id").toString().isEmpty())return {};
    return {{"kind",kind},{"rowHash",SourceUnderstanding::hash(row)},{"contentId",row.value("contentId")},{"receipt",receipt}};
}
inline Result validate(const QJsonObject&doc,const QJsonObject&grant){
    const auto fail=[](const QString&s)->Result{return {{},s};};
    if(!keys(grant,{"version","project","owner","job","epoch","revision","beforeHash","ownerHash",
                    "queue","queueGeneration","routeHash","sources","pictures","audio","captions","canvas","totalMs","protections"})||
       grant.value("version")!=version||!SourceUnderstandingPlan::emptyDraft(doc)||
       grant.value("project")!=doc.value("id")||!nonempty(grant.value("project"))||!nonempty(grant.value("owner"))||
       !nonempty(grant.value("job"))||!digest(grant.value("queue"))||!digest(grant.value("routeHash"))||
       !digest(grant.value("ownerHash"))||!digest(grant.value("beforeHash"))||
       grant.value("beforeHash")!=ScopeEvidence::snapshotHash(doc)||
       grant.value("revision")!=doc.value("revision")||integer(grant.value("revision"),0,2147483647)<0||
       integer(grant.value("queueGeneration"),0,2147483647)<0)return fail("owner_or_document");
    // Epoch decimal string avoids floating-point coercion of durable identity.
    bool epochOk=false;const auto epoch=grant.value("epoch").toString().toULongLong(&epochOk);
    if(!epochOk||grant.value("epoch")!=QString::number(epoch))return fail("owner_epoch");
    const auto total=integer(grant.value("totalMs"),1,maxTimelineMs);
    const auto protect=grant.value("protections").toObject(),canvas=grant.value("canvas").toObject();
    if(total<0||!keys(protect,{"preserveSourceAudio","noGenerated","noMusic","noExport"})||
       protect.value("preserveSourceAudio")!=true||protect.value("noGenerated")!=true||protect.value("noExport")!=true||
       !protect.value("noMusic").isBool())return fail("owner_protection");
    // Explicit same current canvas or explicitly authorized new format.
    if(!keys(canvas,{"width","height","fps","resizeDimensions","fixFPS"})||!canvas.value("resizeDimensions").isBool()||!canvas.value("fixFPS").isBool())return fail("canvas");
    const auto w=integer(canvas.value("width"),2,8192),h=integer(canvas.value("height"),2,8192),fps=integer(canvas.value("fps"),1,120);
    if(w<0||h<0||w%2||h%2||fps<0)return fail("canvas");
    if((!canvas.value("resizeDimensions").toBool()&&(canvas.value("width")!=doc.value("width")||canvas.value("height")!=doc.value("height")))||
       (!canvas.value("fixFPS").toBool()&&canvas.value("fps")!=doc.value("fps")))return fail("unapproved_canvas");
    if(!grant.value("sources").isObject()||!grant.value("pictures").isArray()||!grant.value("audio").isArray()||
       !grant.value("captions").isArray())return fail("schedule_shape");
    const auto sources=grant.value("sources").toObject();const auto pictures=grant.value("pictures").toArray(),
        sounds=grant.value("audio").toArray(),captions=grant.value("captions").toArray();
    if(sources.isEmpty()||sources.size()>maxSources||pictures.isEmpty()||pictures.size()>maxPictures||
       sounds.size()>maxAudio||captions.size()>maxCaptions||(sounds.isEmpty()&&captions.isEmpty()))return fail("schedule_size");
    QHash<QString,QJsonObject> rows;
    for(const auto&v:doc.value("assets").toArray()){
        const auto r=v.toObject();const auto id=r.value("id").toString();
        if(id.isEmpty()||rows.contains(id))return fail("asset_identity");
        rows.insert(id,r);
    }
    QSet<QString> used;
    const auto use=[&](const QString&id,const QString&kind)->bool{
        if(id.isEmpty()||!sources.contains(id)||!rows.contains(id))return false;
        const auto proof=sources.value(id).toObject();
        const auto expected=sourceRow(rows.value(id),kind,proof.value("receipt").toString());
        if(expected.isEmpty()||expected!=proof)return false;
        used.insert(id);return true;
    };
    qint64 at=0;
    for(const auto&v:pictures){
        const auto p=v.toObject();const auto id=p.value("assetId").toString();
        if(!keys(p,{"assetId","timelineStartMs","sourceInMs","durationMs"})||!use(id,"video"))return fail("picture_role");
        const auto start=integer(p.value("timelineStartMs"),0,maxTimelineMs),
            in=integer(p.value("sourceInMs"),0,maxMediaMs),n=integer(p.value("durationMs"),1,maxTimelineMs),
            media=integer(rows.value(id).value("durationMs"),1,maxMediaMs);
        if(start!=at||!interval(start,n,total)||!interval(in,n,media))return fail("picture_time");
        at+=n;
    }
    if(at!=total)return fail("picture_total");
    struct Occupied {QString lane;qint64 l,r;};
    QList<Occupied> audioIntervals,captionIntervals;
    for(const auto&v:sounds){
        const auto a=v.toObject();const auto id=a.value("assetId").toString(),kind=a.value("purpose").toString();
        const QString lane=kind=="voice"?QStringLiteral("voice"):QStringLiteral("audio");
        if(!keys(a,{"assetId","purpose","track","timelineStartMs","sourceInMs","durationMs","gain"})||
           !QStringList{"voice","music","effect","source_audio"}.contains(kind)||a.value("track")!=lane||
           (protect.value("noMusic").toBool()&&kind=="music")||!use(id,"audio"))return fail("audio_role");
        const auto start=integer(a.value("timelineStartMs"),0,maxTimelineMs),
            in=integer(a.value("sourceInMs"),0,maxMediaMs),n=integer(a.value("durationMs"),1,maxTimelineMs),
            media=integer(rows.value(id).value("durationMs"),1,maxMediaMs);
        const auto gain=a.value("gain").toDouble(-1);
        // Known imported semantic role cannot be relabelled as another role
        // to bypass a protective clause. Unknown roles remain an independently
        // bound owner declaration, not a guess based on file extension.
        const auto marked=rows.value(id).value("libraryAudioKind").toString();
        if(QStringList{"music","effect","voice"}.contains(marked)&&marked!=kind)return fail("conflicting_audio_role");
        if(!interval(start,n,total)||!interval(in,n,media)||!a.value("gain").isDouble()||
           !std::isfinite(gain)||gain<0||gain>2)return fail("audio_time_gain");
        // Existing native audio placement can move same-lane overlaps. A
        // checked non-overlap is required here; two distinct roles do not
        // authorize implicit lane construction or movement.
        for(const auto&i:audioIntervals)if(lane==i.lane&&overlaps(start,start+n,i.l,i.r))return fail("audio_overlap");
        audioIntervals.append({lane,start,start+n});
    }
    QSet<QString> captionAssets;qsizetype cueTotal=0;
    for(const auto&v:captions){
        const auto c=v.toObject();const auto id=c.value("assetId").toString();
        if(!keys(c,{"assetId","timelineOffsetMs","cueCount","firstCueMs","maxCueEndMs","preserveAll"})||
           c.value("preserveAll")!=true||captionAssets.contains(id)||!use(id,"subtitle"))return fail("caption_role");
        const auto offset=integer(c.value("timelineOffsetMs"),0,maxTimelineMs),
            first=integer(c.value("firstCueMs"),0,maxTimelineMs),end=integer(c.value("maxCueEndMs"),1,maxTimelineMs),
            count=integer(c.value("cueCount"),1,maxCues);
        // Summary must later be checked against *actual* held authored
        // receipt and every original cue. Conservative first version
        // rejects overlapping caption extents rather than reflow text.
        if(offset<0||first<0||end<=first||end>total-offset||count<0||cueTotal>maxCues-count)
            return fail("caption_time");
        for(const auto&i:captionIntervals)if(overlaps(offset+first,offset+end,i.l,i.r))return fail("caption_overlap");
        captionIntervals.append({QStringLiteral("subtitle"),offset+first,offset+end});captionAssets.insert(id);cueTotal+=count;
    }
    if(used.size()!=sources.size())return fail("extra_source_authority");
    // A validated shape is not publication permission; callers must still
    // authenticate the independent owner, source actual receipts+bytes,
    // CAS/lease, and actual native shadow before committing.
    return {grant,{}};
}
}
