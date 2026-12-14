#pragma once
#include <QJsonObject>
#include <QJsonArray>
#include <QString>
#include <QPair>
#include <functional>
class Store;

namespace CreativeAuthority {
inline constexpr qint64 sourceHashBudget=16LL*1024*1024*1024;
bool enabled();
// Scope decision is independent of a planner result. New file/attachment
// workflows are dispatched separately, retaining their existing behavior.
bool potentialWholeFilm(const QString&prompt);
bool ownerWholeCertified(const QString&,const QJsonObject&);
QPair<qint64,qint64> durationGoal(const QString&prompt);
bool studyOnlyEligible(const QString&prompt,const QJsonObject&document,bool selected);
bool qualifies(const QString&prompt,const QJsonObject&document,bool sourceStudy,bool explicitRebuild);
QJsonObject protection(const QString&prompt,const QJsonObject&document);
QJsonObject protection(const QString&prompt,const QJsonObject&document,bool speechMode);
// Off-thread and bounded. A missing observation can never authorize a cut.
QJsonObject auditSpeechMargins(const QJsonObject&basis,const std::function<bool()> &cancelled);
QJsonObject bindSpeechStudy(const Store&,const QJsonObject&basis,const QJsonArray&localRefs);
QString speechContractHash(const QJsonObject&basis);
bool speechStudyCurrent(const Store&,const QJsonObject&basis);

QJsonObject freeze(const QString&prompt,const QJsonObject&document,const QString&turn,bool clear,bool studyOnly=false,const QJsonObject &readScope={});
bool matches(const QJsonObject&basis,const QJsonObject&document,const QString&turn,const QString&prompt);
bool metadataCurrent(const QJsonObject &descriptors);
// Collect preserved original + actually generated/used draft file identities.
// This never grants import/path authority to the candidate.
QJsonObject publicationDescriptors(const QJsonObject&basis,const QJsonObject&original,const QJsonObject&draft,const QString&library);
bool proofMatches(const QJsonObject&initial,const QJsonObject&finalProof);
void verifyProtected(const QJsonObject&basis,const QJsonObject&original,const QJsonObject&draft);
QJsonObject providerRequest(const QJsonObject&request);
bool allowedCommand(const QString&type,bool exportAllowed);
}
