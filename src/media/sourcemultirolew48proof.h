#pragma once
#include "source48queueproof.h"
#include "../core/sourceunderstandingcatalog.h"

// Private opt-in v2 audio consumer. A stored producer receipt establishes
// the immutable record shape only. Actual held native source bytes and the
// actual pinned producing runtime must be checked by a cancellable worker
// before the mixed planner may read the derived ASR evidence; cheap runtime
// stamps remain live before publication. No model sees native IDs, hashes,
// physical paths, runtime inventory or conversion internals.
namespace SourceMixedAudio48Proof {
namespace C=SourceUnderstandingCatalog;
inline bool enabled(){return qEnvironmentVariableIntValue("ANTCUT_SOURCE_UNDERSTANDING_WAV48_MULTIROLE_ENABLE")==1&&
    !Source48QueueProof::configuredFingerprint().isEmpty();}
inline bool recorded(const QJsonObject&producer,const QJsonObject&ledger,const QJsonObject&plan,
                     const QJsonObject&consent,const QJsonObject&asset){
    const auto binding=ledger.value("binding").toObject(),profile=producer.value("profile").toObject();
    const auto canonical=producer.value("canonical48").toObject(),clock=canonical.value("nativeClock48").toObject();
    const auto receipt=canonical.value("localReceipt48").toObject(),runtime=profile.value("localRuntimeIdentity").toObject();
    const auto duration=plan.value("sourceMs").toInteger(-1),nominal=asset.value("durationMs").toInteger(-1);
    const auto manifest=consent.value("audio48RuntimeFingerprint").toString(),digest=asset.value("contentId").toString();
    if(!enabled()||!C::consentValid(consent)||!C::localApproved(consent,"audio_wav48")||
       manifest!=Source48QueueProof::configuredFingerprint()||!C::fingerprint(digest)||
       asset.value("kind")!="audio"||!Edit::isImportedAsset(asset)||
       !C::num(plan.value("sourceMs"),1,SourceNativePcmClock48::maxMs)||duration<=0||nominal<=0||nominal>duration||
       !C::num(asset.value("size"),44,SourceNativePcmClock48::maxFile)||
       !C::exactKeys(producer,{"version","binding","profile","canonical48"})||producer.value("version")!=1||
       producer.value("binding")!=binding||binding.value("plan")!=plan||plan.value("kind")!="audio_wav48"||
       ledger.value("modality")!="audio_wav48"||ledger.value("status")!="partial"||
       plan.value("digest")!=digest||plan.value("sourceBytes")!=asset.value("size")||plan.value("cueLimit")!=0||
       plan.value("configurationFingerprint")!=consent.value("configurationFingerprint")||
       ledger.value("observedMs")!=duration||ledger.value("cues")!=0||ledger.value("authoredClockEndMs")!=0||
       ledger.value("coverageBasis")!="decoded_pcm_interval_only"||runtime.isEmpty()||
       profile!=Source48QueueProof::profile(clock,manifest,runtime)||C::hash(profile)!=plan.value("profileFingerprint")||
       clock.value("version")!=1||clock.value("kind")!="canonical_riff_pcm48_v1"||
       clock.value("digest")!=digest||clock.value("editorNominalMs")!=nominal||clock.value("sourceDurationMs")!=duration||
       clock.value("originProvenance")!="riff_pcm_data_first_complete_frame"||clock.value("nativeSampleRate")!=48000||
       clock.value("nativeFrameCount")!=duration*48||clock.value("nativeChannels")!=1||clock.value("sampleBits")!=16||
       clock.value("blockAlign")!=2||clock.value("dataBytes")!=duration*96||clock.value("streamIndex")!=0||
       !C::num(clock.value("dataOffset"),12,SourceNativePcmClock48::maxFile)||
       clock.value("dataOffset").toInteger()+duration*96>asset.value("size").toInteger()||
       !C::fingerprint(clock.value("dataSha256").toString())||!C::fingerprint(clock.value("probeFingerprint").toString())||
       !C::fingerprint(clock.value("rawReportFingerprint").toString())||clock.value("storageExtent")!="unknown"||
       !C::fingerprint(receipt.value("dependencyInventoryFingerprint").toString())||
       !C::fingerprint(receipt.value("conversion").toObject().value("ffmpegSha256").toString()))return false;
    // Here digests originate from the immutable stored record, so this is
    // deliberately just a shape check. Fresh worker compares independent
    // physical source PCM window hashes against this same result validator.
    const auto windows=canonical.value("windows48").toArray();
    if(windows.isEmpty()||windows.size()>10)return false;
    QJsonArray expectedShape;
    for(auto v:windows){const auto w=v.toObject();if(!C::fingerprint(w.value("nativePcmSha256").toString()))return false;
        expectedShape.append(QJsonObject{{"startMs",w.value("startMs")},{"endMs",w.value("endMs")},{"sha",w.value("nativePcmSha256")}});}
    return Source48QueueProof::resultValid(canonical,clock,manifest,runtime,expectedShape,plan.value("profileFingerprint").toString());
}
struct Witness {
    Source48QueueProof::Pins pins;
    QString runtimeStamp;
    bool current(const std::function<bool()>&active)const{
        return enabled()&&!runtimeStamp.isEmpty()&&pins.stampsCurrent(active)&&
            AudioTiming::canonicalSource48RuntimeStamp(pins.ffmpeg)==runtimeStamp&&active();
    }
};
// Called only on worker after the native held original full SHA. No ASR or
// resampling rerun, no provider/network, no SQLite or GUI access. Keep the
// true native physical clock separate from ASR estimated timing.
inline std::optional<Witness> verify(const QJsonObject&producer,const QJsonObject&ledger,const QJsonObject&plan,
                   const QJsonObject&consent,const QJsonObject&asset,const std::function<bool()>&active){
    if(!active||!active()||!recorded(producer,ledger,plan,consent,asset))return {};
    const auto profile=producer.value("profile").toObject(),clock=profile.value("clock").toObject();
    const auto result=producer.value("canonical48").toObject(),receipt=result.value("localReceipt48").toObject();
    const auto manifest=consent.value("audio48RuntimeFingerprint").toString(),digest=asset.value("contentId").toString();
    const auto cancelled=[&]{return !active();};
    const auto observed=SourceNativePcmClock48::observe(asset.value("path").toString(),digest,active);
    if(!observed||observed->sourceSha256()!=digest||observed->durationMs()!=clock.value("sourceDurationMs").toInteger(-1)||
       observed->frames()!=clock.value("nativeFrameCount").toInteger(-1)||observed->dataOffset()!=clock.value("dataOffset").toInteger(-1)||
       observed->dataBytes()!=clock.value("dataBytes").toInteger(-1)||observed->dataSha256()!=clock.value("dataSha256"))return {};
    auto pins=Source48QueueProof::load(manifest,active);
    if(!pins||receipt.value("dependencyInventoryFingerprint")!=pins->inventory||
       receipt.value("conversion").toObject().value("ffmpegSha256")!=pins->ffmpegSha)return {};
    const auto stamp=AudioTiming::canonicalSource48RuntimeStamp(pins->ffmpeg);
    const auto runtime=AudioTiming::canonicalSource48RuntimeIdentity(pins->ffmpeg,cancelled);
    if(stamp.isEmpty()||runtime!=profile.value("localRuntimeIdentity").toObject()||
       runtime.value("files").toObject().value("decoder")!=pins->ffmpegSha)return {};
    // A native source parse corroborates physical sample and byte counts;
    // fixed, already verified immutable producer metadata remains provenance,
    // no inferred codec time or forged continuous speech coverage.
    QJsonArray windows;for(qint64 at=0;at<observed->durationMs();){
        const auto end=qMin(observed->durationMs(),at+60000);const auto pcm=observed->window(at,end,active);
        if(pcm.size()!=(end-at)*96)return {};
        windows.append(QJsonObject{{"startMs",at},{"endMs",end},{"sha",SourceAudioCache::hash(pcm)}});at=end;
    }
    if(!Source48QueueProof::resultValid(result,clock,manifest,runtime,windows,plan.value("profileFingerprint").toString())||
       !pins->verified(active))return {};
    Witness w{std::move(*pins),stamp};if(!w.current(active)||!active())return {};return w;
}
}
