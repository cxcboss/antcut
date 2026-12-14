#pragma once
#include "providergenericaliaspilot.h"
#include "providerfinalegressguard.h"

// Single certified current occurrence, one source-clock interval, and one
// finite trim. This route cannot mint an owner locator or a media grant.
// No native fallback when the directional opaque profile is claimed.
namespace ProviderDirectionalAlias {
using namespace ProviderTurnAliasCodec;
inline bool enabled(){return qEnvironmentVariableIntValue("ANTCUT_PROVIDER_DIRECTIONAL_ALIAS_ENABLE")==1;}
inline bool eligible(const QJsonObject&job,const QJsonObject&doc,const QJsonObject&owner){
    const auto turn=job.value("turnExecutionContract").toObject(),cert=job.value("sourceScopeCertificate").toObject();
    const auto pid=doc.value("id");
    if(!pid.isString()||job.value("scope")!=pid||job.value("projectId")!=pid||job.value("stage")!="plan"||
       !job.value("requiresTimelineEdit").toBool()||!SourceScope::finiteDirectional(cert,turn)||
       !SourceScope::finiteCurrent(cert,turn,job,owner,doc)||
       job.value("scopeAtSend").toObject().value("exactLegacyRequired").toBool()||
       job.value("planValidationAttempts").toInteger()!=0)return false;
    for(auto k:{"typedIntentKey","creativeIntentKey","retryBinding","reviewRevision","homeChildBasis","providerWholeScopeAtSend","executionFeedback"})
        if(job.value(k).isObject()||job.value(k).isString())return false;
    for(auto k:{"wantsExport","exportOnlyIntent","manualContinuation","manager","batch","analysisOnly","adviceOnly","checkingCompletion","verifiedEditing"})
        if(job.value(k).toBool())return false;
    for(auto k:{"commands","sourcePaths","attachments","guides","handling","acceptedGuides","scopeBoundSteps","verifiedSteps"})
        if(!job.value(k).toArray().isEmpty())return false;
    return true;
}
inline bool integer(const QJsonValue&v,qint64 min,qint64 max=2147483647LL){
    return v.isDouble()&&v.toInteger(-1)>=min&&v.toInteger(-1)<=max&&v.toDouble()==double(v.toInteger(-1));
}
inline QJsonObject only(const QJsonObject&authorized,const QJsonObject&doc,const QJsonObject&cert){
    if(!keys(authorized,words("prompt executionMode requiresTimelineEdit sourceStudy project analysis"),
                         words("prompt executionMode requiresTimelineEdit sourceStudy project analysis"))||
       authorized.value("executionMode")!="plan"||authorized.value("requiresTimelineEdit")!=true||authorized.value("sourceStudy")!=false)return {};
    const auto p=authorized.value("project").toObject();
    if(!keys(p,words("id revision fps clips assets"),words("id revision clips assets"))||
       p.value("id")!=doc.value("id")||p.value("revision")!=doc.value("revision")||
       p.value("clips").toArray().size()!=1||p.value("assets").toArray().size()!=1||authorized.value("analysis").toArray().size()!=1)return {};
    auto c=p.value("clips").toArray().first().toObject(),a=p.value("assets").toArray().first().toObject();
    const auto rid=cert.value("rowId").toString(),aid=c.value("assetId").toString();
    const auto row=ScopeEvidence::referenceRow(doc,rid);
    const auto actualAsset=ReadEvidence::findAsset(doc,aid);
    if(!keys(c,words("id assetId track videoLane startMs inMs durationMs sourceDurationMs speed editRef"),
               words("id assetId track startMs inMs durationMs"))||
       !keys(a,words("id kind durationMs editRef sourceAvailable"),words("id kind durationMs sourceAvailable"))||
       c.value("id")!=rid||a.value("id")!=aid||row.isEmpty()||actualAsset.isEmpty()||
       c.value("track")!="video"||!c.value("videoLane").toString().isEmpty()||a.value("kind")!="video"||a.value("sourceAvailable")!=true||
       c.value("speed").toDouble(1)!=1||!integer(c.value("startMs"),0)||!integer(c.value("inMs"),0)||
       !integer(c.value("durationMs"),2)||!integer(a.value("durationMs"),1))return {};
    for(auto k:{"assetId","track","startMs","inMs","durationMs","sourceDurationMs","speed","videoLane"})
        if(c.contains(k)&&c.value(k)!=row.value(k))return {};
    if(a.value("durationMs")!=actualAsset.value("durationMs"))return {};
    const auto start=c.value("inMs").toInteger(),len=c.value("durationMs").toInteger();
    if(c.value("sourceDurationMs").toInteger(len)!=len||start+len>a.value("durationMs").toInteger())return {};
    const auto range=QJsonArray{QJsonObject{{"startMs",start},{"endMs",start+len}}};
    if(cert.value("ranges")!=QJsonObject{{aid,range}})return {};
    const auto analysis=authorized.value("analysis").toArray().first().toObject();
    if(!keys(analysis,words("assetId cached sourceRanges analysis"),words("assetId sourceRanges analysis"))||
       analysis.value("assetId")!=aid||analysis.value("sourceRanges")!=range)return {};
    const auto data=analysis.value("analysis").toObject();
    if(!keys(data,words("durationMs hasAudio source visualTextEvidenceVersion nativeVisualEvidenceVersion segments"),
                  words("nativeVisualEvidenceVersion segments"))||data.value("nativeVisualEvidenceVersion")!=1||
       !data.value("segments").isArray()||data.value("segments").toArray().isEmpty()||data.value("segments").toArray().size()>8192)return {};
    QJsonArray frames;
    for(auto v:data.value("segments").toArray()){
        const auto f=v.toObject();
        if(!v.isObject()||!integer(f.value("startMs"),start)||!integer(f.value("endMs"),start+1)||
           !integer(f.value("sampleMs"),start)||f.value("endMs").toInteger()>start+len||
           f.value("sampleMs").toInteger()<f.value("startMs").toInteger()||
           f.value("sampleMs").toInteger()>=f.value("endMs").toInteger()||!NativeVisualEvidence::knownTone(f.value("tone").toString()))return {};
        // Actual observation data only; never remote-enriched text/OCR.
        auto out=ProviderRequest::fields(f,{"startMs","endMs","sampleMs","tone","localDescription"},512);
        frames.append(out);
    }
    c=ProviderRequest::fields(c,{"id","assetId","track","startMs","inMs","durationMs"});
    a=ProviderRequest::fields(a,{"id","kind","durationMs","sourceAvailable"});
    const QJsonObject project{{"id",p.value("id")},{"revision",p.value("revision")},{"clips",QJsonArray{c}},{"assets",QJsonArray{a}}};
    const QJsonObject evidence{{"assetId",aid},{"sourceRanges",range},
        {"analysis",QJsonObject{{"nativeVisualEvidenceVersion",1},{"segments",frames}}}};
    return {{"prompt",authorized.value("prompt")},{"executionMode","plan"},{"requiresTimelineEdit",true},{"sourceStudy",false},
        {"project",project},{"analysis",QJsonArray{evidence}}};
}
inline QJsonObject helperRequest(const QJsonObject&payload,const QJsonObject&cfg,const QString&progress){
    const auto c=ProviderGenericAliasPilot::connection(cfg);
    if(c.isEmpty()||!keys(payload,words("version dispatch prompt executionMode requiresTimelineEdit sourceStudy project analysis"),
                                  words("version dispatch prompt executionMode requiresTimelineEdit sourceStudy project analysis"))||
       !QRegularExpression("^d[0-9a-f]{32}$").match(payload.value("dispatch").toString()).hasMatch())return {};
    const auto envelope=ProviderRequest::envelope(payload);if(!envelope)return {};
    return {{"op","opaqueDirectionalPlan"},{"providerEnvelope",envelope.envelope},{"connection",c},
        {"plannerRoute",QJsonObject{{"version",1},{"kind","api"},{"endpoint",c.value("endpoint")},
            {"model",c.value("model")},{"dispatch",payload.value("dispatch")}}},{"progressToken",progress}};
}
inline bool allows(const QJsonObject&proposal,const QJsonObject&cert,const QJsonObject&doc){
    if(!keys(proposal,words("reply commands"),words("reply commands"))||!proposal.value("commands").isArray())return false;
    const auto commands=proposal.value("commands").toArray();if(commands.isEmpty())return true;
    if(commands.size()!=1)return false;
    const auto cmd=commands.first().toObject(); const auto rid=cert.value("rowId").toString();
    const auto row=ScopeEvidence::referenceRow(doc,rid);
    if(row.isEmpty()||!keys(cmd,words("type clipId inMs durationMs"),words("type clipId inMs durationMs"))||
       cmd.value("type")!="trim"||cmd.value("clipId")!=rid||
       !integer(cmd.value("inMs"),0)||!integer(cmd.value("durationMs"),1))return false;
    const auto in=row.value("inMs").toInteger(-1),len=row.value("durationMs").toInteger(-1);
    const auto start=cmd.value("inMs").toInteger(),duration=cmd.value("durationMs").toInteger();
    return in>=0&&len>1&&start>=in&&duration<len&&start+duration<=in+len&&
        duration>=qMin<qint64>(250,len-1);
}
}
