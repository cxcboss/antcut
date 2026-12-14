#pragma once

#include "sourceunderstanding.h"
#include "edits.h"
#include <QJsonArray>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSet>
#include <algorithm>
#include <functional>
#include <optional>
#include <limits>

// Private durable recognition state; never a provider-facing payload, never
// a timeline-edit authority. The immutable raw/derived observations remain
// in SourceAnalysis/SourceUnderstanding. A current catalogue pointer is
// promoted only after the host independently qualifies the producer/bytes.
namespace SourceUnderstandingCatalog {
using MultimodalEvidence::Range;
inline constexpr int version=1,localVersion=2;
inline const QString manifestSpace="sourceUnderstandingCatalog/v1/manifest",
    queueSpace="sourceUnderstandingCatalog/v1/queue",catalogSpace="sourceUnderstandingCatalog/v1/current",
    receiptSpace="sourceUnderstandingCatalog/v1/receipt";
inline constexpr qint64 maxSourceBytes=1024LL*1024*1024;
inline constexpr int maxAssets=64,maxQueueChunks=128,maxQueueFrames=4096,maxRemotePosts=2048;
inline constexpr qint64 maxQueueMs=12LL*60*60*1000;
inline QString hash(const QJsonObject&o){return SourceUnderstanding::hash(o);}
inline bool fingerprint(const QString&s){return SourceUnderstanding::fingerprint(s);}
inline bool id(const QString&s){return MultimodalEvidence::opaque(s)&&!fingerprint(s);}
inline bool n(const QJsonValue&v,qint64&result,qint64 bound=MultimodalEvidence::maxTime){
    return MultimodalEvidence::number(v,result,bound);
}
inline bool num(const QJsonValue&v,qint64 low,qint64 high){
    qint64 result;return n(v,result,high)&&result>=low;
}
inline QJsonObject span(Range r){return {{"startMs",r.a},{"endMs",r.b}};}
inline bool same(Range a,Range b){return a.a==b.a&&a.b==b.b;}
inline bool exactKeys(const QJsonObject&o,const QSet<QString>&keys){
    if(o.size()!=keys.size())return false;
    for(auto it=o.constBegin();it!=o.constEnd();++it)if(!keys.contains(it.key()))return false;
    return true;
}
inline QString localKindFor(const QString&kind){
    return kind=="audio"?QString("audio_wav"):kind=="subtitle"?QString("subtitle_srt"):QString{};
}
inline bool isLocalAudio(const QString&kind){return kind=="audio_wav"||kind=="audio_wav48";}
inline bool localKindMatches(const QString&assetKind,const QString&kind){
    return localKindFor(assetKind)==kind||(assetKind=="audio"&&kind=="audio_wav48");
}
inline bool localApproved(const QJsonObject&c,const QString&kind){
    return c["version"]==localVersion&&!kind.isEmpty()&&c["localKinds"].toArray().contains(QJsonValue(kind));
}
inline bool consentValid(const QJsonObject&c){
    QSet<QString> keys{"version","mode","remoteVisual","localSpeech","refresh","samplingPolicyFingerprint",
        "configurationFingerprint","chunkMs","budget"};
    const bool selected=c["mode"]=="selected_imported";
    if(selected){
        keys.insert("selectedImportedHash");
        if(!fingerprint(c["selectedImportedHash"].toString()))return false;
    }
    const bool local=c["version"]==localVersion;
    if(local){
        keys.insert("localKinds");
        QSet<QString> seen;
        const auto kinds=c["localKinds"].toArray();
        if(!c["localKinds"].isArray()||kinds.isEmpty()||kinds.size()>3)return false;
        for(auto v:kinds){
            const auto kind=v.toString();
            if((!isLocalAudio(kind)&&kind!="subtitle_srt")||seen.contains(kind))return false;
            seen.insert(kind);
        }
        if(seen.contains("audio_wav48")){
            keys.insert("audio48RuntimeFingerprint");
            if(!seen.contains("audio_wav")||c["localSpeech"]!=true||!fingerprint(c["audio48RuntimeFingerprint"].toString()))return false;
        }
    }
    if(!exactKeys(c,keys)||(!local&&c["version"]!=version)||(!selected&&c["mode"]!="all_imported")||
       !c["remoteVisual"].isBool()||!c["localSpeech"].isBool()||!c["refresh"].isBool()||
       (!local&&!c["remoteVisual"].toBool()&&!c["localSpeech"].toBool())||
       !fingerprint(c["samplingPolicyFingerprint"].toString())||!fingerprint(c["configurationFingerprint"].toString())||
       !num(c["chunkMs"],1000,600000))return false;
    const auto b=c["budget"].toObject();
    return exactKeys(b,{"assets","chunks","frames","remotePosts","sourceMs","sourceBytes"})&&
        num(b["assets"],1,maxAssets)&&num(b["chunks"],1,maxQueueChunks)&&num(b["frames"],0,maxQueueFrames)&&
        num(b["remotePosts"],0,maxRemotePosts)&&num(b["sourceMs"],1,maxQueueMs)&&num(b["sourceBytes"],1,maxSourceBytes);
}
// The actual native owner action persists precisely this typed, private
// consent on a user message. Importing a file is not this consent. The
// callback additionally binds the active project, saved route/model and
// request epoch. It MUST NOT be supplied by or derived from a model reply.
struct OwnerPermit{
    QString project,owner;
    qint64 revision=-1;
    QJsonObject consent;
    std::function<bool()> current;
};
struct SourcePermit{
    QString asset,digest,configurationFingerprint;
    QJsonObject profile; // samplingFingerprint = stable POLICY, not per-block sample plan
    qint64 bytes=0;
    // Host verifies actual current source bytes and producer selection.
    // Within one live recognition, use a single immutable read-only staged
    // copy + strong stamps. New owner/cold acquisition requires a fresh SHA;
    // final publication must independently SHA verify source/staged bytes.
    // This does not assert SQLite and the filesystem are globally atomic.
    std::function<bool()> current;
};
struct Lease{
    QString queue,asset,token;
    int chunk=-1;
    explicit operator bool()const{return !token.isEmpty();}
};
struct ProducerProof{
    QString rawRef,chunkId,planFingerprint,producerFingerprint,audioReceiptFingerprint;
    QString leaseToken,sourceDigest,profileFingerprint,configurationFingerprint;
    // The host verifies actual helper output, timing/stream, sealed ASR
    // receipt (if present) and final byte identity, not cached metadata.
    std::function<bool()> current;
};
struct CurrentReceipt{
    QString receiptId,rawRef,chunkId;
    Range observedRange;
    QJsonObject coverage;
}; // private only
struct QueryPermit{
    QString project,owner;
    qint64 revision=-1;
    SourcePermit source;
    QJsonArray allowedRanges;
    std::function<bool()> currentScope;
};

inline QJsonObject ownerRow(Store&db,const QString&project,const QString&owner){
    const auto row=db.get("chat/"+project,owner);
    return row["id"]==owner&&row["role"]=="user"?row:QJsonObject{};
}
inline QJsonObject actualDocument(Store&db,const QString&project,qint64 revision){
    const auto doc=db.get("documents",project),metadata=db.get("projects",project);
    if(doc["id"]!=project||metadata["id"]!=project||doc["internalTimelineDraft"]==true||doc["revision"].toInteger(-1)!=revision||
       !doc["trashedAt"].toString().isEmpty()||!metadata["trashedAt"].toString().isEmpty())return {};
    return doc;
}
inline QJsonObject assetRow(const QJsonObject&doc,const QString&asset){
    QJsonObject found;
    for(auto v:doc["assets"].toArray())if(v.toObject()["id"]==asset){
        if(!found.isEmpty())return {};
        found=v.toObject();
    }
    return !found.isEmpty()&&Edit::isImportedAsset(found)?found:QJsonObject{};
}
// Capture this at the explicit native owner action, BEFORE queue creation.
inline QJsonObject ownerBasisFor(const QJsonObject&doc){
    if(!id(doc["id"].toString())||!num(doc["revision"],0,9007199254740991LL)||!doc["assets"].isArray())return {};
    QJsonObject imported;QSet<QString> seen;
    for(auto v:doc["assets"].toArray()){
        const auto a=v.toObject();const auto aid=a["id"].toString();
        if(!v.isObject()||!id(aid)||seen.contains(aid))return {};
        seen.insert(aid);
        if(Edit::isImportedAsset(a))imported[aid]=hash(a);
    }
    return {{"projectId",doc["id"]},{"revision",doc["revision"]},{"assetManifestHash",hash(imported)}};
}
// Selection authorizes exactly one canonical set of existing imported rows.
// The whole document basis still detects replacement, insertion and revision
// drift. Only opaque IDs go into this private digest. No path leaves the host.
inline const QString selectedOriginSpace="sourceRecognitionManager/v1/selectedOwner",
    selectedQueueSpace="sourceRecognitionManager/v1/selectedQueue",selectedJobSpace="sourceRecognitionManager/v1/selectedJob",
    selectedCompletedSpace="sourceRecognitionManager/v1/selectedCompleted";
inline const QString selectedText=QStringLiteral("识别所选素材");
inline QJsonObject selectedOrigin(const QString&project,const QString&owner,const QJsonValue&request){
    return {{"project",project},{"owner",owner},{"request",request}};
}
inline QJsonObject selectedQueueOrigin(const QString&project,const QString&owner,const QString&queue,const QJsonValue&request){
    auto seal=selectedOrigin(project,owner,request);seal["queue"]=queue;return seal;
}
inline QString selectedDigestForBasis(const QJsonObject&basis,QStringList ids){
    if(ids.isEmpty()||ids.size()>maxAssets||!exactKeys(basis,{"projectId","revision","assetManifestHash"})||
       !id(basis["projectId"].toString())||!num(basis["revision"],0,9007199254740991LL)||
       !fingerprint(basis["assetManifestHash"].toString()))return {};
    ids.sort(Qt::CaseSensitive);
    for(qsizetype i=0;i<ids.size();++i)if(!id(ids[i])||(i&&ids[i]==ids[i-1]))return {};
    return hash({{"version",1},{"basis",basis},{"selected",QJsonArray::fromStringList(ids)}});
}
inline QString selectedDigest(const QJsonObject&doc,const QStringList&ids){
    if(ids.isEmpty()||ids.size()>maxAssets)return {};
    for(const auto&key:ids)if(assetRow(doc,key).isEmpty())return {};
    return selectedDigestForBasis(ownerBasisFor(doc),ids);
}
// Selected acquisition has its own cache namespace via the existing
// profile key. It cannot replace an all-imported catalogue pointer.
inline QJsonObject scopeSelectedConsent(QJsonObject consent,const QString&scopeHash){
    consent["mode"]="selected_imported";consent["selectedImportedHash"]=scopeHash;consent["refresh"]=true;
    consent["samplingPolicyFingerprint"]=hash({{"version",1},{"policy",consent["samplingPolicyFingerprint"]},
        {"authority","selected_imported"}});
    return consent;
}
inline bool selectedConsent(const QJsonObject&c){
    return c["mode"]=="selected_imported"&&consentValid(c);
}
inline QJsonObject selectedRequest(const QJsonObject&c){
    if(!selectedConsent(c))return {};
    return {{"selectedImportedHash",c["selectedImportedHash"]}};
}
inline bool selectedMarker(const QJsonObject&row){
    const auto c=row["sourceUnderstandingConsent"].toObject();
    return row.contains("sourceRecognitionSelectedVersion")||row["analysisRequest"].toObject().contains("selectedImportedHash")||
        c["mode"]=="selected_imported"||c.contains("selectedImportedHash");
}
inline bool selectedOwnerReserved(const Store&db,const QString&owner,const QJsonObject&row={}){
    return !owner.isEmpty()&&(selectedMarker(row)||!db.get(selectedOriginSpace,owner).isEmpty()||
        !db.get(selectedQueueSpace,row.value("sourceUnderstandingQueue").toString()).isEmpty());
}
inline bool selectedJobReserved(const Store&db,const QString&job,const QJsonObject&row){
    const auto mid=row.value("messageId").toString();
    return !job.isEmpty()&&(!db.get(selectedJobSpace,job).isEmpty()||!db.get(selectedOriginSpace,job).isEmpty()||
        !db.get(selectedQueueSpace,row.value("sourceUnderstandingQueue").toString()).isEmpty()||selectedMarker(row)||
        selectedOwnerReserved(db,mid,db.get("chat/"+row.value("scope").toString(),mid)));
}
inline QJsonObject selectedJobSeal(const QJsonObject&j){
    const auto pid=j.value("projectId").toString(),owner=j.value("messageId").toString(),job=j.value("id").toString(),
        queue=j.value("sourceUnderstandingQueue").toString();
    const auto req=j.value("analysisRequest").toObject();
    if(!id(pid)||!id(owner)||!id(job)||!fingerprint(queue)||!exactKeys(req,{"selectedImportedHash"})||
       !fingerprint(req.value("selectedImportedHash").toString())||j.value("scope")!=pid||
       j.value("stage")!="analyze"||j.value("sourceRecognitionSelectedVersion")!=1||j.value("analysisOnly")!=true||j.value("adviceOnly")!=true||
       j.value("requiresTimelineEdit")!=false||j.value("wantsExport")!=false||j.value("manager")!=false||
       j.value("batch")!=false||j.value("prompt")!=selectedText)return {};
    auto seal=selectedQueueOrigin(pid,owner,queue,req);seal["job"]=job;return seal;
}
inline bool selectedJobBound(const Store&db,const QJsonObject&j){
    auto seal=selectedJobSeal(j);
    if(seal.isEmpty()||db.get(selectedJobSpace,j.value("id").toString())!=seal)return false;
    seal.remove("job");
    return db.get(selectedQueueSpace,j.value("sourceUnderstandingQueue").toString())==seal;
}
inline QJsonObject selectedCompletionSeal(const QJsonObject&j,const QJsonObject&s){
    auto seal=selectedJobSeal(j);
    if(seal.isEmpty()||j.value("status")!="completed"||!j.value("sourceRecognitionSummary").isObject()||
       s.value("runAllowed")!=false||s.value("manifest")!=seal.value("queue")||s.value("activeOwner")!=seal.value("owner")||
       !num(s.value("generation"),1,9007199254740990LL))return {};
    seal["stateHash"]=hash(s);seal["jobHash"]=hash(j);return seal;
}
inline bool selectedCompletionCurrent(const Store&db,const QJsonObject&j,const QJsonObject&s){
    const auto seal=selectedCompletionSeal(j,s);
    return !seal.isEmpty()&&selectedJobBound(db,j)&&db.get(selectedCompletedSpace,j.value("id").toString())==seal;
}
inline bool selectionOwned(Store&db,const QJsonObject&doc,const QJsonObject&row,
                            const QJsonObject&consent,const QStringList&ids){
    const auto project=doc["id"].toString(),owner=row["id"].toString();
    return selectedConsent(consent)&&id(owner)&&row["role"]=="user"&&row["analysisOnly"]==true&&
        row["sourceRecognitionUiVersion"]==1&&row["sourceRecognitionSelectedVersion"]==1&&!row.contains("sourceUnderstandingResume")&&
        row["sourceUnderstandingConsent"]==consent&&row["sourceUnderstandingBasis"]==ownerBasisFor(doc)&&
        row["analysisRequest"]==selectedRequest(consent)&&consent["selectedImportedHash"]==selectedDigest(doc,ids)&&
        row["text"]==selectedText&&db.get(selectedOriginSpace,owner)==selectedOrigin(project,owner,row["analysisRequest"]);
}
inline bool ownerValid(Store&db,const OwnerPermit&p,const QString&queue={},qint64 resumeGeneration=-1){
    if(!id(p.project)||!id(p.owner)||p.revision<0||!consentValid(p.consent)||!p.current||!p.current())return false;
    const auto doc=actualDocument(db,p.project,p.revision),owner=ownerRow(db,p.project,p.owner);
    if(!selectedConsent(p.consent)&&selectedOwnerReserved(db,p.owner,owner))return false;
    if(doc.isEmpty()||owner.isEmpty()||owner["analysisOnly"]!=true||
       owner["sourceUnderstandingConsent"]!=p.consent||
       ownerBasisFor(doc).isEmpty()||owner["sourceUnderstandingBasis"]!=ownerBasisFor(doc))return false;
    if(!queue.isEmpty()&&resumeGeneration>=0){
        const auto resume=owner["sourceUnderstandingResume"].toObject();
        if(!exactKeys(resume,{"queueId","generation"})||resume["queueId"]!=queue||
           resume["generation"].toInteger(-1)!=resumeGeneration)return false;
    }
    return true;
}
inline QJsonObject manifest(Store&db,const QString&queue){
    if(!fingerprint(queue))return {};
    const auto m=db.get(manifestSpace,queue);
    return (m["version"]==version||(m["version"]==localVersion&&m["consent"].toObject()["version"]==localVersion&&
        consentValid(m["consent"].toObject())))&&hash(m)==queue?m:QJsonObject{};
}
inline QJsonObject state(Store&db,const QString&queue){
    const auto s=db.get(queueSpace,queue);
    return (s["version"]==version||(s["version"]==localVersion&&manifest(db,queue)["version"]==localVersion))&&
        s["manifest"]==queue&&num(s["generation"],0,9007199254740990LL)?s:QJsonObject{};
}
inline QJsonObject item(const QJsonObject&state,const QString&asset){return state["items"].toObject()[asset].toObject();}
inline bool localWorkerRunning(const QJsonObject&s){
    const auto items=s["items"].toObject();
    for(auto it=items.constBegin();it!=items.constEnd();++it){
        const auto i=it.value().toObject();
        if(i["state"]=="running"&&i.contains("localBinding"))return true;
    }
    return false;
}
inline void setItem(QJsonObject&s,const QString&asset,const QJsonObject&value){
    auto items=s["items"].toObject();items[asset]=value;s["items"]=items;
}
inline QJsonObject descriptor(const QJsonObject&m,const QString&asset){return m["assets"].toObject()[asset].toObject();}
inline bool selectedQueueReserved(Store&db,const QString&project,const QString&queue){
    if(queue.isEmpty())return false;
    if(!db.get(selectedQueueSpace,queue).isEmpty())return true;
    const auto m=manifest(db,queue),s=state(db,queue);
    const auto owner=m["owner"].toString(),active=s["activeOwner"].toString();
    return m.contains("selectedImportedHash")||m["consent"].toObject()["mode"]=="selected_imported"||
        selectedOwnerReserved(db,owner,ownerRow(db,project,owner))||
        selectedOwnerReserved(db,active,ownerRow(db,project,active));
}
inline bool selectedProjectPointer(Store&db,const QString&project){
    return selectedQueueReserved(db,project,db.get("sourceRecognitionManager/v1/project",project)["queue"].toString());
}
// Durable proof of a closed selected acquisition, independent of current
// timeline revision. This validates metadata only, never opens a source.
inline QJsonObject completedSelectedBasis(Store&db,const QString&project,const QString&queue,
                                          const QJsonObject&m,const QJsonObject&s){
    const auto mid=m["owner"].toString();
    const auto descriptors=m["assets"].toObject(),consent=m["consent"].toObject(),request=selectedRequest(consent);
    const auto original=ownerRow(db,project,mid),basis=original["sourceUnderstandingBasis"].toObject();
    if(m["project"]!=project||!fingerprint(queue)||hash(m)!=queue||s["manifest"]!=queue||
       s["version"]!=m["version"]||!id(mid)||original.isEmpty()||s["activeOwner"]!=mid||
       s["runAllowed"]!=false||original["status"]!="done"||original["analysisOnly"]!=true||
       original["sourceRecognitionUiVersion"]!=1||original["sourceRecognitionSelectedVersion"]!=1||
       original.contains("sourceUnderstandingResume")||original["text"]!=selectedText||
       original["sourceUnderstandingQueue"]!=queue||original["sourceUnderstandingConsent"]!=consent||
       original["analysisRequest"]!=request||request.isEmpty()||s["items"].toObject().keys()!=descriptors.keys()||
       db.get(selectedOriginSpace,mid)!=selectedOrigin(project,mid,request)||
       db.get(selectedQueueSpace,queue)!=selectedQueueOrigin(project,mid,queue,request)||
       basis["projectId"]!=project||basis["revision"]!=m["revision"]||!fingerprint(m["selectedImportedHash"].toString())||
       m["selectedImportedHash"]!=consent["selectedImportedHash"]||
       m["selectedImportedHash"]!=selectedDigestForBasis(basis,descriptors.keys()))return {};
    const auto heads=db.jobsForMessages({mid});
    if(heads.size()!=1||!selectedCompletionCurrent(db,db.get("jobs",heads.first().toObject()["id"].toString()),s))return {};
    return basis;
}
inline bool manifestCurrent(Store&db,const QJsonObject&m,const OwnerPermit&p){
    if(m.isEmpty()||m["project"]!=p.project||m["revision"].toInteger(-1)!=p.revision||m["consent"]!=p.consent)return false;
    const auto doc=actualDocument(db,p.project,p.revision),assets=m["assets"].toObject();
    if(doc.isEmpty())return false;
    QSet<QString> seen;
    const bool scoped=selectedConsent(p.consent);
    if(scoped){
        const auto original=ownerRow(db,p.project,p.owner);const auto key=hash(m);
        if(m["owner"]!=p.owner||m["selectedImportedHash"]!=p.consent["selectedImportedHash"]||
           !selectionOwned(db,doc,original,p.consent,assets.keys())||
           db.get(selectedQueueSpace,key)!=selectedQueueOrigin(p.project,p.owner,key,original["analysisRequest"]))return false;
    }else if(m.contains("selectedImportedHash")||p.consent.contains("selectedImportedHash")||
             p.consent["mode"]=="selected_imported"||selectedMarker(ownerRow(db,p.project,p.owner))||
             !db.get(selectedOriginSpace,p.owner).isEmpty())return false;
    for(auto v:doc["assets"].toArray()){
        const auto a=v.toObject();if(!Edit::isImportedAsset(a))continue;
        const auto key=a["id"].toString();
        if(scoped&&!assets.contains(key))continue;
        if(!id(key)||seen.contains(key)||!assets.contains(key)||assets[key].toObject()["rowHash"]!=hash(a))return false;
        seen.insert(key);
    }
    return seen.size()==assets.size();
}
inline bool currentQueue(Store&db,const QString&queue,const OwnerPermit&p,qint64 generation,QJsonObject&m,QJsonObject&s){
    m=manifest(db,queue);s=state(db,queue);
    return !s.isEmpty()&&s["version"]==m["version"]&&s["generation"].toInteger(-1)==generation&&s["activeOwner"]==p.owner&&
        s["runAllowed"]==true&&ownerValid(db,p)&&manifestCurrent(db,m,p)&&
        (!selectedConsent(p.consent)||s["items"].toObject().keys()==m["assets"].toObject().keys());
}
inline void bump(Store&db,const QString&queue,QJsonObject&s){
    s["generation"]=s["generation"].toInteger()+1;db.put(queueSpace,queue,s);
}
// Optional host-private atomic seal for a distinct owner-authorized
// policy. No existing caller supplies this hook. A hook must not dispatch,
// call another transaction, or write anything except its private seal;
// rejection rolls back this transaction including any proposed seal.
struct PrivateSealRejected:StoreError{using StoreError::StoreError;};
using PrivateCreateSeal=std::function<bool(const QString&,const QJsonObject&,bool)>;
using PrivateResumeSeal=std::function<bool(const QJsonObject&,qint64)>;
namespace creation {
inline QString create(Store&db,const OwnerPermit&p,const PrivateCreateSeal&seal,const QStringList&ids){
    const bool scoped=selectedConsent(p.consent);
    if(scoped!=!ids.isEmpty()||(!scoped&&p.consent["mode"]!="all_imported")||(scoped&&seal))return {};
    if(!ownerValid(db,p))return {};
    QString key;
    db.transaction([&]{
        if(!ownerValid(db,p))throw StoreError("owner recognition authorization changed");
        const auto doc=actualDocument(db,p.project,p.revision),budget=p.consent["budget"].toObject();
        const auto owner=ownerRow(db,p.project,p.owner);
        if(scoped?!selectionOwned(db,doc,owner,p.consent,ids):
           selectedOwnerReserved(db,p.owner,owner))return;
        QJsonObject assets,items;QSet<QString> all;
        for(auto v:doc["assets"].toArray()){
            if(!v.isObject())return;
            const auto a=v.toObject();const auto aid=a["id"].toString();
            if(!id(aid)||all.contains(aid))return;
            all.insert(aid);if(!Edit::isImportedAsset(a))continue;
            if(scoped&&!ids.contains(aid))continue;
            if(assets.size()>=budget["assets"].toInteger())return; // no silently truncated manifest
            const auto type=a["kind"].toString();
            const bool known=QStringList{"video","audio","image","subtitle","text"}.contains(type);
            const auto duration=a["durationMs"];
            const bool timed=num(duration,1,MultimodalEvidence::maxTime);
            const auto status=type!="video"?(localApproved(p.consent,localKindFor(type))?QString("queued"):QString("unsupported_type")):
                !timed?QString("unsupported_duration"):
                p.consent["version"]==localVersion&&!p.consent["remoteVisual"].toBool()&&!p.consent["localSpeech"].toBool()?
                QString("unsupported_type"):QString("queued");
            assets[aid]=QJsonObject{{"rowHash",hash(a)},{"kind",known?type:QString("unknown")},
                {"durationMs",timed?duration:QJsonValue(QJsonValue::Null)}};
            items[aid]=QJsonObject{{"state",status},{"chunks",QJsonArray{}}};
        }
        if(scoped&&assets.size()!=ids.size())return;
        QJsonObject m{{"version",p.consent["version"]},{"project",p.project},{"owner",p.owner},{"revision",p.revision},
            {"consent",p.consent},{"assets",assets}};
        if(scoped)m["selectedImportedHash"]=p.consent["selectedImportedHash"];
        const auto candidate=hash(m);
        const auto old=db.get(manifestSpace,candidate),existing=db.get(queueSpace,candidate);
        if(scoped){
            // First queue creation consumes only the native owner. The
            // opaque row reserves this identifier, never grants dispatch.
            const auto origin=selectedQueueOrigin(p.project,p.owner,candidate,owner["analysisRequest"]);
            if(!old.isEmpty()||!existing.isEmpty()||!db.get(selectedQueueSpace,candidate).isEmpty())return;
            db.put(selectedQueueSpace,candidate,origin);
        }
        if(!old.isEmpty()){
            if(old!=m||existing.isEmpty())throw StoreError("immutable recognition manifest conflict");
        }else if(!existing.isEmpty())throw StoreError("recognition queue conflict");
        if(seal&&!seal(candidate,m,old.isEmpty()))throw PrivateSealRejected("private recognition envelope conflict");
        if(old.isEmpty()){
            db.put(manifestSpace,candidate,m);
            db.put(queueSpace,candidate,{{"version",p.consent["version"]},{"manifest",candidate},{"generation",0},
                {"activeOwner",p.owner},{"runAllowed",true},{"plannedChunks",0},{"plannedFrames",0},
                {"plannedMs",0},{"usedRemotePosts",0},{"items",items}});
        }
        if(!ownerValid(db,p)||!manifestCurrent(db,m,p))throw StoreError("owner recognition authorization changed");
        key=candidate;
    });
    return key;
}
} // namespace creation
inline QString createAllImported(Store&db,const OwnerPermit&p,const PrivateCreateSeal&seal={}){
    return creation::create(db,p,seal,{});
}
inline QString createSelectedImported(Store&db,const OwnerPermit&p,const QStringList&ids){
    if(ids.isEmpty()||!selectedConsent(p.consent))return {};
    return creation::create(db,p,{},ids);
}
inline QString catalogKey(const QString&project,const QString&asset,const QString&rowHash,const SourcePermit&source){
    return hash({{"version",version},{"project",project},{"asset",asset},{"assetRowHash",rowHash},
        {"digest",source.digest},{"configurationFingerprint",source.configurationFingerprint},{"profile",source.profile}});
}
inline bool sourceValid(const SourcePermit&s,const QJsonObject&consent){
    return id(s.asset)&&fingerprint(s.digest)&&fingerprint(s.configurationFingerprint)&&s.configurationFingerprint==consent["configurationFingerprint"]&&s.bytes>0&&s.bytes<=maxSourceBytes&&
        s.bytes<=consent["budget"].toObject()["sourceBytes"].toInteger()&&SourceUnderstanding::profileValid(s.profile)&&
        s.profile["samplingFingerprint"]==consent["samplingPolicyFingerprint"]&&s.current&&s.current();
}
inline QJsonObject emptyCatalog(const QString&project,const QString&rowHash,const SourcePermit&s){
    return {{"version",version},{"project",project},{"asset",s.asset},{"assetRowHash",rowHash},
        {"digest",s.digest},{"configurationFingerprint",s.configurationFingerprint},{"profile",s.profile},{"generation",0},{"pointers",QJsonArray{}},{"active",QJsonObject{}}};
}
inline bool catalogMatches(const QJsonObject&c,const QString&project,const QString&rowHash,const SourcePermit&s){
    return c["version"]==version&&c["project"]==project&&c["asset"]==s.asset&&c["assetRowHash"]==rowHash&&
        c["digest"]==s.digest&&c["configurationFingerprint"]==s.configurationFingerprint&&c["profile"]==s.profile&&num(c["generation"],0,9007199254740990LL)&&
        c["pointers"].isArray()&&c["pointers"].toArray().size()<=maxQueueChunks&&c["active"].isObject();
}
inline bool planValid(const QJsonObject&plan,Range expected,const QJsonObject&consent,const QJsonObject&profile){
    Range r;
    if(!exactKeys(plan,{"startMs","endMs","sampling","audioRequested"})||
       !MultimodalEvidence::span(plan,r)||!same(r,expected)||!plan["audioRequested"].isBool())return false;
    if(plan["audioRequested"]!=(!profile["audioStream"].isNull()&&consent["localSpeech"].toBool()))return false;
    const auto sampling=plan["sampling"].toObject();
    if(!exactKeys(sampling,{"samples","maxEdge","quality","workers","decoderThreads"})||
       !sampling["samples"].isArray()||!num(sampling["maxEdge"],1,1024)||!num(sampling["quality"],30,90)||
       !num(sampling["workers"],1,2)||!num(sampling["decoderThreads"],1,2))return false;
    const auto frames=sampling["samples"].toArray();
    if(frames.size()>MultimodalEvidence::maxFrames||
       (!frames.isEmpty())!=(consent["remoteVisual"].toBool()&&!profile["videoStream"].isNull()))return false;
    if(frames.isEmpty()&&!plan["audioRequested"].toBool())return false;
    qint64 prev=expected.a;
    for(auto v:frames){
        const auto f=v.toObject();Range w;qint64 at;
        if(!exactKeys(f,{"startMs","endMs","sampleMs"})||!MultimodalEvidence::span(f,w)||
           w.a<prev||w.a<expected.a||w.b>expected.b||!n(f["sampleMs"],at)||at<w.a||at>=w.b)return false;
        prev=w.b;
    }
    return true;
}
inline int remoteReservation(const QJsonObject&plan){
    // Helpers use <=4 frames per batch and a single schema retry.
    const auto frames=plan["sampling"].toObject()["samples"].toArray().size();
    return int(2*((frames+3)/4));
}
inline bool pointersValid(const QJsonArray&rows){
    qint64 prev=-1;
    if(rows.size()>maxQueueChunks)return false;
    for(auto v:rows){
        Range r;const auto row=v.toObject();
        if(!exactKeys(row,{"startMs","endMs","receiptId"})||!MultimodalEvidence::span(row,r)||
           r.a<prev||!fingerprint(row["receiptId"].toString()))return false;
        prev=r.b;
    }
    return true;
}
inline QJsonObject coverage(const QJsonObject&raw,const QJsonObject&plan,const QJsonObject&profile,
                            const QString&audioProof){
    Range chunk;if(!MultimodalEvidence::span(plan,chunk))return {};
    const auto frames=raw["segments"].toArray(),samples=plan["sampling"].toObject()["samples"].toArray();
    if((!raw["segments"].isUndefined()&&!raw["segments"].isArray())||frames.size()>samples.size()||
       (!frames.isEmpty()&&raw["visualEvidenceVersion"]!=version))return {};
    QSet<QString> used;int semantic=0;
    for(auto v:frames){
        const auto f=v.toObject(),o=f["visualObservation"].toObject(),identity=f["visualSampleIdentity"].toObject();
        Range w;qint64 at;
        if(!MultimodalEvidence::span(f,w)||!n(f["sampleMs"],at)||at<w.a||at>=w.b||
           !MultimodalEvidence::frameDigest(identity["jpegSha256"])||f.contains("ocr"))return {};
        qsizetype index=-1;
        for(qsizetype i=0;i<samples.size();++i){
            const auto candidate=samples[i].toObject();
            if(candidate["startMs"]==f["startMs"]&&candidate["endMs"]==f["endMs"]){index=i;break;}
        }
        const auto ts=identity["timestamp"].toObject();
        if(ts["status"]=="unavailable"){if(ts.size()!=1)return {};}
        else{
            qint64 pts,numerator,denominator,epoch=0;
            constexpr qint64 exact=9007199254740991LL,cap=std::numeric_limits<qint64>::max();
            if(ts["status"]!="exact"||ts.size()!=(ts.contains("epoch")?5:4)||
               !n(ts["pts"],pts,exact)||!n(ts["timeBaseNumerator"],numerator,exact)||!numerator||
               !n(ts["timeBaseDenominator"],denominator,exact)||!denominator||
               (ts.contains("epoch")&&(!n(ts["epoch"],epoch,exact)||epoch))||
               pts>cap/numerator/1000||pts*numerator*1000/denominator!=at)return {};
        }
        const auto frameId=QString("f%1").arg(index);
        if(index<0||o["frameId"]!=frameId||used.contains(frameId))return {};
        used.insert(frameId);
        if(!o["scene"].toString().trimmed().isEmpty()||!o["events"].toArray().isEmpty()||!o["visibleText"].toArray().isEmpty())++semantic;
    }
    const auto capture=samples.isEmpty()?QString("not_requested"):frames.isEmpty()?QString("unknown"):
        frames.size()==samples.size()?QString("all_planned_points_captured"):QString("partial_sampled_points");
    const QJsonObject visual{{"status",capture},{"plannedPoints",samples.size()},{"capturedPoints",frames.size()},
        {"semanticPoints",semantic},{"semanticStatus",semantic>0?"observed_points":"unknown"},{"coverage","sample_points_only"},{"unsampled","unknown"}};
    const auto audio=raw["audio"].toObject();const auto levels=audio["levels"].toArray(),speech=audio["speech"].toArray(),speakers=audio["speakers"].toArray();
    const auto status=audio["status"].toString();const bool requested=plan["audioRequested"].toBool();
    if((!raw["audio"].isUndefined()&&!raw["audio"].isObject())||status=="cancelled"||status=="source_changed")return {};
    if(!requested&&(!levels.isEmpty()||!speech.isEmpty()||!speakers.isEmpty()))return {};
    if(requested&&(!levels.isEmpty()||!speech.isEmpty()||!speakers.isEmpty())&&!fingerprint(audioProof))return {};
    if(profile["audioStream"].isNull()&&(!levels.isEmpty()||!speech.isEmpty()||!speakers.isEmpty()||
        (!status.isEmpty()&&status!="no_audio_track")))return {};
    if(!profile["audioStream"].isNull()&&status=="no_audio_track")return {};
    if(status=="transcribed"&&speech.isEmpty())return {};
    if((status=="silence"||status=="no_clear_words")&&!speech.isEmpty())return {};
    QList<Range> measured;
    for(auto v:levels){Range r;if(!MultimodalEvidence::span(v.toObject(),r)||r.a<chunk.a||r.b>chunk.b)return {};measured.append(r);}
    std::sort(measured.begin(),measured.end(),[](Range a,Range b){return a.a<b.a;});
    qint64 covered=0,end=chunk.a;
    for(auto r:measured){if(r.a<end)return {};covered+=r.b-r.a;end=r.b;}
    const bool complete=covered==chunk.b-chunk.a&&!measured.isEmpty()&&measured.first().a==chunk.a&&measured.last().b==chunk.b;
    QString decoded=!requested?QString(profile["audioStream"].isNull()?"no_audio_track":"not_requested"):
        complete?QString("decoded_interval_complete"):covered>0?QString("partial_decoded_intervals"):QString("unknown");
    QString asr=!requested?QString("not_requested"):!fingerprint(audioProof)?QString("unknown"):
        status=="transcribed"?QString("estimated_cues"):complete&&(status=="silence"||status=="no_clear_words")?status:QString("unknown");
    // No-cue/partial/unknown is not silent. Source wording stays estimate.
    const QJsonObject sound{{"decodeStatus",decoded},{"asrStatus",asr},{"decodedMs",covered},{"cueCount",speech.size()},
        {"coverage","observed_cue_intervals_only"},{"boundaryCueStatus","unknown_no_cross_chunk_proof"}};
    const bool visionDone=samples.isEmpty()||frames.size()==samples.size();
    const bool audioDone=!requested||(complete&&asr!="unknown");
    const bool any=!frames.isEmpty()||covered>0||!speech.isEmpty();
    return {{"visual",visual},{"audio",sound},{"processingStatus",visionDone&&audioDone?"complete":any?"partial":"unknown"}};
}
inline QJsonObject verifiedReceipt(const Store&db,const QString&rid,const QJsonObject&cat,
                                   const QJsonObject&expectedPlan={}){
    const auto receipt=db.get(receiptSpace,rid);
    if(!fingerprint(rid)||hash(receipt)!=rid||receipt["version"]!=version||
       receipt["project"]!=cat["project"]||receipt["asset"]!=cat["asset"]||receipt["digest"]!=cat["digest"]||
       receipt["profileFingerprint"]!=hash(cat["profile"].toObject())||receipt["configurationFingerprint"]!=cat["configurationFingerprint"]||
       receipt["assetRowHash"]!=cat["assetRowHash"]||!fingerprint(receipt["producerFingerprint"].toString()))return {};
    const auto plan=receipt["plan"].toObject();
    if(hash(plan)!=receipt["planFingerprint"]||(!expectedPlan.isEmpty()&&expectedPlan!=plan))return {};
    Range interval;
    if(!MultimodalEvidence::span(plan,interval))return {};
    const auto profile=cat["profile"].toObject();const auto digest=cat["digest"].toString(),
        rawRef=receipt["rawRef"].toString(),chunkId=receipt["chunkId"].toString();
    const auto raw=db.get(SourceAnalysis::dataSpace,rawRef),derived=db.get(SourceUnderstanding::chunkSpace,chunkId);
    if(raw.isEmpty()||rawRef!=digest+"/"+hash(raw)||!fingerprint(chunkId)||derived.isEmpty()||hash(derived)!=chunkId||
       derived["version"]!=SourceUnderstanding::version||derived["digest"]!=digest||derived["profile"]!=profile||
       derived["rawRef"]!=rawRef||derived["startMs"]!=plan["startMs"]||derived["endMs"]!=plan["endMs"])return {};
    const auto fusion=MultimodalEvidence::build(raw,QJsonArray{span(interval)},0);
    const auto audio=raw["audio"].toObject();
    QJsonArray levels,speakers;
    if(fusion["status"]!="observations_only"||fusion!=derived["fusion"]||
       MultimodalEvidence::privateLiteral(fusion,QStringList{digest,rawRef})||
       !SourceUnderstanding::boundedLevels(audio["levels"].toArray(),interval,levels)||
       !SourceUnderstanding::boundedSpeakers(audio["speakers"].toArray(),interval,speakers)||
       levels!=derived["metrics"]||speakers!=derived["speakers"])return {};
    const auto status=audio["status"].toString();
    const QSet<QString> statuses{"transcribed","silence","no_clear_words","no_audio_track","unavailable"};
    const QSet<QString> speakerStatuses{"estimated","silence","separate_windows","uncertain"};
    const QJsonObject expectedDerived{{"version",SourceUnderstanding::version},{"digest",digest},{"profile",profile},
        {"rawRef",rawRef},{"startMs",interval.a},{"endMs",interval.b},{"fusion",fusion},{"metrics",levels},{"speakers",speakers},
        {"audioStatus",statuses.contains(status)?status:QString("unknown")},
        {"diarizationStatus",speakerStatuses.contains(audio["speakerStatus"].toString())?audio["speakerStatus"]:QJsonValue("unknown")}};
    if(derived!=expectedDerived)return {};
    const auto measured=coverage(raw,plan,profile,receipt["audioReceiptFingerprint"].toString());
    return !measured.isEmpty()&&measured==receipt["coverage"]?receipt:QJsonObject{};
}
// Shared selected read/mix preflight. Require the exact interval, current
// catalogue pointer and producer of this completed batch before touching
// source files. Callers still verify raw/derived data and actual bytes.
inline QString selectedVideoReceipt(Store&db,const QJsonObject&m,const QJsonObject&s,const QJsonObject&row){
    const auto asset=row["id"].toString(),project=m["project"].toString(),owner=m["owner"].toString();
    const auto consent=m["consent"].toObject(),d=descriptor(m,asset),i=item(s,asset),profile=i["profile"].toObject();
    const auto duration=row["durationMs"].toInteger(-1);
    const auto rowHash=hash(row),digest=row["contentId"].toString(),config=consent["configurationFingerprint"].toString();
    const auto chunks=i["chunks"].toArray();
    if(!selectedConsent(consent)||!id(asset)||!id(owner)||s["activeOwner"]!=owner||s["runAllowed"]!=false||
       row["kind"]!="video"||d["kind"]!="video"||d["rowHash"]!=rowHash||d["durationMs"]!=duration||
       duration<=0||!fingerprint(digest)||digest!=i["digest"].toString()||!SourceUnderstanding::profileValid(profile)||
       profile["videoStream"].isNull()||profile["samplingFingerprint"]!=consent["samplingPolicyFingerprint"]||chunks.size()!=1||
       (i["state"]!="complete"&&i["state"]!="partial"))return {};
    const auto chunk=chunks.first().toObject(),plan=chunk["plan"].toObject();
    const auto rid=chunk["receiptId"].toString(),key=i["catalogKey"].toString();
    const SourcePermit source{asset,digest,config,profile,row["size"].toInteger(-1),{}};
    if(!fingerprint(rid)||!planValid(plan,{0,duration},consent,profile)||chunk["state"]!=i["state"]||
       chunk["phase"]!="committed"||chunk["planFingerprint"]!=hash(plan)||key!=catalogKey(project,asset,rowHash,source))return {};
    const auto cat=db.get(catalogSpace,key),receipt=db.get(receiptSpace,rid);
    const QJsonArray expected{QJsonObject{{"startMs",0},{"endMs",duration},{"receiptId",rid}}};
    if(!catalogMatches(cat,project,rowHash,source)||!cat["active"].toObject().isEmpty()||cat["pointers"]!=expected||
       hash(receipt)!=rid||receipt["version"]!=version||receipt["owner"]!=owner||receipt["project"]!=project||
       receipt["asset"]!=asset||receipt["assetRowHash"]!=rowHash||receipt["digest"]!=digest||
       receipt["configurationFingerprint"]!=config||receipt["profileFingerprint"]!=hash(profile)||
       receipt["plan"]!=plan||receipt["planFingerprint"]!=chunk["planFingerprint"]||
       receipt["coverage"].toObject()["processingStatus"]!=i["state"])return {};
    return rid;
}
inline QJsonObject reusablePointer(Store&db,const QJsonObject&cat,const QJsonObject&plan){
    for(auto v:cat["pointers"].toArray()){
        const auto reference=v.toObject();
        if(reference["startMs"]==plan["startMs"]&&reference["endMs"]==plan["endMs"]){
            const auto rid=reference["receiptId"].toString(),project=cat["project"].toString();
            const auto owner=db.get(receiptSpace,rid)["owner"].toString();
            if(selectedOwnerReserved(db,owner,ownerRow(db,project,owner)))continue;
            const auto receipt=verifiedReceipt(db,rid,cat,plan);
            if(!receipt.isEmpty()&&receipt["coverage"].toObject()["processingStatus"]=="complete")return reference;
        }
    }
    return {};
}
inline bool bindAsset(Store&db,const QString&queue,const OwnerPermit&p,qint64 generation,const SourcePermit&source,
                      const QJsonArray&plans){
    if(!sourceValid(source,p.consent))return false;
    bool success=false;
    db.transaction([&]{
        QJsonObject m,s;if(!currentQueue(db,queue,p,generation,m,s)||!sourceValid(source,p.consent))return;
        if(localWorkerRunning(s))return;
        const auto desc=descriptor(m,source.asset),budget=p.consent["budget"].toObject();
        auto i=item(s,source.asset);
        if(i["state"]!="queued"||desc["kind"]!="video"||source.profile["videoStream"].isNull()||
           !num(desc["durationMs"],1,MultimodalEvidence::maxTime)||plans.isEmpty()||plans.size()>maxQueueChunks)return;
        const auto duration=desc["durationMs"].toInteger(),chunkMs=p.consent["chunkMs"].toInteger();
        qint64 position=0,frames=0;
        for(auto v:plans){
            const Range r{position,qMin(duration,position+chunkMs)};
            if(!planValid(v.toObject(),r,p.consent,source.profile))return;
            position=r.b;frames+=v.toObject()["sampling"].toObject()["samples"].toArray().size();
        }
        if(position!=duration||s["plannedFrames"].toInteger()+frames>budget["frames"].toInteger()||
           s["plannedChunks"].toInteger()+plans.size()>budget["chunks"].toInteger()||
           s["plannedMs"].toInteger()+duration>budget["sourceMs"].toInteger())return;
        const auto rowHash=desc["rowHash"].toString(),key=catalogKey(p.project,source.asset,rowHash,source);
        auto cat=db.get(catalogSpace,key);
        if(cat.isEmpty())cat=emptyCatalog(p.project,rowHash,source);
        if(!catalogMatches(cat,p.project,rowHash,source)||!pointersValid(cat["pointers"].toArray()))return;
        QJsonArray chunks;bool all=true;
        for(auto v:plans){
            auto plan=v.toObject();Range planned;if(!MultimodalEvidence::span(plan,planned))return;
            for(auto existing:cat["pointers"].toArray()){
                Range stored;if(!MultimodalEvidence::span(existing.toObject(),stored))return;
                // A changed chunk partition needs a new stable policy
                // fingerprint. Reject before any possible remote dispatch.
                if(MultimodalEvidence::intersects(stored,planned)&&!same(stored,planned))return;
            }
            QJsonObject c{{"plan",plan},{"planFingerprint",hash(plan)},{"state","queued"}};
            // A selected owner binds receipts produced in this batch only.
            // A stale/cancelled/foreign pointer does not consume its lease.
            if(!selectedConsent(p.consent)&&!p.consent["refresh"].toBool()){
                const auto ptr=reusablePointer(db,cat,plan);
                if(!ptr.isEmpty()){c["state"]="complete";c["receiptId"]=ptr["receiptId"];}
            }
            all&=c["state"]=="complete";chunks.append(c);
        }
        i={{"state",all?"complete":"ready"},{"catalogKey",key},{"digest",source.digest},{"profile",source.profile},
           {"chunks",chunks}};setItem(s,source.asset,i);
        s["plannedChunks"]=s["plannedChunks"].toInteger()+plans.size();
        s["plannedFrames"]=s["plannedFrames"].toInteger()+frames;s["plannedMs"]=s["plannedMs"].toInteger()+duration;
        db.put(catalogSpace,key,cat);bump(db,queue,s);
        if(!ownerValid(db,p)||!manifestCurrent(db,m,p)||!sourceValid(source,p.consent))throw StoreError("source grant changed");
        success=true;
    });
    return success;
}
inline bool unsupported(Store&db,const QString&queue,const OwnerPermit&p,qint64 generation,const QString&asset,QString reason){
    const QSet<QString> reasons{"unsupported_type","unsupported_duration","unsupported_stream","source_unavailable","budget_deferred"};
    if(!reasons.contains(reason))return false;bool ok=false;
    db.transaction([&]{QJsonObject m,s;if(!currentQueue(db,queue,p,generation,m,s))return;
        auto i=item(s,asset);if(i["state"]!="queued"||localWorkerRunning(s))return;
        i["state"]=reason;setItem(s,asset,i);bump(db,queue,s);
        if(!ownerValid(db,p)||!manifestCurrent(db,m,p))throw StoreError("owner grant changed");
        ok=true;});return ok;
}
inline bool activeMatches(const QJsonObject&cat,const Lease&lease,const QJsonObject&chunk){
    const auto active=cat["active"].toObject();
    return chunk["state"]=="running"&&chunk["token"]==lease.token&&active["token"]==lease.token&&
        active["queue"]==lease.queue&&active["asset"]==lease.asset&&active["chunk"].toInt(-1)==lease.chunk&&
        active["planFingerprint"]==chunk["planFingerprint"]&&cat["generation"]==chunk["catalogGeneration"]&&
        chunk["catalogStateHash"]==hash(cat);
}
inline Lease reserve(Store&db,const QString&queue,const OwnerPermit&p,qint64 generation,const SourcePermit&source,int ordinal){
    if(!sourceValid(source,p.consent))return {};
    Lease lease;
    db.transaction([&]{
        QJsonObject m,s;if(!currentQueue(db,queue,p,generation,m,s)||!sourceValid(source,p.consent))return;
        auto i=item(s,source.asset);auto chunks=i["chunks"].toArray();
        if(i["digest"]!=source.digest||i["profile"]!=source.profile||ordinal<0||ordinal>=chunks.size())return;
        // One live source per recognition queue keeps staged-file and
        // decoder resources bounded. A source catalogue additionally
        // locks the exact interval across different owner queues.
        const auto allItems=s["items"].toObject();
        for(auto it=allItems.constBegin();it!=allItems.constEnd();++it){
            if(it.value().toObject()["state"]=="running")return;
            for(auto v:it.value().toObject()["chunks"].toArray())if(v.toObject()["state"]=="running")return;
        }
        auto c=chunks[ordinal].toObject();if(c["state"]!="queued")return;
        const auto key=i["catalogKey"].toString(),rowHash=descriptor(m,source.asset)["rowHash"].toString();
        auto cat=db.get(catalogSpace,key);
        if(key!=catalogKey(p.project,source.asset,rowHash,source)||!catalogMatches(cat,p.project,rowHash,source)||
           !cat["active"].toObject().isEmpty()||!pointersValid(cat["pointers"].toArray()))return;
        const auto plan=c["plan"].toObject();Range interval;
        if(!MultimodalEvidence::span(plan,interval)||!planValid(plan,interval,p.consent,source.profile)||hash(plan)!=c["planFingerprint"])return;
        const auto posts=remoteReservation(plan);const auto used=s["usedRemotePosts"].toInteger();
        if(used+posts>p.consent["budget"].toObject()["remotePosts"].toInteger())return;
        const auto token=newId();
        cat["generation"]=cat["generation"].toInteger()+1;
        cat["active"]=QJsonObject{{"token",token},{"queue",queue},{"asset",source.asset},{"chunk",ordinal},{"planFingerprint",c["planFingerprint"]}};
        c["state"]="running";c["phase"]="reserved";c["token"]=token;c["catalogGeneration"]=cat["generation"];
        c["catalogStateHash"]=hash(cat);
        c["visualAttempted"]=false;c["audioAttempted"]=false;c.remove("audioDisposition");
        chunks[ordinal]=c;i["chunks"]=chunks;i["state"]="running";setItem(s,source.asset,i);
        // Consume before the first possible POST. Never refund on an
        // uncertain crash; a resumed owner uses the remaining budget only.
        s["usedRemotePosts"]=used+posts;db.put(catalogSpace,key,cat);bump(db,queue,s);
        if(!ownerValid(db,p)||!manifestCurrent(db,m,p)||!sourceValid(source,p.consent))throw StoreError("source grant changed");
        lease={queue,source.asset,token,ordinal};
    });
    return lease;
}
inline bool leaseCurrent(Store&db,const Lease&lease,const OwnerPermit&p,const SourcePermit&source){
    if(!lease||lease.asset!=source.asset||!sourceValid(source,p.consent))return false;
    const auto s=state(db,lease.queue),m=manifest(db,lease.queue),i=item(s,source.asset);
    if(s["runAllowed"]!=true||s["activeOwner"]!=p.owner||!ownerValid(db,p)||!manifestCurrent(db,m,p)||
       i["digest"]!=source.digest||i["profile"]!=source.profile)return false;
    const auto chunks=i["chunks"].toArray();if(lease.chunk<0||lease.chunk>=chunks.size())return false;
    const auto key=i["catalogKey"].toString(),rowHash=descriptor(m,source.asset)["rowHash"].toString();
    const auto cat=db.get(catalogSpace,key);
    return key==catalogKey(p.project,source.asset,rowHash,source)&&catalogMatches(cat,p.project,rowHash,source)&&
        activeMatches(cat,lease,chunks[lease.chunk].toObject());
}
inline bool beginPhase(Store&db,const Lease&lease,const OwnerPermit&p,qint64 generation,const SourcePermit&source,QString phase){
    if(!leaseCurrent(db,lease,p,source))return false;bool ok=false;
    db.transaction([&]{
        QJsonObject m,s;if(!currentQueue(db,lease.queue,p,generation,m,s)||!leaseCurrent(db,lease,p,source))return;
        auto i=item(s,source.asset);auto chunks=i["chunks"].toArray();auto c=chunks[lease.chunk].toObject();
        const auto plan=c["plan"].toObject();
        const bool visual=!plan["sampling"].toObject()["samples"].toArray().isEmpty(),audio=plan["audioRequested"].toBool();
        if(c["phase"]=="fusion")return;
        if(phase=="visual"&&visual&&!c["visualAttempted"].toBool())c["visualAttempted"]=true;
        else if(phase=="speech"&&audio&&!c["audioAttempted"].toBool()&&!c.contains("audioDisposition"))c["audioAttempted"]=true;
        // Distinguish an explicitly disabled local producer from an actual
        // attempt that returned unavailable without any qualified audio.
        // Neither permits pretending a useful ASR receipt was produced.
        else if((phase=="speech_not_run"||phase=="speech_unavailable")&&audio&&
                !c["audioAttempted"].toBool()&&!c.contains("audioDisposition")){
            c["audioDisposition"]=phase;c["audioAttempted"]=phase=="speech_unavailable";
        }
        else if(phase!="fusion"||(visual&&!c["visualAttempted"].toBool())||
                (audio&&!c["audioAttempted"].toBool()&&c["audioDisposition"]!="speech_not_run"))return;
        c["phase"]=phase;chunks[lease.chunk]=c;i["chunks"]=chunks;setItem(s,source.asset,i);bump(db,lease.queue,s);
        if(!ownerValid(db,p)||!manifestCurrent(db,m,p)||!sourceValid(source,p.consent))throw StoreError("source grant changed");
        ok=true;
    });
    return ok;
}
inline QString itemState(const QJsonArray&chunks){
    bool all=true,partial=false,ready=false;
    for(auto v:chunks){const auto s=v.toObject()["state"].toString();
        if(s=="running")return "running";
        ready|=s=="queued";all&=s=="complete";partial|=s=="partial"||s=="complete";
    }
    return all?"complete":ready?"ready":partial?"partial":"unknown";
}
inline bool commit(Store&db,const Lease&lease,const OwnerPermit&p,qint64 generation,const SourcePermit&source,const ProducerProof&proof){
    if(!leaseCurrent(db,lease,p,source)||!proof.current||!proof.current()||!fingerprint(proof.producerFingerprint)||
       proof.leaseToken!=lease.token||proof.sourceDigest!=source.digest||proof.profileFingerprint!=hash(source.profile)||
       proof.configurationFingerprint!=source.configurationFingerprint)return false;
    bool success=false;
    db.transaction([&]{
        QJsonObject m,s;if(!currentQueue(db,lease.queue,p,generation,m,s)||!leaseCurrent(db,lease,p,source)||!proof.current())return;
        auto i=item(s,source.asset);auto chunks=i["chunks"].toArray();auto c=chunks[lease.chunk].toObject();
        const auto plan=c["plan"].toObject();Range interval;
        if(c["phase"]!="fusion"||proof.planFingerprint!=c["planFingerprint"]||
           hash(plan)!=proof.planFingerprint||!MultimodalEvidence::span(plan,interval))return;
        const auto key=i["catalogKey"].toString();auto cat=db.get(catalogSpace,key);
        const auto raw=db.get(SourceAnalysis::dataSpace,proof.rawRef);
        if(c.contains("audioDisposition")){
            const auto disposition=c["audioDisposition"].toString();
            const auto audio=raw["audio"].toObject();
            // Explicit, canonical negative observation only; reject even
            // a valid transcript or invented receipt on this path.
            if((disposition!="speech_not_run"&&disposition!="speech_unavailable")||
               !proof.audioReceiptFingerprint.isEmpty()||
               audio!=QJsonObject{{"status","unavailable"},{"speech",QJsonArray{}}})return;
        }
        const auto measured=coverage(raw,plan,source.profile,proof.audioReceiptFingerprint);
        if(measured.isEmpty())return;
        const QJsonObject receipt{{"version",version},{"project",p.project},{"owner",p.owner},{"asset",source.asset},
            {"assetRowHash",cat["assetRowHash"]},{"digest",source.digest},{"configurationFingerprint",source.configurationFingerprint},{"profileFingerprint",hash(source.profile)},
            {"plan",plan},{"planFingerprint",proof.planFingerprint},{"rawRef",proof.rawRef},{"chunkId",proof.chunkId},
            {"producerFingerprint",proof.producerFingerprint},{"audioReceiptFingerprint",proof.audioReceiptFingerprint},{"coverage",measured}};
        const auto rid=hash(receipt);const auto old=db.get(receiptSpace,rid);
        if(!old.isEmpty()&&old!=receipt)throw StoreError("immutable recognition receipt conflict");
        QJsonArray pointers;const auto prior=cat["pointers"].toArray();
        if(!pointersValid(prior))return;
        for(auto v:prior){
            Range r;if(!MultimodalEvidence::span(v.toObject(),r))return;
            if(same(r,interval))continue; // exact interval refresh replaces only current pointer
            if(MultimodalEvidence::intersects(r,interval))return; // never two active overlapping intervals
            const auto priorReceipt=verifiedReceipt(db,v.toObject()["receiptId"].toString(),cat);
            const auto priorPlan=priorReceipt["plan"].toObject();
            if(priorReceipt.isEmpty()||priorPlan["startMs"]!=v.toObject()["startMs"]||priorPlan["endMs"]!=v.toObject()["endMs"])return;
            pointers.append(v);
        }
        if(pointers.size()>=maxQueueChunks)return;
        pointers.append(QJsonObject{{"startMs",interval.a},{"endMs",interval.b},{"receiptId",rid}});
        QList<QJsonObject> sorted;for(auto v:pointers)sorted.append(v.toObject());
        std::sort(sorted.begin(),sorted.end(),[](const auto&a,const auto&b){return a["startMs"].toInteger()<b["startMs"].toInteger();});
        pointers={};for(const auto&v:sorted)pointers.append(v);
        if(!pointersValid(pointers))return;
        // Receipt is inserted and revalidated in the same transaction as
        // the pointer. An already committed raw/derived orphan remains
        // immutable/private if this CAS rolls back, never "current" here.
        // Future quota GC may remove only unreferenced temporary/orphan
        // generated data after auditing all current and retained receipts;
        // no original asset deletion and no GC by digest alone.
        if(old.isEmpty())db.put(receiptSpace,rid,receipt);
        if(verifiedReceipt(db,rid,cat,plan)!=receipt)throw StoreError("raw or derived recognition receipt invalid");
        cat["pointers"]=pointers;cat["active"]=QJsonObject{};cat["generation"]=cat["generation"].toInteger()+1;
        db.put(catalogSpace,key,cat);
        c.remove("token");c.remove("catalogGeneration");c.remove("catalogStateHash");c["receiptId"]=rid;
        c["state"]=measured["processingStatus"];c["phase"]="committed";
        chunks[lease.chunk]=c;i["chunks"]=chunks;i["state"]=itemState(chunks);setItem(s,source.asset,i);bump(db,lease.queue,s);
        if(!ownerValid(db,p)||!manifestCurrent(db,m,p)||!sourceValid(source,p.consent)||!proof.current())
            throw StoreError("source grant changed before catalogue publication");
        success=true;
    });
    return success;
}
// No failure triggers a retry. Another independent queued asset may
// continue, but this interval needs a distinct explicit owner resume.
inline bool fail(Store&db,const Lease&lease,const OwnerPermit&p,qint64 generation,const SourcePermit&source,QString reason){
    if(!QStringList{"cancelled","unavailable","source_changed","provider_failed","verification_failed"}.contains(reason))return false;
    bool ok=false;
    db.transaction([&]{QJsonObject m,s;if(!currentQueue(db,lease.queue,p,generation,m,s)||!leaseCurrent(db,lease,p,source))return;
        auto i=item(s,source.asset);auto chunks=i["chunks"].toArray();auto c=chunks[lease.chunk].toObject();
        const auto key=i["catalogKey"].toString();auto cat=db.get(catalogSpace,key);
        cat["active"]=QJsonObject{};cat["generation"]=cat["generation"].toInteger()+1;db.put(catalogSpace,key,cat);
        c.remove("token");c.remove("catalogGeneration");c.remove("catalogStateHash");c["state"]="failed";c["phase"]=reason;
        chunks[lease.chunk]=c;i["chunks"]=chunks;i["state"]=itemState(chunks);setItem(s,source.asset,i);bump(db,lease.queue,s);
        if(!ownerValid(db,p)||!manifestCurrent(db,m,p))throw StoreError("owner grant changed");ok=true;});return ok;
}
// Local-only exact lease interruption: source change/cancel may make the
// original proof invalid before fail() can run. This cannot start work or
// promote evidence; it releases only the matching private active lease.
inline bool interruptLease(Store&db,const Lease&lease,qint64 generation,QString reason){
    if(!lease||!QStringList{"cancelled","source_changed","owner_changed","interrupted"}.contains(reason))return false;
    bool ok=false;db.transaction([&]{
        auto s=state(db,lease.queue);if(s.isEmpty()||s["generation"].toInteger(-1)!=generation)return;
        auto i=item(s,lease.asset);auto chunks=i["chunks"].toArray();
        if(lease.chunk<0||lease.chunk>=chunks.size())return;
        auto c=chunks[lease.chunk].toObject();const auto key=i["catalogKey"].toString();
        auto cat=db.get(catalogSpace,key);
        if(!activeMatches(cat,lease,c))return;
        cat["active"]=QJsonObject{};cat["generation"]=cat["generation"].toInteger()+1;db.put(catalogSpace,key,cat);
        c.remove("token");c.remove("catalogGeneration");c.remove("catalogStateHash");c["state"]="interrupted";c["phase"]=reason;
        chunks[lease.chunk]=c;i["chunks"]=chunks;i["state"]=itemState(chunks);setItem(s,lease.asset,i);bump(db,lease.queue,s);
        ok=true;
    });return ok;
}
// v2 local modalities have one whole-source reservation (no visual
// samples/posts). The native preflight qualifies codec/encoding and actual
// source bytes; a filename or an imported row's kind alone is eligibility.
// The separately typed producer must enforce these caps when decoding/parsing.
inline const QString localCatalogSpace="sourceUnderstandingCatalog/v2/localCurrent",
    localReceiptSpace="sourceUnderstandingCatalog/v2/localReceipt";
inline constexpr qint64 maxLocalWavBytes=128LL*1024*1024,maxLocalSrtBytes=4LL*1024*1024;
inline constexpr qint64 maxLocalAudioMs=60LL*60*1000,maxLocalCues=10000;
struct LocalSourcePermit{
    QString asset,digest,configurationFingerprint,profileFingerprint,kind;
    qint64 bytes=0,sourceMs=0,cueLimit=0;
    std::function<bool()> current; // independently verified source bytes, local producer profile and consent
};
struct LocalLease{
    QString queue,asset,token;
    qint64 generation=-1;
    explicit operator bool()const{return !token.isEmpty();}
};
enum class LocalDisposition { Complete,Partial,Unknown,Unsupported,Failed };
struct LocalVerifiedReceipt {
    QJsonObject binding;
    LocalDisposition disposition=LocalDisposition::Unknown;
    QString producerReceiptId;
    // Audio: decoded PCM interval length only, never ASR completeness.
    // Authored SRT: UNION of positive authored cue intervals (not file clock
    // extent and not observed speech); overlapping cues count once.
    qint64 observedMs=0,cues=0,authoredClockEndMs=0;
};
// Host-exclusive adapter: verify the independently stored modality-specific
// receipt, not arbitrary model JSON. Return its exact binding and measured
// outcome (including explicit bounded negative results). No network or edit.
using LocalVerifier=std::function<std::optional<LocalVerifiedReceipt>(const QJsonObject&binding)>;
inline bool localSourceValid(const LocalSourcePermit&s,const QJsonObject&consent){
    const bool audio=isLocalAudio(s.kind),subtitle=s.kind=="subtitle_srt";
    return (audio||subtitle)&&localApproved(consent,s.kind)&&id(s.asset)&&fingerprint(s.digest)&&
        fingerprint(s.profileFingerprint)&&fingerprint(s.configurationFingerprint)&&s.configurationFingerprint==consent["configurationFingerprint"]&&
        s.bytes>0&&s.bytes<=(s.kind=="audio_wav48"?2LL*48000*600+1024*1024:audio?maxLocalWavBytes:maxLocalSrtBytes)&&s.bytes<=consent["budget"].toObject()["sourceBytes"].toInteger()&&
        s.sourceMs>0&&s.sourceMs<=consent["budget"].toObject()["sourceMs"].toInteger()&&
        s.sourceMs<=(s.kind=="audio_wav48"?600000:audio?maxLocalAudioMs:maxQueueMs)&&s.cueLimit>=0&&s.cueLimit<=maxLocalCues&&
        (audio?s.cueLimit==0:s.cueLimit>0)&&s.current&&s.current();
}
inline bool selectedCacheNamespace(const QJsonObject&consent){
    return selectedConsent(consent)&&consent["refresh"]==true;
}
inline bool localPlanScopeMatches(const QJsonObject&plan,const QJsonObject&consent){
    return selectedCacheNamespace(consent)?plan["authorityScope"]=="selected_imported":!plan.contains("authorityScope");
}
inline QJsonObject localPlan(const LocalSourcePermit&s,const QJsonObject&consent={}){
    QJsonObject plan{{"digest",s.digest},{"configurationFingerprint",s.configurationFingerprint},{"profileFingerprint",s.profileFingerprint},
        {"kind",s.kind},{"sourceBytes",s.bytes},{"sourceMs",s.sourceMs},{"cueLimit",s.cueLimit}};
    if(selectedCacheNamespace(consent))plan["authorityScope"]="selected_imported";
    return plan;
}
inline QJsonObject localIdentity(const QString&project,const QString&asset,const QString&rowHash,const QJsonObject&plan){
    // Adjustable work limits do not make another concurrent source lock.
    QJsonObject identity{{"version",localVersion},{"project",project},{"asset",asset},{"rowHash",rowHash},
        {"digest",plan["digest"]},{"configurationFingerprint",plan["configurationFingerprint"]},
        {"profileFingerprint",plan["profileFingerprint"]},{"kind",plan["kind"]},{"sourceBytes",plan["sourceBytes"]}};
    if(plan["authorityScope"]=="selected_imported")identity["authorityScope"]=plan["authorityScope"];
    return identity;
}
inline QString localKey(const QString&project,const QString&asset,const QString&rowHash,const QJsonObject&plan){
    return hash(localIdentity(project,asset,rowHash,plan));
}
inline QJsonObject localBinding(const QString&queue,const QString&owner,const QString&project,const QString&asset,
                                const QString&rowHash,const QJsonObject&plan,const QString&token,qint64 generation){
    return {{"version",localVersion},{"queue",queue},{"project",project},{"owner",owner},{"asset",asset},
        {"rowHash",rowHash},{"plan",plan},{"token",token},{"generation",generation}};
}
inline bool localActiveMatches(const LocalLease&lease,const QJsonObject&i,const QJsonObject&cat){
    const auto binding=i["localBinding"].toObject();
    return lease&&i["state"]=="running"&&binding["queue"]==lease.queue&&binding["asset"]==lease.asset&&
        binding["token"]==lease.token&&binding["generation"].toInteger(-1)==lease.generation&&
        cat["active"]==binding&&cat["identity"]==localIdentity(binding["project"].toString(),lease.asset,binding["rowHash"].toString(),binding["plan"].toObject())&&
        i["localCatalogKey"]==localKey(binding["project"].toString(),lease.asset,binding["rowHash"].toString(),binding["plan"].toObject());
}
inline LocalLease reserveLocal(Store&db,const QString&queue,const OwnerPermit&p,qint64 generation,const LocalSourcePermit&source){
    if(!localSourceValid(source,p.consent))return {};
    LocalLease lease;
    db.transaction([&]{
        QJsonObject m,s;if(!currentQueue(db,queue,p,generation,m,s)||!localSourceValid(source,p.consent))return;
        auto i=item(s,source.asset);
        const auto desc=descriptor(m,source.asset),plan=localPlan(source,p.consent),budget=p.consent["budget"].toObject();
        if(i["state"]!="queued"||!localKindMatches(desc["kind"].toString(),source.kind)||
           !i["chunks"].toArray().isEmpty())return;
        const auto rowHash=desc["rowHash"].toString();
        if(!fingerprint(rowHash))return;
        const auto all=s["items"].toObject();
        for(auto it=all.constBegin();it!=all.constEnd();++it){
            const auto other=it.value().toObject();
            if(other["state"]=="running")return;
            for(auto v:other["chunks"].toArray())if(v.toObject()["state"]=="running")return;
        }
        const auto key=localKey(p.project,source.asset,rowHash,plan);
        if(i.contains("localPlan")){
            // Resume uses the already charged plan, never a different byte
            // identity/profile disguised as the same work unit.
            if(i["localPlan"]!=plan||i["localCatalogKey"]!=key)return;
        }else{
            if(s["plannedChunks"].toInteger()+1>budget["chunks"].toInteger()||
                s["plannedMs"].toInteger()+source.sourceMs>budget["sourceMs"].toInteger()||
                s["plannedLocalBytes"].toInteger()+source.bytes>budget["sourceBytes"].toInteger())return;
            s["plannedChunks"]=s["plannedChunks"].toInteger()+1;
            s["plannedMs"]=s["plannedMs"].toInteger()+source.sourceMs;
            s["plannedLocalBytes"]=s["plannedLocalBytes"].toInteger()+source.bytes;
        }
        auto cat=db.get(localCatalogSpace,key);
        const auto identity=localIdentity(p.project,source.asset,rowHash,plan);
        if(cat.isEmpty())cat={{"identity",identity},{"active",QJsonObject{}}};
        if(cat["identity"]!=identity||!cat["active"].isObject()||!cat["active"].toObject().isEmpty())return;
        const auto token=newId();const auto binding=localBinding(queue,p.owner,p.project,source.asset,rowHash,plan,token,generation+1);
        i["localPlan"]=plan;i["localCatalogKey"]=key;i["localBinding"]=binding;i["state"]="running";
        i.remove("localReceiptId");i.remove("localFailure");
        cat["active"]=binding;db.put(localCatalogSpace,key,cat);
        setItem(s,source.asset,i);bump(db,queue,s);
        if(!ownerValid(db,p)||!manifestCurrent(db,m,p)||!localSourceValid(source,p.consent))throw StoreError("local source grant changed");
        lease={queue,source.asset,token,generation+1};
    });
    return lease;
}
inline bool localLeaseCurrent(Store&db,const LocalLease&lease,const OwnerPermit&p,qint64 generation,const LocalSourcePermit&source){
    if(!lease||lease.asset!=source.asset||generation!=lease.generation||!localSourceValid(source,p.consent))return false;
    QJsonObject m,s;
    if(!currentQueue(db,lease.queue,p,generation,m,s))return false;
    const auto i=item(s,source.asset),desc=descriptor(m,source.asset),plan=localPlan(source,p.consent);
    const auto key=localKey(p.project,source.asset,desc["rowHash"].toString(),plan);
    const auto cat=db.get(localCatalogSpace,key);
    return localKindMatches(desc["kind"].toString(),source.kind)&&i["localPlan"]==plan&&i["localCatalogKey"]==key&&
        i["localBinding"]==localBinding(lease.queue,p.owner,p.project,source.asset,desc["rowHash"].toString(),plan,lease.token,generation)&&
        localActiveMatches(lease,i,cat);
}
inline QString localDispositionName(LocalDisposition d){
    switch(d){
    case LocalDisposition::Complete:return "complete";
    case LocalDisposition::Partial:return "partial";
    case LocalDisposition::Unknown:return "unknown";
    case LocalDisposition::Unsupported:return "unsupported_stream";
    case LocalDisposition::Failed:return "failed";
    }return {};
}
// Must be called INSIDE the caller's Store transaction alongside its
// modality-specific producer receipt put. Caller MUST roll back the whole
// transaction if this returns false; this method never opens a transaction.
// The adapter is trusted native code only and does not accept model replies.
inline bool commitLocalInTransaction(Store&db,const LocalLease&lease,const OwnerPermit&p,qint64 generation,
                                     const LocalSourcePermit&source,const LocalVerifier&verify){
    if(!db.writeTransactionActive()||!verify||!localLeaseCurrent(db,lease,p,generation,source))return false;
    auto s=state(db,lease.queue),i=item(s,source.asset);
    const auto m=manifest(db,lease.queue),binding=i["localBinding"].toObject();
    const auto verified=verify(binding);
    if(!verified||verified->binding!=binding||!fingerprint(verified->producerReceiptId))return false;
    const auto status=localDispositionName(verified->disposition);
    if(status.isEmpty()||verified->observedMs<0||verified->observedMs>source.sourceMs||
       verified->cues<0||verified->cues>source.cueLimit)return false;
    const bool observation=verified->disposition==LocalDisposition::Complete||verified->disposition==LocalDisposition::Partial;
    if(observation?(verified->observedMs<=0||(source.kind=="subtitle_srt"&&verified->cues<=0)):
       (verified->observedMs!=0||verified->cues!=0))return false;
    if(isLocalAudio(source.kind)){
        if(source.kind=="audio_wav48"&&verified->disposition!=LocalDisposition::Partial)return false;
        if(verified->authoredClockEndMs!=0||
           (verified->disposition==LocalDisposition::Complete&&verified->observedMs!=source.sourceMs))return false;
    }else if(verified->authoredClockEndMs<verified->observedMs||verified->authoredClockEndMs>source.sourceMs||
              (!observation&&verified->authoredClockEndMs!=0))return false;
    if(!localLeaseCurrent(db,lease,p,generation,source))return false;
    const auto key=i["localCatalogKey"].toString();auto cat=db.get(localCatalogSpace,key);
    const QJsonObject receipt{{"binding",binding},{"status",status},{"producerReceiptId",verified->producerReceiptId},
        {"modality",source.kind},{"coverageBasis",isLocalAudio(source.kind)?"decoded_pcm_interval_only":"authored_cue_union_only"},
        {"observedMs",verified->observedMs},{"cues",verified->cues},{"authoredClockEndMs",verified->authoredClockEndMs}};
    const auto rid=hash(receipt);const auto old=db.get(localReceiptSpace,rid);
    if(!old.isEmpty()&&old!=receipt)throw StoreError("immutable local recognition receipt conflict");
    if(old.isEmpty())db.put(localReceiptSpace,rid,receipt);
    // Negative results are terminal records, but never promoted as evidence.
    if(observation)cat["currentReceiptId"]=rid;
    cat["active"]=QJsonObject{};db.put(localCatalogSpace,key,cat);
    i.remove("localBinding");i["state"]=status;i["localReceiptId"]=rid;setItem(s,source.asset,i);bump(db,lease.queue,s);
    if(!ownerValid(db,p)||!manifestCurrent(db,m,p)||!localSourceValid(source,p.consent))
        throw StoreError("local source grant changed before catalogue publication");
    return true;
}
inline bool interruptLocalLease(Store&db,const LocalLease&lease,QString reason){
    if(!lease||!QStringList{"cancelled","source_changed","owner_changed","interrupted","verification_failed"}.contains(reason))return false;
    bool ok=false;
    db.transaction([&]{
        auto s=state(db,lease.queue);if(s["generation"].toInteger(-1)!=lease.generation)return;
        auto i=item(s,lease.asset);const auto key=i["localCatalogKey"].toString();auto cat=db.get(localCatalogSpace,key);
        if(!localActiveMatches(lease,i,cat))return;
        cat["active"]=QJsonObject{};db.put(localCatalogSpace,key,cat);i.remove("localBinding");
        i["state"]="failed";i["localFailure"]=reason;setItem(s,lease.asset,i);bump(db,lease.queue,s);ok=true;
    });
    return ok;
}
// Safe local interruption even when the original owner/route is stale.
// On startup call this instead of the generic running->queued recovery.
// No source bytes, model calls, or automatic resume. Keep existing current
// pointers and consumed budget; release only the exact interrupted lease.
inline bool recoverCold(Store&db,const QString&queue,qint64 generation,QString interruption="needs_owner_resume"){
    if(interruption!="needs_owner_resume"&&interruption!="cancelled")return false;
    bool ok=false;
    db.transaction([&]{
        auto s=state(db,queue);if(s.isEmpty()||s["generation"].toInteger(-1)!=generation)return;
        auto items=s["items"].toObject();bool pending=false,hadRunning=false;
        for(auto it=items.begin();it!=items.end();++it){
            auto i=it.value().toObject();auto chunks=i["chunks"].toArray();bool changed=false;
            pending|=i["state"]=="queued"||i["state"]=="ready"||i["state"]=="running";
            if(i.contains("localPlan")){
                pending|=i["state"]=="failed";
                if(i["state"]=="running"){
                    hadRunning=true;pending=true;
                    const auto binding=i["localBinding"].toObject();const auto key=i["localCatalogKey"].toString();
                    auto cat=db.get(localCatalogSpace,key);
                    const LocalLease lease{queue,it.key(),binding["token"].toString(),binding["generation"].toInteger(-1)};
                    if(!localActiveMatches(lease,i,cat))throw StoreError("invalid local recovery lease");
                    cat["active"]=QJsonObject{};db.put(localCatalogSpace,key,cat);
                    i.remove("localBinding");i["state"]="queued";i["localFailure"]=interruption;it.value()=i;
                }
                continue;
            }
            for(qsizetype ordinal=0;ordinal<chunks.size();++ordinal){
                auto c=chunks[ordinal].toObject();
                if(c["state"]=="queued"||c["state"]=="failed"||c["state"]=="interrupted")pending=true;
                if(c["state"]!="running")continue;
                hadRunning=true;const auto key=i["catalogKey"].toString();auto cat=db.get(catalogSpace,key);
                Lease lease{queue,it.key(),c["token"].toString(),int(ordinal)};
                if(lease&&activeMatches(cat,lease,c)){
                    cat["active"]=QJsonObject{};cat["generation"]=cat["generation"].toInteger()+1;db.put(catalogSpace,key,cat);
                }
                c.remove("token");c.remove("catalogGeneration");c.remove("catalogStateHash");c["state"]="interrupted";c["phase"]=interruption;
                chunks[ordinal]=c;changed=true;pending=true;
            }
            if(changed){i["chunks"]=chunks;i["state"]=itemState(chunks);it.value()=i;}
        }
        const bool scoped=manifest(db,queue).contains("selectedImportedHash")||!db.get(selectedQueueSpace,queue).isEmpty();
        if((!pending&&!(scoped&&s["runAllowed"]==true))||
           (!hadRunning&&s["runAllowed"]==false&&s["interruption"]==interruption))return;
        s["items"]=items;s["runAllowed"]=false;s["interruption"]=interruption;bump(db,queue,s);ok=true;
    });
    return ok;
}
inline bool resume(Store&db,const QString&queue,const OwnerPermit&newOwner,qint64 generation,const PrivateResumeSeal&seal={}){
    // A stopped selection has no reusable grant. Require a fresh review.
    if(newOwner.consent["mode"]!="all_imported"||!ownerValid(db,newOwner,queue,generation))return false;bool ok=false;
    db.transaction([&]{
        const auto m=manifest(db,queue);auto s=state(db,queue);
        if(s.isEmpty()||s["generation"].toInteger(-1)!=generation||s["activeOwner"]==newOwner.owner||
           !manifestCurrent(db,m,newOwner)||!ownerValid(db,newOwner,queue,generation))return;
        auto items=s["items"].toObject();bool queued=false;
        for(auto it=items.begin();it!=items.end();++it){
            auto i=it.value().toObject();auto chunks=i["chunks"].toArray();bool changed=false;
            queued|=i["state"]=="queued";
            if(i.contains("localPlan")){
                if(i["state"]=="running")return;
                if(i["state"]=="failed"){i["state"]="queued";i.remove("localFailure");it.value()=i;queued=true;}
                continue;
            }
            for(qsizetype j=0;j<chunks.size();++j){
                auto c=chunks[j].toObject();if(c["state"]=="running")return;
                if(c["state"]=="failed"||c["state"]=="interrupted"){
                    c["state"]="queued";c.remove("phase");c.remove("visualAttempted");c.remove("audioAttempted");c.remove("audioDisposition");chunks[j]=c;changed=true;
                }
                queued|=c["state"]=="queued";
            }
            if(changed){i["chunks"]=chunks;i["state"]=itemState(chunks);it.value()=i;}
        }
        if(!queued)return;
        if(seal&&!seal(m,generation))throw PrivateSealRejected("private recognition resume envelope conflict");
        s["items"]=items;s["runAllowed"]=true;s["activeOwner"]=newOwner.owner;s.remove("interruption");bump(db,queue,s);
        if(!ownerValid(db,newOwner,queue,generation)||!manifestCurrent(db,m,newOwner))throw StoreError("owner resume authorization changed");
        ok=true;
    });return ok;
}
// Query candidates are private receipts of current project+asset only. A
// narrower caller may retrieve intersecting *receipt references*, not their
// unrestricted content; the independent B1 query projector must filter
// actual observations to the authorized intersection before any egress.
inline QList<CurrentReceipt> currentReferences(Store&db,const QueryPermit&q){
    const auto &source=q.source;
    if(!id(q.project)||!id(q.owner)||!id(source.asset)||!q.currentScope||!q.currentScope()||
       !source.current||!source.current()||!fingerprint(source.digest)||!fingerprint(source.configurationFingerprint)||
       source.bytes<=0||source.bytes>maxSourceBytes||!SourceUnderstanding::profileValid(source.profile))return {};
    const auto doc=actualDocument(db,q.project,q.revision),owner=ownerRow(db,q.project,q.owner),asset=assetRow(doc,source.asset);
    if(doc.isEmpty()||owner.isEmpty()||asset.isEmpty()||!num(asset["durationMs"],1,MultimodalEvidence::maxTime))return {};
    QList<Range> allowed;if(!SourceUnderstanding::parseRanges(q.allowedRanges,allowed))return {};
    for(auto r:allowed)if(r.b>asset["durationMs"].toInteger())return {};
    const auto rowHash=hash(asset),key=catalogKey(q.project,source.asset,rowHash,source);const auto cat=db.get(catalogSpace,key);
    if(!catalogMatches(cat,q.project,rowHash,source)||!pointersValid(cat["pointers"].toArray()))return {};
    QList<CurrentReceipt> out;
    for(auto v:cat["pointers"].toArray()){
        const auto pointer=v.toObject();Range interval;
        if(!MultimodalEvidence::span(pointer,interval))return {};
        bool overlap=false;for(auto r:allowed)overlap|=MultimodalEvidence::intersects(r,interval);
        if(!overlap)continue;
        const auto rid=pointer["receiptId"].toString();const auto receipt=verifiedReceipt(db,rid,cat);
        if(receipt.isEmpty()||receipt["plan"].toObject()["startMs"]!=pointer["startMs"]||
           receipt["plan"].toObject()["endMs"]!=pointer["endMs"])return {};
        out.append({rid,receipt["rawRef"].toString(),receipt["chunkId"].toString(),interval,receipt["coverage"].toObject()});
    }
    if(!q.currentScope()||!source.current()||hash(assetRow(actualDocument(db,q.project,q.revision),source.asset))!=rowHash)return {};
    return out;
}
} // namespace SourceUnderstandingCatalog
