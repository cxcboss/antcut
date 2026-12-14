#pragma once
#include "sourceunderstandingcatalog.h"
#include "sourceprofileprobe.h"
#include <thread>

// Isolated versioned opt-in contract atop the existing durable catalogue.
// No default route, filesystem, provider, decoder or worker here.
// All callbacks MUST be established independently by the native owner and
// actual held source/staging/runtime qualification; pure fixtures simulate.
namespace LongSourceRecognition {
namespace C=SourceUnderstandingCatalog;
namespace U=SourceUnderstanding;
inline constexpr int version=1;
inline constexpr qint64 maxAggregateBytes=2*C::maxSourceBytes;
inline const QString consentField="longSourceRecognitionConsent",bytesField="longSourceRecognitionBytes";
inline const QString originalEnvelopeSpace="longSourceRecognition/v1/original",
    ownerGrantSpace="longSourceRecognition/v1/owner";
inline bool enabled(){return qEnvironmentVariableIntValue("ANTCUT_LONG_SOURCE_RECOGNITION_ENABLE")==1;}
inline bool policyValid(const QJsonObject&p){
    if(!C::exactKeys(p,{"version","kind","chunkMs","sampleWindowMs","maxAssetMs","maxTotalSourceBytes",
        "maxEdge","quality","workers","decoderThreads"})||p["version"]!=version||p["kind"]!="long_exact_partition_midpoint")return false;
    const auto chunk=p["chunkMs"].toInteger(),window=p["sampleWindowMs"].toInteger();
    return C::num(p["chunkMs"],30000,120000)&&(chunk==30000||chunk==60000||chunk==120000)&&
        C::num(p["sampleWindowMs"],2500,5000)&&(window==2500||window==5000)&&
        C::num(p["maxAssetMs"],1,C::maxQueueMs)&&C::num(p["maxTotalSourceBytes"],1,maxAggregateBytes)&&
        C::num(p["maxEdge"],1,1024)&&C::num(p["quality"],30,90)&&
        C::num(p["workers"],1,2)&&C::num(p["decoderThreads"],1,2);
}
inline bool consentValid(const QJsonObject&o){
    if(!C::exactKeys(o,{"version","kind","policy","catalogConsent"})||o["version"]!=version||
       o["kind"]!="long_source_owner_opt_in")return false;
    const auto p=o["policy"].toObject(),c=o["catalogConsent"].toObject(),b=c["budget"].toObject();
    return policyValid(p)&&C::consentValid(c)&&c["version"]==C::version&&c["samplingPolicyFingerprint"]==C::hash(p)&&
        c["chunkMs"]==p["chunkMs"]&&p["maxAssetMs"].toInteger()<=c["chunkMs"].toInteger()*b["chunks"].toInteger()&&
        p["maxAssetMs"].toInteger()<=b["sourceMs"].toInteger()&&b["sourceBytes"].toInteger()<=p["maxTotalSourceBytes"].toInteger();
}
inline QJsonObject consent(const QJsonObject&policy,const QString&configuration,const QJsonObject&budget,
                           bool visual=true,bool speech=true,bool refresh=false){
    const QJsonObject c{{"version",C::version},{"mode","all_imported"},{"remoteVisual",visual},
        {"localSpeech",speech},{"refresh",refresh},{"samplingPolicyFingerprint",C::hash(policy)},
        {"configurationFingerprint",configuration},{"chunkMs",policy["chunkMs"]},{"budget",budget}};
    const QJsonObject out{{"version",version},{"kind","long_source_owner_opt_in"},{"policy",policy},{"catalogConsent",c}};
    return consentValid(out)?out:QJsonObject{};
}
struct Owner {
    C::OwnerPermit permit;
    QJsonObject longConsent,byteManifest; // exact asset ID -> read-only qualified source byte size
};
inline bool outerCurrent(Store&db,const Owner&o){
    if(!enabled()||!consentValid(o.longConsent)||o.permit.consent!=o.longConsent["catalogConsent"]||
       !o.permit.current||!o.permit.current())return false;
    const auto row=C::ownerRow(db,o.permit.project,o.permit.owner),doc=C::actualDocument(db,o.permit.project,o.permit.revision);
    if(doc.isEmpty()||row.isEmpty()||row[consentField]!=o.longConsent||row[bytesField]!=o.byteManifest||
       row["analysisOnly"]!=true||row["sourceUnderstandingConsent"]!=o.permit.consent||
       row["sourceUnderstandingBasis"]!=C::ownerBasisFor(doc))return false;
    const auto budget=o.permit.consent["budget"].toObject(),policy=o.longConsent["policy"].toObject();
    QSet<QString> seen;qint64 total=0,ms=0,expectedChunks=0,expectedFrames=0,expectedPosts=0;
    // No implicit subset when budget is insufficient. All imported video
    // must be explicitly inventoried; unsupported non-video not included.
    for(auto v:doc["assets"].toArray()){
        const auto a=v.toObject();if(!Edit::isImportedAsset(a)||a["kind"]!="video")continue;
        const auto id=a["id"].toString();qint64 bytes,duration;
        if(!C::id(id)||seen.contains(id)||!C::n(o.byteManifest[id],bytes,budget["sourceBytes"].toInteger())||bytes<=0||
           !C::n(a["durationMs"],duration,policy["maxAssetMs"].toInteger())||duration<=0)return false;
        if(total>policy["maxTotalSourceBytes"].toInteger()-bytes||
           total>budget["sourceBytes"].toInteger()-bytes||ms>budget["sourceMs"].toInteger()-duration)return false;
        total+=bytes;ms+=duration;seen.insert(id);
        const auto chunk=policy["chunkMs"].toInteger();
        expectedChunks+=(duration-1)/chunk+1;
        if(expectedChunks>budget["chunks"].toInteger())return false;
        if(o.permit.consent["remoteVisual"]==true){
            const auto window=policy["sampleWindowMs"].toInteger();
            for(qint64 start=0;start<duration;start+=chunk){
                const auto frames=(qMin(duration,start+chunk)-start-1)/window+1;
                expectedFrames+=frames;expectedPosts+=2*((frames+3)/4);
                if(expectedFrames>budget["frames"].toInteger()||expectedPosts>budget["remotePosts"].toInteger())return false;
            }
        }
    }
    return !seen.isEmpty()&&seen.size()==o.byteManifest.size()&&seen.size()<=budget["assets"].toInteger();
}
// The mutable chat rows are not the original byte/consent authority.
// These two private records are minted atomically with the actual
// catalogue create/resume, hash-sealed and never overwritten.
inline QString ownerKey(const Owner&o){return o.permit.project+"/"+o.permit.owner;}
inline QJsonObject sealBody(QJsonObject body){body["fingerprint"]=C::hash(body);return body;}
inline bool sealedBody(const QJsonObject&record){
    auto body=record;const auto fp=body.take("fingerprint").toString();
    return C::fingerprint(fp)&&C::hash(body)==fp;
}
inline QJsonObject expectedOriginal(const QString&queue,const QJsonObject&m,const Owner&o,const QJsonObject&doc){
    return sealBody({{"version",version},{"queue",queue},{"project",o.permit.project},{"originOwner",m["owner"]},
        {"revision",o.permit.revision},{"basis",C::ownerBasisFor(doc)},{"longConsent",o.longConsent},
        {"byteManifest",o.byteManifest}});
}
inline QJsonObject expectedGrant(const QString&queue,const QJsonObject&original,const Owner&o,qint64 resumeGeneration){
    return sealBody({{"version",version},{"queue",queue},{"project",o.permit.project},{"owner",o.permit.owner},
        {"originFingerprint",original["fingerprint"]},{"resumeGeneration",resumeGeneration}});
}
inline bool originalCurrent(Store&db,const QString&queue,const Owner&o){
    const auto m=C::manifest(db,queue);
    const auto original=C::ownerRow(db,o.permit.project,m["owner"].toString()),doc=C::actualDocument(db,o.permit.project,o.permit.revision);
    const auto envelope=db.get(originalEnvelopeSpace,queue);
    if(doc.isEmpty()||m["project"]!=o.permit.project||m["consent"]!=o.permit.consent||
       m["revision"].toInteger(-1)!=o.permit.revision||!sealedBody(envelope)||
       envelope!=expectedOriginal(queue,m,o,doc)||original["analysisOnly"]!=true||
       original["sourceUnderstandingConsent"]!=o.permit.consent||original["sourceUnderstandingBasis"]!=envelope["basis"]||
       original[consentField]!=envelope["longConsent"]||original[bytesField]!=envelope["byteManifest"]||original.contains("sourceUnderstandingResume"))return false;
    // Verify the initial owner's separately bound grant as well. A same-ID
    // owner cannot silently mint a different queue using changed consent.
    auto origin=o;origin.permit.owner=m["owner"].toString();
    const auto initial=db.get(ownerGrantSpace,ownerKey(origin));
    return sealedBody(initial)&&initial==expectedGrant(queue,envelope,origin,-1);
}
inline bool grantCurrent(Store&db,const QString&queue,const Owner&o){
    if(!originalCurrent(db,queue,o))return false;
    const auto original=db.get(originalEnvelopeSpace,queue),grant=db.get(ownerGrantSpace,ownerKey(o));
    if(!sealedBody(grant))return false;
    const auto n=grant["resumeGeneration"].toInteger(-2);
    if(n< -1||grant!=expectedGrant(queue,original,o,n))return false;
    const auto row=C::ownerRow(db,o.permit.project,o.permit.owner);
    if(n==-1)return original["originOwner"]==o.permit.owner&&!row.contains("sourceUnderstandingResume");
    return original["originOwner"]!=o.permit.owner&&
        row["sourceUnderstandingResume"]==QJsonObject{{"queueId",queue},{"generation",n}};
}
inline C::OwnerPermit qualifiedOwner(Store&db,const Owner&o,const QString&queue){
    auto p=o.permit;
    p.current=[&db,o,queue]{return outerCurrent(db,o)&&grantCurrent(db,queue,o);};
    return p;
}
inline QString create(Store&db,const Owner&o){
    if(!outerCurrent(db,o)||C::ownerRow(db,o.permit.project,o.permit.owner).contains("sourceUnderstandingResume"))return {};
    try{
        QString boundQueue;auto p=o.permit;
        p.current=[&]{return outerCurrent(db,o)&&(boundQueue.isEmpty()||grantCurrent(db,boundQueue,o));};
        return C::createAllImported(db,p,[&](const QString&queue,const QJsonObject&m,bool fresh){
            if(!db.writeTransactionActive()||!outerCurrent(db,o)||m["owner"]!=o.permit.owner||m["project"]!=o.permit.project)return false;
            const auto doc=C::actualDocument(db,o.permit.project,o.permit.revision);
            const auto original=expectedOriginal(queue,m,o,doc),grant=expectedGrant(queue,original,o,-1);
            const auto old=db.get(originalEnvelopeSpace,queue),oldGrant=db.get(ownerGrantSpace,ownerKey(o));
            if(!fresh){
                if(!sealedBody(old)||!sealedBody(oldGrant)||old!=original||oldGrant!=grant)return false;
            }else{
                if(!old.isEmpty()||!oldGrant.isEmpty())return false;
                db.put(originalEnvelopeSpace,queue,original);db.put(ownerGrantSpace,ownerKey(o),grant);
            }
            // C's final ownerValid is after its durable manifest insertion
            // and before COMMIT, so it can validate this exact grant again.
            boundQueue=queue;return true;
        });
    }catch(const C::PrivateSealRejected&){return {};}
}
inline bool resume(Store&db,const QString&queue,const Owner&o,qint64 generation){
    if(!outerCurrent(db,o)||!originalCurrent(db,queue,o)||!db.get(ownerGrantSpace,ownerKey(o)).isEmpty())return false;
    try{
        // Before the resume transaction there is no new owner grant.
        // The exact fresh owner marker and original durable envelope are
        // already checked; mint the new grant inside the same CAS.
        bool minted=false;auto p=o.permit;
        p.current=[&]{return outerCurrent(db,o)&&originalCurrent(db,queue,o)&&(!minted||grantCurrent(db,queue,o));};
        return C::resume(db,queue,p,generation,[&](const QJsonObject&m,qint64 n){
            if(!db.writeTransactionActive()||n!=generation||m["project"]!=o.permit.project||
               !outerCurrent(db,o)||!originalCurrent(db,queue,o)||!db.get(ownerGrantSpace,ownerKey(o)).isEmpty())return false;
            const auto original=db.get(originalEnvelopeSpace,queue);
            db.put(ownerGrantSpace,ownerKey(o),expectedGrant(queue,original,o,n));
            minted=true;return true;
        });
    }catch(const C::PrivateSealRejected&){return false;}
}
// Stable configured producer SHALL NOT include a per-chunk transcript,
// decode/ASR disposition, or observed content. All file digests and stamps
// come from independently selected actual runtime and not this serializer.
inline QJsonObject expectedFingerprints(const QJsonObject&longConsent,const QJsonObject&runtimePins,
                                         const QJsonObject&speechRuntime,bool hasAudio){
    if(!consentValid(longConsent)||!C::exactKeys(runtimePins,{"version","helper","probe","visualDecoder","platform","os","architecture"})||
       runtimePins["version"]!=version)return {};
    for(auto k:{"helper","probe"})if(!C::fingerprint(runtimePins[k].toString()))return {};
    if(runtimePins["visualDecoder"]!="native_AVFoundation"&&!C::fingerprint(runtimePins["visualDecoder"].toString()))return {};
    for(auto k:{"platform","os","architecture"})if(!runtimePins[k].isString()||runtimePins[k].toString().isEmpty()||
        runtimePins[k].toString().size()>128)return {};
    const auto c=longConsent["catalogConsent"].toObject();
    QJsonObject runtime=speechRuntime;
    if(!hasAudio||c["localSpeech"]!=true){
        if(!runtime.isEmpty())return {};
        runtime={{"version",version},{"kind",hasAudio?"not_requested":"no_audio_track"}};
    }else{
        // Exactly the existing actual AudioTiming runtime identity shape.
        if(!C::exactKeys(runtime,{"pipeline","factVersion","platform","architecture","os","environment","files","diarizerAvailable"})||
           runtime["pipeline"]!="local-16k-mono-window60s-threads4-v1"||!C::num(runtime["factVersion"],1,1000)||
           runtime["platform"]!=runtimePins["platform"]||runtime["architecture"]!=runtimePins["architecture"]||
           runtime["os"]!=runtimePins["os"]||!C::fingerprint(runtime["environment"].toString())||!runtime["diarizerAvailable"].isBool())return {};
        const auto files=runtime["files"].toObject();
        if(files.size()<7||files.size()>256)return {};
        for(auto k:{"decoder","asr","primary","comparison","speaker","segmentation","embedding"})if(!files.contains(k))return {};
        for(auto it=files.begin();it!=files.end();++it)if(it.value()!="missing"&&!C::fingerprint(it.value().toString()))return {};
    }
    const auto files=runtime["files"].toObject();
    return {{"decoderFingerprint",C::hash({{"version",version},{"runtime",runtimePins},{"audioDecoder",files.value("decoder")}})},
        {"samplingFingerprint",c["samplingPolicyFingerprint"]},
        {"visualFingerprint",C::hash({{"version",version},{"configuration",c["configurationFingerprint"]},{"helper",runtimePins["helper"]}})},
        {"asrFingerprint",C::hash(runtime)},
        {"asrParamsFingerprint",C::hash({{"runtime",runtime},{"policy","exact_half_open_cues"}})},
        {"diarizerFingerprint",C::hash({{"runtime",runtime},{"policy","anonymous_segment_estimate"}})},
        {"resampleFingerprint",C::hash({{"runtime",runtime},{"policy","exact_source_range"}})}};
}
inline QJsonArray plans(const QJsonObject&longConsent,const QJsonObject&profile,qint64 duration){
    if(!consentValid(longConsent)||!U::profileValid(profile))return {};
    const auto p=longConsent["policy"].toObject(),c=longConsent["catalogConsent"].toObject(),b=c["budget"].toObject();
    if(duration<=0||duration>p["maxAssetMs"].toInteger()||duration>b["sourceMs"].toInteger()||
       profile["samplingFingerprint"]!=c["samplingPolicyFingerprint"]||profile["videoStream"].isNull())return {};
    const auto chunk=p["chunkMs"].toInteger(),window=p["sampleWindowMs"].toInteger();
    const bool visual=c["remoteVisual"]==true,audio=c["localSpeech"]==true&&!profile["audioStream"].isNull();
    if(!visual&&!audio)return {};
    QJsonArray out;qint64 frames=0,posts=0;
    for(qint64 start=0;start<duration;start+=chunk){
        const qint64 end=qMin(duration,start+chunk);QJsonArray samples;
        if(visual)for(qint64 a=start;a<end;a+=window){
            const auto z=qMin(end,a+window);
            samples.append(QJsonObject{{"startMs",a},{"endMs",z},{"sampleMs",a+(z-a)/2}});
        }
        const QJsonObject plan{{"startMs",start},{"endMs",end},{"audioRequested",audio},
            {"sampling",QJsonObject{{"samples",samples},{"maxEdge",p["maxEdge"]},{"quality",p["quality"]},
                {"workers",p["workers"]},{"decoderThreads",p["decoderThreads"]}}}};
        frames+=samples.size();posts+=C::remoteReservation(plan);
        if(!C::planValid(plan,{start,end},c,profile)||out.size()>=b["chunks"].toInteger()||
           frames>b["frames"].toInteger()||posts>b["remotePosts"].toInteger())return {};
        out.append(plan);
    }
    return out;
}
// A process-local session. Never serialize a live source/ordinal/lease
// grant or replay it on cold open. Only current real held byte/profile
// callbacks consistently renewed by the native source worker may admit.
// Store and Session must outlive every callback on their single owner
// thread; workers return plain data to that thread, never hold Store*.
// Destruction performs no durable mutation or retry.
class Session {
    const std::thread::id thread_=std::this_thread::get_id();
    bool threadCurrent()const{return std::this_thread::get_id()==thread_;}
    Store*db_=nullptr;
    Owner owner_;
    C::SourcePermit source_;
    QString queue_;
    QJsonArray plans_;
    qint64 generation_=-1;
    C::Lease active_;
    bool live()const{
        if(!threadCurrent()||!db_||generation_<0||!outerCurrent(*db_,owner_)||!source_.current||!source_.current())return false;
        QJsonObject m,s;
        return C::currentQueue(*db_,queue_,qualifiedOwner(*db_,owner_,queue_),generation_,m,s)&&
          C::item(s,source_.asset)["digest"]==source_.digest&&C::item(s,source_.asset)["profile"]==source_.profile;
    }
    void advanced(){generation_=C::state(*db_,queue_)["generation"].toInteger(-1);}
    int nextUncommitted()const{
        if(!live()||active_)return -1;
        const auto item=C::item(C::state(*db_,queue_),source_.asset);const auto chunks=item["chunks"].toArray();
        if(chunks.size()!=plans_.size())return -1;
        for(qsizetype i=0;i<chunks.size();++i){
            const auto c=chunks.at(i).toObject();const auto state=c["state"].toString();
            if(c["plan"]!=plans_.at(i)||c["planFingerprint"]!=C::hash(plans_.at(i).toObject()))return -1;
            if(state=="queued")return int(i);
            // Committed unknown still consumes the attempt. No automatic
            // replay. A failed/interrupted earlier ordinal blocks this source
            // until a new explicit owner resumes the old queue.
            if(!QStringList{"complete","partial","unknown"}.contains(state)||!C::fingerprint(c["receiptId"].toString()))return -1;
        }
        return -1;
    }
public:
    Session()=default;
    Session(const Session&)=delete;Session&operator=(const Session&)=delete;
    Session(Session&&)=delete;Session&operator=(Session&&)=delete;
    bool admit(Store&db,const QString&queue,const Owner&owner,const C::SourcePermit&source,
               const QJsonObject&independentlyQualifiedProfile,qint64 generation){
        if(!threadCurrent()||db_||!outerCurrent(db,owner)||source.profile!=independentlyQualifiedProfile||
           !C::sourceValid(source,owner.permit.consent)||source.bytes!=owner.byteManifest[source.asset].toInteger(-1))return false;
        const auto p=qualifiedOwner(db,owner,queue);QJsonObject m,s;
        if(!C::currentQueue(db,queue,p,generation,m,s))return false;
        const auto row=C::assetRow(C::actualDocument(db,owner.permit.project,owner.permit.revision),source.asset);
        if(row.isEmpty()||row["contentId"]!=source.digest)return false;
        const auto plan=plans(owner.longConsent,source.profile,C::descriptor(m,source.asset)["durationMs"].toInteger(-1));
        if(plan.isEmpty())return false;
        auto item=C::item(s,source.asset);
        if(item["state"]=="queued"){
            if(!C::bindAsset(db,queue,p,generation,source,plan))return false;
            s=C::state(db,queue);item=C::item(s,source.asset);generation=s["generation"].toInteger(-1);
        }
        const auto chunks=item["chunks"].toArray();
        if(item["digest"]!=source.digest||item["profile"]!=source.profile||chunks.size()!=plan.size())return false;
        const auto cat=db.get(C::catalogSpace,item["catalogKey"].toString());
        if(!C::catalogMatches(cat,owner.permit.project,C::descriptor(m,source.asset)["rowHash"].toString(),source)||
           !C::pointersValid(cat["pointers"].toArray())||!cat["active"].toObject().isEmpty())return false;
        for(qsizetype i=0;i<chunks.size();++i){
            const auto c=chunks.at(i).toObject();const auto state=c["state"].toString(),rid=c["receiptId"].toString();
            if(c["plan"]!=plan.at(i)||c["planFingerprint"]!=C::hash(plan.at(i).toObject())||state=="running")return false;
            if(!C::fingerprint(rid)){
                if(!QStringList{"queued","failed","interrupted"}.contains(state))return false;
                continue;
            }
            if(!QStringList{"complete","partial","unknown"}.contains(state))return false;
            const auto receipt=C::verifiedReceipt(db,rid,cat,plan.at(i).toObject());
            if(receipt.isEmpty()||receipt["coverage"].toObject()["processingStatus"]!=state)return false;
            int pointers=0;for(auto v:cat["pointers"].toArray()){
                const auto ptr=v.toObject(),part=plan.at(i).toObject();
                if(ptr["receiptId"]==rid&&ptr["startMs"]==part["startMs"]&&ptr["endMs"]==part["endMs"])++pointers;
            }
            if(pointers!=1)return false;
        }
        db_=&db;owner_=owner;source_=source;queue_=queue;plans_=plan;generation_=generation;
        // Binding can already have succeeded durably. If final liveness
        // fails, retire all unissued in-memory authority only; never
        // unbind/erase durable plans or receipts.
        try{if(live())return true;}catch(...){resetLocal();throw;}
        resetLocal();return false;
    }
    qint64 generation()const{return threadCurrent()?generation_:-1;}
    int nextOrdinal()const{return nextUncommitted();}
    QJsonObject activePlan()const{return threadCurrent()&&active_&&live()?plans_.at(active_.chunk).toObject():QJsonObject{};}
    C::Lease reserve(int exactOrdinal){
        if(exactOrdinal<0||nextUncommitted()!=exactOrdinal)return {};
        auto lease=C::reserve(*db_,queue_,qualifiedOwner(*db_,owner_,queue_),generation_,source_,exactOrdinal);
        if(lease){active_=lease;advanced();}
        return lease;
    }
    bool phase(const C::Lease&lease,const QString&phase){
        if(!threadCurrent()||!sameLease(lease)||!live())return false;
        const bool ok=C::beginPhase(*db_,lease,qualifiedOwner(*db_,owner_,queue_),generation_,source_,phase);
        if(ok)advanced();return ok;
    }
    bool commit(const C::Lease&lease,const C::ProducerProof&proof){
        if(!threadCurrent()||!sameLease(lease)||!live())return false;
        const bool ok=C::commit(*db_,lease,qualifiedOwner(*db_,owner_,queue_),generation_,source_,proof);
        if(ok){active_={};advanced();}return ok;
    }
    bool fail(const C::Lease&lease,const QString&reason){
        if(!threadCurrent()||!sameLease(lease)||!live())return false;
        const bool ok=C::fail(*db_,lease,qualifiedOwner(*db_,owner_,queue_),generation_,source_,reason);
        if(ok){active_={};advanced();}return ok;
    }
private:
    void resetLocal(){db_=nullptr;owner_={};source_={};queue_.clear();plans_={};generation_=-1;active_={};}
    bool sameLease(const C::Lease&l)const{return active_&&l&&l.token==active_.token&&l.queue==active_.queue&&l.asset==active_.asset&&l.chunk==active_.chunk;}
};
} // namespace LongSourceRecognition
