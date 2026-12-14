#include "studio.h"
#include "common.h"
#include "ownerauthorityexclusive.h"
#include "selectedplanmaterial.h"
#include "selectedplanusage.h"
#include "sourceunderstandingmultiroledispatch.h"
#include "wholemultirolecommit.h"
#include "providerrequest.h"
#include "projectroute.h"
#include <QElapsedTimer>
#include <QFutureWatcher>
#include <QMessageAuthenticationCode>
#include <QThread>
#include <QTimer>
#include <QScopeGuard>
#include <QScopedValueRollback>

// The generated proposal, the approval to transmit its inputs and the
// approval to save a native edit are intentionally three different objects.
// Durable markers can veto a replay, never grant one after process loss.
namespace SelectedPlanHost {
namespace M=SourceUnderstandingMultiRole;
namespace N=WholeMultiroleCommit;
namespace D=SourceUnderstandingMultiRoleDispatch;
namespace Discovery=SourceUnderstandingMultiRoleDiscovery;
namespace C=SourceUnderstandingCatalog;
namespace R=SourceUnderstandingPlanProof;
namespace V=SourceRecognitionView;
namespace Material=SelectedPlanMaterial;
inline const QString space="ordinarySelectedPlan/v1/reservations";
inline const QString marker="ordinarySelectedPlanVersion";
struct Route {
    QString key,id,model,url;
    QJsonObject registered;
};
struct NativeReview {
    QString candidate,generation,displayHash;
    QByteArray binding,consumedSeal;
    QElapsedTimer age;
    bool audio=false,subtitle=false;
};
struct Run {
    std::optional<quint64> historySession;
    QString beforeTime;
    Material::Batch batch;
    QString cycle,phase="choose",goal,selectedEditor,editorModel;
    QJsonObject view,routeProof,owner,job,consent,seal,sourceReg;
    QHash<QString,Route> choices;
    Route chosen;
    QByteArray privateBinding,sourceBinding,requestSeal;
    QJsonArray points,notes,history;
    QJsonObject outgoing,decision,receipt;
    QString reviewSHA,reviewKey,destination,candidateKey,shadowSeal;
    NativeReview nativeReview;
    QByteArray raw;
    Discovery::Proofs proofs;
    std::shared_ptr<ProposalSourceProof::Monitor> monitor;
    std::shared_ptr<const N::HeldSources> held;
    std::shared_ptr<M::Frozen> frozen;
    bool retired=false,admitted=false,transmit=false,apply=false,verified=false,finishing=false,reviewChanging=false;
    enum class Send {None,Ready,Claimed,Sent,Consumed} send=Send::None;
};
using Ptr=std::shared_ptr<Run>;
using Weak=std::weak_ptr<Run>;

static QByteArray pin(const QJsonObject&x){
    static const QByteArray salt=newId().toUtf8()+newId().toUtf8();
    return QMessageAuthenticationCode::hash(QJsonDocument(x).toJson(QJsonDocument::Compact),salt,QCryptographicHash::Sha256);
}
static bool containsSecret(const QJsonValue&v,const QString&key){
    if(key.isEmpty())return true;
    const auto match=[&](const QString&t){return t==key||(key.size()>=8&&t.contains(key));};
    if(v.isString())return match(v.toString());
    if(v.isArray())for(auto row:v.toArray())if(containsSecret(row,key))return true;
    if(v.isObject()){
        const auto o=v.toObject();
        for(auto it=o.constBegin();it!=o.constEnd();++it)if(match(it.key())||containsSecret(it.value(),key))return true;
    }
    return false;
}
static bool permitted(const QJsonValue&v,const QJsonObject&source,const QJsonObject&planner){
    return !containsSecret(v,source.value("apiKey").toString())&&!containsSecret(v,planner.value("apiKey").toString());
}
static std::optional<Route> route(const Material::Batch&batch,const QJsonObject&reg){
    const auto id=reg.value("id").toString(),model=reg.value("model").toString();
    if(!C::id(id)||reg.value("kind")!="api"||reg.value("authMode")=="official"||reg.contains("apiKey")||
       reg.value("hasKey")!=true||id==batch.visionConnection||model.compare(batch.visionModel,Qt::CaseInsensitive)==0||
       reg.value("visionModels").toArray().contains(model)||R::route(reg,model).isEmpty())return {};
    const auto finalURL=R::ordinaryRecognitionDestination(reg.value("endpoint").toString());
    if(finalURL.isEmpty()||finalURL.size()>2048)return {};
    return Route{newId(),id,model,finalURL,reg};
}
static bool validBearer(const QJsonObject&config,const Route&r){
    const auto key=config.value("apiKey").toString();
    static const QRegularExpression allowed(QStringLiteral(R"(^[A-Za-z0-9._~+/\-]+=*\z)"));
    return config.value("id")==r.id&&config.value("kind")=="api"&&config.value("model")==r.model&&
        config.value("endpoint")==r.registered.value("endpoint")&&config.value("authMode")!="official"&&
        R::ordinaryRecognitionDestination(config.value("endpoint").toString())==r.url&&key.size()<=4096&&allowed.match(key).hasMatch();
}
// Local UI discriminator only. Never infer a grant from a missing subtitle
// field, and never add this view's fields to the planner projection.
static QString viewProfile(const M::Authority&a){
    if(!a.ordinary||!M::validTrackProfile(a))return {};
    return M::wavOnly(a)?M::wavOnlyProfile:QStringLiteral("paired_v1");
}
static QJsonObject terminalView(const Ptr&r,const QString&phase,const QString&why={}){
    QJsonObject view{{"phase",phase},{"project",r->batch.project},{"goal",r->goal},{"reason",why}};
    if(phase=="applied")view["trackProfile"]=viewProfile(r->batch.authority);
    return view;
}
static QJsonObject startView(const Ptr&r){
    const auto&b=r->batch;
    QJsonObject view{{"phase",r->phase},{"project",b.project},{"goal",r->goal},{"files",b.files},
        {"trackProfile",viewProfile(b.authority)},{"audioId",b.audioId},{"audioName",b.audioName},
        {"model",r->chosen.model},{"endpoint",r->chosen.url}};
    if(!M::wavOnly(b.authority))view["subtitleName"]=b.subtitleName;
    return view;
}
static bool currentView(const Run&r){
    const auto&b=r.batch;const auto&a=b.authority;const auto&v=r.view;
    const auto profile=viewProfile(a);
    if(profile.isEmpty()||v.value("trackProfile")!=profile||v.value("phase")!=r.phase||
       v.value("project")!=a.project||v.value("goal")!=a.goal||v.value("files")!=b.files||
       (r.phase!="choose"&&(v.value("model")!=r.chosen.model||v.value("endpoint")!=r.chosen.url))||
       b.audioId.isEmpty()||b.audioId!=a.audio.asset||v.value("audioId")!=b.audioId||
       b.audioName.isEmpty()||v.value("audioName")!=b.audioName)return false;
    if(M::wavOnly(a))return b.files.size()==3&&b.basis.value("trackProfile")==profile&&
        b.subtitleId.isNull()&&b.subtitleName.isNull()&&!v.contains("subtitleName")&&!v.contains("captionRisk")&&!v.contains("captionChecks");
    return b.files.size()==4&&!b.basis.contains("trackProfile")&&!b.subtitleId.isEmpty()&&
        b.subtitleId==a.caption.asset&&!b.subtitleName.isEmpty()&&v.value("subtitleName")==b.subtitleName;
}
static bool reviewTracksCurrent(const Material::Batch&b,const QJsonObject&choice){
    const auto&a=b.authority;
    if(viewProfile(a).isEmpty()||!N::W::validOrdinaryReview(choice,M::wavOnly(a))||
       choice.value("authorityHash")!=C::hash(M::identity(a))||
       choice.value("batch")!=a.ordinaryBatch||choice.value("audioAsset")!=b.audioId||
       choice.value("audioReceipt")!=a.audio.queueReceipt||!choice.value("sourceAudioAssets").isArray())return false;
    const auto sound=choice.value("sourceAudioAssets").toArray();
    if(sound.size()>a.videos.size()||choice.value("audioMode")!=(sound.isEmpty()?
       QStringLiteral("selected_wav_no_extra_track"):QStringLiteral("selected_wav_zero_video_gain")))return false;
    if(M::wavOnly(a))return choice.value("version")==2&&choice.value("trackProfile")==M::wavOnlyProfile&&
        choice.value("captionMode")=="absent"&&!choice.contains("subtitleAsset")&&!choice.contains("subtitleReceipt")&&
        !choice.contains("subtitleRisk")&&!choice.contains("requiresVisualNoDoubleReview");
    return choice.value("version")==1&&!choice.contains("trackProfile")&&choice.value("captionMode")=="editable_disabled"&&
        choice.value("subtitleAsset")==b.subtitleId&&choice.value("subtitleReceipt")==a.caption.queueReceipt&&
        choice.value("requiresVisualNoDoubleReview")==false;
}
// Same review window as the other native draft-review surfaces. The age is
// monotonic and never extended by changing a checkbox.
inline constexpr qint64 nativeReviewWindowMs=120000;
static bool reviewExpired(const Run&r){
    const auto&n=r.nativeReview;
    return r.phase=="candidate"&&n.age.isValid()&&n.age.hasExpired(nativeReviewWindowMs);
}
static QByteArray reviewBinding(const Run&r){
    const auto&n=r.nativeReview;
    const auto authority=M::identity(r.batch.authority);
    if(authority.isEmpty()||n.candidate.isEmpty()||!C::fingerprint(n.displayHash)||
       !C::fingerprint(r.shadowSeal)||!C::fingerprint(r.reviewSHA)||!reviewTracksCurrent(r.batch,r.decision))return {};
    return pin({{"cycle",r.cycle},{"candidate",n.candidate},{"authority",authority},
        {"selection",r.batch.basis},{"decision",r.decision},{"displayHash",n.displayHash},
        {"shadowSeal",r.shadowSeal},{"reviewSHA",r.reviewSHA},{"destination",r.destination}});
}
static bool nativeCandidateCurrent(const Run&r){
    const auto&n=r.nativeReview;
    return r.phase=="candidate"&&r.transmit&&!r.apply&&r.send==Run::Send::Consumed&&
        !r.raw.isEmpty()&&n.candidate==r.candidateKey&&r.view.value("candidateKey")==n.candidate&&
        !n.generation.isEmpty()&&n.age.isValid()&&!reviewExpired(r)&&n.consumedSeal.isEmpty()&&
        n.displayHash==C::hash(r.view)&&!n.binding.isEmpty()&&n.binding==reviewBinding(r)&&
        (!M::wavOnly(r.batch.authority)||!n.subtitle);
}
static QByteArray approvedReviewSeal(const Run&r){
    const auto&n=r.nativeReview;
    const bool needsSubtitle=!M::wavOnly(r.batch.authority);
    if(!n.audio||n.subtitle!=needsSubtitle||n.generation.isEmpty()||
       n.binding.isEmpty()||n.binding!=reviewBinding(r))return {};
    return pin({{"generation",n.generation},{"binding",QString::fromLatin1(n.binding.toHex())},
        {"audio",n.audio},{"subtitle",n.subtitle}});
}
static bool consumedReviewCurrent(const Run&r){
    const auto&n=r.nativeReview;
    return r.phase=="applying"&&r.apply&&r.transmit&&r.send==Run::Send::Consumed&&
        !r.raw.isEmpty()&&r.candidateKey.isEmpty()&&
        !n.consumedSeal.isEmpty()&&n.consumedSeal==approvedReviewSeal(r);
}
static void reviewEvent(const Run&r,const QString&status,const QString&reason={},const QString&role={}){
    QJsonObject fields{{"stage","candidate_review"},{"status",status},{"jobId",Diagnostics::id(r.batch.authority.job)}};
    if(!reason.isEmpty())fields["reason"]=reason;
    if(!role.isEmpty())fields["role"]=role;
    Diagnostics::record("edit.selected_plan",fields,status=="rejected"?Diagnostics::Level::Warning:Diagnostics::Level::Info);
}
static bool matchingSelection(const Ptr&r,const QJsonArray&notes){
    if(notes.size()>16||notes.size()<2)return false;
    QSet<QString> touched,unique;
    for(auto x:notes){
        const auto n=x.toObject();const auto src=n.value("source").toString(),summary=n.value("summary").toString();
        const auto ord=n.value("ordinal").toInteger(-1);const auto name=src+":"+QString::number(ord);
        if(n.size()!=3||src.isEmpty()||summary.trimmed().isEmpty()||summary.size()>120||ord<0||
           unique.contains(name)||ProviderRequest::privateText(summary))return false;
        bool known=false;for(auto point:r->points){
            const auto p=point.toObject();
            if(p.value("source")==src&&p.value("ordinal")==ord){known=true;break;}
        }
        if(!known)return false;
        unique.insert(name);touched.insert(src);
    }
    return touched.size()==2;
}
static QString textIssue(const Ptr&r,const QString&source,qint64 ordinal,const QString&text){
    using Issue=M::OrdinaryTextIssue;
    switch(r->frozen->ordinaryTextIssue(source,ordinal,text)){
    case Issue::TooShort:return QStringLiteral("摘要至少 3 个字");
    case Issue::TooLong:return QStringLiteral("摘要过长");
    case Issue::Unsafe:return QStringLiteral("请去掉敏感或异常字符");
    case Issue::Original:return QStringLiteral("请改写识别原文");
    case Issue::CandidatePointMismatch:return QStringLiteral("候选与当前时点不符");
    case Issue::Unavailable:return QStringLiteral("本次核对已失效");
    case Issue::None:break;
    }
    return ProviderRequest::privateText(text)?QStringLiteral("请去掉路径或凭据"):QString{};
}
static bool validUsage(const QJsonObject&u,const QString&model){
    if(u.value("provider")!="api"||u.value("model")!=model||u.value("remoteRequests")!=1)return false;
    for(auto it=u.constBegin();it!=u.constEnd();++it){
        if(it.key()=="provider"||it.key()=="model"||it.key()=="remoteRequests")continue;
        if(!QStringList{"input","output","cached"}.contains(it.key())||it.value().toInteger(-1)<0||
           it.value().toInteger()>1000000000)return false;
    }
    return true;
}
static QString captionRisk(const QString&risk){
    // Preserve the native risk gate. These labels are display only, and
    // its older broad-text comparison cannot by itself assert duplication.
    if(risk=="matching_hard_text_candidate"||risk=="visible_text_overlap_candidate")
        return QStringLiteral("画面文字待核对");
    if(risk=="authored_duplicate_candidate")return QStringLiteral("SRT疑似重复，待核对");
    if(risk=="authored_overlapping_cues")return QStringLiteral("字幕时段有重叠");
    if(risk=="no_intersecting_cue"||risk=="unknown_between_samples")return QStringLiteral("字幕未核对");
    return {};
}
static QString shadow(const QJsonObject&doc){
    // Reassembly mints native clip IDs. Bind everything else, in order,
    // including hidden subtitle literals and track gains, before commit.
    QJsonArray rows;QSet<QString> ids;
    for(auto v:doc.value("clips").toArray()){
        auto row=v.toObject();const auto id=row.take("id").toString();
        if(id.isEmpty()||ids.contains(id))return {};
        ids.insert(id);rows.append(row);
    }
    if(rows.isEmpty())return {};
    auto next=doc;next["clips"]=rows;next.remove("revision");next.remove("updatedAt");
    return C::hash(next);
}
static void resetSensitive(const Ptr&r){
    r->raw.clear();r->notes={};r->points={};r->outgoing={};r->decision={};
    r->nativeReview={};r->candidateKey.clear();
    r->choices.clear();r->requestSeal.clear();r->sourceBinding.clear();r->privateBinding.clear();
    r->historySession.reset();r->beforeTime.clear();
    r->transmit=false;r->apply=false;r->send=Run::Send::Consumed;
}
}
namespace SP=SelectedPlanHost;

