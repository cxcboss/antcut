#pragma once
#include "providerturnaliascodec.h"
#include "turnexecutioncontract.h"

// The first real transport tranche is strictly no-source, bounded current
// timeline editing. Identity remapping never substitutes for owner authority.
// Other legacy routes remain untouched while this experimental flag is off.
namespace ProviderGenericAliasPilot {
inline bool enabled(){return qEnvironmentVariableIntValue("ANTCUT_PROVIDER_GENERIC_ALIAS_ENABLE")==1;}
inline QList<ScopeEvidence::LegacyAllowance> authority(const QJsonObject&job,const QJsonObject&doc,
                                                       const QJsonObject&owner) {
    const auto p=job.value("prompt").toString();const auto turn=job.value("turnExecutionContract").toObject();
    const auto binding=job.value("scopeAtSend").toObject();const auto pid=doc.value("id").toString();
    if(pid.isEmpty()||job.value("scope")!=pid||job.value("projectId")!=pid||doc.value("clips").toArray().isEmpty()||
       job.value("stage")!="plan"||!job.value("requiresTimelineEdit").toBool()||job.value("adviceOnly").toBool()||
       job.value("verifiedEditing").toBool()||binding.value("exactLegacyRequired").toBool()||
       binding.value("ownerLocatorRefusal").toBool()||
       !TurnExecutionContract::presentEdit(turn)||!TurnExecutionContract::identity(turn,job,owner)||
       !TurnExecutionContract::documentCurrent(turn,doc)||
       !ScopeEvidence::matches(binding,pid,job.value("messageId").toString(),p,doc))return {};
    for(auto k:{"sourceStudy","timelineRebuild","sceneNarration","wantsExport","exportOnlyIntent","manualContinuation","manager","batch",
                "analysisOnly","manualTechnical","nameFromContent","checkingCompletion","adviceOnly"})
        if(job.value(k).toBool())return {};
    for(auto k:{"commands","analysis","sourcePaths","attachments","guides","handling","acceptedGuides","scopeBoundSteps","verifiedSteps"})
        if(!job.value(k).toArray().isEmpty())return {};
    for(auto k:{"retryBinding","reviewRevision","executionFeedback","homeChildBasis","providerWholeScopeAtSend"})
        if(job.value(k).isObject())return {};
    const auto projectRoute=job.value("ownerProjectRoute").toObject();
    if(!projectRoute.isEmpty()&&(projectRoute.value("switched").toBool()||projectRoute.value("target")!=pid))return {};
    if(job.value("typedIntentKey").isString()||job.value("creativeIntentKey").isString()||
       job.value("planFeedback").isString()||job.value("planValidationAttempts").toInteger()!=0)return {};
    const auto scope=ScopeEvidence::inspect(p,true);const auto reference=binding.value("referenceTarget").toString();
    auto targets=ScopeEvidence::targets(doc,scope,false);
    const auto held=ScopeEvidence::targets(doc,scope,true);
    if(targets.isEmpty()&&!reference.isEmpty()&&(scope.historical||scope.currentObject))targets.insert(reference);
    if(!scope.scoped||!scope.action||scope.readOnly||scope.explicitNew||targets.isEmpty())return {};
    const auto allowed=ScopeEvidence::legacyAllowances(doc,p,reference);
    if(allowed.isEmpty()||allowed.size()!=targets.size())return {};
    for(const auto&a:allowed)if(!targets.contains(a.clipId)||held.contains(a.clipId)||
        !QStringList{"remove","volume","trim"}.contains(a.type))return {};
    return allowed;
}
inline QJsonObject connection(const QJsonObject&cfg){
    if(cfg.value("kind")!="api"||!cfg.value("endpoint").isString()||!cfg.value("model").isString())return {};
    const auto endpoint=cfg.value("endpoint").toString(),model=cfg.value("model").toString();
    const QUrl u(endpoint);
    if(endpoint.size()>2048||endpoint!=endpoint.trimmed()||!u.isValid()||u.host().isEmpty()||
       !u.userName().isEmpty()||!u.password().isEmpty()||u.hasQuery()||u.hasFragment()||
       (u.scheme()!="https"&&(u.scheme()!="http"||!QStringList{"127.0.0.1","localhost","::1"}.contains(u.host().toLower())))||
       model.size()>128||!QRegularExpression("^[A-Za-z0-9._:/-]+$").match(model).hasMatch())return {};
    QJsonObject c{{"kind","api"},{"endpoint",endpoint},{"model",model}};
    if(cfg.contains("apiKey")){
        const auto key=cfg.value("apiKey").toString();
        if(!cfg.value("apiKey").isString()||key.size()>4096||key.contains(QChar(0))||key.contains('\n')||key.contains('\r'))return {};
        c["apiKey"]=key;
    }
    return c;
}
// The old broad projection can have incidental local metadata (caption
// styles, null legacy relationships, library hints). This explicitly scoped
// mute/trim/remove route needs only actual topology and the already authorized
// target rows. Never repair or replace an identity from model input.
inline QJsonObject minimalPayload(const QJsonObject&authorized,const QJsonObject&doc,
                                  const QList<ScopeEvidence::LegacyAllowance>&allowed){
    const auto project=authorized.value("project").toObject();
    if(project.value("id")!=doc.value("id")||project.value("revision")!=doc.value("revision")||
       !authorized.value("prompt").isString()||!authorized.value("analysis").toArray().isEmpty()||
       allowed.isEmpty())return {};
    for(auto k:{"typedIntentContract","dialogueContract","readEvidence","creativeStudyOnly","reviewRevision"})
        if(authorized.contains(k))return {};
    QSet<QString> targets,found,assetsNeeded,emitted;
    for(const auto&a:allowed)targets.insert(a.clipId);
    QJsonArray clips,assets;
    for(auto v:project.value("clips").toArray()){
        const auto row=v.toObject();const auto id=row.value("id").toString();
        const auto actual=ScopeEvidence::referenceRow(doc,id);
        if(id.isEmpty()||actual.isEmpty()||emitted.contains(id))return {};
        emitted.insert(id);
        auto part=ProviderRequest::fields(row,{"id","editRef","track","startMs","durationMs","videoLaneOrder","disabled"});
        for(auto k:{"track","startMs","durationMs","videoLaneOrder","disabled"})
            if(part.contains(k)&&part.value(k)!=actual.value(k))return {};
        if(targets.contains(id)){
            found.insert(id);
            for(auto k:{"inMs","volume","speed","sourceDurationMs","audioDetached"}){
                if(row.contains(k)&&row.value(k)!=actual.value(k))return {};
                if(row.contains(k)&&!row.value(k).isNull())part[k]=row.value(k);
            }
            const auto aid=row.value("assetId").toString();
            if(!aid.isEmpty()){
                if(row.value("assetId")!=actual.value("assetId"))return {};
                part["assetId"]=aid;assetsNeeded.insert(aid);
            }
        }
        clips.append(part);
    }
    if(found!=targets)return {};
    emitted.clear();
    for(auto v:project.value("assets").toArray()){
        const auto row=v.toObject();const auto id=row.value("id").toString();
        if(!assetsNeeded.contains(id))continue;
        if(emitted.contains(id))return {};
        emitted.insert(id);
        auto part=ProviderRequest::fields(row,{"id","editRef","kind","durationMs","hasAudio","sourceAvailable","name"});
        assets.append(part);
    }
    if(emitted!=assetsNeeded)return {};
    auto p=ProviderRequest::fields(project,{"id","revision","width","height","fps"});
    p["clips"]=clips;p["assets"]=assets;
    QJsonObject result{{"prompt",authorized.value("prompt")},{"project",p},{"executionMode","plan"},{"requiresTimelineEdit",true}};
    // The immutable owner locator, not incidental ambient selection, owns a
    // target. Existing scoped topology remains enough to locate ordinals.
    if(authorized.value("selectedClipId").isString()&&targets.contains(authorized.value("selectedClipId").toString()))
        result["selectedClipId"]=authorized.value("selectedClipId");
    return result;
}
inline bool noMediaPayload(const QJsonObject&payload){
    using namespace ProviderTurnAliasCodec;
    const auto bools=words("sourceStudy timelineRebuild sourceVoiceRequested pendingExport manualContinuation creativeAuthority");
    if(!keys(payload,joined(words("version dispatch prompt project selectedClipId selectedClipIds requiresTimelineEdit executionMode playheadMs"),bools),
        words("version dispatch prompt project"))||payload.value("version")!=1||
       (payload.contains("executionMode")&&payload.value("executionMode")!="plan")||
       (payload.contains("requiresTimelineEdit")&&payload.value("requiresTimelineEdit")!=true))return false;
    for(const auto&k:bools)if(payload.contains(k)&&payload.value(k)!=false)return false;
    return true;
}
inline QJsonObject helperRequest(const QJsonObject&payload,const QJsonObject&cfg,const QString&progress){
    const auto c=connection(cfg);
    if(c.isEmpty()||!noMediaPayload(payload)||!QRegularExpression("^d[0-9a-f]{32}$").match(payload.value("dispatch").toString()).hasMatch())return {};
    const auto envelope=ProviderRequest::envelope(payload);
    if(!envelope)return {};
    QJsonObject r{{"op","opaqueGenericPlan"},{"providerEnvelope",envelope.envelope},{"connection",c},
        {"plannerRoute",QJsonObject{{"version",1},{"kind","api"},{"endpoint",c.value("endpoint")},
            {"model",c.value("model")},{"dispatch",payload.value("dispatch")}}}};
    if(!progress.isEmpty())r["progressToken"]=progress;
    return r;
}
// Strict independent per-clause owner authority. Normal backend shadow,
// native transaction, receipt and outcome validation still run afterwards.
inline bool allows(const QJsonObject&proposal,const QList<ScopeEvidence::LegacyAllowance>&allowed,const QJsonObject&doc){
    using namespace ProviderTurnAliasCodec;
    if(proposal.contains("completionCheck")||proposal.contains("suggestedProjectName"))return false;
    const auto list=proposal.value("commands").toArray();if(allowed.isEmpty()||list.size()!=allowed.size())return false;
    for(qsizetype i=0;i<list.size();++i){
        const auto c=list.at(i).toObject();const auto a=allowed.at(i);
        if(c.value("type")!=a.type||c.value("clipId")!=a.clipId)return false;
        const auto row=ScopeEvidence::referenceRow(doc,a.clipId);
        if(row.isEmpty())return false;
        if(a.type=="volume"){
            if(!keys(c,words("type clipId volume"),words("type clipId volume"))||!c.value("volume").isDouble()||c.value("volume")!=0)return false;
        }else if(a.type=="remove"){
            if(!keys(c,words("type clipId ripple"),words("type clipId"))||(c.contains("ripple")&&c.value("ripple")!=false))return false;
        }else if(a.type=="trim"){
            if(!keys(c,words("type clipId inMs durationMs"),words("type clipId inMs durationMs")))return false;
            const auto start=row.value("inMs").toInteger(-1),length=row.value("durationMs").toInteger(-1);
            const auto in=c.value("inMs").toInteger(-1),n=c.value("durationMs").toInteger(-1);
            if(start<0||length<=0||start>2147483647LL||length>2147483647LL||row.value("speed").toDouble(1)!=1||
               row.value("sourceDurationMs").toInteger(length)!=length||row.value("audioDetached").toBool()||
               in<start||n<=0||n>=length||in>start+length||n>start+length-in||
               (a.duration>0?n!=a.duration:n<qMin<qint64>(250,length-1)))return false;
        }else return false;
    }
    return true;
}
} // namespace ProviderGenericAliasPilot
