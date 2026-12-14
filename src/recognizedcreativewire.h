#pragma once
#include "recognizedcreativeowner.h"
#include "providerfinalegressguard.h"

// Production-shaped planner envelope. Cannot create permissions or start
// a worker. Caller must already hold the live recognized owner/source lease.
namespace RecognizedCreativeWire {
namespace K=RecognizedCreativeContract;
inline QJsonObject planner(const K::Frozen&frozen,const QJsonObject&certificate,const QJsonObject&owner,
                           const QJsonObject&document,const QJsonObject&job,const QJsonObject&route,
                           const QJsonObject&connection,const std::function<bool()>&live){
    if(!live||!live()||!frozen.frozen()||job.value("projectId")!=document.value("id")||
       job.value("messageId")!=owner.value("id")||job.value("scope")!=document.value("id")||
       job.value("status")!="running"||job.value("stage")!="plan"||
       job.value("wantsExport").toBool()||job.value("recognizedCreativeOwner")!=certificate||
       owner.value("recognizedCreativeOwner")!=certificate||
       !RecognizedCreativeOwner::current(certificate,owner,document,SourceUnderstandingCatalog::hash(route))||
       route.value("version")!=1||route.value("kind")!="api"||connection.value("kind")!="api"||
       route.value("endpoint")!=connection.value("endpoint")||route.value("model")!=connection.value("model"))return {};
    const auto payload=frozen.providerPayload();
    if(!frozen.matchesAuthority(certificate.value("hard").toObject(),certificate.value("brief").toObject())||
       payload.value("brief")!=certificate.value("brief")||connection.value("sessionId")!=payload.value("dispatch"))return {};
    const auto bytes=QJsonDocument(payload).toJson(QJsonDocument::Compact);
    const QJsonObject envelope{{"version",1},{"payloadJson",QString::fromUtf8(bytes)},
      {"sha256",QString::fromLatin1(QCryptographicHash::hash(bytes,QCryptographicHash::Sha256).toHex())}};
    if(bytes.isEmpty()||bytes.size()>UnderstandingProviderProjection::maxPayloadBytes||
       !ProviderFinalEgressGuard::validate(envelope,document,job).allowed()||!live())return {};
    return {{"op","recognizedCreativePlan"},{"sourceUnderstandingEnvelope",envelope},
        {"plannerRoute",route},{"connection",connection}};
}
}
