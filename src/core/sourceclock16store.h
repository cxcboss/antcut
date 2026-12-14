#pragma once

#include "sourceunderstandingcatalog.h"
#include "media/sourceclock16.h"
#include "projectroute.h"
#include "sourceunderstandingplanproof.h"

// Host-private provisional receipt. It has no current pointer before
// successful native completion. The existing finishJob/updateJob writes the
// exact private receipt link with its completed native job row; a separate
// owner-status write may still fail, so cold read requires both.
namespace SourceClock16Store {
namespace C=SourceUnderstandingCatalog;
inline const QString receiptSpace="sourceUnderstandingNativeClock16/v2/provisionalReceipts",
    currentSpace="sourceUnderstandingNativeClock16/v1/current"; // never written by v2
inline constexpr const char *linkKey="sourceClock16Receipt";
struct Permit {
    QString project,owner,asset,job;
    qint64 revision=-1;
    QJsonObject row,basis; // exact private manual owner proof
    SourceClock16::Current current; // native owner thread, no model input
};
inline QJsonObject binding(const Permit&p){
    return {{"version",2},{"project",p.project},{"owner",p.owner},{"asset",p.asset},{"job",p.job},{"revision",p.revision},
            {"rowHash",C::hash(p.row)},{"sourceSha256",p.row.value("contentId")},
            {"basisHash",C::hash(p.basis)},{"routeHash",C::hash(p.basis.value("route").toObject())},
            {"runtimeManifestSha256",p.basis.value("sourceClock16RuntimeFingerprint")}};
}
inline QJsonObject validJob(Store&db,const Permit&p,bool publishing){
    if(!SourceClock16::live(p.current)||!C::id(p.project)||!C::id(p.owner)||!C::id(p.asset)||!C::id(p.job)||
       !C::fingerprint(p.row.value("contentId").toString())||!C::fingerprint(p.basis.value("sourceClock16RuntimeFingerprint").toString())||
       p.row.value("kind")!="video"||p.basis.value("version")!=1||p.basis.value("assetId")!=p.asset||p.basis.value("projectId")!=p.project||
       p.basis.value("owner")!=p.owner||p.basis.value("assetHash")!=C::hash(p.row)||p.basis.value("revision")!=p.revision||
       p.basis.value("route").toObject().isEmpty()||SourceClock16::configured()!=p.basis.value("sourceClock16RuntimeFingerprint").toString())return {};
    const auto path=p.row.value("path").toString(),stamp=p.basis.value("stamp").toString();
    const QFileInfo file(path);
    if(stamp.isEmpty()||!file.isAbsolute()||!file.isFile()||file.isSymLink()||
       file.size()!=p.row.value("size").toInteger(-1)||SourceAudioCache::strongFileStamp(path)!=stamp)return {};
    const auto owner=C::ownerRow(db,p.project,p.owner),doc=C::actualDocument(db,p.project,p.revision);
    if(owner.isEmpty()||doc.isEmpty()||owner.value("analysisOnly")!=true||owner.value("manualSourceUnderstanding")!=p.basis||
       C::assetRow(doc,p.asset)!=p.row||(publishing?owner.value("status")!="running":owner.value("status")!="done"))return {};
    // A chat message marked done never suffices. Exactly one durable native
    // manual job/head must be present and match this owner and selected asset.
    const auto heads=db.jobsForMessages({p.owner});
    const auto job=db.get("jobs",p.job),head=db.get("jobHeads",p.job);
    const QString status=publishing?QString("running"):QString("completed");
    const QJsonObject request{{"assetId",p.asset},{"refresh",true}};
    if(heads.size()!=1||heads.first().toObject()!=head||head.value("id")!=p.job||
       head.value("messageId")!=p.owner||head.value("projectId")!=p.project||head.value("scope")!=p.project||
       head.value("status")!=status||head.value("stage")!="analyze"||head.contains(linkKey)||
       job.value("id")!=p.job||job.value("messageId")!=p.owner||job.value("scope")!=p.project||
       job.value("projectId")!=p.project||job.value("status")!=status||job.value("stage")!="analyze"||
       job.value("analysisAssetId")!=p.asset||job.value("analysisOnly")!=true||job.value("adviceOnly")!=true||
       job.value("manualSourceUnderstanding")!=p.basis||job.value("analysisRequest")!=request||owner.value("analysisRequest")!=request||
       job.contains("sourceUnderstandingQueue")||job.value("manager").toBool()||job.value("batch").toBool()||
       job.value("wantsExport").toBool()||job.value("requiresTimelineEdit").toBool()||!job.value("commands").toArray().isEmpty()||
       !job.value("sourcePaths").toArray().isEmpty()||!job.value("attachments").toArray().isEmpty()||
       owner.value("connectionId")!=job.value("connectionId")||owner.value("requestedModel")!=job.value("requestedModel")||
       owner.value("text")!=job.value("prompt")||!ProjectRoute::jobValid(db,job)||
       SourceUnderstandingPlanProof::recognitionRoute(db.get("connections",job.value("connectionId").toString()),
           job.value("requestedModel").toString())!=p.basis.value("route").toObject()||
       !SourceClock16::live(p.current))return {};
    return job;
}
inline bool completionValid(Store&db,const Permit&p,const QJsonObject&complete,const QJsonObject&ev){
    const auto rawRef=complete.value("rawRef").toString(),chunk=complete.value("chunk").toString();
    const auto digest=p.row.value("contentId").toString();
    const auto profile=complete.value("profile").toObject();
    const auto ms=SourceClock16::exact(p.row.value("durationMs"),65000);
    if(!ms||*ms<=0||ev.value("durationSamplesReported")!=*ms*16||
       complete.value("version")!=1||complete.value("assetId")!=p.asset||complete.value("digest")!=digest||
       complete.value("pointQueryVerified")!=true||complete.value("coverage")!="sampled_points_only"||
       complete.value("ranges")!=QJsonArray{QJsonObject{{"startMs",0},{"endMs",*ms}}}||
       !SourceUnderstanding::profileValid(profile)||profile.value("audioStream")!=ev.value("streamIndex")||
       profile.value("audioTimebaseNumerator")!=1||profile.value("audioTimebaseDenominator")!=1000||profile.value("audioStartOffsetMs")!=0||
       !rawRef.startsWith(digest+"/")||!C::fingerprint(chunk))return false;
    // Existing actual native visual/speech observation was separately
    // committed before this provisional receipt. Bind exactly that immutable
    // source and result; do not merge its ASR with this native PCM claim.
    const auto raw=db.get(SourceAnalysis::dataSpace,rawRef),savedChunk=db.get(SourceUnderstanding::chunkSpace,chunk);
    return !raw.isEmpty()&&!savedChunk.isEmpty()&&rawRef==digest+"/"+C::hash(raw)&&C::hash(savedChunk)==chunk&&
        savedChunk.value("digest")==digest&&savedChunk.value("rawRef")==rawRef&&savedChunk.value("profile")==profile&&
        savedChunk.value("startMs")==0&&savedChunk.value("endMs")==*ms&&savedChunk.value("audioStatus")==complete.value("audioStatus");
}
inline QString stageInside(Store&db,const Permit&p,const SourceClock16::Result&prepared,const QJsonObject&completion){
    const auto job=validJob(db,p,true);
    if(!db.writeTransactionActive()||job.isEmpty()||job.contains(linkKey)||!prepared.current(p.current))return {};
    const auto ev=prepared.evidence();
    if(ev.value("sourceSha256")!=p.row.value("contentId")||
       ev.value("runtimeManifestSha256")!=p.basis.value("sourceClock16RuntimeFingerprint")||
       ev.value("kind")!="native_matroska_pcm16_clock"||ev.value("coverageBasis")!="observed_pcm_intervals_only"||
       !completionValid(db,p,completion,ev))return {};
    const auto b=binding(p);const QJsonObject record{{"binding",b},{"completionHash",C::hash(completion)},
        {"evidence",ev},{"state","provisional_until_exact_native_completion"}};
    const auto id=C::hash(record);const auto old=db.get(receiptSpace,id);
    if(!old.isEmpty()&&old!=record)return {};
    if(old.isEmpty())db.put(receiptSpace,id,record);
    if(validJob(db,p,true)!=job||!prepared.current(p.current)||!completionValid(db,p,completion,ev))
        throw StoreError("native source-clock owner changed");
    // No current pointer/job link here. An interrupted, failed or cancelled
    // owner leaves this immutable private provisional record inaccessible.
    return id;
}
inline QJsonObject readCurrent(Store&db,const Permit&p){
    const auto job=validJob(db,p,false);if(job.isEmpty())return {};
    const auto receipt=job.value(linkKey).toString();const auto completion=job.value("sourceUnderstanding").toObject();
    if(!C::fingerprint(receipt)||completion.isEmpty())return {};
    const auto path=p.row.value("path").toString(),stamp=SourceAudioCache::strongFileStamp(path);
    const auto live=[&]{return SourceClock16::live(p.current)&&!stamp.isEmpty()&&
        SourceAudioCache::strongFileStamp(path)==stamp;};
    if(!live()||QFileInfo(path).isSymLink()||SourceAudioCache::fileDigest(path,[&]{return !live();})!=p.row.value("contentId").toString())return {};
    const auto runtime=SourceClock16::load(p.basis.value("sourceClock16RuntimeFingerprint").toString(),live);
    if(!runtime)return {};
    const auto record=db.get(receiptSpace,receipt);
    if(record.size()!=4||record.value("state")!="provisional_until_exact_native_completion"||C::hash(record)!=receipt||
       record.value("binding")!=binding(p)||record.value("completionHash")!=C::hash(completion))return {};
    const auto ev=record.value("evidence").toObject();
    if(ev.value("sourceSha256")!=p.row.value("contentId")||
       ev.value("runtimeManifestSha256")!=p.basis.value("sourceClock16RuntimeFingerprint").toString()||
       ev.value("ffmpegSha256")!=runtime->hashes.value(runtime->ffmpeg)||
       ev.value("ffprobeSha256")!=runtime->hashes.value(runtime->probe)||
       ev.value("kind")!="native_matroska_pcm16_clock"||ev.value("speechTiming")!="not_observed"||
       !completionValid(db,p,completion,ev)||validJob(db,p,false)!=job||db.get(receiptSpace,receipt)!=record||!runtime->current(live))return {};
    return record;
}
} // namespace SourceClock16Store