bool Studio::selectedPlanReserved(const QString&key) const {
    if(key.isEmpty())return false;
    if(selectedPlanRun&&(key==selectedPlanRun->batch.authority.job||key==selectedPlanRun->batch.authority.owner))return true;
    if(!db.get(SP::space,"job/"+key).isEmpty()||!db.get(SP::space,"owner/"+key).isEmpty())return true;
    const auto job=db.get("jobs",key);
    if(job.value(SP::D::grantKey).toObject().contains("ordinaryBatch")||job.contains(SP::marker)||db.get("jobHeads",key).contains(SP::marker))return true;
    const auto mid=job.value("messageId").toString();
    if(mid.isEmpty())return false;
    return !db.get(SP::space,"owner/"+mid).isEmpty()||db.get("chat/"+job.value("scope").toString(),mid).contains(SP::marker);
}
bool Studio::selectedPlanAvailable() const {
#ifndef Q_OS_MAC
    return false;
#else
    try{
        if(shuttingDown||current.value("id").toString().isEmpty()||scope()=="home"||
           (selectedPlanRun&&!selectedPlanRun->retired)||!SP::M::B::emptyDraft(current)||
           busy()||!activeJobs.isEmpty()||!dispatching.isEmpty()||normalRoleUiOwnsPending()||
           !sourceComposeContinuation.isEmpty()||!selectedRecognition.owner.isEmpty()||
           !entryCycle.isEmpty()||!db.list("attachment/"+scope()).isEmpty()||
           db.get("paused",scope()).value("value").toBool())return false;
        // Cheap visibility gate; only the explicit UI action performs the
        // full DB/receipt admission. No file reads, credentials or discovery.
        const auto project=scope(),key=db.get(SP::V::pointerSpace,project).value("queue").toString();
        if(!SP::C::fingerprint(key))return false;
        const auto m=db.get(SP::C::manifestSpace,key),queue=db.get(SP::C::queueSpace,key);
        const auto owner=m.value("owner").toString();
        const auto assets=m.value("assets").toObject();
        if(m.value("project")!=project||m.value("revision")!=current.value("revision")||!SP::C::id(owner)||
           (assets.size()!=3&&assets.size()!=4)||queue.value("runAllowed")!=false||
           queue.value("items").toObject().keys()!=assets.keys()||
           db.get(SP::C::selectedOriginSpace,owner).isEmpty())return false;
        int video=0,audio=0,subtitle=0;
        for(auto it=assets.constBegin();it!=assets.constEnd();++it){
            const auto kind=it.value().toObject().value("kind").toString();
            const auto item=SP::C::item(queue,it.key());
            const auto state=item.value("state").toString();
            // Fully decoded audio can still lack diarization. This is
            // visibility, never approval: discover/held proofs below require
            // usable exact visual samples and complete selected track clocks.
            if(state!="complete"&&(state!="partial"||(kind!="audio"&&kind!="video")))return false;
            if(kind=="video")++video;
            else if(kind=="audio"&&item.value("localPlan").toObject().value("kind")=="audio_wav")++audio;
            else if(kind=="subtitle")++subtitle;
            else return false;
        }
        return video==2&&audio==1&&((assets.size()==3&&subtitle==0)||(assets.size()==4&&subtitle==1));
    }catch(...){return false;}
#endif
}


