#include "studio.h"
#include "common.h"
#include "selectionintentproposal.h"
#include "normaldraftintentdispatch.h"
#include "normaldraftrolepaired.h"
#include "rolecompositionuniverse.h"
#include "ownerauthorityexclusive.h"
#include "standardconsultation.h"
#include "ownerturnrouting.h"
#include "retrybinding.h"
#include "core/localprojectintent.h"
#include "core/diagnostics.h"
#include <QTimer>
#include <limits>
#include <algorithm>

namespace P=SelectionIntentProposal;
namespace W=SelectionIntentWire;
struct Studio::ReadOnlyIntentRun {
    QString project,owner,job,cid,model,text;
    QJsonObject initial,config,route,claim,ownerRow;
    P::Frozen frozen;
    QStringList selected;
    quint64 epoch=0;
    bool dispatched=false,normal=false;
    std::unique_ptr<NormalDraftIntentProposal::Session> normalSession;
    QJsonObject normalAttempt,createPolicy;
    QString createToken;
    QElapsedTimer createAge;
    bool createUiOffered=false;
};
bool Studio::readOnlyIntentProposalUiEnabled() const{
    return P::enabled();
}
bool Studio::normalDraftIntentEnabled() const{
    return qgetenv("ANTCUT_NORMAL_DRAFT_INTENT_V2_ENABLE")=="1";
}
QVariantMap Studio::takeNormalDraftIntentScopePrompt(){
    const auto out=normalDraftIntentScopeDisclosure;normalDraftIntentScopeDisclosure={};return out;
}
bool Studio::handleNormalDraftIntentScopePrompt(const QString&text){
    if(!normalDraftIntentEnabled())return false;
    const auto preview=prepareReadOnlyIntentProposalUiFor(text,true);
    if(preview.value("state").toString()!="consent_required")return false;
    normalDraftIntentScopeDisclosure=preview;return true;
}
QVariantMap Studio::prepareReadOnlyIntentProposalUi(const QString&raw){
    return prepareReadOnlyIntentProposalUiFor(raw,false);
}
QVariantMap Studio::prepareReadOnlyIntentProposalUiFor(const QString&raw,bool normal){
    discardReadOnlyIntentProposalUi(0);
    const auto pid=scope(),cid=activeConnectionId();
    const auto stance=TurnExecutionContract::inspect(raw);
    if(stance.kind==TurnExecutionContract::Kind::Read||stance.kind==TurnExecutionContract::Kind::SourceRead||
       stance.kind==TurnExecutionContract::Kind::Hold||EditRequest::exportOnly(raw)||LocalProjectIntent::parse(raw).matched||
       RetryBinding::bare(raw)||RetryBinding::filmContinuation(raw))return {{"state","clarify"}};
    const auto clauses=ClauseCertificate::classify(raw);
    if(clauses.complete)for(const auto&span:clauses.spans)
        if(span.act==ClauseCertificate::Act::GlobalHold||span.act==ClauseCertificate::Act::Deferred||
           span.act==ClauseCertificate::Act::QueryNow)return {{"state","clarify"}};
    auto doc=db.get("documents",pid);
    const auto directoryRows=db.list("projects");
    const auto normalized=raw.normalized(QString::NormalizationForm_C).toCaseFolded();
    for(auto v:directoryRows){
        const auto name=v.toObject().value("name").toString().normalized(QString::NormalizationForm_C).toCaseFolded();
        if(!name.isEmpty()&&normalized.contains(name))return {{"state","clarify"}};
    }
    auto route=ProjectRoute::resolve(raw,pid,directoryRows);
    if((normal?!normalDraftIntentEnabled():!P::enabled())||shuttingDown||pid=="home"||pid.isEmpty()||current.value("id")!=pid||raw.trimmed().isEmpty()||
       raw.size()>W::maxText||raw.trimmed()!=raw||busy()||dispatching.contains(pid)||!selection.isEmpty()||!clipSelection.isEmpty()||
       !db.list("attachment/"+pid).isEmpty()||!db.activeMessages(pid,true,1).isEmpty()||
       db.get("paused",pid).value("value").toBool()||!doc.value("clips").isArray()||!doc.value("clips").toArray().isEmpty()||
       route.state!=ProjectRoute::State::Active||route.target!=pid||route.effective!=raw||!route.contextOperands.isEmpty()||
       ProviderWholeScope::foreignActiveSource(raw)||P::privateIntent(raw,doc)||
       OwnerTurnRouting::blocksTimelineClaim(raw,TurnExecutionContract::inspect(raw))||
       (StandardConsultation::available()&&StandardConsultation::inspect(raw)!=StandardConsultation::Kind::Unclaimed)||
       !connectionFromMessage(raw).isEmpty())return {{"state","clarify"}};
    for(auto v:db.activeJobHeads()){auto j=v.toObject();if(j.value("scope")==pid||j.value("projectId")==pid)return {{"state","unavailable"}};}
    const auto model=chatModel(cid,false,pid); QJsonObject cfg;
    // Never even resolve a real credential for this literal local pilot.
    auto meta=db.get("connections",cid);meta["model"]=model;
    if(P::transport(meta).isEmpty())return {{"state","unavailable"}};
    try{cfg=connectionConfig(cid);}catch(...){return {{"state","unavailable"}};}
    cfg["model"]=model;const auto wire=P::transport(cfg);if(wire.isEmpty())return {{"state","unavailable"}};
    if(!doc.value("assets").isArray()||doc.value("assets").toArray().size()>512||
       !doc.value("revision").isDouble()||readonlyIntentUiGeneration>=9007199254740990LL)return {{"state","unavailable"}};
    QVariantList rows;QSet<QString> ids;QJsonObject byToken;bool video=false;
    for(auto v:doc.value("assets").toArray()){
        const auto a=v.toObject();const auto id=a.value("id").toString();
        if(id.isEmpty()||ids.contains(id))return {{"state","unavailable"}};ids.insert(id);
        if(!P::eligible(a)){
            if(normal&&Edit::isImportedAsset(a))return {{"state","clarify"}};
            continue;
        }
        const auto token=ProviderOpaqueFinite::randomAlias(u'S');if(byToken.contains(token))return {{"state","unavailable"}};
        byToken[token]=id;rows.append(QVariantMap{{"token",token},{"name",a.value("name").toString()},{"kind",a.value("kind").toString()}});
        video|=a.value("kind")=="video";
    }
    if(rows.isEmpty()||!video||(normal&&(!SourceUnderstandingPlan::emptyDraft(doc)||rows.size()>W::maxSources||
       std::none_of(rows.begin(),rows.end(),[](const QVariant&v){return v.toMap().value("kind").toString()!="video";}))))
        return {{"state","clarify"}};
    readonlyIntentUiPrepared={{"project",pid},{"cid",cid},{"model",model},{"config",cfg},{"document",doc},
        {"goal",raw},{"tokens",byToken},{"generation",++readonlyIntentUiGeneration},{"normal",normal}};
    readonlyIntentUiAge.start();
    QVariantMap preview{{"state","consent_required"},{"generation",readonlyIntentUiGeneration},{"rows",rows},
        {"model",wire.value("model").toString()},{"endpoint",wire.value("endpoint").toString()},
        {"writeAuthority",false},{"sourceEvidence","not_qualified"},{"sourceLimit",W::maxSources}};
    if(normal){preview["normal"]=true;preview["projectedText"]=raw;}
    return preview;
}
bool Studio::readOnlyIntentProposalUiCurrent(const QString&raw,qint64 generation) const{
    const auto p=readonlyIntentUiPrepared;const auto pid=p.value("project").toString(),cid=p.value("cid").toString();
    if(p.isEmpty()||(p.value("normal")==true?!normalDraftIntentEnabled():!P::enabled())||!readonlyIntentUiAge.isValid()||readonlyIntentUiAge.elapsed()>120000||
       generation<=0||p.value("generation").toInteger()!=generation||raw!=p.value("goal").toString()||
       shuttingDown||pid!=scope()||current.value("id")!=pid||activeConnectionId()!=cid||
       chatModel(cid,false,pid)!=p.value("model")||db.get("documents",pid)!=p.value("document")||
       busy()||dispatching.contains(pid)||!db.activeMessages(pid,true,1).isEmpty()||!db.list("attachment/"+pid).isEmpty()||
       db.get("paused",pid).value("value").toBool()||!selection.isEmpty()||!clipSelection.isEmpty())return false;
    for(auto v:db.activeJobHeads()){auto j=v.toObject();if(j.value("scope")==pid||j.value("projectId")==pid)return false;}
    auto meta=db.get("connections",cid);meta["model"]=chatModel(cid,false,pid);
    if(P::transport(meta).isEmpty())return false;
    try{auto live=connectionConfig(cid);live["model"]=chatModel(cid,false,pid);return live==p.value("config").toObject();}
    catch(...){return false;}
}
void Studio::discardReadOnlyIntentProposalUi(qint64 generation){
    // Zero is a native unconditional invalidation, never an authorization.
    if(generation&&readonlyIntentUiPrepared.value("generation").toInteger()!=generation)return;
    readonlyIntentUiPrepared={};normalDraftIntentScopeDisclosure={};readonlyIntentUiAge.invalidate();
}
QVariantMap Studio::confirmReadOnlyIntentProposalUi(const QString&raw,qint64 generation,const QVariantList&tokens){
    if(!readOnlyIntentProposalUiCurrent(raw,generation)){discardReadOnlyIntentProposalUi(generation);return {{"state","stale"}};}
    const auto p=readonlyIntentUiPrepared;discardReadOnlyIntentProposalUi(generation);
    const auto pid=p.value("project").toString(),cid=p.value("cid").toString(),model=p.value("model").toString();
    const auto doc=p.value("document").toObject(),byToken=p.value("tokens").toObject(),config=p.value("config").toObject();
    QStringList selected;QSet<QString> seen;
    if(tokens.isEmpty()||tokens.size()>W::maxSources)return {{"state","clarify"}};
    for(auto v:tokens){
        const auto token=v.toString();
        if(token.isEmpty()||seen.contains(token)||!byToken.contains(token))return {{"state","clarify"}};
        seen.insert(token);selected.append(byToken.value(token).toString());
    }
    const bool normal=p.value("normal")==true;
    if(normal&&selected.size()!=byToken.size())return {{"state","clarify"}};
    const auto frozen=P::freeze(raw,doc,selected);
    const auto shape=W::inspect(frozen.wire);
    if(!shape||!shape.kinds.values().contains("video"))return {{"state","clarify"}};
    const auto route=ProjectRoute::resolve(raw,pid,db.list("projects"));
    if(route.state!=ProjectRoute::State::Active||route.target!=pid||route.effective!=raw||!route.contextOperands.isEmpty())return {{"state","clarify"}};
    auto r=std::make_shared<ReadOnlyIntentRun>();
    r->project=pid;r->owner=newId();r->job=newId();r->cid=cid;r->model=model;r->text=raw;
    r->initial=doc;r->config=config;r->route=ProjectRoute::certificate(route,pid,r->owner,raw,doc);
    r->selected=selected;r->frozen=frozen;r->epoch=epochs.value(r->job);r->normal=normal;
    if(normal){
        r->normalSession=std::make_unique<NormalDraftIntentProposal::Session>();
        // Explicit current user action in the shared consent UI has approved
        // the exact locally displayed projected text (same string ONLY in
        // this deny-only literal-loopback pilot). No redaction or inference.
        if(!r->normalSession->prepare(raw,doc,pid,r->owner,r->job,"whole_imported",selected,config,[&]{
            return scope()==pid&&current.value("id")==pid&&db.get("documents",pid)==doc&&!busy();
        }))return {{"state","clarify"}};
    }
    const QJsonArray ids=QJsonArray::fromStringList(selected);
    r->claim={{"version",normal?2:1},{"mode",normal?"normal_draft_intent":"selection_only"},{"writeAuthority",false},{"project",pid},
        {"owner",r->owner},{"job",r->job},{"revision",doc.value("revision")},{"snapshotHash",ScopeEvidence::snapshotHash(doc)},
        {"ownerHash",ScopeEvidence::promptHash(raw)},{"scopeHash",SourceUnderstandingCatalog::hash(QJsonObject{{"selected",ids}})},
        {"projectRouteHash",ScopeEvidence::snapshotHash(r->route)},{"epoch",QString::number(r->epoch)}};
    if(normal)r->claim["projectedTextHash"]=ScopeEvidence::promptHash(raw);
    QJsonObject owner{{"id",r->owner},{"role","user"},{"text",raw},{"status","running"},{"createdAt",nowISO()},
        {"connectionId",cid},{"requestedModel",model},{"ownerProjectRoute",r->route},{P::claimKey,r->claim}};
    r->ownerRow=owner;
    QJsonObject job{{"id",r->job},{"scope",pid},{"projectId",pid},{"messageId",r->owner},{"prompt",raw},{"name","素材规划"},
        {"status","queued"},{"stage",P::stage},{"phase","等待规划"},{"connectionId",cid},{"requestedModel",model},
        {"ownerProjectRoute",r->route},{P::claimKey,r->claim},{"authorityMode",P::mode},{"createdAt",nowISO()},
        {"commands",QJsonArray{}},{"index",0},{"requiresTimelineEdit",false},{"wantsExport",false},
        {"verifiedEditing",false},{"adviceOnly",true},{"analysisOnly",false},{"outcomeNotVerified",true},{"outcomePartial",false}};
    auto envelope=ProviderRequest::envelope(r->frozen.wire);
    if(!envelope||!ProviderFinalEgressGuard::validate(envelope.envelope,doc,job).allowed())return {{"state","clarify"}};
    try{
        db.transaction([&]{
            require(scope()==pid&&current.value("id")==pid&&db.get("documents",pid)==doc&&!busy()&&
                    db.get("jobs",r->job).isEmpty()&&db.get("chat/"+pid,r->owner).isEmpty()&&
                    db.get(P::space,"job/"+r->job).isEmpty()&&db.get(P::space,"owner/"+r->owner).isEmpty(),"素材范围已变化");
            db.put(P::space,"job/"+r->job,r->claim);db.put(P::space,"owner/"+r->owner,r->claim);
            recordMessage(pid,owner);db.put("jobs",r->job,job);db.put("jobHeads",r->job,jobSummary(job));db.erase("draftText",pid);
        });
    }catch(...){return {{"state","stale"}};}
    readonlyIntentRuns.insert(r->job,r);pendingDrafts.remove(pid);
    emit conversationChanged();emit jobsChanged();
    QTimer::singleShot(0,this,[this]{safe([&]{pump();});});
    return {{"state","submitted"},{"writeAuthority",false}};
}
bool Studio::readOnlyIntentCurrent(const QString&id,const std::shared_ptr<ReadOnlyIntentRun>&r) const{
    if(!r||readonlyIntentRuns.value(id)!=r||r->normal||!P::enabled()||shuttingDown||!activeJobs.contains(id)||
       scope()!=r->project||current.value("id")!=r->project||epochs.value(id)!=r->epoch||
       activeConnectionId()!=r->cid||chatModel(r->cid,false,r->project)!=r->model||
       db.get("documents",r->project)!=r->initial||db.get("paused",r->project).value("value").toBool()||
       db.hasRoundEdits(r->project,id))return false;
    const auto j=db.get("jobs",id),owner=db.get("chat/"+r->project,r->owner);
    if(j.value(P::claimKey)!=r->claim||owner!=r->ownerRow||db.get(P::space,"job/"+id)!=r->claim||
       db.get(P::space,"owner/"+r->owner)!=r->claim||j.value("status")!="running"||j.value("stage")!=P::stage||
       j.value("id")!=id||j.value("messageId")!=r->owner||j.value("scope")!=r->project||j.value("projectId")!=r->project||
       j.value("prompt")!=r->text||j.value("authorityMode")!=P::mode||j.value("connectionId")!=r->cid||
       j.value("requestedModel")!=r->model||j.value("ownerProjectRoute")!=r->route||!ProjectRoute::jobValid(db,j)||
       j.value("requiresTimelineEdit")!=false||j.value("wantsExport")!=false||j.value("verifiedEditing")!=false||
       j.value("outcomeVerified")==true||j.value("savedTimelineEdit")==true||!j.value("commands").isArray()||
       !j.value("commands").toArray().isEmpty()||!OwnerAuthorityExclusive::only(OwnerAuthorityExclusive::Family::None,j,owner)||
       StandardConsultation::marked(j,owner))return false;
    for(auto k:{"typedIntentKey","creativeIntentKey","scopeAtSend","sourceUnderstandingPlanAtSend","currentTimelineEvidenceAtSend",
        "recognizedMaterialReadAtSend","sourceUnderstandingQueue","finiteTimingAtSend","finiteArtifactAtSend",
        "retryBinding","detachedGuidance","sourceComposeContinuationVersion"})if(j.contains(k)||owner.contains(k))return false;
    for(auto k:{"guides","acceptedGuides","attachments","sourcePaths","analysis","verifiedSteps"})
        if(!j.value(k).toArray().isEmpty()||!owner.value(k).toArray().isEmpty())return false;
    auto meta=db.get("connections",r->cid);meta["model"]=r->model;
    if(P::transport(meta).isEmpty())return false;
    try{auto cfg=connectionConfig(r->cid);cfg["model"]=r->model;return cfg==r->config&&!P::transport(cfg).isEmpty();}
    catch(...){return false;}
}
void Studio::dropReadOnlyIntentProposal(const QString&id){readonlyIntentRuns.remove(id);}
void Studio::revokeNormalDraftIntentOnDraftChange(const QString&text){
    revokeNormalRole();
    if(readonlyIntentUiPrepared.value("normal")==true&&readonlyIntentUiPrepared.value("goal").toString()!=text.trimmed())
        discardReadOnlyIntentProposalUi(0);
    const auto ids=readonlyIntentRuns.keys();
    for(const auto&id:ids){auto r=readonlyIntentRuns.value(id);
        if(r&&r->normal){if(db.get("jobs",id).value("stage")=="readonly_intent_review")discardNormalDraftIntentReview(id);
            else stopJob(id,false,true);}}
}
void Studio::revokeReadOnlyIntentProposals(){
    discardReadOnlyIntentProposalUi(0);
    auto ids=readonlyIntentRuns.keys();
    for(auto id:ids)if(db.get("jobs",id).value("stage")=="readonly_intent_review")discardNormalDraftIntentReview(id);
    readonlyIntentRuns.clear();
    for(auto id:ids){auto j=db.get("jobs",id);
        if(j.value("status")=="running"||j.value("status")=="queued")stopJob(id,false,true);}
}
void Studio::beginReadOnlyIntentProposal(QJsonObject j){
    const auto id=j.value("id").toString();auto r=readonlyIntentRuns.value(id);
    if(r&&r->normal){beginNormalDraftIntentProposal(j);return;}
    if(!readOnlyIntentCurrent(id,r)||!r||r->dispatched||!db.get(P::space,"attempt/"+id).isEmpty()){
        failJob(id,"素材规划授权已变化。");return;
    }
    const auto envelope=ProviderRequest::envelope(r->frozen.wire);const auto transport=P::transport(r->config);
    if(!envelope||transport.isEmpty()||!ProviderFinalEgressGuard::validate(envelope.envelope,r->initial,j).allowed()){
        failJob(id,"素材规划范围待核对。");return;
    }
    try{db.transaction([&]{
        require(readOnlyIntentCurrent(id,r)&&db.get(P::space,"attempt/"+id).isEmpty(),"素材规划授权已变化");
        db.put(P::space,"attempt/"+id,QJsonObject{{"version",1},{"claim",r->claim},{"state","dispatched"}});
    });}catch(...){failJob(id,"素材规划授权已变化。");return;}
    r->dispatched=true;
    if(!readOnlyIntentCurrent(id,r)){failJob(id,"素材规划授权已变化。");return;}
    const QJsonObject route{{"version",1},{"kind","api"},{"endpoint",transport.value("endpoint")},{"model",transport.value("model")}};
    launchWorker(id,{{"op","readonlyIntentProposal"},{"providerEnvelope",envelope.envelope},{"plannerRoute",route},{"connection",transport}},
        [this,id,r](QJsonObject result,QString error){
            if(readonlyIntentRuns.value(id)!=r||!activeJobs.contains(id))return;
            if(!readOnlyIntentCurrent(id,r)){failJob(id,"素材规划授权已变化。");return;}
            if(!error.isEmpty()||!result.value("rawCandidate").isString()||!result.value("usage").isObject()||!W::keys(result,{"rawCandidate","usage"})){
                failJob(id,"素材规划答复无效。");return;}
            const auto c=P::candidate(r->frozen.wire,result.value("rawCandidate").toString().toUtf8());
            if(c.isEmpty()){failJob(id,"素材规划答复无效。");return;}
            // Present only locally mapped ordinal/typed data. No model prose,
            // source label, raw alias, prompt, candidate or native command
            // saved into reply/receipt. Nothing here authorizes an edit.
            const auto fmt=[](const QJsonValue&v){return v.isDouble()?QString::number(v.toInteger())+"ms":QStringLiteral("待核对");};
            const QHash<QString,QString> roles{{"video","画面"},{"voice","旁白"},{"music","音乐"},{"effect","音效"},{"source_audio","原声"},{"subtitle","字幕"}};
            const QHash<QString,QString> fields{{"role","用途"},{"sourceRange","原片区间"},{"timeline","放置时间"},{"eventTime","事件时刻"},
                {"selection","选材"},{"goal","目标"},{"unsupported","暂不支持"}};
            QStringList lines{QStringLiteral("规划建议（未识别原片，未修改草稿）")};QJsonArray normalized;
            for(auto v:c.value("occurrences").toArray()){
                auto row=v.toObject();const auto aid=r->frozen.sourceByAlias.value(row.value("source").toString());
                const auto index=r->selected.indexOf(aid)+1;
                if(index<=0){failJob(id,"素材规划答复无效。");return;}
                auto role=roles.value(row.value("role").toString(),QStringLiteral("待核对"));
                lines.append(QStringLiteral("素材 %1 · %2 · %3–%4 → %5").arg(index).arg(role,fmt(row.value("sourceStartMs")),fmt(row.value("sourceEndMs")),fmt(row.value("timelineMs"))));
                normalized.append(QJsonObject{{"sourceOrdinal",qint64(index)},{"role",row.value("role")},{"sourceStartMs",row.value("sourceStartMs")},
                    {"sourceEndMs",row.value("sourceEndMs")},{"timelineMs",row.value("timelineMs")}});
            }
            for(auto v:c.value("unknowns").toArray())lines.append(QStringLiteral("待核对：")+fields.value(v.toObject().value("field").toString(),QStringLiteral("范围")));
            auto live=db.get("jobs",id);const bool clarification=c.value("kind")!="proposed";
            try{db.transaction([&]{
                require(readOnlyIntentCurrent(id,r)&&!db.get(P::space,"attempt/"+id).isEmpty()&&db.get(P::space,"terminal/"+id).isEmpty()&&
                    !db.applied("dialogue-terminal/"+id),"素材规划授权已变化");
                live["status"]=clarification?"awaiting_input":"completed";live["phase"]=clarification?"待补充":"已给出规划建议";
                live["stage"]="readonly_intent_terminal";live["reply"]=lines.join("\n");live["progress"]=1.0;
                live["readonlyIntentNoWrite"]=true;live["outcomeNotVerified"]=true;live["outcomePartial"]=false;live["wantsExport"]=false;
                db.put(P::space,"terminal/"+id,QJsonObject{{"version",1},{"kind",c.value("kind")},{"writeAuthority",false},
                    {"sourceEvidence","not_qualified"},{"beforeHash",r->claim.value("snapshotHash")},{"afterHash",ScopeEvidence::snapshotHash(r->initial)},
                    {"revision",r->initial.value("revision")},{"occurrences",normalized},{"noRound",true}});
                db.put("jobs",id,live);db.put("jobHeads",id,jobSummary(live));setMessageStatus(r->project,r->owner,"done");
                recordMessage(r->project,{{"id","dialogue/"+id},{"role","assistant"},{"text",live.value("reply")},{"status","done"},
                    {"replyTo",r->owner},{"jobId",id},{"terminalKind",clarification?"question":"answer"}});
                db.markApplied("dialogue-terminal/"+id);
            });}catch(...){failJob(id,"素材规划授权已变化。");return;}
            activeJobs.remove(id);dropReadOnlyIntentProposal(id);
            emit conversationChanged();emit jobsChanged();
            QTimer::singleShot(0,this,[this,pid=r->project]{safe([&]{pump();dispatchNext(pid);});});
        });
}

