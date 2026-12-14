#pragma once
#include "normaldraftintentproposal.h"

// Pure private dispatch packet adapter. NO call site in product until the
// supervisor owns the native durable session, exact source scope, actual
// user's independent approved projected text and irreversible epoch check.
// The helper only verifies the packet's structural consistency. This is
// not an authentication token, write grant, or substitute for host lease.
namespace NormalDraftIntentDispatch {
inline QJsonObject packet(const QJsonObject&projection,const QString&approvedProjectedText,
                          const QJsonObject&document,const QJsonObject&job,const QJsonObject&configuration,
                          const NormalDraftIntentProposal::Current&current){
    const auto live=[&](){try{return current&&current();}catch(...){return false;}};
    if(!live()||approvedProjectedText.isEmpty()||projection.value("intentText")!=approvedProjectedText||
       SelectionIntentProposal::privateIntent(approvedProjectedText,document)||
       ProviderOpaqueFinite::containsPrivateIdentity(projection,document))return {};
    const auto shape=NormalDraftIntentWire::inspect(projection);
    if(!shape||!shape.kinds.values().contains("video"))return {};
    const auto route=SelectionIntentProposal::transport(configuration);
    const auto envelope=ProviderRequest::envelope(projection);
    if(route.isEmpty()||!envelope||!ProviderFinalEgressGuard::validate(envelope.envelope,document,job).allowed()||!live())return {};
    const auto bytes=approvedProjectedText.toUtf8();
    QJsonObject approval{{"version",1},{"turn",shape.turn},{"payloadSha256",envelope.envelope.value("sha256")},
        {"projectedTextSha256",QString::fromLatin1(QCryptographicHash::hash(bytes,QCryptographicHash::Sha256).toHex())},
        {"writeAuthority",false}};
    QJsonObject plannerRoute{{"version",1},{"kind","api"},{"endpoint",route.value("endpoint")},{"model",route.value("model")}};
    return {{"op","normalDraftIntentProposal"},{"providerEnvelope",envelope.envelope},{"plannerRoute",plannerRoute},
        {"connection",route},{"projectionApproval",approval}};
}
}
