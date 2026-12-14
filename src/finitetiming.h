#pragma once
#include "typedproposalproof.h"
#include <QJsonObject>
#include <QJsonArray>
#include <QList>
class QObject;
class Store;

// Direct current-owner, local-only timing capability. Not a new model tool.
namespace FiniteTiming {
enum class Status { NotHandled, Invalid, Bound };
struct Parsed { Status status=Status::NotHandled; QJsonObject operation; };
Parsed parse(const QString &owner,const QJsonObject &doc);
bool enabled();
bool requested(const QJsonObject &jobOrMessage);
QJsonObject freeze(QObject *,const QJsonObject &owner,const QJsonObject &doc,const QString &jobId,quint64 epoch);
QString step(const QJsonObject &job);
QJsonObject command(const QJsonObject &job); // private sentinel + exact owner operation, stepId present
QString receiptSpace();
bool current(QObject *,const Store &,const QJsonObject &job,const QJsonObject &doc,quint64 epoch);
struct HashInput { QJsonArray descriptors; std::shared_ptr<ProposalSourceProof::Monitor> monitor; };
struct HeldSet { QJsonArray descriptors,proof; QList<std::shared_ptr<ProposalSourceProof::LiveFile>> files; bool valid=false; };
HashInput beginHash(QObject *,const Store &,const QJsonObject &job,const QJsonObject &doc,quint64 epoch);
HeldSet hash(HashInput input);
bool acceptHash(QObject *,const Store &,const QJsonObject &job,const QJsonObject &doc,quint64 epoch,const HeldSet &set,const std::shared_ptr<ProposalSourceProof::Monitor>&);
bool inFlight(QObject *,const QJsonObject &job);
HeldSet consume(QObject *,const Store &,const QJsonObject &job,const QJsonObject &doc,quint64 epoch);
bool heldCurrent(const HeldSet &set);
void revoke(const QJsonObject &jobOrMessage);
void revokeForStudio(QObject *);
QJsonObject shadow(const QJsonObject &job,const QJsonObject &doc);
QJsonObject receipt(const Store &,const QJsonObject &job,const QJsonObject &before,const QJsonObject &after,const QJsonArray &patch);
bool committed(const Store &,const QJsonObject &job);
}