bool Studio::normalDraftIntentCurrent(const QString&id,const std::shared_ptr<ReadOnlyIntentRun>&r,bool review) const{
    if(!r||!r->normal||!r->normalSession||readonlyIntentRuns.value(id)!=r||!normalDraftIntentEnabled()||shuttingDown||
       (!review&&!activeJobs.contains(id))||(review&&activeJobs.contains(id))||
       scope()!=r->project||current.value("id")!=r->project||epochs.value(id)!=r->epoch||
       activeConnectionId()!=r->cid||chatModel(r->cid,false,r->project)!=r->model||
       db.get("documents",r->project)!=r->initial||!SourceUnderstandingPlan::emptyDraft(r->initial)||
       db.get("paused",r->project).value("value").toBool()||!db.list("attachment/"+r->project).isEmpty()||
       !selection.isEmpty()||!clipSelection.isEmpty()||db.hasRoundEdits(r->project,id))return false;
    const auto j=db.get("jobs",id),owner=db.get("chat/"+r->project,r->owner);
    if(j.value(P::claimKey)!=r->claim||owner!=r->ownerRow||db.get(P::space,"job/"+id)!=r->claim||
       db.get(P::space,"owner/"+r->owner)!=r->claim||
       j.value("status")!=(review?"awaiting_input":"running")||j.value("stage")!=(review?"readonly_intent_review":P::stage)||
       j.value("id")!=id||j.value("messageId")!=r->owner||j.value("scope")!=r->project||j.value("projectId")!=r->project||
       j.value("prompt")!=r->text||j.value("authorityMode")!=P::mode||j.value("connectionId")!=r->cid||
       j.value("requestedModel")!=r->model||j.value("ownerProjectRoute")!=r->route||!ProjectRoute::jobValid(db,j)||
       j.value("requiresTimelineEdit")!=false||j.value("wantsExport")!=false||j.value("verifiedEditing")!=false||
       j.value("outcomeVerified")==true||j.value("savedTimelineEdit")==true||!j.value("commands").isArray()||
       !j.value("commands").toArray().isEmpty()||!OwnerAuthorityExclusive::only(OwnerAuthorityExclusive::Family::None,j,owner)||
       StandardConsultation::marked(j,owner)||r->claim.value("projectedTextHash")!=ScopeEvidence::promptHash(r->text)||
       (r->dispatched&&(r->normalAttempt.isEmpty()||db.get(P::space,"attempt/"+id)!=r->normalAttempt)))return false;
    for(auto k:{"typedIntentKey","creativeIntentKey","scopeAtSend","sourceUnderstandingPlanAtSend","currentTimelineEvidenceAtSend",
        "recognizedMaterialReadAtSend","sourceUnderstandingQueue","finiteTimingAtSend","finiteArtifactAtSend",
        "retryBinding","detachedGuidance","sourceComposeContinuationVersion","recognizedCreativeOwner","ordinaryWholeSubmissionConsent"})
        if(j.contains(k)||owner.contains(k))return false;
    for(auto k:{"guides","acceptedGuides","attachments","sourcePaths","analysis","verifiedSteps"})
        if(!j.value(k).toArray().isEmpty()||!owner.value(k).toArray().isEmpty())return false;
    for(auto v:db.activeJobHeads()){
        const auto row=v.toObject();
        if(row.value("id")!=id&&(row.value("scope")==r->project||row.value("projectId")==r->project))return false;
    }
    for(auto v:db.activeMessages(r->project))if(v.toObject().value("id")!=r->owner)return false;
    auto meta=db.get("connections",r->cid);meta["model"]=r->model;if(P::transport(meta).isEmpty())return false;
    try{auto cfg=connectionConfig(r->cid);cfg["model"]=r->model;return cfg==r->config&&!P::transport(cfg).isEmpty();}
    catch(...){return false;}
}
void Studio::beginNormalDraftIntentProposal(QJsonObject j){
    const auto id=j.value("id").toString();auto r=readonlyIntentRuns.value(id);
    if(!normalDraftIntentCurrent(id,r,false)||r->dispatched||!db.get(P::space,"attempt/"+id).isEmpty()){
        failJob(id,"素材规划授权已变化。");return;
    }
    const auto current=[this,id,r]{return normalDraftIntentCurrent(id,r,false);};
    const auto wire=r->normalSession->takeWire(r->initial,r->config,current);
    const auto packet=NormalDraftIntentDispatch::packet(wire,r->text,r->initial,j,r->config,current);
    if(packet.isEmpty()){failJob(id,"素材规划范围待核对。");return;}
    try{db.transaction([&]{
        require(current()&&db.get(P::space,"attempt/"+id).isEmpty(),"素材规划授权已变化");
        r->normalAttempt={{"version",2},{"claim",r->claim},{"state","dispatched"},
            {"payloadHash",packet.value("providerEnvelope").toObject().value("sha256")}};
        db.put(P::space,"attempt/"+id,r->normalAttempt);
    });}catch(...){failJob(id,"素材规划授权已变化。");return;}
    r->dispatched=true;
    if(!current()){failJob(id,"素材规划授权已变化。");return;}
    launchWorker(id,packet,[this,id,r,current](QJsonObject result,QString error){
        if(readonlyIntentRuns.value(id)!=r||!activeJobs.contains(id))return;
        if(!current()||!error.isEmpty()||!W::keys(result,{"rawCandidate","usage"})||!result.value("rawCandidate").isString()||
           !result.value("usage").isObject()||
           !r->normalSession->consume(result.value("rawCandidate").toString().toUtf8(),r->initial,r->config,current)){
            failJob(id,"素材规划答复无效。");return;
        }
        const auto local=r->normalSession->localReview(r->initial,r->config,current);
        if(local.isEmpty()){failJob(id,"素材规划授权已变化。");return;}
        const bool review=local.value("requiresExplicitConfirmation")==true;
        auto live=db.get("jobs",id);auto nextOwner=r->ownerRow;nextOwner["status"]="done";
        const auto kind=local.value("candidate").toObject().value("kind").toString();
        const QHash<QString,QString> missing{{"purpose","目标"},{"pace","节奏"},{"visualPriority","画面重点"},
            {"picturePolicy","画面安排"},{"pictureSources","画面素材"},{"duration","时长"},{"voice","旁白"},
            {"voicePlacement","旁白位置"},{"voiceGain","旁白音量"},{"music","配乐"},{"musicPlacement","配乐位置"},
            {"musicGain","配乐音量"},{"captions","字幕"},{"captionPlacement","字幕时码"},{"scope","素材范围"},
            {"editAuthority","是否剪辑"},{"hardConstraint","剪辑限制"},{"unsupportedFeature","暂不支持"}};
        QString question="请明确剪辑目标。";
        const auto unknowns=local.value("candidate").toObject().value("unknowns").toArray();
        if(!unknowns.isEmpty())question="请明确"+missing.value(unknowns.first().toString(),"剪辑要求")+"。";
        try{db.transaction([&]{
            require(current()&&db.get(P::space,"terminal/"+id).isEmpty()&&!db.applied("dialogue-terminal/"+id),"素材规划授权已变化");
            live["status"]="awaiting_input";
            live["phase"]=review?"待确认规划":"待补充";
            live["stage"]=review?"readonly_intent_review":"readonly_intent_terminal";
            live["reply"]=review?QStringLiteral("请确认规划。"):question;
            if(!review)live["needsInputQuestion"]=question;
            live["progress"]=1.;live["readonlyIntentNoWrite"]=true;
            live["outcomeNotVerified"]=true;live["outcomePartial"]=false;live["wantsExport"]=false;
            db.put("jobs",id,live);db.put("jobHeads",id,jobSummary(live));recordMessage(r->project,nextOwner);
            if(!review){
                db.put(P::space,"terminal/"+id,{{"version",2},{"kind",kind},{"writeAuthority",false},{"sourceEvidence","not_qualified"},
                    {"beforeHash",r->claim.value("snapshotHash")},{"afterHash",ScopeEvidence::snapshotHash(r->initial)},{"noRound",true}});
                recordMessage(r->project,{{"id","dialogue/"+id},{"role","assistant"},{"text",live.value("reply")},{"status","done"},
                    {"replyTo",r->owner},{"jobId",id},{"terminalKind","question"}});
                db.markApplied("dialogue-terminal/"+id);
            }
        });}catch(...){failJob(id,"素材规划授权已变化。");return;}
        r->ownerRow=nextOwner;activeJobs.remove(id);
        if(!review)dropReadOnlyIntentProposal(id);
        emit conversationChanged();emit jobsChanged();
        if(review){
            if(normalDraftIntentCurrent(id,r,true))emit normalDraftIntentReviewReady(id);
            else discardNormalDraftIntentReview(id);
        }
        QTimer::singleShot(0,this,[this,pid=r->project]{safe([&]{pump();dispatchNext(pid);});});
    });
}
QVariantMap Studio::normalDraftIntentReview(const QString&job) const{
    auto r=readonlyIntentRuns.value(job);
    if(!normalDraftIntentCurrent(job,r,true))return {};
    return r->normalSession->localReview(r->initial,r->config,[this,job,r]{return normalDraftIntentCurrent(job,r,true);}).toVariantMap();
}
namespace H62=NormalDraftRoleHandoff;
namespace Pair62=NormalDraftRolePaired;
namespace {
bool normalRoleProfile(){
    return qgetenv("ANTCUT_NORMAL_DRAFT_ROLE_HANDOFF_ENABLE")=="1"&&
        qgetenv("ANTCUT_ROLE_COMPOSITION_SEMANTIC_ENABLE")=="1"&&
        qgetenv("ANTCUT_SOURCE_UNDERSTANDING_RECOGNIZE_COMPOSE_ENABLE")=="1"&&
        H62::S::optionalRolesEnabled()&&SourceUnderstandingMultiRoleDiscovery::RoleUniverse::enabled();
}
}
QVariantMap Studio::prepareNormalRoleCreate(const QString&id,bool uiOffer){
    const auto r=readonlyIntentRuns.value(id);
    if(!r||!normalRoleProfile()||!roleCompositionV2Enabled()||!normalRoleJob.isEmpty()||
       !sourceComposeContinuation.isEmpty()||!normalDraftIntentCurrent(id,r,true))return {};
    if(uiOffer&&r->createUiOffered)return {};
    if(uiOffer)r->createUiOffered=true;
    r->createToken.clear();r->createPolicy={};
    const auto live=[this,id,r]{return normalDraftIntentCurrent(id,r,true);};
    const auto basis=r->normalSession->reviewBasis(r->initial,r->config,live);
    const auto review=r->normalSession->localReview(r->initial,r->config,live);
    const auto c=basis.value("candidate").toObject(),d=c.value("duration").toObject(),g=c.value("goal").toObject();
    QJsonObject total{{"mode",d.value("mode")}};
    if(d.value("mode")=="fixed")total["ms"]=d.value("minMs");
    const QHash<QString,QString> priorities{{"movement","prioritize visible movement"},{"wide","prioritize visible wide environments"},
        {"detail","prioritize visible close details"},{"people","prioritize visible human activities"},
        {"scene_contrast","prioritize contrasting scenes"},{"coherence","prefer coherent visual sequence"}};
    auto goal=priorities.value(g.value("visualPriority").toString());
    if(g.value("visualPriority")=="delegated")goal=g.value("purpose")=="visual_contrast"?QStringLiteral("prioritize contrasting scenes"):QStringLiteral("prefer coherent visual sequence");
    const auto taste=g.value("pace")=="delegated"?QStringLiteral("neutral"):g.value("pace").toString();
    auto maxSlots=int(c.value("picture").toObject().value("sources").toArray().size());
    if(total.value("mode")=="fixed")maxSlots=qMin(maxSlots,int(total.value("ms").toInteger()/H62::S::minDelegatedSegmentMs));
    const QJsonObject policy{{"candidateHash",basis.value("candidateHash")},{"total",total},{"goal",goal},
        {"taste",taste},{"minSlots",1},{"maxSlots",maxSlots}};
    if(!H62::policyValid(basis,policy,r->initial)||review.value("requiresExplicitConfirmation")!=true||
       sourceRecognitionRequestSnapshot({}).isEmpty())return {};
    QJsonObject durationByAlias;
    const auto aliases=basis.value("aliases").toObject();
    for(auto it=aliases.constBegin();it!=aliases.constEnd();++it)for(auto row:r->initial.value("assets").toArray())
        if(row.toObject().value("id")==it.value())durationByAlias[it.key()]=row.toObject().value("durationMs");
    r->createToken=newId();r->createPolicy=policy;r->createAge.start();
    // Distinct local button binding. Render the actual resolved policy, not
    // the previous proposal's “auto”; show exact displayed names & roles.
    QJsonObject out{{"action","create_editable_draft"},{"createToken",r->createToken},{"policy",policy},
        {"candidate",c},{"sourceLabels",review.value("sourceLabels")},{"durations",durationByAlias},{"project",r->project},
        {"canvas",QJsonObject{{"width",r->initial.value("width")},{"height",r->initial.value("height")},{"fps",r->initial.value("fps")}}},
        {"recognitionNeedsSeparateApproval",true},{"noExport",true}};
    if(uiOffer)out["assetIds"]=aliases; // Internal to the new native adapter, never a QML result.
    return out.toVariantMap();
}
bool Studio::normalRoleUiEnabled()const{
    return qgetenv("ANTCUT_NORMAL_DRAFT_ROLE_UI_ENABLE")=="1"&&normalRoleProfile()&&normalDraftIntentEnabled()&&roleCompositionV2Enabled();
}
bool Studio::normalRoleCreateNativeCurrent(const QString&id,const QString&token)const{
    const auto r=readonlyIntentRuns.value(id);
    return r&&!token.isEmpty()&&r->createToken==token&&r->createAge.isValid()&&r->createAge.elapsed()<120000&&
        normalRoleJob.isEmpty()&&sourceComposeContinuation.isEmpty()&&normalDraftIntentCurrent(id,r,true);
}
void Studio::retireNormalRoleCreateToken(const QString&id,const QString&token){
    const auto r=readonlyIntentRuns.value(id);
    if(!r||token.isEmpty()||r->createToken!=token)return;
    r->createToken.clear();r->createPolicy={};r->createAge.invalidate();
}
H62::LiveState Studio::normalRoleMachine(const QString&id)const{
    H62::LiveState state{false,epochs.value(id),normalRoleGeneration};
    if(id.isEmpty()||id!=normalRoleJob||!normalRoleProfile()||shuttingDown||!normalDraftIntentEnabled()||!roleCompositionV2Enabled()||
       !selection.isEmpty()||!clipSelection.isEmpty())return state;
    const auto j=db.get("jobs",id);
    const auto pid=j.value("projectId").toString(),cid=j.value("connectionId").toString(),model=j.value("requestedModel").toString();
    if(pid.isEmpty()||scope()!=pid||current.value("id")!=pid||activeConnectionId()!=cid||chatModel(cid,false,pid)!=model||
       db.get("paused",pid).value("value").toBool()||!db.list("attachment/"+pid).isEmpty())return state;
    const auto lineage=db.get(H62::space,id),registry=db.get("connections",cid);
    if(lineage.isEmpty()||H62::registryFingerprint(registry).isEmpty()||H62::registryFingerprint(registry)!=lineage.value("registryHash"))return state;
    try{auto cfg=connectionConfig(cid);cfg["model"]=model;const auto transport=P::transport(cfg);
        state.current=!transport.isEmpty()&&cfg.value("apiKey").toString().isEmpty()&&
            ScopeEvidence::snapshotHash(transport)==j.value(H62::A::marker).toObject().value("routeHash");
    }catch(...){}
    return state;
}
bool Studio::approveNormalRoleCreate(const QString&id,const QString&createToken){
    const auto r=readonlyIntentRuns.value(id);
    if(!r||!normalRoleProfile()||!roleCompositionV2Enabled()||!normalRoleJob.isEmpty()||
       !sourceComposeContinuation.isEmpty()||!normalDraftIntentCurrent(id,r,true))return false;
    const auto original=r->createToken;const auto policy=r->createPolicy;
    r->createToken.clear();r->createPolicy={};
    if(original.isEmpty()||original!=createToken||!r->createAge.isValid()||r->createAge.elapsed()>120000){discardNormalDraftIntentReview(id);return false;}
    const auto reviewCurrent=[this,id,r]{return normalDraftIntentCurrent(id,r,true);};
    const auto local=r->normalSession->localReview(r->initial,r->config,reviewCurrent);
    const auto basis=r->normalSession->confirm(local.value("confirmation").toString(),local.value("candidateHash").toString(),
        true,r->initial,r->config,reviewCurrent);
    const auto before=[this,id,reviewCurrent]{return H62::LiveState{reviewCurrent(),epochs.value(id),normalRoleGeneration};};
    auto prep=H62::Prepared::freeze(db,basis,policy,r->initial,db.get("jobs",id),r->ownerRow,r->claim,r->normalAttempt,
        r->config,sourceRecognitionRequestSnapshot({}),r->epoch,normalRoleGeneration,before);
    auto token=prep?prep->commitForContinuation(db,before):nullptr;
    if(!token){discardNormalDraftIntentReview(id);return false;}
    // No event-loop yield or signal between the durable transition, new
    // epoch, adopting the token, and retiring the old session.
    ++epochs[id];normalRoleJob=id;
    normalRolePending=Pair62::Run::adopt(db,std::move(token),[this,id]{return normalRoleMachine(id);});
    dropReadOnlyIntentProposal(id);
    if(!normalRolePending){
        // Even an impossible post-COMMIT admission failure is terminal;
        // do not reconstruct, replay, or leave a waiting orphan in this run.
        sourceComposeContinuation={{"project",r->project},{"owner",r->owner},{"job",id}};
        cancelSourceCompose(false);return false;
    }
    normalRoleConsentAge.start();
    QTimer::singleShot(120000,this,[this,id]{
        if(id==normalRoleJob&&normalRolePending&&sourceComposeContinuation.value("job")==id&&
           !sourceComposeContinuation.contains("child"))cancelSourceCompose(false);
    });
    const auto&lease=normalRolePending->envelope();
    sourceComposeContinuation={{"project",r->project},{"owner",r->owner},{"job",id},{"snapshot",lease.value("snapshot")},
        {"descriptors",lease.value("descriptors")}};
    emit conversationChanged();emit jobsChanged();return true;
}
bool Studio::normalRolePendingCurrent()const{
    const auto id=normalRoleJob;const auto pair=normalRolePending;
    return pair&&!id.isEmpty()&&sourceComposeContinuation.value("job")==id&&
        (sourceComposeContinuation.contains("child")||(normalRoleConsentAge.isValid()&&normalRoleConsentAge.elapsed()<120000))&&
        sourceRecognitionRequestSnapshot({})==pair->envelope().value("snapshot")&&
        pair->current(const_cast<Store&>(db),[this,id]{return normalRoleMachine(id);});
}
bool Studio::openNormalRoleRecognitionAfterClose(const QString&id){
    if(normalRoleUiOwnsPending())return false;
    return beginNormalRoleRecognition(id,true);
}
bool Studio::beginNormalRoleRecognition(const QString&id,bool notifyLegacyUi){
    if(id.isEmpty()||id!=normalRoleJob||!normalRolePendingCurrent()||!sourceRecognitionPrepared.isEmpty()||
       sourceComposeContinuation.contains("child")||sourceComposeContinuation.contains("dialogOpened"))return false;
    sourceComposeContinuation["dialogOpened"]=true;
    prepareSourceRecognitionImpl("compose");
    if(sourceRecognitionPrepared.value("state")!="preparing"){cancelSourceCompose(false);return false;}
    if(notifyLegacyUi)emit sourceComposeRecognitionRequested();
    return true;
}
bool Studio::bindNormalRoleChild(const QString&owner,const QString&queue){
    const auto id=normalRoleJob;const auto pair=normalRolePending;
    return pair&&!id.isEmpty()&&sourceComposeContinuation.value("job")==id&&sourceComposeContinuation.value("dialogOpened")==true&&
        pair->bind(db,owner,queue,[this,id]{return normalRoleMachine(id);});
}
bool Studio::bindNormalRoleDispatched(const QJsonObject&job){
    const auto id=normalRoleJob;const auto pair=normalRolePending;
    return pair&&!id.isEmpty()&&normalRoleChildJob.isEmpty()&&
        pair->bindDispatched(db,job,[this,id]{return normalRoleMachine(id);});
}
bool Studio::sealNormalRoleCompletion(const QJsonObject&job,const QJsonObject&state,const QJsonObject&summary){
    const auto id=normalRoleJob;const auto pair=normalRolePending;
    return pair&&!id.isEmpty()&&!normalRoleChildJob.isEmpty()&&job.value("id")==normalRoleChildJob&&
        pair->sealCompletion(db,job,state,summary,[this,id]{return normalRoleMachine(id);});
}
bool Studio::normalRoleChildCurrent(const QString&owner,const QString&queue)const{
    return normalRolePendingCurrent()&&normalRolePending->childBinding().value("owner")==owner&&
        normalRolePending->childBinding().value("queue")==queue;
}
void Studio::revokeNormalRole(){
    if(normalRoleJob.isEmpty())return;
    const auto id=normalRoleJob;
    if(sourceComposeContinuation.value("job")==id){cancelSourceCompose();return;}
    normalRoleJob.clear();normalRoleChildJob.clear();++normalRoleGeneration;
    stopJob(id,false,true);
}
bool Studio::confirmNormalDraftIntentReview(const QString&job,const QString&token,const QString&hash){
    auto r=readonlyIntentRuns.value(job);
    if(!normalDraftIntentCurrent(job,r,true))return false;
    const auto current=[this,job,r]{return normalDraftIntentCurrent(job,r,true);};
    const auto basis=r->normalSession->confirm(token,hash,true,r->initial,r->config,current);
    if(basis.isEmpty()){discardNormalDraftIntentReview(job);return false;}
    auto j=db.get("jobs",job);
    try{db.transaction([&]{
        require(current()&&db.get(P::space,"terminal/"+job).isEmpty()&&!db.applied("dialogue-terminal/"+job),"素材规划授权已变化");
        // Durable receipt is read-only historical evidence. It cannot
        // recreate the lost RAM session or authorize recognition / edits.
        db.put(P::space,"terminal/"+job,{{"version",2},{"kind","confirmed_intent_only"},{"writeAuthority",false},
            {"sourceEvidence","not_qualified"},{"beforeHash",r->claim.value("snapshotHash")},
            {"afterHash",ScopeEvidence::snapshotHash(r->initial)},{"candidateHash",basis.value("candidateHash")},
            {"claimHash",ScopeEvidence::snapshotHash(r->claim)},{"scopeHash",r->claim.value("scopeHash")},{"noRound",true}});
        j["status"]="completed";j["stage"]="readonly_intent_terminal";j["phase"]="已确认规划";j["reply"]="规划已确认，尚未识别或剪辑。";
        db.put("jobs",job,j);db.put("jobHeads",job,jobSummary(j));
        recordMessage(r->project,{{"id","dialogue/"+job},{"role","assistant"},{"text",j.value("reply")},{"status","done"},
            {"replyTo",r->owner},{"jobId",job},{"terminalKind","answer"}});
        db.markApplied("dialogue-terminal/"+job);
    });}catch(...){discardNormalDraftIntentReview(job);return false;}
    // Future B integration must consume a distinct native live recognition
    // approval + same intent basis while current, never replay this receipt.
    dropReadOnlyIntentProposal(job);emit conversationChanged();emit jobsChanged();return true;
}
void Studio::discardNormalDraftIntentReview(const QString&job){
    auto r=readonlyIntentRuns.value(job);auto j=db.get("jobs",job);
    if(!r||!r->normal||j.value("stage")!="readonly_intent_review"||j.value("status")!="awaiting_input")return;
    r->normalSession->cancel();readonlyIntentRuns.remove(job);epochs[job]++;
    db.transaction([&]{
        j["status"]="cancelled";j["stage"]="readonly_intent_terminal";j["phase"]="需重新发起规划";
        j["outcomeNotVerified"]=true;j["wantsExport"]=false;j.remove("outcomeVerified");
        db.put("jobs",job,j);db.put("jobHeads",job,jobSummary(j));setMessageStatus(r->project,r->owner,"stopped");
    });
    emit conversationChanged();emit jobsChanged();
}
