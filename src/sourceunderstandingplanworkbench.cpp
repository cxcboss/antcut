#include "studio.h"
#include "normaldraftrolepaired.h"
#include "sourceunderstandingplanproof.h"
#include "core/sourceunderstandingplan.h"
#include "recognizedcreativehost.h"
#include "recognizedcreativewire.h"
#include "ordinarywholeadmission.h"
#include "projectroute.h"
#include "providerfinalegressguard.h"
#include "sourceunderstandingrecognitionview.h"
#include <QTimer>
#include <QFutureWatcher>
#include <QtConcurrent>
#include <QCryptographicHash>

namespace SP=SourceUnderstandingPlanProof;
namespace CP=SourceUnderstandingCatalog;
namespace BP=UnderstandingProviderProjection;
namespace Candidate=SourceUnderstandingPlan;
namespace {
struct HeldSources{QJsonObject proof;QHash<QString,std::shared_ptr<ProposalSourceProof::LiveFile>> files;};
HeldSources hashSources(const QJsonObject&descriptors,const std::shared_ptr<ProposalSourceProof::Monitor>&monitor){
    HeldSources result;qint64 total=0;
    if(!SP::boundedSourceCount(descriptors.size()))return {};
    for(auto it=descriptors.constBegin();it!=descriptors.constEnd();++it){
        if(monitor->cancelled.load())return {};
        const auto d=it.value().toObject();
        const auto n=d.value("bytes").toInteger(-1);
        if(n<=0||n>CP::maxSourceBytes||total>SP::maxTotalSourceBytes-n)return {};
        total+=n;
        auto h=ProposalSourceProof::hashHeld(d,monitor,CP::maxSourceBytes);
        if(h.result.value("ok")!=true||!h.file)return {};
        result.proof[it.key()]=h.result;result.files.insert(it.key(),std::move(h.file));
    }
    return result;
}
QJsonObject discover(Store&db,const SP::Run&r){
    // Only this project's private explicit recognition messages are visited.
    // A2 owner permission never grants this new planner turn. Use current
    // pointers, not the mere presence of an old chunk or a digest match.
    QJsonObject found;QSet<QString> queues;int visited=0;bool ambiguous=false;
    db.visitNewest("chat/"+r.project,[&](const QString&,const QJsonObject&message){
        if(++visited>128)return false;
        const auto key=message.value("sourceUnderstandingQueue").toString();
        if(message.value("role")!="user"||!CP::fingerprint(key)||queues.contains(key)||
           (!r.composeQueue.isEmpty()&&key!=r.composeQueue))return true;
        queues.insert(key);
        const auto manifest=CP::manifest(db,key),state=CP::state(db,key),consent=manifest.value("consent").toObject();
        const auto config=consent.value("configurationFingerprint").toString();
        if(manifest.value("project")!=r.project||state.isEmpty()||!CP::consentValid(consent)||
           consent.value("mode")!="all_imported"||CP::selectedOwnerReserved(db,message.value("id").toString(),message)||
           (!r.composeQueue.isEmpty()&&(state.value("activeOwner")!=message.value("id")||message.value("status")!="done"))||
           message.value("sourceUnderstandingConsent")!=consent)return true;
        for(auto it=r.descriptors.constBegin();it!=r.descriptors.constEnd();++it){
            const auto aid=it.key();
            const auto row=CP::assetRow(r.initial,aid),asset=CP::descriptor(manifest,aid),item=CP::item(state,aid);
            if(row.isEmpty()||asset.value("rowHash")!=CP::hash(row)||item.value("digest")!=it.value().toObject().value("sha256")||
               !QStringList{"complete","partial"}.contains(item.value("state").toString()))continue;
            const auto chunks=item.value("chunks").toArray();if(chunks.size()!=1)continue;
            const auto catalog=item.value("catalogKey").toString();
            const auto cat=db.get(CP::catalogSpace,catalog);const auto pointers=cat.value("pointers").toArray();
            if(pointers.size()!=1)continue;
            const auto rid=pointers.first().toObject().value("receiptId").toString();
            const auto receipt=CP::verifiedReceipt(db,rid,cat);
            // Old queue rows may point to older receipts after an explicit
            // refresh; never promote those stale references.
            if(chunks.first().toObject().value("receiptId")!=rid||receipt.isEmpty())continue;
            QJsonObject b{{"rowHash",CP::hash(row)},{"catalog",catalog},{"receipt",rid},
                {"digest",item.value("digest")},{"profile",item.value("profile")},{"config",config},
                {"rawRef",receipt.value("rawRef")},{"chunk",receipt.value("chunkId")},
                {"ranges",QJsonArray{CP::span({0,row.value("durationMs").toInteger(-1)})}}};
            if(SP::requiresCompletedRecognition(r.proof.value("constraints").toObject())){
                b["recognitionQueue"]=key;b["recognitionOwner"]=message.value("id");
                if(item.value("state")!="complete"||receipt.value("coverage").toObject().value("processingStatus")!="complete"||
                   !SP::recognitionOwnerCurrent(db,r.project,aid,r.initial,b))continue;
            }
            if(!SP::receiptCurrent(db,r.project,aid,row,b,r.proof.value("sources").toObject().value(aid).toObject()))continue;
            if(found.contains(aid)&&found.value(aid)!=b){ambiguous=true;return false;}
            found[aid]=b;
        }
        return !ambiguous;
    });
    // The bounded index is a first-pilot limitation; do not silently
    // select older/ambiguous evidence or widen outside this project's rows.
    return !ambiguous&&visited<=128&&SP::boundedSourceCount(found.size())&&
        found.keys()==r.descriptors.keys()?found:QJsonObject{};
}
}
namespace {
bool composeEnabled(){return qEnvironmentVariableIntValue("ANTCUT_SOURCE_UNDERSTANDING_RECOGNIZE_COMPOSE_ENABLE")==1;}
const QString waitStage="await_recognition";
const QString waitMarker="sourceComposeContinuationVersion";
}
bool Studio::sourceComposeCurrent() const {
    const auto lease=sourceComposeContinuation;
    if(!normalRoleJob.isEmpty()&&lease.value("job")==normalRoleJob)return composeEnabled()&&normalRolePendingCurrent();
    if(!composeEnabled()||shuttingDown||lease.isEmpty())return false;
    const auto pid=lease.value("project").toString(),id=lease.value("job").toString(),mid=lease.value("owner").toString();
    const auto doc=db.get("documents",pid),job=db.get("jobs",id),owner=db.get("chat/"+pid,mid);
    const auto cid=job.value("connectionId").toString();
    const auto resumed=lease.value("resuming").toBool();
    auto ownerIdentity=owner;ownerIdentity.remove("status");
    if(ownerIdentity!=lease.value("ownerIdentity"))return false;
    for(auto v:db.activeJobHeads()){
        const auto row=v.toObject();
        if(row.value("id")==id||row.value("scope")!=pid&&row.value("projectId")!=pid)continue;
        if(lease.value("child").toString().isEmpty()||row.value("messageId")!=lease.value("child")||
           row.value("sourceUnderstandingQueue")!=lease.value("queue"))return false;
    }
    for(auto v:db.activeMessages(pid)){
        const auto message=v.toObject();
        if((resumed&&message.value("id")==mid)||(!resumed&&message.value("id")==lease.value("child")))continue;
        return false;
    }
    if(scope()!=pid||current.value("id")!=pid||activeConnectionId()!=cid||chatModel(cid,false,pid)!=job.value("requestedModel").toString()||
       ScopeEvidence::snapshotHash(doc)!=lease.value("documentHash")||!ProjectRoute::jobValid(db,job)||
       db.hasRoundEdits(pid,id)||db.get("paused",pid).value("value").toBool()||
       !job.value("commands").toArray().isEmpty()||job.value(waitMarker)!=1||
       owner.value("text")!=lease.value("prompt")||sourceRecognitionRequestSnapshot({})!=lease.value("snapshot"))return false;
    if(lease.contains("roleSchedule"))return roleRecognitionContinuationCurrent(lease,job,owner,doc);
    if(job.value("sourceUnderstandingPlanAtSend")!=lease.value("certificate")||
       !SP::ownerCurrent(db,job,ProviderWholeScope::current(db,job,doc))||
       job.value("sourceUnderstandingPlanAttempted")!=true||job.contains("sourceUnderstandingPlanSeal")||
       SP::descriptors(ProviderWholeScope::current(db,job,doc),doc)!=lease.value("descriptors"))return false;
    if(resumed)return job.value("stage")=="plan"&&QStringList{"queued","running"}.contains(job.value("status").toString())&&owner.value("status")=="running"&&CP::fingerprint(lease.value("queue").toString());
    return job.value("stage")==waitStage&&job.value("status")=="awaiting_input"&&owner.value("status")=="done";
}
bool Studio::suspendSourceCompose(const QJsonObject &job,const QJsonObject &doc,const QJsonObject &descriptors){
    const auto pid=job.value("projectId").toString(),id=job.value("id").toString(),mid=job.value("messageId").toString();
    const auto owner=db.get("chat/"+pid,mid),snapshot=sourceRecognitionRequestSnapshot({});
    if(!composeEnabled()||!sourceComposeContinuation.isEmpty()||job.contains(waitMarker)||!owner.value("recognizedWholeVisualAtSend").isObject()||
       snapshot.isEmpty()||snapshot.value("project")!=pid||snapshot.value("revision")!=doc.value("revision")||
       SourceRecognitionView::descriptors(doc).keys()!=descriptors.keys()||!SP::boundedSourceCount(descriptors.size()))return false;
    for(auto v:db.activeJobHeads()){
        const auto row=v.toObject();if(row.value("id")!=id&&(row.value("scope")==pid||row.value("projectId")==pid))return false;
    }
    const auto messages=db.activeMessages(pid);
    if(messages.size()!=1||messages.first().toObject().value("id")!=mid)return false;
    if(SourceRecognitionView::currentQueue(db,pid).active)return false;
    auto waiting=job;waiting["status"]="awaiting_input";waiting["stage"]=waitStage;waiting["phase"]="等待素材识别授权";
    waiting[waitMarker]=1;waiting["wantsExport"]=false;waiting["outcomeNotVerified"]=true;
    auto stopped=owner;stopped["status"]="done";
    db.transaction([&]{
        require(db.get("jobs",id)==job&&db.get("chat/"+pid,mid)==owner,"素材规划任务已变化。");
        db.put("chat/"+pid,mid,stopped);db.put("jobs",id,waiting);db.put("jobHeads",id,jobSummary(waiting));
    });
    auto ownerIdentity=owner;ownerIdentity.remove("status");
    sourceComposeContinuation={{"project",pid},{"job",id},{"owner",mid},{"ownerIdentity",ownerIdentity},{"prompt",job.value("prompt")},
        {"documentHash",ScopeEvidence::snapshotHash(doc)},{"certificate",job.value("sourceUnderstandingPlanAtSend")},
        {"snapshot",snapshot},{"descriptors",descriptors}};
    activeJobs.remove(id);releaseSourceAnalysis(id);
    if(!sourceComposeCurrent()){cancelSourceCompose(false);return true;}
    emit jobsChanged();emit conversationChanged();
    prepareSourceRecognition("compose");
    if(sourceRecognitionPrepared.value("state")!="preparing"){cancelSourceCompose(false);return true;}
    emit sourceComposeRecognitionRequested();
    QTimer::singleShot(0,this,[this]{safe([&]{pump();});});
    return true;
}
void Studio::cancelSourceCompose(bool stopChild){
    const auto lease=sourceComposeContinuation;if(lease.isEmpty())return;
    sourceComposeContinuation={};
    if(!normalRoleJob.isEmpty()&&lease.value("job")==normalRoleJob){
        ++epochs[normalRoleJob];++normalRoleGeneration;normalRoleJob.clear();normalRoleChildJob.clear();
        if(normalRolePending)normalRolePending->revoke();
        normalRolePending.reset();
    }
    ++sourceRecognitionPreviewEpoch;sourceRecognitionPrepared={};
    const auto pid=lease.value("project").toString(),id=lease.value("job").toString(),mid=lease.value("owner").toString();
    auto job=db.get("jobs",id);
    if(job.value(waitMarker)==1&&job.value("stage")==waitStage&&job.value("status")=="awaiting_input"){
        job["status"]="cancelled";job["phase"]="需重新发起剪辑";job["outcomeNotVerified"]=true;
        db.transaction([&]{db.put("jobs",id,job);db.put("jobHeads",id,jobSummary(job));setMessageStatus(pid,mid,"stopped");});
    }else if(job.value(waitMarker)==1&&lease.value("resuming").toBool()&&QStringList{"running","queued"}.contains(job.value("status").toString()))stopJob(id,false,true);
    if(stopChild){
        const auto child=lease.value("child").toString(),queue=lease.value("queue").toString();
        if(!child.isEmpty())for(auto v:db.jobsForMessages({child})){
            const auto row=v.toObject();const auto jid=row.value("id").toString();const auto actual=db.get("jobs",jid);
            if(actual.value("projectId")==pid&&actual.value("messageId")==child&&actual.value("sourceUnderstandingQueue")==queue&&
               QStringList{"running","queued"}.contains(actual.value("status").toString()))stopJob(jid,false,true);
        }
    }
    emit sourceRecognitionChanged();emit jobsChanged();emit conversationChanged();
}
void Studio::checkSourceCompose(){
    const auto lease=sourceComposeContinuation;if(lease.isEmpty())return;
    if(lease.value("entered")==true){
        // The original B2 guards now own document/source/native publication;
        // a transient project/model switch must still retire this continuation.
        const auto job=db.get("jobs",lease.value("job").toString()),snapshot=sourceRecognitionRequestSnapshot({});
        const auto pid=lease.value("project").toString(),cid=job.value("connectionId").toString();
        if(!composeEnabled()||scope()!=pid||current.value("id")!=pid||activeConnectionId()!=cid||
           chatModel(cid,false,pid)!=job.value("requestedModel").toString()||
           snapshot.value("route")!=lease.value("snapshot").toObject().value("route"))cancelSourceCompose();
        return;
    }
    if(!sourceComposeCurrent())cancelSourceCompose();
}
void Studio::sourceComposeRecognitionFinished(const QJsonObject &child){
    const auto lease=sourceComposeContinuation;
    if(lease.isEmpty()||lease.value("resuming").toBool()||child.value("messageId")!=lease.value("child")||child.value("sourceUnderstandingQueue")!=lease.value("queue"))return;
    const auto pid=lease.value("project").toString(),id=lease.value("job").toString(),mid=lease.value("owner").toString(),queue=lease.value("queue").toString();
    const auto q=SourceRecognitionView::currentQueue(db,pid);const auto summary=child.value("sourceRecognitionSummary").toObject();
    const auto count=lease.value("descriptors").toObject().size();
    const auto expectedConsent=lease.value("snapshot").toObject().value("consent").toObject();
    const auto revision=lease.value("snapshot").toObject().value("revision").toInteger(-1);
    if(!sourceComposeCurrent()||child.value("status")!="completed"||child.value("analysisOnly")!=true||child.value("projectId")!=pid||
       q.key!=queue||q.active||q.job!=db.get("jobs",child.value("id").toString())||q.owner.value("id")!=lease.value("child")||q.owner.value("status")!="done"||
       q.manifest.value("consent")!=expectedConsent||q.state.value("activeOwner")!=lease.value("child")||
       !CP::manifestCurrent(db,q.manifest,{pid,lease.value("child").toString(),revision,expectedConsent,[]{return true;}})||
       summary.value("complete").toInt()+summary.value("partial").toInt()!=count||summary.value("unknown").toInt()!=0||
       summary.value("unsupported").toInt()!=0||summary.value("remaining").toInt()!=0||summary.value("budgetStopped").toBool()){
        cancelSourceCompose(false);return;
    }
    const auto sourceRows=q.manifest.value("assets").toObject();
    if(sourceRows.keys()!=lease.value("descriptors").toObject().keys()){cancelSourceCompose(false);return;}
    if(!normalRoleJob.isEmpty()&&id==normalRoleJob){
        // finishJob carries a pre-update copy; pin the genuine native callback
        // ID, owner/queue/summary, then use the exact completed durable row.
        if(child.value("id")!=q.job.value("id")||child.value("sourceRecognitionSummary")!=q.job.value("sourceRecognitionSummary")||
           !resumeNormalRoleChild(q.job))cancelSourceCompose(false);
        return;
    }
    if(lease.contains("roleSchedule")){
        if(!resumeRoleRecognitionContinuation(lease,queue))cancelSourceCompose(false);
        return;
    }
    for(auto it=sourceRows.constBegin();it!=sourceRows.constEnd();++it){
        const auto item=CP::item(q.state,it.key());const auto chunks=item.value("chunks").toArray();
        if(!QStringList{"complete","partial"}.contains(item.value("state").toString())||chunks.size()!=1){cancelSourceCompose(false);return;}
        const auto rid=chunks.first().toObject().value("receiptId").toString();
        const auto receipt=CP::verifiedReceipt(db,rid,db.get(CP::catalogSpace,item.value("catalogKey").toString()));
        if(receipt.isEmpty()||receipt.value("coverage").toObject().value("visual").toObject().value("capturedPoints").toInteger(-1)<=0){cancelSourceCompose(false);return;}
    }
    const auto parent=db.get("jobs",id);auto next=parent;next["status"]="queued";next["stage"]="plan";next["phase"]="等待素材规划";
    next.remove("outcomeNotVerified");
    db.transaction([&]{require(db.get("jobs",id)==parent,"素材规划已变化。");
        db.put("jobs",id,next);db.put("jobHeads",id,jobSummary(next));setMessageStatus(pid,mid,"running");});
    sourceComposeContinuation["resuming"]=true;
    emit jobsChanged();emit conversationChanged();
}

