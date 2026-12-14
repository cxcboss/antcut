#pragma once
#include "core/longsourcerecognition.h"
#include "sourceunderstandingplanproof.h"
#include "projectroute.h"
#include <optional>

// B1a host-private boundary only. No UI, dispatch, source reads, network,
// or recognition is reachable from this header in current product startup.
// Actual Studio owner action/worker will be a separately reviewed B1b.
namespace LongSourceNativeHost {
namespace L=LongSourceRecognition;
namespace C=SourceUnderstandingCatalog;
namespace P=SourceUnderstandingPlanProof;
namespace Probe=SourceProfileProbe;
namespace U=SourceUnderstanding;
inline constexpr int version=1;
inline const QString ownerField="longSourceNativeVersion",proofField="longSourceNativePreviewFingerprint",
    proofSpace="longSourceNative/v1/owner",pointerSpace="longSourceNative/v1/currentProject";
inline bool enabled(){return L::enabled()&&qEnvironmentVariableIntValue("ANTCUT_LONG_SOURCE_NATIVE_B1_ENABLE")==1;}
inline QJsonObject consent(const QJsonObject&route){
    if(route.isEmpty())return {};
    // Explicit modest B1 budget. One 660s source (22 x 30s) or a
    // bounded aggregate of <=24 chunks, no audio producer in this lane.
    const QJsonObject policy{{"version",1},{"kind","long_exact_partition_midpoint"},{"chunkMs",30000},
        {"sampleWindowMs",5000},{"maxAssetMs",660000},{"maxTotalSourceBytes",C::maxSourceBytes},
        {"maxEdge",448},{"quality",66},{"workers",1},{"decoderThreads",1}};
    const QJsonObject budget{{"assets",8},{"chunks",24},{"frames",144},{"remotePosts",96},
        {"sourceMs",720000},{"sourceBytes",C::maxSourceBytes}};
    return L::consent(policy,C::hash(route),budget,true,false,false);
}
struct Counts {int assets=0,chunks=0,frames=0,posts=0,unsupported=0;qint64 bytes=0,ms=0;};
inline bool inventoryValid(const QJsonObject&doc,const QJsonObject&inventory,const QJsonObject&longConsent,Counts&out){
    out={};if(!L::consentValid(longConsent)||C::ownerBasisFor(doc).isEmpty())return false;
    const auto policy=longConsent["policy"].toObject(),catalog=longConsent["catalogConsent"].toObject(),budget=catalog["budget"].toObject();
    if(catalog["remoteVisual"]!=true||catalog["localSpeech"]!=false)return false;
    QSet<QString> seen;int imported=0;
    for(auto v:doc["assets"].toArray()){
        const auto row=v.toObject();if(!Edit::isImportedAsset(row))continue;
        if(++imported>budget["assets"].toInteger())return false;
        if(row["kind"]!="video"){++out.unsupported;continue;}
        const auto id=row["id"].toString();const auto i=inventory[id].toObject();
        qint64 bytes,duration;
        if(!C::id(id)||seen.contains(id)||!C::exactKeys(i,{"rowHash","bytes","signature","stamp"})||
           i["rowHash"]!=C::hash(row)||!C::fingerprint(row["contentId"].toString())||
           !C::n(i["bytes"],bytes,budget["sourceBytes"].toInteger())||bytes<=0||
           !C::n(row["durationMs"],duration,policy["maxAssetMs"].toInteger())||duration<=0||
           !i["signature"].isString()||i["signature"].toString().isEmpty()||i["signature"].toString().size()>2048||
           !i["stamp"].isString()||i["stamp"].toString().isEmpty()||i["stamp"].toString().size()>2048)return false;
        if(out.bytes>budget["sourceBytes"].toInteger()-bytes||out.bytes>policy["maxTotalSourceBytes"].toInteger()-bytes||
           out.ms>budget["sourceMs"].toInteger()-duration)return false;
        out.bytes+=bytes;out.ms+=duration;++out.assets;seen.insert(id);
        const auto chunk=policy["chunkMs"].toInteger(),window=policy["sampleWindowMs"].toInteger();
        for(qint64 a=0;a<duration;a+=chunk){
            const auto n=(qMin(duration,a+chunk)-a-1)/window+1;
            ++out.chunks;out.frames+=int(n);out.posts+=2*int((n+3)/4);
            if(out.chunks>budget["chunks"].toInteger()||out.frames>budget["frames"].toInteger()||
               out.posts>budget["remotePosts"].toInteger())return false;
        }
    }
    return out.assets>0&&seen.size()==inventory.size();
}
inline QJsonObject counts(const Counts&c){
    return {{"assets",c.assets},{"chunks",c.chunks},{"samplePoints",c.frames},{"reservedPosts",c.posts},
        {"bytes",c.bytes},{"sourceMs",c.ms},{"unsupportedNonVideo",c.unsupported}};
}
inline QJsonObject byteManifest(const QJsonObject&inventory){
    QJsonObject out;for(auto i=inventory.begin();i!=inventory.end();++i)out[i.key()]=i.value().toObject()["bytes"];return out;
}
inline QJsonObject storedProof(const Store&db,const QString&project,const QString&owner){
    const auto record=db.get(proofSpace,project+"/"+owner);
    return L::sealedBody(record)&&record["version"]==version&&record["project"]==project&&record["owner"]==owner?record:QJsonObject{};
}
// Native UI owns the active project directly; this fixed request does not
// discover or choose another project by parsing arbitrary user text.
inline QJsonObject ownerRouteCertificate(const QJsonObject&preview,const QString&owner){
    const auto pid=preview.value("project").toString();
    const auto text=QStringLiteral("识别长视频画面");
    if(!C::id(pid)||!C::id(owner)||!C::num(preview.value("revision"),0,9007199254740991LL))return {};
    return ProjectRoute::certificate({ProjectRoute::State::Active,pid,text,{}},pid,owner,text,
        QJsonObject{{"revision",preview.value("revision")}});
}
inline QJsonObject ownerPreview(const Store&db,const QString&project,const QString&owner){
    const auto r=storedProof(db,project,owner),preview=r["preview"].toObject();
    const auto row=db.get("chat/"+project,owner);
    if(preview.isEmpty()||preview["project"]!=project||row["id"]!=owner||row["role"]!="user"||row["analysisOnly"]!=true||row[ownerField]!=version||
       row[proofField]!=C::hash(preview)||r["previewFingerprint"]!=row[proofField]||
       row[L::consentField]!=preview["consent"]||row[L::bytesField]!=byteManifest(preview["inventory"].toObject())||
       row["sourceUnderstandingBasis"]!=preview["basis"]||
       row["sourceUnderstandingConsent"]!=preview["consent"].toObject()["catalogConsent"]||
       row["connectionId"]!=preview["route"].toObject()["connectionId"]||row["requestedModel"]!=preview["route"].toObject()["selectedModel"]||
       row["analysisRequest"]!=QJsonObject{{"allImported",true}}||row["text"]!=QStringLiteral("识别长视频画面")||
       !row["ownerProjectRoute"].isObject()||row["ownerProjectRoute"]!=ownerRouteCertificate(preview,owner))return {};
    const auto resume=preview["resume"].toObject();
    if(resume.isEmpty()?row.contains("sourceUnderstandingResume"):row["sourceUnderstandingResume"]!=resume)return {};
    return preview;
}
// An explicit open updates only this bookkeeping field without an edit.
// Historical paused receipts may be inspected across opens; all fresh/live
// permits still require the exact full document hash below.
inline QString historicalDocumentHash(QJsonObject doc){
    doc.remove("openedAt");return C::hash(doc);
}
inline bool historicalDocumentCurrent(const QJsonObject&preview,const QJsonObject&doc){
    // Old sealed proofs without the new hash can only be used when the
    // original full snapshot still matches. Never infer missing history.
    if(!preview.contains("historicalDocumentHash"))return preview["documentHash"]==C::hash(doc);
    return C::fingerprint(preview["historicalDocumentHash"].toString())&&
        preview["historicalDocumentHash"]==historicalDocumentHash(doc);
}
inline QJsonObject prepare(Store&db,const QString&pid,const QString&cid,const QString&selected,
                           const QJsonObject&physicalInventory,const QString&token,const QString&resumeQueue={}){
    if(!enabled()||!C::id(pid)||pid=="home"||!C::id(token))return {};
    const auto doc=db.get("documents",pid),route=P::recognitionRoute(db.get("connections",cid),selected),longConsent=consent(route);
    if(C::actualDocument(db,pid,doc["revision"].toInteger(-1))!=doc||doc.isEmpty())return {};
    Counts c;if(!inventoryValid(doc,physicalInventory,longConsent,c))return {};
    QJsonObject resume;
    if(resumeQueue.isEmpty()){
        const auto ptr=db.get(pointerSpace,pid);const auto key=ptr["queue"].toString();
        if(!ptr.isEmpty()&&(ptr["project"]!=pid||!C::fingerprint(key)))return {};
        if(ptr["project"]==pid&&!key.isEmpty()){
            const auto state=C::state(db,key),manifest=C::manifest(db,key);
            const auto old=C::ownerRow(db,pid,state["activeOwner"].toString());
            if(manifest["project"]!=pid||state.isEmpty())return {};
            if(state["runAllowed"]==true&&QStringList{"pending","queued","running"}.contains(old["status"].toString()))return {};
        }
    }else{
        const auto pointer=db.get(pointerSpace,pid),m=C::manifest(db,resumeQueue),s=C::state(db,resumeQueue);
        const auto origin=m["owner"].toString();const auto prior=ownerPreview(db,pid,origin);
        if(pointer!=QJsonObject{{"project",pid},{"queue",resumeQueue}}||m["project"]!=pid||s.isEmpty()||s["runAllowed"]!=false||
           prior.isEmpty()||prior["basis"]!=C::ownerBasisFor(doc)||!historicalDocumentCurrent(prior,doc)||prior["route"]!=route||
           prior["consent"]!=longConsent||prior["inventory"]!=physicalInventory)return {};
        L::Owner original{{pid,origin,doc["revision"].toInteger(-1),longConsent["catalogConsent"].toObject(),[]{return true;}},
            longConsent,byteManifest(physicalInventory)};
        if(!L::originalCurrent(db,resumeQueue,original))return {};
        resume={{"queueId",resumeQueue},{"generation",s["generation"]}};
    }
    return {{"version",version},{"token",token},{"project",pid},{"revision",doc["revision"]},
        {"basis",C::ownerBasisFor(doc)},{"documentHash",C::hash(doc)},{"historicalDocumentHash",historicalDocumentHash(doc)},{"route",route},{"consent",longConsent},
        {"inventory",physicalInventory},{"counts",counts(c)},{"resume",resume}};
}
inline QVariantMap consentView(const QJsonObject&preview){
    if(preview.isEmpty())return {};
    const auto route=preview["route"].toObject();const QUrl endpoint(route["endpoint"].toString());
    const auto c=preview["counts"].toObject();
    // UI gets counts/model/host only. Never file paths, stamps, raw
    // digests, actual private asset IDs or provider credentials.
    return QJsonObject{{"token",preview["token"]},{"model",route["visionModel"]},
        {"providerHost",endpoint.host()+(endpoint.port()>0?QStringLiteral(":")+QString::number(endpoint.port()):QString{})},
        {"videoCount",c["assets"]},{"chunkCount",c["chunks"]},{"samplePoints",c["samplePoints"]},
        {"worstCasePosts",c["reservedPosts"]},{"sourceMs",c["sourceMs"]},{"sourceBytes",c["bytes"]},
        {"visualOnly",true},{"singleVideoStreamRequired",true},{"noAudioTrackRequired",true},
        {"unsupportedNonVideo",c["unsupportedNonVideo"]},{"resume",!preview["resume"].toObject().isEmpty()}}.toVariantMap();
}
// Caller must recompute prepare() after asynchronous *actual* physical
// stamp inventory at both prepare and confirm; token, doc/route/bytes
// must be byte-identical. Native owner action uses recordMessage and
// freeze inside one Store transaction, before actual Stage A create.
inline QJsonObject ownerRecord(const QJsonObject&preview,const QJsonObject&fresh,const QString&token,const QString&owner){
    if(!enabled()||!C::id(owner)||!C::id(token)||preview.isEmpty()||preview!=fresh||preview["token"]!=token||
       preview["version"]!=version||!C::id(preview["project"].toString())||!C::fingerprint(preview["documentHash"].toString())||
       !C::fingerprint(preview["historicalDocumentHash"].toString())||
       preview["consent"]!=consent(preview["route"].toObject()))return {};
    const auto route=preview["route"].toObject(),lc=preview["consent"].toObject();
    const auto projectRoute=ownerRouteCertificate(preview,owner);if(projectRoute.isEmpty())return {};
    QJsonObject row{{"id",owner},{"role","user"},{"status","pending"},{"text",QStringLiteral("识别长视频画面")},
        {"analysisOnly",true},{"sourceUnderstandingQueue","not_committed"},{"analysisRequest",QJsonObject{{"allImported",true}}},
        {"connectionId",route["connectionId"]},{"requestedModel",route["selectedModel"]},{"ownerProjectRoute",projectRoute},
        {"sourceUnderstandingConsent",lc["catalogConsent"]},{"sourceUnderstandingBasis",preview["basis"]},
        {L::consentField,lc},{L::bytesField,byteManifest(preview["inventory"].toObject())},
        {ownerField,version},{proofField,C::hash(preview)}};
    if(!preview["resume"].toObject().isEmpty())row["sourceUnderstandingResume"]=preview["resume"];
    return row;
}
inline void freeze(Store&db,const QJsonObject&preview,const QString&owner){
    const auto project=preview["project"].toString(),key=project+"/"+owner;
    if(!db.writeTransactionActive()||!C::id(project)||!C::id(owner)||preview.isEmpty()||
       !db.get(proofSpace,key).isEmpty())throw StoreError("native long owner proof conflict");
    const auto route=preview["route"].toObject(),resume=preview["resume"].toObject();
    const auto current=prepare(db,project,route["connectionId"].toString(),route["selectedModel"].toString(),
        preview["inventory"].toObject(),preview["token"].toString(),resume["queueId"].toString());
    const auto row=db.get("chat/"+project,owner),expected=ownerRecord(preview,current,preview["token"].toString(),owner);
    if(expected.isEmpty())throw StoreError("native long preview changed");
    for(auto i=expected.begin();i!=expected.end();++i)if(row[i.key()]!=i.value())throw StoreError("native long owner proof changed");
    db.put(proofSpace,key,L::sealBody({{"version",version},{"project",project},{"owner",owner},
        {"preview",preview},{"previewFingerprint",C::hash(preview)}}));
    if(ownerPreview(db,project,owner)!=preview)throw StoreError("native long owner proof unavailable");
}
inline L::Owner ownerPermit(Store&db,const QString&pid,const QString&mid,const QJsonObject&preview,
                             const std::function<bool()>&nativeCurrent){
    const auto lc=preview["consent"].toObject();
    auto check=[&db,pid,mid,preview,nativeCurrent]{
        const auto doc=C::actualDocument(db,pid,preview["revision"].toInteger(-1)),route=preview["route"].toObject();
        Counts c;
        return enabled()&&nativeCurrent&&nativeCurrent()&&!doc.isEmpty()&&preview["project"]==pid&&C::hash(doc)==preview["documentHash"]&&
            inventoryValid(doc,preview["inventory"].toObject(),preview["consent"].toObject(),c)&&counts(c)==preview["counts"]&&
            ownerPreview(db,pid,mid)==preview&&P::recognitionRoute(db.get("connections",route["connectionId"].toString()),route["selectedModel"].toString())==route;
    };
    return {{pid,mid,preview["revision"].toInteger(-1),lc["catalogConsent"].toObject(),check},lc,byteManifest(preview["inventory"].toObject())};
}
// Caller links the owner message and pointer atomically via recordMessage
// in a subsequent host transaction. A crash before link uses existing
// queue recovery; it never reconstructs a live permission.
inline QString createQueue(Store&db,const QString&pid,const QString&mid,const QJsonObject&preview,const std::function<bool()>&nativeCurrent){
    if(ownerPreview(db,pid,mid)!=preview||preview.isEmpty())return {};
    const auto route=preview["route"].toObject(),resumeAt=preview["resume"].toObject();
    if(prepare(db,pid,route["connectionId"].toString(),route["selectedModel"].toString(),preview["inventory"].toObject(),
               preview["token"].toString(),resumeAt["queueId"].toString())!=preview)return {};
    const auto owner=ownerPermit(db,pid,mid,preview,nativeCurrent);
    const auto resume=preview["resume"].toObject();
    if(resume.isEmpty())return L::create(db,owner);
    const auto q=resume["queueId"].toString();
    return L::resume(db,q,owner,resume["generation"].toInteger(-1))?q:QString{};
}
inline void rememberLinked(Store&db,const QString&pid,const QString&mid,const QString&queue,const QJsonObject&preview,
                           const std::function<bool()>&nativeCurrent){
    const auto row=db.get("chat/"+pid,mid),s=C::state(db,queue);
    const auto owner=ownerPermit(db,pid,mid,preview,nativeCurrent);
    if(!db.writeTransactionActive()||row["sourceUnderstandingQueue"]!=queue||s["activeOwner"]!=mid||
       !owner.permit.current()||!L::grantCurrent(db,queue,owner))throw StoreError("native long linked owner changed");
    const auto prior=db.get(pointerSpace,pid);const auto oldKey=prior["queue"].toString();
    if(!prior.isEmpty()&&(prior["project"]!=pid||!C::fingerprint(oldKey)))throw StoreError("native long pointer changed");
    if(!oldKey.isEmpty()&&oldKey!=queue){
        const auto previous=C::state(db,oldKey),manifest=C::manifest(db,oldKey);
        const auto old=C::ownerRow(db,pid,previous["activeOwner"].toString());
        if(previous.isEmpty()||manifest["project"]!=pid||(previous["runAllowed"]==true&&
           QStringList{"pending","queued","running"}.contains(old["status"].toString())))
            throw StoreError("another native long owner active");
    }
    db.put(pointerSpace,pid,{{"project",pid},{"queue",queue}});
}
// B1 profile reconstruction accepts exactly one actual video stream,
// verified absent audio and zero-origin clock. No metadata assumption of
// CFR/VFR, audio absence or selected track; actual probe proves them.
inline QJsonObject profile(const QJsonObject&report,const QJsonObject&runtimePins,const QJsonObject&lc,
                           const QString&digest,qint64 duration){
    if(!L::consentValid(lc)||lc["catalogConsent"].toObject()["localSpeech"]!=false||!C::fingerprint(digest)||
       report["status"]!="metadata_observed"||report["sourceSha256"]!=digest||report["hostFreshnessObserved"]!=true||
       !report["probeVersion"].isString()||report["probeFingerprint"]!=C::hash({{"schema",1},{"binarySha256",runtimePins["probe"]},{"observedVersion",report["probeVersion"]}})||
       report["formatOriginMicros"]!=0||!C::num(report["formatDurationMicros"],1,660001000)||
       duration<=0||duration>lc["policy"].toObject()["maxAssetMs"].toInteger()||
       qAbs(report["formatDurationMicros"].toInteger()-duration*1000)>1000)return {};
    const auto streams=report["streams"].toArray();
    if(streams.size()!=1)return {};
    const auto v=streams.first().toObject();
    if(v["type"]!="video"||v["attachedPicture"]!=false||v["startPtsMicrosFloor"]!=0||!C::num(v["index"],0,1000000000))return {};
    using M=Probe::SelectionMode;
    const auto selected=Probe::select(report,{M::AbsoluteIndex,v["index"].toInt(-1)},{M::NoStream,-1});
    const auto pins=L::expectedFingerprints(lc,runtimePins,{},false);
    const auto result=Probe::profile(selected,digest,pins);
    return U::profileValid(result)&&result["audioStream"].isNull()?result:QJsonObject{};
}

// Worker proof values are independently produced by the native staged
// source/probe/runtime worker. The callback checks *held actual native
// objects* and current runtime stamps with cancellation; no source hash
// fabricated from the document or from helper/model output.
struct StageProof {
    QString originalSha,stagedSha,signature,stamp,stagedSignature,stagedStamp;
    qint64 originalBytes=0,stagedBytes=0;
    QJsonObject report,runtimePins;
    std::function<bool()> heldCurrent;
};
// Independently repeated full original+stage SHA and runtime byte proof
// returned from the actual background worker before each publication.
// Current callbacks are metadata/held object/epoch checks, never a
// shortcut around these actual full hashes.
struct FinalProof {
    QString originalSha,stagedSha,signature,stamp,stagedSignature,stagedStamp;
    qint64 originalBytes=0,stagedBytes=0;
    QJsonObject runtimePins;
    std::function<bool()> current;
};
inline bool finalProofCurrent(const StageProof&initial,const FinalProof&post){
    return C::fingerprint(initial.originalSha)&&initial.originalSha==initial.stagedSha&&
        post.originalSha==initial.originalSha&&post.stagedSha==initial.stagedSha&&
        post.originalBytes==initial.originalBytes&&post.stagedBytes==initial.stagedBytes&&
        initial.originalBytes>0&&initial.originalBytes==initial.stagedBytes&&
        post.signature==initial.signature&&post.stamp==initial.stamp&&
        post.stagedSignature==initial.stagedSignature&&post.stagedStamp==initial.stagedStamp&&
        post.runtimePins==initial.runtimePins&&initial.heldCurrent&&initial.heldCurrent()&&post.current&&post.current();
}
struct WorkerAdmission {
    L::Owner owner;
    C::SourcePermit source;
    QJsonObject profile;
    qint64 generation=-1;
};
inline bool workerCurrent(Store&db,const QString&jobId,const QString&pid,const QString&mid,const QString&queue,
                          const QString&asset,const QJsonObject&preview,const std::function<bool()>&nativeCurrent){
    if(!C::id(jobId)||!C::id(asset)||preview.isEmpty()||!nativeCurrent||!nativeCurrent())return false;
    const auto j=db.get("jobs",jobId),o=db.get("chat/"+pid,mid),state=C::state(db,queue);
    const auto route=preview["route"].toObject();
    if(j["id"]!=jobId||j["projectId"]!=pid||j["scope"]!=pid||j["messageId"]!=mid||j["status"]!="running"||j["stage"]!="analyze"||
       j[ownerField]!=version||j[proofField]!=o[proofField]||j["sourceUnderstandingQueue"]!=queue||o["sourceUnderstandingQueue"]!=queue||
       !j["ownerProjectRoute"].isObject()||j["ownerProjectRoute"]!=o["ownerProjectRoute"]||j["ownerProjectRoute"]!=ownerRouteCertificate(preview,mid)||
       o["status"]!="running"||j["prompt"]!=o["text"]||j["analysisOnly"]!=true||j["adviceOnly"]!=true||
       j["analysisRequest"]!=QJsonObject{{"allImported",true}}||j["analysisAssetId"]!=asset||
       j["connectionId"]!=route["connectionId"]||j["requestedModel"]!=route["selectedModel"]||
       j["wantsExport"]!=false||j["requiresTimelineEdit"]!=false||j["manager"].toBool()||j["batch"].toBool()||
       !j["commands"].isArray()||!j["commands"].toArray().isEmpty()||!j["sourcePaths"].toArray().isEmpty()||
       !j["attachments"].toArray().isEmpty()||db.hasRoundEdits(pid,jobId)||state["activeOwner"]!=mid||state["runAllowed"]!=true||
       db.get(pointerSpace,pid)!=QJsonObject{{"project",pid},{"queue",queue}}||
       !preview["inventory"].toObject().contains(asset))return false;
    const auto p=ownerPermit(db,pid,mid,preview,nativeCurrent);
    return p.permit.current()&&L::grantCurrent(db,queue,p);
}
inline std::optional<WorkerAdmission> admitWorker(Store&db,const QString&jobId,const QString&pid,const QString&mid,
    const QString&queue,const QString&asset,const QJsonObject&preview,const StageProof&proof,
    const std::function<bool()>&nativeCurrent){
    if(!workerCurrent(db,jobId,pid,mid,queue,asset,preview,nativeCurrent)||!proof.heldCurrent||!proof.heldCurrent())return std::nullopt;
    const auto inv=preview["inventory"].toObject()[asset].toObject();
    const auto row=C::assetRow(C::actualDocument(db,pid,preview["revision"].toInteger(-1)),asset);
    if(row.isEmpty()||row["kind"]!="video"||row["contentId"]!=proof.originalSha||proof.stagedSha!=proof.originalSha||
       inv["bytes"]!=proof.originalBytes||proof.stagedBytes!=proof.originalBytes||inv["signature"]!=proof.signature||inv["stamp"]!=proof.stamp||
       proof.stagedSignature.isEmpty()||proof.stagedStamp.isEmpty())return std::nullopt;
    const auto p=profile(proof.report,proof.runtimePins,preview["consent"].toObject(),proof.originalSha,row["durationMs"].toInteger(-1));
    if(p.isEmpty())return std::nullopt;
    // Only this Store's owner thread may call these authority callbacks;
    // actual native background workers return plain proof values.
    const auto ownerCurrent=[&db,jobId,pid,mid,queue,asset,preview,nativeCurrent]{
        return workerCurrent(db,jobId,pid,mid,queue,asset,preview,nativeCurrent);
    };
    auto owner=ownerPermit(db,pid,mid,preview,ownerCurrent);
    const auto sourceCurrent=[&db,jobId,pid,mid,queue,asset,preview,nativeCurrent,proof]{
        return workerCurrent(db,jobId,pid,mid,queue,asset,preview,nativeCurrent)&&proof.heldCurrent&&proof.heldCurrent();
    };
    C::SourcePermit source{asset,proof.originalSha,preview["consent"].toObject()["catalogConsent"].toObject()["configurationFingerprint"].toString(),
        p,proof.originalBytes,sourceCurrent};
    const auto generation=C::state(db,queue)["generation"].toInteger(-1);
    if(generation<0||!owner.permit.current()||!source.current())return std::nullopt;
    return WorkerAdmission{owner,source,p,generation};
}

// Separate passive view: reads only stored receipt header/counter metadata,
// no raw source evidence, expensive source hash, or live grant to a model.
// This is recorded processing, not verified current bytes or content truth.
inline QVariantMap progress(Store&db,const QString&pid,const QString&cid,const QString&selected){
    if(!enabled()||!C::id(pid))return {};
    const auto pointer=db.get(pointerSpace,pid),doc=db.get("documents",pid);
    const auto queue=pointer["queue"].toString();
    if(queue.isEmpty())return QJsonObject{{"status","waiting"},{"enabled",true}}.toVariantMap();
    const auto m=C::manifest(db,queue),state=C::state(db,queue);
    const auto mid=state["activeOwner"].toString();const auto preview=ownerPreview(db,pid,mid);
    const auto owner=ownerPermit(db,pid,mid,preview,[]{return true;});
    const auto route=P::recognitionRoute(db.get("connections",cid),selected);
    // A paused owner is historical, not a live permit. Validate its sealed
    // identity and exact content excluding only project-open bookkeeping.
    // Fresh prepare/confirm and every live worker retain full document checks.
    Counts historicalCounts;
    const bool pausedDocumentCurrent=state["runAllowed"]==false&&
        C::actualDocument(db,pid,preview["revision"].toInteger(-1))==doc&&!doc.isEmpty()&&
        preview["project"]==pid&&preview["basis"]==C::ownerBasisFor(doc)&&
        historicalDocumentCurrent(preview,doc)&&
        inventoryValid(doc,preview["inventory"].toObject(),preview["consent"].toObject(),historicalCounts)&&
        counts(historicalCounts)==preview["counts"];
    if(pointer["project"]!=pid||m["project"]!=pid||preview.isEmpty()||route!=preview["route"]||
       !(state["runAllowed"]==false?pausedDocumentCurrent:owner.permit.current())||!L::grantCurrent(db,queue,owner))
        return QJsonObject{{"status","stale"},{"enabled",true}}.toVariantMap();
    QJsonObject counters{{"complete",0},{"partial",0},{"unknown",0},{"queued",0},{"running",0},{"failed",0},{"interrupted",0},
        {"unbound",0},{"unsupported",0}};
    int total=0,samples=0,plannedPoints=0,nextCost=-1;
    const auto policy=preview["consent"].toObject()["policy"].toObject();const auto chunkMs=policy["chunkMs"].toInteger();
    const auto inventory=preview["inventory"].toObject();
    for(auto value:doc["assets"].toArray()){
        const auto row=value.toObject();const auto aid=row["id"].toString();
        if(!inventory.contains(aid))continue;
        const auto item=C::item(state,aid);
        const auto duration=row["durationMs"].toInteger(-1);
        if(duration<=0||item.isEmpty())return QJsonObject{{"status","stale"}}.toVariantMap();
        const int expected=int((duration-1)/chunkMs+1);total+=expected;
        const auto chunks=item["chunks"].toArray();
        if(chunks.isEmpty()){
            const auto status=item["state"].toString();
            const auto kind=status=="queued"?QString("unbound"):status.startsWith("unsupported_")||status=="source_unavailable"||status=="budget_deferred"?QString("unsupported"):QString{};
            if(kind.isEmpty())return QJsonObject{{"status","stale"}}.toVariantMap();
            if(status=="queued"&&nextCost<0){
                const auto window=policy["sampleWindowMs"].toInteger(),n=(qMin(duration,chunkMs)-1)/window+1;
                nextCost=2*int((n+3)/4);
            }
            counters[kind]=counters[kind].toInt()+expected;continue;
        }
        if(chunks.size()!=expected)return QJsonObject{{"status","stale"}}.toVariantMap();
        const auto cat=db.get(C::catalogSpace,item["catalogKey"].toString());
        if(cat["project"]!=pid||cat["asset"]!=aid||cat["assetRowHash"]!=C::hash(row)||cat["digest"]!=item["digest"]||
           cat["profile"]!=item["profile"]||!C::pointersValid(cat["pointers"].toArray()))return QJsonObject{{"status","stale"}}.toVariantMap();
        qint64 start=0;
        for(auto v:chunks){
            const auto c=v.toObject(),plan=c["plan"].toObject();
            const auto status=c["state"].toString(),rid=c["receiptId"].toString();
            if(!counters.contains(status)||status=="unbound"||status=="unsupported"||plan["startMs"]!=start||
               plan["endMs"]!=qMin(duration,start+chunkMs)||C::hash(plan)!=c["planFingerprint"])return QJsonObject{{"status","stale"}}.toVariantMap();
            start=plan["endMs"].toInteger();
            if(QStringList{"complete","partial","unknown"}.contains(status)){
                const auto r=db.get(C::receiptSpace,rid),coverage=r["coverage"].toObject(),visual=coverage["visual"].toObject();
                int matched=0;for(auto ptr:cat["pointers"].toArray()){
                    const auto p=ptr.toObject();if(p["receiptId"]==rid&&p["startMs"]==plan["startMs"]&&p["endMs"]==plan["endMs"])++matched;
                }
                qint64 f,n;
                if(matched!=1||!C::fingerprint(rid)||C::hash(r)!=rid||r["project"]!=pid||r["asset"]!=aid||
                   r["assetRowHash"]!=cat["assetRowHash"]||r["digest"]!=cat["digest"]||r["profileFingerprint"]!=C::hash(cat["profile"].toObject())||
                   r["plan"]!=plan||coverage["processingStatus"]!=status||
                   !C::n(visual["capturedPoints"],f,C::maxQueueFrames)||!C::n(visual["plannedPoints"],n,C::maxQueueFrames)||f>n)
                    return QJsonObject{{"status","stale"}}.toVariantMap();
                samples+=int(f);plannedPoints+=int(n);
            }else{
                if(!rid.isEmpty())return QJsonObject{{"status","stale"}}.toVariantMap();
                if(nextCost<0&&QStringList{"queued","failed","interrupted"}.contains(status))nextCost=C::remoteReservation(plan);
            }
            counters[status]=counters[status].toInt()+1;
        }
    }
    if(total!=preview["counts"].toObject()["chunks"].toInt())return QJsonObject{{"status","stale"}}.toVariantMap();
    const auto row=db.get("chat/"+pid,mid);bool active=false;
    for(auto v:db.jobsForMessages({mid})){
        const auto j=db.get("jobs",v.toObject()["id"].toString());
        if(j["projectId"]==pid&&j["sourceUnderstandingQueue"]==queue&&j[ownerField]==version&&
           QStringList{"queued","pending","running"}.contains(j["status"].toString()))active=true;
    }
    active|=QStringList{"pending","queued","running"}.contains(row["status"].toString());
    active&=state["runAllowed"]==true;
    const auto b=owner.permit.consent["budget"].toObject();
    const int used=state["usedRemotePosts"].toInt(-1),cap=b["remotePosts"].toInt();
    if(used<0||used>cap)return QJsonObject{{"status","stale"}}.toVariantMap();
    const bool remaining=counters["unbound"].toInt()+counters["queued"].toInt()+counters["failed"].toInt()+counters["interrupted"].toInt()>0;
    return QJsonObject{{"status",active?"running":remaining?"paused":"recorded"},{"enabled",true},{"active",active},
        {"totalChunks",total},{"counts",counters},{"capturedPoints",samples},{"processedPlannedPoints",plannedPoints},
        {"totalPlannedSamplePoints",preview["counts"].toObject()["samplePoints"]},
        {"unsupportedNonVideo",preview["counts"].toObject()["unsupportedNonVideo"]},
        {"postBudgetConsumed",used},{"postBudgetCap",cap},{"canResume",!active&&state["runAllowed"]==false&&remaining&&nextCost>=0&&used+nextCost<=cap},
        {"coverage","sample_points_only"},{"freshness","recorded_not_rechecked"},{"visualOnly",true}}.toVariantMap();
}
} // namespace LongSourceNativeHost
