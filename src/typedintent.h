#pragma once
#include <QJsonObject>
#include <QJsonArray>
#include <QString>
// Host-owned, bounded intent verification. Proposal-only snapshots grant no
// write authority. Untrusted original-text evidence may help interpret a
// candidate, but actual target, range and protection proofs remain host-owned.
namespace TypedIntent {
bool enabled();
bool structuredEnabled();
// Experimental send-time admission. Non-Legacy routes must not fall
// through to a generic full-film plan when exact scope cannot be resolved.
enum class FiniteRoute { Legacy, Edit, ReadOnly, NoWrite, WholeCandidate, Clarify };
bool ownerRouteEnabled();
bool finiteAuthorityEnabled();
FiniteRoute finiteRoute(const QString &prompt);
bool mightPropose(const QString &prompt);
bool readOnlyRequest(const QString &prompt);
// A question about actual sights, sounds or spoken content requires real
// observations; a document-state/how-to question does not require decoding.
bool readNeedsContent(const QString &prompt);
// Only a current read-only request for actual visible text can receive uncertain OCR.
bool readNeedsVisualText(const QString &prompt);
bool mightHandle(const QString &prompt);
bool needsPriorTarget(const QString &prompt);
bool explicitEditedReference(const QString &prompt);
bool exceedsClipCap(const QJsonObject &document);
QJsonObject freeze(const QString &prompt,const QJsonObject &document,const QString &turn,
                   const QJsonArray &selected,qint64 playhead,const QString &priorTarget={},bool propose=false,
                   const QJsonObject &candidate={},const QJsonArray &evidence={});
// Read-only, host-owned preview validation. Its result authorizes a scratch
// document only; the UI confirmation path must revalidate the exact candidate.
QJsonObject prepareProposalPreview(const QJsonObject &basis,const QJsonObject &candidate,const QJsonArray &evidence);
QString fingerprint(const QJsonObject &document);
// Completed, transaction-backed single-target reference only. A fresh turn
// still requires its own Guard, current source evidence and revision CAS.
QJsonObject verifiedReferenceAnchor(const QJsonObject &job,const QJsonObject &basis,
                                    const QJsonObject &journal,const QJsonObject &current);
QString resolveVerifiedReferenceAnchor(const QJsonObject &job,const QJsonObject &basis,
                                      const QJsonObject &journal,const QJsonObject &current);
QJsonObject appliedProposalReference(const QJsonObject &job,const QJsonObject &record,
                                     const QJsonObject &receipt,const QJsonObject &current);
QString resolveAppliedProposalReference(const QJsonObject &job,const QJsonObject &record,
                                        const QJsonObject &receipt,const QJsonObject &current);
// Caller checks actual Store applied marker and scoped receipt for this job step.
QString resolveScopedReference(const QJsonObject &job,const QJsonObject &receipt,const QJsonObject &current);
QJsonObject request(const QJsonObject &basis,const QJsonObject &intent,const QJsonObject &action);
QJsonObject initialIntent(const QJsonObject &basis);
QJsonArray nativeCommands(const QJsonObject &validation);
bool matchesCommands(const QJsonArray &expected,const QJsonArray &actual);
QString reason(const QJsonObject &response);
}
