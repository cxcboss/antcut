#include "sourceunderstandingmultirolediscovery.h"
#include "rolecompositiondiscovery.h"
#include "rolecompositionuniverse.h"
#include "projectroute.h"
#include <vector>
#include "sourceunderstandingrecognitionview.h"
#include "sourceunderstandingplanproof.h"
#include "media/sourcenativepcmclock.h"
#include "media/sourcemultirolew48proof.h"
#include <QtConcurrent>
#include <QFileInfo>
#include <optional>

namespace SourceUnderstandingMultiRoleDiscovery {
namespace C=SourceUnderstandingCatalog;
namespace T=AuthoredTimedText;
namespace TS=AuthoredTimedTextStore;
namespace V=SourceRecognitionView;
namespace U=SourceUnderstanding;
namespace PP=ProposalSourceProof;
namespace TM=TimelineUnderstandingProjection;
namespace SP=SourceUnderstandingPlanProof;
namespace {
const QString audioSpace="sourceUnderstandingCanonicalAudio/v1/receipts";
constexpr qint64 byteBudget=2*C::maxSourceBytes;
constexpr qsizetype maxRoleSources=10;
struct Selected {
    QString asset,kind,modality,catalogKey,ledgerId,producerId,recognitionOwner,rawRef,chunkId,grantKey;
    QJsonObject row,descriptor,recognitionFile,item,catalog,ledger,producer,recognitionRow,
        recognitionProof,raw,derived,grant,grantIndex;
    QJsonArray allowed;
};
struct QueueSnapshot {
    QJsonObject pointer,manifest,state,owner,job,proof;
};
bool callbackCurrent(const M::Authority&a,const M::CurrentAuthority&callback){
    try {const auto live=callback?callback():std::optional<M::Authority>{};
        return live&&M::validTrackProfile(a)&&M::validTrackProfile(*live)&&M::identity(*live)==M::identity(a);}
    catch(...){return false;}
}
bool ownerCurrent(Store&db,const M::Authority&a,const M::CurrentAuthority&callback){
    if(a.epoch<0||a.revision<0||!TM::safeId(a.project)||!TM::safeId(a.owner)||!TM::safeId(a.job)||
       !U::fingerprint(a.documentHash)||!callbackCurrent(a,callback))return false;
    const auto doc=C::actualDocument(db,a.project,a.revision),owner=C::ownerRow(db,a.project,a.owner),
        job=db.get("jobs",a.job),grant=M::identity(a);
    return !doc.isEmpty()&&ScopeEvidence::snapshotHash(doc)==a.documentHash&&SourceUnderstandingPlan::emptyDraft(doc)&&
        !owner.isEmpty()&&owner["status"]=="running"&&owner["sourceUnderstandingMultiRoleGrant"]==grant&&job["sourceUnderstandingMultiRoleGrant"]==grant&&
        job["id"]==a.job&&job["projectId"]==a.project&&job["scope"]==a.project&&job["messageId"]==a.owner&&
        job["status"]=="running"&&job["stage"]=="plan"&&job["requiresTimelineEdit"]==true&&
        SourceUnderstandingPlan::falseOrUnset(job["wantsExport"])&&SourceUnderstandingPlan::falseOrUnset(job["adviceOnly"])&&
        SourceUnderstandingPlan::falseOrUnset(job["analysisOnly"])&&SourceUnderstandingPlan::falseOrUnset(job["savedTimelineEdit"])&&
        SourceUnderstandingPlan::optionalEmptyArray(job["commands"])&&!db.hasRoundEdits(a.project,a.job);
}
std::optional<QueueSnapshot> queueSnapshot(Store&db,const QString&project,const QString&selectedQueue,bool ordinary=false){
    if(!C::id(project)||!C::fingerprint(selectedQueue))return {};
    const auto pointer=db.get(V::pointerSpace,project);
    if(pointer.value("project")!=project||pointer.value("queue")!=selectedQueue)return {};
    // No historical scan or fallback to a different queue.
    V::Queue q;
    if(ordinary){
        if(db.get("paused",project)["value"].toBool())return {};
        q.key=selectedQueue;q.manifest=C::manifest(db,q.key);q.state=C::state(db,q.key);
        const auto mid=q.manifest["owner"].toString();
        if(!C::id(mid))return {};
        q.owner=C::ownerRow(db,project,mid);
        const auto heads=db.jobsForMessages({mid});
        if(heads.size()!=1)return {};
        q.job=db.get("jobs",heads.first().toObject()["id"].toString());
        if(q.job["status"]!="completed")return {};
    }else{
        // Opt-in legacy tools retain their old behavior on legacy batches.
        // An ordinary acquisition must never grant that route access to
        // its full free-text projection. Either durable origin mark vetoes.
        const auto m=C::manifest(db,selectedQueue),st=C::state(db,selectedQueue);
        for(const auto&mid:{m["owner"].toString(),st["activeOwner"].toString()}){
            if(C::id(mid)&&(C::ownerRow(db,project,mid)["sourceRecognitionEntryOrigin"]==1||
               !db.get("sourceRecognitionManager/v1/entryOrigin",mid).isEmpty()))return {};
        }
        q=V::currentQueue(db,project);
    }
    const auto consent=q.manifest.value("consent").toObject();
    const auto doc=db.get("documents",project);const auto revision=doc.value("revision").toInteger(-1);
    const auto owner=q.state.value("activeOwner").toString();
    if(q.key!=selectedQueue||q.active||q.manifest.value("project")!=project||q.manifest["version"]!=C::localVersion||
        q.state["version"]!=C::localVersion||!C::id(owner)||q.owner.value("id")!=owner||
        q.owner.value("sourceRecognitionUiVersion")!=1||q.owner.value("sourceUnderstandingBasis")!=C::ownerBasisFor(doc)||
        q.owner.value("sourceUnderstandingConsent")!=consent||!C::consentValid(consent)||
        q.job.value("status")!="completed"||q.job.value("sourceRecognitionOwnerStale")==true||
        !C::manifestCurrent(db,q.manifest,{project,owner,revision,consent,[]{return true;}}))return {};
    if(C::selectedConsent(consent)&&
       (C::completedSelectedBasis(db,project,q.key,q.manifest,q.state).isEmpty()||
        V::frozenSources(db,project,owner).keys()!=q.manifest.value("assets").toObject().keys()))return {};
    // Legacy recoverCold deliberately leaves runAllowed unchanged when
    // there is no pending work. A completed native owner and absence of
    // live items, not that residual latch, identify usable finished evidence.
    for(auto v:q.state.value("items").toObject()){
        const auto item=v.toObject();
        if(item.value("state")=="running"||item.contains("localBinding"))return {};
        for(auto chunk:item.value("chunks").toArray())if(chunk.toObject().value("state")=="running")return {};
    }
    const auto proof=V::frozenSources(db,project,owner);
    if(proof.isEmpty())return {};
    return QueueSnapshot{pointer,q.manifest,q.state,q.owner,q.job,proof};
}
// The generic queue snapshot has already checked current document, pointer
// and absence of work. The ordinary route additionally refuses legacy,
// resumed, cancelled or partially authorized producer identities.
bool ordinaryOrigin(Store&db,const QString&project,const QString&queue,const QueueSnapshot&q){
    const auto mid=q.manifest["owner"].toString();
    return C::id(mid)&&q.owner["id"]==mid&&q.owner["sourceRecognitionEntryOrigin"]==1&&
        db.get("sourceRecognitionManager/v1/entryOrigin",mid)==C::selectedOrigin(project,mid,q.owner["analysisRequest"])&&
        !C::completedSelectedBasis(db,project,queue,q.manifest,q.state).isEmpty()&&
        C::selectedCompletionCurrent(db,q.job,q.state);
}
// Only a deliberately absent optional selects the WAV profile. A paired
// caller passing an empty, missing or invalid asset never gets a fallback.
QJsonObject ordinaryBatchBasis(Store&db,const QString&project,const QString&queue,const QueueSnapshot&q,
                              const QJsonObject&doc,const QList<M::Video>&videos,const QString&audio,
                              const std::optional<QString>&subtitle){
    if(videos.size()!=2||!C::id(audio)||(subtitle&&(!C::id(*subtitle)||audio==*subtitle))||
       !ordinaryOrigin(db,project,queue,q)||
       !M::B::emptyDraft(doc)||doc["id"]!=project||doc["revision"]!=q.manifest["revision"])return {};
    const auto assets=q.manifest["assets"].toObject();
    // No subset: distinct IDs below must exhaust this exact sealed batch.
    if(assets.size()!=videos.size()+(subtitle?2:1))return {};
    QSet<QString> ids;QJsonArray bounds;qint64 available=0;
    for(const auto&r:videos){
        if(!assets.contains(r.asset)||ids.contains(r.asset)||r.asset==audio||(subtitle&&r.asset==*subtitle))return {};
        const auto row=C::assetRow(doc,r.asset);auto rid=C::selectedVideoReceipt(db,q.manifest,q.state,row);
        const auto receipt=db.get(C::receiptSpace,rid);
        const auto duration=row["durationMs"].toInteger(-1);
        if(rid.isEmpty()||duration<=0||duration>SP::maxSourceMs||
           receipt["coverage"].toObject()["visual"].toObject()["capturedPoints"].toInteger(-1)<=0)return {};
        QList<MultimodalEvidence::Range> parsed;QJsonArray requested;
        for(const auto&span:r.ranges)requested.append(TM::json(span));
        if(!U::parseRanges(requested,parsed)||SourceUnderstandingSlice::jsonRanges(parsed)!=requested||
           parsed.last().b>duration)return {};
        if(!subtitle){
            const auto profile=C::item(q.state,r.asset)["profile"].toObject();
            const bool sourceAudio=!profile["audioStream"].isNull();
            if(!row["hasAudio"].isBool()||row["hasAudio"].toBool()!=sourceAudio)return {};
            qint64 usable=0;
            for(const auto&span:parsed)if(span.b-span.a>=M::B::minSegmentMs)usable+=span.b-span.a;
            if(!usable)return {};
            available+=usable;
        }
        ids.insert(r.asset);bounds.append(QJsonObject{{"asset",r.asset},{"receipt",rid},{"ranges",requested}});
    }
    const auto local=[&](const QString&aid,const QString&kind,const QString&modality){
        if(!assets.contains(aid)||C::descriptor(q.manifest,aid)["kind"]!=kind)return QJsonObject{};
        const auto row=C::assetRow(doc,aid),item=C::item(q.state,aid),plan=item["localPlan"].toObject();
        const auto rid=item["localReceiptId"].toString(),key=item["localCatalogKey"].toString();
        const auto receipt=db.get(C::localReceiptSpace,rid),binding=receipt["binding"].toObject();
        const auto cat=db.get(C::localCatalogSpace,key),consent=q.manifest["consent"].toObject();
        if(row["kind"]!=kind||row["imported"]!=true||C::hash(row)!=C::descriptor(q.manifest,aid)["rowHash"]||
           item.contains("localBinding")||!item["chunks"].toArray().isEmpty()||
           (item["state"]!="complete"&&(kind!="audio"||item["state"]!="partial"))||
           !C::fingerprint(rid)||C::hash(receipt)!=rid||receipt["status"]!=item["state"]||receipt["modality"]!=modality||
           binding["project"]!=project||binding["owner"]!=q.owner["id"]||binding["queue"]!=queue||
           binding["asset"]!=aid||binding["rowHash"]!=C::hash(row)||binding["plan"]!=plan||
           plan["kind"]!=modality||plan["digest"]!=row["contentId"]||
           !C::localPlanScopeMatches(plan,consent)||!C::localApproved(consent,modality)||
           key!=C::localKey(project,aid,C::hash(row),plan)||
           cat["identity"]!=C::localIdentity(project,aid,C::hash(row),plan)||cat["currentReceiptId"]!=rid||
           !cat["active"].isObject()||!cat["active"].toObject().isEmpty())return QJsonObject{};
        const auto producerId=receipt["producerReceiptId"].toString();
        const auto producer=db.get(kind=="audio"?audioSpace:TS::receiptSpace,producerId);
        if(!C::fingerprint(producerId)||C::hash(producer)!=producerId)return QJsonObject{};
        if(kind=="audio"){
            const auto canonical=producer["canonical"].toObject(),clock=canonical["clock"].toObject();
            if(clock["nativeSampleRate"]!=16000||clock["nativeChannels"]!=1||clock["sampleBits"]!=16||
               clock["sourceDurationMs"]!=receipt["observedMs"]||clock["editorNominalMs"]!=receipt["observedMs"]||
               clock["kind"]!="canonical_riff_pcm_v1")return QJsonObject{};
            if(!subtitle&&(row["hasAudio"]!=true||!row["path"].toString().endsWith(".wav",Qt::CaseInsensitive)||
               producer["binding"]!=binding||canonical["status"]!="observed"||clock["digest"]!=row["contentId"]||
               C::hash(clock)!=plan["profileFingerprint"]||clock["sourceDurationMs"]!=plan["sourceMs"]||
               receipt["coverageBasis"]!="decoded_pcm_interval_only"||canonical["windows"].toArray().isEmpty()))return QJsonObject{};
            return QJsonObject{{"receipt",rid},{"observedMs",receipt["observedMs"]}};
        }
        return QJsonObject{{"receipt",rid},{"cueEnd",receipt["authoredClockEndMs"]}};
    };
    const auto wa=local(audio,"audio","audio_wav");
    const auto duration=wa["observedMs"].toInteger(-1);
    if(wa.isEmpty()||duration<=0||duration>M::B::maxTotalMs||
       C::assetRow(doc,audio)["durationMs"]!=duration)return {};
    QJsonObject basis{{"queue",queue},{"project",project},{"revision",doc["revision"]},{"videos",bounds},
        {"audio",audio},{"audioReceipt",wa["receipt"]},{"audioDurationMs",duration},
        {"recognitionJob",q.job["id"]},{"recognitionState",C::hash(q.state)}};
    if(subtitle){
        const auto st=local(*subtitle,"subtitle","subtitle_srt");
        const auto cueEnd=st["cueEnd"].toInteger(-1);
        if(st.isEmpty()||cueEnd<=0||cueEnd>duration)return {};
        basis["subtitle"]=*subtitle;basis["captionReceipt"]=st["receipt"];basis["captionMaxCueEndMs"]=cueEnd;
    }else{
        if(duration<videos.size()*M::B::minSegmentMs||duration>available)return {};
        basis["trackProfile"]=M::wavOnlyProfile;
    }
    return basis;
}
bool queueSame(const QueueSnapshot&a,const QueueSnapshot&b){
    return a.pointer==b.pointer&&a.manifest==b.manifest&&a.state==b.state&&a.owner==b.owner&&a.job==b.job&&a.proof==b.proof;
}
bool recognizedOwner(Store&db,const QString&project,const QString&owner,const QJsonObject&doc,
                     const QJsonObject&expectedConsent,QJsonObject&out){
    out=C::ownerRow(db,project,owner);
    const auto queue=out.value("sourceUnderstandingQueue").toString();
    const auto m=C::manifest(db,queue),s=C::state(db,queue),consent=out.value("sourceUnderstandingConsent").toObject();
    const bool scoped=C::selectedQueueReserved(db,project,queue);
    if(scoped!=C::selectedConsent(expectedConsent)||(scoped&&
       (consent!=expectedConsent||C::completedSelectedBasis(db,project,queue,m,s).isEmpty())))return false;
    // A reused video receipt may originate in an earlier queue with the
    // same qualified configuration. It still has to be a native owner,
    // actual manifest and exact current imported-document basis.
    return !out.isEmpty()&&out["analysisOnly"]==true&&C::fingerprint(queue)&&!s.isEmpty()&&
        m["project"]==project&&m["consent"]==consent&&C::consentValid(consent)&&
        consent["configurationFingerprint"]==expectedConsent["configurationFingerprint"]&&
        out["sourceUnderstandingBasis"]==C::ownerBasisFor(doc)&&
        C::manifestCurrent(db,m,{project,owner,doc["revision"].toInteger(-1),consent,[]{return true;}});
}
bool selectRow(const QJsonObject&doc,const QueueSnapshot&q,const QString&aid,const QString&kind,Selected&out){
    const auto row=C::assetRow(doc,aid),desc=C::descriptor(q.manifest,aid),item=C::item(q.state,aid);
    const auto file=q.proof.value(aid).toObject();
    const auto path=row.value("path").toString(),sig=row.value("contentSignature").toString(),
        digest=row.value("contentId").toString();
    const auto bytes=row.value("size").toInteger(-1);
    if(!C::id(aid)||row.isEmpty()||row["kind"]!=kind||row["imported"]!=true||
        !U::fingerprint(digest)||desc["rowHash"]!=C::hash(row)||desc["kind"]!=kind||item.isEmpty()||
        !QStringList{"complete","partial"}.contains(item.value("state").toString())||
        !QFileInfo(path).isAbsolute()||bytes<=0||bytes>C::maxSourceBytes||sig.isEmpty()||
        file.size()!=2||file["signature"]!=sig)return false;
    const auto stamp=PP::nativeFileStamp(path),strong=SourceAudioCache::strongFileStamp(path);
    if(QFileInfo(path).isSymLink()||QFileInfo(path).canonicalFilePath()!=path||QFileInfo(path).size()!=bytes||
       analysisFileSignature(path)!=sig||stamp.isEmpty()||strong.isEmpty()||file["stamp"]!=strong)return false;
    out.asset=aid;out.kind=kind;out.row=row;out.item=item;out.recognitionFile=file;
    out.descriptor={{"path",path},{"signature",sig},{"sha256",digest},{"bytes",bytes},{"objectStamp",stamp}};
    return true;
}
bool selectLocal(Store&db,const QString&project,const QString&selectedQueue,const QJsonObject&doc,const QueueSnapshot&q,
                 const QString&aid,const QString&kind,Selected&out){
    if(!selectRow(doc,q,aid,kind,out))return false;
    const bool audio=kind=="audio";
    const auto item=out.item,plan=item.value("localPlan").toObject();
    const bool audio48=audio&&plan.value("kind")=="audio_wav48";
    if(audio48&&!SourceMixedAudio48Proof::enabled())return false;
    const auto modality=audio48?QString("audio_wav48"):audio?QString("audio_wav"):QString("subtitle_srt");
    out.modality=modality;
    const auto rowHash=C::hash(out.row),digest=out.row.value("contentId").toString();
    const auto key=item.value("localCatalogKey").toString(),rid=item.value("localReceiptId").toString();
    const auto cat=db.get(C::localCatalogSpace,key),ledger=db.get(C::localReceiptSpace,rid),binding=ledger.value("binding").toObject(),
        consent=q.manifest.value("consent").toObject();
    const auto producerId=ledger.value("producerReceiptId").toString(),owner=binding.value("owner").toString();
    const auto producer=db.get(audio48?QString::fromLatin1(Source48QueueProof::space):audio?audioSpace:TS::receiptSpace,producerId);
    if(!C::localApproved(consent,modality)||!C::localPlanScopeMatches(plan,consent)||
        !C::fingerprint(key)||!C::fingerprint(rid)||C::hash(ledger)!=rid||
        !C::fingerprint(producerId)||C::hash(producer)!=producerId||producer.isEmpty()||
        (ledger["status"]!="complete"&&(!audio||ledger["status"]!="partial"))||ledger["status"]!=item["state"]||
        ledger["modality"]!=modality||binding["version"]!=C::localVersion||binding["queue"]!=selectedQueue||
        binding["project"]!=project||binding["asset"]!=aid||binding["rowHash"]!=rowHash||binding["plan"]!=plan||
        !C::id(owner)||!C::id(binding.value("token").toString())||!TM::integer(binding["generation"],1,9007199254740991LL))return false;
    // Exact local catalogue and immutable producer pointer; no dangling lease.
    const auto generation=binding.value("generation").toInteger(-1);
    if(generation<=0||q.state.value("generation").toInteger(-1)<generation||
        plan["kind"]!=modality||plan["digest"]!=digest||plan["configurationFingerprint"]!=consent["configurationFingerprint"]||
        plan["sourceBytes"]!=out.row["size"]||!U::fingerprint(plan.value("profileFingerprint").toString())||
        key!=C::localKey(project,aid,rowHash,plan)||cat["identity"]!=C::localIdentity(project,aid,rowHash,plan)||
        cat["currentReceiptId"]!=rid||!cat["active"].isObject()||!cat["active"].toObject().isEmpty()||
        item.contains("localBinding")||!item["chunks"].toArray().isEmpty()||
        !recognizedOwner(db,project,owner,doc,consent,out.recognitionRow)||
        out.recognitionRow["sourceUnderstandingQueue"]!=selectedQueue)return false;
    const auto ownerProof=V::frozenSources(db,project,owner);
    if(ownerProof.value(aid)!=out.recognitionFile)return false;
    if(audio48){
        if(!SourceMixedAudio48Proof::recorded(producer,ledger,plan,consent,out.row))return false;
    }else if(audio){
        const auto canonical=producer.value("canonical").toObject(),clock=canonical.value("clock").toObject();
        if(producer["binding"]!=binding||canonical["status"]!="observed"||clock["digest"]!=digest||
            C::hash(clock)!=plan["profileFingerprint"]||clock["sourceDurationMs"]!=plan["sourceMs"]||
            ledger["observedMs"]!=plan["sourceMs"]||ledger["cues"]!=0||ledger["authoredClockEndMs"]!=0||
            ledger["coverageBasis"]!="decoded_pcm_interval_only"||plan["cueLimit"]!=0||
            out.row["size"].toInteger(-1)>SourceNativePcmClock::maxFile)return false;
    }else{
        const auto grant=producer.value("recognitionGrant").toObject(),ev=producer.value("evidence").toObject();
        TS::Permit permit{project,aid,owner,rowHash,doc.value("revision").toInteger(-1),quint64(generation),{}};
        const auto grantKey=C::hash(grant);const auto savedGrant=db.get(TS::grantSpace,grantKey);
        const auto indexKey=TS::Detail::key(permit);const auto index=db.get(TS::indexSpace,indexKey);
        if(grant!=TS::grant(permit)||savedGrant!=grant||index!=QJsonObject{{"schema",T::Receipt::schema()},{"receiptId",producerId}}||
            ev["schema"]!=T::Receipt::schema()||ev["project"]!=project||ev["asset"]!=aid||ev["rowHash"]!=rowHash||
            ev["sourceSha256"]!=digest||ev["maxCueEndMs"]!=plan["sourceMs"]||
            plan["profileFingerprint"]!=C::hash(QJsonObject{{"kind","authored_srt_v1"},{"schema",T::Receipt::schema()}})||
            ledger["cues"].toInteger(-1)<=0||ledger["cues"].toInteger(-1)>T::maxCues||
            ledger["observedMs"].toInteger(-1)<=0||ledger["observedMs"].toInteger(-1)>ledger["authoredClockEndMs"].toInteger(-1)||
            ledger["authoredClockEndMs"]!=ev["maxCueEndMs"]||ledger["coverageBasis"]!="authored_cue_union_only"||
            ledger["cues"]!=ev["cues"].toArray().size()||out.row["size"].toInteger(-1)>T::maxFileBytes)return false;
        out.grantKey=grantKey;out.grant=savedGrant;out.grantIndex=index;
    }
    out.catalogKey=key;out.ledgerId=rid;out.producerId=producerId;out.recognitionOwner=owner;
    out.catalog=cat;out.ledger=ledger;out.producer=producer;out.recognitionProof=ownerProof;
    return true;
}
bool selectVideo(Store&db,const QString&project,const QJsonObject&doc,const QueueSnapshot&q,
                 const M::Video&role,Selected&out){
    const bool scoped=C::selectedConsent(q.manifest.value("consent").toObject());
    const auto ownReceipt=scoped?C::selectedVideoReceipt(db,q.manifest,q.state,C::assetRow(doc,role.asset)):QString{};
    if((scoped&&ownReceipt.isEmpty())||!selectRow(doc,q,role.asset,"video",out)||
       role.ranges.isEmpty()||role.ranges.size()>256)return false;
    const auto duration=out.row.value("durationMs").toInteger(-1);
    if(duration<=0||duration>SP::maxSourceMs)return false;
    QJsonArray requested;for(auto r:role.ranges){if(!TM::valid(r)||r.end>duration)return false;requested.append(TM::json(r));}
    QList<MultimodalEvidence::Range> allowed;
    if(!U::parseRanges(requested,allowed))return false;
    out.allowed=SourceUnderstandingSlice::jsonRanges(allowed);
    const auto profile=out.item.value("profile").toObject(),consent=q.manifest.value("consent").toObject();
    const auto digest=out.row.value("contentId").toString(),config=consent.value("configurationFingerprint").toString(),
        rowHash=C::hash(out.row),key=out.item.value("catalogKey").toString();
    C::SourcePermit permit{role.asset,digest,config,profile,out.row.value("size").toInteger(-1),{}};
    const auto cat=db.get(C::catalogSpace,key);const auto ptrs=cat.value("pointers").toArray(),chunks=out.item.value("chunks").toArray();
    if(!U::profileValid(profile)||profile["videoStream"].isNull()||out.item["digest"]!=digest||
        key!=C::catalogKey(project,role.asset,rowHash,permit)||!C::catalogMatches(cat,project,rowHash,permit)||
        !C::pointersValid(ptrs)||ptrs.size()!=1||chunks.size()!=1||!cat["active"].toObject().isEmpty())return false;
    const auto ptr=ptrs.first().toObject(),chunk=chunks.first().toObject();const auto rid=ptr.value("receiptId").toString();
    const auto receipt=C::verifiedReceipt(db,rid,cat,chunk.value("plan").toObject()),plan=receipt.value("plan").toObject();
    const auto coverage=receipt.value("coverage").toObject(),visual=coverage.value("visual").toObject();
    if(receipt.isEmpty()||ptr["startMs"]!=0||ptr["endMs"]!=duration||plan["startMs"]!=0||plan["endMs"]!=duration||
        chunk["receiptId"]!=rid||chunk["state"]!=out.item["state"]||coverage["processingStatus"]!=out.item["state"]||
        visual["capturedPoints"].toInteger(-1)<=0)return false;
    const auto owner=receipt.value("owner").toString();
    if((scoped&&(rid!=ownReceipt||owner!=q.owner.value("id").toString()))||
       !recognizedOwner(db,project,owner,doc,consent,out.recognitionRow))return false;
    const auto ownerQueue=out.recognitionRow.value("sourceUnderstandingQueue").toString();
    const auto ownerItem=C::item(C::state(db,ownerQueue),role.asset);
    bool ownerReceipt=false;
    for(auto v:ownerItem.value("chunks").toArray())ownerReceipt|=v.toObject()["receiptId"]==rid;
    if(!ownerReceipt)return false;
    const auto rawRef=receipt.value("rawRef").toString(),chunkId=receipt.value("chunkId").toString();
    const auto raw=db.get(SourceAnalysis::dataSpace,rawRef),derived=db.get(U::chunkSpace,chunkId);
    // At least one actual visual observation point in the selected range.
    // Partial audio is allowed, but cannot substitute for required video.
    bool visualPoint=false;
    for(auto v:raw.value("segments").toArray()){
        const auto segment=v.toObject(),obs=segment.value("visualObservation").toObject();
        if(!segment["sampleMs"].isDouble()||obs.isEmpty())continue;
        const auto at=segment.value("sampleMs").toInteger(-1);
        bool in=false;for(auto r:allowed)in|=at>=r.a&&at<r.b;
        visualPoint|=in&&(!obs.value("scene").toString().trimmed().isEmpty()||
            !obs.value("events").toArray().isEmpty()||!obs.value("visibleText").toArray().isEmpty());
    }
    if(!visualPoint)return false;
    out.catalogKey=key;out.ledgerId=rid;out.ledger=receipt;out.catalog=cat;out.recognitionOwner=owner;
    out.rawRef=rawRef;out.raw=raw;out.chunkId=chunkId;out.derived=derived;
    return true;
}
bool localFreshAudio(const Selected&s,const std::function<bool()>&active){
    const auto canonical=s.producer.value("canonical").toObject(),clock=canonical.value("clock").toObject();
    const auto path=s.descriptor.value("path").toString(),digest=s.descriptor.value("sha256").toString();
    const auto observed=SourceNativePcmClock::observe(path,digest,active);
    if(!observed||!active())return false;
    const auto duration=observed->durationMs(),nominal=s.row.value("durationMs").toInteger(-1);
    if(clock["version"]!=1||clock["kind"]!="canonical_riff_pcm_v1"||clock["digest"]!=digest||
        clock["originProvenance"]!="riff_pcm_data_first_complete_frame"||clock["nativeFrameCount"]!=observed->frames()||
        clock["sourceDurationMs"]!=duration||clock["editorNominalMs"]!=nominal||nominal<=0||nominal>duration||
        clock["nativeSampleRate"]!=16000||clock["nativeChannels"]!=1||clock["sampleBits"]!=16||clock["blockAlign"]!=2||
        clock["dataOffset"]!=observed->dataOffset()||clock["dataBytes"]!=observed->dataBytes()||clock["dataSha256"]!=observed->dataSha256()||
        clock["streamIndex"]!=0||!U::fingerprint(clock["probeFingerprint"].toString())||
        !U::fingerprint(clock["rawReportFingerprint"].toString())||clock["storageExtent"]!="unknown")return false;
    const auto windows=canonical.value("windows").toArray();
    if(windows.isEmpty()||windows.size()>10)return false;
    qint64 at=0;
    for(auto v:windows){
        const auto window=v.toObject();const auto end=qMin(duration,at+60000);
        if(window.size()!=6||window["startMs"]!=at||window["endMs"]!=end||end<=at||
           window["firstSample"]!=at*16||window["sampleCount"]!=(end-at)*16||window["byteCount"]!=(end-at)*32||
           !U::fingerprint(window["pcmSha256"].toString()))return false;
        const auto read=observed->window(at,end,active);
        if(read.size()!=(end-at)*32||TS::Detail::digest(read)!=window["pcmSha256"])return false;
        at=end;
    }
    return at==duration&&active();
}
bool localFreshSrt(const Selected&s,const std::function<bool()>&active,const QByteArray&bytes){
    const auto digest=s.descriptor.value("sha256").toString();
    if(bytes.isEmpty()||bytes.size()!=s.descriptor.value("bytes").toInteger(-1)||TS::Detail::digest(bytes)!=digest||!active())return false;
    const auto grant=s.producer.value("recognitionGrant").toObject(),ev=s.producer.value("evidence").toObject();
    bool generationOk=false;const auto generation=grant.value("generation").toString().toULongLong(&generationOk);
    if(!generationOk||generation==0)return false;
    const T::Binding b{grant["project"].toString(),s.asset,grant["rowHash"].toString(),generation,QByteArray::fromHex(digest.toLatin1())};
    const auto parsed=T::parse(bytes,b,[&](const T::Binding&x){return x==b&&active()?T::Currentness::Current:T::Currentness::Stale;});
    if(!parsed.receipt)return false;
    const auto q=T::query(*parsed.receipt,b,{{0,T::maxClockMs},{0,T::maxClockMs},{}},
        [&](const T::Binding&x,const T::Request&){return x==b&&active()?T::Status::Ok:T::Status::Stale;});
    if(q.status!=T::Status::Ok||q.cues.size()!=parsed.receipt->cueCount())return false;
    QJsonArray cues;QList<QPair<qint64,qint64>> intervals;
    for(const auto&c:q.cues){
        cues.append(QJsonObject{{"ordinal",qint64(c.ordinal)},{"authoredIndex",qint64(c.authoredIndex)},
            {"startMs",c.interval.start},{"endMs",c.interval.end},{"literal",c.literal},{"byteBegin",qint64(c.byteBegin)},{"byteEnd",qint64(c.byteEnd)}});
        intervals.append({c.interval.start,c.interval.end});
    }
    std::sort(intervals.begin(),intervals.end());qint64 total=0,end=0;
    for(auto interval:intervals){total+=qMax<qint64>(0,interval.second-qMax(end,interval.first));end=qMax(end,interval.second);}
    const QJsonObject actual{{"schema",T::Receipt::schema()},{"project",b.projectId},{"asset",b.assetId},{"rowHash",b.rowId},
        {"sourceSha256",digest},{"maxCueEndMs",parsed.receipt->maxCueEndMs()},{"overlapPresent",q.overlapPresent},{"cues",cues}};
    return active()&&actual==ev&&s.ledger["observedMs"]==total&&s.ledger["cues"]==cues.size()&&s.ledger["authoredClockEndMs"]==end;
}
}
struct Run {
    M::Authority authority;M::CurrentAuthority current;
    QString queue;QueueSnapshot snapshot;QList<Selected> selected;QJsonObject document;
    std::shared_ptr<PP::Monitor> monitor;
    std::atomic_bool started{false};
};
struct Verified {
    std::shared_ptr<Run> run;
    std::shared_ptr<const WholeMultiroleCommit::HeldSources> held;
    std::optional<SourceMixedAudio48Proof::Witness> audio48;
    QString seal;
};
namespace {
bool frozenFileCurrent(const Selected&s){
    const auto d=s.descriptor;const auto path=d.value("path").toString();
    return !QFileInfo(path).isSymLink()&&PP::nativeFileStamp(path)==d["objectStamp"]&&
        analysisFileSignature(path)==d["signature"]&&SourceAudioCache::strongFileStamp(path)==s.recognitionFile["stamp"];
}
bool matchesHeld(const Selected&s,const Verified&v){
    return v.held&&v.held->sha(s.row).toHex()==s.descriptor.value("sha256").toString().toLatin1()&&frozenFileCurrent(s);
}
bool selectedCurrent(Store&db,const QString&project,qint64 revision,const QueueSnapshot&snapshot,const Selected&s){
    const auto doc=C::actualDocument(db,project,revision);
    QJsonObject actualOwner;
    if(C::assetRow(doc,s.asset)!=s.row||
        !recognizedOwner(db,project,s.recognitionOwner,doc,snapshot.manifest.value("consent").toObject(),actualOwner)||
        actualOwner!=s.recognitionRow)return false;
    if(s.kind=="video"){
        if(C::selectedConsent(snapshot.manifest.value("consent").toObject())&&
           C::selectedVideoReceipt(db,snapshot.manifest,snapshot.state,s.row)!=s.ledgerId)return false;
        const auto ownerItem=C::item(C::state(db,s.recognitionRow.value("sourceUnderstandingQueue").toString()),s.asset);
        bool ownerReceipt=false;
        for(auto v:ownerItem.value("chunks").toArray())ownerReceipt|=v.toObject()["receiptId"]==s.ledgerId;
        if(!ownerReceipt)return false;
        return db.get(C::catalogSpace,s.catalogKey)==s.catalog&&db.get(C::receiptSpace,s.ledgerId)==s.ledger&&
            db.get(SourceAnalysis::dataSpace,s.rawRef)==s.raw&&db.get(U::chunkSpace,s.chunkId)==s.derived;
    }
    const bool audio=s.kind=="audio";
    if(db.get(C::localCatalogSpace,s.catalogKey)!=s.catalog||db.get(C::localReceiptSpace,s.ledgerId)!=s.ledger||
       db.get(s.modality=="audio_wav48"?QString::fromLatin1(Source48QueueProof::space):audio?audioSpace:TS::receiptSpace,s.producerId)!=s.producer||
       V::frozenSources(db,project,s.recognitionOwner)!=s.recognitionProof)return false;
    if(audio)return true;
    TS::Permit permit{project,s.asset,s.recognitionOwner,C::hash(s.row),revision,
        s.ledger.value("binding").toObject().value("generation").toInteger(-1)>0?
        quint64(s.ledger.value("binding").toObject().value("generation").toInteger()):quint64(0),{}};
    return db.get(TS::grantSpace,s.grantKey)==s.grant&&db.get(TS::indexSpace,TS::Detail::key(permit))==s.grantIndex;
}
bool selectedCurrent(Store&db,const Run&r,const Selected&s){return selectedCurrent(db,r.authority.project,r.authority.revision,r.snapshot,s);}
bool allCurrent(Store&db,const std::shared_ptr<Run>&r,const std::shared_ptr<const Verified>&v){
    if(!r||!v||v->run!=r||r->monitor->cancelled.load()||!v->held||!v->held->current(r->document,r->authority)||
        !U::fingerprint(v->seal)||!ownerCurrent(db,r->authority,r->current))return false;
    const auto queue=queueSnapshot(db,r->authority.project,r->queue,r->authority.ordinary);
    if(!queue||!queueSame(*queue,r->snapshot)||(r->authority.ordinary&&!ordinaryOrigin(db,r->authority.project,r->queue,*queue)))return false;
    if(v->audio48&&!v->audio48->current([r]{return !r->monitor->cancelled.load();}))return false;
    for(const auto&s:r->selected)if(!matchesHeld(s,*v)||!selectedCurrent(db,*r,s))return false;
    return !r->monitor->cancelled.load()&&callbackCurrent(r->authority,r->current);
}
}
bool queueReady(Store&db,const QString&project,const QString&queue){return queueSnapshot(db,project,queue).has_value();}
QJsonObject ordinaryRoleBasis(Store&db,const QString&project,const QString&queue,
                              const QList<M::Video>&videos,const QString&audio,const QString&subtitle){
    const auto q=queueSnapshot(db,project,queue,true);if(!q)return {};
    const auto doc=db.get("documents",project);
    return ordinaryBatchBasis(db,project,queue,*q,doc,videos,audio,std::optional<QString>{subtitle});
}
QJsonObject ordinaryWavBasis(Store&db,const QString&project,const QString&queue,
                             const QList<M::Video>&videos,const QString&audio){
    const auto q=queueSnapshot(db,project,queue,true);if(!q)return {};
    const auto doc=db.get("documents",project);
    return ordinaryBatchBasis(db,project,queue,*q,doc,videos,audio,std::nullopt);
}
QJsonObject localReceiptIds(Store&db,const QString&project,const QString&queue,const QString&audio,const QString&subtitle){
    if(audio==subtitle)return {};
    const auto q=queueSnapshot(db,project,queue);if(!q)return {};
    const auto doc=db.get("documents",project);
    // Read only the two explicitly selected receipt records. No file-byte
    // hashing, decoding, parsing, or text is returned to the caller here.
    Selected ar,sr;
    if(!selectLocal(db,project,queue,doc,*q,audio,"audio",ar)||
       !selectLocal(db,project,queue,doc,*q,subtitle,"subtitle",sr))return {};
    const auto duration=ar.ledger.value("observedMs").toInteger(-1),last=sr.ledger.value("authoredClockEndMs").toInteger(-1);
    if(duration<=0||duration>SourceUnderstandingPlan::maxTotalMs||last<=0||last>duration)return {};
    return {{"audioReceipt",ar.ledgerId},{"captionReceipt",sr.ledgerId},
        {"audioDurationMs",duration},{"captionMaxCueEndMs",last}};
}
std::shared_ptr<Run> freeze(Store&db,const QString&queue,const M::Authority&a,M::CurrentAuthority current,
                            const std::shared_ptr<PP::Monitor>&monitor){
    if(!M::validTrackProfile(a))return {};
    const bool wavOnly=M::wavOnly(a);
    if(!ownerCurrent(db,a,current)||a.videos.isEmpty()||a.videos.size()+(wavOnly?1:2)>maxRoleSources||
        a.audio.role!="external_audio"||(wavOnly&&a.audio.gain!=1.)||
        a.audio.startMs!=0||a.audio.inMs!=0||!std::isfinite(a.audio.gain)||a.audio.gain<0||a.audio.gain>2||a.audio.cueScope!=TM::Interval{}||a.audio.durationMs<=0||a.audio.durationMs>SourceUnderstandingPlan::maxTotalMs)return {};
    if(!wavOnly&&(a.caption.role!="authored_caption"||a.audio.asset==a.caption.asset||
        a.caption.startMs!=0||a.caption.inMs!=0||a.caption.gain!=0||a.caption.durationMs!=a.audio.durationMs||
        a.caption.cueScope!=TM::Interval{0,a.audio.durationMs}||!TM::valid(a.caption.cueScope)))return {};
    const auto q=queueSnapshot(db,a.project,queue,a.ordinary);if(!q)return {};
    const auto doc=C::actualDocument(db,a.project,a.revision);
    if(a.ordinary){
        const auto expected=ordinaryBatchBasis(db,a.project,queue,*q,doc,a.videos,a.audio.asset,
            wavOnly?std::optional<QString>{}:std::optional<QString>{a.caption.asset});
        if(!monitor||monitor->ownerProject!=a.project||monitor->ownerAdmissionHash!=C::hash(M::identity(a))||
           expected.isEmpty()||expected["audioReceipt"]!=a.audio.queueReceipt||
           (!wavOnly&&expected["captionReceipt"]!=a.caption.queueReceipt)||expected["audioDurationMs"]!=a.audio.durationMs||
           a.ordinaryBatch!=C::hash(expected))return {};
    }
    auto run=std::make_shared<Run>();run->authority=a;run->current=std::move(current);run->queue=queue;run->snapshot=*q;run->document=doc;
    run->monitor=monitor?monitor:std::make_shared<PP::Monitor>();
    if(run->monitor->cancelled.load())return {};
    QSet<QString> seen; qint64 bytes=0;
    const auto add=[&](Selected&&s){
        const auto size=s.descriptor.value("bytes").toInteger(-1);
        if(seen.contains(s.asset)||size<=0||size>byteBudget-bytes)return false;
        seen.insert(s.asset);bytes+=size;run->selected.append(std::move(s));return true;
    };
    qint64 available=0;
    for(const auto&role:a.videos){
        Selected s;if(!selectVideo(db,a.project,doc,*q,role,s))return {};
        for(auto v:s.allowed){const auto range=v.toObject();available+=range.value("endMs").toInteger()-range.value("startMs").toInteger();}
        if(!add(std::move(s)))return {};
    }
    if(available<a.audio.durationMs)return {};
    Selected audio;
    if(!selectLocal(db,a.project,queue,doc,*q,a.audio.asset,"audio",audio)||audio.ledgerId!=a.audio.queueReceipt||
        audio.ledger["observedMs"]!=a.audio.durationMs||(wavOnly&&audio.modality!="audio_wav")||!add(std::move(audio)))return {};
    if(!wavOnly){
        Selected subtitle;
        if(!selectLocal(db,a.project,queue,doc,*q,a.caption.asset,"subtitle",subtitle)||subtitle.ledgerId!=a.caption.queueReceipt||
           subtitle.ledger.value("authoredClockEndMs").toInteger(-1)>a.caption.cueScope.end||!add(std::move(subtitle)))return {};
    }
    if(!ownerCurrent(db,a,run->current))return {};
    const auto after=queueSnapshot(db,a.project,queue,a.ordinary);
    return after&&queueSame(*after,*q)&&(!a.ordinary||ordinaryOrigin(db,a.project,queue,*after))?run:std::shared_ptr<Run>{};
}
void cancel(const std::shared_ptr<Run>&r){if(r&&r->monitor)r->monitor->cancelled.store(true);}
QFuture<std::shared_ptr<const Verified>> verifyAsync(const std::shared_ptr<Run>&r){
    const bool admitted=r&&!r->started.exchange(true);
    return QtConcurrent::run([r,admitted]()->std::shared_ptr<const Verified>{
        if(!admitted||r->monitor->cancelled.load())return {};
        auto out=std::make_shared<Verified>();out->run=r;
        // One actual full SHA/held-file acquisition shared with native commit.
        // Native parser checks below additionally observe the selected PCM
        // windows and compare the exact raw SRT snapshot; no ASR rerun.
        for(const auto&s:r->selected)if(!frozenFileCurrent(s))return {};
        auto held=std::make_shared<WholeMultiroleCommit::HeldSources>(
            WholeMultiroleCommit::HeldSources::prepare(r->document,r->authority,r->monitor));
        const bool wavOnly=M::wavOnly(r->authority);
        if(!held->current(r->document,r->authority)||held->srt().isEmpty()!=wavOnly)return {};
        out->held=held;
        for(const auto&s:r->selected){
            const auto active=[&]{return !r->monitor->cancelled.load()&&matchesHeld(s,*out);};
            if(!active())return {};
            if(s.kind=="audio"){
                if(s.modality=="audio_wav48"){
                    const auto plan=s.ledger.value("binding").toObject().value("plan").toObject();
                    auto witness=SourceMixedAudio48Proof::verify(s.producer,s.ledger,plan,
                        r->snapshot.manifest.value("consent").toObject(),s.row,active);
                    if(!witness)return {};out->audio48.emplace(std::move(*witness));
                }else if(!localFreshAudio(s,active))return {};
            }
            if(s.kind=="subtitle"&&(wavOnly||!localFreshSrt(s,active,held->srt())))return {};
        }
        if(r->monitor->cancelled.load()||!held->current(r->document,r->authority))return {};
        QJsonObject evidence;
        for(const auto&s:r->selected){
            if(!matchesHeld(s,*out))return {};
            QJsonObject witness{{"ledgerId",s.ledgerId}};
            if(!wavOnly||s.kind!="video")witness["producerId"]=s.producerId;
            evidence[s.asset]=witness;
        }
        QJsonObject seal{{"authority",M::identity(r->authority)},{"queue",r->queue},
                         {"held",held->proofHash()},{"receipts",evidence}};
        if(wavOnly)seal["trackProfile"]=M::wavOnlyProfile;
        else seal["srtSha256"]=TS::Detail::digest(held->srt());
        out->seal=C::hash(seal);
        return out;
    });
}
Proofs bind(Store&db,const std::shared_ptr<Run>&r,const std::shared_ptr<const Verified>&v){
    const auto active=[&db,r,v]{
        if(allCurrent(db,r,v))return true;
        cancel(r);return false;
    };
    if(!active())return {};
    Proofs result;
    for(const auto&s:r->selected){
        if(s.kind!="video")continue;
        const auto digest=s.descriptor.value("sha256").toString();
        U::Grant grant{r->authority.project,r->authority.owner,s.asset,digest,s.item.value("profile").toObject(),
            s.allowed,{s.rawRef},active};
        result.videoProofs.append({s.asset,ScopeEvidence::snapshotHash(s.row),digest,grant,[active,digest]{return active()?digest:QString{};}});
    }
    if(r->authority.ordinary)result.ordinarySlices=[&db,r,active](const QString&aid,const QJsonArray&ranges,int ordinal){
        if(!active())return SourceUnderstandingSlice::unavailable();
        for(const auto&s:r->selected){
            if(s.asset!=aid||s.kind!="video")continue;
            const auto digest=s.descriptor["sha256"].toString();const auto profile=s.item["profile"].toObject();
            const auto receipt=s.ledger;MultimodalEvidence::Range span;
            if(s.allowed!=ranges||!MultimodalEvidence::span(receipt["plan"].toObject(),span))break;
            const C::SourcePermit permit{aid,digest,s.catalog["configurationFingerprint"].toString(),profile,
                s.descriptor["bytes"].toInteger(),active};
            const auto refs=C::currentReferences(db,{r->authority.project,r->authority.owner,r->authority.revision,permit,ranges,active});
            if(refs.size()!=1||refs.first().receiptId!=s.ledgerId||refs.first().rawRef!=s.rawRef||
               refs.first().chunkId!=s.chunkId||refs.first().observedRange.a!=span.a||refs.first().observedRange.b!=span.b)break;
            const U::Grant grant{r->authority.project,r->authority.owner,aid,digest,profile,ranges,{s.rawRef},active};
            return SourceUnderstandingSlice::querySelected(db,grant,{SourceUnderstandingSlice::Mode::Range,ranges,-1,{},ordinal},
                {{s.chunkId,{s.rawRef,span}}});
        }
        return SourceUnderstandingSlice::unavailable();
    };
    result.localFreshness=[active,r](const QJsonObject&asset,const QJsonObject&record){
        if(!active())return QString{};
        for(const auto&s:r->selected)
            if(s.kind!="video"&&s.row==asset&&s.producer==record)return s.producerId;
        return QString{};
    };
    result.heldGuard=result.localFreshness;
    result.runtimeCurrent=[r,v]{
        const auto live=[r]{return r&&!r->monitor->cancelled.load();};
        return live()&&v&&v->run==r&&(!v->audio48||v->audio48->current(live));
    };
    result.current=active()&&result.runtimeCurrent()&&result.videoProofs.size()==r->authority.videos.size();
    return result.current?result:Proofs{};
}
QByteArray srtBytes(const std::shared_ptr<const Verified>&v){return v&&v->run&&!v->run->monitor->cancelled.load()?v->held->srt():QByteArray{};}
QString proofHash(const std::shared_ptr<const Verified>&v){return v&&v->run&&!v->run->monitor->cancelled.load()?v->seal:QString{};}
std::shared_ptr<const WholeMultiroleCommit::HeldSources> nativeHeld(const std::shared_ptr<const Verified>&v){
    return v&&v->run&&!v->run->monitor->cancelled.load()?v->held:std::shared_ptr<const WholeMultiroleCommit::HeldSources>{};
}
// Additive owner-bound exact scheduling path, kept separate from V1's
// paired full-clock model proposal. The existing select/current helpers
// qualify the real source receipts; no invented media observation or role.
namespace RoleV2 {
namespace R=RoleCompositionPlan;
namespace H=RoleCompositionHold;
namespace N=RoleCompositionCommit;
struct Run {
    QJsonObject grant,document;
    QString project,queue; qint64 revision=-1;
    QueueSnapshot snapshot;
    QList<Selected> selected;
    Lease lease;
    std::shared_ptr<PP::Monitor> monitor;
    std::atomic_bool started{false};
};
struct Verified {
    std::shared_ptr<Run> run;
    std::shared_ptr<const H::Sources> held;
    std::vector<SourceMixedAudio48Proof::Witness> audio48;
    QString seal;
};
namespace {
bool live(const std::shared_ptr<Run>&r){
    try{return r&&r->monitor&&!r->monitor->cancelled.load()&&r->lease&&r->lease();}
    catch(...){return false;}
}
bool ownerCurrent(Store&db,const std::shared_ptr<Run>&r){
    if(!live(r))return false;
    const auto&g=r->grant;const auto id=g.value("job").toString(),turn=g.value("owner").toString();
    const auto doc=C::actualDocument(db,r->project,r->revision),owner=C::ownerRow(db,r->project,turn),job=db.get("jobs",id);
    return doc==r->document&&R::validate(doc,g)&&!owner.isEmpty()&&owner.value("id")==turn&&owner.value("role")=="user"&&
        owner.value("status")=="running"&&owner.value("text")==job.value("prompt")&&
        ScopeEvidence::promptHash(owner.value("text").toString())==g.value("ownerHash")&&
        owner.value(N::grantKey)==g&&job.value(N::grantKey)==g&&job.value("id")==id&&
        job.value("projectId")==r->project&&job.value("scope")==r->project&&job.value("messageId")==turn&&
        job.value("status")=="running"&&job.value("stage")=="role_composition_prepare"&&job.value("requiresTimelineEdit")==true&&
        SourceUnderstandingPlan::falseOrUnset(job.value("wantsExport"))&&SourceUnderstandingPlan::falseOrUnset(job.value("adviceOnly"))&&
        SourceUnderstandingPlan::falseOrUnset(job.value("analysisOnly"))&&SourceUnderstandingPlan::falseOrUnset(job.value("savedTimelineEdit"))&&
        SourceUnderstandingPlan::optionalEmptyArray(job.value("commands"))&&!db.hasRoundEdits(r->project,id)&&live(r);
}
bool runtimeCurrent(const std::shared_ptr<Run>&r,const std::shared_ptr<const Verified>&v){
    if(!live(r)||!v||v->run!=r||!v->held||!U::fingerprint(v->seal))return false;
    for(const auto&proof:v->audio48)if(!proof.current([&]{return live(r);}))return false;
    return live(r);
}
bool allCurrent(Store&db,const std::shared_ptr<Run>&r,const std::shared_ptr<const Verified>&v){
    if(!runtimeCurrent(r,v)||!v->held->current(r->document,r->grant)||!ownerCurrent(db,r))return false;
    const auto q=queueSnapshot(db,r->project,r->queue);
    if(!q||!queueSame(*q,r->snapshot))return false;
    const auto sources=r->grant.value("sources").toObject();
    for(const auto&s:r->selected){
        if(!frozenFileCurrent(s)||!v->held->bound(s.row,sources.value(s.asset).toObject())||
           !selectedCurrent(db,r->project,r->revision,r->snapshot,s))return false;
    }
    return live(r);
}
QJsonObject qualifyImpl(Store&db,const QJsonObject&draft,QList<Selected>*selected,QueueSnapshot*outQueue){
    // Derived source authority is filled only from native stored receipts,
    // not caller-provided hashes/cue summaries.
    if(draft.contains("sources")||draft.contains("queueGeneration")||
       !R::keys(draft,{"version","project","owner","job","epoch","revision","beforeHash","ownerHash","queue","routeHash",
           "pictures","audio","captions","canvas","totalMs","protections"}))return {};
    const auto pid=draft.value("project").toString(),queue=draft.value("queue").toString();
    const auto rev=draft.value("revision").toInteger(-1);
    if(!C::id(pid)||!C::id(draft.value("owner").toString())||!C::id(draft.value("job").toString())||rev<0||
       !C::fingerprint(queue)||!draft.value("pictures").isArray()||!draft.value("audio").isArray()||
       !draft.value("captions").isArray())return {};
    const auto doc=C::actualDocument(db,pid,rev);
    if(doc.isEmpty()||ScopeEvidence::snapshotHash(doc)!=draft.value("beforeHash")||!SourceUnderstandingPlan::emptyDraft(doc))return {};
    const auto q=queueSnapshot(db,pid,queue);if(!q)return {};
    const auto pictures=draft.value("pictures").toArray(),audio=draft.value("audio").toArray(),captions=draft.value("captions").toArray();
    if(pictures.isEmpty()||pictures.size()>R::maxPictures||audio.size()>R::maxAudio||captions.size()>R::maxCaptions||
        (audio.isEmpty()&&captions.isEmpty()))return {};
    QList<Selected> found;QHash<QString,QString> kinds;QJsonObject sources;QJsonArray exactCaptions;
    qint64 bytes=0;
    const auto find=[&](const QString&aid,const QString&kind)->Selected*{
        if(kinds.contains(aid)){
            if(kinds.value(aid)!=kind)return nullptr;
            for(auto&s:found)if(s.asset==aid)return &s;
            return nullptr;
        }
        if(found.size()>=R::maxSources||!C::id(aid))return nullptr;
        Selected s;
        if(kind=="video"){
            const auto duration=C::assetRow(doc,aid).value("durationMs").toInteger(-1);
            // Exact owner-specified source/time placement is local native
            // geometry, not a claim of content at unobserved times. Require
            // genuine current whole-source visual receipt + at least one
            // actual observation, while R::validate bounds the exact slice.
            if(duration<=0||!selectVideo(db,pid,doc,*q,{aid,{{0,duration}}},s))return nullptr;
        }else if(!selectLocal(db,pid,queue,doc,*q,aid,kind,s))return nullptr;
        const auto n=s.descriptor.value("bytes").toInteger(-1);
        if(n<=0||n>byteBudget-bytes)return nullptr;
        bytes+=n;const auto proof=R::sourceRow(s.row,kind,s.ledgerId);
        if(proof.isEmpty())return nullptr;
        sources[aid]=proof;kinds.insert(aid,kind);found.append(std::move(s));return &found.last();
    };
    for(auto v:pictures){const auto row=v.toObject();
        if(!R::keys(row,{"assetId","timelineStartMs","sourceInMs","durationMs"})||!find(row.value("assetId").toString(),"video"))return {};}
    for(auto v:audio){const auto row=v.toObject();
        if(!R::keys(row,{"assetId","purpose","track","timelineStartMs","sourceInMs","durationMs","gain"}))return {};
        const auto s=find(row.value("assetId").toString(),"audio");
        if(!s||s->ledger.value("observedMs")!=s->row.value("durationMs"))return {};
    }
    QSet<QString> textAssets;
    for(auto v:captions){auto row=v.toObject();const auto aid=row.value("assetId").toString();
        if(!R::keys(row,{"assetId","timelineOffsetMs","preserveAll"})||textAssets.contains(aid))return {};
        const auto s=find(aid,"subtitle");
        if(!s)return {};
        const auto ev=s->producer.value("evidence").toObject();const auto cues=ev.value("cues").toArray();
        const auto end=s->ledger.value("authoredClockEndMs").toInteger(-1);qint64 first=end;
        if(end<=0||cues.isEmpty()||cues.size()!=s->ledger.value("cues").toInteger(-1))return {};
        for(auto c:cues){const auto cue=c.toObject();const auto a=cue.value("startMs").toInteger(-1),b=cue.value("endMs").toInteger(-1);
            if(a<0||b<=a||b>end||!cue.value("literal").isString()||cue.value("literal").toString().isEmpty())return {};
            first=qMin(first,a);}
        row["cueCount"]=cues.size();row["firstCueMs"]=first;row["maxCueEndMs"]=end;
        exactCaptions.append(row);textAssets.insert(aid);
    }
    auto grant=draft;grant["sources"]=sources;grant["queueGeneration"]=q->state.value("generation");grant["captions"]=exactCaptions;
    if(!R::validate(doc,grant))return {};
    const auto now=queueSnapshot(db,pid,queue);
    if(!now||!queueSame(*now,*q)||C::actualDocument(db,pid,rev)!=doc)return {};
    if(selected)*selected=std::move(found);
    if(outQueue)*outQueue=*q;
    return grant;
}
}
QJsonObject qualify(Store&db,const QJsonObject&draft){return qualifyImpl(db,draft,nullptr,nullptr);}
std::shared_ptr<Run> freeze(Store&db,const QJsonObject&grant,Lease lease,const std::shared_ptr<PP::Monitor>&monitor){
    if(!lease||!monitor||monitor->cancelled.load())return {};
    auto r=std::make_shared<Run>();r->grant=grant;r->lease=std::move(lease);r->monitor=monitor;
    r->project=grant.value("project").toString();r->queue=grant.value("queue").toString();r->revision=grant.value("revision").toInteger(-1);
    r->document=C::actualDocument(db,r->project,r->revision);
    if(!R::validate(r->document,grant)||!ownerCurrent(db,r))return {};
    auto draft=grant;draft.remove("sources");draft.remove("queueGeneration");QJsonArray texts;
    for(auto v:grant.value("captions").toArray()){auto c=v.toObject();c.remove("cueCount");c.remove("firstCueMs");c.remove("maxCueEndMs");texts.append(c);}
    draft["captions"]=texts;
    if(qualifyImpl(db,draft,&r->selected,&r->snapshot)!=grant||!ownerCurrent(db,r))return {};
    return r;
}
void cancel(const std::shared_ptr<Run>&r){if(r&&r->monitor)r->monitor->cancelled.store(true);}
QFuture<std::shared_ptr<const Verified>> verifyAsync(const std::shared_ptr<Run>&r){
    const bool admitted=r&&!r->started.exchange(true);
    // Do not call Studio/Store lease on worker. Only the shared cancellation
    // monitor and immutable native held source stamps/files are accessed.
    return QtConcurrent::run([r,admitted]()->std::shared_ptr<const Verified>{
        if(!admitted||!r->monitor||r->monitor->cancelled.load())return {};
        for(const auto&s:r->selected)if(!frozenFileCurrent(s))return {};
        auto v=std::make_shared<Verified>();v->run=r;v->held=H::Sources::prepare(r->document,r->grant,r->monitor);
        if(!v->held||!v->held->current(r->document,r->grant))return {};
        const auto sources=r->grant.value("sources").toObject();QJsonObject ids;
        for(const auto&s:r->selected){
            const auto active=[&]{return !r->monitor->cancelled.load()&&frozenFileCurrent(s)&&v->held->bound(s.row,sources.value(s.asset).toObject());};
            if(!active())return {};
            if(s.kind=="audio"){
                if(s.modality=="audio_wav48"){
                    const auto plan=s.ledger.value("binding").toObject().value("plan").toObject();
                    auto witness=SourceMixedAudio48Proof::verify(s.producer,s.ledger,plan,
                        r->snapshot.manifest.value("consent").toObject(),s.row,active);
                    if(!witness)return {};v->audio48.push_back(std::move(*witness));
                }else if(!localFreshAudio(s,active))return {};
            }else if(s.kind=="subtitle"&&!localFreshSrt(s,active,v->held->authoredBytes(s.row)))return {};
            if(!active())return {};
            ids[s.asset]=QJsonObject{{"ledgerId",s.ledgerId},{"producerId",s.producerId}};
        }
        if(r->monitor->cancelled.load()||!v->held->current(r->document,r->grant))return {};
        v->seal=C::hash({{"grant",r->grant},{"queue",r->queue},{"held",v->held->proofHash()},{"receipts",ids}});
        return v;
    });
}
N::Hooks bind(Store&db,const std::shared_ptr<Run>&r,const std::shared_ptr<const Verified>&v){
    const auto active=[&db,r,v](){return allCurrent(db,r,v);};
    if(!active())return {};
    return {[r,v]{return runtimeCurrent(r,v);},
        [&db,r,v](const auto&g,const auto&d){
            if(g!=r->grant||d!=r->document||!runtimeCurrent(r,v)||!ownerCurrent(db,r))return false;
            const auto q=queueSnapshot(db,r->project,r->queue);
            return q&&queueSame(*q,r->snapshot)&&live(r);
        },
        [&db,r,v](const auto&row,const auto&proof){
            if(!live(r)||!v->held->bound(row,proof))return false;
            for(const auto&s:r->selected)
                if(s.row==row)return frozenFileCurrent(s)&&selectedCurrent(db,r->project,r->revision,r->snapshot,s)&&live(r);
            return false;
        },
        [r,v](const auto&d){return runtimeCurrent(r,v)&&v->held->current(d,r->grant);},
        [r,v](const auto&row){return runtimeCurrent(r,v)?v->held->authoredBytes(row):QByteArray{};},v->seal};
}
}

// Additional read-only pre-selection seam. Existing exact-schedule V2
// qualify/freeze/verify/bind above are unchanged. This path never writes a
// grant or fabricates a final schedule just to obtain candidate sources.
namespace RoleUniverse {
namespace H=RoleCompositionHold;
namespace N=RoleCompositionCommit;
class HeldAccess {
public:
    static std::shared_ptr<const H::Sources> prepare(const QJsonObject&doc,const QJsonObject&sourceSet,
        const std::shared_ptr<PP::Monitor>&monitor){
        // The private common loop is only reached from this native
        // discovery worker, after each source receipt was qualified.
        return H::Sources::prepareSelected(doc,sourceSet,monitor);
    }
    static bool current(const std::shared_ptr<const H::Sources>&held,const QJsonObject&doc,const QJsonObject&sourceSet){
        return held&&held->sources_==sourceSet&&held->currentImpl(doc);
    }
};
struct Run {
    QJsonObject authority,document,route,sourceSet,entries;
    Shape shape;
    QueueSnapshot snapshot;
    QList<Selected> selected;
    Lease lease;
    std::shared_ptr<PP::Monitor> monitor;
    std::atomic_bool started{false};
};
struct Verified {
    std::shared_ptr<Run> run;
    std::shared_ptr<const H::Sources> held;
    std::vector<SourceMixedAudio48Proof::Witness> audio48;
    QString seal;
};
namespace {
bool notCanceled(const std::shared_ptr<Run>&r){
    return r&&r->monitor&&!r->monitor->cancelled.load();
}
bool ownerCurrent(Store&db,const std::shared_ptr<Run>&r){
    if(!enabled()||!notCanceled(r)||!r->lease)return false;
    const auto&a=r->authority;const auto&s=r->shape;
    const auto doc=C::actualDocument(db,s.project,s.revision),owner=C::ownerRow(db,s.project,s.owner),
        job=db.get("jobs",s.job);
    const auto projectRoute=owner.value("ownerProjectRoute").toObject();
    if(doc!=r->document||!inspect(a,doc).valid()||owner.value("id")!=s.owner||
       projectRoute.isEmpty()||projectRoute.value("origin")!=s.project||projectRoute.value("target")!=s.project||
       projectRoute.value("switched")!=false||projectRoute.value("targetRevision")!=doc.value("revision")||
       owner.value("role")!="user"||owner.value("status")!="running"||
       owner.value("text")!=job.value("prompt")||
       ScopeEvidence::promptHash(owner.value("text").toString())!=a.value("ownerHash")||
       owner.value(authorityKey)!=a||job.value(authorityKey)!=a||
       owner.value(routeKey)!=r->route||job.value(routeKey)!=r->route||
       job.value("id")!=s.job||job.value("scope")!=s.project||job.value("projectId")!=s.project||
       job.value("messageId")!=s.owner||job.value("status")!="running"||job.value("stage")!=stage||
       job.value("requiresTimelineEdit")!=true||owner.contains(N::grantKey)||job.contains(N::grantKey)||
       !owner.value("connectionId").isString()||owner.value("connectionId")!=job.value("connectionId")||
       owner.value("requestedModel")!=job.value("requestedModel")||
       !owner.value("requestedModel").isString()||
       !ProjectRoute::jobValid(db,job)||db.hasRoundEdits(s.project,s.job))return false;
    for(auto k:{"analysisOnly","adviceOnly","wantsExport","savedTimelineEdit","manager","batch","verifiedEditing"})
        if(!SourceUnderstandingPlan::falseOrUnset(job.value(k)))return false;
    for(auto k:{"commands","guides","handling","acceptedGuides","attachments","sourcePaths"})
        if(!SourceUnderstandingPlan::optionalEmptyArray(job.value(k)))return false;
    for(auto k:{"analysisOnly","adviceOnly","wantsExport"})
        if(!SourceUnderstandingPlan::falseOrUnset(owner.value(k)))return false;
    for(auto k:{"attachments","sourcePaths"})
        if(!SourceUnderstandingPlan::optionalEmptyArray(owner.value(k)))return false;
    for(auto k:{"retryBinding","typedIntentKey","creativeIntentKey","providerWholeScopeAtSend","homeChildBasis"})
        if(job.value(k).isObject()||job.value(k).isString())return false;
    const auto actualRoute=destination(db.get("connections",owner.value("connectionId").toString()),
        owner.value("requestedModel").toString());
    if(actualRoute.isEmpty()||actualRoute!=r->route||actualRoute.value("connectionId")!=owner.value("connectionId")||
       U::hash(actualRoute)!=a.value("routeHash"))return false;
    try{return r->lease(a,doc,owner,job)&&notCanceled(r);}
    catch(...){return false;}
}
bool queueCurrent(Store&db,const std::shared_ptr<Run>&r){
    if(!notCanceled(r))return false;
    const auto q=queueSnapshot(db,r->shape.project,r->shape.queue);
    return q&&q->state.value("generation")==r->shape.generation&&queueSame(*q,r->snapshot);
}
// Reuse the canonical fusion that C::verifiedReceipt independently
// reconstructed from the genuine immutable raw capture. Lower only actual
// authorized sample points; a point never certifies its enclosing interval.
QJsonArray videoSamples(const Selected&s,const QList<S::Range>&ranges,const QJsonObject&doc){
    QJsonArray out;QSet<qint64> times;QList<bool> covered(ranges.size(),false);
    QStringList markers{doc.value("id").toString(),doc.value("name").toString(),s.rawRef,s.chunkId,s.ledgerId,s.catalogKey,s.recognitionOwner};
    for(auto v:doc.value("assets").toArray()){
        const auto row=v.toObject();
        for(auto k:{"id","path","name","contentId","fileName"})markers.append(row.value(k).toString());
        const QFileInfo file(row.value("path").toString());markers.append(file.fileName());markers.append(file.completeBaseName());
    }
    for(auto v:s.raw.value("segments").toArray()){
        const auto raw=v.toObject();markers.append(raw.value("visualObservation").toObject().value("frameId").toString());
        markers.append(raw.value("visualSampleIdentity").toObject().value("jpegSha256").toString());
    }
    const auto fusion=s.derived.value("fusion").toObject();
    if(fusion.value("status")!="observations_only")return {};
    for(auto v:fusion.value("frames").toArray()){
        const auto row=v.toObject();const auto sample=row.value("sampleMs");
        if(!v.isObject()||!TM::integer(sample,0,R::maxMediaMs)||
           row.value("origin")!="provider_frame_observation"||row.value("coverage")!="sample_point_only")return {};
        const auto at=sample.toInteger(-1);qsizetype included=-1;
        for(qsizetype i=0;i<ranges.size();++i)if(at>=ranges.at(i).l&&at<ranges.at(i).r){included=i;break;}
        if(included<0||times.contains(at))continue;
        // Source-local generated labels/IDs, paths and any related provider
        // marker must never become planner content. This is an independent
        // allowlist, not a prompt instruction. Drop the affected individual
        // fields; do not substitute made-up observations. Unknown coverage
        // remains unknown and each requested range still needs real content.
        auto scene=row.value("scene");if(S::privateSemanticText(scene,markers))scene=QString{};
        QJsonArray events,texts;
        for(auto event:row.value("events").toArray())if(!S::privateSemanticText(event,markers))events.append(event);
        for(auto t:row.value("visibleText").toArray()){
            auto item=t.toObject();item.remove("id");
            if(!S::privateSemanticText(item.value("text"),markers))texts.append(item);
        }
        const QJsonObject semantic{{"scene",scene},{"events",events},{"visibleText",texts},{"timestamp",row.value("timestamp")}};
        if(scene.toString().trimmed().isEmpty()&&events.isEmpty()&&texts.isEmpty())continue;
        if(!S::semanticObservation(semantic,at,markers)||times.size()>=S::maxObservations)return {};
        covered[included]=true;times.insert(at);
        out.append(QJsonObject{{"sampleMs",at},{"kind","visual_sample"},{"semantic",semantic}});
    }
    for(bool b:covered)if(!b)return {};
    return out;
}
QJsonObject captionFacts(const Selected&s,const QJsonObject&caption,qint64 total){
    const auto ev=s.producer.value("evidence").toObject();const auto cues=ev.value("cues").toArray();
    const auto end=s.ledger.value("authoredClockEndMs").toInteger(-1);
    const auto offset=caption.value("timelineOffsetMs").toInteger(-1);
    qint64 first=end;
    if(end<=0||offset<0||end>total-offset||cues.isEmpty()||cues.size()>R::maxCues||
       cues.size()!=s.ledger.value("cues").toInteger(-1))return {};
    for(auto c:cues){
        const auto cue=c.toObject();const auto a=R::integer(cue.value("startMs"),0,R::maxTimelineMs),
            b=R::integer(cue.value("endMs"),1,R::maxTimelineMs);
        if(a<0||b<=a||b>end||!cue.value("literal").isString()||cue.value("literal").toString().isEmpty())return {};
        first=qMin(first,a);
    }
    return {{"cueCount",cues.size()},{"firstCueMs",first},{"maxCueEndMs",end}};
}
}
std::shared_ptr<Run> freeze(Store&db,const QJsonObject&authority,Lease lease,
    const std::shared_ptr<PP::Monitor>&monitor){
    if(!enabled()||!lease||!monitor||monitor->cancelled.load()||db.writeTransactionActive())return {};
    auto r=std::make_shared<Run>();r->authority=authority;r->lease=std::move(lease);r->monitor=monitor;
    const auto pid=authority.value("project").toString();const auto rev=authority.value("revision").toInteger(-1);
    r->document=C::actualDocument(db,pid,rev);r->shape=inspect(authority,r->document);
    if(!r->shape.valid())return {};
    const auto&s=r->shape;
    const auto owner=C::ownerRow(db,s.project,s.owner);
    r->route=owner.value(routeKey).toObject();
    if(r->route.isEmpty()||!ownerCurrent(db,r))return {};
    const auto q=queueSnapshot(db,s.project,s.queue);
    if(!q||q->state.value("generation")!=s.generation)return {};
    r->snapshot=*q;
    qint64 bytes=0;
    // Immutable receipt snapshots are discovered locally; only qualified
    // owner-selected rows enter the universe, never the whole manifest.
    const auto append=[&](Selected&&selected,QJsonObject facts)->bool{
        const auto n=selected.descriptor.value("bytes").toInteger(-1);
        if(n<=0||n>C::maxSourceBytes||n>byteBudget-bytes||
           r->selected.size()>=R::maxSources||r->sourceSet.contains(selected.asset))return false;
        const auto proof=R::sourceRow(selected.row,selected.kind,selected.ledgerId);
        if(proof.isEmpty())return false;
        bytes+=n;facts["proof"]=proof;r->sourceSet[selected.asset]=proof;r->entries[selected.asset]=facts;
        r->selected.append(std::move(selected));return true;
    };
    const auto video=authority.value("videos").toObject();
    for(auto i=video.constBegin();i!=video.constEnd();++i){
        M::Video role;role.asset=i.key();
        const auto ranges=s.videos.value(i.key());
        for(const auto&range:ranges)role.ranges.append({range.l,range.r});
        Selected row;if(!notCanceled(r)||!selectVideo(db,s.project,r->document,*q,role,row)||row.allowed!=i.value().toArray())return {};
        const auto samples=videoSamples(row,ranges,r->document);
        if(samples.isEmpty()||!append(std::move(row),{{"ranges",i.value()},{"observations",samples}}))return {};
    }
    const auto audioRows=s.optional?authority.value("audio").toArray():QJsonArray{authority.value("audio")};
    const auto captionRows=s.optional?authority.value("captions").toArray():QJsonArray{authority.value("caption")};
    for(auto item:audioRows){
        const auto role=item.toObject();const auto id=role.value("assetId").toString();
        Selected audio;
        if(!notCanceled(r)||!selectLocal(db,s.project,s.queue,r->document,*q,id,"audio",audio)||
           audio.ledger.value("observedMs")!=audio.row.value("durationMs")||
           audio.row.value("durationMs")!=role.value("durationMs"))return {};
        const auto duration=audio.row.value("durationMs");
        if(!append(std::move(audio),{{"sourceDurationMs",duration}}))return {};
    }
    for(auto item:captionRows){
        const auto role=item.toObject();const auto id=role.value("assetId").toString();
        Selected caption;
        if(!notCanceled(r)||!selectLocal(db,s.project,s.queue,r->document,*q,id,"subtitle",caption))return {};
        const auto facts=captionFacts(caption,role,s.total);
        if(facts.isEmpty()||!append(std::move(caption),facts))return {};
    }
    if(r->selected.size()!=s.videos.size()+audioRows.size()+captionRows.size()||
       !queueCurrent(db,r)||!ownerCurrent(db,r))return {};
    for(const auto&entry:r->selected)
        if(!frozenFileCurrent(entry)||!selectedCurrent(db,s.project,s.revision,*q,entry))return {};
    return r;
}
void cancel(const std::shared_ptr<Run>&r){if(r&&r->monitor)r->monitor->cancelled.store(true);}
QFuture<std::shared_ptr<const Verified>> verifyAsync(const std::shared_ptr<Run>&r){
    const bool admitted=enabled()&&r&&!r->started.exchange(true);
    // No Store or Studio access on worker. Full actual bytes of every
    // candidate are held simultaneously; aggregate size remains bounded.
    return QtConcurrent::run([r,admitted]()->std::shared_ptr<const Verified>{
        if(!admitted||!notCanceled(r))return {};
        for(const auto&s:r->selected)if(!frozenFileCurrent(s))return {};
        auto v=std::make_shared<Verified>();v->run=r;v->held=HeldAccess::prepare(r->document,r->sourceSet,r->monitor);
        if(!HeldAccess::current(v->held,r->document,r->sourceSet))return {};
        QJsonObject ids;
        for(const auto&s:r->selected){
            const auto active=[&]{return notCanceled(r)&&frozenFileCurrent(s)&&v->held->bound(s.row,r->sourceSet.value(s.asset).toObject());};
            if(!active())return {};
            if(s.kind=="audio"){
                if(s.modality=="audio_wav48"){
                    const auto plan=s.ledger.value("binding").toObject().value("plan").toObject();
                    auto witness=SourceMixedAudio48Proof::verify(s.producer,s.ledger,plan,
                        r->snapshot.manifest.value("consent").toObject(),s.row,active);
                    if(!witness)return {};v->audio48.push_back(std::move(*witness));
                }else if(!localFreshAudio(s,active))return {};
            }else if(s.kind=="subtitle"&&!localFreshSrt(s,active,v->held->authoredBytes(s.row)))return {};
            if(!active())return {};
            ids[s.asset]=QJsonObject{{"ledgerId",s.ledgerId},{"producerId",s.producerId}};
        }
        if(!HeldAccess::current(v->held,r->document,r->sourceSet)||!notCanceled(r))return {};
        v->seal=C::hash({{"authority",r->authority},{"queue",r->snapshot.state},{"manifest",r->snapshot.manifest},
            {"held",v->held->proofHash()},{"receipts",ids},{"entries",r->entries}});
        return U::fingerprint(v->seal)?v:std::shared_ptr<const Verified>{};
    });
}
bool heldCurrent(const std::shared_ptr<Run>&r,const std::shared_ptr<const Verified>&v,const QJsonObject&document){
    if(!enabled()||!notCanceled(r)||!v||v->run!=r||!U::fingerprint(v->seal)||document.value("id")!=r->shape.project||
       !HeldAccess::current(v->held,document,r->sourceSet))return false;
    for(const auto&proof:v->audio48)if(!proof.current([&]{return notCanceled(r);}))return false;
    for(const auto&s:r->selected)
        if(!notCanceled(r)||!frozenFileCurrent(s)||!v->held->bound(s.row,r->sourceSet.value(s.asset).toObject()))return false;
    return notCanceled(r);
}
// Persisted recognition rows are still historical evidence after our one
// native revision advances. Do not pretend the old recognition owner is
// valid for a new arbitrary timeline: verify exact stored snapshots instead.
bool acceptedCurrent(Store&db,const std::shared_ptr<Run>&r,const std::shared_ptr<const Verified>&v,const QJsonObject&doc){
    if(!heldCurrent(r,v,doc)||db.get("documents",r->shape.project)!=doc||
       db.get("projects",r->shape.project).value("revision")!=doc.value("revision"))return false;
    const auto revision=doc.value("revision").toInteger(-1);
    if(revision==r->shape.revision){
        if(doc!=r->document||!queueCurrent(db,r))return false;
        for(const auto&s:r->selected)if(!selectedCurrent(db,r->shape.project,revision,r->snapshot,s))return false;
        return heldCurrent(r,v,doc);
    }
    if(revision!=r->shape.revision+1||doc.value("assets")!=r->document.value("assets")||
       db.get(V::pointerSpace,r->shape.project)!=r->snapshot.pointer||
       C::manifest(db,r->shape.queue)!=r->snapshot.manifest||
       C::state(db,r->shape.queue)!=r->snapshot.state||
       V::frozenSources(db,r->shape.project,r->snapshot.owner.value("id").toString())!=r->snapshot.proof||
       C::ownerRow(db,r->shape.project,r->snapshot.owner.value("id").toString())!=r->snapshot.owner||
       db.get("jobs",r->snapshot.job.value("id").toString())!=r->snapshot.job)return false;
    for(const auto&s:r->selected){
        if(C::assetRow(doc,s.asset)!=s.row||C::ownerRow(db,r->shape.project,s.recognitionOwner)!=s.recognitionRow)return false;
        if(s.kind=="video"){
            const auto originItem=C::item(C::state(db,s.recognitionRow.value("sourceUnderstandingQueue").toString()),s.asset);
            bool originalReceipt=false;for(auto chunk:originItem.value("chunks").toArray())originalReceipt|=chunk.toObject().value("receiptId")==s.ledgerId;
            if(!originalReceipt||db.get(C::catalogSpace,s.catalogKey)!=s.catalog||db.get(C::receiptSpace,s.ledgerId)!=s.ledger||
               db.get(SourceAnalysis::dataSpace,s.rawRef)!=s.raw||db.get(U::chunkSpace,s.chunkId)!=s.derived)return false;
        }else {
            const bool audio=s.kind=="audio";
            if(db.get(C::localCatalogSpace,s.catalogKey)!=s.catalog||db.get(C::localReceiptSpace,s.ledgerId)!=s.ledger||
               db.get(s.modality=="audio_wav48"?QString::fromLatin1(Source48QueueProof::space):audio?audioSpace:TS::receiptSpace,s.producerId)!=s.producer||
               V::frozenSources(db,r->shape.project,s.recognitionOwner)!=s.recognitionProof)return false;
            if(!audio){
                TS::Permit permit{r->shape.project,s.asset,s.recognitionOwner,C::hash(s.row),r->shape.revision,
                   quint64(s.ledger.value("binding").toObject().value("generation").toInteger()),{}};
                if(db.get(TS::grantSpace,s.grantKey)!=s.grant||db.get(TS::indexSpace,TS::Detail::key(permit))!=s.grantIndex)return false;
            }
        }
    }
    return heldCurrent(r,v,doc);
}
QJsonObject qualified(Store&db,const std::shared_ptr<Run>&r,const std::shared_ptr<const Verified>&v){
    if(!ownerCurrent(db,r)||!heldCurrent(r,v,r->document)||!queueCurrent(db,r))return {};
    for(const auto&s:r->selected)
        if(!selectedCurrent(db,r->shape.project,r->shape.revision,r->snapshot,s))return {};
    // Check every variable semantic field against all selected raw receipts
    // and frame identities, not merely the currently lowered source. These
    // native markers are never part of the returned qualified object.
    QStringList markers;
    for(const auto&source:r->selected){
        for(const auto&marker:{source.catalogKey,source.ledgerId,source.producerId,source.recognitionOwner,source.rawRef,source.chunkId,source.grantKey})
            markers.append(marker);
        for(auto row:source.raw.value("segments").toArray()){
            const auto raw=row.toObject();markers.append(raw.value("visualObservation").toObject().value("frameId").toString());
            markers.append(raw.value("visualSampleIdentity").toObject().value("jpegSha256").toString());
        }
    }
    if(S::privateSemanticText(r->authority.value("goal"),markers))return {};
    for(auto it=r->entries.begin();it!=r->entries.end();++it)
        for(auto sample:it.value().toObject().value("observations").toArray()){
            const auto point=sample.toObject();
            if(!S::semanticObservation(point.value("semantic").toObject(),point.value("sampleMs").toInteger(-1),markers))return {};
        }
    const QJsonObject result{{"seal",v->seal},{"sources",r->entries}};
    // Independent exact skeleton compatibility check on the *actual*
    // qualified universe, not on guessed media or a fake schedule.
    const auto frozen=S::Frozen::freeze(r->authority,result,r->document,S::freshNonce(),true);
    if(!frozen.frozen()||!queueCurrent(db,r)||!ownerCurrent(db,r)||!heldCurrent(r,v,r->document))return {};
    return result;
}
}
}
