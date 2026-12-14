#pragma once
#include "common.h"
#include "normaldraftintentproposal.h"
#include "rolecompositionskeleton.h"
#include "sourceunderstandingrecognitionview.h"
#include "core/sourceunderstandingcatalog.h"
#include <limits>
#include <memory>

// W62A private native handoff foundation. Deliberately NOT called by Studio
// or a UI yet: the paired W62B live continuation/dispatch/commit gates must
// be installed together before enabling this route. No source I/O, model
// call, recognition consent or native write grant is provided here.
namespace NormalDraftRoleHandoff {
namespace A=NormalDraftIntentProposal;
namespace P=SelectionIntentProposal;
namespace W=NormalDraftIntentWire;
namespace S=RoleCompositionSkeleton;
namespace R=RoleCompositionPlan;
namespace C=SourceUnderstandingCatalog;
namespace V=SourceRecognitionView;
inline const QString lineageKey="normalDraftRoleHandoffAtSend",space="normalDraftRoleHandoff/v1";
inline const QString mode="normal_draft_intent_v2",stage="await_recognition";
// Native callback must read current process-local state, never return
// captured expected values. W62B shall increment credential/route generation
// synchronously on every mutation (including same-event restore/ABA), and
// independently revalidate the live Session and no actual credential.
struct LiveState {bool current=false;quint64 ownerEpoch=0,credentialGeneration=0;};
using Current=std::function<LiveState()>;
inline bool live(const Current&f,quint64 epoch,quint64 generation){
    try{if(!f)return false;const auto state=f();
        return state.current&&state.ownerEpoch==epoch&&state.credentialGeneration==generation;}
    catch(...){return false;}
}
inline QString registryFingerprint(const QJsonObject&saved){
    // No credential value is ever retained or hashed. A registry row that
    // reports a credential, even malformed credential metadata, is denied.
    if(saved.isEmpty()||saved.contains("apiKey")||
       !SourceUnderstandingPlan::falseOrUnset(saved.value("hasKey"))||saved.value("authMode")=="official")return {};
    return C::hash(saved);
}

// Only validate a supported, expressly displayed local policy. This is
// not a model result or an edit authority; the UI must independently bind
// these exact values to the native one-use confirmation. Range/delegated
// total, arbitrary offsets and unsupported goals are held for a later
// product tranche rather than silently normalizing them.
inline bool policyValid(const QJsonObject&basis,const QJsonObject&policy,const QJsonObject&doc){
    const auto candidate=basis.value("candidate").toObject(),intent=candidate.value("goal").toObject(),
        duration=candidate.value("duration").toObject(),total=policy.value("total").toObject();
    if(!W::W::keys(policy,{"candidateHash","total","minSlots","maxSlots","goal","taste"})||
       policy.value("candidateHash")!=basis.value("candidateHash")||
       !S::delegatedGoal(policy.value("goal"))||!policy.value("taste").isString()||
       !S::tasteKinds.contains(policy.value("taste").toString())||
       (intent.value("pace")!="delegated"&&intent.value("pace")!=policy.value("taste")))return false;
    const auto min=R::integer(policy.value("minSlots"),1,S::maxDelegatedSlots),
        max=R::integer(policy.value("maxSlots"),1,S::maxDelegatedSlots);
    if(min<1||max<min)return false;
    const auto purpose=intent.value("purpose").toString(),priority=intent.value("visualPriority").toString(),
        goal=policy.value("goal").toString();
    const QHash<QString,QString> priorities{{"movement","prioritize visible movement"},{"wide","prioritize visible wide environments"},
        {"detail","prioritize visible close details"},{"people","prioritize visible human activities"},
        {"scene_contrast","prioritize contrasting scenes"},{"coherence","prefer coherent visual sequence"}};
    if(purpose!="coherent_sequence"&&purpose!="visual_contrast")return false;
    if(priority!="delegated"&&priorities.value(priority)!=goal)return false;
    if(purpose=="visual_contrast"&&goal!="prioritize contrasting scenes")return false;
    if(purpose=="coherent_sequence"&&(priority=="delegated"||priority=="coherence")&&goal!="prefer coherent visual sequence")return false;

    // Alias/domain closure is independently rechecked here, and again by B
    // against current actual receipts. Only exact whole-imported scope;
    // unused audio/caption or unknown imported rows never broaden consent.
    const auto selected=basis.value("selected").toArray();const auto aliases=basis.value("aliases").toObject();
    if(selected.isEmpty()||selected.size()>W::W::maxSources||aliases.size()!=selected.size())return false;
    QHash<QString,QJsonObject> rows;QSet<QString> imported,chosen,aliasIds,used;
    for(auto v:doc.value("assets").toArray()){
        const auto row=v.toObject();const auto kind=row.value("kind").toString(),id=row.value("id").toString();
        if(id.isEmpty()||rows.contains(id))return false;
        rows[id]=row;
        if(Edit::isImportedAsset(row)){
            if(!P::eligible(row)||!S::optionalImportedRow(row,kind))return false;
            imported.insert(id);
        }
    }
    for(auto v:selected){const auto id=v.toString();if(!v.isString()||!imported.contains(id)||chosen.contains(id))return false;chosen.insert(id);}
    if(chosen!=imported)return false;
    W::Shape shape;shape.turn=candidate.value("turn").toString();
    for(auto it=aliases.constBegin();it!=aliases.constEnd();++it){
        const auto id=it.value().toString(),kind=rows.value(id).value("kind").toString();
        if(!W::W::alias(it.key(),u'S')||!it.value().isString()||!chosen.contains(id)||aliasIds.contains(id))return false;
        aliasIds.insert(id);shape.kinds[it.key()]=kind;
        shape.durations[it.key()]=kind=="subtitle"?0:R::integer(rows.value(id).value("durationMs"),1,R::maxMediaMs);
        if(kind!="subtitle"&&shape.durations.value(it.key())<=0)return false;
    }
    if(aliasIds!=chosen||!W::candidate(shape,candidate)||candidate.value("kind")!="draft")return false;
    const auto use=[&](const QJsonValue&v,const QString&kind){
        const auto id=aliases.value(v.toString()).toString();if(shape.kinds.value(v.toString())!=kind||!chosen.contains(id)||used.contains(id))return QString{};
        used.insert(id);return id;
    };
    for(auto v:candidate.value("picture").toObject().value("sources").toArray())if(use(v,"video").isEmpty())return false;
    const int pictureCount=used.size();
    if(!pictureCount)return false;
    qint64 voiceMs=-1,longestAudio=0;
    for(auto kind:{QStringLiteral("voice"),QStringLiteral("music")}){
        const auto role=candidate.value(kind).toObject();
        if(role.value("state")=="none")continue;
        if(role.value("state")!="use"||role.value("placement")!="whole_at_zero")return false;
        const auto id=use(role.value("source"),"audio");if(id.isEmpty())return false;
        const auto ms=rows.value(id).value("durationMs").toInteger(-1);
        if(ms<=0)return false;if(kind=="voice")voiceMs=ms;longestAudio=qMax(longestAudio,ms);
    }
    const auto caption=candidate.value("captions").toObject();
    if(caption.value("state")=="use"){
        if(caption.value("placement")!="authored_clock_at_zero"||use(caption.value("source"),"subtitle").isEmpty())return false;
    }else if(caption.value("state")!="none")return false;
    if(used!=chosen||used.size()<=pictureCount)return false;

    // Bin duration is only a shape constraint here. The actual source
    // clock, duration and authored cue bounds remain unqualified until
    // native recognition and B's real receipt/held-byte checks.
    qint64 ms=-1;
    if(duration.value("mode")=="fixed"&&R::keys(total,{"mode","ms"})&&total.value("mode")=="fixed"&&
       total.value("ms")==duration.value("minMs")&&total.value("ms")==duration.value("maxMs"))
        ms=R::integer(total.value("ms"),250,W::maxTimelineMs);
    else if(duration.value("mode")=="voice_end"&&R::keys(total,{"mode"})&&total.value("mode")=="voice_end"&&voiceMs>0)ms=voiceMs;
    return ms>0&&ms<=W::maxTimelineMs&&ms>=min*S::minDelegatedSegmentMs&&longestAudio<=ms;
}

class Prepared;
class LiveLease final {
    friend class Prepared;
    QJsonObject lease_;
    explicit LiveLease(QJsonObject lease):lease_(std::move(lease)){}
public:
    LiveLease(const LiveLease&)=delete;LiveLease&operator=(const LiveLease&)=delete;
    QJsonObject take(){auto out=std::move(lease_);lease_={};return out;}
};

class Prepared final {
    QJsonObject before_,owner_,job_,claim_,attempt_,basis_,policy_,snapshot_,descriptors_,nextOwner_,nextJob_,lineage_,lease_;
    QString registryHash_;
    quint64 priorEpoch_=0,credentialGeneration_=0;
    bool consumed_=false;
    Prepared()=default;
    bool rowsCurrent(Store&db,const Current&current)const{
        if(!live(current,priorEpoch_,credentialGeneration_))return false;
        const auto registry=db.get("connections",job_.value("connectionId").toString());
        if(registryFingerprint(registry)!=registryHash_)return false;
        const auto id=job_.value("id").toString(),pid=job_.value("projectId").toString(),mid=owner_.value("id").toString();
        for(auto v:db.activeJobHeads()){
            const auto head=v.toObject();if(head.value("id")!=id&&(head.value("projectId")==pid||head.value("scope")==pid))return false;
        }
        for(auto v:db.activeMessages(pid))if(v.toObject().value("id")!=mid)return false;
        if(db.get("paused",pid).value("value").toBool()||!db.list("attachment/"+pid).isEmpty())return false;
        return db.get("documents",pid)==before_&&db.get("jobs",id)==job_&&db.get("chat/"+pid,mid)==owner_&&
            db.get(P::space,"job/"+id)==claim_&&db.get(P::space,"owner/"+mid)==claim_&&
            db.get(P::space,"attempt/"+id)==attempt_&&db.get(P::space,"terminal/"+id).isEmpty()&&
            !db.applied("dialogue-terminal/"+id)&&db.get(space,id).isEmpty()&&!db.hasRoundEdits(pid,id)&&
            live(current,priorEpoch_,credentialGeneration_);
    }
public:
    Prepared(const Prepared&)=delete;Prepared&operator=(const Prepared&)=delete;
    // The native caller must have consumed the live Session::confirm token
    // from the actual reviewed user action. This helper cannot authenticate
    // that action by itself; it deliberately remains private/unwired.
    static std::unique_ptr<Prepared> freeze(Store&db,const QJsonObject&basis,const QJsonObject&policy,
        const QJsonObject&doc,const QJsonObject&job,const QJsonObject&owner,const QJsonObject&claim,const QJsonObject&attempt,
        const QJsonObject&config,const QJsonObject&snapshot,quint64 priorEpoch,quint64 credentialGeneration,const Current&current){
        if(!credentialGeneration||!live(current,priorEpoch,credentialGeneration)||priorEpoch==std::numeric_limits<quint64>::max()||
           !W::W::keys(basis,{"version","state","project","owner","job","revision","beforeHash","ownerHash","scopePolicy","selected",
               "scopeHash","routeHash","candidateHash","candidate","aliases","writeAuthority","sourceEvidence","recognitionRequired"})||
           basis.value("version")!=2||basis.value("state")!="confirmed_intent_only"||basis.value("writeAuthority")!=false||
           basis.value("scopePolicy")!="whole_imported"||basis.value("sourceEvidence")!="not_qualified"||basis.value("recognitionRequired")!=true||
           basis.value("candidateHash")!=ScopeEvidence::snapshotHash(basis.value("candidate").toObject())||
           basis.value("scopeHash")!=ScopeEvidence::snapshotHash(QJsonObject{{"selected",basis.value("selected")}})||
           !SourceUnderstandingPlan::emptyDraft(doc)||!policyValid(basis,policy,doc))return {};
        const auto pid=basis.value("project").toString(),mid=basis.value("owner").toString(),id=basis.value("job").toString();
        const auto transport=P::transport(config);
        if(config.contains("apiKey")&&!config.value("apiKey").toString().isEmpty())return {};
        for(auto key:{"manager","batch","manualTechnical","exportOnly","exportOnlyIntent","savedTimelineEdit","verifiedEditing",
                      "timelineRebuild","checkingCompletion","nameFromContent","sourceStudy","manualContinuation","analysisOnly","wantsExport"}){
            if(!SourceUnderstandingPlan::falseOrUnset(job.value(key))||!SourceUnderstandingPlan::falseOrUnset(owner.value(key)))return {};
        }
        for(auto key:{"guides","handling","acceptedGuides","attachments","sourcePaths","verifiedSteps"}){
            if(!SourceUnderstandingPlan::optionalEmptyArray(job.value(key))||!SourceUnderstandingPlan::optionalEmptyArray(owner.value(key)))return {};
        }
        const auto proof=job.value("ownerProjectRoute").toObject();
        const auto routeDecision=ProjectRoute::resolve(owner.value("text").toString(),pid,db.list("projects"));
        if(!W::W::keys(proof,{"version","origin","target","turnId","rawHash","effectiveHash","switched","targetRevision"})||
           proof.value("version")!=1||proof.value("origin")!=pid||proof.value("target")!=pid||proof.value("turnId")!=mid||
           proof.value("switched")!=false||proof.value("targetRevision")!=doc.value("revision")||
           owner.contains("projectRouteRawText")||job.contains("projectRouteRawText")||
           routeDecision.state!=ProjectRoute::State::Active||routeDecision.target!=pid||routeDecision.effective!=owner.value("text").toString()||
           !routeDecision.contextOperands.isEmpty()||proof!=ProjectRoute::certificate(routeDecision,pid,mid,owner.value("text").toString(),doc)||
           !ProjectRoute::messageValid(db,pid,owner,true))return {};
        if(!C::id(pid)||!C::id(mid)||!C::id(id)||mid==id||doc.value("id")!=pid||doc.value("revision")!=basis.value("revision")||
           basis.value("beforeHash")!=ScopeEvidence::snapshotHash(doc)||transport.isEmpty()||
           basis.value("routeHash")!=ScopeEvidence::snapshotHash(transport)||
           !W::W::keys(claim,{"version","mode","writeAuthority","project","owner","job","revision","snapshotHash","ownerHash",
               "scopeHash","projectRouteHash","epoch","projectedTextHash"})||
           claim.value("version")!=2||claim.value("mode")!="normal_draft_intent"||claim.value("writeAuthority")!=false||
           claim.value("project")!=pid||claim.value("owner")!=mid||claim.value("job")!=id||
           claim.value("revision")!=basis.value("revision")||claim.value("snapshotHash")!=basis.value("beforeHash")||
           claim.value("scopeHash")!=basis.value("scopeHash")||claim.value("ownerHash")!=basis.value("ownerHash")||
           claim.value("epoch")!=QString::number(priorEpoch)||claim.value("projectedTextHash")!=basis.value("ownerHash")||
           !W::W::keys(attempt,{"version","claim","state","payloadHash"})||attempt.value("version")!=2||
           attempt.value("state")!="dispatched"||attempt.value("claim")!=claim||!C::fingerprint(attempt.value("payloadHash").toString())||
           owner.value("id")!=mid||owner.value("role")!="user"||owner.value("status")!="done"||
           job.value("id")!=id||job.value("scope")!=pid||job.value("projectId")!=pid||job.value("messageId")!=mid||
           job.value("status")!="awaiting_input"||job.value("stage")!="readonly_intent_review"||job.value("authorityMode")!=P::mode||
           job.value("requiresTimelineEdit")!=false||job.value("adviceOnly")!=true||job.value("wantsExport")!=false||
           job.value("readonlyIntentNoWrite")!=true||job.value("outcomeVerified")==true||job.value("savedTimelineEdit")==true||
           !job.value("commands").isArray()||!job.value("commands").toArray().isEmpty()||
           job.value(P::claimKey)!=claim||owner.value(P::claimKey)!=claim||
           job.value("prompt")!=owner.value("text")||ScopeEvidence::promptHash(owner.value("text").toString())!=basis.value("ownerHash")||
           owner.value("ownerProjectRoute")!=job.value("ownerProjectRoute")||
           ScopeEvidence::snapshotHash(job.value("ownerProjectRoute").toObject())!=claim.value("projectRouteHash")||
           !ProjectRoute::jobValid(db,job)||owner.value("connectionId")!=job.value("connectionId")||
           owner.value("requestedModel")!=job.value("requestedModel")||job.value("requestedModel")!=transport.value("model")||
           OwnerAuthorityExclusive::family(job,owner)!=OwnerAuthorityExclusive::Family::None||
           OwnerAuthorityExclusive::any(job,owner,{A::marker,lineageKey,"sourceComposeContinuationVersion","sourceUnderstandingQueue",
               "typedIntentKey","creativeIntentKey","retryBinding","scopeAtSend","recognizedCreativeOwner","ordinaryWholeSubmissionConsent",
               "providerWholeScopeAtSend","sourceUnderstandingPlanAtSend","currentTimelineEvidenceAtSend","recognizedMaterialReadAtSend",
                "finiteTimingAtSend","finiteArtifactAtSend","standardConsultationAtSend","legacyCompoundOwnerGrant",
               "standardCompoundAtSend","sourceUnderstandingMultiRoleGrant","sourceUnderstandingMultiRoleCommitGrant",
               "roleSkeletonAuthority","roleSkeletonAccepted","roleCompositionV2OwnerGrant","mixedCompositionVersion","directMixedOwnerProof",
               "homeChildBasis","homePrivateStageV2","reviewRevision","exportDocument","planFeedback","sourceClock16Receipt",
               "recognizedCreativeSelectionHash","recognizedCreativeReviewHash","detachedGuidance","draftWriteReceipt"})||
           !SourceUnderstandingPlan::optionalEmptyArray(job.value("attachments"))||
           !SourceUnderstandingPlan::optionalEmptyArray(owner.value("attachments")))return {};

        const auto descriptors=V::descriptors(doc),consent=snapshot.value("consent").toObject();
        QStringList selected;for(auto v:basis.value("selected").toArray())selected.append(v.toString());selected.sort();
        if(descriptors.isEmpty()||descriptors.keys()!=selected||snapshot.value("project")!=pid||
           snapshot.value("revision")!=doc.value("revision")||snapshot.value("basis")!=C::ownerBasisFor(doc)||
           snapshot.value("queue")!=""||!C::consentValid(consent)||consent.value("version")!=2||
           consent.value("remoteVisual")!=true||consent.value("localSpeech")!=true)return {};
        // Only loopback for the current preview tranche; this does not
        // authorize reading/POSTing sources. A later separate user action
        // must approve the actual native recognition snapshot and stamps.
        const auto recognitionRoute=snapshot.value("route").toObject();
        auto saved=db.get("connections",job.value("connectionId").toString());
        const auto registryHash=registryFingerprint(saved);
        if(registryHash.isEmpty())return {};
        saved["model"]=job.value("requestedModel");
        if(P::transport(saved)!=transport||SourceUnderstandingPlanProof::recognitionRoute(saved,job.value("requestedModel").toString())!=recognitionRoute||
           recognitionRoute.isEmpty()||consent.value("configurationFingerprint")!=C::hash(recognitionRoute)||
           recognitionRoute.value("connectionId")!=job.value("connectionId")||
           recognitionRoute.value("selectedModel")!=transport.value("model")||recognitionRoute.value("kind")!="api"||
           recognitionRoute.value("authMode")=="official"||recognitionRoute.value("visionModel").toString().isEmpty())return {};
        const auto endpoint=recognitionRoute.value("endpoint").toString();
        if(endpoint!=transport.value("endpoint").toString()||!endpoint.startsWith("http://127.0.0.1:"))return {};

        auto out=std::unique_ptr<Prepared>(new Prepared);
        out->before_=doc;out->owner_=owner;out->job_=job;out->claim_=claim;out->attempt_=attempt;out->basis_=basis;
        out->policy_=policy;out->snapshot_=snapshot;out->descriptors_=descriptors;
        out->registryHash_=registryHash;out->priorEpoch_=priorEpoch;out->credentialGeneration_=credentialGeneration;
        const auto epoch=QString::number(priorEpoch+1);
        out->lineage_={{"version",1},{"state","await_recognition"},{"project",pid},{"owner",mid},{"job",id},{"epoch",epoch},
            {"basisHash",C::hash(basis)},{"claimHash",C::hash(claim)},{"attemptHash",C::hash(attempt)},
            {"registryHash",registryHash},{"credentialGeneration",QString::number(credentialGeneration)},{"priorEpoch",QString::number(priorEpoch)},
            {"policyHash",C::hash(policy)},{"snapshotHash",C::hash(snapshot)},{"documentHash",ScopeEvidence::snapshotHash(doc)}};
        out->nextOwner_=owner;out->nextJob_=job;
        out->nextOwner_[A::marker]=basis;out->nextJob_[A::marker]=basis;
        out->nextOwner_[lineageKey]=out->lineage_;out->nextJob_[lineageKey]=out->lineage_;
        out->nextJob_["status"]="awaiting_input";out->nextJob_["stage"]=stage;out->nextJob_["phase"]="等待素材识别授权";
        out->nextJob_["authorityMode"]=mode;out->nextJob_["requiresTimelineEdit"]=true;out->nextJob_["adviceOnly"]=false;
        out->nextJob_["analysisOnly"]=false;out->nextJob_["wantsExport"]=false;out->nextJob_["sourceComposeContinuationVersion"]=1;
        out->nextJob_.remove("readonlyIntentNoWrite");out->nextJob_.remove("reply");
        auto identity=out->nextOwner_;identity.remove("status");
        out->lease_={{"project",pid},{"job",id},{"owner",mid},{"ownerIdentity",identity},{"prompt",owner.value("text")},
            {"documentHash",ScopeEvidence::snapshotHash(doc)},{"snapshot",snapshot},{"descriptors",descriptors},
            {"normalHandoff",out->lineage_},{"normalBasis",basis},{"normalPolicy",policy},
            {"committedJob",out->nextJob_},{"committedOwner",out->nextOwner_}};
        if(!out->rowsCurrent(db,current))return {};
        return out;
    }
    // One-way native state change, still NOT source authorization. Must be
    // called only by the same live host with monotonic epoch and RAM lease
    // publication in the same non-reentrant event turn, AFTER W62B exists.
    // No public method reconstructs this from the persisted record.
    QJsonObject commit(Store&db,const Current&current){
        if(consumed_)return {};consumed_=true;
        if(!rowsCurrent(db,current))return {};
        const auto id=job_.value("id").toString(),pid=job_.value("projectId").toString(),mid=owner_.value("id").toString();
        try{db.transaction([&]{
            require(rowsCurrent(db,current),"素材规划授权已变化");
            db.put(space,id,lineage_);
            db.put("chat/"+pid,mid,nextOwner_);
            db.put("jobs",id,nextJob_);
            auto head=jobSummary(nextJob_);head.remove(A::marker);head.remove(lineageKey);db.put("jobHeads",id,head);
        });}catch(...){return {};}
        return lease_;
    }
    // The new native continuation can only adopt this process-local token.
    // The original isolated A contract can still inspect commit() results;
    // those serializable rows cannot construct a LiveLease.
    std::unique_ptr<LiveLease> commitForContinuation(Store&db,const Current&current){
        auto lease=commit(db,current);
        return lease.isEmpty()?nullptr:std::unique_ptr<LiveLease>(new LiveLease(std::move(lease)));
    }
};
} // namespace NormalDraftRoleHandoff