QString Studio::beginSelectedPlan(const QString&project,const QString&goal){
    if(!selectedPlanAvailable()||scope()!=project)return {};
    const auto r=std::make_shared<SP::Run>();
    r->cycle=newId();r->batch.project=project;r->goal=goal;
    // An in-progress workspace switch cannot seed even an informational note.
    if (!changingHistorySession && !shuttingDown && QThread::currentThread()==thread())
        r->historySession=selectedHistorySession;
    selectedPlanRun=r;
    try{
        const auto doc=db.get("documents",project);
        if(goal!=draft()||goal.trimmed().isEmpty()||!SP::M::T::safeText(goal,600)||
           ProviderRequest::privateText(goal)||SP::R::privatePrompt(goal,doc)){
            endSelectedPlan(r,"请检查编排要求");return r->cycle;
        }
        const auto b=SP::Material::discover(db,project);
        if(!b){endSelectedPlan(r,"本批证据或格式不符合");return r->cycle;}
        r->batch=*b;
        auto&a=r->batch.authority;a.job=newId();a.owner=newId();a.goal=goal;a.epoch=epochs.value(a.job);
        const auto beforeTime=doc.value("updatedAt").toString();
        if (r->historySession && *r->historySession==selectedHistorySession &&
            !changingHistorySession && beforeTime.size()==24 && beforeTime.endsWith(QLatin1Char('Z')) &&
            doc.value("id")==a.project && doc.value("revision")==a.revision &&
            ScopeEvidence::snapshotHash(doc)==a.documentHash)
            r->beforeTime=beforeTime;
        r->history=db.history(project,1,false);
        r->sourceReg=db.get("connections",r->batch.visionConnection);
        r->selectedEditor=activeConnectionId();r->editorModel=chatModel(r->selectedEditor,false,project);
        r->monitor=std::make_shared<ProposalSourceProof::Monitor>(SP::C::hash(SP::M::identity(a)),a.project);
        r->view=SP::startView(r);
        QJsonArray options;
        for(auto v:db.list("connections")){
            const auto route=SP::route(*b,v.toObject());
            if(!route||r->choices.size()>=64)continue;
            r->choices.insert(route->key,*route);
            options.append(QJsonObject{{"key",route->key},{"label",QStringLiteral("编辑连接 %1").arg(options.size()+1)},
                           {"model",route->model},{"endpoint",route->url}});
        }
        r->view["routes"]=options;
        if(!selectedPlanCurrent(r)){endSelectedPlan(r,"项目状态已变化");return r->cycle;}
        emit selectedPlanChanged();
        return r->cycle;
    }catch(...){endSelectedPlan(r,"本批资料待核对");return r->cycle;}
}
QVariantMap Studio::selectedPlanView(const QString&cycle)const{
    const auto r=selectedPlanRun;
    if(!r||cycle.isEmpty()||r->cycle!=cycle)return {};
    auto view=r->view;
    if(!r->retired&&SP::nativeCandidateCurrent(*r)){
        const auto&n=r->nativeReview;
        view["nativeReview"]=QJsonObject{{"generation",n.generation},{"audioApproved",n.audio},{"subtitleApproved",n.subtitle}};
    }
    return view.toVariantMap();
}
QString Studio::selectedPlanTextIssue(const QString&cycle,const QString&source,qint64 ordinal,const QString&text)const{
    // Keystroke feedback only. No DB/credential read, authorization,
    // network or mutation. Preview and send independently recheck custody.
    const auto r=selectedPlanRun;
    if(!r||r->retired||cycle.isEmpty()||r->cycle!=cycle||r->phase!="notes"||!r->frozen||
       shuttingDown||!r->monitor||r->monitor->cancelled.load()||scope()!=r->batch.project||
       current.value("revision")!=r->batch.authority.revision||
       qint64(epochs.value(r->batch.authority.job))!=r->batch.authority.epoch||
       (source.isEmpty()&&(ordinal!=-1||text!=r->goal)))return QStringLiteral("本次核对已失效");
    return SP::textIssue(r,source,ordinal,text);
}
bool Studio::selectedPlanCurrent(const SP::Ptr&r,bool allowSave,QJsonArray*localDisplayPoints)const{
    if(!r||r!=selectedPlanRun||r->retired||shuttingDown||!r->monitor||r->monitor->cancelled.load())return false;
    const auto&b=r->batch;const auto&a=b.authority;const auto&c=r->chosen;
    if((r->phase=="candidate"&&!SP::nativeCandidateCurrent(*r))||(r->phase=="applying"&&!SP::consumedReviewCurrent(*r))||
       !SP::currentView(*r)||scope()!=a.project||current.value("id")!=a.project||draft()!=r->goal||r->goal!=a.goal||
       r->selectedEditor!=activeConnectionId()||chatModel(r->selectedEditor,false,a.project)!=r->editorModel||
       qint64(epochs.value(a.job))!=a.epoch||db.get("paused",a.project).value("value").toBool()||
       !db.list("attachment/"+a.project).isEmpty()||!selectedRecognition.owner.isEmpty()||
       normalRoleUiOwnsPending()||!sourceComposeContinuation.isEmpty()||!entryCycle.isEmpty()||
       db.get(SP::V::pointerSpace,a.project).value("queue")!=b.queue||db.get("connections",b.visionConnection)!=r->sourceReg)
        return false;
    if(!c.key.isEmpty()){
        if(db.get("connections",c.id)!=c.registered||SP::R::route(c.registered,c.model)!=r->routeProof||
           r->privateBinding.isEmpty()||r->sourceBinding.isEmpty())return false;
        const auto planner=connectionConfig(c.id);
        if(SP::pin(planner)!=r->privateBinding)return false;
        const auto recognition=connectionConfig(b.visionConnection);
        if(SP::pin(recognition)!=r->sourceBinding)return false;
        // Use only these already-pinned in-memory configs. Never stash keys
        // in the view, index, callback state or diagnostics.
        if(localDisplayPoints){
            const auto sourceKey=recognition.value("apiKey").toString(),plannerKey=planner.value("apiKey").toString();
            for(qsizetype i=0;i<localDisplayPoints->size();++i){
                auto point=localDisplayPoints->at(i).toObject();
                const auto local=point.value("localObservation").toString();
                if(local.isEmpty())continue;
                if(sourceKey.isEmpty()||plannerKey.isEmpty()||local.contains(sourceKey)||local.contains(plannerKey)||
                   ProviderRequest::privateText(local)){
                    point.remove("localObservation");localDisplayPoints->replace(i,point);
                }
            }
        }
    }else if(r->admitted||localDisplayPoints)return false;
    const auto doc=db.get("documents",a.project);
    if(doc.value("id")!=a.project||savedAssetRows!=doc.value("assets").toArray())return false;
    const auto job=db.get("jobs",a.job),owner=db.get("chat/"+a.project,a.owner);
    const bool saved=job.value("stage")=="multirole_native_committed";
    if(saved){
        if(!allowSave||!r->apply||!r->admitted||r->decision.isEmpty()||r->shadowSeal.isEmpty()||SP::shadow(doc)!=r->shadowSeal||
           doc.value("revision")!=a.revision+1||
           (!r->receipt.isEmpty()&&(current.value("revision")!=a.revision+1||current.value("clips")!=doc.value("clips"))))return false;
        const auto receipt=db.get(SP::N::receiptSpace,a.job);
        const auto associations=receipt.value("authoredAssociations");
        if(receipt.isEmpty()||(!r->receipt.isEmpty()&&receipt!=r->receipt)||
           (SP::M::wavOnly(a)&&(!associations.isObject()||!associations.toObject().isEmpty()))||
           receipt.value("jobId")!=a.job||receipt.value("ownerId")!=a.owner||receipt.value("projectId")!=a.project||
           receipt.value("authorityHash")!=SP::C::hash(SP::M::identity(a))||receipt.value("nativeConsentHash")!=SP::C::hash(r->consent)||
           receipt.value("ordinaryReviewHash")!=SP::C::hash(r->decision)||receipt.value("beforeHash")!=a.documentHash||
           receipt.value("afterHash")!=ScopeEvidence::snapshotHash(doc)||receipt.value("afterRevision")!=a.revision+1||
           !db.applied(SP::N::appliedKey(a.job))||!db.hasSingleActiveAIRoundEdit(a.project,a.job))return false;
        auto expected=r->job;expected["stage"]="multirole_native_committed";expected["savedTimelineEdit"]=true;
        expected["verifiedEditing"]=true;expected["verifiedRevision"]=a.revision+1;expected["updatedAt"]=job.value("updatedAt");
        expected["sourceUnderstandingMultiRoleNativeReceipt"]=SP::C::hash(receipt);
        if(expected!=job)return false;
    }else if(doc.value("revision")!=a.revision||current.value("revision")!=a.revision||
            current.value("clips")!=doc.value("clips")||SP::M::B::emptyDraft(doc)==false||
            ScopeEvidence::snapshotHash(doc)!=a.documentHash||r->history!=db.history(a.project,1,false))return false;
    if(!r->admitted)return !busy()&&activeJobs.isEmpty()&&dispatching.isEmpty()&&job.isEmpty()&&owner.isEmpty();
    return activeJobs.contains(a.job)&&!dispatching.contains(a.project)&&!r->seal.isEmpty()&&
        db.get(SP::space,"job/"+a.job)==r->seal&&db.get(SP::space,"owner/"+a.owner)==r->seal&&
        owner==r->owner&&(saved||job==r->job)&&
        OwnerAuthorityExclusive::only(OwnerAuthorityExclusive::Family::MixedComposition,job,owner)&&
        ProjectRoute::jobValid(db,job);
}
bool Studio::selectedPlanCustody(const SP::Ptr&r,bool allowSave,QJsonArray*localDisplayPoints)const{
    if(!selectedPlanCurrent(r,allowSave,localDisplayPoints)||!r->admitted||!r->held||!r->proofs.runtimeCurrent||
       !r->proofs.runtimeCurrent())return false;
    return r->held->current(db.get("documents",r->batch.project),r->batch.authority);
}
void Studio::observeSelectedPlan(bool force){
    const auto r=selectedPlanRun;
    if(!r||r->retired){emit selectedPlanChanged();return;}
    if(r->finishing&&!force)return;
    try{if(!force&&selectedPlanCurrent(r,r->apply))return;}catch(...){}
    endSelectedPlan(r,SP::reviewExpired(*r)?QStringLiteral("核对已过期，请重开"):QStringLiteral("授权已变化，请重开"));
}
void Studio::endSelectedPlan(const SP::Ptr&r,const QString&why,bool stop,SelectedPlanExit planExit){
    if(!r||r!=selectedPlanRun||r->retired)return;
    r->retired=true;
    if(r->monitor)r->monitor->cancelled.store(true);
    const bool cancelled=why=="已取消"||why=="本次编排已停止";
    const bool pending=why=="草稿已保存，待核对";
    Diagnostics::record("edit.selected_plan",{{"stage",r->phase},{"jobId",Diagnostics::id(r->batch.authority.job)},
        {"status",cancelled?"cancelled":pending?"unverified":"rejected"},{"fileCount",qint64(r->batch.files.size())},
        {"reason",cancelled?"stopped":why=="本批证据或格式不符合"?"scope_ineligible":
            why=="音轨或字幕待核对"?"track_review_invalid":why=="应用授权已变化"?"review_changed":
            why=="核对已过期，请重开"?"review_expired":pending?"saved_unverified":"plan_unavailable"}},
        cancelled?Diagnostics::Level::Info:Diagnostics::Level::Warning);
    r->phase="error";r->view=SP::terminalView(r,"error",why);
    SP::resetSensitive(r);
    if(stop&&r->admitted&&!shuttingDown){
        const auto id=r->batch.authority.job;
        const auto abort=[this,id,planExit]{
            if(!shuttingDown&&activeJobs.contains(id))safe([&]{
                const auto job=db.get("jobs",id);
                if(job.value("status")=="running"&&selectedPlanReserved(id))stopJob(id,false,true,planExit);
            });
        };
        if(db.writeTransactionActive())QTimer::singleShot(0,this,abort);
        else abort();
    }
    if(!shuttingDown)emit selectedPlanChanged();
}
void Studio::cancelSelectedPlan(const QString&cycle){
    const auto r=selectedPlanRun;
    if(!r||cycle.isEmpty()||r->cycle!=cycle)return;
    if(!r->retired)endSelectedPlan(r,"已取消");
    if(r==selectedPlanRun&&r->retired){selectedPlanRun.reset();emit selectedPlanChanged();}
}
void Studio::selectedPlanDraftChanging(const QString&text){
    const auto r=selectedPlanRun;
    if(r&&!r->retired&&text!=r->goal)endSelectedPlan(r,"编排要求已变化");
}

