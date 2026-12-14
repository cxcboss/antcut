#pragma once
#include "rolecompositioncommit.h"
#include "rolecompositionheld.h"
#include <QFuture>
#include <memory>

// V2 exact local native source discovery. No model/egress or implicit
// source selection. Calls except the cancellable verifyAsync worker must
// run on Store's owning thread. Owner owns monitor and live lease.
namespace SourceUnderstandingMultiRoleDiscovery::RoleV2 {
struct Run;
struct Verified;
using Lease=std::function<bool()>;
// Input is a *locally owner-authorized* schedule plus independent owner/job/
// queue identities, with no sources, queueGeneration or derived cue facts.
// Qualify only the actually selected current recognized assets; append exact
// current receipt and cue summary. No source I/O, no writes, no authority
// derived from a provider response. Empty on stale/mismatched/unsupported.
QJsonObject qualify(Store&,const QJsonObject&draft);
std::shared_ptr<Run> freeze(Store&,const QJsonObject&grant,Lease,
    const std::shared_ptr<ProposalSourceProof::Monitor>&);
void cancel(const std::shared_ptr<Run>&);
QFuture<std::shared_ptr<const Verified>> verifyAsync(const std::shared_ptr<Run>&);
RoleCompositionCommit::Hooks bind(Store&,const std::shared_ptr<Run>&,const std::shared_ptr<const Verified>&);
}
