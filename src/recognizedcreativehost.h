#pragma once
#include "core/recognizedcreativecontract.h"

// Host-side private receipt adapter. Not an owner/router/worker feature.
// No route sets the distinct marker until independently qualified semantic
// owner admission and planner/reviewer transport are implemented.
namespace RecognizedCreativeHost {
namespace K=RecognizedCreativeContract;
namespace C=SourceUnderstandingCatalog;
inline const QString selectionKey="recognizedCreativeSelectionHash",
    bindingKey="recognizedCreativeActualBindingHash",
    bindingSpace="recognizedCreative/v1/actualBinding",
    reviewSpace="recognizedCreative/v1/semanticReview";
inline bool marked(const QJsonObject&job){return job.contains(selectionKey);}
inline QJsonObject baseReceipt(QJsonObject receipt){receipt.remove(bindingKey);return receipt;}
inline bool nativeIdentity(const QJsonObject&job,const QString&step,const QJsonObject&before,
                           const QJsonObject&after,const QJsonObject&receipt){
    const auto id=job.value("id").toString(),pid=job.value("projectId").toString();
    const auto commands=job.value("commands").toArray();
    if(!marked(job)||!K::digest(job.value(selectionKey))||id.isEmpty()||pid.isEmpty()||
       commands.size()!=1||job.value("scope")!=pid||job.value("wantsExport")!=false||
       before.value("id")!=pid||after.value("id")!=pid||receipt.value("version")!=1||
       receipt.value("jobId")!=id||receipt.value("projectId")!=pid||
       receipt.value("index")!=0||job.value("index")!=0||
       receipt.value("beforeRevision")!=before.value("revision")||receipt.value("afterRevision")!=after.value("revision")||
       receipt.value("beforeHash")!=ScopeEvidence::snapshotHash(before)||
       receipt.value("afterHash")!=ScopeEvidence::snapshotHash(after)||
       receipt.value("proofHash")!=ScopeEvidence::snapshotHash(job.value("providerWholeScopeAtSend").toObject())||
       receipt.value("sourceUnderstandingPlanSeal")!=job.value("sourceUnderstandingPlanSeal")||
       !K::digest(job.value("sourceUnderstandingPlanSeal")))return false;
    auto command=commands.first().toObject();
    const auto stepId=command.take("stepId").toString();
    return !stepId.isEmpty()&&step==id+"/"+stepId&&command.value("type")=="assembleVideo"&&
        receipt.value("commandHash")==ScopeEvidence::snapshotHash(command);
}
// This callback is invoked only within the actual native Store transaction.
// Existing live W36b gate has independently held source bytes and verified
// the exact owner/route. No receipt hash grants a live write.
inline QJsonObject actualBinding(const K::Frozen&frozen,const QJsonObject&plan,const QJsonObject&job,
                                 const QString&step,const QJsonObject&before,const QJsonObject&after,
                                 const QJsonObject&receipt){
    if(!nativeIdentity(job,step,before,after,receipt)||receipt.contains(bindingKey))return {};
    const auto candidate=frozen.select(plan);
    if(!candidate||C::hash(candidate.binding)!=job.value(selectionKey))return {};
    auto command=job.value("commands").toArray().first().toObject();command.remove("stepId");
    if(command!=candidate.command)return {};
    const auto mapping=frozen.actualBinding(plan,after,C::hash(receipt));
    if(mapping.isEmpty()||mapping.value("beforeHash")!=receipt.value("beforeHash")||
       mapping.value("afterHash")!=receipt.value("afterHash")||
       mapping.value("selectionHash")!=job.value(selectionKey))return {};
    return {{"version",1},{"job",job.value("id")},{"project",job.value("projectId")},{"step",step},
        {"owner",job.value("messageId")},{"sourcePlanSeal",job.value("sourceUnderstandingPlanSeal")},
        {"selectionHash",job.value(selectionKey)},{"nativeReceiptHash",C::hash(receipt)},
        {"actualBinding",mapping}};
}
// Called by Studio while the actual history/document/delta transaction is
// active, before the native receipt itself is stored. Any exception must
// roll the whole native write back; no post-commit repair privilege.
inline bool persistActual(Store&db,const QJsonObject&job,const QString&step,QJsonObject&receipt,
                          const QJsonObject&record){
    const auto id=job.value("id").toString(),pid=job.value("projectId").toString();
    const auto actual=db.get("documents",pid),mapping=record.value("actualBinding").toObject();
    if(!db.writeTransactionActive()||!marked(job)||record.value("version")!=1||
       record.value("job")!=id||record.value("project")!=pid||record.value("owner")!=job.value("messageId")||
       record.value("step")!=step||record.value("sourcePlanSeal")!=job.value("sourceUnderstandingPlanSeal")||
       record.value("selectionHash")!=job.value(selectionKey)||mapping.value("selectionHash")!=job.value(selectionKey)||
       record.value("nativeReceiptHash")!=C::hash(receipt)||mapping.value("nativeReceiptHash")!=C::hash(receipt)||
       mapping.value("afterHash")!=ScopeEvidence::snapshotHash(actual)||mapping.value("afterHash")!=receipt.value("afterHash")||
       !db.applied("delta/"+pid+"/"+step)||!db.hasSingleActiveAIRoundEdit(pid,id)||
       !db.get(bindingSpace,step).isEmpty()||!db.get("wholeStyleWriteReceipts",step).isEmpty())return false;
    receipt[bindingKey]=C::hash(record);
    db.put(bindingSpace,step,record);
    return db.get(bindingSpace,step)==record;
}
// Read-only durable receipt association. Does not revive permission after
// restart, undo, stale owner, or a manual revision. Reviewer also requires
// the independently current live source-plan lease.
inline QJsonObject currentActual(const Store&db,const QJsonObject&job,const QString&step,const QJsonObject&actual){
    const auto id=job.value("id").toString(),pid=job.value("projectId").toString();
    const auto receipt=db.get("wholeStyleWriteReceipts",step),record=db.get(bindingSpace,step);
    const auto mapping=record.value("actualBinding").toObject();
    if(!marked(job)||!K::digest(job.value(selectionKey))||job.value("scope")!=pid||
       actual.value("id")!=pid||db.get("documents",pid)!=actual||
       record.value("version")!=1||record.value("job")!=id||record.value("project")!=pid||
       record.value("step")!=step||record.value("owner")!=job.value("messageId")||
       record.value("sourcePlanSeal")!=job.value("sourceUnderstandingPlanSeal")||
       record.value("selectionHash")!=job.value(selectionKey)||mapping.value("selectionHash")!=job.value(selectionKey)||
       receipt.value(bindingKey)!=C::hash(record)||record.value("nativeReceiptHash")!=C::hash(baseReceipt(receipt))||
       mapping.value("nativeReceiptHash")!=record.value("nativeReceiptHash")||
       receipt.value("afterHash")!=ScopeEvidence::snapshotHash(actual)||mapping.value("afterHash")!=receipt.value("afterHash")||
       receipt.value("afterRevision")!=actual.value("revision")||
       receipt.value("jobId")!=id||receipt.value("projectId")!=pid||
       !db.applied(step)||!db.applied("delta/"+pid+"/"+step)||!db.hasSingleActiveAIRoundEdit(pid,id))return {};
    return record;
}
// The future reviewer must call this only after a *separate* approved
// request, independently live checked before send and after response.
// The evidence receipt is not a model-generated write or an AV proof.
inline QJsonObject semanticReceipt(const Store&db,const K::Frozen&frozen,const QJsonObject&plan,
                                    const QJsonObject&job,const QString&step,const QJsonObject&actual,
                                    const QString&reviewNonce,const QString&reviewRouteHash,const QJsonObject&response,
                                    const std::function<bool()>&currentLive){
    if(!currentLive||!currentLive()||!K::digest(reviewRouteHash)||
       !K::digest(job.value("sourceUnderstandingPlanPostProof")))return {};
    const auto record=currentActual(db,job,step,actual);
    if(record.isEmpty())return {};
    const auto nativeHash=record.value("nativeReceiptHash").toString();
    const auto result=frozen.reviewReceipt(plan,actual,nativeHash,reviewNonce,response);
    if(result.isEmpty()||result.value("actualBindingHash")!=C::hash(record.value("actualBinding").toObject())||
       result.value("creativeGoalVerified")!=false||!currentLive()||currentActual(db,job,step,actual)!=record)return {};
    return {{"version",1},{"job",job.value("id")},{"project",job.value("projectId")},{"step",step},
        {"owner",job.value("messageId")},{"sourcePlanPostProof",job.value("sourceUnderstandingPlanPostProof")},
        {"actualRecordHash",C::hash(record)},{"reviewRouteHash",reviewRouteHash},
        {"review",result}};
}
// Evidence-only transaction after native commit. No timeline write, no
// repair/export commands, no new owner permission. A stale/undone round
// cannot acquire a new verification receipt.
inline bool persistSemantic(Store&db,const K::Frozen&frozen,const QJsonObject&plan,
                            const QJsonObject&job,const QString&step,const QJsonObject&actual,
                            const QString&reviewNonce,const QString&reviewRouteHash,const QJsonObject&response,
                            const std::function<bool()>&currentLive){
    if(!currentLive||!currentLive())return false;
    bool saved=false;
    db.transaction([&]{
        if(!db.get(reviewSpace,step).isEmpty())return;
        const auto semantic=semanticReceipt(db,frozen,plan,job,step,actual,reviewNonce,reviewRouteHash,response,currentLive);
        if(semantic.isEmpty()||!currentLive())return;
        db.put(reviewSpace,step,semantic);saved=db.get(reviewSpace,step)==semantic;
    });
    return saved;
}
}