bool Studio::selectedPlanActive()const{return selectedPlanRun&&!selectedPlanRun->retired;}


void Studio::prepareSelectedPlan(const QString&cycle,const QString&routeKey,const QVariantList&notes){
    const auto r=selectedPlanRun;
    if(!r||r->retired||cycle.isEmpty()||r->cycle!=cycle)return;
    try{
        if(!selectedPlanCurrent(r)||!r->choices.contains(routeKey))return endSelectedPlan(r,"编排授权已变化");
        if(r->phase=="choose"&&notes.isEmpty())return prepareSelectedSources(r,routeKey);
        if(r->phase!="notes"||routeKey!=r->chosen.key||!r->frozen||
           !selectedPlanCustody(r))return endSelectedPlan(r,"素材已变化，请重开");
        const auto retry=[&](const QString&reason,const char*code){
            r->view["notesIssue"]=reason;
            Diagnostics::record("edit.selected_plan",{{"stage","notes"},{"status","needs_input"},
                {"reason",QString::fromLatin1(code)}},Diagnostics::Level::Warning);
            emit selectedPlanChanged();
        };
        if(notes.size()>16)return retry("最多选择 16 条","selection_count");
        const auto exact=QJsonArray::fromVariantList(notes);
        if(!SP::matchingSelection(r,exact))return retry("请核对已选摘要","selection_invalid");
        bool insufficientReviewedPoints=false;
        const auto review=r->frozen->ordinaryReview(db,r->proofs.videoProofs,exact,&insufficientReviewedPoints);
        if(insufficientReviewedPoints)return retry("请多选画面时点","reviewed_point_capacity");
        if(review.isEmpty()){
            // The shared native review already rejected. Surface the specific
            // point error for callers that bypassed inline UI feedback.
            for(auto value:exact){
                const auto note=value.toObject();
                if(r->frozen->ordinaryTextIssue(note.value("source").toString(),
                    note.value("ordinal").toInteger(-1),note.value("summary").toString())==
                    SP::M::OrdinaryTextIssue::CandidatePointMismatch)
                    return retry("候选与当前时点不符","candidate_point_mismatch");
            }
            return retry("请脱敏目标或摘要","disclosure_text_rejected");
        }
        const auto body=QJsonDocument(review).toJson(QJsonDocument::Compact);
        if(body.size()>1024*1024||
           !SP::permitted(review,connectionConfig(r->batch.visionConnection),connectionConfig(r->chosen.id)))
            return retry("请脱敏目标或摘要","disclosure_text_rejected");
        if(!selectedPlanCustody(r))return endSelectedPlan(r,"素材已变化，请重开");
        r->notes=exact;r->outgoing=review;
        r->reviewKey=newId();r->reviewSHA=SP::C::hash(review);
        r->destination=SP::C::hash(QJsonObject{{"url",r->chosen.url},{"model",r->chosen.model},{"connection",r->chosen.id}});
        r->phase="disclose";r->view=SP::startView(r);
        r->view["reviewJson"]=QString::fromUtf8(body);r->view["reviewKey"]=r->reviewKey;
        emit selectedPlanChanged();
    }catch(...){endSelectedPlan(r,"编排资料待核对");}
}
void Studio::prepareSelectedSources(const SP::Ptr&r,const QString&routeKey){
    const auto&b=r->batch;const auto&a=b.authority;
    const auto prior=SP::Material::discover(db,a.project);
    if(!prior||prior->basis!=b.basis||prior->queue!=b.queue||prior->files!=b.files||
       prior->authority.tracks!=a.tracks||prior->visionConnection!=b.visionConnection||prior->visionModel!=b.visionModel||
       prior->authority.documentHash!=a.documentHash)return endSelectedPlan(r,"本批素材已变化");
    const auto c=r->choices.value(routeKey);
    const auto src=connectionConfig(b.visionConnection),editor=connectionConfig(c.id);
    if(!SP::validBearer(editor,c)||!SP::permitted(a.goal,src,editor))
        return endSelectedPlan(r,"请检查编辑连接和要求");
    r->chosen=c;r->privateBinding=SP::pin(editor);r->sourceBinding=SP::pin(src);
    r->routeProof=SP::R::route(c.registered,c.model);
    // A local job holds the original files while the user reviews them.
    // No send permit and no bindable native choice exists at this stage.
    r->consent=SP::N::commitGrant(a,"voice");
    if(r->consent.isEmpty()||!selectedPlanCurrent(r))return endSelectedPlan(r,"本批授权待核对");
    const auto time=nowISO();
    QJsonObject owner{{"id",a.owner},{"role","user"},{"text",a.goal},{"status","running"},
        {"createdAt",time},{"connectionId",c.id},{"requestedModel",c.model},
        {"localEvidenceOnly",true},{"mixedCompositionVersion",1},{SP::marker,1},{SP::D::selectionKey,SP::D::selection(a)},
        {SP::D::routeKey,r->routeProof},{SP::N::grantKey,r->consent}};
    QJsonObject job{{"id",a.job},{"scope",a.project},{"projectId",a.project},{"messageId",a.owner},
        {"name","本批编排"},{"prompt",a.goal},{"connectionId",c.id},{"requestedModel",c.model},
        {"status","running"},{"stage","plan"},{"phase","核对素材"},{"progress",0.0},{"createdAt",time},
        {"requiresTimelineEdit",true},{"manager",false},{"adviceOnly",false},{"wantsExport",false},
        {"sourceStudy",false},{"sceneNarration",false},{"verifiedEditing",false},
        {"commands",QJsonArray{}},{"localEvidenceOnly",true},{"mixedCompositionVersion",1},{SP::marker,1},{SP::N::grantKey,r->consent}};
    r->seal={{"version",1},{"project",a.project},{"owner",a.owner},{"job",a.job},
        {"identity",SP::C::hash(SP::M::identity(a))}};
    db.transaction([&]{
        require(selectedPlanCurrent(r)&&db.activeMessages(a.project).isEmpty()&&
            db.get(SP::space,"job/"+a.job).isEmpty()&&db.get(SP::space,"owner/"+a.owner).isEmpty()&&
            db.get("jobHeads",a.job).isEmpty()&&db.jobsForMessages({a.owner}).isEmpty(),"本批授权已变化");
        recordMessage(a.project,owner);db.put("jobs",a.job,job);
        db.put(SP::space,"job/"+a.job,r->seal);db.put(SP::space,"owner/"+a.owner,r->seal);
        const auto localGrant=[&]{
            return r==selectedPlanRun&&!r->retired&&!r->monitor->cancelled.load()&&!shuttingDown&&
                qint64(epochs.value(a.job))==a.epoch&&scope()==a.project&&draft()==a.goal&&
                db.get(SP::space,"job/"+a.job)==r->seal&&db.get(SP::space,"owner/"+a.owner)==r->seal&&
                db.get("connections",c.id)==c.registered&&db.get("connections",b.visionConnection)==r->sourceReg&&
                SP::pin(connectionConfig(c.id))==r->privateBinding&&SP::pin(connectionConfig(b.visionConnection))==r->sourceBinding;
        };
        require(SP::D::persistExplicitGrant(db,a,localGrant),"本批授权已变化");
        owner[SP::D::grantKey]=SP::M::identity(a);job[SP::D::grantKey]=SP::M::identity(a);job[SP::D::routeKey]=r->routeProof;
        require(db.get("jobs",a.job)==job&&db.get("chat/"+a.project,a.owner)==owner&&
            ProjectRoute::jobValid(db,job)&&OwnerAuthorityExclusive::only(OwnerAuthorityExclusive::Family::MixedComposition,job,owner),
            "任务状态已变化");
        db.put("jobHeads",a.job,jobSummary(job));
    });
    r->job=job;r->owner=owner;r->admitted=true;
    activeJobs.insert(a.job);sourceAudioCancels.insert(a.job,std::shared_ptr<std::atomic_bool>(r->monitor,&r->monitor->cancelled));
    r->phase="preparing";r->view=SP::startView(r);
    emit selectedPlanChanged();emit jobsChanged();emit conversationChanged();
    const auto approval=[this,weak=SP::Weak(r)]{return selectedPlanCurrent(weak.lock());};
    if(!approval())return endSelectedPlan(r,"本批授权已变化");
    const auto auth=SP::D::currentAuthority(db,a,approval);
    const auto discovery=SP::Discovery::freeze(db,b.queue,a,auth,r->monitor);
    if(!discovery||!approval())return endSelectedPlan(r,"素材证据待核对");
    auto*watch=new QFutureWatcher<std::shared_ptr<const SP::Discovery::Verified>>(this);
    connect(watch,&QFutureWatcherBase::finished,this,[this,r,watch,discovery,auth,approval]{
        watch->deleteLater();
        if(selectedPlanRun!=r||r->retired)return;
        try{
            const auto checked=watch->result();
            if(!checked||!approval())return endSelectedPlan(r,"素材文件已变化");
            r->proofs=SP::Discovery::bind(db,discovery,checked);r->held=SP::Discovery::nativeHeld(checked);
            const auto&proof=r->proofs;
            if(!proof.current||!selectedPlanCustody(r))return endSelectedPlan(r,"素材核对未完成");
            QString why;
            auto frozen=SP::M::Frozen::freeze(db,auth,proof.localFreshness,proof.videoProofs,&why,proof.ordinarySlices);
            if(!frozen.frozen()||!approval()){
                if(why=="ordinary_text_index_bound"){
                    Diagnostics::record("edit.selected_plan",{{"stage","freeze"},{"status","rejected"},
                        {"reason","ordinary_text_index_bound"}},Diagnostics::Level::Warning);
                    return endSelectedPlan(r,"本批画面证据超限");
                }
                Diagnostics::record("edit.selected_plan",{{"stage","freeze"},{"status","rejected"}},Diagnostics::Level::Warning);
                return endSelectedPlan(r,"素材索引待核对");
            }
            r->frozen=std::make_shared<SP::M::Frozen>(std::move(frozen));
            auto points=SP::Material::points(db,*r->frozen,proof.videoProofs);
            if(points.size()<2||points.size()>1280||!selectedPlanCustody(r,false,&points))
                return endSelectedPlan(r,"画面时点待核对");
            int localCount=0;
            for(const auto&point:points)if(point.toObject().contains("localObservation"))++localCount;
            r->points=std::move(points);
            r->phase="notes";r->view=SP::startView(r);r->view["points"]=r->points;
            Diagnostics::record("edit.selected_plan",{{"stage","notes"},{"status","ready"},
                {"pointCount",qint64(r->points.size())},{"localObservationCount",localCount}});
            emit selectedPlanChanged();
        }catch(...){endSelectedPlan(r,"素材核对未完成");}
    });
    watch->setFuture(SP::Discovery::verifyAsync(discovery));
    auto*guard=new QTimer(this);guard->setInterval(400);
    connect(guard,&QTimer::timeout,this,[this,guard,weak=SP::Weak(r)]{
        const auto rr=weak.lock();
        if(!rr||rr!=selectedPlanRun||rr->retired){guard->stop();guard->deleteLater();return;}
        if(rr->finishing||db.writeTransactionActive())return;
        try{if(rr->held?selectedPlanCustody(rr,rr->apply):selectedPlanCurrent(rr))return;}catch(...){}
        guard->stop();guard->deleteLater();
        endSelectedPlan(rr,SP::reviewExpired(*rr)?QStringLiteral("核对已过期，请重开"):QStringLiteral("本批授权已变化"));
    });
    guard->start();
}