QJsonObject Studio::ordinaryWholeDraftScope() const{
    if(shuttingDown||!OrdinaryWholeAdmission::enabled()||busy()||!selection.isEmpty()||!clipSelection.isEmpty())return {};
    const auto pid=scope(),cid=activeConnectionId();
    if(pid.isEmpty()||pid=="home"||current.value("id")!=pid||cid=="local"||
       !db.list("attachment/"+pid).isEmpty()||!db.activeMessages(pid,true,1).isEmpty())return {};
    for(auto v:db.activeJobHeads()){
        const auto j=v.toObject();
        if(j.value("scope")==pid||j.value("projectId")==pid)return {};
    }
    const auto doc=db.get("documents",pid),head=db.get("projects",pid);
    if(doc.value("id")!=pid||head.value("id")!=pid||head.value("revision")!=doc.value("revision")||
       !head.value("trashedAt").toString().isEmpty())return {};
    const auto source=OrdinaryWholeAdmission::inventory(doc);
    if(!source)return {};
    const auto selected=chatModel(cid,false,pid);
    const auto route=SP::route(db.get("connections",cid),selected);
    if(route.isEmpty())return {};
    const auto history=db.history(pid,1,false);
    QJsonObject config;
    try{config=connectionConfig(cid);}catch(...){return {};}
    if(config.isEmpty())return {};
    // Exact local scope. Never return descriptor/path/config fields to QML,
    // never persist or hash resolved credentials.
    return {{"project",pid},{"revision",doc.value("revision")},{"beforeHash",ScopeEvidence::snapshotHash(doc)},
        {"historyHead",history.isEmpty()?QJsonValue(0):history.first().toObject().value("seq")},
        {"connectionId",cid},{"selectedModel",selected},{"route",route},{"ranges",source.ranges},
        {"descriptors",source.descriptors},{"effectiveConnectionMemory",config}};
}
void Studio::observeOrdinaryWholeDraftScope(){
    // Draft text edits alone do not change source authority; attaching a
    // new source, creating a job or starting a chat must revoke it.
    if(!ordinaryWholeDraftPrepared.isEmpty()){
        const auto prepared=ordinaryWholeDraftPrepared.value("scope").toObject();
        if(prepared!=ordinaryWholeDraftScope()||(ordinaryWholeDraftPrepared.value("action")=="submit"&&
           ordinaryWholeCompletedBindings(prepared)!=ordinaryWholeDraftPrepared.value("bindings").toObject()))
            discardOrdinaryWholeDraft();
    }
}
void Studio::discardOrdinaryWholeDraft(){
    const bool uiActive=ordinaryWholeDraftPrepared.value("uiOnly")==true;
    ordinaryWholeDraftPrepared={};
    ordinaryWholeDraftAge.invalidate();
    if(uiActive)emit ordinaryWholeSubmissionUiChanged();
}
QVariantMap Studio::prepareOrdinaryWholeDraft(){
    discardOrdinaryWholeDraft();
    const auto snapshot=ordinaryWholeDraftScope();
    if(snapshot.isEmpty())return {{"state","unavailable"}};
    const auto token=newId();
    ordinaryWholeDraftPrepared={{"action","qualify"},{"token",token},{"scope",snapshot}};
    ordinaryWholeDraftAge.start();
    return {{"state","qualification_only"},{"token",token},
        {"sourcePolicy","current_imported"},{"sourceCount",int(snapshot.value("ranges").toObject().size())},
        {"writeAuthority",false},{"egressAuthority",false}};
}
QVariantMap Studio::qualifyOrdinaryWholeDraft(const QString&token,const QString&text){
    // Consume before any validation. A stale/wrong token cannot be retried
    // or revived by restoring old settings or project. No call to send().
    const auto prepared=ordinaryWholeDraftPrepared;
    const bool fresh=ordinaryWholeDraftAge.isValid()&&ordinaryWholeDraftAge.elapsed()<=120000;
    discardOrdinaryWholeDraft();
    if(!fresh||token.isEmpty()||prepared.value("action")!="qualify"||prepared.value("token")!=token)return {{"state","stale"}};
    auto frozen=prepared.value("scope").toObject();
    if(frozen.isEmpty()||frozen!=ordinaryWholeDraftScope())return {{"state","stale"}};
    const auto pid=frozen.value("project").toString();
    const auto decision=ProjectRoute::resolve(text,pid,db.list("projects"));
    if(decision.state!=ProjectRoute::State::Active||decision.target!=pid||decision.effective!=text||
       !decision.contextOperands.isEmpty())return {{"state","clarify"}};
    frozen.remove("effectiveConnectionMemory");
    const auto scopeHash=ScopeEvidence::snapshotHash(QJsonObject{{"event","create_draft_preview"},{"token",token},{"scope",frozen}});
    const auto doc=db.get("documents",pid);
    const auto cert=OrdinaryWholeAdmission::compile(text,doc,
        {frozen.value("ranges").toObject(),frozen.value("descriptors").toObject()},newId(),
        scopeHash,CP::hash(frozen.value("route").toObject()));
    if(cert.isEmpty())return {{"state","clarify"}};
    // These fields are a qualification result only, not a permit. No
    // certificate, alias/asset ID, source path or raw goal is returned.
    return {{"state","qualified_preview"},{"mode","ordinary_whole_v1"},
        {"sourceCount",int(frozen.value("ranges").toObject().size())},
        {"certificateHash",ScopeEvidence::snapshotHash(cert)},
        {"writeAuthority",false},{"egressAuthority",false}};
}

