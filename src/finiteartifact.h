#pragma once
#include <QJsonObject>
#include <QJsonArray>
#include <QString>
class Store;
class QObject;

// Current-timeline literal generated label only. Owns no source observation,
// model/remote, generic write, new media, style or export authority.
namespace FiniteArtifact {
enum class Status { NotHandled, Invalid, Bound };
struct Parsed { Status status=Status::NotHandled; QJsonObject command; };
Parsed parse(const QString&owner,const QJsonObject&doc);
bool enabled();
bool requested(const QJsonObject&jobOrMessage);
QJsonObject freeze(QObject*studio,const QJsonObject&owner,const QJsonObject&doc,const QString&jobId,quint64 epoch);
bool current(QObject*studio,const Store&db,const QJsonObject&job,const QJsonObject&doc,quint64 epoch);
bool consume(QObject*studio,const Store&db,const QJsonObject&job,const QJsonObject&doc,quint64 epoch);
void revoke(const QJsonObject&jobOrMessage);
void revokeForStudio(QObject*studio);
QString step(const QJsonObject&job);
QJsonObject generatedRow(const QJsonObject&before,const QJsonObject&after,const QJsonObject&command,const QJsonArray&patch);
QString receiptSpace();
QJsonObject receipt(const Store&db,const QJsonObject&job,const QJsonObject&before,const QJsonObject&after,const QJsonArray&patch);
bool committed(const Store&db,const QJsonObject&job);
}