QJsonObject Studio::selectedPlanWorkerPin(const QString&key,const SP::Ptr&r)const{
    using Send=SP::Run::Send;
    if(!r||r!=selectedPlanRun||r->retired||r->phase!="sending"||!r->transmit||!r->admitted||
       (r->send!=Send::Ready&&r->send!=Send::Claimed)||key!=r->batch.authority.job||
       r->chosen.url.isEmpty()||r->chosen.model.isEmpty()||r->outgoing.isEmpty()||r->reviewSHA!=SP::C::hash(r->outgoing))return {};
    return {{"url",r->chosen.url},{"model",r->chosen.model},{"reviewSHA",r->reviewSHA}};
}
bool Studio::selectedPlanWorkerCurrent(const QString&key,const QJsonObject&request,const SP::Ptr&r,bool handoff){
    using Send=SP::Run::Send;
    try{
        if(!r||selectedPlanWorkerPin(key,r).isEmpty()||r->send!=(handoff?Send::Claimed:Send::Ready))return false;
        r->send=Send::Consumed;
        if(!r->frozen||!SP::permitted(r->outgoing,connectionConfig(r->batch.visionConnection),connectionConfig(r->chosen.id))||
           SP::pin(request)!=r->requestSeal||!selectedPlanCustody(r)||
           request.value("connection").toObject().value("apiKey")!=connectionConfig(r->chosen.id).value("apiKey")||
           request.value("reviewJson").toString().toUtf8()!=QJsonDocument(r->outgoing).toJson(QJsonDocument::Compact)||
           !r->frozen->current(db,r->proofs.videoProofs)||!selectedPlanCustody(r))return false;
        r->send=handoff?Send::Sent:Send::Claimed;
        return true;
    }catch(...){return false;}
}
void Studio::sendSelectedPlan(const QString&cycle,const QString&reviewKey){
    const auto r=selectedPlanRun;
    if(!r||r->retired||cycle.isEmpty()||cycle!=r->cycle)return;
    try{
        using Send=SP::Run::Send;
        if(reviewKey.isEmpty()||reviewKey!=r->reviewKey||r->phase!="disclose"||r->transmit||
           !r->frozen||r->send!=Send::None||!selectedPlanCustody(r))return endSelectedPlan(r,"发送授权已失效");
        r->reviewKey.clear();r->transmit=true;
        const auto live=[this,weak=SP::Weak(r)](const QString&dest,const QString&hash){
            const auto rr=weak.lock();
            return rr&&rr->transmit&&rr->destination==dest&&rr->reviewSHA==hash&&selectedPlanCustody(rr);
        };
        const auto data=r->frozen->takeOrdinaryProjection(db,r->proofs.videoProofs,r->notes,r->reviewSHA,r->destination,live);
        if(data.isEmpty()||data!=r->outgoing||!selectedPlanCustody(r))return endSelectedPlan(r,"发送内容已变化");
        const auto&c=r->chosen;const auto editor=connectionConfig(c.id);
        if(!SP::validBearer(editor,c)||!SP::permitted(data,connectionConfig(r->batch.visionConnection),editor)||
           SP::pin(editor)!=r->privateBinding)return endSelectedPlan(r,"编辑连接已变化");
        const auto json=QString::fromUtf8(QJsonDocument(data).toJson(QJsonDocument::Compact));
        if(r->view.value("reviewJson")!=json||r->view.value("model")!=c.model||r->view.value("endpoint")!=c.url)
            return endSelectedPlan(r,"发送内容待核对");
        const QJsonObject connection{{"ordinaryPlanner",true},{"kind","api"},{"endpoint",c.url},
            {"model",c.model},{"apiKey",editor.value("apiKey")}};
        const QJsonObject request{{"op","ordinarySelectedPicturePlan"},{"connection",connection},{"reviewJson",json}};
        r->requestSeal=SP::pin(request);r->send=Send::Ready;
        r->phase="sending";r->view=SP::startView(r);emit selectedPlanChanged();
        if(!selectedPlanCustody(r)||r->send!=Send::Ready)return endSelectedPlan(r,"编辑授权已变化");
        launchWorker(r->batch.authority.job,request,[this,r](QJsonObject result,QString error){
            if(!r||r!=selectedPlanRun||r->retired)return;
            try{
                // Only the host can emit this prehandoff failure. It has
                // no usage or candidate and takes the same terminal path.
                if(r->send==SP::Run::Send::Claimed&&result.isEmpty()&&error==SelectedPlanUsage::approvalWriteFailed)
                    return endSelectedPlan(r,error);
                if(r->phase!="sending"||r->send!=SP::Run::Send::Sent||!r->transmit||!selectedPlanCustody(r)||
                   !SP::validUsage(result.value("usage").toObject(),r->chosen.model))
                    return endSelectedPlan(r,"编排请求未完成");
                r->send=SP::Run::Send::Consumed;r->requestSeal.clear();
                // A rejected but counted response is still a real request.
                // Never promote a usage-only record to a candidate.
                const auto usage=result.value("usage").toObject();
                const auto account = SelectedPlanUsage::Attempt::from(r->job);
                if(!error.isEmpty()){
                    const QJsonObject refusal{{"error","编排结果无效"},{"usage",QJsonObject{
                        {"provider","api"},{"model",r->chosen.model},{"remoteRequests",1}}}};
                    if(result==refusal){
                        account.record(db, SelectedPlanUsage::Step::Refusal, usage);
                        emit usageChanged();
                        // An intervening Stop still wins. No generic failJob,
                        // no implicit new conversation turn or redispatch.
                        if(selectedPlanCustody(r))
                            return endSelectedPlan(r,"编排结果无效",true,SelectedPlanExit::CountedRefusal);
                    }
                    return endSelectedPlan(r,"编排结果无效");
                }
                account.record(db, SelectedPlanUsage::Step::Response, usage);
                emit usageChanged();
                if(!selectedPlanCustody(r))return endSelectedPlan(r,"编辑授权已变化");
                presentSelectedCandidate(r,result.value("rawCandidate").toString().toUtf8());
            }catch(...){endSelectedPlan(r,"编排方案待核对");}
        },{},{},{},{},r);
    }catch(...){endSelectedPlan(r,"发送授权待核对");}
}
void Studio::presentSelectedCandidate(const SP::Ptr&r,const QByteArray&raw){
    if(raw.isEmpty()||raw.size()>65536||!r->frozen||!selectedPlanCustody(r))
        return endSelectedPlan(r,"编排数据不完整");
    const auto&proof=r->proofs.videoProofs;
    const auto checked=r->frozen->ordinaryCandidateReview(db,raw,proof);
    const auto&b=r->batch;
    const bool wavOnly=SP::M::wavOnly(b.authority);
    const auto risk=SP::captionRisk(checked.value("subtitleRisk").toString());
    const auto sound=checked.value("sourceAudioAssets").toArray();
    if(checked.isEmpty()||checked.value("audioAsset")!=b.audioId||!checked.value("sourceAudioAssets").isArray()||
       (sound.isEmpty()?checked.value("sourceAudio")!="no_additional_track":checked.value("sourceAudio")!="additional_track_present")||
       (wavOnly?(checked.contains("subtitleAsset")||checked.contains("subtitleRisk")):
           (risk.isEmpty()||checked.value("subtitleAsset")!=b.subtitleId)))return endSelectedPlan(r,"方案未通过证据核对");
    const auto mode=!sound.isEmpty()?
        QStringLiteral("selected_wav_zero_video_gain"):QStringLiteral("selected_wav_no_extra_track");
    const auto choice=r->frozen->ordinaryNativeReviewBasis(db,raw,proof,b.audioId,mode,
        wavOnly?QStringLiteral("absent"):QStringLiteral("editable_disabled"));
    if(!SP::reviewTracksCurrent(b,choice)||choice.value("sourceAudioAssets")!=sound||
       choice.value("candidateHash")!=checked.value("candidateHash")||
       (!wavOnly&&choice.value("subtitleRisk")!=checked.value("subtitleRisk")))return endSelectedPlan(r,"音轨或字幕待核对");
    const auto live=[this,r]{return selectedPlanCustody(r);};
    const auto staged=SP::N::previewOrdinary(db,*r->frozen,raw,proof,*r->held,r->consent,choice,live);
    if(!staged||!live())return endSelectedPlan(r,"本机草稿核对未通过");
    const auto doc=db.get("documents",r->batch.project);
    const auto assets=doc.value("assets").toArray();
    const auto clips=staged.shadow.value("clips").toArray();
    const auto picture=checked.value("picture").toArray();
    if(picture.size()<2||clips.size()<=picture.size()||
       (wavOnly&&(clips.size()!=picture.size()+1||!staged.sourceAssociations.isEmpty())))
        return endSelectedPlan(r,"音轨或字幕待核对");
    const auto audio=clips.at(picture.size()).toObject();
    if(audio.value("track")!="voice"||audio.value("assetId")!=b.audioId||audio.value("volume")!=1||
       audio.value("inMs")!=0||audio.value("startMs")!=0||audio.value("disabled").toBool()||
       audio.value("durationMs")!=b.authority.audio.durationMs)return endSelectedPlan(r,"音轨或字幕待核对");
    QJsonArray segments;
    QSet<QString> muted;
    for(auto p:picture){
        const auto segment=p.toObject();const auto id=segment.value("assetId").toString();
        const auto index=indexOfId(assets,id);
        if(index<0||segments.size()>=clips.size())return endSelectedPlan(r,"画面来源待核对");
        const auto asset=assets.at(index).toObject();
        const bool zero=sound.contains(id);
        if(zero)muted.insert(id);
        const auto actual=clips.at(segments.size()).toObject();
        if(actual.value("volume")!=(zero?0:1)||actual.value("audioDetached").toBool()||
           (wavOnly&&asset.value("hasAudio")!=zero))return endSelectedPlan(r,"音轨或字幕待核对");
        if(actual.value("track")!="video"||actual.value("assetId")!=id||
           actual.value("startMs")!=segment.value("startMs")||actual.value("inMs")!=segment.value("inMs")||
           actual.value("durationMs")!=segment.value("durationMs"))return endSelectedPlan(r,"画面顺序待核对");
        const auto name=SP::M::ordinaryDisplayName(asset,index);
        if(name.isEmpty())return endSelectedPlan(r,"画面名称待核对");
        // Keep the full bound label for exact matching. The title is the
        // original name, not a label split on punctuation or digits.
        segments.append(QJsonObject{{"name",name},{"assetName",asset.value("name")},{"assetNumber",qint64(index)+1},
            {"sourceMuted",zero},{"startMs",segment.value("startMs")},
            {"inMs",segment.value("inMs")},{"durationMs",segment.value("durationMs")}});
    }
    r->shadowSeal=SP::shadow(staged.shadow);
    if(muted.size()!=sound.size()||r->shadowSeal.isEmpty())return endSelectedPlan(r,"编排方案待核对");
    const auto advisory=r->frozen->ordinaryCaptionAdvisory(picture,staged.shadow,staged.sourceAssociations);
    if(!live()||(wavOnly&&(advisory.selectedSrt||advisory.authoredOverlap)))return endSelectedPlan(r,"编排方案待核对");
    r->decision=choice;r->raw=raw;r->candidateKey=newId();r->phase="candidate";
    r->view=SP::startView(r);r->view["candidateKey"]=r->candidateKey;r->view["segments"]=segments;
    r->view["sourceAudioMode"]=mode;r->view["mutedSourceCount"]=qint64(muted.size());
    if(!wavOnly)r->view["captionRisk"]=advisory.selectedSrt?
        (advisory.authoredOverlap?QStringLiteral("SRT时段重叠，启用或重复"):QStringLiteral("启用SRT可能重复")):
        (advisory.authoredOverlap?QStringLiteral("SRT时段重叠待核对"):risk);
    if(!wavOnly){
        QJsonArray checks;
        if(advisory.selectedSrt&&advisory.sampleCue>0)
            checks.append(QJsonObject{{"type","sample"},{"cue",qint64(advisory.sampleCue)},
                                      {"atMs",advisory.sampleAtMs}});
        const auto&diff=advisory.textDifference;
        if(diff.cue>0)
            checks.append(QJsonObject{{"type","difference"},{"cue",qint64(diff.cue)},{"atMs",diff.startMs},
                                      {"estimateMs",diff.estimateMs},{"uncertain",diff.uncertain}});
        r->view["captionChecks"]=checks;
    }
    using SourceHint=SP::M::Frozen::LocalCaptionAdvisory::Source;
    r->view["sourceCaptionHint"]=advisory.source==SourceHint::PossibleSpeech?QStringLiteral("原片字幕与原声疑似同句"):
        advisory.source==SourceHint::AudioTextReview?QStringLiteral("原片字幕与转录待核对"):QString{};
    r->nativeReview={};
    r->nativeReview.candidate=r->candidateKey;
    r->nativeReview.generation=newId();
    r->nativeReview.displayHash=SP::C::hash(r->view);
    r->nativeReview.binding=SP::reviewBinding(*r);
    r->nativeReview.age.start();
    if(!selectedPlanCustody(r))return endSelectedPlan(r,"应用授权已变化");
    Diagnostics::record("edit.selected_plan",{{"stage","candidate"},{"status","ready"},{"jobId",Diagnostics::id(b.authority.job)},
        {"fileCount",qint64(b.files.size())},{"segmentCount",qint64(segments.size())},{"mutedSourceCount",qint64(muted.size())}});
    emit selectedPlanChanged();
}