QJsonObject Studio::ordinaryWholeCompletedBindings(const QJsonObject&snapshot){
    if(snapshot.isEmpty())return {};
    SP::Run read;
    read.project=snapshot.value("project").toString();
    read.initial=db.get("documents",read.project);
    if(ScopeEvidence::snapshotHash(read.initial)!=snapshot.value("beforeHash"))return {};
    read.descriptors=snapshot.value("descriptors").toObject();
    ProviderWholeScope::Purpose purpose;
    purpose.source=ProviderWholeScope::Source::CurrentImported;
    purpose.constraints={{"emptyCreativeV2",true},{"noExport",true},{"importedSourceCount",read.descriptors.size()}};
    bool all=false,available=false,valid=false;
    const auto sources=ProviderWholeScope::authorizedSources(purpose,read.initial,all,available,valid);
    if(!all||!available||!valid||sources.keys()!=read.descriptors.keys())return {};
    read.proof={{"constraints",purpose.constraints},{"sources",sources}};
    // This is a read-only check of completed existing user-authorized
    // recognition, not an implicit new request or media transfer.
    return discover(db,read);
}
QVariantMap Studio::prepareOrdinaryWholeSubmission(){
    discardOrdinaryWholeDraft();
    if(!ProviderWholeScope::ordinarySubmitEnabled())return {{"state","unavailable"}};
    const auto frozen=ordinaryWholeDraftScope();
    if(frozen.isEmpty()||!QStringList{"","plain","none","auto"}.contains(activeStyleId())||
       db.get("paused",frozen.value("project").toString()).value("value").toBool())return {{"state","unavailable"}};
    const auto bindings=ordinaryWholeCompletedBindings(frozen);
    if(bindings.isEmpty())return {{"state","recognition_required"}};
    const auto token=newId();
    ordinaryWholeDraftPrepared={{"action","submit"},{"token",token},{"scope",frozen},{"bindings",bindings}};
    ordinaryWholeDraftAge.start();
    const auto route=frozen.value("route").toObject();
    // UI must present this exact route and limited egress purpose before
    // the affirmative Create Draft action. No source IDs/paths/config.
    return {{"state","consent_required"},{"token",token},{"sourcePolicy","current_imported"},
        {"sourceCount",int(bindings.size())},{"endpoint",route.value("endpoint").toString()},
        {"model",route.value("model").toString()},{"purpose","recognized_facts_plan_and_review"},
        {"factKinds",QStringList{"visual_observations","speech_observations","user_goal"}},
        {"maxRequests",2},{"rawMedia",false},{"newRecognition",false},{"autoExport",false},{"newAdditions",false}};
}
QVariantMap Studio::submitOrdinaryWholeDraft(const QString&token,const QString&text){
    return submitOrdinaryWholePrepared(token,text,false);
}
QVariantMap Studio::submitOrdinaryWholePrepared(const QString&token,const QString&text,bool uiAction){
    // Explicit affirmative action; the qualification-only token/cert
    // cannot be submitted. Consume before any branch (including rejection).
    const auto prepared=ordinaryWholeDraftPrepared;
    const bool fresh=ordinaryWholeDraftAge.isValid()&&ordinaryWholeDraftAge.elapsed()<=120000;
    discardOrdinaryWholeDraft();
    if(!ProviderWholeScope::ordinarySubmitEnabled()||!fresh||token.isEmpty()||prepared.value("action")!="submit"||
       prepared.value("token")!=token||prepared.value("uiOnly").toBool()!=uiAction||
       (uiAction&&prepared.value("uiGoal").toString()!=text))return {{"state","stale"}};
    const auto snapshot=prepared.value("scope").toObject(),bindings=prepared.value("bindings").toObject();
    if(snapshot.isEmpty()||bindings.isEmpty()||snapshot!=ordinaryWholeDraftScope()||
       !QStringList{"","plain","none","auto"}.contains(activeStyleId())||db.get("paused",snapshot.value("project").toString()).value("value").toBool()||
       ordinaryWholeCompletedBindings(snapshot)!=bindings)return {{"state","stale"}};
    const auto pid=snapshot.value("project").toString(),cid=snapshot.value("connectionId").toString(),
        selected=snapshot.value("selectedModel").toString();
    const auto doc=db.get("documents",pid),route=snapshot.value("route").toObject(),config=snapshot.value("effectiveConnectionMemory").toObject();
    if(config.value("kind")!="api"||QUrl(config.value("endpoint").toString()).toString()!=route.value("endpoint").toString())return {{"state","stale"}};
    const auto decision=ProjectRoute::resolve(text,pid,db.list("projects"));
    if(decision.state!=ProjectRoute::State::Active||decision.target!=pid||decision.effective!=text||
       !decision.contextOperands.isEmpty()||ProviderRequest::privateText(text)||SP::privatePrompt(text,doc,bindings))return {{"state","clarify"}};
    const auto mid=newId(),jid=newId();
    auto privateScope=snapshot;privateScope.remove("effectiveConnectionMemory");
    const auto scopeHash=ScopeEvidence::snapshotHash(QJsonObject{{"event","create_draft_submit"},{"token",token},{"scope",privateScope}});
    const auto routeHash=CP::hash(route);
    QJsonObject consent{{"version",1},{"action","create_draft_with_recognized_facts"},{"project",pid},{"owner",mid},
        {"revision",doc.value("revision")},{"beforeHash",ScopeEvidence::snapshotHash(doc)},{"ownerHash",ScopeEvidence::promptHash(text)},
        {"scopeHash",scopeHash},{"routeHash",routeHash},{"receiptBindingsHash",CP::hash(bindings)},
        {"descriptorHash",CP::hash(snapshot.value("descriptors").toObject())},{"sourcePolicy","current_imported"}};
    // Slot admission is only created by the native visible UI one-shot. The
    // prior raw-token and qualification APIs do not receive this new branch.
    if(uiAction&&prepared.value("uiGoalKind")==ProviderWholeScope::ordinarySlotGoalKind){
        if(!ProviderWholeScope::ordinarySemanticSlotPurpose(text))return {{"state","clarify"},{"reason","semantic_constraints_unresolved"}};
        consent["goalKind"]=ProviderWholeScope::ordinarySlotGoalKind;
    }
    const auto projectRoute=ProjectRoute::certificate(decision,pid,mid,text,doc);
    QJsonObject owner{{"id",mid},{"role","user"},{"text",text},{"status","running"},{"createdAt",nowISO()},
        {"ownerProjectRoute",projectRoute},{"connectionId",cid},{"requestedModel",selected},
        {ProviderWholeScope::ordinaryConsentKey,consent}};
    const auto cert=OrdinaryWholeAdmission::compileSubmitted(owner,doc,routeHash);
    if(cert.isEmpty())return {{"state","clarify"}};
    owner["recognizedCreativeOwner"]=cert;
    const auto whole=ProviderWholeScope::freeze(db,pid,owner,doc);
    const auto planner=SP::ownerCertificate(owner,whole,db.get("connections",cid),selected);
    if(whole.isEmpty()||planner.isEmpty()||SP::descriptors(whole,doc)!=snapshot.value("descriptors").toObject())
        return {{"state","stale"}};
    owner["providerWholeScopeAtSend"]=whole;owner["sourceUnderstandingPlanAtSend"]=planner;
    const QJsonObject job{{"id",jid},{"scope",pid},{"projectId",pid},{"messageId",mid},{"prompt",text},
        {"ownerProjectRoute",projectRoute},{"providerWholeScopeAtSend",whole},{"sourceUnderstandingPlanAtSend",planner},
        {"recognizedCreativeOwner",cert},{ProviderWholeScope::ordinaryConsentKey,consent},{"emptyCreativeV2Required",true},
        {"status","queued"},{"stage","plan"},{"phase","等待处理"},{"connectionId",cid},{"requestedModel",selected},
        {"name",doc.value("name")},{"createdAt",nowISO()},{"commands",QJsonArray{}},{"index",0},{"requiresTimelineEdit",true},
        {"wantsExport",false},{"sourceStudy",false},{"sceneNarration",false},{"autoName",false},{"adviceOnly",false},{"verifiedEditing",false}};
    // Separate process-local lease created only here. The transaction
    // atomically saves the exact unmodified owner and one queued job; no
    // generic send/dispatch/retry can create this lease from durable state.
    const auto monitor=std::make_shared<ProposalSourceProof::Monitor>(ScopeEvidence::snapshotHash(cert),pid,cid,selected,config);
    const auto latch=SP::ordinaryLatch(job,owner);
    if(latch.isEmpty())return {{"state","stale"}};
    try{
        db.transaction([&]{
            require(snapshot==ordinaryWholeDraftScope()&&ordinaryWholeCompletedBindings(snapshot)==bindings&&
                db.get("jobs",jid).isEmpty()&&db.get("chat/"+pid,mid).isEmpty()&&
                db.get(SP::ordinarySubmitSpace,"job/"+jid).isEmpty()&&db.get(SP::ordinarySubmitSpace,"owner/"+mid).isEmpty(),"本轮素材授权已变化。");
            recordMessage(pid,owner);db.put("jobs",jid,job);db.put("jobHeads",jid,jobSummary(job));db.erase("draftText",pid);
            db.put(SP::ordinarySubmitSpace,"job/"+jid,latch);db.put(SP::ordinarySubmitSpace,"owner/"+mid,latch);
            require(SP::ownerCurrent(db,job,whole)&&ProviderWholeScope::current(db,job,doc)==whole,"草稿授权待核对。");
        });
    }catch(...){return {{"state","stale"}};}
    pendingProposalProofs.insert("delegated-owner/"+jid,monitor);
    pendingDrafts.remove(pid);emit conversationChanged();emit jobsChanged();
    QTimer::singleShot(0,this,[this]{safe([&]{pump();});});
    return {{"state","submitted"},{"jobId",jid},{"sourceCount",int(bindings.size())}};
}

