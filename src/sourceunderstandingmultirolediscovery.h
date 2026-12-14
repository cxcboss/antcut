#pragma once
#include "core/sourceunderstandingmultirole.h"
#include "typedproposalproof.h"
#include "wholemultirolecommit.h"
#include <QFuture>
#include <memory>

// Host-only discovery. No implicit role selection, provider dispatch, edit,
// or automatic cold recovery. All methods except the worker in verifyAsync
// are called on Store's owning thread. Callers must retain Store until all
// callbacks are discarded, monitor current job/epoch/route, and cancel Run
// when that lifecycle retires. A durable receipt is never a live grant.
namespace SourceUnderstandingMultiRoleDiscovery {
namespace M=SourceUnderstandingMultiRole;
namespace P=UnderstandingProviderProjection;
struct Run;
struct Verified;
struct Proofs {
    bool current=false;
    QList<P::QualifiedSource> videoProofs;
    M::LocalFreshness localFreshness;
    // Ordinary current-batch only. Exact receipt/raw/chunk/range projection,
    // host-private, never a provider envelope or a new recognition.
    M::OrdinarySlices ordinarySlices;
    // Same verified records + native held identity; no hashing or parsing.
    // Suitable for the pre-write transaction guard, not a fresh post-edit grant.
    M::LocalFreshness heldGuard;
    // Independent from original document revision: retain live runtime
    // permission/stamps across the actual native transaction and commit ACK.
    std::function<bool()> runtimeCurrent;
};
// The explicit current-project/current-queue selection may retrieve only
// two role receipt IDs before freezing a distinct native composition grant.
// No actual source bytes or role inference; only selected private receipt IDs and clock fields are returned.
bool queueReady(Store&,const QString&project,const QString&selectedQueue);
// Pure DB preflight for exactly two explicitly selected video roles plus
// one canonical PCM16 WAV and one authored SRT. The output includes private
// receipt IDs/clock only: use in the native admission, not QML or egress.
QJsonObject ordinaryRoleBasis(Store&,const QString&project,const QString&selectedQueue,
                              const QList<M::Video>&video,const QString&audio,const QString&subtitle);
// Separate, exact three-item selection. Never retry a failed paired basis
// through this entry. No subtitle identifier, clock or receipt is emitted.
QJsonObject ordinaryWavBasis(Store&,const QString&project,const QString&selectedQueue,
                             const QList<M::Video>&videos,const QString&audio);
QJsonObject localReceiptIds(Store&,const QString&project,const QString&selectedQueue,
                           const QString&audioAsset,const QString&subtitleAsset);
// Freeze exact persisted native editable owner/job Authority and selected
// current queue. Only the explicitly selected role assets are opened later.
// epoch 0 is valid. No proof is available until the worker is complete.
std::shared_ptr<Run> freeze(Store&,const QString&selectedQueue,const M::Authority&,
                            M::CurrentAuthority,const std::shared_ptr<ProposalSourceProof::Monitor>&monitor={});
void cancel(const std::shared_ptr<Run>&);
// Hash actual held originals and revalidate native local parser/window
// receipts; no ASR/probe/provider, Store access, or GUI on worker thread.
QFuture<std::shared_ptr<const Verified>> verifyAsync(const std::shared_ptr<Run>&);
// Recheck all frozen pointers/receipts/authority on Store's owning thread;
// returns a complete proof set or no usable callbacks at all.
Proofs bind(Store&,const std::shared_ptr<Run>&,const std::shared_ptr<const Verified>&);
// Exact verified immutable SRT byte snapshot; never accessible from an
// unverified run. Host-private data; caller must still enforce active proof.
QByteArray srtBytes(const std::shared_ptr<const Verified>&);
QString proofHash(const std::shared_ptr<const Verified>&);
std::shared_ptr<const WholeMultiroleCommit::HeldSources> nativeHeld(const std::shared_ptr<const Verified>&);
}
