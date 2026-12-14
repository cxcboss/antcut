#pragma once
#include "typedintent.h"
#include "legacyscoped.h"
#include "core/store.h"

// Historical target identity is a locator only. These proofs are constructed
// from actual active local edit rows and atomic receipts, never a model's
// memory, and stay private on the job/basis.
namespace PriorReference {
inline QJsonObject bind(const Store&db,const QJsonObject&job,const QJsonObject&doc){
    const auto pid=doc.value("id").toString(),id=job.value("id").toString(),mid=job.value("messageId").toString();
    if(pid.isEmpty()||id.isEmpty()||mid.isEmpty()||job.value("status")!="completed"||
       job.value("scope")!=pid||job.value("projectId")!=pid)return {};
    const auto owner=db.get("chat/"+pid,mid);
    if(owner.value("id")!=mid||owner.value("role")!="user"||owner.value("status")!="done"||owner.value("text")!=job.value("prompt"))return {};
    QJsonObject identity;QString target;
    if(job.value("typedProposalApplied").toBool()){
        const auto proposal=job.value("typedPendingProposalId").toString();
        if(proposal.isEmpty()||!db.hasSingleActiveAIRoundEdit(pid,proposal)||!db.applied("typed-proposal/"+proposal))return {};
        const auto record=db.get("typedProposalPreviews",proposal),receipt=db.get("typedProposalReceipts",proposal);
        target=TypedIntent::resolveAppliedProposalReference(job,record,receipt,doc);
        identity={{"kind","confirmed_proposal"},{"round",proposal},{"receipt",receipt},{"record",record}};
    }else if(!job.value("typedIntentKey").isString()){
        const auto steps=job.value("scopeBoundSteps").toArray();
        if(steps.size()!=1||!db.hasSingleActiveAIRoundEdit(pid,id))return {};
        const auto sid=steps.first().toObject().value("stepId").toString(),key=id+"/"+sid;
        if(sid.isEmpty()||!db.applied(key)||!db.applied("delta/"+pid+"/"+key))return {};
        const auto receipt=db.get("scopedWriteReceipts",key);
        target=LegacyScoped::verifyPrior(job,owner,receipt,doc,true);
        if(target.isEmpty()||TypedIntent::resolveScopedReference(job,receipt,doc)!=target)return {};
        identity={{"kind","native_scoped"},{"round",id},{"receipt",receipt},{"anchor",job.value("scopeReferenceAnchor")}};
    }else{
        const auto steps=job.value("commands").toArray();
        if(steps.isEmpty()||!db.hasActiveAIRoundEdits(pid,id,steps.size()))return {};
        QJsonArray receipts;QSet<QString> keys;
        for(auto v:steps){
            const auto sid=v.toObject().value("stepId").toString(),key=id+"/"+sid;
            if(sid.isEmpty()||keys.contains(key)||!db.applied(key)||!db.applied("delta/"+pid+"/"+key))return {};
            const auto receipt=db.get("typedIntentReceipts",key);if(receipt.isEmpty())return {};
            receipts.append(receipt);keys.insert(key);
        }
        const auto key=job.value("typedIntentKey").toString();
        const auto basis=db.get("typedIntentBases",key),anchor=basis.value("referenceAnchor").toObject();
        const auto first=receipts.first().toObject();
        // The compact verified basis retains owner/project/prompt/revision,
        // not the old accepted intent. Bind that durable identity alongside
        // all actual commands, journal and terminal reference anchor.
        if(key!=mid||basis.value("version")!=1||basis.value("state")!="verified"||
           basis.value("projectId")!=pid||basis.value("prompt")!=job.value("prompt")||
           !basis.value("revision").isDouble()||basis.value("revision")!=first.value("before_revision")||
           (basis.contains("referenceAnchor")&&(!basis.value("referenceAnchor").isObject()||
            (anchor.value("version")!=1&&anchor.value("version")!=2))))return {};
        // Historically exact native bases did not retain a separate binding.
        // If one is present, it must agree with this same completed turn.
        if(basis.contains("binding")){
            const auto binding=basis.value("binding").toObject();
            if(binding.value("project_id")!=pid||binding.value("turn_id")!=mid||binding.value("revision")!=basis.value("revision"))return {};
        }
        target=TypedIntent::resolveVerifiedReferenceAnchor(job,basis,{{"verified",receipts},{"legacy_applied",QJsonArray{}}},doc);
        identity={{"kind","typed_native"},{"round",id},{"receipts",receipts},{"basis",basis},{"commands",steps}};
    }
    const auto digest=ScopeEvidence::snapshotHash(identity);
    if(target.isEmpty()||digest.size()!=64)return {};
    return {{"version",1},{"kind",identity.value("kind")},{"projectId",pid},{"jobId",id},{"turnId",mid},
        {"targetId",target},{"ownerHash",ScopeEvidence::promptHash(job.value("prompt").toString())},{"proofHash",digest}};
}
inline bool current(const Store&db,const QJsonObject&proof,const QJsonObject&base){
    if(proof.value("version")!=1||proof.value("projectId")!=base.value("id")||proof.value("jobId").toString().isEmpty()||
       proof.value("targetId").toString().isEmpty()||proof.value("proofHash").toString().size()!=64)return false;
    return bind(db,db.get("jobs",proof.value("jobId").toString()),base)==proof;
}
inline bool recordCurrent(const Store&db,const QJsonObject&record,const QJsonObject&base){
    const auto proof=record.value("typedPriorProof").toObject();
    const auto target=record.value("priorTarget").toString();
    if(proof.isEmpty())return target.isEmpty()&&!record.value("requiresTypedPriorProof").toBool()&&!record.contains("typedPriorProof");
    return record.value("requiresTypedPriorProof").toBool()&&(target.isEmpty()||proof.value("targetId")==target)&&current(db,proof,base);
}
inline bool basisCurrent(const Store&db,const QJsonObject&basis){
    return !basis.isEmpty()&&recordCurrent(db,basis,basis.value("document").toObject());
}
inline bool scopedRequired(const QJsonObject&job){
    return LegacyScoped::requiresPriorScopedProof(job)||job.value("scopeAtSend").toObject().value("typedPriorProof").isObject();
}
inline bool scopedCurrent(const Store&db,const QJsonObject&job,const QJsonObject&doc){
    const auto b=job.value("scopeAtSend").toObject(),p=b.value("typedPriorProof").toObject();
    if(!b.contains("typedPriorProof"))return LegacyScoped::priorScopedCurrent(db,job,doc);
    // Exactly one kind of prior locator is allowed. A typed reference can
    // never replace the independent legacy trim proof for directional edits.
    const auto pid=doc.value("id").toString();
    return !p.isEmpty()&&!ClauseCertificate::priorDirectionalShortenSpeech(job.value("prompt").toString())&&
        !b.contains("referencePriorProof")&&b.value("referencePriorAction").toString().isEmpty()&&
        b.value("projectId")==pid&&job.value("projectId")==pid&&job.value("scope")==pid&&
        p.value("jobId")!=job.value("id")&&p.value("turnId")!=job.value("messageId")&&
        b.value("referenceKind")=="verified_prior"&&b.value("referenceTarget")==p.value("targetId")&&current(db,p,doc);
}
}