bool Studio::ordinaryWholeSubmissionUiEnabled() const{
    return ProviderWholeScope::ordinarySubmitEnabled();
}
QVariantMap Studio::prepareOrdinaryWholeSubmissionUi(const QString&text){
    // This call is made only by the visible explicit Create Draft action,
    // not by QML bindings or generic Send. It performs no remote request.
    discardOrdinaryWholeDraft();
    if(!ordinaryWholeSubmissionUiEnabled()||ordinaryWholeUiGeneration>=9007199254740990LL)return {{"state","unavailable"}};
    const auto pid=scope();const auto doc=db.get("documents",pid);
    const auto decision=ProjectRoute::resolve(text,pid,db.list("projects"));
    if(text.trimmed().isEmpty()||text.size()>1024||
       decision.state!=ProjectRoute::State::Active||decision.target!=pid||decision.effective!=text||
       !decision.contextOperands.isEmpty()||ProviderRequest::privateText(text)||SP::privatePrompt(text,doc))
        return {{"state","clarify"}};
    const auto goal=ProviderWholeScope::ordinaryUiGoal(text);
    const bool slotMode=ProviderWholeScope::ordinarySlotAttempt(text);
    if(!goal){
        if(slotMode&&ProviderWholeScope::ordinarySemanticSlotsEnabled())
            return {{"state","clarify"},{"reason","semantic_constraints_unresolved"}};
        return {{"state","clarify"}};
    }
    auto view=prepareOrdinaryWholeSubmission();
    // Never return a token to the UI, regardless of state.
    view.remove("token");
    if(view.value("state").toString()!="consent_required")return view;
    const auto frozen=ordinaryWholeDraftPrepared.value("scope").toObject(),bindings=ordinaryWholeDraftPrepared.value("bindings").toObject();
    auto privateScope=frozen;privateScope.remove("effectiveConnectionMemory");
    const auto scopeHash=ScopeEvidence::snapshotHash(QJsonObject{{"event","create_draft_ui_preview"},{"scope",privateScope}});
    const auto cert=OrdinaryWholeAdmission::compile(text,doc,
        {frozen.value("ranges").toObject(),frozen.value("descriptors").toObject()},newId(),
        scopeHash,CP::hash(frozen.value("route").toObject()),slotMode);
    if(cert.isEmpty()||SP::privatePrompt(text,doc,bindings)){
        discardOrdinaryWholeDraft();
        if(slotMode)return {{"state","clarify"},{"reason","semantic_constraints_unresolved"}};
        return {{"state","clarify"}};
    }
    // Native UI-only marker and exact unmodified goal are consumed by
    // the separate confirmation invokable; the old raw-token path cannot
    // accept this preview even if an internal caller obtained the token.
    ordinaryWholeDraftPrepared["uiOnly"]=true;
    ordinaryWholeDraftPrepared["uiGoal"]=text;
    if(slotMode)ordinaryWholeDraftPrepared["uiGoalKind"]=ProviderWholeScope::ordinarySlotGoalKind;
    ordinaryWholeDraftPrepared["uiGeneration"]=++ordinaryWholeUiGeneration;
    view["generation"]=ordinaryWholeUiGeneration;
    emit ordinaryWholeSubmissionUiChanged();
    return view;
}
bool Studio::ordinaryWholeSubmissionUiCurrent(const QString&text,qint64 generation) const{
    // Non-mutating current indicator. Native submit still recomputes all
    // scope, receipt and credential proofs before persisting anything.
    return ordinaryWholeSubmissionUiEnabled()&&generation>0&&ordinaryWholeDraftAge.isValid()&&ordinaryWholeDraftAge.elapsed()<=120000&&
        ordinaryWholeDraftPrepared.value("action")=="submit"&&ordinaryWholeDraftPrepared.value("uiOnly")==true&&
        ordinaryWholeDraftPrepared.value("uiGeneration").toInteger()==generation&&ordinaryWholeDraftPrepared.value("uiGoal")==text&&
        ordinaryWholeDraftPrepared.value("scope").toObject().value("project")==scope()&&
        !ordinaryWholeDraftPrepared.value("token").toString().isEmpty();
}
QVariantMap Studio::confirmOrdinaryWholeSubmissionUi(const QString&text,qint64 generation){
    if(!ordinaryWholeSubmissionUiCurrent(text,generation)){
        discardOrdinaryWholeSubmissionUi(generation);return {{"state","stale"}};
    }
    return submitOrdinaryWholePrepared(ordinaryWholeDraftPrepared.value("token").toString(),text,true);
}
void Studio::discardOrdinaryWholeSubmissionUi(qint64 generation){
    // A stale/closed UI must never revoke a newer UI or non-UI preview.
    // Public generation is a view correlation only, never a token.
    if(generation>0&&ordinaryWholeDraftPrepared.value("uiOnly")==true&&
       ordinaryWholeDraftPrepared.value("uiGeneration").toInteger()==generation)discardOrdinaryWholeDraft();
}