bool Studio::setSelectedPlanTrackReview(const QString&cycle,const QString&candidateKey,
                                      const QString&reviewGeneration,const QString&role,bool approved){
    if(QThread::currentThread()!=thread())return false;
    const auto r=selectedPlanRun;
    if(!r||r->retired||shuttingDown||cycle.isEmpty()||cycle!=r->cycle||r->phase!="candidate"||r->reviewChanging)return false;
    const auto reject=[&](const QString&reason){
        SP::reviewEvent(*r,"rejected",reason);
        return false;
    };
    auto&n=r->nativeReview;
    if(candidateKey.isEmpty()||candidateKey!=n.candidate||reviewGeneration.isEmpty()||
       reviewGeneration!=n.generation)return reject("stale_review_generation");
    const bool audio=role=="audio";
    if(!audio&&(role!="subtitle"||SP::M::wavOnly(r->batch.authority)))return reject("track_not_available");
    const QScopedValueRollback guard(r->reviewChanging,true);
    try{
        if(!selectedPlanCustody(r)||r!=selectedPlanRun||r->retired||!SP::nativeCandidateCurrent(*r)){
            endSelectedPlan(r,SP::reviewExpired(*r)?QStringLiteral("核对已过期，请重开"):QStringLiteral("应用授权已变化"));
            return false;
        }
        auto&checked=audio?n.audio:n.subtitle;
        if(checked==approved)return reject("unchanged_consent");
        const auto next=newId();
        checked=approved;n.generation=next;
        emit selectedPlanChanged();
        // The UI can close or invalidate the run while handling this signal.
        // Never let a nested call reuse either generation.
        if(r!=selectedPlanRun||r->retired||r->phase!="candidate"||n.generation!=next)return false;
        SP::reviewEvent(*r,approved?"approved":"withdrawn",{},audio?QStringLiteral("audio"):QStringLiteral("subtitle"));
        return true;
    }catch(...){
        endSelectedPlan(r,"应用授权已变化");
        return false;
    }
}


