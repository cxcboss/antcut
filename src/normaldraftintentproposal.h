#pragma once
#include "normaldraftintentwire.h"
#include "selectionintentproposal.h"
#include "ownerauthorityexclusive.h"
#include "ownerturnrouting.h"
#include "retrybinding.h"
#include "core/localprojectintent.h"
#include "core/sourceunderstandingplan.h"
#include <memory>
#include <functional>

// Native RAM-only proposed session basis. No dispatcher, network, Store
// mutation, source recognition permission, timeline grant or product flag.
// Callers must own an actual host UI/chat action and approved literal scope;
// passing an arbitrary model result as a native owner permit is prohibited.
namespace NormalDraftIntentProposal {
namespace W=NormalDraftIntentWire;
namespace P=SelectionIntentProposal;
using Current=std::function<bool()>;
inline const QString marker="normalDraftIntentProposalAtSend";
inline bool exclusiveUnclaimed(const QJsonObject&job,const QJsonObject&owner){
    return OwnerAuthorityExclusive::family(job,owner)==OwnerAuthorityExclusive::Family::None&&
        !OwnerAuthorityExclusive::any(job,owner,{P::claimKey,marker,"sourceUnderstandingQueue","sourceComposeContinuationVersion",
            "typedIntentKey","creativeIntentKey","currentTimelineEvidenceAtSend","recognizedMaterialReadAtSend","retryBinding",
            "finiteTimingAtSend","finiteArtifactAtSend","scopeAtSend","recognizedCreativeOwner",
            "recognizedCreativeSelectionHash","recognizedCreativeReviewHash","ordinaryWholeSubmissionConsent","standardConsultationAtSend"});
}
enum class Phase{Empty,Prepared,AwaitingConfirmation,TerminalReadOnly,Cancelled,Confirmed};
class Session {
public:
    Session()=default;
    Session(const Session&)=delete;
    Session& operator=(const Session&)=delete;
    // Native caller independently supplies exact physical selection or
    // explicit whole-import set and lease. It does not come from the model.
    // This isolated local fixture passes the same raw text to the projection.
    // Existing privacy filters are deny guards, NOT a generic redactor. Any
    // future actual host must separately bind the exact owner-approved
    // projected text and original local owner turn before dispatch, with
    // irreversible native epoch + durable exclusive owner/job latch.
    bool prepare(const QString&raw,const QJsonObject&doc,const QString&project,const QString&owner,const QString&job,
                 const QString&scopePolicy,const QStringList&selected,const QJsonObject&configuration,const Current&ownerCurrent){
        if(phase_!=Phase::Empty)return false;
        phase_=Phase::Cancelled;
        if(!live(ownerCurrent)||project.isEmpty()||owner.isEmpty()||job.isEmpty()||
           owner==job||doc.value("id")!=project||!SelectionIntentWire::number(doc.value("revision"),0,9007199254740990LL)||
           !SourceUnderstandingPlan::emptyDraft(doc)||
           raw.trimmed()!=raw||raw.isEmpty()||(scopePolicy!="selected"&&scopePolicy!="whole_imported"))return false;
        const auto stance=TurnExecutionContract::inspect(raw);
        if(OwnerTurnRouting::blocksTimelineClaim(raw,stance)||EditRequest::exportOnly(raw)||LocalProjectIntent::parse(raw).matched||
           stance.kind==TurnExecutionContract::Kind::Hold||stance.kind==TurnExecutionContract::Kind::Read||
           stance.kind==TurnExecutionContract::Kind::SourceRead||RetryBinding::bare(raw)||RetryBinding::filmContinuation(raw))return false;
        const auto clauses=ClauseCertificate::classify(raw);
        if(clauses.complete)for(const auto&span:clauses.spans)
            if(span.act==ClauseCertificate::Act::GlobalHold||span.act==ClauseCertificate::Act::Deferred||span.act==ClauseCertificate::Act::QueryNow)return false;
        if(ProviderWholeScope::foreignActiveSource(raw))return false;
        QSet<QString> imported,chosen;
        if(!doc.value("assets").isArray())return false;
        for(auto v:doc.value("assets").toArray()){
            const auto a=v.toObject();if(!Edit::isImportedAsset(a))continue;
            const auto id=a.value("id").toString();
            if(id.isEmpty()||imported.contains(id))return false;
            imported.insert(id);
        }
        for(const auto&id:selected){if(!imported.contains(id)||chosen.contains(id))return false;chosen.insert(id);}
        if(scopePolicy=="whole_imported"&&chosen!=imported)return false;
        auto frozen=P::freeze(raw,doc,selected);
        auto wire=W::project(frozen.wire);
        if(!W::inspect(wire)||!W::inspect(wire).kinds.values().contains("video")||
           ProviderOpaqueFinite::containsPrivateIdentity(wire,doc))return false;
        const auto route=P::transport(configuration);
        if(route.isEmpty()||!live(ownerCurrent))return false;
        project_=project;owner_=owner;job_=job;raw_=raw;document_=doc;route_=route;scope_=scopePolicy;selected_=selected;
        frozen_=std::move(frozen);wire_=wire;phase_=Phase::Prepared;return true;
    }
    Phase phase()const{return phase_;}
    bool current(const QJsonObject&document,const QJsonObject&configuration,const Current&ownerCurrent) const{
        return live(ownerCurrent)&&document==document_&&!route_.isEmpty()&&P::transport(configuration)==route_;
    }
    // Exactly one read-only payload per native session. A failed handoff
    // cannot reopen it; replayed model results cannot replace its candidate.
    QJsonObject takeWire(const QJsonObject&document,const QJsonObject&configuration,const Current&ownerCurrent){
        if(phase_!=Phase::Prepared||sent_||!current(document,configuration,ownerCurrent)){cancel();return {};}
        sent_=true;return wire_;
    }
    bool consume(const QByteArray&response,const QJsonObject&document,const QJsonObject&configuration,const Current&ownerCurrent){
        if(phase_!=Phase::Prepared||!sent_||!current(document,configuration,ownerCurrent)){cancel();return false;}
        // Invalid/duplicate/malformed response terminates the session.
        phase_=Phase::Cancelled;
        if(response.isEmpty()||response.size()>SelectionIntentWire::maxBytes)return false;
        auto c=ProviderTurnAliasCodec::strictRaw(response);
        if(!W::candidate(W::inspect(wire_),c)||!current(document,configuration,ownerCurrent))return false;
        candidate_=c;
        if(c.value("kind")!="draft"){phase_=Phase::TerminalReadOnly;return true;}
        confirmation_=ProviderOpaqueFinite::randomAlias(u'T');
        if(!SelectionIntentWire::alias(confirmation_,u'T'))return false;
        phase_=Phase::AwaitingConfirmation;return true;
    }
    // Native LOCAL presentation only. Candidate retains opaque references;
    // current actual chosen row labels are read on the host. Never pass
    // this local presentation or the confirmation token to the provider.
    QJsonObject localReview(const QJsonObject&document,const QJsonObject&configuration,const Current&ownerCurrent) const{
        if((phase_!=Phase::AwaitingConfirmation&&phase_!=Phase::TerminalReadOnly)||!current(document,configuration,ownerCurrent))return {};
        QJsonObject labels;
        for(auto v:document_.value("assets").toArray()){
            const auto row=v.toObject();auto id=row.value("id").toString();
            for(auto it=frozen_.sourceByAlias.cbegin();it!=frozen_.sourceByAlias.cend();++it)
                if(it.value()==id)labels[it.key()]=row.value("name");
        }
        if(labels.size()!=frozen_.sourceByAlias.size())return {};
        return {{"candidate",candidate_},{"sourceLabels",labels},{"scope",scope_},
            {"requiresExplicitConfirmation",phase_==Phase::AwaitingConfirmation},
            {"confirmation",confirmation_},{"candidateHash",ScopeEvidence::snapshotHash(candidate_)},
            {"writeAuthority",false},{"sourceEvidence","not_qualified"}};
    }
    // Local non-authorizing preview. Never publish aliases or this basis to
    // UI/provider. A confirmed basis still requires consuming confirm().
    QJsonObject reviewBasis(const QJsonObject&document,const QJsonObject&config,const Current&live)const{
        if(phase_!=Phase::AwaitingConfirmation||!current(document,config,live))return {};
        const auto local=unconfirmedBasis();
        // Deliberately NOT a valid confirmed basis: no owner/job/route or
        // confirmed-state certificate until the actual create/read action.
        return {{"candidate",local.value("candidate")},{"candidateHash",local.value("candidateHash")},
            {"aliases",local.value("aliases")},{"selected",local.value("selected")}};
    }
    // Separate native user action; not a model field or arbitrary "yes"
    // injection. Caller must bind actual displayed owner/goal/project/job,
    // the exact candidate hash and scope, route & process-live state.
    // Returned basis is PRE-RECOGNITION ONLY. It authorizes no POST, source
    // read or native edit. A later host-owned route independently qualifies
    // actual source receipt/time and the user's final hard constraints.
    // A ranged/delegated total here stays unresolved until a separate
    // independently confirmed fixed/voice-end native clock is available.
    // The zero-start roles cannot be silently promoted to shifted B roles.
    QJsonObject confirm(const QString&token,const QString&candidateHash,bool nativeUserConfirmed,
                        const QJsonObject&document,const QJsonObject&configuration,const Current&ownerCurrent){
        if(phase_!=Phase::AwaitingConfirmation||!nativeUserConfirmed||token!=confirmation_||
           !SelectionIntentWire::alias(token,u'T')||candidateHash!=ScopeEvidence::snapshotHash(candidate_)||
           !current(document,configuration,ownerCurrent)){cancel();return {};}
        const auto basis=unconfirmedBasis();
        phase_=Phase::Confirmed;confirmation_.clear();return basis;
    }
    void cancel(){
        if(phase_==Phase::Confirmed)return;
        phase_=Phase::Cancelled;confirmation_.clear();candidate_={};wire_={};
    }
private:
    QJsonObject unconfirmedBasis()const{
        QJsonObject aliases;for(auto it=frozen_.sourceByAlias.cbegin();it!=frozen_.sourceByAlias.cend();++it)aliases[it.key()]=it.value();
        const auto claimed=QJsonArray::fromStringList(selected_);
        return {{"version",2},{"state","confirmed_intent_only"},{"project",project_},{"owner",owner_},{"job",job_},
            {"revision",document_.value("revision")},{"beforeHash",ScopeEvidence::snapshotHash(document_)},
            {"ownerHash",ScopeEvidence::promptHash(raw_)},{"scopePolicy",scope_},{"selected",claimed},
            {"scopeHash",ScopeEvidence::snapshotHash(QJsonObject{{"selected",claimed}})},
            {"routeHash",ScopeEvidence::snapshotHash(route_)},{"candidateHash",ScopeEvidence::snapshotHash(candidate_)},
            {"candidate",candidate_},{"aliases",aliases},{"writeAuthority",false},{"sourceEvidence","not_qualified"},
            {"recognitionRequired",true}};
    }
    static bool live(const Current&cb){try{return cb&&cb();}catch(...){return false;}}
    Phase phase_=Phase::Empty;bool sent_=false;
    QString project_,owner_,job_,raw_,scope_,confirmation_;QStringList selected_;
    QJsonObject document_,route_,wire_,candidate_;
    P::Frozen frozen_;
};
}
