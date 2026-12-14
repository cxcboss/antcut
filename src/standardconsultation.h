#pragma once
#include "providerfinalegressguard.h"
#include "providerturnaliascodec.h"
#include "ownerauthorityexclusive.h"
#include "consultationintent.h"

// Installed read-only purpose. Independent of the preview owner arbitration
// and discussion flags. No source observation or write grant is minted here.
namespace StandardConsultation {
inline constexpr int version=1;
inline constexpr const char* claimKey="standardConsultationAtSend";
inline constexpr const char* stage="standard_consultation";
using Kind=ConsultationIntent::Kind;
using ConsultationIntent::available;
using ConsultationIntent::inspect;
inline QJsonObject destination(const QJsonObject&config){
    return {{"id",config.value("id")},{"kind",config.value("kind")},
        {"endpoint",config.value("endpoint")},{"model",config.value("model")},
        {"authMode",config.value("authMode")},{"hasKey",config.value("hasKey")}};
}
inline QJsonObject freeze(const QJsonObject&owner,const QJsonObject&doc,const QJsonObject&config){
    const auto id=owner.value("id").toString(),pid=doc.value("id").toString(),prompt=owner.value("text").toString();
    const auto kind=inspect(prompt);
    const auto snapshot=ScopeEvidence::snapshotHash(doc);
    if(kind==Kind::Unclaimed||owner.value("role")!="user"||id.isEmpty()||pid.isEmpty()||snapshot.size()!=64||
       !doc.value("revision").isDouble()||owner.value("connectionId")!=config.value("id")||
       owner.value("requestedModel")!=config.value("model")||!owner.value("attachments").toArray().isEmpty())return {};
    const auto route=owner.value("ownerProjectRoute").toObject();
    if(route.isEmpty()||route.value("switched").toBool()||route.value("target")!=pid||route.value("turnId")!=id)return {};
    return {{"version",version},{"kind",kind==Kind::Answer?QStringLiteral("answer"):QStringLiteral("clarify")},
        {"projectId",pid},{"messageId",id},{"revision",doc.value("revision")},{"snapshotHash",snapshot},
        {"ownerHash",ScopeEvidence::promptHash(prompt)},{"ownerRouteHash",ScopeEvidence::snapshotHash(route)},
        {"destinationHash",ScopeEvidence::snapshotHash(destination(config))}};
}
inline bool marked(const QJsonObject&job,const QJsonObject&owner){return job.contains(claimKey)||owner.contains(claimKey);}
inline bool current(const QJsonObject&job,const QJsonObject&owner,const QJsonObject&doc,const QJsonObject&config){
    const auto claim=job.value(claimKey).toObject();
    if(claim.isEmpty()||claim!=owner.value(claimKey)||claim!=freeze(owner,doc,config)||
       job.value("stage")!=stage||job.value("status")!="running"||owner.value("status")!="running"||
       job.value("ownerProjectRoute")!=owner.value("ownerProjectRoute")||
       job.value("scope")!=claim.value("projectId")||job.value("projectId")!=claim.value("projectId")||
       job.value("messageId")!=claim.value("messageId")||job.value("prompt")!=owner.value("text")||
       job.value("connectionId")!=config.value("id")||job.value("requestedModel")!=config.value("model")||
       !OwnerAuthorityExclusive::only(OwnerAuthorityExclusive::Family::None,job,owner))return false;
    for(auto key:{"typedIntentKey","creativeIntentKey","providerWholeScopeAtSend","sourceUnderstandingPlanAtSend","sourceScopeCertificate",
                  "readEvidenceScope","scopeAtSend","retryBinding","detachedGuidance","selectedStyleProof","currentTimelineEvidenceAtSend",
                  "sourceUnderstandingQueue","providerEnvelope","analysisRanges","readEvidence","manualContinuation","timelineRebuildTarget"})
        if((job.contains(key)&&!job.value(key).isNull())||(owner.contains(key)&&!owner.value(key).isNull()))return false;
    for(auto key:{"sourceStudy","sceneNarration","requiresTimelineEdit","wantsExport","verifiedEditing","autoName","manager","batch"})
        if(job.value(key).toBool())return false;
    for(auto key:{"analysis","commands","attachments","sourcePaths","guides","handling","acceptedGuides","verifiedSteps","scopeBoundSteps","managerRequests"})
        if(!job.value(key).toArray().isEmpty()||!owner.value(key).toArray().isEmpty())return false;
    return true;
}
inline QJsonObject payload(const QString&prompt){return {{"version",version},{"purpose","consultation"},{"prompt",prompt}};}
inline bool safeAnswer(const QString&text,const QJsonObject&doc,const QJsonObject&job){
    const auto markers=ProviderFinalEgressGuard::nativeMarkers(doc,job);
    if(text.trimmed().isEmpty()||text.size()>2200||!markers.bounded||
       ProviderFinalEgressGuard::inspectString(text,markers,false)!=ProviderFinalEgressGuard::Failure::None)return false;
    // Reject common misleading action/state forms. This lexical fence is
    // deliberately conservative and MUST NOT be represented as semantic
    // verification of every factual statement or quality of the advice.
    static const QRegularExpression falseClaims(QStringLiteral(
        R"((?:我|助手|本轮|刚才)(?:已经|已|刚刚)(?:帮你|为你|替你|给你)?[^。！？!？\n]{0,80}(?:完成|修改|剪辑|删除|静音|裁剪|导出|保存|分析|读取|查看|识别|生成|处理|确认)|(?:已经|已|刚刚)(?:为你|帮你|替你|将|把)[^。！？!?\n]{0,80}(?:完成|修改|剪辑|删除|静音|裁剪|导出|保存|分析|读取|查看|识别|生成|处理)|(?:草稿|项目|原片|时间线|成片|片段|视频|镜头|字幕|音轨|原声|声音)(?:现已|已经|已被|已|刚刚)(?:被|成功|全部)?(?:完成|修改|剪辑|删除|静音|裁剪|导出|保存|分析|读取|查看|识别|生成|处理|替换|调整)|(?:完成|修改|剪辑|删除|静音|裁剪|导出|保存|分析|读取|识别|生成|处理)(?:完毕|成功|好了|完成了)|(?:你的|您的|本次|当前)(?:草稿|项目|原片|视频|时间线)(?:目前|现在|已经)?(?:包含|共有|有[0-9一二两三四五六七八九十]|显示|呈现|已修改)|(?:倒数)?第[0-9０-９一二两三四五六七八九十百]+(?:段|条|个|行)(?:视频|镜头|片段|字幕|音轨|原声)?(?:里|中|上|画面上|原声中)?(?:现在|目前|确实|已经)?(?:有|包含|显示|呈现|出现|写着|说了|拍到)|(?:我|助手)(?:看到|听到|发现|识别出|确认了|观察到)[^。！？!?\n]{0,80}(?:视频|画面|原片|素材|镜头|音频|草稿|字幕)|(?:^|[。！？；;\n])\s*(?:已|已经|现已|刚刚)(?:完成|修改|剪辑|删除|静音|裁剪|导出|保存|分析|读取|查看|识别|生成|处理)|(?:我|助手)(?:帮你|为你|替你)[^。！？!?\n]{0,80}(?:完成|修改|剪辑|删除|静音|裁剪|导出|保存|分析|读取|查看|识别|生成|处理)(?:了|完毕|成功))"));
    return !falseClaims.match(text).hasMatch();
}
inline QString presentedAdvice(const QString&text){
    // Host, not provider, owns this scope label. It describes the actual
    // zero-effect/no-source route; the following text is unverified general
    // advice, not a native completion report or evidence-backed project fact.
    return QStringLiteral("一般剪辑建议（未查看素材，草稿未修改）\n")+text.trimmed().left(2100);
}
inline QJsonObject reply(const QByteArray&raw,const QJsonObject&doc,const QJsonObject&job){
    const auto o=ProviderTurnAliasCodec::strictRaw(raw);
    if(o.size()!=3||o.value("version")!=version)return {};
    const auto disposition=o.value("disposition").toString();
    const QString field=disposition=="answer"?QStringLiteral("advice"):disposition=="clarify"?QStringLiteral("question"):QString{};
    if(field.isEmpty()||!o.value(field).isString()||!safeAnswer(o.value(field).toString(),doc,job))return {};
    return o;
}
} // namespace StandardConsultation
