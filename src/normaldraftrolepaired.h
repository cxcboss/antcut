#pragma once
#include "normaldraftrolehandoff.h"

// Private native recognition continuation. Not a UI, dispatcher or durable
// resumption path. The live owner must adopt A's one-use result immediately
// in the same turn, then bind the separate actual recognition consent before
// dispatch. Persisted data are deny/identity mirrors, never a lease factory.
namespace NormalDraftRolePaired {
namespace H=NormalDraftRoleHandoff;
namespace P=SelectionIntentProposal;
namespace C=SourceUnderstandingCatalog;
namespace V=SourceRecognitionView;
inline const QString childSpace="normalDraftRoleHandoff/v1/child";
class Run final {
    QJsonObject lease_,claim_,attempt_,owner_,job_,child_,terminalState_,terminalSummary_,resolved_;
    quint64 epoch_=0,generation_=0;
    bool consumed_=false,revoked_=false;
    Run()=default;
    static QJsonObject ownerIdentity(QJsonObject o){o.remove("status");return o;}
    bool queueIdentity(Store&db,const V::Queue&q,const H::Current&live,bool physical)const{
        const auto pid=lease_.value("project").toString(),mid=child_.value("owner").toString();
        const auto snapshot=lease_.value("snapshot").toObject(),doc=db.get("documents",pid),stamps=V::frozenSources(db,pid,mid);
        const C::OwnerPermit permit{pid,mid,doc.value("revision").toInteger(-1),snapshot.value("consent").toObject(),
            [&]{return H::live(live,epoch_,generation_);}};
        if(q.key!=child_.value("queue")||q.manifest.value("owner")!=mid||q.owner.value("id")!=mid||
           q.owner.contains("sourceUnderstandingResume")||q.owner.value("analysisOnly")!=true||
           q.owner.value("sourceUnderstandingConsent")!=snapshot.value("consent")||
           q.owner.value("sourceUnderstandingQueue")!=q.key||q.owner.value("sourceRecognitionUiVersion")!=1||
           q.owner.value("connectionId")!=snapshot.value("route").toObject().value("connectionId")||
           q.owner.value("requestedModel")!=snapshot.value("route").toObject().value("selectedModel")||
           q.state.value("activeOwner")!=mid||q.state.value("runAllowed")!=true||
           C::hash(q.manifest)!=child_.value("manifestHash")||C::hash(ownerIdentity(q.owner))!=child_.value("childOwnerHash")||
           !C::ownerValid(db,permit)||!C::manifestCurrent(db,q.manifest,permit)||
           !V::stampsValid(doc,stamps)||C::hash(stamps)!=child_.value("stampsHash"))return false;
        if(physical){
            // This is reachable only after the independent authorized
            // native recognition consent; metadata stat only, no media read.
            const auto actual=V::physicalStamps(lease_.value("descriptors").toObject());
            if(actual.isEmpty()||actual!=stamps)return false;
            for(auto v:actual){const auto m=v.toObject();if(m.value("stamp").toString().isEmpty()||m.value("signature").toString().isEmpty())return false;}
        }
        if(child_.contains("job")&&(q.job.value("id")!=child_.value("job")||
            q.job.value("projectId")!=pid||q.job.value("scope")!=pid||q.job.value("messageId")!=mid||
            q.job.value("analysisOnly")!=true||q.job.value("sourceUnderstandingQueue")!=q.key||
            q.job.value("sourceRecognitionOwnerStale")==true||q.job.value("connectionId")!=q.owner.value("connectionId")||
            q.job.value("requestedModel")!=q.owner.value("requestedModel")))return false;
        return H::live(live,epoch_,generation_);
    }
    static QJsonObject completeSummary(const QJsonObject&state,const QJsonObject&descriptors){
        const auto items=state.value("items").toObject();if(items.isEmpty()||items.keys()!=descriptors.keys())return {};
        int complete=0,partial=0;
        for(auto v:items){const auto kind=v.toObject().value("state");
            if(kind=="complete")++complete;else if(kind=="partial")++partial;else return {};}
        return {{"complete",complete},{"partial",partial},{"unknown",0},{"unsupported",0},{"remaining",0},{"budgetStopped",false}};
    }
public:
    Run(const Run&)=delete;Run&operator=(const Run&)=delete;
    // Caller must supply the actual current process-local owner identity
    // and epoch; no reconstruction from Store or history is supported.
    bool current(Store&db,const H::Current&live)const{
        if(revoked_||!H::live(live,epoch_,generation_))return false;
        const auto pid=lease_.value("project").toString(),id=lease_.value("job").toString(),mid=lease_.value("owner").toString();
        const auto lineage=lease_.value("normalHandoff").toObject(),doc=db.get("documents",pid);
        if(doc.value("id")!=pid||!SourceUnderstandingPlan::emptyDraft(doc)||
           ScopeEvidence::snapshotHash(doc)!=lease_.value("documentHash")||
           db.get("jobs",id)!=job_||db.get("chat/"+pid,mid)!=owner_||
           db.get(H::space,id)!=lineage||db.get(P::space,"job/"+id)!=claim_||
           db.get(P::space,"owner/"+mid)!=claim_||db.get(P::space,"attempt/"+id)!=attempt_||
           !db.get(P::space,"terminal/"+id).isEmpty()||db.applied("dialogue-terminal/"+id)||
           db.hasRoundEdits(pid,id)||db.get("paused",pid).value("value").toBool()||
           !db.list("attachment/"+pid).isEmpty()||
           H::registryFingerprint(db.get("connections",job_.value("connectionId").toString()))!=lineage.value("registryHash").toString()||
           !ProjectRoute::messageValid(db,pid,owner_,true)||V::descriptors(doc)!=lease_.value("descriptors"))return false;
        if(db.get(childSpace,id)!=child_)return false;
        if(!child_.isEmpty()&&!queueIdentity(db,V::currentQueue(db,pid),live,false))return false;
        for(auto v:db.activeJobHeads()){
            const auto j=v.toObject();if(j.value("id")==id||(j.value("scope")!=pid&&j.value("projectId")!=pid))continue;
            if(child_.isEmpty()||!child_.contains("job")||j.value("id")!=child_.value("job")||j.value("messageId")!=child_.value("owner")||j.value("sourceUnderstandingQueue")!=child_.value("queue"))return false;
        }
        for(auto v:db.activeMessages(pid))if(child_.isEmpty()||v.toObject().value("id")!=child_.value("owner"))return false;
        return H::live(live,epoch_,generation_);
    }
    static std::unique_ptr<Run> adopt(Store&db,std::unique_ptr<H::LiveLease> token,const H::Current&live){
        if(!token)return {};
        auto lease=token->take();
        const auto lineage=lease.value("normalHandoff").toObject();
        const auto id=lease.value("job").toString(),
            mid=lease.value("owner").toString(),pid=lease.value("project").toString();
        if(!C::id(pid)||!C::id(mid)||!C::id(id)||lineage.isEmpty()||
           lineage.value("project")!=pid||lineage.value("owner")!=mid||lineage.value("job")!=id||
           lineage.value("version")!=1||lineage.value("state")!="await_recognition"||
           C::hash(lease.value("normalBasis").toObject())!=lineage.value("basisHash")||
           C::hash(lease.value("normalPolicy").toObject())!=lineage.value("policyHash")||
           C::hash(lease.value("snapshot").toObject())!=lineage.value("snapshotHash")||
           lease.value("documentHash")!=lineage.value("documentHash"))return {};
        auto out=std::unique_ptr<Run>(new Run);
        bool epochOk=false,generationOk=false;
        out->epoch_=lineage.value("epoch").toString().toULongLong(&epochOk);
        out->generation_=lineage.value("credentialGeneration").toString().toULongLong(&generationOk);
        if(!epochOk||!generationOk||!out->epoch_||!out->generation_)return {};
        out->lease_=std::move(lease);
        out->job_=db.get("jobs",id);out->owner_=db.get("chat/"+pid,mid);
        out->claim_=db.get(P::space,"job/"+id);out->attempt_=db.get(P::space,"attempt/"+id);
        auto identity=out->owner_;identity.remove("status");
        if(out->job_!=out->lease_.value("committedJob")||out->owner_!=out->lease_.value("committedOwner")||identity!=out->lease_.value("ownerIdentity")||out->owner_.value("status")!="done"||
           out->job_.value("status")!="awaiting_input"||out->job_.value("stage")!=H::stage||
           out->job_.value("authorityMode")!=H::mode||out->job_.value("requiresTimelineEdit")!=true||
           out->job_.value("wantsExport")!=false||out->job_.value("sourceComposeContinuationVersion")!=1||
           out->job_.value(H::lineageKey)!=lineage||out->owner_.value(H::lineageKey)!=lineage||
           out->job_.value(H::A::marker)!=out->lease_.value("normalBasis")||out->owner_.value(H::A::marker)!=out->lease_.value("normalBasis")||
           C::hash(out->claim_)!=lineage.value("claimHash")||C::hash(out->attempt_)!=lineage.value("attemptHash")||
           out->job_.value(P::claimKey)!=out->claim_||out->owner_.value(P::claimKey)!=out->claim_||
           !out->current(db,live))return {};
        return out;
    }
    // Private fields never go to QML/history. Success requires A's live token;
    // a caller possessing only the serialized basis, claim or child cannot enter.
    const QJsonObject& envelope()const{return lease_;}
    const QJsonObject& childBinding()const{return child_;}
    bool matches(Store&db,const QJsonObject&basis,const QJsonObject&resolution,
                 const QJsonObject&owner,const QJsonObject&job,const H::Current&live)const{
        return consumed_&&!resolved_.isEmpty()&&resolution==resolved_&&basis==lease_.value("normalBasis")&&
            owner==owner_&&job==job_&&current(db,live)&&
            V::currentQueue(db,lease_.value("project").toString()).state==terminalState_;
    }
    void revoke(){revoked_=true;}
    // Must be called only by the existing native source-recognition consent
    // handler, after it has stored actual frozen physical stamps and minted a
    // new queue. Child dispatch is strictly AFTER this private atomic binding.
    bool bind(Store&db,const QString&childOwner,const QString&queue,const H::Current&live){
        if(revoked_||consumed_||!child_.isEmpty()||!C::id(childOwner)||!C::fingerprint(queue)||
           childOwner==lease_.value("owner")||!H::live(live,epoch_,generation_))return false;
        const auto pid=lease_.value("project").toString(),id=lease_.value("job").toString();
        const auto q=V::currentQueue(db,pid);const auto snapshot=lease_.value("snapshot").toObject();
        const auto stamps=V::frozenSources(db,pid,childOwner),doc=db.get("documents",pid);
        if(q.key!=queue||q.owner.value("id")!=childOwner||q.manifest.value("owner")!=childOwner||
           q.manifest.value("project")!=pid||q.manifest.value("revision")!=doc.value("revision")||
           q.manifest.value("consent")!=snapshot.value("consent")||q.owner.value("sourceUnderstandingConsent")!=snapshot.value("consent")||
           !q.job.isEmpty()||q.owner.contains("sourceUnderstandingResume")||q.owner.value("status")!="pending"||q.owner.value("sourceRecognitionUiVersion")!=1||
           q.owner.value("sourceUnderstandingQueue")!=queue||q.state.value("activeOwner")!=childOwner||
           q.state.value("generation")!=0||q.state.value("runAllowed")!=true||
           q.manifest.value("assets").toObject().keys()!=lease_.value("descriptors").toObject().keys()||
           stamps.isEmpty()||!V::stampsValid(doc,stamps)||V::physicalStamps(lease_.value("descriptors").toObject())!=stamps)return false;
        const QJsonObject binding{{"version",1},{"parent",id},{"owner",childOwner},{"queue",queue},
            {"manifestHash",C::hash(q.manifest)},{"consentHash",C::hash(snapshot.value("consent").toObject())},
            {"stampsHash",C::hash(stamps)},{"mintGeneration",0},{"mintStateHash",C::hash(q.state)},
            {"childOwnerHash",C::hash(ownerIdentity(q.owner))}};
        try{db.transaction([&]{
            require(db.get(childSpace,id).isEmpty(),"素材识别授权已变化");
            db.put(childSpace,id,binding);child_=binding;
            require(current(db,live)&&queueIdentity(db,V::currentQueue(db,pid),live,true),"素材识别授权已变化");
        });}catch(...){child_={};revoke();return false;}
        return true;
    }
    // Call from native createJobs after durable child job mint and before
    // any signal, pump or worker. Queue generation must still be exact mint0.
    bool bindDispatched(Store&db,const QJsonObject&childJob,const H::Current&live){
        if(revoked_||consumed_||child_.isEmpty()||child_.contains("job")||!H::live(live,epoch_,generation_))return false;
        const auto pid=lease_.value("project").toString(),id=lease_.value("job").toString();
        const auto q=V::currentQueue(db,pid);const auto cid=childJob.value("id").toString();
        if(!C::id(cid)||cid==id||q.job!=childJob||childJob.value("status")!="queued"||
           q.state.value("generation")!=0||C::hash(q.state)!=child_.value("mintStateHash")||
           childJob.value("projectId")!=pid||childJob.value("scope")!=pid||
           childJob.value("messageId")!=child_.value("owner")||childJob.value("analysisOnly")!=true||childJob.value("requiresTimelineEdit")!=false||childJob.value("adviceOnly")!=true||childJob.value("wantsExport")!=false||
           childJob.value("sourceUnderstandingQueue")!=q.key||childJob.value("sourceRecognitionOwnerStale")==true||
           childJob.value("connectionId")!=q.owner.value("connectionId")||childJob.value("requestedModel")!=q.owner.value("requestedModel")||
           !queueIdentity(db,q,live,true))return false;
        const auto previous=child_;auto next=child_;next["job"]=cid;next["dispatchJobHash"]=C::hash(childJob);
        try{db.transaction([&]{
            require(db.get(childSpace,id)==previous,"素材识别授权已变化");
            db.put(childSpace,id,next);child_=next;
            const auto actual=V::currentQueue(db,pid);
            require(current(db,live)&&actual.job==childJob&&actual.state==q.state&&queueIdentity(db,actual,live,true),"素材识别授权已变化");
        });}catch(...){child_=previous;revoke();return false;}
        return true;
    }
    // Native successful completion branch only, after pause decision and
    // before finishJob emits its durable terminal. Snapshot exact current
    // state in RAM; no later queue/resumption generation can qualify.
    bool sealCompletion(Store&db,const QJsonObject&nativeJob,const QJsonObject&state,const QJsonObject&summary,const H::Current&live){
        if(consumed_||child_.isEmpty()||!child_.contains("job")||!terminalState_.isEmpty()||!current(db,live))return false;
        const auto q=V::currentQueue(db,lease_.value("project").toString());
        if(nativeJob.value("id")!=child_.value("job")||q.job.value("status")!="running"||
           nativeJob.value("messageId")!=child_.value("owner")||nativeJob.value("sourceUnderstandingQueue")!=q.key||
           state!=q.state||q.state.value("generation").toInteger(-1)<1||!queueIdentity(db,q,live,true)||
           summary.isEmpty()||completeSummary(q.state,lease_.value("descriptors").toObject())!=summary)return false;
        terminalState_=state;terminalSummary_=summary;return true;
    }
    // Only the actual completed child may supply resolution. Recognition
    // does NOT imply quality: RoleUniverse will qualify every actual receipt
    // and held source bytes independently before the picture planner.
    QJsonObject resolution(Store&db,const QJsonObject&completed,const H::Current&live){
        if(consumed_||child_.isEmpty()||terminalState_.isEmpty()||!current(db,live))return {};
        const auto pid=lease_.value("project").toString();const auto q=V::currentQueue(db,pid);
        const auto recognitionOwner=child_.value("owner").toString();
        const auto summary=completed.value("sourceRecognitionSummary").toObject();
        const auto count=lease_.value("descriptors").toObject().size();
        const auto generation=q.state.value("generation").toInteger(-1);
        if(q.key!=child_.value("queue")||q.active||q.state!=terminalState_||summary!=terminalSummary_||completed.value("id")!=child_.value("job")||!queueIdentity(db,q,live,true)||q.job!=completed||completed.value("status")!="completed"||
           completed.value("projectId")!=pid||completed.value("messageId")!=recognitionOwner||completed.value("sourceUnderstandingQueue")!=q.key||
           completed.value("analysisOnly")!=true||completed.value("sourceRecognitionOwnerStale")==true||!C::id(completed.value("id").toString())||
           q.owner.value("id")!=recognitionOwner||q.owner.value("status")!="done"||
           q.state.value("activeOwner")!=recognitionOwner||C::hash(q.manifest)!=child_.value("manifestHash")||
           C::hash(V::frozenSources(db,pid,recognitionOwner))!=child_.value("stampsHash")||
           generation<1||summary.value("complete").toInteger(-1)+summary.value("partial").toInteger(-1)!=count||
           summary.value("unknown").toInteger(-1)!=0||summary.value("unsupported").toInteger(-1)!=0||
           summary.value("remaining").toInteger(-1)!=0||summary.value("budgetStopped")!=false)return {};
        auto out=lease_.value("normalPolicy").toObject();
        out["epoch"]=QString::number(epoch_);
        out["recognition"]=QJsonObject{{"queue",q.key},{"owner",recognitionOwner},{"job",completed.value("id")},
            {"consentHash",child_.value("consentHash")},{"generation",generation}};
        if(!current(db,live))return {};
        const auto final=V::currentQueue(db,pid);
        if(final.key!=q.key||final.manifest!=q.manifest||final.owner!=q.owner||final.job!=q.job||final.state!=q.state||
           final.active||!queueIdentity(db,final,live,true))return {};
        consumed_=true;resolved_=out;return out;
    }
};
} // namespace NormalDraftRolePaired
