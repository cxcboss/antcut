#include "studio.h"
#include "priorreference.h"
#include "typedintent.h"
#include "typedproposalproof.h"
#include "common.h"
#include "core/analysisinput.h"
#include "core/sourceanalysis.h"
#include "core/edits.h"
#include "media/mediaengine.h"
#include <QFutureWatcher>
#include <QtConcurrentRun>
#include <QTimer>

namespace {
const QString previewSpace=QStringLiteral("typedProposalPreviews");
const QString receiptSpace=QStringLiteral("typedProposalReceipts");
QString receiptKey(const QString&id){return QStringLiteral("typed-proposal/")+id;}
bool pendingState(const QJsonObject&r){return r["state"]=="pending"||r["state"]=="verifying"||r["state"]=="stale";}
bool sameBase(const QJsonObject&r,const QJsonObject&doc){
    return !doc.isEmpty()&&r["projectId"]==doc["id"]&&r["baseRevision"]==doc["revision"]&&
        r["baseHash"].toString().size()==64&&r["baseHash"]==TypedIntent::fingerprint(doc);
}
bool sourcesCurrent(const QJsonObject&desc){
    for(auto it=desc.begin();it!=desc.end();++it){
        const auto row=it.value().toObject();
        if(row["signature"].toString().isEmpty()||analysisFileSignature(row["path"].toString())!=row["signature"].toString())return false;
    }
    return true;
}
QJsonObject publicRow(const QJsonObject&r,QString state){
    return {{"id",r["id"]},{"projectId",r["projectId"]},{"jobId",r["jobId"]},{"state",state},
        {"changeCount",r["changes"].toArray().size()},{"changes",r["changes"]},{"durationBeforeMs",r["durationBeforeMs"]},
        {"durationAfterMs",r["durationAfterMs"]},{"createdAt",r["createdAt"]},{"error",r["error"]}};
}
QJsonObject previewBasis(const QJsonObject&r,const QJsonObject&actual){
    return {{"document",actual},{"prompt",r["prompt"]},{"binding",r["binding"]},
        {"selected",r["selected"]},{"playheadMs",r["playheadMs"]},{"priorTarget",r["priorTarget"]}};
}
void compactRecord(QJsonObject&r){
    for(auto key:{"draft","candidate","evidence","sourceDescriptors","sourceProof","selected","priorTarget","nonce","requiresTypedPriorProof","typedPriorProof"})r.remove(key);
}
}