bool Studio::takeOrdinaryWholeChatScopeClarification(){
    const bool value=ordinaryWholeChatScopeClarified;
    ordinaryWholeChatScopeClarified=false;
    return value;
}

bool Studio::delegatedCreativeAuthorityCurrent(const std::shared_ptr<ProposalSourceProof::Monitor>&monitor) const{
    if(!monitor||monitor->cancelled.load()||monitor->ownerAdmissionHash.isEmpty()||
       monitor->ownerEffectiveConnection.isEmpty()||scope()!=monitor->ownerProject||
       current.value("id")!=monitor->ownerProject||activeConnectionId()!=monitor->ownerConnection||
       chatModel(monitor->ownerConnection,false,monitor->ownerProject)!=monitor->ownerModel)return false;
    try{return connectionConfig(monitor->ownerConnection)==monitor->ownerEffectiveConnection;}
    catch(...){return false;}
}
void Studio::observeDelegatedCreativeAuthority(){
    // Synchronous observation at each real settings/route mutation. A
    // cancelled token is monotonic, even when the value is restored.
    for(const auto&key:pendingProposalProofs.keys())if(key.startsWith("delegated-owner/"))
        if(const auto monitor=pendingProposalProofs.value(key))
            if(!delegatedCreativeAuthorityCurrent(monitor))monitor->cancelled.store(true);
    for(const auto&id:activeJobs){
        const auto run=SP::get(this,id);
        if(run&&run->monitor&&!run->monitor->ownerAdmissionHash.isEmpty()&&
           !delegatedCreativeAuthorityCurrent(run->monitor)&&!run->monitor->cancelled.exchange(true))queueAdvance(id);
    }
}
void Studio::invalidateDelegatedCreativeProofs(bool reschedule){
    discardOrdinaryWholeDraft();
    // Do not revive a delegated owner by returning to an old project or
    // connection while its async native/semantic proof is running.
    for(const auto&key:pendingProposalProofs.keys())if(key.startsWith("delegated-owner/"))
        if(const auto monitor=pendingProposalProofs.value(key))monitor->cancelled.store(true,std::memory_order_relaxed);
    for(const auto&id:activeJobs){
        const auto run=SP::get(this,id);
        if(run&&run->monitor&&!run->monitor->ownerAdmissionHash.isEmpty()){
            run->monitor->cancelled.store(true,std::memory_order_relaxed);
            if(reschedule)queueAdvance(id);
        }
    }
}
bool Studio::sourceUnderstandingPlanLive(const QJsonObject&job,const QJsonObject&doc,bool post) const{
    const auto id=job.value("id").toString(),pid=job.value("projectId").toString(),cid=job.value("connectionId").toString();
    const auto run=SP::get(const_cast<Studio*>(this),id);
    if(!run||shuttingDown||!activeJobs.contains(id)||epochs.value(id)!=run->epoch||
       scope()!=pid||current.value("id")!=pid||run->monitor->cancelled.load()||
       activeConnectionId()!=cid||chatModel(cid,false,pid)!=job.value("requestedModel").toString()||
       job.value("status")!="running"||!SP::ownerCurrent(db,job,run->proof)||!ProjectRoute::jobValid(db,job)||
       db.get("chat/"+pid,run->owner).value("status")!="running"||!SP::heldCurrent(*run))return false;
    const auto delegatedClaim=job.value("recognizedCreativeOwner").toObject();
    if(ProviderWholeScope::leaseMode(delegatedClaim)||!run->monitor->ownerAdmissionHash.isEmpty()){
        if(!ProviderWholeScope::leaseRouteEnabled(delegatedClaim)||!ProviderWholeScope::leaseMode(delegatedClaim)||
           run->monitor->ownerAdmissionHash!=ScopeEvidence::snapshotHash(delegatedClaim)||!delegatedCreativeAuthorityCurrent(run->monitor))return false;
    }
    if(ProviderWholeScope::ordinaryMode(delegatedClaim)&&
       delegatedClaim.value("descriptorHash")!=CP::hash(run->descriptors))return false;
    if(job.contains("recognizedCreativeOwner")&&!run->semanticConnectionMemory.isEmpty()){
        try{if(connectionConfig(cid)!=run->semanticConnectionMemory)return false;}
        catch(...){return false;}
    }
    if(!run->composeQueue.isEmpty()&&(!composeEnabled()||sourceComposeContinuation.value("job")!=id||
       sourceComposeContinuation.value("entered")!=true||sourceComposeContinuation.value("queue")!=run->composeQueue||
       sourceRecognitionRequestSnapshot({}).value("route")!=sourceComposeContinuation.value("snapshot").toObject().value("route")))return false;
    const auto actual=ProviderWholeScope::current(db,job,doc);
    if(actual!=run->proof||!post&&ScopeEvidence::snapshotHash(doc)!=ScopeEvidence::snapshotHash(run->initial))return false;
    if(run->seal.isEmpty())return !post&&job.value("stage")=="plan";
    QJsonObject initial;
    if(!ProviderWholeScope::nativeRoundCurrent(db,job,doc,run->proof,&initial)||
       SP::durable(db,job,run->proof,initial)!=run->seal||run->seal.value("heldHash")!=CP::hash(run->held)||SP::descriptors(run->proof,doc)!=run->descriptors)return false;
    return true;
}
void Studio::beginSourceUnderstandingPlan(QJsonObject j){
    const auto id=j.value("id").toString(),pid=j.value("projectId").toString(),mid=j.value("messageId").toString(),
        cid=j.value("connectionId").toString(),selected=j.value("requestedModel").toString();
    const auto doc=db.get("documents",pid),proof=ProviderWholeScope::current(db,j,doc);
    const auto reject=[&](const QString&reason){j["outcomeNotVerified"]=true;j["outcomePartial"]=false;j["wantsExport"]=false;updateJob(j);failJob(id,reason);};
    if(j.value("stage")!="plan"||!SP::ownerCurrent(db,j,proof)||!Candidate::emptyDraft(doc)||
       !j.value("commands").toArray().isEmpty()||db.hasRoundEdits(pid,id)||scope()!=pid||current.value("id")!=pid||
       activeConnectionId()!=cid||chatModel(cid,false,pid)!=selected||!ProjectRoute::jobValid(db,j)||
       db.get("chat/"+pid,mid).value("status")!="running"){
        reject("本轮原片编排授权已变化。");return;}
    if(SP::privatePrompt(j.value("prompt").toString(),doc)){
        completeDialogue(j,"请描述画面，不用素材名。",true);return;
    }
    // Persisted attempted latch is never cleared or retried in this turn,
    // even if a helper failure/invalid response arrives with no edits.
    if(SP::get(this,id))return;
    const bool continued=j.value(waitMarker)==1&&sourceComposeContinuation.value("job")==id&&
        sourceComposeContinuation.value("resuming")==true&&!sourceComposeContinuation.value("entered").toBool()&&sourceComposeCurrent();
    if((j.value("sourceUnderstandingPlanAttempted").toBool()&&!continued)||j.contains("sourceUnderstandingPlanSeal")){
        reject("识别方案已中断，请重新发起。");return;}
    const auto delegatedClaim=j.value("recognizedCreativeOwner").toObject();
    const auto admission=pendingProposalProofs.take("delegated-owner/"+id);
    const bool delegated=ProviderWholeScope::leaseMode(delegatedClaim);
    if(delegated||admission){
        if(!delegated||!ProviderWholeScope::leaseRouteEnabled(delegatedClaim)||!admission||!delegatedCreativeAuthorityCurrent(admission)||
           admission->ownerAdmissionHash!=ScopeEvidence::snapshotHash(delegatedClaim)||continued){
            reject("委托选材须重新发起。");return;
        }
    }
    auto run=std::make_shared<SP::Run>();
    if(delegated){run->monitor=admission;run->semanticConnectionMemory=admission->ownerEffectiveConnection;}
    run->id=id;run->project=pid;run->owner=mid;run->epoch=epochs.value(id);
    if(continued){run->composeQueue=sourceComposeContinuation.value("queue").toString();sourceComposeContinuation["entered"]=true;}
    run->initial=doc;run->proof=proof;run->certificate=j.value("sourceUnderstandingPlanAtSend").toObject();
    QString unsupported;
    run->descriptors=SP::descriptors(proof,doc,&unsupported);
    if(ProviderWholeScope::ordinaryMode(delegatedClaim)&&
       delegatedClaim.value("descriptorHash")!=CP::hash(run->descriptors)){
        reject("原片对象已变化，请重新发起。");return;
    }
    if(run->descriptors.isEmpty()){
        if(!unsupported.isEmpty())completeDialogue(j,unsupported,true);
        else reject("原片待核对。");
        return;
    }
    SP::runs()[this].insert(id,run);
    j["sourceUnderstandingPlanAttempted"]=true;j["phase"]="核对素材证据";j["progress"]=.18;updateJob(j);
    const auto active=[this,id,run]{
        if(shuttingDown||SP::get(this,id)!=run||epochs.value(id)!=run->epoch||!activeJobs.contains(id))return false;
        const auto j=db.get("jobs",id),actual=db.get("documents",run->project);
        return sourceUnderstandingPlanLive(j,actual,false);
    };
    auto *watch=new QFutureWatcher<HeldSources>(this);
    connect(watch,&QFutureWatcherBase::finished,this,[this,id,pid,mid,cid,selected,run,watch,active]{
        watch->deleteLater();
        if(shuttingDown||SP::get(this,id)!=run||epochs.value(id)!=run->epoch||!activeJobs.contains(id))return;
        const auto fail=[&](QString why){
            auto live=db.get("jobs",id);live["wantsExport"]=false;live["outcomeNotVerified"]=true;
            live["outcomePartial"]=db.hasRoundEdits(pid,id);updateJob(live);failJob(id,why);
        };
        try{
            const auto hashed=watch->result();run->held=hashed.proof;run->files=hashed.files;
            if(!active()){fail("原片内容已变化。");return;}
            const auto bindings=discover(db,*run);
            const auto submittedCert=db.get("jobs",id).value("recognizedCreativeOwner").toObject();
            const bool ordinary=ProviderWholeScope::ordinaryMode(submittedCert);
            if(ordinary&&(bindings.isEmpty()||CP::hash(bindings)!=submittedCert.value("receiptBindingsHash"))){
                fail("已识别素材记录已变化，请重新发起。");return;
            }
            if(bindings.isEmpty()){
                if(!ordinary&&run->composeQueue.isEmpty()&&suspendSourceCompose(db.get("jobs",id),run->initial,run->descriptors))return;
                completeDialogue(db.get("jobs",id),run->composeQueue.isEmpty()?QStringLiteral("请先识别当前素材。"):QStringLiteral("素材证据不足，请重新识别。"),true);return;
            }
            QHash<QString,QList<TimelineUnderstandingProjection::Interval>> ranges;
            QList<BP::QualifiedSource> proofs;
            for(auto it=bindings.constBegin();it!=bindings.constEnd();++it){
                const auto aid=it.key();const auto b=it.value().toObject(),row=CP::assetRow(run->initial,aid),desc=run->descriptors.value(aid).toObject();
                const auto scope=run->proof.value("sources").toObject().value(aid).toObject();
                const auto fresh=[this,run,aid,b,scope,active]{
                    return active()&&SP::receiptCurrent(db,run->project,aid,CP::assetRow(run->initial,aid),b,scope)&&
                        (!SP::requiresCompletedRecognition(run->proof.value("constraints").toObject())||
                         SP::recognitionOwnerCurrent(db,run->project,aid,run->initial,b));
                };
                const auto digest=b.value("digest").toString(),config=b.value("config").toString();
                const auto allowed=b.value("ranges").toArray();const auto profile=b.value("profile").toObject();
                CP::SourcePermit permit{aid,digest,config,profile,desc.value("bytes").toInteger(),fresh};
                const auto refs=CP::currentReferences(db,{pid,mid,run->initial.value("revision").toInteger(-1),permit,allowed,active});
                if(refs.size()!=1||refs.first().receiptId!=b.value("receipt").toString()||refs.first().rawRef!=b.value("rawRef").toString()||
                   refs.first().chunkId!=b.value("chunk").toString()){fail("素材证据待核对。");return;}
                ranges.insert(aid,{{0,row.value("durationMs").toInteger()}});
                SourceUnderstanding::Grant grant{pid,mid,aid,digest,profile,allowed,{refs.first().rawRef},fresh};
                proofs.append({aid,ScopeEvidence::snapshotHash(row),digest,grant,[fresh,digest]{return fresh()?digest:QString{};}});
            }
            const auto freeze=BP::FrozenProjection::freeze(run->initial,pid,mid,run->initial.value("revision").toInteger(),{},ranges,BP::Access::SourceEvidence);
            const auto projection=freeze.compose(db,[this,pid]{return db.get("documents",pid);},active,proofs);
            // Every authorized source must have genuine usable observations
            // before asking a model to choose a relevant subset. Capturing
            // empty/all-unknown frames does not justify silently rejecting
            // them as irrelevant. A qualified visual-only partial is fine.
            const auto projected=projection.payload.value("sources").toArray();
            bool meaningful=projection.current&&projected.size()==run->descriptors.size();
            for(auto v:projected){
                const auto row=v.toObject(),obs=row.value("observations").toObject();
                bool hasEvidence=false;
                for(auto f:obs.value("frames").toArray()){
                    const auto frame=f.toObject();
                    hasEvidence|=!frame.value("scene").toString().trimmed().isEmpty()||
                        !frame.value("events").toArray().isEmpty()||!frame.value("visibleText").toArray().isEmpty();
                }
                if(run->composeQueue.isEmpty())for(auto c:obs.value("speech").toArray())
                    hasEvidence|=!c.toObject().value("text").toString().trimmed().isEmpty();
                meaningful&=row.value("evidenceStatus")=="observations_only"&&hasEvidence;
            }
            if(!active()){fail("本轮素材已变化。");return;}
            if(!meaningful){completeDialogue(db.get("jobs",id),"素材观察不足，请重新识别。",true);return;}
            // Claimed semantic owner never enters the old generic planner.
            const auto semanticOwner=db.get("chat/"+pid,mid);
            const auto semanticCert=semanticOwner.value("recognizedCreativeOwner").toObject();
            if(!semanticCert.isEmpty()||db.get("jobs",id).contains("recognizedCreativeOwner")){
                if(!RecognizedCreativeOwner::enabled()||semanticCert.isEmpty()||!active()){
                    fail("语义草稿授权待核对。");return;
                }
                QHash<QString,QString> digests;QJsonObject privateProofs;
                for(auto it=bindings.begin();it!=bindings.end();++it){
                    const auto b=it.value().toObject(),profile=b.value("profile").toObject();
                    const auto aid=it.key();digests[aid]=b.value("digest").toString();
                    if(!SP::recognitionOwnerCurrent(db,pid,aid,run->initial,b)){
                        fail("素材识别记录已变化。");return;
                    }
                    privateProofs[aid]=QJsonObject{{"receiptHash",b.value("receipt")},
                        {"profileHash",CP::hash(profile)},{"heldHash",CP::hash(run->held.value(aid).toObject())},
                        {"videoStream",profile.value("videoStream")},{"audioStream",profile.value("audioStream")},
                        {"videoTimeBaseNumerator",profile.value("videoTimebaseNumerator")},{"videoTimeBaseDenominator",profile.value("videoTimebaseDenominator")},
                        {"audioTimeBaseNumerator",profile.value("audioTimebaseNumerator")},{"audioTimeBaseDenominator",profile.value("audioTimebaseDenominator")}};
                }
                const auto nonce=RoleCompositionSkeleton::freshNonce();
                const auto frozen=RecognizedCreativeContract::Frozen::freeze(run->initial,semanticCert.value("hard").toObject(),
                    semanticCert.value("brief").toObject(),projection,digests,privateProofs,nonce,{pid,mid,id});
                const auto route=run->certificate.value("route").toObject(),config=connectionConfig(cid);
                if(!run->monitor->ownerAdmissionHash.isEmpty()){
                    if(config!=run->semanticConnectionMemory||!delegatedCreativeAuthorityCurrent(run->monitor)){
                        fail("委托模型连接已变化。");return;
                    }
                }else run->semanticConnectionMemory=config;
                QJsonObject conn{{"kind","api"},{"endpoint",route.value("endpoint")},{"model",route.value("model")},{"sessionId",nonce}};
                if(config.value("apiKey").isString())conn["apiKey"]=config.value("apiKey");
                const auto currentJob=db.get("jobs",id);
                const auto request=RecognizedCreativeWire::planner(frozen,semanticCert,semanticOwner,run->initial,currentJob,route,conn,active);
                if(request.isEmpty()||run->sent||!active()){fail("语义素材方案待核对。");return;}
                run->sent=true;
                const auto payloadHash=request.value("sourceUnderstandingEnvelope").toObject().value("sha256").toString();
                launchWorker(id,request,[this,id,pid,mid,cid,run,active,bindings,frozen,payloadHash](QJsonObject result,QString err){
                    if(shuttingDown||SP::get(this,id)!=run||epochs.value(id)!=run->epoch||!activeJobs.contains(id))return;
                    const auto reject=[&](QString reason){auto j=db.get("jobs",id);j["wantsExport"]=false;
                        j["outcomeNotVerified"]=true;j["outcomePartial"]=db.hasRoundEdits(pid,id);updateJob(j);failJob(id,reason);};
                    try{
                        if(!err.isEmpty()||!active()||result.contains("commands")||!result.value("candidate").isObject()){
                            reject("语义素材规划未通过核对。");return;}
                        logUsage(result,{{"id",id},{"projectId",pid},{"connectionId",cid},{"model",run->certificate.value("route").toObject().value("model")}},"plan");
                        const auto model=result.value("candidate").toObject();const auto selected=frozen.select(model);
                        if(!selected||!active()||!run->seal.isEmpty()){
                            reject("语义素材规划超出授权范围。");return;}
                        auto j=db.get("jobs",id);
                        const auto selectionHash=CP::hash(selected.binding);
                        const QJsonObject seal{{"version",1},{"job",id},{"project",pid},{"owner",mid},{"revision",run->proof.value("revision")},
                            {"certificate",run->certificate},{"wholeProofHash",ScopeEvidence::snapshotHash(run->proof)},
                            {"initialHash",ScopeEvidence::snapshotHash(run->initial)},{"sources",bindings},
                            {"projectionHash",payloadHash},{"candidateHash",CP::hash(model)},{"command",selected.command},{"heldHash",CP::hash(run->held)},
                            {"recognizedCreativeSelectionHash",selectionHash}};
                        QJsonArray analysis;QJsonObject ranges;
                        for(auto it=bindings.begin();it!=bindings.end();++it){
                            const auto aid=it.key();const auto b=it.value().toObject(),src=run->proof.value("sources").toObject().value(aid).toObject();
                            analysis.append(QJsonObject{{"assetId",aid},{"ref",b.value("rawRef")},{"contentId",b.value("digest")},
                                {"sourceRanges",b.value("ranges")},{"signature",src.value("signature")},{"path",src.value("path")},{"cached",true}});
                            ranges[aid]=b.value("ranges");
                        }
                        j["analysis"]=analysis;j["analysisRanges"]=ranges;j["sourceUnderstandingPlanSeal"]=CP::hash(seal);
                        j["recognizedCreativeSelectionHash"]=selectionHash;
                        run->verifyResult=[frozen,model,selected](const QJsonObject&before,QJsonObject after){
                            if(after.value("revision")==before.value("revision"))after["revision"]=before.value("revision").toInteger()+1;
                            return !frozen.actualBinding(model,after,CP::hash(selected.command)).isEmpty();};
                        run->semanticNativeBinding=[frozen,model](const QJsonObject&job,const QString&step,const QJsonObject&before,
                                const QJsonObject&after,const QJsonObject&receipt){
                            return RecognizedCreativeHost::actualBinding(frozen,model,job,step,before,after,receipt);};
                        run->semanticReviewPayload=[frozen,model](const QJsonObject&actual,const QString&nativeHash,const QString&nonce){
                            return frozen.review(model,actual,nativeHash,nonce).payload;};
                        run->semanticPersistReview=[frozen,model](Store&store,const QJsonObject&job,const QString&step,const QJsonObject&actual,
                                const QString&nonce,const QString&routeHash,const QJsonObject&response,const std::function<bool()>&current){
                            return RecognizedCreativeHost::persistSemantic(store,frozen,model,job,step,actual,nonce,routeHash,response,current);};

                        db.transaction([&]{
                            require(active()&&db.get(SP::sealSpace,id).isEmpty(),"语义素材授权已变化。");
                            db.put(SP::sealSpace,id,seal);db.put("jobs",id,j);db.put("jobHeads",id,jobSummary(j));
                            require(SP::durable(db,j,run->proof,run->initial)==seal,"语义素材证据待核对。");
                        });
                        run->seal=seal;
                        if(!sourceUnderstandingPlanLive(j,run->initial,false)){reject("语义素材授权已变化。");return;}
                        acceptCommands(j,{{"commands",QJsonArray{selected.command}}},false);
                    }catch(...){reject("语义素材规划核对失败。");}
                });
                return;
            }
            const auto candidate=Candidate::FrozenCandidate::freeze(db,id,projection,proofs,active);
            if(!active()){fail("本轮素材已变化。");return;}
            if(!candidate.frozen()){completeDialogue(db.get("jobs",id),"素材证据不足，请重新识别。",true);return;}
            const auto route=run->certificate.value("route").toObject(),config=connectionConfig(cid);
            if(route.isEmpty()||config.value("kind")!="api"||!active()){fail("视觉规划连接待核对。");return;}
            QJsonObject wireConnection{{"kind","api"},{"endpoint",route.value("endpoint")},{"model",route.value("model")},{"sessionId",id}};
            if(config.value("apiKey").isString())wireConnection["apiKey"]=config.value("apiKey");
            const auto prompt=db.get("jobs",id).value("prompt").toString();
            if(SP::privatePrompt(prompt,run->initial,bindings)){
                completeDialogue(db.get("jobs",id),"请描述画面，不用素材名。",true);return;
            }
            const QJsonObject payload{{"prompt",prompt},{"projection",candidate.providerProjection()}};
            const auto bytes=QJsonDocument(payload).toJson(QJsonDocument::Compact);
            const auto payloadHash=QString::fromLatin1(QCryptographicHash::hash(bytes,QCryptographicHash::Sha256).toHex());
            const QJsonObject envelope{{"version",1},{"payloadJson",QString::fromUtf8(bytes)},{"sha256",payloadHash}};
            // Independent final assertion on exactly the opaque B2 bytes
            // for the new recognized-current-bin route. Never fall back to
            // a raw project payload when the assertion rejects.
            if(db.get("chat/"+pid,mid).contains("recognizedWholeVisualAtSend")&&
               !ProviderFinalEgressGuard::validate(envelope,run->initial,db.get("jobs",id)).allowed()){
                fail("素材规划资料待核对。");return;
            }
            const QJsonObject request{{"op","sourceUnderstandingPlan"},{"prompt",prompt},
                {"sourceUnderstandingEnvelope",envelope},{"plannerRoute",route},{"connection",wireConnection}};
            auto live=db.get("jobs",id);live["phase"]="理解素材并规划";live["progress"]=.35;updateJob(live);
            if(!active()||run->sent){fail("本轮规划授权已变化。");return;}
            run->sent=true;
            launchWorker(id,request,[this,id,pid,mid,cid,run,active,bindings,proofs,candidate,payloadHash](QJsonObject result,QString err){
                if(shuttingDown||SP::get(this,id)!=run||epochs.value(id)!=run->epoch||!activeJobs.contains(id))return;
                const auto reject=[&](QString why){
                    auto live=db.get("jobs",id);live["wantsExport"]=false;live["outcomeNotVerified"]=true;
                    live["outcomePartial"]=db.hasRoundEdits(pid,id);updateJob(live);failJob(id,why);};
                try{
                    if(!err.isEmpty()||!active()||result.contains("commands")||!result.value("candidate").isObject()){
                        reject("素材规划未通过核对。");return;}
                    logUsage(result,{{"id",id},{"projectId",pid},{"connectionId",cid},{"model",run->certificate.value("route").toObject().value("model")}},"plan");
                    const auto model=result.value("candidate").toObject();
                    const auto validated=candidate.validate(db,model,proofs,active);
                    if(validated.disposition()==Candidate::Disposition::Clarify){
                        completeDialogue(db.get("jobs",id),"素材观察不足，请补充剪辑要求。",true);return;}
                    if(validated.disposition()!=Candidate::Disposition::Candidate||!active()){
                        reject("素材规划超出授权范围。");return;}
                    auto live=db.get("jobs",id);
                    const auto command=validated.nativeCandidate();
                    const QJsonObject seal{{"version",1},{"job",id},{"project",pid},{"owner",mid},{"revision",run->proof.value("revision")},
                        {"certificate",run->certificate},{"wholeProofHash",ScopeEvidence::snapshotHash(run->proof)},
                        {"initialHash",ScopeEvidence::snapshotHash(run->initial)},{"sources",bindings},
                        {"projectionHash",payloadHash},{"candidateHash",CP::hash(model)},{"command",command},{"heldHash",CP::hash(run->held)}};
                    QJsonArray analysis;QJsonObject nativeRanges;
                    for(auto it=bindings.constBegin();it!=bindings.constEnd();++it){
                        const auto aid=it.key();const auto b=it.value().toObject(),src=run->proof.value("sources").toObject().value(aid).toObject();
                        analysis.append(QJsonObject{{"assetId",aid},{"ref",b.value("rawRef")},{"contentId",b.value("digest")},
                            {"sourceRanges",b.value("ranges")},{"signature",src.value("signature")},{"path",src.value("path")},{"cached",true}});
                        nativeRanges[aid]=b.value("ranges");
                    }
                    live["analysis"]=analysis;live["analysisRanges"]=nativeRanges;live["sourceUnderstandingPlanSeal"]=CP::hash(seal);
                    // No model content or credentials in this live verifier;
                    // the validated native candidate is immutable.
                    run->verifyResult=[candidate,validated](const QJsonObject &before,const QJsonObject&after){
                        return candidate.verifyNativeResult(validated,before,after);};
                    db.transaction([&]{
                        require(active()&&db.get(SP::sealSpace,id).isEmpty(),"素材规划授权已变化。");
                        db.put(SP::sealSpace,id,seal);
                        db.put("jobs",id,live);db.put("jobHeads",id,jobSummary(live));
                        require(SP::durable(db,live,run->proof,run->initial)==seal,"素材规划证据待核对。");
                    });
                    run->seal=seal;
                    if(!sourceUnderstandingPlanLive(live,run->initial,false)){reject("素材规划授权已变化。");return;}
                    acceptCommands(live,{{"commands",QJsonArray{command}}},false);
                }catch(const std::exception&){reject("素材规划核对失败。");}
            });
        }catch(const std::exception&){fail("素材规划准备失败。");}
    });
    watch->setFuture(QtConcurrent::run([d=run->descriptors,monitor=run->monitor]{return hashSources(d,monitor);}));
}
void Studio::advanceSourceUnderstandingExecution(QJsonObject j){
    const auto id=j.value("id").toString(),pid=j.value("projectId").toString();
    const auto run=SP::get(this,id);const auto doc=db.get("documents",pid);
    const auto reject=[&](QString why){
        j=db.get("jobs",id);j["outcomeNotVerified"]=true;j["outcomePartial"]=db.hasRoundEdits(pid,id);
        j["wantsExport"]=false;updateJob(j);failJob(id,why);};
    const auto index=j.value("index").toInt(-1);const auto commands=j.value("commands").toArray();
    if(!run||run->seal.isEmpty()||commands.size()!=1||index<0||index>1||
       !sourceUnderstandingPlanLive(j,doc,index==1)){reject("原片核对已中断，保存状态待核对。");return;}
    const auto command=commands.first().toObject();const auto step=id+"/"+command.value("stepId").toString();
    if(index==0){
        if(db.applied(step)||db.hasRoundEdits(pid,id)){reject("已存在写入，待核对。");return;}
        executeCommand(j,command);return;
    }
    const auto receipt=db.get("wholeStyleWriteReceipts",step);
    const auto receiptCurrent=[&]{
        return receipt.value("sourceUnderstandingPlanSeal")==j.value("sourceUnderstandingPlanSeal")&&
            receipt.value("beforeHash")==run->seal.value("initialHash")&&receipt.value("afterHash")==ScopeEvidence::snapshotHash(doc)&&
            receipt.value("afterRevision")==doc.value("revision")&&db.applied(step)&&db.applied("delta/"+pid+"/"+step)&&
            db.hasRoundEdits(pid,id)&&run->verifyResult&&run->verifyResult(run->initial,doc);
    };
    if(!receiptCurrent()||(RecognizedCreativeHost::marked(j)&&
       RecognizedCreativeHost::currentActual(db,j,step,doc).isEmpty())){
        reject("草稿已保存，结果待核对。");return;
    }
    if(run->postchecking)return;
    if(run->postverified){reject("已保存草稿，本轮核对已结束。");return;}
    run->postchecking=true;
    j["phase"]="核对已保存草稿";j["progress"]=.88;updateJob(j);
    if(SP::get(this,id)!=run||!activeJobs.contains(id)||epochs.value(id)!=run->epoch)return;
    auto *watch=new QFutureWatcher<HeldSources>(this);
    connect(watch,&QFutureWatcherBase::finished,this,[this,id,pid,run,watch,step,receipt]{
        watch->deleteLater();
        if(shuttingDown||SP::get(this,id)!=run||epochs.value(id)!=run->epoch||!activeJobs.contains(id))return;
        auto live=db.get("jobs",id);const auto actual=db.get("documents",pid);
        HeldSources verified;try{verified=watch->result();}catch(...){verified={};}
        run->postchecking=false;
        if(verified.proof!=run->held||verified.files.size()!=run->descriptors.size()||!sourceUnderstandingPlanLive(live,actual,true)||
           db.get("wholeStyleWriteReceipts",step)!=receipt||receipt.value("afterHash")!=ScopeEvidence::snapshotHash(actual)||
           !run->verifyResult||!run->verifyResult(run->initial,actual)){
            live["outcomeNotVerified"]=true;live["outcomePartial"]=db.hasRoundEdits(pid,id);live["wantsExport"]=false;
            updateJob(live);failJob(id,"草稿已保存，原片或结果待核对。");return;
        }
        run->postverified=true;
        // Audit the independently repeated actual byte proof and native
        // receipt. This durable hash is evidence only, never permission
        // to reproduce a lost process-local edit or a second network call.
        live["sourceUnderstandingPlanPostProof"]=CP::hash({{"seal",live.value("sourceUnderstandingPlanSeal")},
            {"after",receipt.value("afterHash")},{"nativeReceipt",CP::hash(receipt)},{"sourceBytes",CP::hash(verified.proof)}});
        if(RecognizedCreativeHost::marked(live)){
            const auto partial=[this,id,pid](QString reason){auto j=db.get("jobs",id);
                j["outcomeNotVerified"]=true;j["outcomePartial"]=db.hasRoundEdits(pid,id);
                j["creativeGoalVerified"]=false;j["wantsExport"]=false;updateJob(j);failJob(id,reason);};
            const auto record=RecognizedCreativeHost::currentActual(db,live,step,actual);
            if(!RecognizedCreativeOwner::enabled()||record.isEmpty()||run->semanticReviewSent||
               !run->semanticReviewPayload||!run->semanticPersistReview){partial("草稿已保存，语义复检待核对。");return;}
            live["phase"]="核对语义选材";live["progress"]=.94;updateJob(live);
            const auto postProof=live.value("sourceUnderstandingPlanPostProof");
            const auto afterHash=ScopeEvidence::snapshotHash(actual);
            const auto route=run->certificate.value("route").toObject();
            const auto liveCurrent=[this,id,pid,run,step,postProof,afterHash,record]{
                if(shuttingDown||SP::get(this,id)!=run||epochs.value(id)!=run->epoch||!activeJobs.contains(id))return false;
                const auto j=db.get("jobs",id),d=db.get("documents",pid);
                return j.value("sourceUnderstandingPlanPostProof")==postProof&&ScopeEvidence::snapshotHash(d)==afterHash&&
                    sourceUnderstandingPlanLive(j,d,true)&&RecognizedCreativeHost::currentActual(db,j,step,d)==record;
            };
            const auto nonce=RoleCompositionSkeleton::freshNonce();
            const auto payload=run->semanticReviewPayload(actual,record.value("nativeReceiptHash").toString(),nonce);
            const auto bytes=QJsonDocument(payload).toJson(QJsonDocument::Compact);
            const QJsonObject envelope{{"version",1},{"payloadJson",QString::fromUtf8(bytes)},
               {"sha256",QString::fromLatin1(QCryptographicHash::hash(bytes,QCryptographicHash::Sha256).toHex())}};
            const auto config=connectionConfig(live.value("connectionId").toString());
            QJsonObject conn{{"kind","api"},{"endpoint",route.value("endpoint")},{"model",route.value("model")},{"sessionId",nonce}};
            if(config.value("apiKey").isString())conn["apiKey"]=config.value("apiKey");
            if(!liveCurrent()||payload.isEmpty()||bytes.size()>BP::maxPayloadBytes||config.value("kind")!="api"||
               !ProviderFinalEgressGuard::validate(envelope,actual,live).allowed()){
                partial("草稿已保存，语义复检待核对。");return;}
            run->semanticReviewSent=true;
            const QJsonObject req{{"op","recognizedCreativeReview"},{"sourceUnderstandingEnvelope",envelope},{"plannerRoute",route},{"connection",conn}};
            launchWorker(id,req,[this,id,pid,run,step,nonce,route,liveCurrent,partial](QJsonObject response,QString error){
                if(!liveCurrent()){
                    if(!shuttingDown&&SP::get(this,id)==run&&epochs.value(id)==run->epoch&&activeJobs.contains(id))
                        partial("草稿已保存，原片或授权已变化。");
                    return;
                }
                if(!error.isEmpty()||response.contains("commands")||!response.value("review").isObject()){
                    partial("草稿已保存，语义复检未完成。");return;}
                const auto result=response.value("review").toObject();
                auto *proofWatcher=new QFutureWatcher<HeldSources>(this);
                connect(proofWatcher,&QFutureWatcherBase::finished,this,[this,id,pid,run,step,nonce,route,liveCurrent,partial,result,proofWatcher]{
                    proofWatcher->deleteLater();
                    if(!liveCurrent()){
                        if(!shuttingDown&&SP::get(this,id)==run&&epochs.value(id)==run->epoch&&activeJobs.contains(id))
                            partial("草稿已保存，原片或授权已变化。");
                        return;
                    }
                    HeldSources fresh;try{fresh=proofWatcher->result();}catch(...){fresh={};}
                    auto j=db.get("jobs",id);const auto doc=db.get("documents",pid);
                    if(fresh.proof!=run->held||fresh.files.size()!=run->descriptors.size()||!liveCurrent()||
                       !run->semanticPersistReview(db,j,step,doc,nonce,CP::hash(route),result,liveCurrent)){
                        partial("草稿已保存，语义复检待核对。");return;}
                    const auto review=db.get(RecognizedCreativeHost::reviewSpace,step);
                    const auto state=review.value("review").toObject().value("semanticReviewStatus");
                    j["semanticReviewStatus"]=state;j["recognizedCreativeReviewHash"]=CP::hash(review);j["creativeGoalVerified"]=false;
                    updateJob(j);
                    if(state!="model_supported"){partial("草稿已保存，选材效果待确认。");return;}
                    run->semanticReviewVerified=true;finishJob(j);
                });
                proofWatcher->setFuture(QtConcurrent::run([d=run->descriptors,monitor=run->monitor]{return hashSources(d,monitor);}));
            });
            return;
        }
        finishJob(live);
    });
    watch->setFuture(QtConcurrent::run([d=run->descriptors,monitor=run->monitor]{return hashSources(d,monitor);}));
}

