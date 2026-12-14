#pragma once
#include <QJsonObject>
#include <QStringList>

// Durable markers declare which one independently verified native route
// owns a turn. A missing/mixed marker is never a grant, and the union over
// owner+job (including null/orphan keys) must not select a competing worker.
namespace OwnerAuthorityExclusive {
enum class Family {None,Compound,RoleComposition,MixedComposition,Conflict};
inline bool any(const QJsonObject&job,const QJsonObject&owner,const QStringList&keys){
    for(const auto&key:keys)if(job.contains(key)||owner.contains(key))return true;
    return false;
}
inline bool semanticMarked(const QJsonObject&job,const QJsonObject&owner){
    return any(job,owner,{"roleSkeletonAuthority","roleSkeletonDestination","roleSkeletonAccepted"});
}
inline Family family(const QJsonObject&job,const QJsonObject&owner){
    const bool compound=any(job,owner,{"legacyCompoundOwnerGrant","standardCompoundAtSend"})||
        job.value("authorityMode")=="standard_local_exact_compound";
    const bool role=semanticMarked(job,owner)||any(job,owner,{"roleCompositionV2OwnerGrant"});
    const bool mixed=any(job,owner,{"mixedCompositionVersion","directMixedOwnerProof"});
    const bool recognizedCreative=any(job,owner,{"recognizedCreativeOwner","recognizedCreativeSelectionHash","recognizedCreativeReviewHash","ordinaryWholeSubmissionConsent"});
    if(int(compound)+int(role)+int(mixed)+int(recognizedCreative)>1)return Family::Conflict;
    return compound?Family::Compound:role?Family::RoleComposition:mixed?Family::MixedComposition:Family::None;
}
inline bool only(Family expected,const QJsonObject&job,const QJsonObject&owner){
    return family(job,owner)==expected;
}
}
