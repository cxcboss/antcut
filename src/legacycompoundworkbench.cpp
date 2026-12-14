#include "studio.h"
#include "legacycompoundcommit.h"
#include "ownerauthorityexclusive.h"
#include "projectroute.h"
#include <QFutureWatcher>
#include <QtConcurrent>
#include <QTimer>

// One independently authorized deterministic local native round. No model
// dispatch; the background source lease is never serialized or recreated
// by cold recovery. All native delta + receipt commit atomically.
void Studio::beginLegacyCompound(QJsonObject job){
    using namespace LegacyCompoundCommit;
    const auto id=job.value("id").toString(),pid=job.value("projectId").toString(),turn=job.value("messageId").toString();
    const auto key=QStringLiteral("compound/")+id;
    const auto cert=job.value(grantKey).toObject();
    const auto owner=db.get("chat/"+pid,turn);
    const auto doc=db.get("documents",pid);
    const auto prompt=owner.value("text").toString();
    const auto monitor=pendingProposalProofs.value(key);
    const auto epoch=epochs.value(id);
    const auto fail=[this,id,key,pid](const QString&why){
        cancelPendingProposalProof(key);
        if(!activeJobs.contains(id))return;
        auto j=db.get("jobs",id);if(j.value("status")!="running")return;
        j.remove("outcomeVerified");j["outcomeNotVerified"]=true;j["outcomePartial"]=db.hasRoundEdits(pid,id);
        j["wantsExport"]=false;updateJob(j);if(activeJobs.contains(id))failJob(id,why);
    };
    const auto live=[this,id,pid,turn,key,cert,monitor,epoch](){
        if(shuttingDown||!monitor||monitor->cancelled.load()||
           pendingProposalProofs.value(key)!=monitor||!activeJobs.contains(id)||epochs.value(id)!=epoch||
           scope()!=pid||current.value("id")!=pid)return false;
        const auto j=db.get("jobs",id),owner=db.get("chat/"+pid,turn);
        if(!routeEnabled(db,j,owner,cert)||!OwnerAuthorityExclusive::only(OwnerAuthorityExclusive::Family::Compound,j,owner))return false;
        if(standardMarked(j,owner)?monitor->ownerAdmissionHash!=ScopeEvidence::snapshotHash(j.value(standardKey).toObject()):
            !monitor->ownerAdmissionHash.isEmpty())return false;
        if(LegacyCompound::occurrence(cert)&&(!OccurrenceOwner::certificateEnabled(cert)||
            j.value("authorityMode")!=OccurrenceOwner::mode(cert)||!ProjectRoute::jobValid(db,j)))return false;
        return j.value("status")=="running"&&j.value("projectId")==pid&&j.value("scope")==pid&&j.value("messageId")==turn&&
            j.value(grantKey)==cert&&owner.value(grantKey)==cert&&owner.value("role")=="user"&&
            owner.value("text")==j.value("prompt")&&
            (j.value("stage")=="compound_prepare"||j.value("stage")=="compound_native_committed");
    };
    if(!live()||!LegacyCompound::current(cert,doc,prompt,turn)||
       job.value("authorityMode")!=(standardMarked(job,owner)?QStringLiteral("standard_local_exact_compound"):
            LegacyCompound::occurrence(cert)?OccurrenceOwner::mode(cert):QStringLiteral("local_exact_compound"))||
       job.value("wantsExport").toBool()||
       db.hasRoundEdits(pid,id)){fail("片段已变化，请重新发起。");return;}
    if(job.value("compoundHashStarted").toBool())return;
    try{
        job["compoundHashStarted"]=true;job["phase"]="核对原片";job["progress"]=.25;updateJob(job);
        if(!live()){fail("片段已变化，请重新发起。");return;}
        const auto token=std::shared_ptr<std::atomic_bool>(monitor,&monitor->cancelled);
        sourceAudioCancels.insert(id,token);
        auto*watch=new QFutureWatcher<HeldSources>(this);
        connect(watch,&QFutureWatcher<HeldSources>::finished,this,[this,watch,live,fail,doc,cert,id,pid,key,monitor,token]{
            watch->deleteLater();
            if(!live()){if(activeJobs.contains(id))fail("片段已变化，请重新发起。");return;}
            try{
                auto held=watch->result();
                if(!held.current(doc,cert)||db.get("documents",pid)!=doc){fail("原片或草稿已变化。");return;}
                QJsonArray candidate;for(auto v:cert.value("steps").toArray())candidate.append(v.toObject().value("command"));
#ifdef Q_OS_MACOS
                const ManualSavedOutputMutationGuard snapshotBoundary(this, this->current.value("id") == pid);
#endif
                const auto outcome=commit(db,pid,id,cert,candidate,held,live);
                if(outcome.status==Status::Rejected){fail(LegacyCompound::occurrence(cert)?"指定片段修改未保存。":"多片段修改未保存。");return;}
                refreshProject(pid,true,outcome.document);
                if(!live())return; // an actual user cancellation/scope switch owns terminal
                if(outcome.status!=Status::Committed||!held.current(outcome.document,cert)||
                   db.get("documents",pid)!=outcome.document){fail("草稿已保存，原片待核对。");return;}
                auto done=db.get("jobs",id);done["reply"]="已保存指定片段修改。";
                done["localExactCompoundSteps"]=cert.value("steps").toArray().size();
                finishJob(done);
            }catch(const std::exception&){fail(LegacyCompound::occurrence(cert)?"指定片段修改待核对。":"多片段修改待核对。");}
        });
        watch->setFuture(QtConcurrent::run([doc,cert,prompt,turn,monitor]{
            return HeldSources::prepare(doc,cert,prompt,turn,monitor);
        }));
        auto*guard=new QTimer(this);guard->setInterval(120);
        connect(guard,&QTimer::timeout,this,[this,id,pid,key,cert,monitor,guard,live,fail]{
            if(pendingProposalProofs.value(key)!=monitor||!activeJobs.contains(id)){
                guard->stop();guard->deleteLater();return;
            }
            if(db.get("jobs",id).value("stage")=="compound_native_committed"){
                guard->stop();guard->deleteLater();return;
            }
            if(!live()||ScopeEvidence::snapshotHash(db.get("documents",pid))!=cert.value("snapshotHash")){
                guard->stop();guard->deleteLater();monitor->cancelled.store(true);fail("片段已变化，请重新发起。");
            }
        });guard->start();
    }catch(const std::exception&){fail("原片核对未完成。");}
}
