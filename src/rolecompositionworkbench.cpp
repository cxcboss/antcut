#include "studio.h"
#include "common.h"
#include "rolecompositionowner.h"
#include "normaldraftroleauthority.h"
#include "rolecompositionsemanticowner.h"
#include "ownerauthorityexclusive.h"
#include "rolecompositiondiscovery.h"
#include "sourceunderstandingrecognitionview.h"
#include "providerrequest.h"
#include "projectroute.h"
#include "core/diagnostics.h"
#include <QFutureWatcher>
#include <QTimer>

namespace R=RoleCompositionPlan;
namespace D=SourceUnderstandingMultiRoleDiscovery::RoleV2;
namespace N=RoleCompositionCommit;
namespace V=SourceRecognitionView;
namespace U=SourceUnderstandingMultiRoleDiscovery::RoleUniverse;
namespace S=RoleCompositionSkeleton;
namespace O=RoleCompositionSemanticOwner;
namespace {
const QString semanticMode="semantic_role_candidate",acceptedKey="roleSkeletonAccepted";
const QString acceptedSpace="roleComposition/semantic/accepted";
bool roleContinuationEnabled(){return qEnvironmentVariableIntValue("ANTCUT_ROLE_RECOGNIZE_COMPOSE_ENABLE")==1&&
    qEnvironmentVariableIntValue("ANTCUT_SOURCE_UNDERSTANDING_RECOGNIZE_COMPOSE_ENABLE")==1;}
// The existing recognizer accepts ONLY allImported. Never silently broaden
// a role's authorized subset to include unrelated imported or unknown rows.
bool exactRoleRecognitionScope(const QJsonObject&schedule,const QJsonObject&doc){
    auto ids=schedule.value("videos").toObject().keys();
    ids.append(schedule.value("audio").toObject().value("assetId").toString());
    ids.append(schedule.value("caption").toObject().value("assetId").toString());
    ids.sort();
    QStringList imported;
    for(auto v:doc.value("assets").toArray()){
        const auto row=v.toObject();
        if(Edit::isImportedAsset(row))imported.append(row.value("id").toString());
    }
    imported.sort();
    return !ids.contains(QString{})&&ids.size()>=3&&ids==imported&&ids==V::descriptors(doc).keys();
}
bool semanticEnabled(){return U::enabled()&&qEnvironmentVariableIntValue("ANTCUT_ROLE_COMPOSITION_SEMANTIC_ENABLE")==1;}
}
namespace RoleCompositionHost {
struct Run {
    QJsonObject grant,receipt;
    QString text;
    std::shared_ptr<ProposalSourceProof::Monitor> monitor=std::make_shared<ProposalSourceProof::Monitor>();
    std::shared_ptr<D::Run> discovery;
    std::shared_ptr<const D::Verified> verified;
    N::Hooks proof;
    bool started=false,postVerified=false,semantic=false,sent=false,universeStarted=false;
    QJsonObject authority,route,projectRoute,initial,qualified,accepted;
    QString credentialFingerprint;
    // Set ONLY by the successful native pair publication. Immutable RAM
    // records authenticate provenance even after the awaiting rows advance.
    struct NormalOrigin {
        QJsonObject lineage,claim,attempt,child,publication,baseJob,baseOwner;
        V::Queue queue;
        quint64 epoch=0,generation=0;
    };
    std::shared_ptr<const NormalOrigin> normal;
    std::shared_ptr<U::Run> universe;
    std::shared_ptr<const U::Verified> universeVerified;
    S::Frozen candidate;
};
}
bool Studio::roleCompositionV2Enabled() const {
    return qEnvironmentVariableIntValue("ANTCUT_ROLE_COMPOSITION_V2_ENABLE")==1&&
        qEnvironmentVariableIntValue("ANTCUT_SOURCE_UNDERSTANDING_ENABLE")==1&&
        qEnvironmentVariableIntValue("ANTCUT_SOURCE_UNDERSTANDING_LOCAL_KINDS_ENABLE")==1;
}
bool Studio::roleCompositionV2Attempt(const QString&text) const {
    return roleCompositionV2Enabled()&&scope()!="home"&&
        (RoleCompositionOwner::authorize(text,db.get("documents",scope()),{}).state!=RoleCompositionOwner::State::Other||
         (semanticEnabled()&&O::attempt(text)));
}
bool Studio::handleRoleCompositionV2(const QString&ownerId,const QString&text,bool uncontested){
    if(!roleCompositionV2Enabled()||scope()=="home")return false;
    const auto pid=scope();const auto doc=db.get("documents",pid);
    const bool semantic=semanticEnabled()&&O::attempt(text);
    const auto parsed=RoleCompositionOwner::authorize(text,doc,{});
    if(!semantic&&parsed.state==RoleCompositionOwner::State::Other)return false;
    const auto question=[&](const QString&why){
        const auto jid=newId();
        QJsonObject job{{"id",jid},{"scope",pid},{"projectId",pid},{"messageId",ownerId},{"prompt",text},
            {"name","编排素材"},{"status","awaiting_input"},{"stage","awaiting_input"},{"phase","待补充"},
            {"reply",why},{"needsInputQuestion",why},{"outcomeNotVerified",true},{"outcomePartial",false},
            {"wantsExport",false},{"commands",QJsonArray{}},{"createdAt",nowISO()}};
        db.transaction([&]{
            recordMessage(pid,{{"id",ownerId},{"role","user"},{"text",text},{"status","done"},{"createdAt",nowISO()}});
            db.put("jobs",jid,job);db.put("jobHeads",jid,jobSummary(job));
            recordMessage(pid,{{"id","dialogue/"+jid},{"role","assistant"},{"text",why},{"status","done"},
                {"replyTo",ownerId},{"jobId",jid},{"terminalKind","question"}});
            db.markApplied("dialogue-terminal/"+jid);db.erase("draftText",pid);
        });
        pendingDrafts.remove(pid);emit conversationChanged();emit jobsChanged();return true;
    };
    if(!uncontested||busy()||db.get("paused",pid).value("value").toBool()||current.value("id")!=pid||
        !ProjectRoute::messageValid(db,pid,QJsonObject{{"text",text},{"connectionId","local"}}))
        return question("请先结束当前任务。");
    // Owner names are local exact selectors, not outbound text. Actual paths/
    // credentials remain prohibited and no generic provider request is used.
    if(ProviderRequest::privateText(text))return question("请使用素材名称。");
    if(!semantic&&parsed.state!=RoleCompositionOwner::State::Ready)return question(parsed.question.isEmpty()?QStringLiteral("请核对编排范围。"):parsed.question);
    if(!SourceUnderstandingPlan::emptyDraft(doc))return question("请在空白草稿编排。");
    const auto q=V::currentQueue(db,pid);
    if(q.active||(q.key.isEmpty()&&(!semantic||!roleContinuationEnabled())))return question("请先识别所选素材。");
    if(semantic){
        auto a=O::compile(text,doc);
        if(a.isEmpty())return question(O::clarify(text,doc));
        const auto jid=newId(),cid=activeConnectionId(),model=chatModel(cid,false,pid);
        const auto route=U::destination(db.get("connections",cid),model);
        if(route.isEmpty())return question("请选择可用的模型连接。");
        QJsonObject config;
        try{config=connectionConfig(cid);}catch(...){return question("请核对模型连接。");}
        const auto fingerprint=SourceUnderstanding::hash({{"apiKey",config.value("apiKey")}});
        const auto projectRoute=ProjectRoute::resolve(text,pid,db.list("projects"));
        if(projectRoute.state!=ProjectRoute::State::Active||projectRoute.target!=pid||projectRoute.effective!=text)
            return question("请在当前项目重新发起。");
        const auto pr=ProjectRoute::certificate(projectRoute,pid,ownerId,text,doc);
        if(q.key.isEmpty()){
            if(!roleContinuationEnabled()||!sourceComposeContinuation.isEmpty()||!exactRoleRecognitionScope(a,doc))
                return question("请先识别所选素材。");
            const auto snapshot=sourceRecognitionRequestSnapshot({});
            if(snapshot.isEmpty()||snapshot.value("project")!=pid||snapshot.value("revision")!=doc.value("revision"))
                return question("请核对素材识别范围。");
            QJsonObject owner{{"id",ownerId},{"role","user"},{"text",text},{"status","done"},{"createdAt",nowISO()},
                {"connectionId",cid},{"requestedModel",model},{"ownerProjectRoute",pr},{U::routeKey,route}};
            QJsonObject job{{"id",jid},{"scope",pid},{"projectId",pid},{"messageId",ownerId},{"name","编排素材"},
                {"prompt",text},{"connectionId",cid},{"requestedModel",model},{"ownerProjectRoute",pr},{"status","awaiting_input"},
                {"stage","await_recognition"},{"phase","等待素材识别授权"},{"createdAt",nowISO()},{"requiresTimelineEdit",true},
                {"adviceOnly",false},{"wantsExport",false},{"analysisOnly",false},{"verifiedEditing",false},
                {"outcomeNotVerified",true},{"outcomePartial",false},{"sourceComposeContinuationVersion",1},
                {"commands",QJsonArray{}},{"authorityMode",semanticMode},{U::routeKey,route}};
            try{db.transaction([&]{
                require(db.get("documents",pid)==doc&&db.get("jobs",jid).isEmpty()&&db.get("chat/"+pid,ownerId).isEmpty()&&!busy(),"草稿已变化。");
                recordMessage(pid,owner);db.put("jobs",jid,job);db.put("jobHeads",jid,jobSummary(job));db.erase("draftText",pid);
            });}catch(...){if(!db.get("chat/"+pid,ownerId).isEmpty())return true;return question("草稿已变化，请重试。");}
            auto identity=owner;identity.remove("status");
            sourceComposeContinuation={{"project",pid},{"job",jid},{"owner",ownerId},{"ownerIdentity",identity},{"prompt",text},
                {"documentHash",ScopeEvidence::snapshotHash(doc)},{"snapshot",snapshot},{"descriptors",V::descriptors(doc)},
                {"roleSchedule",a},{"roleRoute",route},{"roleProjectRoute",pr},{"roleCredentialFingerprint",fingerprint}};
            pendingDrafts.remove(pid);emit conversationChanged();emit jobsChanged();
            if(!sourceComposeCurrent()){cancelSourceCompose(false);return true;}
            prepareSourceRecognition("compose");
            if(sourceRecognitionPrepared.value("state")!="preparing"){cancelSourceCompose(false);return true;}
            emit sourceComposeRecognitionRequested();return true;
        }
        a["version"]=S::version;a["project"]=pid;a["owner"]=ownerId;a["job"]=jid;
        a["epoch"]=QString::number(epochs.value(jid));a["revision"]=doc.value("revision");
        a["beforeHash"]=ScopeEvidence::snapshotHash(doc);a["ownerHash"]=ScopeEvidence::promptHash(text);
        a["queue"]=q.key;a["queueGeneration"]=q.state.value("generation");a["routeHash"]=SourceUnderstanding::hash(route);
        if(!U::inspect(a,doc).valid())return question("请核对素材范围。");
        auto r=std::make_shared<RoleCompositionHost::Run>();r->semantic=true;r->authority=a;r->route=route;
        r->initial=doc;r->text=text;r->credentialFingerprint=fingerprint;r->projectRoute=pr;
        QJsonObject owner{{"id",ownerId},{"role","user"},{"text",text},{"status","running"},{"createdAt",nowISO()},
            {"connectionId",cid},{"requestedModel",model},{"ownerProjectRoute",pr},{U::authorityKey,a},{U::routeKey,route}};
        QJsonObject job{{"id",jid},{"scope",pid},{"projectId",pid},{"messageId",ownerId},{"name","编排素材"},
            {"prompt",text},{"connectionId",cid},{"requestedModel",model},{"ownerProjectRoute",pr},{"status","queued"},
            {"stage",U::stage},{"phase","等待处理"},{"progress",0.0},{"createdAt",nowISO()},{"requiresTimelineEdit",true},
            {"adviceOnly",false},{"wantsExport",false},{"analysisOnly",false},{"verifiedEditing",false},
            {"commands",QJsonArray{}},{"authorityMode",semanticMode},{U::authorityKey,a},{U::routeKey,route}};
        try{db.transaction([&]{
            require(db.get("documents",pid)==doc&&db.get("jobs",jid).isEmpty()&&db.get("chat/"+pid,ownerId).isEmpty()&&!busy(),"草稿已变化。");
            recordMessage(pid,owner);db.put("jobs",jid,job);db.put("jobHeads",jid,jobSummary(job));db.erase("draftText",pid);
        });}catch(...){if(!db.get("chat/"+pid,ownerId).isEmpty())return true;return question("草稿已变化，请重试。");}
        roleCompositionRuns.insert(jid,r);pendingDrafts.remove(pid);emit conversationChanged();emit jobsChanged();
        QTimer::singleShot(0,this,[this]{safe([&]{pump();});});return true;
    }
    const auto jid=newId();auto draft=parsed.schedule;
    draft["version"]=R::version;draft["project"]=pid;draft["owner"]=ownerId;draft["job"]=jid;
    draft["epoch"]=QString::number(epochs.value(jid));draft["revision"]=doc.value("revision");
    draft["beforeHash"]=ScopeEvidence::snapshotHash(doc);draft["ownerHash"]=ScopeEvidence::promptHash(text);draft["queue"]=q.key;
    draft["routeHash"]=SourceUnderstanding::hash(QJsonObject{{"version",R::version},{"route","local_exact_role_schedule"},
        {"project",pid},{"queue",q.key}});
    const auto grant=D::qualify(db,draft);
    if(grant.isEmpty())return question("请核对素材时长和识别结果。");
    const auto run=std::make_shared<RoleCompositionHost::Run>();run->grant=grant;run->text=text;
    QJsonObject owner{{"id",ownerId},{"role","user"},{"text",text},{"status","running"},{"createdAt",nowISO()},
        {"connectionId","local"},{"requestedModel",QString{}},{N::grantKey,grant}};
    QJsonObject job{{"id",jid},{"scope",pid},{"projectId",pid},{"messageId",ownerId},{"name","编排素材"},
        {"prompt",text},{"connectionId","local"},{"requestedModel",QString{}},{"status","queued"},
        {"stage","role_composition_prepare"},{"phase","等待处理"},{"progress",0.0},{"createdAt",nowISO()},
        {"requiresTimelineEdit",true},{"adviceOnly",false},{"wantsExport",false},{"analysisOnly",false},
        {"sourceStudy",false},{"sceneNarration",false},{"autoName",false},{"verifiedEditing",false},
        {"commands",QJsonArray{}},{"authorityMode","local_exact_role_schedule"},{N::grantKey,grant}};
    try{
        db.transaction([&]{
            require(db.get("documents",pid)==doc&&db.get("jobs",jid).isEmpty()&&
                db.get("chat/"+pid,ownerId).isEmpty()&&!busy(),"草稿已变化。");
            recordMessage(pid,owner);db.put("jobs",jid,job);db.put("jobHeads",jid,jobSummary(job));db.erase("draftText",pid);
        });
    }catch(...){
        if(!db.get("chat/"+pid,ownerId).isEmpty())return true;
        return question("草稿已变化，请重试。");
    }
    roleCompositionRuns.insert(jid,run);
    pendingDrafts.remove(pid);emit conversationChanged();emit jobsChanged();
    QTimer::singleShot(0,this,[this]{safe([&]{pump();});});
    return true;
}
bool Studio::roleRecognitionContinuationCurrent(const QJsonObject&lease,const QJsonObject&job,const QJsonObject&owner,const QJsonObject&doc) const{
    if(!roleContinuationEnabled()||!semanticEnabled()||!roleCompositionV2Enabled()||lease.value("resuming")==true||
       job.value("status")!="awaiting_input"||job.value("stage")!="await_recognition"||owner.value("status")!="done"||
       job.value("authorityMode")!=semanticMode||job.value("requiresTimelineEdit")!=true||job.value("wantsExport")==true||
       job.value("analysisOnly")==true||job.value("adviceOnly")==true||job.contains(U::authorityKey)||owner.contains(U::authorityKey)||
       job.contains(N::grantKey)||owner.contains(N::grantKey)||job.contains(acceptedKey)||owner.contains(acceptedKey)||
       !OwnerAuthorityExclusive::only(OwnerAuthorityExclusive::Family::RoleComposition,job,owner)||
       job.value("id")!=lease.value("job")||job.value("messageId")!=lease.value("owner")||
       job.value("scope")!=lease.value("project")||job.value("projectId")!=lease.value("project")||
       job.value("prompt")!=lease.value("prompt")||owner.value("text")!=lease.value("prompt")||
       owner.value("role")!="user"||owner.value("id")!=lease.value("owner")||
       job.value(U::routeKey)!=lease.value("roleRoute")||owner.value(U::routeKey)!=lease.value("roleRoute")||
       job.value("ownerProjectRoute")!=lease.value("roleProjectRoute")||owner.value("ownerProjectRoute")!=lease.value("roleProjectRoute")||
       owner.value("connectionId")!=job.value("connectionId")||owner.value("requestedModel")!=job.value("requestedModel"))return false;
    const auto cid=job.value("connectionId").toString(),model=job.value("requestedModel").toString();
    if(U::destination(db.get("connections",cid),model)!=lease.value("roleRoute"))return false;
    try{if(SourceUnderstanding::hash({{"apiKey",connectionConfig(cid).value("apiKey")}})!=lease.value("roleCredentialFingerprint"))return false;}
    catch(...){return false;}
    const auto compiled=O::compile(lease.value("prompt").toString(),doc);
    return !compiled.isEmpty()&&compiled==lease.value("roleSchedule")&&exactRoleRecognitionScope(compiled,doc)&&
        V::descriptors(doc)==lease.value("descriptors");
}
bool Studio::resumeRoleRecognitionContinuation(const QJsonObject&lease,const QString&queue){
    const auto pid=lease.value("project").toString(),mid=lease.value("owner").toString(),id=lease.value("job").toString();
    const auto doc=db.get("documents",pid),job=db.get("jobs",id),owner=db.get("chat/"+pid,mid);
    const auto q=V::currentQueue(db,pid);
    if(sourceComposeContinuation!=lease||!sourceComposeCurrent()||q.key!=queue||q.active||q.owner.value("id")!=lease.value("child"))return false;
    auto a=lease.value("roleSchedule").toObject();
    const auto route=lease.value("roleRoute").toObject();
    a["version"]=S::version;a["project"]=pid;a["owner"]=mid;a["job"]=id;
    a["epoch"]=QString::number(epochs.value(id));a["revision"]=doc.value("revision");
    a["beforeHash"]=ScopeEvidence::snapshotHash(doc);a["ownerHash"]=ScopeEvidence::promptHash(lease.value("prompt").toString());
    a["queue"]=queue;a["queueGeneration"]=q.state.value("generation");a["routeHash"]=SourceUnderstanding::hash(route);
    if(!U::inspect(a,doc).valid())return false;
    // This only advances qualification; RoleUniverse independently checks
    // each actual catalog receipt and held bytes before any planner POST.
    auto r=std::make_shared<RoleCompositionHost::Run>();r->semantic=true;r->authority=a;r->route=route;
    r->initial=doc;r->text=lease.value("prompt").toString();r->credentialFingerprint=lease.value("roleCredentialFingerprint").toString();
    r->projectRoute=lease.value("roleProjectRoute").toObject();
    auto next=job,user=owner;
    next["status"]="queued";next["stage"]=U::stage;next["phase"]="等待素材规划";next["progress"]=0.;
    next.remove("outcomeNotVerified");next[U::authorityKey]=a;user["status"]="running";user[U::authorityKey]=a;
    try{db.transaction([&]{
        require(sourceComposeCurrent()&&db.get("jobs",id)==job&&db.get("chat/"+pid,mid)==owner&&V::currentQueue(db,pid).state==q.state,"编排授权已变化。");
        db.put("chat/"+pid,mid,user);db.put("jobs",id,next);db.put("jobHeads",id,jobSummary(next));
    });}catch(...){return false;}
    roleCompositionRuns.insert(id,r);sourceComposeContinuation={};
    emit jobsChanged();emit conversationChanged();return true;
}
namespace H62=NormalDraftRoleHandoff;
namespace Pair62=NormalDraftRolePaired;
namespace Auth62=NormalDraftRoleAuthority;
namespace {
const QString normalPublication="normalDraftRoleHandoff/v1/role";
bool sameRecognition(const V::Queue&a,const V::Queue&b){
    return !a.active&&!b.active&&a.key==b.key&&a.manifest==b.manifest&&a.state==b.state&&a.job==b.job&&a.owner==b.owner;
}
}
bool Studio::resumeNormalRoleChild(const QJsonObject&completed){
    const auto pair=normalRolePending;const auto id=normalRoleJob;
    if(!pair||id.isEmpty()||!normalRolePendingCurrent()||roleCompositionRuns.contains(id)||
       !roleCompositionV2Enabled()||!semanticEnabled())return false;
    const auto lease=pair->envelope(),basis=lease.value("normalBasis").toObject();
    const auto pid=lease.value("project").toString(),mid=lease.value("owner").toString();
    const auto old=db.get("jobs",id),user=db.get("chat/"+pid,mid),doc=db.get("documents",pid);
    const auto cid=old.value("connectionId").toString(),model=old.value("requestedModel").toString();
    const auto machine=[this,id]{return normalRoleMachine(id);};
    const auto state=machine();const auto queue=V::currentQueue(db,pid);
    if(normalRoleChildJob.isEmpty()||normalRoleChildJob!=completed.value("id")||!state.current||queue.job!=completed||queue.active||!db.get(normalPublication,id).isEmpty())return false;
    try{
        auto cfg=connectionConfig(cid);cfg["model"]=model;
        const auto authority=Auth62::compilePaired(db,*pair,completed,cfg,state.ownerEpoch,machine);
        const auto route=U::destination(db.get("connections",cid),model);
        if(authority.isEmpty()||!U::inspect(authority,doc).valid()||route.isEmpty()||
           SourceUnderstanding::hash(route)!=authority.value("routeHash")||authority.value("beforeHash")!=basis.value("beforeHash"))return false;
        auto r=std::make_shared<RoleCompositionHost::Run>();
        r->semantic=true;r->authority=authority;r->route=route;r->initial=doc;
        r->text=lease.value("prompt").toString();r->projectRoute=old.value("ownerProjectRoute").toObject();
        r->credentialFingerprint=SourceUnderstanding::hash({{"apiKey",cfg.value("apiKey")}});
        auto n=std::make_shared<RoleCompositionHost::Run::NormalOrigin>();
        n->lineage=lease.value("normalHandoff").toObject();n->claim=old.value(H62::P::claimKey).toObject();
        n->attempt=db.get(H62::P::space,"attempt/"+id);n->child=pair->childBinding();
        n->epoch=state.ownerEpoch;n->generation=state.credentialGeneration;n->queue=queue;
        n->publication={{"version",1},{"parent",id},{"owner",mid},{"project",pid},{"lineageHash",H62::C::hash(n->lineage)},
            {"childHash",H62::C::hash(n->child)},{"completionHash",H62::C::hash(completed)},
            {"queueGeneration",queue.state.value("generation")},{"authorityHash",H62::C::hash(authority)}};
        auto next=old,owner=user;
        next["status"]="queued";next["stage"]=U::stage;next["phase"]="等待素材规划";next["progress"]=0.;
        next["authorityMode"]=semanticMode;next[U::routeKey]=route;next[U::authorityKey]=authority;
        owner["status"]="running";owner[U::routeKey]=route;owner[U::authorityKey]=authority;
        n->baseJob=next;n->baseOwner=owner;r->normal=n;
        db.transaction([&]{
            require(normalRolePending==pair&&normalRolePendingCurrent()&&db.get("jobs",id)==old&&db.get("chat/"+pid,mid)==user&&
                sameRecognition(V::currentQueue(db,pid),queue)&&db.get(normalPublication,id).isEmpty(),"素材编排授权已变化。");
            db.put(normalPublication,id,n->publication);db.put("jobs",id,next);db.put("jobHeads",id,jobSummary(next));db.put("chat/"+pid,mid,owner);
        });
        // Non-reentrant publication; pending pair permanently retired before
        // signalling/pumping. Crash in the gap: no RAM proof/no dispatch.
        roleCompositionRuns.insert(id,r);pair->revoke();normalRolePending.reset();sourceComposeContinuation={};
        emit jobsChanged();emit conversationChanged();
        QTimer::singleShot(0,this,[this]{safe([&]{pump();});});
        return true;
    }catch(...){return false;}
}
void Studio::observeNormalRoleDocument(){
    const auto id=normalRoleJob;
    if(id.isEmpty())return;
    if(normalRolePending){if(!normalRolePendingCurrent())revokeNormalRole();return;}
    const auto r=roleCompositionRuns.value(id);
    if(!r||!r->normal||scope()!=r->authority.value("project")){revokeNormalRole();return;}
    const auto doc=db.get("documents",scope());
    if(doc==r->initial)return;
    const auto j=db.get("jobs",id);
    // Only the direct CAS just verified by this exact RAM role lease may
    // publish its saved document. Any other same-event edit/undo revokes.
    if(r->postVerified&&!r->receipt.isEmpty()&&r->receipt.value("afterHash")==ScopeEvidence::snapshotHash(doc)&&
       roleCompositionV2Committed(j))return;
    revokeNormalRole();
}
bool Studio::normalRolePlannerEgressCurrent(const QString&id,const QJsonObject&request)const{
    const auto r=roleCompositionRuns.value(id);
    if(!r||!r->normal||!r->sent||id!=normalRoleJob||!roleCompositionSemanticLive(id,true)||r->qualified.isEmpty()||
        U::qualified(const_cast<Store&>(db),r->universe,r->universeVerified)!=r->qualified||
        !R::keys(request,{"op","connection","sourceUnderstandingEnvelope","plannerRoute"})||
        request.value("plannerRoute")!=r->route.value("route"))return false;
    const auto bytes=S::wire(r->candidate.providerProjection());const auto route=r->route.value("route").toObject(),wire=request.value("connection").toObject();
    const QJsonObject sealed{{"version",1},{"payloadJson",QString::fromUtf8(bytes)},
        {"sha256",QString::fromLatin1(QCryptographicHash::hash(bytes,QCryptographicHash::Sha256).toHex())}};
    return !bytes.isEmpty()&&request.value("sourceUnderstandingEnvelope")==sealed&&wire.value("model")==route.value("model")&&
        wire.value("endpoint")==route.value("endpoint")&&wire.value("kind")=="api"&&
        (R::keys(wire,{"kind","model","endpoint"})||(R::keys(wire,{"kind","model","endpoint","apiKey"})&&wire.value("apiKey")==""));
}
bool Studio::advanceNormalRoleOnly(const QJsonObject&j){
    const auto id=j.value("id").toString();const auto r=roleCompositionRuns.value(id);
    if(!r||!r->normal||id!=normalRoleJob||db.get("jobs",id)!=j)return false;
    if(j.value("stage")==U::stage&&roleCompositionSemanticLive(id,true)){beginRoleCompositionSemantic(j);return true;}
    if(j.value("stage")=="role_composition_prepare"&&roleCompositionV2Live(id,true)){beginRoleCompositionV2(j);return true;}
    return false; // original universal P deny, never generic mutation.
}
void Studio::dropRoleCompositionV2(const QString&id){
    if(auto run=roleCompositionRuns.take(id)){
        if(run->normal&&id==normalRoleJob){normalRoleJob.clear();normalRoleChildJob.clear();++normalRoleGeneration;}
        run->monitor->cancelled.store(true);D::cancel(run->discovery);U::cancel(run->universe);
    }
}
bool Studio::roleCompositionV2Live(const QString&id,bool before) const {
    const auto r=roleCompositionRuns.value(id);if(!r)return false;
    const auto&g=r->grant;const auto pid=g.value("project").toString(),turn=g.value("owner").toString();
    const auto j=db.get("jobs",id),owner=db.get("chat/"+pid,turn),doc=db.get("documents",pid);
    bool epochOk=false;const auto epoch=g.value("epoch").toString().toULongLong(&epochOk);
    if(!OwnerAuthorityExclusive::only(OwnerAuthorityExclusive::Family::RoleComposition,j,owner)||
       !roleCompositionV2Enabled()||shuttingDown||r->monitor->cancelled.load()||!activeJobs.contains(id)||
       !epochOk||epochs.value(id)!=epoch||scope()!=pid||current.value("id")!=pid||
       db.get("paused",pid).value("value").toBool()||j.value("status")!="running"||j.value("scope")!=pid||
       j.value("projectId")!=pid||j.value("messageId")!=turn||j.value("id")!=id||
       (!r->semantic&&(j.value("connectionId")!="local"||j.value("authorityMode")!="local_exact_role_schedule"))||j.value("requiresTimelineEdit")!=true||j.value("wantsExport")==true||
       j.value(N::grantKey)!=g||owner.value(N::grantKey)!=g||owner.value("id")!=turn||owner.value("role")!="user"||
       owner.value("status")!="running"||owner.value("text")!=r->text||j.value("prompt")!=r->text||
       ScopeEvidence::promptHash(r->text)!=g.value("ownerHash")||!ProjectRoute::jobValid(db,j))
        return false;
    if(r->semantic&&!roleCompositionSemanticLive(id,false))return false;
    const auto stage=j.value("stage").toString();
    if(before)return stage=="role_composition_prepare"&&R::validate(doc,g);
    return stage=="role_composition_prepare"||stage=="role_composition_native_committed";
}
bool Studio::roleCompositionV2Committed(const QJsonObject&job) const {
    const auto id=job.value("id").toString();const auto r=roleCompositionRuns.value(id);
    if(!r||!r->postVerified||!roleCompositionV2Live(id,false)||!r->proof.heldCurrent||
       job.value("stage")!="role_composition_native_committed")return false;
    const auto&g=r->grant;const auto pid=g.value("project").toString();
    const auto doc=db.get("documents",pid),receipt=db.get(N::receiptSpace,id);
    return !receipt.isEmpty()&&receipt==r->receipt&&job.value("roleCompositionV2Receipt")==SourceUnderstanding::hash(receipt)&&
        receipt.value("grantHash")==SourceUnderstanding::hash(g)&&receipt.value("beforeHash")==g.value("beforeHash")&&
        receipt.value("beforeRevision")==g.value("revision")&&receipt.value("afterRevision")==doc.value("revision")&&
        receipt.value("afterHash")==ScopeEvidence::snapshotHash(doc)&&db.applied(N::appliedKey(id))&&
        db.hasSingleActiveAIRoundEdit(pid,id)&&r->proof.heldCurrent(doc)&&r->proof.leaseCurrent&&r->proof.leaseCurrent();
}
bool Studio::roleCompositionSemanticLive(const QString&id,bool selection) const{
    auto r=roleCompositionRuns.value(id);if(!r||!r->semantic||!semanticEnabled()||shuttingDown||
       r->monitor->cancelled.load()||!activeJobs.contains(id))return false;
    const auto a=r->authority;const auto pid=a.value("project").toString(),mid=a.value("owner").toString();
    const auto j=db.get("jobs",id),owner=db.get("chat/"+pid,mid),doc=db.get("documents",pid);
    const auto cid=j.value("connectionId").toString(),model=j.value("requestedModel").toString();
    if(!OwnerAuthorityExclusive::only(OwnerAuthorityExclusive::Family::RoleComposition,j,owner)||
       a.value("epoch")!=QString::number(epochs.value(id))||scope()!=pid||current.value("id")!=pid||
       db.get("paused",pid).value("value").toBool()||j.value("status")!="running"||owner.value("status")!="running"||
       owner.value("id")!=mid||owner.value("role")!="user"||owner.value("text")!=r->text||
       j.value("prompt")!=r->text||j.value("id")!=id||j.value("scope")!=pid||j.value("projectId")!=pid||
       j.value("messageId")!=mid||j.value("authorityMode")!=semanticMode||j.value("requiresTimelineEdit")!=true||
       j.value("wantsExport")==true||j.value("analysisOnly")==true||j.value("adviceOnly")==true||
       j.value(U::authorityKey)!=a||owner.value(U::authorityKey)!=a||j.value(U::routeKey)!=r->route||owner.value(U::routeKey)!=r->route||
       j.value("ownerProjectRoute")!=r->projectRoute||owner.value("ownerProjectRoute")!=r->projectRoute||
       owner.value("connectionId")!=cid||owner.value("requestedModel")!=model||activeConnectionId()!=cid||
       chatModel(cid,false,pid)!=model||U::destination(db.get("connections",cid),model)!=r->route||
       !ProjectRoute::jobValid(db,j)||ScopeEvidence::promptHash(r->text)!=a.value("ownerHash"))return false;
    try{if(SourceUnderstanding::hash({{"apiKey",connectionConfig(cid).value("apiKey")}})!=r->credentialFingerprint)return false;}
    catch(...){return false;}
    if(r->normal){
        const auto&n=*r->normal;const auto state=normalRoleMachine(id);
        if(!state.current||state.ownerEpoch!=n.epoch||state.credentialGeneration!=n.generation||
           db.get(H62::space,id)!=n.lineage||db.get(Pair62::childSpace,id)!=n.child||
           db.get(normalPublication,id)!=n.publication||n.publication.value("authorityHash")!=H62::C::hash(a)||
           db.get(H62::P::space,"job/"+id)!=n.claim||db.get(H62::P::space,"owner/"+mid)!=n.claim||
           db.get(H62::P::space,"attempt/"+id)!=n.attempt||!db.get(H62::P::space,"terminal/"+id).isEmpty()||
           db.applied("dialogue-terminal/"+id)||!sameRecognition(V::currentQueue(const_cast<Store&>(db),pid),n.queue)||
           H62::C::hash(V::frozenSources(db,pid,n.child.value("owner").toString()))!=n.child.value("stampsHash"))return false;
        // Compare all immutable owner/job fields, including original P
        // mirrors and resolved basis. Only stage-specific host writes below.
        auto expected=n.baseJob,expectedOwner=n.baseOwner;
        expected["status"]="running";expected["stage"]=j.value("stage");expected["updatedAt"]=j.value("updatedAt");
        expected["phase"]=j.value("phase");expected["progress"]=j.value("progress");
        if(!selection){
            expected[acceptedKey]=r->accepted;expected[N::grantKey]=r->grant;
            expectedOwner[acceptedKey]=r->accepted;expectedOwner[N::grantKey]=r->grant;
            if(j.value("stage")=="role_composition_native_committed"){
                const auto receipt=db.get(N::receiptSpace,id);
                if(receipt.isEmpty()||receipt.value("afterHash")!=ScopeEvidence::snapshotHash(doc)||!db.hasSingleActiveAIRoundEdit(pid,id))return false;
                expected["savedTimelineEdit"]=true;expected["roleCompositionV2Receipt"]=SourceUnderstanding::hash(receipt);
            }
        }
        if(expected!=j||expectedOwner!=owner)return false;
        for(auto v:db.activeJobHeads()){
            const auto row=v.toObject();if(row.value("id")!=id&&(row.value("scope")==pid||row.value("projectId")==pid))return false;
        }
        for(auto v:db.activeMessages(pid))if(v.toObject().value("id")!=mid)return false;
    }else{
        // No legacy live role run may inherit a marked P/normal-handoff row;
        // the older exact grammar remains mandatory and unchanged.
        if(H62::P::marked(db,j)||!db.get(H62::space,id).isEmpty()||
           j.contains(H62::lineageKey)||owner.contains(H62::lineageKey))return false;
        auto parsed=O::compile(r->text,r->initial);
        auto expected=a;
        for(auto k:{"version","project","owner","job","epoch","revision","beforeHash","ownerHash","queue","queueGeneration","routeHash"})expected.remove(k);
        if(parsed!=expected)return false;
    }
    if(selection)return j.value("stage")==U::stage&&doc==r->initial&&!j.contains(N::grantKey)&&!owner.contains(N::grantKey)&&
        !j.contains(acceptedKey)&&!owner.contains(acceptedKey)&&!db.hasRoundEdits(pid,id);
    return (j.value("stage")=="role_composition_prepare"||j.value("stage")=="role_composition_native_committed")&&
        !r->accepted.isEmpty()&&j.value(acceptedKey)==r->accepted&&owner.value(acceptedKey)==r->accepted&&
        db.get(acceptedSpace,id)==r->accepted&&j.value(N::grantKey)==r->grant&&owner.value(N::grantKey)==r->grant&&
        r->accepted.value("grantHash")==SourceUnderstanding::hash(r->grant)&&
        r->candidate.bindingCurrent(r->accepted.value("binding").toObject(),r->accepted.value("draft").toObject(),a,r->qualified,r->initial)&&
        U::acceptedCurrent(const_cast<Store&>(db),r->universe,r->universeVerified,doc);
}
void Studio::beginRoleCompositionSemantic(QJsonObject job){
    const auto id=job.value("id").toString(),pid=job.value("projectId").toString();
    auto r=roleCompositionRuns.value(id);
    const auto fail=[this,id,pid](const QString&why){
        if(!activeJobs.contains(id))return;
        auto j=db.get("jobs",id);j["outcomeNotVerified"]=true;j["outcomePartial"]=db.hasRoundEdits(pid,id);j["wantsExport"]=false;updateJob(j);failJob(id,why);
    };
    if(!r||!roleCompositionSemanticLive(id,true)){fail("请重新发起素材编排。");return;}
    if(r->universeStarted)return;r->universeStarted=true;
    const auto token=std::shared_ptr<std::atomic_bool>(r->monitor,&r->monitor->cancelled);
    sourceAudioCancels.insert(id,token);
    r->universe=U::freeze(db,r->authority,[this,id](const auto&,const auto&,const auto&,const auto&){return roleCompositionSemanticLive(id,true);},r->monitor);
    if(!r->universe){fail("素材证据待核对。");return;}
    auto*watch=new QFutureWatcher<std::shared_ptr<const U::Verified>>(this);
    connect(watch,&QFutureWatcherBase::finished,this,[this,id,pid,r,watch,fail]{
        watch->deleteLater();
        if(roleCompositionRuns.value(id)!=r||!roleCompositionSemanticLive(id,true)){fail("编排授权已变化。");return;}
        try{
            r->universeVerified=watch->result();r->qualified=U::qualified(db,r->universe,r->universeVerified);
            r->candidate=S::Frozen::freeze(r->authority,r->qualified,r->initial,S::freshNonce(),true);
            if(!r->candidate.frozen()||r->sent){fail("素材证据待核对。");return;}
            const auto bytes=S::wire(r->candidate.providerProjection());
            const QJsonObject envelope{{"version",1},{"payloadJson",QString::fromUtf8(bytes)},
                {"sha256",QString::fromLatin1(QCryptographicHash::hash(bytes,QCryptographicHash::Sha256).toHex())}};
            const auto route=r->route.value("route").toObject();const auto cid=r->route.value("connectionId").toString();
            const auto cfg=connectionConfig(cid);
            QJsonObject wire{{"kind","api"},{"endpoint",route.value("endpoint")},{"model",route.value("model")}};
            if(cfg.value("apiKey").isString())wire["apiKey"]=cfg.value("apiKey");
            if(!roleCompositionSemanticLive(id,true)||U::qualified(db,r->universe,r->universeVerified)!=r->qualified){fail("素材证据已变化。");return;}
            r->sent=true;
            launchWorker(id,{{"op","roleCompositionSemanticCandidate"},{"sourceUnderstandingEnvelope",envelope},{"plannerRoute",route},{"connection",wire}},
                [this,id,pid,r,fail,cid,route](QJsonObject response,QString err){
                    if(roleCompositionRuns.value(id)!=r||!activeJobs.contains(id))return;
                    try{
                        if(!err.isEmpty()||!roleCompositionSemanticLive(id,true)||!R::keys(response,{"rawCandidate","usage"})||!response.value("rawCandidate").isString()){
                            fail("素材规划未通过核对。");return;}
                        logUsage(response,{{"id",id},{"projectId",pid},{"connectionId",cid},{"model",route.value("model")}},"plan");
                        const auto current=U::qualified(db,r->universe,r->universeVerified);
                        const auto selection=r->candidate.consume(response.value("rawCandidate").toString().toUtf8(),r->authority,current,db.get("documents",pid));
                        if(!selection){fail("素材规划超出授权。");return;}
                        r->grant=D::qualify(db,selection.draft);
                        if(r->grant.isEmpty()||!roleCompositionSemanticLive(id,true)||U::qualified(db,r->universe,r->universeVerified)!=current){
                            fail("素材证据已变化。");return;}
                        const auto ownerId=r->authority.value("owner").toString();
                        auto live=db.get("jobs",id),owner=db.get("chat/"+pid,ownerId);
                        r->accepted={{"binding",selection.binding},{"draft",selection.draft},{"grantHash",SourceUnderstanding::hash(r->grant)}};
                        db.transaction([&]{
                            require(roleCompositionSemanticLive(id,true)&&db.get(acceptedSpace,id).isEmpty()&&
                                U::acceptedCurrent(db,r->universe,r->universeVerified,r->initial),"编排授权已变化。");
                            live[N::grantKey]=r->grant;owner[N::grantKey]=r->grant;
                            live[acceptedKey]=r->accepted;owner[acceptedKey]=r->accepted;
                            live["stage"]="role_composition_prepare";
                            db.put(acceptedSpace,id,r->accepted);db.put("chat/"+pid,ownerId,owner);db.put("jobs",id,live);
                            auto head=jobSummary(live);head.remove(N::grantKey);head.remove(acceptedKey);head.remove(U::authorityKey);db.put("jobHeads",id,head);
                            require(roleCompositionSemanticLive(id,false),"编排授权已变化。");
                        });
                        beginRoleCompositionV2(live);
                    }catch(...){fail("素材编排未完成。");}
                },{},r->normal?std::function<bool()>([this,id,r]{return roleCompositionRuns.value(id)==r&&r->sent&&roleCompositionSemanticLive(id,true);}):std::function<bool()>{});
        }catch(...){fail("素材规划未完成。");}
    });
    watch->setFuture(U::verifyAsync(r->universe));
    auto*guard=new QTimer(this);guard->setInterval(120);
    connect(guard,&QTimer::timeout,this,[this,id,r,guard,fail]{
        if(roleCompositionRuns.value(id)!=r||!activeJobs.contains(id)||db.get("jobs",id).value("stage")!=U::stage){guard->stop();guard->deleteLater();return;}
        if(!roleCompositionSemanticLive(id,true)){U::cancel(r->universe);guard->stop();guard->deleteLater();fail("编排授权已变化。");}
    });guard->start();
}