void Studio::cancelPendingProposalProof(const QString&key){
    if(const auto token=pendingProposalProofs.take(key))token->cancelled.store(true,std::memory_order_relaxed);
}
void Studio::cancelAllPendingProposalProofs(){
    for(const auto&token:std::as_const(pendingProposalProofs))if(token)token->cancelled.store(true,std::memory_order_relaxed);
    pendingProposalProofs.clear();
}
QVariantList Studio::pendingProposals()const{
    QVariantList result;
    const auto pid=current["id"].toString();if(pid.isEmpty())return result;
    const auto actual=db.get("documents",pid);
    for(auto v:db.list(previewSpace)){
        const auto r=v.toObject();if(r["projectId"]!=pid||!pendingState(r))continue;
        auto state=r["state"].toString();
        if(state=="verifying"&&!pendingProposalApplies.contains(r["id"].toString()))state="pending";
        if(state!="stale"&&(!sameBase(r,actual)||!PriorReference::recordCurrent(db,r,actual)))state="stale";
        result.append(publicRow(r,state).toVariantMap());
    }
    return result;
}
QVariantMap Studio::pendingProposal(const QString&id)const{
    const auto r=db.get(previewSpace,id);
    if(r.isEmpty()||!pendingState(r)||r["projectId"]!=current["id"])return {};
    auto state=r["state"].toString();
    if(state=="verifying"&&!pendingProposalApplies.contains(id))state="pending";
    const auto actual=db.get("documents",r["projectId"].toString());
    if(state!="stale"&&(!sameBase(r,actual)||!PriorReference::recordCurrent(db,r,actual)))state="stale";
    return publicRow(r,state).toVariantMap();
}
bool Studio::offerTypedProposalPreview(QJsonObject job,const QJsonObject&basis,const QJsonObject&candidate,const QJsonArray&evidence){
    if(!TypedIntent::structuredEnabled()||job["stage"]!="plan"||!job["commands"].toArray().isEmpty()||!PriorReference::basisCurrent(db,basis))return false;
    const auto pid=job["projectId"].toString(),jid=job["id"].toString();
    int pending=0;for(auto v:db.list(previewSpace))if(v.toObject()["projectId"]==pid&&pendingState(v.toObject()))++pending;
    if(pending>=5)return false;
    const auto draft=TypedIntent::prepareProposalPreview(basis,candidate,evidence);
    if(!draft["ok"].toBool())return false;
    const auto actual=db.get("documents",pid);
    if(basis["snapshotHash"]!=TypedIntent::fingerprint(actual))return false;
    const auto id=newId();
    QJsonObject record{{"id",id},{"jobId",jid},{"projectId",pid},{"baseRevision",actual["revision"]},
        {"baseHash",basis["snapshotHash"]},{"binding",basis["binding"]},{"prompt",basis["prompt"]},
        {"selected",basis["selected"]},{"playheadMs",basis["playheadMs"]},{"priorTarget",basis["priorTarget"]},
        {"candidate",candidate},{"evidence",evidence},{"candidateDigest",draft["candidateDigest"]},
        {"previewHash",draft["previewHash"]},{"planHash",draft["planHash"]},{"sourceDescriptors",draft["sourceDescriptors"]},
        {"draft",draft["document"]},{"changes",draft["changes"]},{"durationBeforeMs",draft["durationBeforeMs"]},
        {"durationAfterMs",draft["durationAfterMs"]},{"createdAt",nowISO()},{"state","preparing"}};
    if(basis.value("requiresTypedPriorProof").toBool()){
        record["requiresTypedPriorProof"]=true;record["typedPriorProof"]=basis.value("typedPriorProof");
    }
    job["stage"]="proposal_preview";job["phase"]="准备待确认草稿";job["progress"]=.7;
    job["typedProposalOnly"]=true;job["typedPendingProposalId"]=id;updateJob(job);
    auto watcher=new QFutureWatcher<QJsonObject>(this);
    const auto epoch=epochs[jid];const auto proofKey=QString("prepare/")+jid;
    cancelPendingProposalProof(proofKey);
    const auto monitor=std::make_shared<ProposalSourceProof::Monitor>();pendingProposalProofs.insert(proofKey,monitor);
    connect(watcher,&QFutureWatcherBase::finished,this,[this,watcher,jid,pid,epoch,record,basis,proofKey,monitor]() mutable {
        const auto hashed=watcher->result();watcher->deleteLater();
        if(pendingProposalProofs.value(proofKey)==monitor)pendingProposalProofs.remove(proofKey);
        bool committed=false;
        try{
        auto j=db.get("jobs",jid);
        if(shuttingDown||epochs[jid]!=epoch||j["status"]!="running"||j["stage"]!="proposal_preview")return;
        const auto actual=db.get("documents",pid);
        if(!hashed["ok"].toBool()||!sameBase(record,actual)||!sourcesCurrent(record["sourceDescriptors"].toObject())||
            !PriorReference::recordCurrent(db,record,actual)){
            failJob(jid,"素材或草稿已变，重新发起剪辑");return;
        }
        record["sourceProof"]=hashed["proof"];record["state"]="pending";
        auto compact=basis;compact.remove("document");compact.remove("selected");compact.remove("priorTarget");
        compact["state"]="proposal_pending";
        j["status"]="awaiting_confirmation";j["stage"]="proposal_preview";j["phase"]="待确认";j["progress"]=1.;
        j["reply"]=QStringLiteral("待确认方案，原草稿未修改。");j["updatedAt"]=nowISO();
        db.transaction([&]{
            db.put(previewSpace,record["id"].toString(),record);
            db.put("typedIntentBases",j["typedIntentKey"].toString(),compact);
            db.put("jobs",jid,j);db.put("jobHeads",jid,jobSummary(j));
        });
        committed=true;
        activeJobs.remove(jid);releaseSourceAnalysis(jid);
        setMessageStatus(j["scope"].toString(),j["messageId"].toString(),"done");
        say(j["scope"].toString(),j["reply"].toString(),j);
        emit jobsChanged();
        QTimer::singleShot(0,this,[this,pid]{safe([&]{pump();dispatchNext(pid);});});
        }catch(const std::exception&e){
            if(committed){failure(QString::fromUtf8(e.what()));emit jobsChanged();}
            else failJob(jid,QString::fromUtf8(e.what()));
        }
    });
    const auto descriptors=record["sourceDescriptors"].toObject();
    watcher->setFuture(QtConcurrent::run([descriptors,monitor]{return ProposalSourceProof::hash(descriptors,monitor);}));
    return true;
}
void Studio::rejectPendingProposal(const QString&id,const QString&reason){
    auto r=db.get(previewSpace,id);if(!pendingState(r))return;
    pendingProposalApplies.remove(id);cancelPendingProposalProof("apply/"+id);
    r["state"]="stale";r["error"]=reason;compactRecord(r);
    auto j=db.get("jobs",r["jobId"].toString());
    j["status"]="failed";j["phase"]="方案失效";j["error"]=reason;j["outcomeNotVerified"]=true;j["updatedAt"]=nowISO();
    db.transaction([&]{
        db.put(previewSpace,id,r);db.put("jobs",j["id"].toString(),j);db.put("jobHeads",j["id"].toString(),jobSummary(j));
    });
    emit jobsChanged();
}
void Studio::loadPendingProposalPreview(const QString&id,QObject*object){
    auto player=qobject_cast<MediaEngine*>(object);
    if(!player||player==media)return;
    try{
        require(TypedIntent::structuredEnabled(),"待确认预览尚未启用");
        const auto r=db.get(previewSpace,id);
        const auto pid=r["projectId"].toString();
        require(pendingState(r)&&r["state"]!="stale"&&current["id"]==pid,"请打开原草稿");
        const auto actual=db.get("documents",pid);
        require(sameBase(r,actual)&&sourcesCurrent(r["sourceDescriptors"].toObject())&&PriorReference::recordCurrent(db,r,actual),"草稿或素材已变");
        const auto draft=r["draft"].toObject();
        require(!draft.isEmpty()&&r["previewHash"]==TypedIntent::fingerprint(draft),"预览方案待核对");
        if(player->playing())player->playPause();
        player->setPreviewLimit(720);player->setTimeline(draft);
    }catch(const std::exception&e){
        player->closeSource();
        const auto r=db.get(previewSpace,id);
        if(r["projectId"]==current["id"]&&pendingState(r))rejectPendingProposal(id,QString::fromUtf8(e.what()));
        failure(QString::fromUtf8(e.what()));
    }
}
bool Studio::applyPendingProposal(const QString&id){
    bool accepted=false;
    safe([&]{
        require(TypedIntent::structuredEnabled(),"待确认方案尚未启用");
        auto r=db.get(previewSpace,id);
        require(!r.isEmpty()&&r["projectId"]==current["id"],"请打开原草稿");
        if(r["state"]=="applied"){
            require(db.applied(receiptKey(id))&&!db.get(receiptSpace,id).isEmpty(),"应用记录待核对");
            accepted=true;return;
        }
        require(pendingState(r)&&r["state"]!="stale","方案已失效");
        guardManual();
        if(pendingProposalApplies.contains(id)){accepted=true;return;}
        const auto pid=r["projectId"].toString();const auto actual=db.get("documents",pid);
        if(!sameBase(r,actual)||!sourcesCurrent(r["sourceDescriptors"].toObject())||!PriorReference::recordCurrent(db,r,actual)){
            rejectPendingProposal(id,"草稿或素材已变");return;
        }
        require(r["candidateDigest"]==TypedIntent::fingerprint(r["candidate"].toObject())&&
            r["previewHash"]==TypedIntent::fingerprint(r["draft"].toObject()),"方案待核对");
        const auto nonce=newId();r["state"]="verifying";r["nonce"]=nonce;r.remove("error");
        db.put(previewSpace,id,r);pendingProposalApplies.insert(id);emit jobsChanged();
        auto watcher=new QFutureWatcher<QJsonObject>(this);
        const auto proofKey=QString("apply/")+id;
        cancelPendingProposalProof(proofKey);
        const auto monitor=std::make_shared<ProposalSourceProof::Monitor>();pendingProposalProofs.insert(proofKey,monitor);
        connect(watcher,&QFutureWatcherBase::finished,this,[this,watcher,id,nonce,proofKey,monitor]{
            const auto result=watcher->result();watcher->deleteLater();
            if(pendingProposalProofs.value(proofKey)==monitor)pendingProposalProofs.remove(proofKey);
            if(!shuttingDown)finishPendingProposalApply(id,nonce,result);
        });
        const auto descriptors=r["sourceDescriptors"].toObject();
        watcher->setFuture(QtConcurrent::run([descriptors,monitor]{return ProposalSourceProof::hash(descriptors,monitor);}));
        accepted=true;
    });
    return accepted;
}
void Studio::finishPendingProposalApply(const QString&id,const QString&nonce,const QJsonObject&hashed){
    pendingProposalApplies.remove(id);
    auto record=db.get(previewSpace,id);
    if(record["state"]!="verifying"||record["nonce"]!=nonce)return;
    const auto pid=record["projectId"].toString();
    try{
        require(TypedIntent::structuredEnabled()&&current["id"]==pid&&!isLocked(pid),"原草稿当前不可应用");
        require(hashed["ok"].toBool()&&hashed["proof"]==record["sourceProof"],"原片内容已变");
#ifdef Q_OS_MACOS
        const ManualSavedOutputMutationGuard snapshotBoundary(this, this->current.value("id") == pid);
#endif
        QJsonObject result,j;
        db.transaction([&]{
            auto r=db.get(previewSpace,id);
            const auto actual=db.get("documents",pid);
            require(r["state"]=="verifying"&&r["nonce"]==nonce&&!db.applied(receiptKey(id))&&sameBase(r,actual)&&
                sourcesCurrent(r["sourceDescriptors"].toObject())&&
                PriorReference::recordCurrent(db,r,actual),"草稿已变，方案失效");
            const auto candidate=r["candidate"].toObject();
            require(r["candidateDigest"]==TypedIntent::fingerprint(candidate),"候选已变");
            const auto checked=TypedIntent::prepareProposalPreview(previewBasis(r,actual),candidate,r["evidence"].toArray());
            require(checked["ok"].toBool()&&checked["planHash"]==r["planHash"]&&checked["previewHash"]==r["previewHash"]&&
                checked["candidateDigest"]==r["candidateDigest"]&&checked["sourceDescriptors"]==r["sourceDescriptors"],
                "候选核验未通过");
            result=checked["document"].toObject();result["revision"]=actual["revision"].toInteger()+1;result["updatedAt"]=nowISO();
            const auto patch=Edit::diff(actual,result);require(!patch.isEmpty(),"没有实际修改");
            j=db.get("jobs",r["jobId"].toString());
            require(j["status"]=="awaiting_confirmation"&&j["typedPendingProposalId"]==id,"任务状态已变");
            db.saveDocument(result);db.record(pid,"AI",QStringLiteral("应用待确认剪辑方案"),id,patch);db.markApplied(receiptKey(id));
            QJsonObject receipt{{"id",id},{"projectId",pid},{"jobId",j["id"]},{"turnId",j["messageId"]},{"candidateDigest",r["candidateDigest"]},
                {"beforeRevision",actual["revision"]},{"afterRevision",result["revision"]},{"beforeHash",r["baseHash"]},
                {"afterHash",TypedIntent::fingerprint(result)},{"reviewedPreviewHash",r["previewHash"]},{"sourceProof",r["sourceProof"]}};
            const auto anchor=TypedIntent::appliedProposalReference(j,r,receipt,result);
            if(!anchor.isEmpty())receipt["referenceAnchor"]=anchor;
            db.put(receiptSpace,id,receipt);
            r["state"]="applied";r["appliedAt"]=nowISO();compactRecord(r);db.put(previewSpace,id,r);
            j["status"]="completed";j["phase"]="已应用";j["stage"]="proposal_applied";j["typedProposalApplied"]=true;
            j["savedTimelineEdit"]=true;j["reply"]=QStringLiteral("方案已应用，可撤销。");j["updatedAt"]=nowISO();
            db.put("jobs",j["id"].toString(),j);db.put("jobHeads",j["id"].toString(),jobSummary(j));
        });
        persisted=true;refreshProject(pid,true,result);say(pid,j["reply"].toString(),j);emit jobsChanged();
    }catch(const std::exception&e){
        rejectPendingProposal(id,QString::fromUtf8(e.what()));
    }
}
bool Studio::discardPendingProposal(const QString&id){
    bool discarded=false;
    safe([&]{
        auto r=db.get(previewSpace,id);
        require(!r.isEmpty()&&r["projectId"]==current["id"],"请打开原草稿");
        if(r["state"]=="discarded"){discarded=true;return;}
        require(pendingState(r),"方案不可取消");
        pendingProposalApplies.remove(id);cancelPendingProposalProof("apply/"+id);
        r["state"]="discarded";compactRecord(r);
        auto j=db.get("jobs",r["jobId"].toString());j["status"]="cancelled";j["phase"]="已取消";j["updatedAt"]=nowISO();
        db.transaction([&]{db.put(previewSpace,id,r);db.put("jobs",j["id"].toString(),j);db.put("jobHeads",j["id"].toString(),jobSummary(j));});
        emit jobsChanged();discarded=true;
    });
    return discarded;
}
