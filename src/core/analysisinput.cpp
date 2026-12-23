#include "analysisinput.h"
#include "videochannel.h"
#include "observationneed.h"
#include "../scopeevidence.h"
#include "../legacyscoped.h"
#include "../typedintent.h"
#include "../turnexecutioncontract.h"
#include "editplan.h"
#include <QUrl>
#include <algorithm>

bool officialVisionModel(const QJsonObject &connection) {
    if (connection["kind"] != "api") return false;
    if (VideoChannel::route(connection) == "openai_video") return true;
    static const QSet<QString> hosts{"api.xiaomimimo.com", "token-plan-cn.xiaomimimo.com", "token-plan-sgp.xiaomimimo.com",
                                     "token-plan-ams.xiaomimimo.com"};
    static const QSet<QString> models{"mimo-v2.6-flash", "mimo-v2.6-pro", "mimo-v2.6-pro-ultraspeed"};
    const QUrl endpoint(connection["endpoint"].toString());
    return endpoint.scheme() == "https" && hosts.contains(endpoint.host().toLower()) &&
        models.contains(connection["model"].toString().toLower());
}

bool usesSourceLibrary(const QJsonObject &job, bool hasTimelinePicture) {
    if (job.value("filmVersion")==1) return job.value("filmFromBin").toBool();
    const auto prompt = job["prompt"].toString();
    const bool contentRead=TypedIntent::readOnlyRequest(prompt)&&TypedIntent::readNeedsContent(prompt);
    auto scopeText=prompt;
    if(contentRead){
        // Quoted on-screen/spoken words are evidence, never a scope request.
        static const QRegularExpression literal(QStringLiteral(R"re(「[^」]*」|“[^”]*”|"[^"]*"|『[^』]*』)re"));
        scopeText.replace(literal,QStringLiteral(" 引文 "));
    }
    if (job["nameFromContent"].toBool() || job["manualContinuation"].toBool() ||
        scopeText.contains("只看时间线") || scopeText.contains("只用时间线") || scopeText.contains("不要用素材库"))
        return false;
    if (hasTimelinePicture&&contentRead) {
        // Asking what was heard/seen in the existing draft must not analyze
        // unplaced library files. Explicit exclusion wins over conflicting
        // mentions, and only actual positive library scope expands analysis.
        static const QRegularExpression exclusion(QStringLiteral(
            R"((?:不要|别|不用|无需|不必|不)(?:再|去|实际|主动|自动|额外)?(?:读|读取|看|查看|分析|检查|扫描|处理|用|碰|访问|打开)[^，。；！？;!?\n]{0,12}(?:素材库|未(?:使用|放入|用|上轨|置入)素材|其他素材|全部素材|所有素材|所有原片|全部原片))"));
        if(exclusion.match(scopeText).hasMatch())return false;
        return EditOutcome::any(scopeText,{"素材库","全部素材","所有素材","每个素材","每段素材","每条素材","所有原片","全部原片"});
    }
    if (scopeText.contains("素材库") || scopeText.contains("从素材里") || scopeText.contains("选材") ||
        scopeText.contains("可用素材") || scopeText.contains("挑素材")) return true;
    if (hasTimelinePicture)
        return (job["sourceStudy"].toBool() || EditPlan::montage(prompt)) && !prompt.contains("当前时间线") &&
            !prompt.contains("选中的") && !prompt.contains("当前视频") && !prompt.contains("这段视频");
    static const QRegularExpression sourceWork(QStringLiteral(
        R"(素材|画面|镜头|短片|短视频|高光|成片|剪辑|混剪|挑片|选片|配音|旁白|解说)"));
    return job["sourceStudy"].toBool() || EditPlan::montage(prompt) || sourceWork.match(prompt).hasMatch();
}

// Frame analysis is essential for choosing content or understanding what is said,
// but not for already-bound timeline metadata edits or editor-operation help.
// This is an analysis-routing decision only: never grants any edit authority;
// the original send-time/target/snapshot/command/receipt guards still apply.
bool metadataOnlyTimelineRequest(const QJsonObject &job,const QJsonObject &document) {
    const auto pid=job["projectId"].toString(), prompt=job["prompt"].toString().trimmed();
    if (pid.isEmpty() || job["scope"]!=pid || document["id"]!=pid || prompt.isEmpty()) return false;
    const auto cert=job.value("turnExecutionContract").toObject();
    if(TurnExecutionContract::noMedia(cert)&&TurnExecutionContract::documentCurrent(cert,document)&&
       cert.value("ownerHash")==ScopeEvidence::promptHash(prompt)&&!job.value("creativeIntentKey").isString()&&
       !job.value("providerWholeScopeAtSend").isObject()&&!job.value("retryBinding").isObject()&&
       !job["analysisOnly"].toBool()&&!job["nameFromContent"].toBool()&&!job["manager"].toBool()&&!job["batch"].toBool()&&
       job["guides"].toArray().isEmpty()&&job["handling"].toArray().isEmpty()&&job["acceptedGuides"].toArray().isEmpty())return true;
    for (const auto *flag : {"analysisOnly","sourceStudy","creativeAuthority","creativeStudyOnly","nameFromContent","autoName","manager","batch",
                             "timelineRebuild","manualContinuation","checkingCompletion"})
        if (job.value(flag).toBool()) return false;
    if (!job["homeManagerId"].toString().isEmpty()) return false;
    for (const auto *field : {"sourcePaths","attachments","guides","acceptedGuides","handling"})
        if (!job.value(field).toArray().isEmpty()) return false;
    for (const auto *field : {"reviewRevision","executionFeedback","analysisRequest"})
        if (!job.value(field).toObject().isEmpty()) return false;
    if (job["timelineRebuildTarget"].isString()) return false;
    // A complete host-owned exact trim/split plan is pure timeline
    // geometry, even on the legacy external-provider route. The old lexical
    // allowance is not the authority for this plan. No stale/unbound source
    // or content-dependent operation can use this latch.
    const auto exact=job["scopeAtSend"].toObject();
    if(exact["exactLegacyRequired"].toBool()&&!job.contains("typedIntentKey")&&!job.contains("creativeIntentKey")&&
        ScopeEvidence::matches(exact,pid,job["messageId"].toString(),prompt,document)&&
        LegacyScoped::beforeMatches(exact,document,prompt))return true;
    // "成片" may set the old sceneNarration heuristic even for a strictly pure
    // export. The whole-instruction export-only classifier is more exact.
    if (EditRequest::exportOnly(prompt)) return true;
    // A strict consultation lacking independent present source necessity
    // is no permission to decode all placed footage. The host may answer
    // from document state or abstain without pretending to know source facts.
    if(ObservationNeed::strict()&&TypedIntent::readOnlyRequest(prompt)&&!ObservationNeed::hasSource(prompt))
        return true;
    if (job["sceneNarration"].toBool()) return false;
    // Already authorized project management uses library/document identities,
    // not the picture inside those documents. Host still revalidates authority.
    if (job["localProjectAtSend"].isObject()) return true;
    // Independently classified current document queries and operator help
    // don't hash, decode or transcribe sources.
    if (ObservationNeed::strict()&&ObservationNeed::knownNonSource(prompt)) return true;

    auto wording=prompt;
    static const QRegularExpression literal(QStringLiteral(R"re(「[^」]*」|“[^”]*”|"[^"]*"|『[^』]*』)re"));
    wording.replace(literal,QStringLiteral(" 引文 "));
    // Deliberately conservative: judging suitability/meaning, choosing content,
    // factual or spoken material, and general film-style requests need evidence.
    if (EditOutcome::any(wording,{"会不会","是否合适","合适","合理","必要信息","关键信息","损失","内容是什么","讲什么",
            "说了什么","台词","原话","内容完整","事实","有用","精彩","最好看","关键画面","选材","挑选","挑出",
            "电影感","故事","剧情","选择哪","哪段","哪一段","哪一个镜头","挑哪","删哪个","是否应该","应不应该","该不该","有什么信息","重要","识别","听写","转录","分析画面","检查画面","理解画面","检测","质量","效果如何"}))
        return false;
    const auto req=ScopeEvidence::inspect(prompt,!document["clips"].toArray().isEmpty());
    if (!req.action) {
        if (req.readOnly && !EditOutcome::localHowTo(prompt).isEmpty()) return true;
        static const QRegularExpression hold(QStringLiteral(
            R"(^(?:第[0-9０-９零〇一二两三四五六七八九十百]+(?:个|段|条|行)(?:视频|片段|原声|原音|声音|字幕|音轨)?|当前片段|这个视频)?(?:先)?(?:不用|不要|别|不必)(?:静音|删除|删掉|移除|改动|修改)[。！!\s]*$)"));
        return hold.match(prompt).hasMatch();
    }
    const auto binding=job["scopeAtSend"].toObject();
    const auto reference=binding["referenceTarget"].toString();
    if (!req.scoped || req.explicitNew || !req.action ||
        !ScopeEvidence::matches(binding,pid,job["messageId"].toString(),prompt,document)) return false;
    const auto allowed=ScopeEvidence::legacyAllowances(document,prompt,reference);
    if (!allowed.isEmpty()) {
        // A direction-only trim deliberately leaves the edit point to content
        // judgment. A stable target does not make "too long / quicker pace"
        // pure metadata: retain real observations for that creative choice.
        const bool needsSubrangeJudgment=std::any_of(allowed.cbegin(),allowed.cend(),
            [](const auto&operation){return operation.type=="trim"&&operation.duration<=0;});
        return !needsSubrangeJudgment;
    }
    // Explicit existing-caption literal changes only; no transcription or new
    // text generation. The legacy/typed command guards can still decline.
    if (req.existingCaption && req.effects==QSet<QString>{"caption"} && literal.match(prompt).hasMatch()) {
        const auto targets=ScopeEvidence::targets(document,req,false);
        return targets.size()==1 && !ScopeEvidence::targets(document,req,true).contains(*targets.begin());
    }
    return false;
}
