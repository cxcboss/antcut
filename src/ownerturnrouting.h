#pragma once
#include "turnexecutioncontract.h"

// The exact same owner disposition used by durable generic execution must
// precede any dedicated native role/mixed claim. A generic Unknown/Clarify
// is not itself a write grant or a general veto: a stronger affirmative,
// fully consumed exact native grammar can still independently qualify.
namespace OwnerTurnRouting {
inline bool blocksTimelineClaim(const QString&prompt,const TurnExecutionContract::Turn&stance){
    if(!ClauseCertificate::ownerArbitrationEnabled())return false;
    using K=TurnExecutionContract::Kind;
    if(stance.kind==K::Read||stance.kind==K::SourceRead||stance.kind==K::Hold)return true;
    if(EditRequest::exportOnly(prompt))return false;
    const auto clauses=ClauseCertificate::classify(prompt);
    if(clauses.complete)for(const auto&span:clauses.spans)
        if(span.act==ClauseCertificate::Act::GlobalHold)return true;
    return false;
}
}