bool Studio::selectedPlanCommitted(const QJsonObject&job)const{
    const auto r=selectedPlanRun;
    if(!r||!r->apply||!r->verified||!r->finishing||r->receipt.isEmpty()||!selectedPlanCustody(r,true))return false;
    const auto&a=r->batch.authority;
    return job.value("id")==a.job&&job.value("messageId")==a.owner&&job.value("projectId")==a.project&&
        job.value(SP::marker)==1&&job.value("sourceUnderstandingMultiRoleNativeReceipt")==SP::C::hash(r->receipt)&&
        job.value("stage")=="multirole_native_committed"&&job.value("verifiedRevision")==a.revision+1;
}
void Studio::applySelectedPlan(const QString&cycle,const QString&,const QString&){
    if(QThread::currentThread()!=thread())return;
    const auto r=selectedPlanRun;
    if(r&&!r->retired&&!cycle.isEmpty()&&r->cycle==cycle)
        SP::reviewEvent(*r,"rejected","review_generation_required");
}
bool Studio::applyReviewedSelectedPlan(const QString&cycle,const QString&candidateKey,const QString&audioId,
                                     const QString&reviewGeneration){
    if(QThread::currentThread()!=thread())return false;
    const auto r=selectedPlanRun;
    if(!r||r->retired||shuttingDown||cycle.isEmpty()||r->cycle!=cycle||r->phase!="candidate"||r->reviewChanging)return false;
    const auto reject=[&](const QString&reason){
        SP::reviewEvent(*r,"rejected",reason);
        return false;
    };
    const auto fail=[&](const QString&why,bool stop=true){
        endSelectedPlan(r,why,stop);
        return false;
    };
    const QScopedValueRollback guard(r->reviewChanging,true);
    try{
        const auto&a=r->batch.authority;
        auto&n=r->nativeReview;
        if(candidateKey.isEmpty()||candidateKey!=n.candidate||reviewGeneration.isEmpty()||reviewGeneration!=n.generation||
           audioId!=r->batch.audioId)return reject("stale_review_generation");
        if(!r->frozen||!selectedPlanCustody(r)||r!=selectedPlanRun||r->retired||!SP::nativeCandidateCurrent(*r))
            return fail(SP::reviewExpired(*r)?QStringLiteral("核对已过期，请重开"):QStringLiteral("应用授权已变化"));
        if(!n.audio||(!SP::M::wavOnly(a)&&!n.subtitle))return reject("track_approval_missing");
        if(r->view.value("candidateKey")!=candidateKey||
           r->view.value("sourceAudioMode")!=r->decision.value("audioMode")||
           r->view.value("mutedSourceCount").toInteger(-1)!=r->decision.value("sourceAudioAssets").toArray().size())
            return fail("应用授权已变化");
        // Consume before any signal or callback. No view contains a usable
        // generation after this point; native callbacks recheck the seal.
        n.consumedSeal=SP::approvedReviewSeal(*r);
        if(n.consumedSeal.isEmpty())return fail("应用授权已变化");
#ifdef Q_OS_MACOS
        const ManualSavedOutputMutationGuard snapshotBoundary(this, this->current.value("id") == a.project);
#endif
        r->candidateKey.clear();r->apply=true;r->phase="applying";r->view=SP::startView(r);
        SP::reviewEvent(*r,"consumed");
        emit selectedPlanChanged();
        const auto consent=[this,weak=SP::Weak(r)](const QJsonObject&choice){
            const auto rr=weak.lock();
            return rr&&rr->apply&&rr->decision==choice&&selectedPlanCustody(rr);
        };
        if(!selectedPlanCustody(r)||!r->frozen->bindOrdinaryNativeReview(db,r->raw,r->proofs.videoProofs,r->decision,consent))
            return fail("本地选择已变化");
        const auto saved=SP::N::commit(db,*r->frozen,r->raw,r->proofs.videoProofs,*r->held,r->consent,
            [this,r]{return r->apply&&selectedPlanCustody(r,true);});
        if(saved.status==SP::N::Status::Rejected)return fail("方案不能安全写入");
        r->receipt=saved.receipt;r->verified=saved.status==SP::N::Status::Committed;
        refreshProject(a.project,true,saved.document);
        if(selectedPlanRun!=r||r->retired)return false;
        if(!r->verified||!selectedPlanCustody(r,true))return fail("草稿已保存，待核对");
        auto done=db.get("jobs",a.job);
        done["reply"]=SP::M::wavOnly(a)?QStringLiteral("草稿已保存，未加外挂字幕。"):QStringLiteral("草稿已保存，字幕暂未启用。");
        r->finishing=true;finishVerifiedSelectedPlan(done);r->finishing=false;
        if(r!=selectedPlanRun||r->retired)return false;
        const auto completed=db.get("jobs",a.job),doc=db.get("documents",a.project);
        if(completed.value("status")!="completed"||completed.value("outcomeVerified")!=true||
           completed.value("sourceUnderstandingMultiRoleNativeReceipt")!=SP::C::hash(r->receipt)||
           db.get(SP::N::receiptSpace,a.job)!=r->receipt||doc!=saved.document||scope()!=a.project||
           current.value("revision")!=a.revision+1||current.value("clips")!=doc.value("clips")||
           !db.hasSingleActiveAIRoundEdit(a.project,a.job)||!db.applied(SP::N::appliedKey(a.job))||draft()!=r->goal)
            return fail("草稿已保存，待核对",false);
        // The original composer is acknowledged only after the native
        // completion proof. A newly typed buffer is never cleared or sent.
        db.transaction([&]{
            require(scope()==a.project&&draft()==r->goal&&db.get("documents",a.project)==saved.document,
                "输入已变化");
            db.erase("draftText",a.project);
        });
        pendingDrafts.remove(a.project);
        // Only a completed native readback and acknowledged composer reach here.
        // Keep no owner, media, request, credential, review or permission. A
        // reentrant workspace change while committing cannot resurrect a note.
        if (r==selectedPlanRun && !r->retired && !shuttingDown && !changingHistorySession &&
            r->historySession && *r->historySession==selectedHistorySession && scope()==a.project &&
            current.value("revision")==a.revision+1 && !r->beforeTime.isEmpty()) {
            selectedHistoryClock=SelectedPlanHistory::ReplayClock{
                completed.value("sourceUnderstandingMultiRoleNativeReceipt").toString(),
                r->beforeTime,doc.value("updatedAt").toString()};
        }
        r->retired=true;r->phase="applied";r->view=SP::terminalView(r,"applied");
        Diagnostics::record("edit.selected_plan",{{"stage","applied"},{"status","verified"},{"jobId",Diagnostics::id(a.job)},
            {"fileCount",qint64(r->batch.files.size())},{"clipCount",qint64(doc.value("clips").toArray().size())}});
        SP::resetSensitive(r);emit selectedPlanChanged();
        if(selectedPlanRun==r)selectedPlanRun.reset();
        return true;
    }catch(...){
        r->finishing=false;
        return fail(r->receipt.isEmpty()?QStringLiteral("编排结果待核对"):QStringLiteral("草稿已保存，待核对"));
    }
}
void Studio::retireSelectedPlanJob(const QString&id){
    const auto r=selectedPlanRun;
    if(!r||r->retired||r->batch.authority.job!=id)return;
    endSelectedPlan(r,r->receipt.isEmpty()?QStringLiteral("本次编排已停止"):QStringLiteral("草稿已保存，待核对"),false);
}