bool Studio::sourceUnderstandingPlanPostVerified(const QJsonObject &job,const QJsonObject &document) const{
    const auto run=SP::get(const_cast<Studio*>(this),job.value("id").toString());
    if(!run||!run->postverified||!run->verifyResult||!sourceUnderstandingPlanLive(job,document,true)||
       !run->verifyResult(run->initial,document))return false;
    const auto commands=job.value("commands").toArray();
    if(commands.size()!=1)return false;
    const auto step=run->id+"/"+commands.first().toObject().value("stepId").toString();
    const auto receipt=db.get("wholeStyleWriteReceipts",step);
    if(RecognizedCreativeHost::marked(job)){
        const auto review=db.get(RecognizedCreativeHost::reviewSpace,step);
        const auto actual=RecognizedCreativeHost::currentActual(db,job,step,document);
        if(!run->semanticReviewVerified||actual.isEmpty()||review.value("actualRecordHash")!=CP::hash(actual)||
           review.value("sourcePlanPostProof")!=job.value("sourceUnderstandingPlanPostProof")||
           job.value("recognizedCreativeReviewHash")!=CP::hash(review)||
           review.value("review").toObject().value("semanticReviewStatus")!="model_supported")return false;
    }
    return !receipt.isEmpty()&&job.value("sourceUnderstandingPlanPostProof")==CP::hash({{"seal",job.value("sourceUnderstandingPlanSeal")},
        {"after",receipt.value("afterHash")},{"nativeReceipt",CP::hash(receipt)},{"sourceBytes",CP::hash(run->held)}});
}
