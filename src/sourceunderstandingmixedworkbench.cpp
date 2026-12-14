#include "ownerauthorityexclusive.h"
#include "studio.h"
#include "common.h"
#include "sourceunderstandingrecognitionview.h"
#include "sourceunderstandingmultiroledispatch.h"
#include "sourceunderstandingmultirolediscovery.h"
#include "wholemultirolecommit.h"
#include "projectroute.h"
#include "providerrequest.h"
#include "mixedownerintent.h"
#include <QFutureWatcher>
#include <QMessageAuthenticationCode>
#include <QTimer>
#include <QUrl>
#include <cmath>

namespace M=SourceUnderstandingMultiRole;
namespace D=SourceUnderstandingMultiRoleDispatch;
namespace V=SourceRecognitionView;
namespace C=SourceUnderstandingCatalog;
namespace N=WholeMultiroleCommit;
namespace Discovery=SourceUnderstandingMultiRoleDiscovery;
namespace MixedCompositionHost {
struct Run {
    M::Authority authority;
    QString queue,connection,model,track,ownerText;
    QJsonObject route,consent,receipt,directProof;
    QJsonObject ownerRow,jobBasis;
    QString viewNonce;
    QByteArray binding,requestSeal;
    enum class Send { Idle, Ready, Claimed, Sent, Consumed } send=Send::Idle;
    Discovery::Proofs proofs;
    std::shared_ptr<ProposalSourceProof::Monitor> monitor=std::make_shared<ProposalSourceProof::Monitor>();
    std::shared_ptr<const N::HeldSources> held;
    std::shared_ptr<M::Frozen> frozen;
    D::Dispatch dispatch;
    bool started=false,postVerified=false;
};
}
namespace {
constexpr int maxGoal=240;
const QString marker="mixedCompositionVersion";
const QString directMarker="directMixedOwnerProof";
bool validGain(double x){return std::isfinite(x)&&x>=0&&x<=2;}
bool readyItem(const QJsonObject&item){return QStringList{"complete","partial"}.contains(item.value("state").toString());}
QString jobText(){return QStringLiteral("编排所选画面、音频与字幕");}
QString destinationFingerprint(const QString&cid,const QJsonObject&route,const QString&nonce){
    return C::hash(QJsonObject{{"connectionId",cid},{"route",route},{"view",nonce}});
}
// Process-private comparisons only. Neither seal nor secret enters the UI,
// owner/job, diagnostics, public route fingerprint or provider projection.
QByteArray privateSeal(const QJsonObject&object){
    static const auto secret=newId().toUtf8()+newId().toUtf8();
    return QMessageAuthenticationCode::hash(QJsonDocument(object).toJson(QJsonDocument::Compact),secret,QCryptographicHash::Sha256);
}
QJsonObject jobBasis(const QJsonObject&job){
    // Only the host's lifecycle, explicit grant and native CAS can vary.
    return without(job,{"status","phase","progress","updatedAt","stage","mixedCompositionAttempted",
        "sourceUnderstandingMultiRoleGrant","sourceUnderstandingMultiRoleRoute","verifiedEditing",
        "savedTimelineEdit","verifiedRevision","sourceUnderstandingMultiRoleNativeReceipt"});
}
}

