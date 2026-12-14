#pragma once
#include "typedproposalproof.h"
#include <QJsonObject>
#include <QString>
class Store;
class QObject;

// A separate experimental freshness requirement only for an existing
// independently compiled finite native edit. It does not parse/grant edits.
namespace FiniteSourceFresh {
inline constexpr qint64 byteBudget=2LL*1024*1024*1024;
bool enabled();
// Standard claims are separately persisted and never depend on a later
// environment change. Explicit legacy pilot settings retain old diagnostics.
inline constexpr auto standardKey="standardSingleEditAtSend";
bool standardAvailable();
bool standardSyntax(const QString&prompt);
QJsonObject standardClaim(const QJsonObject&owner,const QJsonObject&doc);
bool standardCurrent(const Store&db,const QJsonObject&job,const QJsonObject&owner);

bool candidate(const QJsonObject&binding,const QJsonObject&doc);
bool required(const QJsonObject&ownerOrJob);
QJsonObject freeze(QObject*studio,const QJsonObject&owner,const QJsonObject&doc,bool localOwner);
void revoke(const QJsonObject&ownerOrJob);
void revokeForStudio(QObject*studio);
bool ownerCurrent(QObject*studio,const Store&db,const QJsonObject&job,const QJsonObject&doc);
QJsonObject claim(QObject*studio,const Store&db,const QJsonObject&job,const QJsonObject&doc,const QJsonObject&command);
QJsonObject bind(const Store&db,const QJsonObject&job,const QJsonObject&doc,const QJsonObject&command);
QJsonObject descriptor(const QJsonObject&binding);
bool matchesWorker(const QJsonObject&binding,const ProposalSourceProof::HeldHash&held,qint64 actualBytes);
QJsonObject receipt(const QJsonObject&binding,const QString&nonce);
bool receiptMatches(const Store&db,const QJsonObject&job,const QJsonObject&command,const QJsonObject&native);
}
