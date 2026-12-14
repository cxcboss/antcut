#pragma once
#include "legacycompound.h"
#include "ownerauthorityexclusive.h"
#include "typedproposalproof.h"
#include "core/sourceunderstandingcatalog.h"
#include "core/analysisinput.h"
#include "common.h"
#include "projectroute.h"

// Private proposed native publication seam. No Studio caller is wired in
// this tranche. A trusted current owner router must persist the same
// independently compiled certificate in owner+job and hold the proper
// live lease. The candidate, if a model is used, has no ability to broaden
// or synthesize that grant. A whole disjoint plan writes ONE atomic round.
namespace LegacyCompoundCommit {
namespace PP=ProposalSourceProof;
namespace C=SourceUnderstandingCatalog;
inline const QString grantKey="legacyCompoundOwnerGrant",
    receiptSpace="legacyCompound/v1/nativeReceipts",
    standardKey="standardCompoundAtSend";
inline QString appliedKey(const QString&job){return "legacyCompound/native/"+job;}
inline bool standardMarked(const QJsonObject&job,const QJsonObject&owner){
    return job.contains(standardKey)||owner.contains(standardKey);
}
inline QJsonObject standardMarker(const QJsonObject&owner,const QJsonObject&cert,const QString&jid){
    const auto route=owner.value("ownerProjectRoute").toObject();
    const auto pid=cert.value("projectId"),turn=cert.value("turnId");
    const auto prompt=owner.value("text").toString();
    if(jid.isEmpty()||cert.value("version")!=1||cert.value("kind")!="exact_disjoint_fixed_placement"||
       !LegacyCompound::stepCount(cert)||!LegacyCompound::standardSpeech(prompt)||
       owner.value("id")!=turn||owner.value("role")!="user"||cert.value("ownerHash")!=ScopeEvidence::promptHash(prompt)||
       route.value("version")!=1||route.value("origin")!=pid||route.value("target")!=pid||
       route.value("switched")!=false||route.value("turnId")!=turn||route.value("targetRevision")!=cert.value("revision")||
       owner.contains("projectRouteRawText")||owner.contains("retryBinding")||
       !owner.value("attachments").toArray().isEmpty()||!QStringList{"","plain","none","auto"}.contains(owner.value("styleId").toString()))return {};
    return {{"version",1},{"kind","standard_local_exact_compound"},{"jobId",jid},{"projectId",pid},{"turnId",turn},
        {"ownerHash",cert.value("ownerHash")},{"snapshotHash",cert.value("snapshotHash")},{"revision",cert.value("revision")},
        {"authorityHash",ScopeEvidence::snapshotHash(cert)},{"ownerRouteHash",ScopeEvidence::snapshotHash(route)}};
}
// Revalidate the persisted installed purpose independently of feature flags;
// a later env switch must not re-interpret a Standard claim as experiment.
inline bool standardValid(const Store&db,const QJsonObject&job,const QJsonObject&owner,const QJsonObject&cert){
    const auto jid=job.value("id").toString();
    const auto mark=job.value(standardKey).toObject();
    if(mark.isEmpty()||mark!=owner.value(standardKey)||mark!=standardMarker(owner,cert,jid)||
       job.value("authorityMode")!="standard_local_exact_compound"||job.value("scope")!=cert.value("projectId")||
       job.value("projectId")!=cert.value("projectId")||job.value("messageId")!=cert.value("turnId")||
       job.value("prompt")!=owner.value("text")||job.value("ownerProjectRoute")!=owner.value("ownerProjectRoute")||
       job.value("connectionId")!=owner.value("connectionId")||job.value("requestedModel")!=owner.value("requestedModel")||
       job.value("requiresTimelineEdit")!=true||job.value("wantsExport")!=false||
       (job.value("stage")=="compound_prepare"&&job.value("verifiedEditing")!=false)||
       (job.value("stage")=="compound_native_committed"&&job.value("verifiedEditing")!=true)||
       !OwnerAuthorityExclusive::only(OwnerAuthorityExclusive::Family::Compound,job,owner)||!ProjectRoute::jobValid(db,job))return false;
    for(auto k:{"standardConsultationAtSend","typedIntentKey","creativeIntentKey","providerWholeScopeAtSend","sourceUnderstandingPlanAtSend",
                "sourceScopeCertificate","readEvidenceScope","scopeAtSend","retryBinding","detachedGuidance","selectedStyleProof",
                "currentTimelineEvidenceAtSend","sourceUnderstandingQueue","providerEnvelope","manualContinuation","timelineRebuildTarget",
                "homeChildBasis","providerRebuildScope","legacyPublicationBasisHash","finiteArtifactAtSend","finiteTimingAtSend",
                "sourceUnderstandingComposeAtSend","localProjectAtSend","localProjectCommand"})
        if(job.contains(k)||owner.contains(k))return false;
    for(auto k:{"sourceStudy","sceneNarration","autoName","adviceOnly","manager","batch","analysisOnly","exportOnly"})
        if(job.value(k).toBool()||owner.value(k).toBool())return false;
    for(auto k:{"analysis","commands","attachments","sourcePaths","guides","handling","acceptedGuides","verifiedSteps","scopeBoundSteps","managerRequests"})
        if(!job.value(k).toArray().isEmpty()||!owner.value(k).toArray().isEmpty())return false;
    return true;
}
inline bool routeEnabled(const Store&db,const QJsonObject&job,const QJsonObject&owner,const QJsonObject&cert){
    if(standardMarked(job,owner)||job.value("authorityMode")=="standard_local_exact_compound")return standardValid(db,job,owner,cert);
    return LegacyCompound::enabled();
}

inline QSet<QString> assetIds(const QJsonObject&doc,const QJsonObject&cert){
    QSet<QString> ids;
    const auto steps=cert.value("steps").toArray();if(!LegacyCompound::stepCount(cert))return {};
    for(auto v:steps){
        const auto step=v.toObject(),cmd=step.value("command").toObject();
        const auto row=ScopeEvidence::referenceRow(doc,cmd.value("clipId").toString());
        const auto id=row.value("assetId").toString();
        if(row.isEmpty()||id.isEmpty()||step.value("rowHash")!=ScopeEvidence::snapshotHash(row))return {};
        ids.insert(id);
    }
    if(OccurrenceOwner::ripple(cert)){
        const auto suffix=cert.value("affectedSourceRows").toArray();
        if(suffix.isEmpty()||suffix.size()>3)return {};
        QSet<QString> rows;
        for(auto v:suffix){
            const auto e=v.toObject(),row=ScopeEvidence::referenceRow(doc,e.value("clipId").toString());
            const auto aid=row.value("assetId").toString(),rid=row.value("id").toString();
            if(aid.isEmpty()||rid.isEmpty()||rows.contains(rid)||e.value("rowHash")!=ScopeEvidence::snapshotHash(row)||
               e.value("sourceIdentity")!=LegacyScoped::sourceIdentity(doc,row))return {};
            rows.insert(rid);ids.insert(aid);
        }
    }
    return ids;
}
class HeldSources {
    QJsonObject rows_,descriptors_,proof_;
    QHash<QString,std::shared_ptr<PP::LiveFile>> files_;
    std::shared_ptr<PP::Monitor> monitor_;
    QString certHash_;
public:
    HeldSources()=default;
    // This performs real full-byte I/O. A caller may only run it in a
    // bounded, cancellable worker outside the GUI/write transaction.
    static HeldSources prepare(const QJsonObject&doc,const QJsonObject&cert,const QString&owner,const QString&turn,
                               std::shared_ptr<PP::Monitor>monitor){
        HeldSources h;h.monitor_=std::move(monitor);
        if(!h.monitor_||h.monitor_->cancelled.load()||!LegacyCompound::current(cert,doc,owner,turn))return {};
        const auto ids=assetIds(doc,cert);
        if(ids.isEmpty()||ids.size()>4)return {};
        qint64 total=0;
        for(const auto&id:ids){
            const auto row=C::assetRow(doc,id);const auto path=row.value("path").toString();const QFileInfo f(path);
            const auto size=f.size();const auto stamp=PP::nativeFileStamp(path),sig=analysisFileSignature(path);
            const auto digest=row.value("contentId").toString();
            if(row.isEmpty()||!QStringList{"video","audio"}.contains(row.value("kind").toString())||
               !Edit::isImportedAsset(row)||!f.isAbsolute()||!f.isFile()||f.isSymLink()||
               !SourceUnderstanding::fingerprint(digest)||stamp.isEmpty()||sig.isEmpty()||
               sig!=row.value("contentSignature")||size<=0||size>C::maxSourceBytes||total>2*C::maxSourceBytes-size)return {};
            total+=size;
            const QJsonObject descriptor{{"path",path},{"sha256",digest},{"signature",sig},{"objectStamp",stamp},{"bytes",size}};
            auto actual=PP::hashHeld(descriptor,h.monitor_,C::maxSourceBytes);
            if(!actual.file||actual.result.value("ok")!=true)return {};
            h.rows_[id]=row;h.descriptors_[id]=descriptor;h.proof_[id]=actual.result;h.files_[id]=actual.file;
        }
        h.certHash_=ScopeEvidence::snapshotHash(cert);
        if(!h.current(doc,cert))return {};
        return h;
    }
    // Only bounded native stamp checks on held objects, never rehash in a
    // write transaction. POSIX cannot prevent all concurrent external
    // writers: recheck immediately before/after actual SQL COMMIT.
    bool current(const QJsonObject&doc,const QJsonObject&cert)const{
        if(!monitor_||monitor_->cancelled.load()||files_.isEmpty()||certHash_.size()!=64||
           certHash_!=ScopeEvidence::snapshotHash(cert)||rows_.keys()!=descriptors_.keys()||rows_.keys()!=proof_.keys())return false;
        // Committed clip timing changed, so don't compare prewrite row
        // geometry here; the held source's entire asset row must remain exact.
        for(auto it=rows_.constBegin();it!=rows_.constEnd();++it){
            const auto id=it.key();const auto row=C::assetRow(doc,id),descriptor=descriptors_.value(id).toObject(),proof=proof_.value(id).toObject();
            if(row.isEmpty()||row!=it.value()||proof.value("ok")!=true||
               proof.value("sha256")!=row.value("contentId")||proof.value("sha256")!=descriptor.value("sha256")||
               proof.value("objectStamp")!=descriptor.value("objectStamp")||proof.value("bytes")!=descriptor.value("bytes")||
               proof.value("signature")!=descriptor.value("signature")||
               !PP::nativeFileCurrent(files_.value(id),descriptor.value("path").toString(),descriptor.value("objectStamp").toString())||
               analysisFileSignature(descriptor.value("path").toString())!=descriptor.value("signature"))return false;
        }
        return files_.size()==rows_.size();
    }
    QString proofHash()const{return ScopeEvidence::snapshotHash(proof_);}
    QString admissionHash()const{return monitor_?monitor_->ownerAdmissionHash:QString{};}
};
enum class Status{Rejected,Committed,CommittedUnverified};
struct Result{Status status=Status::Rejected;QJsonObject document,receipt;};
inline Result commit(Store&db,const QString&pid,const QString&jobId,const QJsonObject&cert,
                     const QJsonArray&candidate,const HeldSources&held,const std::function<bool()>&live){
    if(pid.isEmpty()||jobId.isEmpty()||!live||!live()||db.writeTransactionActive())return {};
    const auto doc=db.get("documents",pid),job=db.get("jobs",jobId),project=db.get("projects",pid);
    const auto turn=job.value("messageId").toString();
    const auto owner=db.get("chat/"+pid,turn);const auto prompt=owner.value("text").toString();
    const auto history=db.history(pid,1,false);
    if(!routeEnabled(db,job,owner,cert)||
       (standardMarked(job,owner)?held.admissionHash()!=ScopeEvidence::snapshotHash(job.value(standardKey).toObject()):!held.admissionHash().isEmpty())||
       !OwnerAuthorityExclusive::only(OwnerAuthorityExclusive::Family::Compound,job,owner)||
       doc.value("id")!=pid||job.value("id")!=jobId||job.value("projectId")!=pid||job.value("scope")!=pid||
       job.value("status")!="running"||job.value("stage")!="compound_prepare"||job.value("prompt")!=prompt||
       owner.value("id")!=turn||owner.value("role")!="user"||owner.value(grantKey)!=cert||job.value(grantKey)!=cert||
       !job.value("commands").toArray().isEmpty()||job.value("wantsExport").toBool()||
       job.value("manager").toBool()||job.value("batch").toBool()||job.value("analysisOnly").toBool()||
       !job.value("attachments").toArray().isEmpty()||!job.value("guides").toArray().isEmpty()||
       project.value("revision")!=doc.value("revision")||!project.value("trashedAt").toString().isEmpty()||
       (LegacyCompound::occurrence(cert)&&(job.value("authorityMode")!=OccurrenceOwner::mode(cert)||
            job.value("requiresTimelineEdit")!=true||job.value("adviceOnly").toBool()||
            job.value("sourceStudy").toBool()||job.value("verifiedEditing").toBool()||
            !job.value("sourcePaths").toArray().isEmpty()||!job.value("handling").toArray().isEmpty()||
            !job.value("acceptedGuides").toArray().isEmpty()||!ProjectRoute::jobValid(db,job)))||
       !LegacyCompound::current(cert,doc,prompt,turn)||!LegacyCompound::candidateMatches(cert,doc,candidate)||
       !held.current(doc,cert)||held.proofHash().size()!=64)return {};
    const auto unchanged=[&](){
        return live()&&db.get("documents",pid)==doc&&db.get("jobs",jobId)==job&&db.get("chat/"+pid,turn)==owner&&
            db.get("projects",pid)==project&&db.history(pid,1,false)==history&&
            !db.applied(appliedKey(jobId))&&!db.hasRoundEdits(pid,jobId)&&db.get(receiptSpace,jobId).isEmpty()&&held.current(doc,cert);
    };
    if(!unchanged())return {};
    // Independently replay the original authorized commands, not the
    // untrusted object fields, through native Edit on a private shadow.
    auto after=doc;
    try{
        for(auto v:cert.value("steps").toArray()){
            const auto entry=v.toObject(),cmd=entry.value("command").toObject();
            const auto before=after;const auto type=cmd.value("type").toString();
            if(entry.value("beforeSemanticHash")!=ScopeEvidence::semanticHash(before))return {};
            const auto label=Edit::applyTimelineAction(after,type,cmd);
            if(label.isEmpty())Edit::apply(after,type,cmd);else Edit::updateFrameRate(after);
            // Ripple result has already been independently regenerated and
            // normalized against the exact owner/suffix through P::prepare
            // by current() above. Verify actual native shadow equality, not
            // generic scoped trim or a model-supplied postcondition.
            const auto hash=OccurrenceOwner::ripple(cert)?ScopeEvidence::semanticHash(after):LegacyScoped::resultHash(before,after,cmd);
            if(entry.value("afterSemanticHash")!=hash)return {};
        }
    }catch(const std::exception&){return {};}
    if(cert.value("afterSemanticHash")!=ScopeEvidence::semanticHash(after)||!unchanged())return {};
    const auto revision=doc.value("revision").toInteger(-1);if(revision<0||revision==std::numeric_limits<qint64>::max())return {};
    after["revision"]=revision+1;after["updatedAt"]=nowISO();
    const auto delta=Edit::diff(doc,after);if(delta.isEmpty())return {};
    auto reverse=after;
    if(Edit::replay(reverse,delta,true)!=0||ScopeEvidence::semanticHash(reverse)!=ScopeEvidence::semanticHash(doc))return {};
    auto replayed=doc;
    if(Edit::replay(replayed,delta,false)!=0||ScopeEvidence::semanticHash(replayed)!=ScopeEvidence::semanticHash(after))return {};
    QJsonObject receipt{{"version",1},{"projectId",pid},{"jobId",jobId},{"turnId",turn},
        {"authorityHash",ScopeEvidence::snapshotHash(cert)},{"sourceGuardHash",held.proofHash()},
        {"beforeHash",ScopeEvidence::snapshotHash(doc)},{"afterHash",ScopeEvidence::snapshotHash(after)},
        {"patchHash",ScopeEvidence::snapshotHash(QJsonObject{{"patch",delta}})},{"beforeRevision",revision},{"afterRevision",revision+1},
        {"stepCount",cert.value("steps").toArray().size()}};
    if(LegacyCompound::occurrence(cert))receipt["kind"]=cert.value("kind");
    if(standardMarked(job,owner))receipt["standardClaimHash"]=ScopeEvidence::snapshotHash(job.value(standardKey).toObject());
    if(OccurrenceOwner::ripple(cert)){
        receipt["operationAstHash"]=ScopeEvidence::snapshotHash(cert.value("operationAst").toObject());
        receipt["affectedSourceRowsHash"]=ScopeEvidence::snapshotHash(QJsonObject{{"rows",cert.value("affectedSourceRows")}});
        if(receipt.value("operationAstHash").toString().size()!=64||receipt.value("affectedSourceRowsHash").toString().size()!=64)return {};
    }
    auto next=job;next["stage"]="compound_native_committed";next["savedTimelineEdit"]=true;
    next["verifiedEditing"]=true;next["verifiedRevision"]=revision+1;next["updatedAt"]=nowISO();
    next["legacyCompoundNativeReceipt"]=ScopeEvidence::snapshotHash(receipt);next["wantsExport"]=false;
    try{
        db.transaction([&]{
            if(!unchanged())throw StoreError("compound CAS failed");
            db.saveDocument(after);db.record(pid,"AI",LegacyCompound::occurrence(cert)?QStringLiteral("修剪指定时间线片段"):QStringLiteral("修改多个指定片段"),jobId,delta);
            db.put(receiptSpace,jobId,receipt);db.markApplied(appliedKey(jobId));
            db.put("jobs",jobId,next);auto head=jobSummary(next);head.remove(grantKey);db.put("jobHeads",jobId,head);
            if(!live()||!held.current(after,cert)||db.get("documents",pid)!=after||
                db.get("chat/"+pid,turn)!=owner||db.get("jobs",jobId)!=next||db.get(receiptSpace,jobId)!=receipt||
                !db.hasSingleActiveAIRoundEdit(pid,jobId)||!db.applied(appliedKey(jobId)))throw StoreError("compound native verification failed");
        });
    }catch(const std::exception&){return {};}
    const bool verified=live()&&held.current(after,cert)&&db.get("documents",pid)==after&&
        db.get(receiptSpace,jobId)==receipt&&db.hasSingleActiveAIRoundEdit(pid,jobId)&&db.applied(appliedKey(jobId));
    return {verified?Status::Committed:Status::CommittedUnverified,after,receipt};
}
// Readback only. A cold recovered marker cannot mint live authority; the
// Studio caller independently requires the process-local current token.
inline bool committed(const Store&db,const QJsonObject&job){
    const auto pid=job.value("projectId").toString(),jid=job.value("id").toString(),turn=job.value("messageId").toString();
    if(pid.isEmpty()||jid.isEmpty()||turn.isEmpty()||job.value("scope")!=pid||
       job.value("stage")!="compound_native_committed"||job.value("status")!="running")return false;
    const auto cert=job.value(grantKey).toObject(),owner=db.get("chat/"+pid,turn),doc=db.get("documents",pid),receipt=db.get(receiptSpace,jid);
    return OwnerAuthorityExclusive::only(OwnerAuthorityExclusive::Family::Compound,job,owner)&&!cert.isEmpty()&&!receipt.isEmpty()&&
        ((!standardMarked(job,owner)&&job.value("authorityMode")!="standard_local_exact_compound")||
            (standardValid(db,job,owner,cert)&&receipt.value("standardClaimHash")==ScopeEvidence::snapshotHash(job.value(standardKey).toObject())))&&
        (!LegacyCompound::occurrence(cert)||(OccurrenceOwner::certificateEnabled(cert)&&job.value("authorityMode")==OccurrenceOwner::mode(cert)&&
            receipt.value("kind")==cert.value("kind")&&LegacyCompound::stepCount(cert)))&&
        (!OccurrenceOwner::ripple(cert)||(receipt.value("operationAstHash")==ScopeEvidence::snapshotHash(cert.value("operationAst").toObject())&&
            receipt.value("affectedSourceRowsHash")==ScopeEvidence::snapshotHash(QJsonObject{{"rows",cert.value("affectedSourceRows")}})))&&
        owner.value(grantKey)==cert&&owner.value("role")=="user"&&
        owner.value("text")==job.value("prompt")&&cert.value("projectId")==pid&&cert.value("turnId")==turn&&
        cert.value("ownerHash")==ScopeEvidence::promptHash(owner.value("text").toString())&&
        receipt.value("projectId")==pid&&receipt.value("jobId")==jid&&receipt.value("turnId")==turn&&
        receipt.value("authorityHash")==ScopeEvidence::snapshotHash(cert)&&
        receipt.value("beforeHash")==cert.value("snapshotHash")&&receipt.value("afterHash")==ScopeEvidence::snapshotHash(doc)&&
        receipt.value("beforeRevision")==cert.value("revision")&&receipt.value("afterRevision")==doc.value("revision")&&
        receipt.value("stepCount")==cert.value("steps").toArray().size()&&receipt.value("sourceGuardHash").toString().size()==64&&
        receipt.value("patchHash").toString().size()==64&&job.value("legacyCompoundNativeReceipt")==ScopeEvidence::snapshotHash(receipt)&&
        job.value("verifiedRevision")==doc.value("revision")&&job.value("savedTimelineEdit")==true&&
        db.applied(appliedKey(jid))&&db.hasSingleActiveAIRoundEdit(pid,jid);
}
}
