#pragma once
#include "recognizedcreativeowner.h"

// Source-only pilot kernel. No worker, provider transport, permission or
// native write. The existing owner/whole/source/receipt gates must still
// independently qualify the actual planner. A response is only advisory.
namespace PromptCreativeInterpretation {
namespace P=ProviderWholeScope;
namespace K=RecognizedCreativeContract;
namespace S=SourceUnderstandingPlan;
inline constexpr auto flag="ANTCUT_PROMPT_CREATIVE_INTERPRETATION_ENABLE";
inline bool enabled(){return qEnvironmentVariableIntValue(flag)==1&&P::recognizedWholeRouteEnabled();}
inline const QSet<QString> fields{"pacing","order","count","duration","selection"};
struct Context {
    bool unswitched=false,emptySelection=false,noOtherAuthority=false,
         recognitionAuthorized=false,promptEgressAuthorized=false;
};
// Only subordinate delegation syntax, never the positive whole root. The
// nouns are a composable field grammar, not a catalog of film style prompts.
// No qualifiers/numbers/negations can disappear into a delegated field.
inline QSet<QString> delegation(const QString&raw){return CreativeOwnerDelegation::delegation(raw);}

inline QStringList markers(const QJsonObject&doc){
    QStringList m{doc.value("id").toString(),doc.value("name").toString()};
    for(auto v:doc.value("assets").toArray()){
        const auto a=v.toObject();for(auto k:{"id","path","name","fileName","contentId"})m.append(a.value(k).toString());
    }
    return m;
}
inline bool privatePrompt(const QString&raw,const QJsonObject&doc){
    // No asset metadata is exported; these local lexical checks only
    // deny. Free-form prose cannot prove absence of human-sensitive data;
    // explicit prompt-egress authorization remains mandatory.
    return SourceUnderstandingPlanProof::privatePrompt(raw,doc)||K::privateText(raw,markers(doc));
}
struct Admission {QJsonObject local,wire; explicit operator bool()const{return !local.isEmpty()&&!wire.isEmpty();}};
inline Admission compile(const QJsonObject&owner,const QJsonObject&doc,const QString&routeHash,const Context&context){
    if(!enabled()||!context.unswitched||!context.emptySelection||!context.noOtherAuthority||
       !context.recognitionAuthorized||!context.promptEgressAuthorized||!K::digest(routeHash)||
       owner.value("role")!="user"||owner.value("id").toString().isEmpty()||doc.value("id").toString().isEmpty()||
       !P::recognizedWholeDraft(doc)||!S::emptyDraft(doc)||
       !TimelineUnderstandingProjection::integer(doc.value("revision"),0,9007199254740990LL))return {};
    for(auto k:{"attachments","sourcePaths","retryBinding","typedIntentKey","creativeIntentKey","recognizedCreativeOwner",
                "recognizedWholeVisualAtSend","providerWholeScopeAtSend","sourceUnderstandingPlanAtSend","finiteTimingAtSend",
                "finiteArtifactAtSend","standardSingleEditAtSend","standardCompoundAtSend","standardConsultationAtSend","roleCompositionV2OwnerGrant"})
        if(owner.contains(k))return {};
    const auto raw=owner.value("text").toString();
    if(raw.isEmpty()||raw.size()>K::maxBrief||P::foreignActiveSource(raw)||privatePrompt(raw,doc))return {};
    const auto d=P::delegatedPurpose(raw);
    if(!d||!K::safeText(d.goal,markers(doc)))return {};
    const auto cells=d.cells;const auto parsed=d.parsed;
    const auto spec=d.whole.constraints;
    const auto goal=d.goal;
    QJsonObject ranges;
    for(auto v:doc.value("assets").toArray()){
        const auto a=v.toObject();if(!Edit::isImportedAsset(a))continue;
        if(a.value("kind")=="image")return {};
        if(a.value("kind")!="video")continue;
        const auto id=a.value("id").toString();qint64 n;
        if(id.isEmpty()||ranges.contains(id)||!K::digest(a.value("contentId"))||
           !MultimodalEvidence::number(a.value("durationMs"),n)||n<=0)return {};
        ranges[id]=QJsonArray{QJsonObject{{"startMs",0},{"endMs",n}}};
    }
    if(!SourceUnderstandingPlanProof::boundedSourceCount(ranges.size()))return {};
    auto hard=spec;
    if(hard.contains("importedSourceCount")&&hard.value("importedSourceCount")!=ranges.size())return {};
    hard["importedSourceCount"]=ranges.size();
    hard=WholePurpose::bind(hard,doc,ranges,false);if(hard.isEmpty())return {};
    hard["observedRanges"]=ranges;
    hard=K::closedHardSpec(hard,doc,ranges);if(hard.isEmpty())return {};
    // Entire nondelegated hard authority is kept privately. Raw owner text
    // is the ONLY dynamic wire field; no document/revision/asset metadata,
    // internal hashes, path, history, process ID or source observations.
    // Cells were sorted by owner span then field for stable recomputation.
    return {{{"version",1},{"project",doc.value("id")},{"turn",owner.value("id")},{"revision",doc.value("revision")},
        {"ownerHash",ScopeEvidence::promptHash(raw)},{"beforeHash",ScopeEvidence::snapshotHash(doc)},{"routeHash",routeHash},
        {"astHash",ScopeEvidence::snapshotHash(parsed.ast())},{"hard",hard},{"goal",goal},{"delegations",cells}},
        {{"version",1},{"prompt",raw}}};
}
inline bool current(const Admission&a,const QJsonObject&owner,const QJsonObject&doc,const QString&routeHash,const Context&context){
    if(!a)return false;const auto again=compile(owner,doc,routeHash,context);return again&&a.local==again.local&&a.wire==again.wire;
}
// Model interpretation cannot return authority, commands, source targets,
// duration numbers, factual claims, textual labels or hard constraints.
// Preferences point only to a host-approved delegation clause. They never
// change "hard" or a native source range; planner independently observes
// actual media. "uncertain" is an honest abstention, no creative success.
inline QJsonObject interpretation(const Admission&a,const QJsonObject&response){
    if(!a||!S::keys(response,{"version","disposition","preferences"})||response.value("version")!=1||
       !response.value("preferences").isArray()||QJsonDocument(response).toJson(QJsonDocument::Compact).size()>2048)return {};
    const auto rows=response.value("preferences").toArray();
    if(response.value("disposition")=="uncertain")return rows.isEmpty()?QJsonObject{{"version",1},{"status","uncertain"},{"writeAuthority",false}}:QJsonObject{};
    if(response.value("disposition")!="interpretation"||rows.isEmpty()||rows.size()>fields.size())return {};
    const QHash<QString,QSet<QString>> values{
        {"pacing",{"balanced","brisk","unhurried"}},{"order",{"continuity","contrast","chronological_if_evidenced"}},
        {"count",{"few_distinct_shots","more_distinct_shots","balanced"}},
        {"duration",{"concise","balanced","allow_breathing_room"}},
        {"selection",{"variety","coherence","representative_if_evidenced"}}
    };
    QSet<QString> seen;QJsonArray accepted;
    for(auto v:rows){
        const auto row=v.toObject();const auto f=row.value("field").toString(),choice=row.value("value").toString();
        if(!S::keys(row,{"field","value","start","length"})||seen.contains(f)||!values.value(f).contains(choice))return {};
        bool found=false;
        for(auto d:a.local.value("delegations").toArray()){
            const auto c=d.toObject();found|=c.value("field")==f&&c.value("start")==row.value("start")&&c.value("length")==row.value("length");
        }
        if(!found)return {};
        seen.insert(f);accepted.append(QJsonObject{{"field",f},{"suggestion",choice},{"origin","prompt_interpretation_only"}});
    }
    return {{"version",1},{"status","advisory"},{"writeAuthority",false},{"preferences",accepted}};
}
}
