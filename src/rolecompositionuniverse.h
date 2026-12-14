#pragma once
#include "rolecompositionskeleton.h"
#include "rolecompositionheld.h"
#include "core/store.h"
#include "sourceunderstandingplanproof.h"
#include <QFuture>
#include <memory>

// Native pre-selection qualification only. No model, write, commit, helper,
// dispatcher or natural-language grant construction. A future host compiler
// must independently consume the exact owner role/scope/clock/protection
// request and persist authority+approved destination in BOTH owner and job.
// Never pass an arbitrary NeedsChoice state or model response to freeze().
namespace SourceUnderstandingMultiRoleDiscovery::RoleUniverse {
namespace R=RoleCompositionPlan;
namespace S=RoleCompositionSkeleton;
namespace U=SourceUnderstanding;
struct Run;
struct Verified;
inline const QString authorityKey="roleSkeletonAuthority",routeKey="roleSkeletonDestination",
    stage="role_skeleton_prepare";
inline bool enabled(){
    return qEnvironmentVariableIntValue("ANTCUT_ROLE_COMPOSITION_UNIVERSE_ENABLE")==1&&
        qEnvironmentVariableIntValue("ANTCUT_ROLE_COMPOSITION_V2_ENABLE")==1&&
        qEnvironmentVariableIntValue("ANTCUT_SOURCE_UNDERSTANDING_ENABLE")==1&&
        qEnvironmentVariableIntValue("ANTCUT_SOURCE_UNDERSTANDING_LOCAL_KINDS_ENABLE")==1;
}
struct Shape {
    QString project,owner,job,queue,voice,caption,music;
    bool optional=false;
    qint64 revision=-1,generation=-1,total=-1;
    QHash<QString,QList<S::Range>> videos;
    bool valid()const{return !project.isEmpty()&&!videos.isEmpty()&&(optional?(!voice.isEmpty()||!music.isEmpty()||!caption.isEmpty()):(!voice.isEmpty()&&!caption.isEmpty()))&&total>0;}
};
// Pure authority shape gate: no receipts/bytes inferred, no Store/network
// access. Distinguishes source-clock candidate domains from fixed roles.
inline Shape inspect(const QJsonObject&authority,const QJsonObject&doc){
    auto a=authority;const auto taste=a.take("taste"),goal=a.take("goal"),policy=a.take("slotPolicy");
    const bool optional=a.value("version")==S::optionalRoleAuthorityVersion;
    const bool authorityShape=optional?R::keys(a,{"version","project","owner","job","epoch","revision","beforeHash","ownerHash","queue","queueGeneration","routeHash",
        "total","audio","captions","slots","videos","canvas","protections"}):
        R::keys(a,{"version","project","owner","job","epoch","revision","beforeHash","ownerHash","queue","queueGeneration","routeHash",
        "total","audio","caption","slots","videos","canvas","protections"});
    if(!authorityShape||(!optional&&a.value("version")!=S::version)||
       !S::safeIdentity(a.value("project"))||!S::safeIdentity(a.value("owner"))||!S::safeIdentity(a.value("job"))||
       !S::digest(a.value("queue"))||!S::digest(a.value("routeHash"))||!S::digest(a.value("ownerHash"))||
       a.value("project")!=doc.value("id")||!S::digest(a.value("beforeHash"))||a.value("beforeHash")!=ScopeEvidence::snapshotHash(doc)||
       a.value("revision")!=doc.value("revision")||!S::integer(a.value("revision"),0,2147483647)||
       !S::integer(a.value("queueGeneration"),1,2147483647)||!SourceUnderstandingPlan::emptyDraft(doc)||
       doc.value("assets").toArray().size()>512||QJsonDocument(doc).toJson(QJsonDocument::Compact).size()>2*1024*1024)return {};
    bool epochOK=false;const auto epoch=a.value("epoch").toString().toULongLong(&epochOK);
    if(!epochOK||a.value("epoch")!=QString::number(epoch)||
       (!taste.isUndefined()&&(!taste.isString()||!S::tasteKinds.contains(taste.toString())))||!S::goalShape(goal))return {};
    const auto canvas=a.value("canvas").toObject(),protections=a.value("protections").toObject();
    if(!R::keys(canvas,{"width","height","fps","resizeDimensions","fixFPS"})||
       !canvas.value("resizeDimensions").isBool()||!canvas.value("fixFPS").isBool()||
       !S::integer(canvas.value("width"),2,8192)||!S::integer(canvas.value("height"),2,8192)||
       canvas.value("width").toInt()%2||canvas.value("height").toInt()%2||!S::integer(canvas.value("fps"),1,120)||
       (!canvas.value("resizeDimensions").toBool()&&(canvas.value("width")!=doc.value("width")||canvas.value("height")!=doc.value("height")))||
       (!canvas.value("fixFPS").toBool()&&canvas.value("fps")!=doc.value("fps"))||
       !R::keys(protections,{"preserveSourceAudio","noGenerated","noMusic","noExport"})||
       protections.value("preserveSourceAudio")!=true||protections.value("noGenerated")!=true||
       (!optional&&protections.value("noMusic")!=true)||protections.value("noExport")!=true)return {};
    const auto audio=a.value("audio").toObject(),caption=a.value("caption").toObject(),total=a.value("total").toObject();
    if((!optional&&(!R::keys(audio,{"assetId","purpose","track","timelineStartMs","sourceInMs","durationMs","gain"})||
       audio.value("purpose")!="voice"||audio.value("track")!="voice"||!audio.value("sourceInMs").isDouble()||audio.value("sourceInMs")!=0||
       !audio.value("gain").isDouble()||!std::isfinite(audio.value("gain").toDouble())||
       audio.value("gain").toDouble()<0||audio.value("gain").toDouble()>2||
       !R::keys(caption,{"assetId","timelineOffsetMs","preserveAll"})||caption.value("preserveAll")!=true||
       !S::safeIdentity(audio.value("assetId"))||!S::safeIdentity(caption.value("assetId"))))||
       !a.value("videos").isObject()||!a.value("slots").isArray())return {};
    const auto videos=a.value("videos").toObject();const auto slotRows=a.value("slots").toArray();
    const auto bounds=S::slotBounds(policy,slotRows.size());if(!bounds||(bounds.delegated&&!S::delegatedGoal(goal)))return {};
    const auto au=audio.value("assetId").toString(),ca=caption.value("assetId").toString();
    const auto roles=optional?S::optionalRoles(a,doc):S::OptionalRoles{};
    if(optional&&!roles.valid())return {};
    if((!optional&&(au==ca||videos.contains(au)||videos.contains(ca)))||videos.isEmpty()||
       videos.size()+(optional?roles.assets.size():2)>R::maxSources||slotRows.isEmpty()||slotRows.size()>S::maxSlots)return {};
    QHash<QString,QJsonObject> rows;
    for(auto v:doc.value("assets").toArray()){
        const auto row=v.toObject();const auto id=row.value("id").toString();
        if(!S::safeIdentity(row.value("id"))||rows.contains(id))return {};
        rows.insert(id,row);
    }
    const auto role=[&](const QString&id,const QString&kind){
        const auto row=rows.value(id);
        return !row.isEmpty()&&row.value("kind")==kind&&row.value("imported")==true&&
            !row.value("generated").toBool()&&!row.contains("generatedSound")&&!row.contains("stemModel")&&
            S::digest(row.value("contentId"));
    };
    Shape f;f.optional=optional;
    if(optional){
        f.total=roles.total;f.voice=roles.voice;f.music=roles.music;f.caption=roles.caption;
        if(bounds.delegated&&f.total<bounds.minimum*S::minDelegatedSegmentMs)return {};
    }else{
        if(!role(au,"audio")||!role(ca,"subtitle"))return {};
        const auto audioRow=rows.value(au);const auto mark=audioRow.value("libraryAudioKind").toString();
        if(!mark.isEmpty()&&mark!="voice")return {};
        const auto duration=R::integer(audio.value("durationMs"),1,R::maxTimelineMs),
            start=R::integer(audio.value("timelineStartMs"),0,R::maxTimelineMs);
        if(duration!=R::integer(audioRow.value("durationMs"),1,R::maxMediaMs)||!R::interval(start,duration,R::maxTimelineMs))return {};
        if(R::keys(total,{"mode","ms"})&&total.value("mode")=="fixed")f.total=R::integer(total.value("ms"),1,R::maxTimelineMs);
        else if(R::keys(total,{"mode"})&&total.value("mode")=="voice_end")f.total=start+duration;
        else return {};
        if((bounds.delegated&&f.total<bounds.minimum*S::minDelegatedSegmentMs)||!R::interval(start,duration,f.total)||!S::integer(caption.value("timelineOffsetMs"),0,f.total-1))return {};
        f.voice=au;f.caption=ca;
    }
    for(auto it=videos.constBegin();it!=videos.constEnd();++it){
        const auto id=it.key();
        if(!role(id,"video")||(optional&&!S::optionalImportedRow(rows.value(id),"video")))return {};
        const auto time=R::integer(rows.value(id).value("durationMs"),1,R::maxMediaMs);
        if(time<0)return {};
        const auto rr=S::ranges(it.value(),time);
        if(rr.isEmpty())return {};
        f.videos.insert(id,rr);
    }
    QSet<QString> unionIds;
    for(auto v:slotRows){
        const auto slot=v.toObject();const auto ids=slot.value("assets");
        if(!R::keys(slot,{"assets"})||!ids.isArray()||ids.toArray().isEmpty()||ids.toArray().size()>videos.size())return {};
        QSet<QString> seen;
        for(auto item:ids.toArray()){
            const auto id=item.toString();
            if(!item.isString()||!f.videos.contains(id)||seen.contains(id))return {};
            seen.insert(id);unionIds.insert(id);
        }
        if(bounds.delegated&&seen.size()!=videos.size())return {};
    }
    if(unionIds.size()!=videos.size())return {};
    f.project=a.value("project").toString();f.owner=a.value("owner").toString();f.job=a.value("job").toString();
    f.queue=a.value("queue").toString();f.revision=a.value("revision").toInteger();f.generation=a.value("queueGeneration").toInteger();
    return f;
}
// Route proof holds only exact host-approved endpoint/model/connection.
// Credentials remain native and must be checked by the eventual live lease.
inline QJsonObject destination(const QJsonObject&connection,const QString&selected){
    const auto route=SourceUnderstandingPlanProof::route(connection,selected);
    return route.isEmpty()?QJsonObject{}:QJsonObject{{"connectionId",connection.value("id")},{"route",route}};
}
// Host lease must independently verify actual owner speech/selection and
// live Studio project/epoch/connection/cancellation (not merely echo input).
// Called only on Store owner thread, NOT on a worker.
using Lease=std::function<bool(const QJsonObject&authority,const QJsonObject&document,
    const QJsonObject&owner,const QJsonObject&job)>;
std::shared_ptr<Run> freeze(Store&,const QJsonObject&authority,Lease,
    const std::shared_ptr<ProposalSourceProof::Monitor>&);
void cancel(const std::shared_ptr<Run>&);
QFuture<std::shared_ptr<const Verified>> verifyAsync(const std::shared_ptr<Run>&);
// Checks full live persisted route/queue/producer/held closure before
// returning the PRIVATE {seal,sources} skeleton input. No direct egress.
QJsonObject qualified(Store&,const std::shared_ptr<Run>&,const std::shared_ptr<const Verified>&);
// Physical-source-only retention after qualified selection. This does not
// grant permission or certify owner/current Store state; future native
// publisher must independently bind accepted draft, exact selected subset,
// route, CAS and receipt. No Store access.
bool acceptedCurrent(Store&,const std::shared_ptr<Run>&,const std::shared_ptr<const Verified>&,const QJsonObject&document);
bool heldCurrent(const std::shared_ptr<Run>&,const std::shared_ptr<const Verified>&,const QJsonObject&document);
}