QByteArray Studio::mixedCompositionBinding() const {
    if(shuttingDown||!mixedCompositionUiEnabled()||scope()=="home")return {};
    try{
        const auto cid=activeConnectionId(),model=chatModel(cid,false,scope());
        const auto saved=db.get("connections",cid),route=SourceUnderstandingPlanProof::route(saved,model);
        if(cid.isEmpty()||saved.value("id")!=cid||saved.contains("apiKey")||route.isEmpty()||
           saved.value("endpoint")!=route.value("endpoint"))return {};
        const auto cfg=connectionConfig(cid);
        return privateSeal({{"project",scope()},{"connection",cid},{"route",route},{"defaultModel",cfg.value("model")},
            {"authMode",cfg.value("authMode")},{"hasKey",cfg.value("hasKey")},{"apiKey",cfg.value("apiKey")}});
    }catch(...){return {};}
}
bool Studio::mixedCompositionUiEnabled() const {
    return qEnvironmentVariableIntValue("ANTCUT_SOURCE_UNDERSTANDING_MULTIROLE_ENABLE")==1&&
        qEnvironmentVariableIntValue("ANTCUT_SOURCE_UNDERSTANDING_ENABLE")==1&&
        qEnvironmentVariableIntValue("ANTCUT_SOURCE_UNDERSTANDING_LOCAL_KINDS_ENABLE")==1&&
        SourceUnderstandingPlanProof::enabled();
}
QVariantMap Studio::mixedCompositionView() const {
    if(!mixedCompositionUiEnabled()||shuttingDown||scope()=="home"||busy()||!mixedCompositionRuns.isEmpty()||
       db.get("paused",scope()).value("value").toBool())return {};
    auto& store=const_cast<Store&>(db);
    const auto pid=current.value("id").toString(),cid=activeConnectionId(),selected=chatModel(cid,false,pid);
    const auto doc=db.get("documents",pid);const auto q=V::currentQueue(store,pid);
    const auto route=SourceUnderstandingPlanProof::route(db.get("connections",cid),selected);
    if(pid.isEmpty()||!M::B::emptyDraft(doc)||!ProjectRoute::messageValid(db,pid,
        QJsonObject{{"text",jobText()},{"connectionId",cid}})||route.isEmpty()||
        q.key.isEmpty()||q.active||q.manifest.value("project")!=pid||
        q.manifest.value("revision")!=doc.value("revision")||current.value("revision")!=doc.value("revision"))return {};
    // Recognition consent is the original completed queue's certificate.
    // The current planner may be a different text-only API model/connection.
    if(!Discovery::queueReady(store,pid,q.key))return {};
    QJsonArray rows;int videos=0,audios=0,captions=0;
    for(const auto&v:doc.value("assets").toArray()){
        const auto row=v.toObject();const auto aid=row.value("id").toString(),kind=row.value("kind").toString();
        if(!QStringList{"video","audio","subtitle"}.contains(kind)||!Edit::isImportedAsset(row))continue;
        const auto item=C::item(q.state,aid);
        if(C::descriptor(q.manifest,aid).value("rowHash")!=C::hash(row)||!readyItem(item)||
           (kind=="video"&&C::selectedConsent(q.manifest.value("consent").toObject())&&
                C::selectedVideoReceipt(store,q.manifest,q.state,row).isEmpty()))continue;
        qint64 duration=row.value("durationMs").toInteger(-1);
        if(kind!="video"){
            if(kind=="audio"&&item.value("localPlan").toObject().value("kind")=="audio_wav48"&&
               !SourceMixedAudio48Proof::enabled())continue;
            const auto receipt=db.get(C::localReceiptSpace,item.value("localReceiptId").toString());
            if(receipt.isEmpty()||C::hash(receipt)!=item.value("localReceiptId"))continue;
            duration=kind=="audio"?item.value("localPlan").toObject().value("sourceMs").toInteger(-1):receipt.value("authoredClockEndMs").toInteger(-1);
        }
        if(duration<=0||duration>600000)continue;
        if(kind=="video")++videos;else if(kind=="audio")++audios;else ++captions;
        rows.append(QJsonObject{{"assetId",aid},{"name",row.value("name")},{"kind",kind},{"recognized",true},{"durationMs",duration}});
    }
    const auto binding=mixedCompositionBinding();
    if(binding.isEmpty()){mixedPreviewBinding.clear();return {};}
    if(mixedPreviewBinding!=binding){mixedPreviewBinding=binding;mixedPreviewNonce=newId();}
    return QJsonObject{{"eligible",videos>0&&audios>0&&captions>0},{"queueId",q.key},
        {"providerHost",route.value("endpoint")},{"routeFingerprint",destinationFingerprint(cid,route,mixedPreviewNonce)},{"model",selected},{"rows",rows}}.toVariantMap();
}

