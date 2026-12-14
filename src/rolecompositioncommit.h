#pragma once
#include "rolecompositionprep.h"
#include "ownerauthorityexclusive.h"
#include "core/store.h"
#include "common.h"
#include "core/diagnostics.h"
#include <functional>

// Native-only durable seam for typed, independently authorized V2 schedules.
// No model schema/response accepted here. Separate from V1 and all existing
// provider routes, currently deliberately uncalled. Requires source producer,
// held object and active Studio lease owners to be wired in before use.
namespace RoleCompositionCommit {
inline const QString grantKey="roleCompositionV2OwnerGrant",receiptSpace="roleComposition/v2/nativeReceipts";
inline QString appliedKey(const QString&job){return "roleComposition/v2/native/"+job;}
enum class Status {Rejected,Committed,CommittedUnverified,Indeterminate};
struct Result {Status status=Status::Rejected;QJsonObject document,receipt;QString error;};
struct Hooks {
    // Active project/turn/epoch/route/one-shot native lease. No untrusted
    // model data; must remain meaningful after successful job stage change.
    std::function<bool()> leaseCurrent;
    // Independently authorized exact owner intent must be checked with
    // already-persisted certificate. This cannot simply echo input grant.
    std::function<bool(const QJsonObject&grant,const QJsonObject&document)> ownerCurrent;
    // SourceCurrent checks actual producer/receipt against exact before
    // document and held physical-source identity. No heavy reads in CAS.
    std::function<bool(const QJsonObject&asset,const QJsonObject&proof)> sourceCurrent;
    std::function<bool(const QJsonObject&document)> heldCurrent;
    std::function<QByteArray(const QJsonObject&asset)> heldTextBytes;
    QString heldProofHash;
};
inline Result commit(Store&db,const QJsonObject&grant,const Hooks&hook){
    const auto reject=[](const QString&e)->Result{return {Status::Rejected,{},{},e};};
    if(db.writeTransactionActive()||!hook.leaseCurrent||!hook.ownerCurrent||!hook.sourceCurrent||!hook.heldCurrent||
       !hook.heldTextBytes||!SourceUnderstanding::fingerprint(hook.heldProofHash)||!hook.leaseCurrent())
        return reject("missing_live_authority");
    const auto pid=grant.value("project").toString(),jid=grant.value("job").toString(),turn=grant.value("owner").toString();
    if(pid.isEmpty()||jid.isEmpty()||turn.isEmpty())return reject("identity");
    const auto doc=db.get("documents",pid),job=db.get("jobs",jid),owner=db.get("chat/"+pid,turn);
    if(!OwnerAuthorityExclusive::only(OwnerAuthorityExclusive::Family::RoleComposition,job,owner)||
       job.value("id")!=jid||job.value("scope")!=pid||job.value("projectId")!=pid||job.value("messageId")!=turn||
       job.value("status")!="running"||job.value("stage")!="role_composition_prepare"||
       owner.value("id")!=turn||owner.value("role")!="user"||owner.value("text")!=job.value("prompt")||
       ScopeEvidence::promptHash(owner.value("text").toString())!=grant.value("ownerHash")||
       owner.value(grantKey)!=grant||job.value(grantKey)!=grant)
        return reject("persisted_owner_or_job");
    const auto plan=RoleCompositionPlan::validate(doc,grant);
    if(!plan)return reject(plan.error);
    const auto revision=grant.value("revision").toInteger(-1);
    const auto sourceProofs=grant.value("sources").toObject();
    const auto history=db.history(pid,1,false);
    const auto evidenceCurrent=[&](){
        if(!hook.leaseCurrent()||!hook.ownerCurrent(grant,doc)||!hook.heldCurrent(doc))return false;
        QSet<QString> found;
        for(auto v:doc.value("assets").toArray()){
            const auto row=v.toObject();const auto id=row.value("id").toString();
            if(!sourceProofs.contains(id))continue;
            if(found.contains(id)||!hook.sourceCurrent(row,sourceProofs.value(id).toObject()))return false;
            found.insert(id);
        }
        return found.size()==sourceProofs.size()&&hook.leaseCurrent()&&hook.heldCurrent(doc);
    };
    const auto unchanged=[&](){
        const auto project=db.get("projects",pid);
        return db.get("documents",pid)==doc&&db.get("jobs",jid)==job&&db.get("chat/"+pid,turn)==owner&&
            db.history(pid,1,false)==history&&project.value("revision").toInteger(-1)==revision&&
            project.value("trashedAt").toString().isEmpty()&&!db.applied(appliedKey(jid))&&
            !db.hasRoundEdits(pid,jid)&&db.get(receiptSpace,jid).isEmpty()&&evidenceCurrent();
    };
    if(revision<0||revision>=2147483647||!unchanged())return reject("stale_before");
    const RoleCompositionPrep::Hooks prepHooks{[&](const auto&g,const auto&d){return g==grant&&d==doc&&unchanged();},
        [&](const auto&a,const auto&s){return hook.leaseCurrent()&&hook.heldCurrent(doc)&&hook.sourceCurrent(a,s);},
        hook.heldTextBytes};
    const auto staged=RoleCompositionPrep::prepare(doc,grant,prepHooks);
    if(!staged||!unchanged())return reject(staged?QStringLiteral("stale_after_shadow"):staged.error);
    auto after=staged.shadow;after["revision"]=revision+1;after["updatedAt"]=nowISO();
    const auto delta=Edit::diff(doc,after);
    if(delta.isEmpty())return reject("empty_native_delta");
    auto reverse=after;
    if(Edit::replay(reverse,delta,true)!=0||ScopeEvidence::semanticHash(reverse)!=ScopeEvidence::semanticHash(doc))
        return reject("native_undo_proof");
    const auto patchHash=SourceUnderstanding::hash(QJsonObject{{"patch",delta}});
    const QJsonObject receipt{{"version",2},{"projectId",pid},{"jobId",jid},{"ownerId",turn},
        {"grantHash",SourceUnderstanding::hash(grant)},{"beforeHash",ScopeEvidence::snapshotHash(doc)},
        {"afterHash",ScopeEvidence::snapshotHash(after)},{"sourceGuardHash",hook.heldProofHash},
        {"patchHash",patchHash},{"beforeRevision",revision},{"afterRevision",revision+1},
        {"authoredAssociations",staged.authoredAssociations}};
    auto next=job;next["stage"]="role_composition_native_committed";next["savedTimelineEdit"]=true;
    next["roleCompositionV2Receipt"]=SourceUnderstanding::hash(receipt);
    // The final outcome is determined only by host's actual post-commit
    // evidence and verification. Never equate this save with AI acceptance.
    next["wantsExport"]=false;next["updatedAt"]=nowISO();
    const auto durable=[&](){
        return db.get("documents",pid)==after&&db.get("chat/"+pid,turn)==owner&&db.get("jobs",jid)==next&&
            db.get(receiptSpace,jid)==receipt&&db.hasSingleActiveAIRoundEdit(pid,jid)&&db.applied(appliedKey(jid));
    };
    try{
        db.transaction([&]{
            if(!unchanged())throw StoreError("role composition source/owner CAS failed");
            db.saveDocument(after);db.record(pid,"AI",QStringLiteral("编排素材、音频和原字幕"),jid,delta);
            db.put(receiptSpace,jid,receipt);db.markApplied(appliedKey(jid));db.put("jobs",jid,next);
            auto head=jobSummary(next);head.remove(grantKey);db.put("jobHeads",jid,head);
            if(!hook.leaseCurrent()||!hook.heldCurrent(after)||!durable())
                throw StoreError("role composition readback failed");
        });
    }catch(const std::exception&){
        // Only call this a rejected/rolled-back operation when fresh actual
        // native readback proves no write. Never automatically reattempt a
        // potentially committed transaction after a missed acknowledgement.
        try{
            if(durable())return {Status::CommittedUnverified,after,receipt,"commit_ack_uncertain"};
            if(db.get("documents",pid)==doc&&!db.applied(appliedKey(jid))&&!db.hasRoundEdits(pid,jid)&&
               db.get(receiptSpace,jid).isEmpty())return reject("transaction_rolled_back");
            return {Status::Indeterminate,db.get("documents",pid),db.get(receiptSpace,jid),"transaction_state_uncertain"};
        }catch(...){return {Status::Indeterminate,{},{},"transaction_readback_unavailable"};}
    }
    const bool confirmed=hook.leaseCurrent()&&hook.heldCurrent(after)&&durable();
    Diagnostics::record("edit.role_composition_v2_native",{{"status",confirmed?"committed":"committed_unverified"},
        {"clipCount",after.value("clips").toArray().size()}});
    return {confirmed?Status::Committed:Status::CommittedUnverified,after,receipt,confirmed?QString{}:QStringLiteral("post_commit_currentness")};
}
}
