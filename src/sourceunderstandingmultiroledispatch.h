#pragma once
#include "sourceunderstandingplanproof.h"
#include "core/sourceunderstandingmultirole.h"

// Private host/worker transport contract. No normal job entry is enabled here.
// The caller obtains explicit typed native user selection and destination
// approval before persisting this narrow grant; never infer it from a prompt.
namespace SourceUnderstandingMultiRoleDispatch {
namespace M=SourceUnderstandingMultiRole;
namespace P=UnderstandingProviderProjection;
namespace R=SourceUnderstandingPlanProof;
inline constexpr int version=1;
inline const QString selectionKey="sourceUnderstandingMultiRoleSelection";
inline const QString grantKey="sourceUnderstandingMultiRoleGrant";
inline const QString routeKey="sourceUnderstandingMultiRoleRoute";
inline QJsonObject selection(const M::Authority&a){
    auto s=M::identity(a);s.remove("job");s.remove("epoch");return s;
}
inline QJsonObject actualRoute(Store&db,const M::Authority&a){
    const auto owner=db.get("chat/"+a.project,a.owner),job=db.get("jobs",a.job);
    const auto cid=owner["connectionId"].toString(),model=owner["requestedModel"].toString();
    if(cid.isEmpty()||model.isEmpty()||owner["connectionId"]!=job["connectionId"]||
       owner["requestedModel"]!=job["requestedModel"])return {};
    const auto approved=R::route(db.get("connections",cid),model);
    return approved.isEmpty()||owner[routeKey]!=approved?QJsonObject{}:approved;
}
// Native owner entry only. Before this call, the explicit typed selection
// action must have stored selection(a) and the approved route on the user
// row, not a model chat row or an analysis queue. The host checks that the
// literal action matches user intent; no natural-language inference here.
// Caller owns transaction and MUST let StoreError roll back if thrown.
inline bool persistExplicitGrant(Store&db,const M::Authority&a,const std::function<bool()>&nativeApproval){
    if(!db.writeTransactionActive()||!nativeApproval||!nativeApproval()||!M::validTrackProfile(a))return false;
    const auto grant=M::identity(a);
    if(grant.isEmpty())return false;
    const auto savedOwner=db.get("chat/"+a.project,a.owner),savedJob=db.get("jobs",a.job);
    const auto&owner=savedOwner;const auto&job=savedJob;
    const auto doc=M::C::actualDocument(db,a.project,a.revision),route=actualRoute(db,a);
    if(doc.isEmpty()||!M::B::emptyDraft(doc)||ScopeEvidence::snapshotHash(doc)!=a.documentHash||
       owner["id"]!=a.owner||owner["role"]!="user"||owner[selectionKey]!=selection(a)||route.isEmpty()||
       (!a.goal.isEmpty()&&R::privatePrompt(a.goal,doc))||
       !M::B::falseOrUnset(owner["analysisOnly"])||!M::B::falseOrUnset(owner["adviceOnly"])||
       job["id"]!=a.job||job["messageId"]!=a.owner||job["projectId"]!=a.project||job["scope"]!=a.project||
       job["stage"]!="plan"||job["status"]!="running"||job["requiresTimelineEdit"]!=true||
       !M::B::falseOrUnset(job["analysisOnly"])||!M::B::falseOrUnset(job["wantsExport"])||
       !M::B::falseOrUnset(job["adviceOnly"])||!M::B::falseOrUnset(job["manager"])||!M::B::falseOrUnset(job["batch"])||
       !M::B::optionalEmptyArray(job["commands"])||db.hasRoundEdits(a.project,a.job)||
       owner.contains(grantKey)||job.contains(grantKey))return false;
    auto ownerWithGrant=savedOwner,jobWithGrant=savedJob;
    ownerWithGrant[grantKey]=grant;jobWithGrant[grantKey]=grant;jobWithGrant[routeKey]=route;
    db.put("chat/"+a.project,a.owner,ownerWithGrant);db.put("jobs",a.job,jobWithGrant);
    if(!nativeApproval()||!M::validTrackProfile(a)||M::identity(a)!=grant||
       db.get("documents",a.project)!=doc||db.get("chat/"+a.project,a.owner)!=ownerWithGrant||
       db.get("jobs",a.job)!=jobWithGrant||actualRoute(db,a)!=route)throw StoreError("mixed owner grant changed");
    return true;
}
// Independently rebind current native owner/epoch/destination on each call;
// hostApproval includes route consent, active job/epoch and cancellation.
inline M::CurrentAuthority currentAuthority(Store&db,M::Authority a,std::function<bool()> hostApproval){
    return [&db,a=std::move(a),hostApproval=std::move(hostApproval)]()->std::optional<M::Authority>{
        if(!hostApproval||!hostApproval()||!M::validTrackProfile(a))return {};
        const auto grant=M::identity(a);
        if(grant.isEmpty())return {};
        const auto owner=db.get("chat/"+a.project,a.owner),job=db.get("jobs",a.job);
        const auto route=actualRoute(db,a);
        if(owner[selectionKey]!=selection(a)||owner[grantKey]!=grant||job[grantKey]!=grant||
           route.isEmpty()||job[routeKey]!=route||!hostApproval())return {};
        return a;
    };
}
class Dispatch {
    bool sent_=false,received_=false;
    QJsonObject route_;
public:
    Dispatch()=default;
    Dispatch(const Dispatch&)=delete;Dispatch&operator=(const Dispatch&)=delete;
    // Call immediately before launchWorker; no retry or fallback to the
    // broad/old planner. Only connection credentials and the bounded opaque
    // projection go to the helper; no native job ID in sessionId.
    QJsonObject request(Store&db,const M::Frozen&f,const QList<P::QualifiedSource>&proofs,
                        const QJsonObject&currentConnectionConfig){
        const auto a=f.authority();
        if(sent_||!a||a->ordinary||!a->ordinaryBatch.isEmpty()||!M::validTrackProfile(*a)||!f.current(db,proofs))return {};
        // The ordinary lane uses reviewed v2 data only. Reject here, before
        // serializing an empty projection into a non-empty "{}" v1 request.
        const auto payload=f.providerProjection();
        const auto roles=payload["roles"].toArray();
        if(!M::B::keys(payload,{"version","dispatch","writeAuthority","videos","roles","scope","purpose"})||
           payload["version"]!=version||payload["writeAuthority"]!=false||
           payload["scope"]!="explicit_roles_no_association"||
           payload["purpose"].toObject()["kind"]!="compose_picture_to_paired_roles"||
           roles.size()!=2||roles.at(0).toObject()["role"]!="external_audio"||
           roles.at(1).toObject()["role"]!="authored_caption")return {};
        const auto owner=db.get("chat/"+a->project,a->owner),job=db.get("jobs",a->job),route=actualRoute(db,*a);
        if(owner[selectionKey]!=selection(*a)||route.isEmpty()||job[routeKey]!=route||
           currentConnectionConfig["kind"]!="api"||currentConnectionConfig["authMode"]=="official"||
           currentConnectionConfig["id"]!=owner["connectionId"]||currentConnectionConfig["endpoint"]!=route["endpoint"]||
           // Some host configs carry saved default model; the explicit
           // requested route/model remains authoritative, not that default.
           (!currentConnectionConfig["apiKey"].isUndefined()&&!currentConnectionConfig["apiKey"].isString()))return {};
        QJsonObject connection{{"kind","api"},{"endpoint",route["endpoint"]},{"model",route["model"]}};
        if(currentConnectionConfig["apiKey"].isString()){
            const auto key=currentConnectionConfig["apiKey"].toString();
            if(key.size()>4096||key.contains(QChar(0))||key.contains('\r')||key.contains('\n'))return {};
            connection["apiKey"]=key;
        }
        const auto bytes=QJsonDocument(payload).toJson(QJsonDocument::Compact);
        if(bytes.isEmpty()||bytes.size()>P::maxPayloadBytes||!f.current(db,proofs)||actualRoute(db,*a)!=route)return {};
        route_=route;sent_=true;
        return {{"op","sourceUnderstandingMultiRolePlan"},{"plannerRoute",route},{"connection",connection},
            {"sourceUnderstandingEnvelope",QJsonObject{{"version",version},{"payloadJson",QString::fromUtf8(bytes)},
                {"sha256",QString::fromLatin1(QCryptographicHash::hash(bytes,QCryptographicHash::Sha256).toHex())}}}};
    }
    // Keep the worker response string intact. Never parse/re-serialize the
    // model object in the helper transport before Frozen's strict parser.
    // Usage must be limited to numeric counts and the actual selected model.
    QByteArray rawCandidate(Store&db,const M::Frozen&f,const QJsonObject&result){
        if(!sent_||received_)return {};received_=true;
        const auto a=f.authority();if(!a||a->ordinary||!a->ordinaryBatch.isEmpty()||!M::validTrackProfile(*a)||
           actualRoute(db,*a)!=route_||
           !M::B::keys(result,{"rawCandidate","usage"})||!result["rawCandidate"].isString()||!result["usage"].isObject())return {};
        const auto usage=result["usage"].toObject();
        if(!M::B::keys(usage,{"provider","model","remoteRequests"},{"input","output","cached"})||
           usage["provider"]!="api"||usage["model"]!=route_["model"]||usage["remoteRequests"]!=1)return {};
        for(auto k:{"input","output","cached"})if(usage.contains(k)&&!M::T::integer(usage[k],0,1000000000))return {};
        const auto bytes=result["rawCandidate"].toString().toUtf8();
        return bytes.isEmpty()||bytes.size()>M::B::maxCandidateBytes?QByteArray{}:bytes;
    }
};
}
