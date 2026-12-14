#pragma once
#include "core/store.h"
#include "projectroute.h"
#include "scopeevidence.h"
#include "turnexecutioncontract.h"

// A user steering a not-yet-admitted ordinary plan owns a new independent
// turn. These checks route only; they never authorize a new edit themselves.
namespace GuidanceLifecycle {
inline bool plainUnwritten(const Store&db,const QJsonObject&job){
    const auto id=job.value("id").toString(),pid=job.value("scope").toString();
    if(id.isEmpty()||pid.isEmpty()||pid=="home"||job.value("projectId")!=pid||job.value("stage")!="plan"||
       job.value("status")!="running"||job.value("guides").toArray().isEmpty()||
       job.value("manager").toBool()||job.value("batch").toBool()||job.value("analysisOnly").toBool()||
       job.value("nameFromContent").toBool()||job.value("wantsExport").toBool()||job.value("sourceStudy").toBool()||
       job.value("savedTimelineEdit").toBool()||job.value("handlingGuides").toBool()||job.value("checkingCompletion").toBool()||
       db.hasRoundEdits(pid,id))return false;
    // Typed, isolated, whole-source and selected-style contracts must use
    // their own recovery rules. No accepted or partly saved legacy plan may
    // be superseded by this zero-write path.
    for(auto k:{"typedIntentKey","creativeIntentKey","providerWholeScopeAtSend","selectedStyleProof","timelineRebuildTarget",
                "retryBinding","localProjectAtSend","localProjectCommand","reviewRevision","manualContinuation"})
        if(job.contains(k)&&!job.value(k).isNull()&&job.value(k)!=false)return false;
    for(auto k:{"commands","verifiedSteps","scopeBoundSteps","analysis","sourcePaths","attachments","handling","acceptedGuides"})
        if(!job.value(k).toArray().isEmpty())return false;
    const auto turn=job.value("turnExecutionContract").toObject();
    return TurnExecutionContract::presentEdit(turn)&&!TurnExecutionContract::selectedStyle(turn)&&
        !TurnExecutionContract::directional(turn);
}
inline bool originalCurrent(const Store&db,const QJsonObject&job,const QJsonObject&doc){
    const auto pid=job.value("scope").toString(),turn=job.value("messageId").toString();
    const auto owner=db.get("chat/"+pid,turn),cert=job.value("turnExecutionContract").toObject();
    return owner.value("status")=="running"&&ProjectRoute::jobValid(db,job)&&
        TurnExecutionContract::identity(cert,job,owner)&&TurnExecutionContract::documentCurrent(cert,doc);
}
inline bool emptyMaterial(const QJsonObject&doc){
    return doc.value("clips").toArray().isEmpty()&&doc.value("assets").toArray().isEmpty();
}
inline bool independentGuide(const Store&db,const QJsonObject&guide,const QJsonObject&message,
                             const QJsonObject&doc,const QString&pid){
    const auto mid=guide.value("id").toString(),text=guide.value("text").toString();
    if(mid.isEmpty()||text.isEmpty()||text.size()>4096||guide.value("scope")!=pid||doc.value("id")!=pid||
       message.value("id")!=mid||message.value("role")!="user"||message.value("status")!="steering"||
       message.value("text")!=text||!guide.value("attachments").toArray().isEmpty()||
       !message.value("attachments").toArray().isEmpty()||!ProjectRoute::messageValid(db,pid,message,true)||
       message.value("ownerProjectRoute").toObject().value("switched").toBool())return false;
    for(auto k:{"selectedClipId","selectedClipIds","playheadMs"})
        if(guide.value(k)!=message.value(k))return false;
    for(auto k:{"typedIntentKey","creativeIntentKey","providerWholeScopeAtSend","localProjectAtSend","retryBinding",
                "selectedStyleProof","rawUserText","earlyGuides"})
        if(message.contains(k)&&!message.value(k).isNull())return false;
    const auto cert=message.value("turnExecutionContract").toObject();
    const QJsonObject ownerJob{{"scope",pid},{"messageId",mid},{"prompt",text}};
    if(!TurnExecutionContract::presentEdit(cert)||TurnExecutionContract::selectedStyle(cert)||
       TurnExecutionContract::directional(cert)||!TurnExecutionContract::identity(cert,ownerJob,message)||
       !TurnExecutionContract::documentCurrent(cert,doc))return false;
    // An empty project may need a local question. For actual media, only a
    // precise independently native-bound finite instruction is admitted.
    // No guide can inherit the older turn's broad creative authority.
    if(emptyMaterial(doc))return true;
    const auto binding=message.value("scopeAtSend").toObject();
    return binding.value("exactLegacyRequired").toBool()&&binding.value("exactLegacyPlan").isObject()&&
        ScopeEvidence::matches(binding,pid,mid,text,doc);
}
inline bool detachedCurrent(const Store&db,const QJsonObject&job,const QJsonObject&doc){
    const auto marker=job.value("detachedGuidance").toObject();
    const auto pid=job.value("scope").toString(),mid=job.value("messageId").toString();
    const auto owner=db.get("chat/"+pid,mid),cert=job.value("turnExecutionContract").toObject();
    const auto oldId=marker.value("originJob").toString();
    const auto old=db.get("jobs",oldId);
    if(marker.value("version")!=1||pid.isEmpty()||pid=="home"||mid.isEmpty()||oldId.isEmpty()||
       marker.value("projectId")!=pid||marker.value("guideId")!=mid||marker.value("ownerHash")!=ScopeEvidence::promptHash(job.value("prompt").toString())||
       marker.value("snapshotHash")!=ScopeEvidence::snapshotHash(doc)||marker.value("revision")!=doc.value("revision")||
       job.value("projectId")!=pid||doc.value("id")!=pid||job.value("connectionId")!=marker.value("connectionId")||
       owner.value("connectionId")!=marker.value("connectionId")||owner.value("detachedGuidance")!=marker||
       owner.value("status")!="running"||!old.value("detachedGuidanceReceipts").toArray().contains(marker)||
       old.value("scope")!=pid||old.value("projectId")!=pid||old.value("status")!="awaiting_input"||
       db.hasRoundEdits(pid,oldId)||!db.applied("dialogue-terminal/"+oldId)||
       !TurnExecutionContract::identity(cert,job,owner)||!TurnExecutionContract::documentCurrent(cert,doc))return false;
    auto original=owner;original["status"]="steering";
    const auto guide=QJsonObject{{"id",mid},{"scope",pid},{"text",owner.value("text")},{"attachments",owner.value("attachments")},
        {"selectedClipId",owner.value("selectedClipId")},{"selectedClipIds",owner.value("selectedClipIds")},{"playheadMs",owner.value("playheadMs")}};
    bool retained=false;
    for(auto v:old.value("guides").toArray())retained|=v.toObject()==guide;
    return retained&&independentGuide(db,guide,original,doc,pid);
}
}