void Studio::beginRoleCompositionV2(QJsonObject job){
    const auto id=job.value("id").toString();const auto r=roleCompositionRuns.value(id);
    const auto fail=[this,id](const QString&why){
        if(!activeJobs.contains(id))return;
        auto j=db.get("jobs",id);j["outcomeNotVerified"]=true;j["outcomePartial"]=db.hasRoundEdits(j.value("projectId").toString(),id);
        j["wantsExport"]=false;j.remove("outcomeVerified");updateJob(j);failJob(id,why);
    };
    if(!r||!roleCompositionV2Live(id,true)){fail("请重新发起素材编排。");return;}
    if(r->started)return;r->started=true;
    const auto pid=r->grant.value("project").toString();
    try{
        job["phase"]="核对素材证据";job["progress"]=.22;updateJob(job);
        if(!roleCompositionV2Live(id,true)){fail("编排授权已变化。");return;}
        const auto token=std::shared_ptr<std::atomic_bool>(r->monitor,&r->monitor->cancelled);
        sourceAudioCancels.insert(id,token);
        r->discovery=D::freeze(db,r->grant,[this,id]{return roleCompositionV2Live(id,false);},r->monitor);
        if(!r->discovery){fail("素材证据待核对。");return;}
        auto*watch=new QFutureWatcher<std::shared_ptr<const D::Verified>>(this);
        connect(watch,&QFutureWatcherBase::finished,this,[this,id,pid,r,watch,fail]{
            watch->deleteLater();
            if(roleCompositionRuns.value(id)!=r||!activeJobs.contains(id))return;
            try{
                r->verified=watch->result();
                if(!roleCompositionV2Live(id,true)||!r->verified){fail("素材证据已变化。");return;}
                r->proof=D::bind(db,r->discovery,r->verified);
                if(r->semantic&&r->proof.heldCurrent){
                    const auto selectedHeld=r->proof.heldCurrent;
                    const std::weak_ptr<RoleCompositionHost::Run> weak=r;
                    r->proof.heldCurrent=[this,weak,selectedHeld](const QJsonObject&doc){
                        const auto held=weak.lock();return held&&selectedHeld(doc)&&U::acceptedCurrent(db,held->universe,held->universeVerified,doc);
                    };
                    r->proof.heldProofHash=SourceUnderstanding::hash({{"selected",r->proof.heldProofHash},{"universe",r->qualified.value("seal")},{"accepted",r->accepted}});
                }
                if(!r->proof.leaseCurrent||!r->proof.leaseCurrent()||!roleCompositionV2Live(id,true)){
                    fail("素材证据待核对。");return;}
#ifdef Q_OS_MACOS
                const ManualSavedOutputMutationGuard snapshotBoundary(this, this->current.value("id") == pid);
#endif
                const auto result=N::commit(db,r->grant,r->proof);
                if(result.status==N::Status::Rejected){
                    // Diagnostic categories are fixed native codes, never
                    // model output, source identifiers or arbitrary errors.
                    const QSet<QString> allowed{"asset_identity","audio_overlap","audio_role","audio_time_gain","canvas","caption_bytes",
                        "caption_first","caption_literal","caption_overlap","caption_receipt","caption_role","caption_scope","caption_source","caption_time",
                        "conflicting_audio_role","empty_native_delta","extra_source_authority","identity","missing_live_authority","native_document_difference",
                        "native_rejected","native_row_count","native_row_difference","native_row_identity","native_undo_proof","owner_epoch","owner_not_current",
                        "owner_or_document","owner_protection","persisted_owner_or_job","picture_role","picture_time","picture_total","schedule_shape","schedule_size",
                        "source_not_current","stale_after_shadow","stale_before","transaction_rolled_back","unapproved_canvas"};
                    Diagnostics::record("edit.role_composition_v2_native_rejected",
                        {{"reason",allowed.contains(result.error)?result.error:QStringLiteral("other")}},Diagnostics::Level::Warning);
                    fail("素材编排未保存。");return;
                }
                if(result.status==N::Status::Indeterminate){
                    // Do not guess whether a COMMIT acknowledgement lost.
                    const auto actual=db.get("documents",pid);
                    if(!actual.isEmpty()&&scope()==pid)refreshProject(pid,true,actual);
                    if(activeJobs.contains(id))fail("保存状态待核对。");return;
                }
                r->receipt=result.receipt;r->postVerified=result.status==N::Status::Committed;
                std::function<bool()> ownCatalog;
                if(r->normal&&r->postVerified)ownCatalog=[this,id,pid,r,saved=result.document]{
                    const auto doc=db.get("documents",pid),job=db.get("jobs",id);
                    return roleCompositionRuns.value(id)==r&&normalRoleJob==id&&scope()==pid&&
                        doc==saved&&doc.value("assets")==r->initial.value("assets")&&
                        job.value("stage")=="role_composition_native_committed"&&
                        roleCompositionV2Committed(job);
                };
                ProjectPresentation presentation;
                // Only the native commit's verified durable readback can
                // reserve a presentation frame. Never depend on a projection
                // observer or catalog signal to establish this proof.
                if(r->normal&&r->postVerified&&!result.receipt.isEmpty()&&
                   result.document.value("id")==pid&&result.receipt.value("projectId")==pid&&
                   result.receipt.value("jobId")==id&&result.receipt.value("afterRevision")==result.document.value("revision"))
                    presentation={&result.document,r.get(),id,r->normal->epoch,r->normal->generation};
                refreshProject(pid,true,result.document,ownCatalog,presentation.saved?&presentation:nullptr);
                // Native publish signals may synchronously stop/switch;
                // that actual cancellation owns terminal, never overwrite.
                if(roleCompositionRuns.value(id)!=r||!activeJobs.contains(id)||db.get("jobs",id).value("status")!="running")return;
                auto done=db.get("jobs",id);
                if(!r->postVerified||!roleCompositionV2Committed(done)){
                    r->postVerified=false;fail("草稿已保存，素材待核对。");return;}
                if(r->normal){
                    // Native Store/held-source integrity alone is not an AV
                    // verification. Keep actual saved outcome, never invent
                    // a pass or call generic finish/export. AV gate pending.
                    // The original P mirror forces failJob's existing
                    // saved-partial terminal, skips repair/retry, and retires
                    // RAM authority. Do not emit a preparatory update.
                    failJob(id,QStringLiteral("草稿已保存，画面与声音待核对。"));return;
                }
                done["reply"]="已保存可编辑草稿。";finishJob(done);
            }catch(...){fail("素材编排结果待核对。");}
        });
        watch->setFuture(D::verifyAsync(r->discovery));
        auto*guard=new QTimer(this);guard->setInterval(120);
        connect(guard,&QTimer::timeout,this,[this,id,r,guard,fail]{
            if(roleCompositionRuns.value(id)!=r||!activeJobs.contains(id)){guard->stop();guard->deleteLater();return;}
            const bool before=db.get("jobs",id).value("stage")=="role_composition_prepare";
            if(!roleCompositionV2Live(id,before)){r->monitor->cancelled.store(true);D::cancel(r->discovery);guard->stop();guard->deleteLater();fail("编排授权已变化。");}
        });
        guard->start();
    }catch(...){fail("素材编排未完成。");}
}