bool Studio::submitMixedComposition(const QString &queueId,const QVariantList &pictureIds,const QString &audioId,
        const QString &track,double gain,const QString &srtId,const QString &goal,const QString &routeFingerprint) {
    bool ok=false;
    safe([&]{startMixedComposition(queueId,pictureIds,audioId,track,gain,srtId,goal,routeFingerprint);ok=true;});
    return ok;
}
void Studio::startMixedComposition(const QString &queueId,const QVariantList &pictureIds,const QString &audioId,
        const QString &track,double gain,const QString &srtId,const QString &goal,const QString &routeFingerprint,
        const QString &ownerId,const QString &ownerText,const QJsonObject &directProof) {
    require(!db.get("paused",scope()).value("value").toBool(),"队列已暂停，请先继续。");
    const auto view=mixedCompositionView();
    require(view.value("eligible").toBool()&&view.value("queueId").toString()==queueId&&!routeFingerprint.isEmpty()&&view.value("routeFingerprint").toString()==routeFingerprint&&
        !busy()&&!db.get("paused",scope()).value("value").toBool()&&pictureIds.size()>0&&pictureIds.size()<=M::P::maxSources&&
        (track=="voice"||track=="audio")&&validGain(gain)&&audioId!=srtId&&goal.size()<=maxGoal,
        "请重新选择已识别素材。");
    const auto pid=scope(),cid=activeConnectionId(),selected=chatModel(cid,false,pid);
    const auto doc=db.get("documents",pid),route=SourceUnderstandingPlanProof::route(db.get("connections",cid),selected);
    require(!route.isEmpty()&&destinationFingerprint(cid,route,mixedPreviewNonce)==routeFingerprint&&M::B::emptyDraft(doc)&&!ProviderRequest::privateText(goal)&&
        !SourceUnderstandingPlanProof::privatePrompt(goal,doc),"画面要求含私密内容，请重新描述。");
    if(!directProof.isEmpty()){
        const auto independentlyBound=MixedOwnerIntent::bind(MixedOwnerIntent::parse(ownerText),doc,view.value("rows").toList());
        require(independentlyBound.state==MixedOwnerIntent::State::Ready&&
            independentlyBound.pictures==pictureIds&&independentlyBound.audio==audioId&&independentlyBound.track==track&&
            independentlyBound.caption==srtId&&independentlyBound.gain==gain&&goal.isEmpty(),
            "素材编排请求已变化。");
    }
    const auto ids=Discovery::localReceiptIds(db,pid,queueId,audioId,srtId);
    const auto audioDuration=ids.value("audioDurationMs").toInteger(-1),captionEnd=ids.value("captionMaxCueEndMs").toInteger(-1);
    require(audioDuration>0&&audioDuration<=M::B::maxTotalMs&&captionEnd>0&&captionEnd<=audioDuration&&
        C::fingerprint(ids.value("audioReceipt").toString())&&C::fingerprint(ids.value("captionReceipt").toString()),
        "音频或字幕时间待核对。");
    const auto run=std::make_shared<MixedCompositionHost::Run>();
    auto&a=run->authority;
    a.project=pid;a.owner=ownerId.isEmpty()?newId():ownerId;a.job=newId();a.epoch=qint64(epochs.value(a.job));a.revision=doc.value("revision").toInteger(-1);
    a.documentHash=ScopeEvidence::snapshotHash(doc);a.goal=goal.trimmed();
    QSet<QString> seen{audioId,srtId};qint64 total=0;
    for(const auto&value:pictureIds){
        const auto aid=value.toString();const auto row=C::assetRow(doc,aid);const auto len=row.value("durationMs").toInteger(-1);
        bool admitted=false;
        for(const auto&entry:view.value("rows").toList()){
            const auto r=entry.toMap();if(r.value("assetId").toString()==aid&&r.value("kind")=="video"&&r.value("recognized").toBool())admitted=true;
        }
        require(admitted&&!seen.contains(aid)&&row.value("kind")=="video"&&len>0&&len<=600000,"视频范围已变化。");
        seen.insert(aid);total+=len;a.videos.append({aid,{{0,len}}});
    }
    require(total>=audioDuration,"画面时长不足。");
    a.audio={audioId,"external_audio",ids.value("audioReceipt").toString(),0,0,audioDuration,gain,{}};
    a.caption={srtId,"authored_caption",ids.value("captionReceipt").toString(),0,0,audioDuration,0,{0,audioDuration}};
    run->ownerText=ownerText.isEmpty()?jobText():ownerText;run->directProof=directProof;
    run->queue=queueId;run->connection=cid;run->model=selected;run->track=track;run->route=route;
    run->binding=mixedPreviewBinding;run->viewNonce=mixedPreviewNonce;
    run->consent=N::commitGrant(a,track);
    require(!run->consent.isEmpty()&&a.revision>=0&&!a.documentHash.isEmpty(),"素材编排授权待核对。");
    // Only the actual UI confirmation or this exact complete current
    // owner turn may create the process-local one-shot permit.
    require((ownerId.isEmpty()&&ownerText.isEmpty()&&directProof.isEmpty())||
        (!ownerId.isEmpty()&&!ownerText.isEmpty()&&!directProof.isEmpty()&&MixedOwnerIntent::enabled()&&
         directProof.value("ownerHash")==ScopeEvidence::promptHash(ownerText)&&
         directProof.value("routeFingerprint")==routeFingerprint&&directProof.value("documentHash")==a.documentHash),
        "素材编排请求已变化。");
    QJsonObject owner{{"id",a.owner},{"role","user"},{"text",run->ownerText},{"status","running"},
        {"createdAt",nowISO()},{"connectionId",cid},{"requestedModel",selected},{marker,1},
        {D::selectionKey,D::selection(a)},{D::routeKey,route},{N::grantKey,run->consent}};
    QJsonObject job{{"id",a.job},{"scope",pid},{"projectId",pid},{"messageId",a.owner},
        {"name","素材编排"},{"prompt",run->ownerText},{"connectionId",cid},{"requestedModel",selected},
        {"status","queued"},{"stage","plan"},{"phase","等待处理"},{"progress",0.0},{"createdAt",nowISO()},
        {"requiresTimelineEdit",true},{"manager",false},{"adviceOnly",false},{"wantsExport",false},{"sourceStudy",false},
        {"sceneNarration",false},{"verifiedEditing",false},{"commands",QJsonArray{}},{marker,1},{N::grantKey,run->consent}};
    if(!directProof.isEmpty()){owner[directMarker]=directProof;job[directMarker]=directProof;}
    run->ownerRow=owner;run->jobBasis=jobBasis(job);
    db.transaction([&]{
        require(!run->binding.isEmpty()&&run->binding==mixedCompositionBinding()&&db.get("documents",pid)==doc&&
            db.get("jobs",a.job).isEmpty()&&db.get("chat/"+pid,a.owner).isEmpty()&&!busy(),"草稿已变化。");
        recordMessage(pid,owner);db.put("jobs",a.job,job);db.put("jobHeads",a.job,jobSummary(job));
        if(!directProof.isEmpty())db.erase("draftText",pid);
    });
    mixedPreviewBinding.clear();mixedPreviewNonce.clear();
    mixedCompositionRuns.insert(a.job,run);
    if(!directProof.isEmpty())pendingDrafts.remove(pid);
    emit conversationChanged();emit jobsChanged();pump();
}
bool Studio::handleDirectMixedComposition(const QString &ownerId,const QString &ownerText,bool uncontested){
    if(!MixedOwnerIntent::enabled()||scope()=="home")return false;
    const auto syntax=MixedOwnerIntent::parse(ownerText);
    if(syntax.state==MixedOwnerIntent::State::Other)return false;
    const auto pid=scope();
    // No provisional write or broad planner when any requirement is missing.
    // A local question is a normal dialogue terminal, not a saved edit.
    const auto question=[&](const QString&q){
        const auto jid=newId();
        QJsonObject job{{"id",jid},{"scope",pid},{"projectId",pid},{"messageId",ownerId},{"prompt",ownerText},
            {"name","素材编排"},{"status","awaiting_input"},{"stage","awaiting_input"},{"phase","待补充"},
            {"reply",q},{"needsInputQuestion",q},{"outcomeNotVerified",true},{"outcomePartial",false},
            {"wantsExport",false},{"commands",QJsonArray{}},{"createdAt",nowISO()}};
        db.transaction([&]{
            recordMessage(pid,{{"id",ownerId},{"role","user"},{"text",ownerText},{"status","done"},{"createdAt",nowISO()}});
            db.put("jobs",jid,job);db.put("jobHeads",jid,jobSummary(job));
            recordMessage(pid,{{"id","dialogue/"+jid},{"role","assistant"},{"text",q},{"status","done"},
                {"replyTo",ownerId},{"jobId",jid},{"terminalKind","question"}});
            db.markApplied("dialogue-terminal/"+jid);db.erase("draftText",pid);
        });
        pendingDrafts.remove(pid);emit conversationChanged();emit jobsChanged();return true;
    };
    if(!uncontested||busy()||db.get("paused",pid).value("value").toBool())return question("请先结束当前任务。");
    if(ProviderRequest::privateText(ownerText))return question("请使用素材名称。");
    if(syntax.state!=MixedOwnerIntent::State::Ready)return question(syntax.question);
    const auto doc=db.get("documents",pid);
    if(!M::B::emptyDraft(doc))return question("请在空白草稿编排。");
    const auto view=mixedCompositionView();
    if(!view.value("eligible").toBool())return question("请先识别视频、音频和字幕。");
    const auto selected=MixedOwnerIntent::bind(syntax,doc,view.value("rows").toList());
    if(selected.state!=MixedOwnerIntent::State::Ready)return question(selected.question);
    const auto fp=view.value("routeFingerprint").toString();
    const QJsonObject proof{{"version",1},{"ownerHash",ScopeEvidence::promptHash(ownerText)},
        {"documentHash",ScopeEvidence::snapshotHash(doc)},{"routeFingerprint",fp}};
    // The prompt itself contains private names and may contain arbitrary
    // local labels. It is retained only in the native owner/job record;
    // only the independently authorized roles reach the bounded planner.
    try {
        startMixedComposition(view.value("queueId").toString(),selected.pictures,selected.audio,selected.track,
            selected.gain,selected.caption,{},fp,ownerId,ownerText,proof);
        return true;
    }catch(const std::exception&){
        // No fabricated question after a committed transaction. That job
        // remains authoritative, including if a signal delivered cancellation.
        if(!db.get("chat/"+pid,ownerId).isEmpty())return true;
        return question("请核对素材时长和授权。");
    }
}

void Studio::dropMixedComposition(const QString&id){
    if(auto run=mixedCompositionRuns.take(id)){
        run->monitor->cancelled.store(true);
        if(auto p=workers.value(id);p&&p->property("nativeRemoteAnalysis").toBool())p->kill();
    }
}
void Studio::failMixedComposition(const QString&id,const std::shared_ptr<MixedCompositionHost::Run>&run,const QString&why){
    if(shuttingDown||mixedCompositionRuns.value(id)!=run||(run&&epochs.value(id)!=quint64(run->authority.epoch)))return;
    const auto job=db.get("jobs",id);
    if(run&&(job.value("id")!=id||job.value("scope")!=run->authority.project||
       job.value("projectId")!=run->authority.project||job.value("messageId")!=run->authority.owner||
       !job.contains(marker)||!db.get("chat/"+run->authority.project,run->authority.owner).contains(marker))){
        // Never let generic failure handling update a substituted owner.
        ++epochs[id];activeJobs.remove(id);releaseSourceAnalysis(id);return;
    }
    if(job.value("status")=="queued")stopJob(id,false,true);
    else if(job.value("status")=="running"&&activeJobs.contains(id))failJob(id,why);
}
void Studio::observeMixedCompositionAuthority(bool leaving){
    if(mixedPreviewBinding.isEmpty()&&mixedCompositionRuns.isEmpty())return;
    if(leaving||(!mixedPreviewBinding.isEmpty()&&mixedPreviewBinding!=mixedCompositionBinding())){
        mixedPreviewBinding.clear();mixedPreviewNonce.clear();
    }
    for(const auto&id:mixedCompositionRuns.keys()){
        const auto run=mixedCompositionRuns.value(id);
        if(!run||run->monitor->cancelled.load())continue;
        // A queued owner already exists before pump(). After our own CAS,
        // compare the saved receipt rather than requiring an empty timeline.
        try{
            if(!leaving&&(run->receipt.isEmpty()?mixedCompositionLive(id,true,true):
                mixedCompositionCommitted(db.get("jobs",id))))continue;
        }catch(...){/* fail closed, including an inaccessible credential */}
        run->monitor->cancelled.store(true);
        if(auto p=workers.value(id);p&&p->property("nativeRemoteAnalysis").toBool())p->kill();
        // Do not reenter the caller's Store transaction or replace a real
        // cancellation. Liveness is already irrevocably gone on this stack.
        QTimer::singleShot(0,this,[this,id,run]{
            safe([&]{failMixedComposition(id,run,"素材编排授权已变化。");});
        });
    }
}
bool Studio::mixedCompositionLive(const QString&id,bool before,bool allowQueued) const {
    const auto run=mixedCompositionRuns.value(id);if(!run)return false;const auto&a=run->authority;
    if(before&&db.get("paused",a.project).value("value").toBool())return false;
    const auto j=db.get("jobs",id),owner=db.get("chat/"+a.project,a.owner),doc=db.get("documents",a.project);
    const bool queued=allowQueued&&!run->started&&!activeJobs.contains(id)&&j.value("status")=="queued";
    const bool plan=j.value("stage")=="plan";
    const bool granted=run->started||(db.writeTransactionActive()&&j.contains(D::grantKey));
    auto expectedOwner=run->ownerRow;
    if(granted)expectedOwner[D::grantKey]=M::identity(a);
    if(expectedOwner!=owner||jobBasis(j)!=run->jobBasis||run->binding.isEmpty()||mixedCompositionBinding()!=run->binding||
       (run->started&&j.value("mixedCompositionAttempted")!=true)||
       (granted?(j.value(D::grantKey)!=M::identity(a)||j.value(D::routeKey)!=run->route):
                (j.contains(D::grantKey)||j.contains(D::routeKey))))return false;
    if(plan){
        if(j.value("verifiedEditing")!=false||j.contains("savedTimelineEdit")||j.contains("verifiedRevision")||
           j.contains("sourceUnderstandingMultiRoleNativeReceipt")||doc.value("revision")!=a.revision||
           current.value("revision")!=a.revision||current.value("clips")!=doc.value("clips")||
           savedAssetRows!=doc.value("assets").toArray()||ScopeEvidence::snapshotHash(doc)!=a.documentHash||!M::B::emptyDraft(doc))return false;
    }else if(before||j.value("stage")!="multirole_native_committed"||j.value("savedTimelineEdit")!=true||
             j.value("verifiedEditing")!=true||j.value("verifiedRevision")!=a.revision+1)return false;
    return OwnerAuthorityExclusive::only(OwnerAuthorityExclusive::Family::MixedComposition,j,owner)&&
        mixedCompositionUiEnabled()&&!shuttingDown&&!run->monitor->cancelled.load()&&
        (queued||(activeJobs.contains(id)&&j.value("status")=="running"))&&
        qint64(epochs.value(id))==a.epoch&&scope()==a.project&&current.value("id")==a.project&&
        j.value(marker)==1&&j.value("id")==id&&j.value("projectId")==a.project&&
        j.value("scope")==a.project&&j.value("messageId")==a.owner&&j.value("requiresTimelineEdit")==true&&
        !j.value("wantsExport").toBool()&&j.value("connectionId")==run->connection&&j.value("requestedModel")==run->model&&
        activeConnectionId()==run->connection&&chatModel(run->connection,false,a.project)==run->model&&
        SourceUnderstandingPlanProof::route(db.get("connections",run->connection),run->model)==run->route&&
        owner.value("status")=="running"&&owner.value(marker)==1&&owner.value("text")==run->ownerText&&
        j.value("prompt")==run->ownerText&&
        (run->directProof.isEmpty()?
            (!owner.contains(directMarker)&&!j.contains(directMarker)):
            (MixedOwnerIntent::enabled()&&owner.value(directMarker)==run->directProof&&j.value(directMarker)==run->directProof&&
             run->directProof.value("ownerHash")==ScopeEvidence::promptHash(run->ownerText)&&
             run->directProof.value("documentHash")==a.documentHash&&
             run->directProof.value("routeFingerprint")==destinationFingerprint(run->connection,run->route,run->viewNonce)))&&
        owner.value(D::selectionKey)==D::selection(a)&&owner.value(D::routeKey)==run->route&&
        owner.value(N::grantKey)==run->consent&&j.value(N::grantKey)==run->consent&&
        ProjectRoute::jobValid(db,j);
}
bool Studio::mixedCompositionWorkerCurrent(const QString&id,const QJsonObject&request,
        const std::shared_ptr<MixedCompositionHost::Run>&run,bool handoff){
    using Send=MixedCompositionHost::Run::Send;
    try{
        if(!run||mixedCompositionRuns.value(id)!=run||!run->started||!run->held||!run->frozen||
           run->send!=(handoff?Send::Claimed:Send::Ready))return false;
        run->send=Send::Consumed; // no replay, even if a check fails or reenters
        if(run->requestSeal!=privateSeal(request)||
           !mixedCompositionLive(id,true)||!run->proofs.runtimeCurrent||!run->proofs.runtimeCurrent()||
           request.value("connection").toObject().value("apiKey")!=connectionConfig(run->connection).value("apiKey"))return false;
        // Recompose the exact alias-bound evidence at the actual transport
        // boundary. No decoder, model, or second dispatch is involved.
        if(handoff&&(!run->frozen->current(db,run->proofs.videoProofs)||
           !run->held->current(db.get("documents",run->authority.project),run->authority)||
           !run->proofs.runtimeCurrent()||!mixedCompositionLive(id,true)))return false;
        run->send=handoff?Send::Sent:Send::Claimed;
        return true;
    }catch(...){return false;}
}
bool Studio::mixedCompositionCommitted(const QJsonObject&j) const {
    const auto id=j.value("id").toString();const auto run=mixedCompositionRuns.value(id);
    if(!run||!run->postVerified||!mixedCompositionLive(id,false)||!run->held||!run->proofs.runtimeCurrent||
        !run->proofs.runtimeCurrent()||j.value("stage")!="multirole_native_committed")return false;
    const auto doc=db.get("documents",run->authority.project),receipt=db.get(N::receiptSpace,id);
    return current.value("revision")==doc.value("revision")&&current.value("clips")==doc.value("clips")&&
        savedAssetRows==doc.value("assets").toArray()&&receipt==run->receipt&&!receipt.isEmpty()&&j.value("sourceUnderstandingMultiRoleNativeReceipt")==C::hash(receipt)&&
        j.value("verifiedRevision")==doc.value("revision")&&receipt.value("afterRevision")==doc.value("revision")&&
        receipt.value("beforeHash")==run->authority.documentHash&&receipt.value("authorityHash")==C::hash(M::identity(run->authority))&&
        receipt.value("nativeConsentHash")==C::hash(run->consent)&&
        receipt.value("afterHash")==ScopeEvidence::snapshotHash(doc)&&db.applied(N::appliedKey(id))&&
        db.hasSingleActiveAIRoundEdit(run->authority.project,id)&&run->held->current(doc,run->authority);
}
void Studio::beginMixedComposition(QJsonObject job){
    const auto id=job.value("id").toString();const auto run=mixedCompositionRuns.value(id);
    const auto fail=[this,id,run](const QString&why){failMixedComposition(id,run,why);};
    if(!run||!mixedCompositionLive(id,true)){fail("素材编排授权已变化。");return;}
    if(run->started)return;
    const auto&a=run->authority;
    const auto approval=[this,id,expected=run.get()]{return mixedCompositionRuns.value(id).get()==expected&&mixedCompositionLive(id,true);};
    try{
        db.transaction([&]{
            require(D::persistExplicitGrant(db,a,approval),"素材编排授权已变化。");
            auto owner=db.get("chat/"+a.project,a.owner),live=db.get("jobs",id);
            require(owner.value(N::grantKey)==run->consent&&live.value(N::grantKey)==run->consent,"素材编排授权已变化。");
            live["mixedCompositionAttempted"]=true;
            live["phase"]="核对素材证据";live["progress"]=.18;
            db.put("chat/"+a.project,a.owner,owner);db.put("jobs",id,live);db.put("jobHeads",id,jobSummary(live));
            require(approval(),"素材编排授权已变化。");
        });
        run->started=true;
        const auto token=std::shared_ptr<std::atomic_bool>(run->monitor,&run->monitor->cancelled);
        sourceAudioCancels.insert(id,token);
        auto auth=D::currentAuthority(db,a,approval);
        const auto discovery=Discovery::freeze(db,run->queue,a,auth,run->monitor);
        if(!discovery){fail("素材证据待核对。");return;}
        auto*watch=new QFutureWatcher<std::shared_ptr<const Discovery::Verified>>(this);
        connect(watch,&QFutureWatcherBase::finished,this,[this,id,run,watch,auth,discovery,approval,fail]{
            watch->deleteLater();
            if(mixedCompositionRuns.value(id)!=run||!activeJobs.contains(id))return;
            try{
                const auto verified=watch->result();
                if(!approval()||!verified){fail("素材证据已变化。");return;}
                run->proofs=Discovery::bind(db,discovery,verified);
                const auto&proof=run->proofs;
                run->held=Discovery::nativeHeld(verified);
                if(!proof.current||!run->held||!approval()){fail("素材证据待核对。");return;}
                auto frozen=M::Frozen::freeze(db,auth,proof.localFreshness,proof.videoProofs);
                run->frozen=std::make_shared<M::Frozen>(std::move(frozen));
                if(!run->frozen->frozen()||!approval()){fail("素材证据待核对。");return;}
                auto live=db.get("jobs",id);live["phase"]="编排素材";live["progress"]=.4;updateJob(live);
                if(!approval()){fail("素材编排授权已变化。");return;}
                auto request=run->dispatch.request(db,*run->frozen,proof.videoProofs,connectionConfig(run->connection));
                if(request.isEmpty()||!approval()){fail("素材规划授权待核对。");return;}
                using Send=MixedCompositionHost::Run::Send;
                run->requestSeal=privateSeal(request);run->send=Send::Ready;
                launchWorker(id,request,[this,id,run,approval,fail](QJsonObject result,QString error){
                    if(mixedCompositionRuns.value(id)!=run||!activeJobs.contains(id))return;
                    try{
                        const auto&proof=run->proofs;
                        if(run->send!=Send::Sent||!approval()||!error.isEmpty()||!run->frozen||
                           !proof.runtimeCurrent||!proof.runtimeCurrent()){fail("素材规划未完成。");return;}
                        run->send=Send::Consumed;
                        const auto raw=run->dispatch.rawCandidate(db,*run->frozen,result);
                        if(raw.isEmpty()){fail("素材方案待核对。");return;}
                        logUsage(result,db.get("jobs",id),"plan");
                        if(!approval()||!proof.runtimeCurrent()||
                           !run->held->current(db.get("documents",run->authority.project),run->authority)){
                            fail("素材编排授权已变化。");return;
                        }
#ifdef Q_OS_MACOS
                        const ManualSavedOutputMutationGuard snapshotBoundary(this, this->current.value("id") == run->authority.project);
#endif
                        const auto committed=N::commit(db,*run->frozen,raw,proof.videoProofs,*run->held,run->consent,
                            [this,id,run,&proof]{return mixedCompositionRuns.value(id)==run&&mixedCompositionLive(id,false)&&proof.runtimeCurrent();});
                        if(committed.status==N::Status::Rejected){fail("素材方案未通过核对。");return;}
                        run->receipt=committed.receipt;run->postVerified=committed.status==N::Status::Committed;
                        refreshProject(run->authority.project,true,committed.document);
                        // Project/timeline signal delivery can synchronously
                        // cancel or switch; never overwrite that real terminal.
                        if(mixedCompositionRuns.value(id)!=run||!activeJobs.contains(id)||db.get("jobs",id).value("status")!="running")return;
                        if(!run->postVerified||!mixedCompositionLive(id,false)||!proof.runtimeCurrent||!proof.runtimeCurrent()){
                            run->postVerified=false;fail("草稿已保存，素材待核对。");return;}

                        auto done=db.get("jobs",id);done["reply"]="已保存可编辑草稿。";
                        finishJob(done);
                    }catch(...){fail("素材编排待核对。");}
                },{},{},run);
            }catch(...){fail("素材证据待核对。");}
        });
        watch->setFuture(Discovery::verifyAsync(discovery));
        auto*guard=new QTimer(this);guard->setInterval(120);
        connect(guard,&QTimer::timeout,this,[this,id,run,guard,fail]{
            if(mixedCompositionRuns.value(id)!=run||!activeJobs.contains(id)){guard->stop();guard->deleteLater();return;}
            bool valid=false;
            try{
                valid=mixedCompositionLive(id,run->receipt.isEmpty())&&(!run->held||
                    (run->proofs.runtimeCurrent&&run->proofs.runtimeCurrent()&&
                     run->held->current(db.get("documents",run->authority.project),run->authority)));
            }catch(...){/* retire on unreadable source or authority */}
            if(!valid){
                run->monitor->cancelled.store(true);guard->stop();guard->deleteLater();
                safe([&]{fail("素材编排授权已变化。");});
            }
        });guard->start();
    }catch(...){fail("素材编排未完成。");}
}
