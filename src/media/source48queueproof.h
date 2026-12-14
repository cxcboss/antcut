#pragma once
#include "audiotiming.h"
#include "sourcenativepcmclock48.h"
#include <QJsonDocument>
#include <QJsonParseError>
#include <QMap>
#include <optional>
#include <cmath>

// Host-only finite opt-in. The operator independently inventories and
// pre-pins the local runtime manifest. No dependency discovery from model,
// files adjacent to an arbitrary selected binary, or self-authorization.
// Byte inventory verification is *not* proof of complete dynamic loading.
namespace Source48QueueProof {
inline constexpr const char *space="sourceUnderstandingCanonicalAudio/v2/wav48Receipts";
inline QString configuredFingerprint(){
    if(qEnvironmentVariableIntValue("ANTCUT_SOURCE_UNDERSTANDING_WAV48_ENABLE")!=1)return {};
    const auto digest=qEnvironmentVariable("ANTCUT_SOURCE_WAV48_RUNTIME_MANIFEST_SHA256");
    return SourceAudioCache::digestValid(digest)?digest:QString{};
}
struct Pins {
    QString manifest,manifestSha,ffmpeg,ffmpegSha,probe,probeSha,inventory;
    QMap<QString,QString> dependencies,stamps,digests;
    bool stampsCurrent(const std::function<bool()>&active)const{
        if(!active||!active()||configuredFingerprint()!=manifestSha||
           qEnvironmentVariable("ANTCUT_SOURCE_WAV48_RUNTIME_MANIFEST")!=manifest||
           QFileInfo(AudioTiming::executable("ffmpeg")).canonicalFilePath()!=ffmpeg||
           QFileInfo(AudioTiming::executable("ffprobe")).canonicalFilePath()!=probe)return false;
        for(auto it=stamps.constBegin();it!=stamps.constEnd();++it)
            if(SourceAudioCache::strongFileStamp(it.key())!=it.value())return false;
        return active();
    }
    bool verified(const std::function<bool()>&active)const{
        if(!stampsCurrent(active))return false;
        for(auto it=digests.constBegin();it!=digests.constEnd();++it)
            if(!active()||SourceAudioCache::fileDigest(it.key(),[&]{return !active();})!=it.value())return false;
        return stampsCurrent(active);
    }
};
inline std::optional<Pins> load(const QString&expected,const std::function<bool()>&active){
    Pins p;p.manifest=qEnvironmentVariable("ANTCUT_SOURCE_WAV48_RUNTIME_MANIFEST");
    p.manifestSha=expected;
    const QFileInfo mf(p.manifest);
    if(!active||!active()||expected.isEmpty()||configuredFingerprint()!=expected||
        !mf.isAbsolute()||!mf.isFile()||mf.isSymLink()||mf.canonicalFilePath()!=p.manifest||
        mf.size()<=0||mf.size()>256*1024)return {};
    const auto stamp=SourceAudioCache::strongFileStamp(p.manifest);
    QFile f(p.manifest);
    if(stamp.isEmpty()||!f.open(QIODevice::ReadOnly))return {};
    const auto bytes=f.read(256*1024+1);
    if(!f.atEnd()||bytes.size()!=mf.size()||f.error()!=QFileDevice::NoError||
        SourceAudioCache::hash(bytes)!=expected||SourceAudioCache::strongFileStamp(p.manifest)!=stamp)return {};
    QJsonParseError error;const auto parsed=QJsonDocument::fromJson(bytes,&error);const auto m=parsed.object();
    // Canonical JSON bytes only: duplicate keys cannot hide in a parsed map.
    if(error.error!=QJsonParseError::NoError||!parsed.isObject()||parsed.toJson(QJsonDocument::Compact)!=bytes||
       m.size()!=7||m["version"]!=1||m["policy"]!="explicit_non_system_loader_inventory_v1"||
       !m["dependencies"].isObject()||m["dependencies"].toObject().isEmpty()||
       m["dependencies"].toObject().size()>256)return {};
    p.ffmpeg=m["ffmpeg"].toString();p.ffmpegSha=m["ffmpegSha256"].toString();
    p.probe=m["ffprobe"].toString();p.probeSha=m["ffprobeSha256"].toString();
    const auto deps=m["dependencies"].toObject();
    p.inventory=SourceAudioCache::hash(deps);
    p.digests[p.manifest]=expected;
    if(p.ffmpeg==p.probe||p.digests.contains(p.ffmpeg)||p.digests.contains(p.probe))return {};
    p.digests[p.ffmpeg]=p.ffmpegSha;p.digests[p.probe]=p.probeSha;
    for(auto it=deps.constBegin();it!=deps.constEnd();++it){
        if(p.digests.contains(it.key()))return {};
        p.dependencies[it.key()]=it.value().toString();p.digests[it.key()]=it.value().toString();
    }
    for(auto it=p.digests.constBegin();it!=p.digests.constEnd();++it){
        const QFileInfo info(it.key());const auto strong=SourceAudioCache::strongFileStamp(it.key());
        if(!info.isAbsolute()||!info.isFile()||info.isSymLink()||info.canonicalFilePath()!=it.key()||
            !SourceAudioCache::digestValid(it.value())||strong.isEmpty())return {};
        p.stamps[it.key()]=strong;
    }
    if(!QFileInfo(p.ffmpeg).isExecutable()||!QFileInfo(p.probe).isExecutable()||!p.verified(active))return {};
    return p;
}
inline QJsonObject profile(const QJsonObject&clock,const QString&manifestSha,const QJsonObject&runtime){
    return {{"version",1},{"kind","wav48_native_derived_recognition_v1"},{"clock",clock},
        {"runtimeManifestSha256",manifestSha},{"localRuntimeIdentity",runtime}};
}
inline bool resultValid(const QJsonObject&output,const QJsonObject&clock,const QString&manifestSha,
                        const QJsonObject&runtime,const QJsonArray&expectedNativeWindows,const QString&profileFingerprint){
    const auto receipt=output.value("localReceipt48").toObject(),conversion=receipt.value("conversion").toObject(),
        ev=output.value("evidence").toObject();const auto windows=output.value("windows48").toArray();
    const auto ms=clock.value("sourceDurationMs").toInteger(-1);
    if(ms<=0||ms>SourceNativePcmClock48::maxMs)return false;
    const QJsonArray ranges{QJsonObject{{"startMs",0},{"endMs",ms}}};
    if(output.value("version")!=2||output.value("kind")!="native_wav48_analysis_pilot_v2"||
       output.value("status")!="observed"||output.value("queueQualified")!=false||
       output.value("nativeClock48")!=clock||output.contains("clock")||output.contains("windows")||
       clock.value("nativeSampleRate")!=48000||clock.value("nativeFrameCount")!=ms*48||
       windows.isEmpty()||windows.size()!=expectedNativeWindows.size()||
       SourceAudioCache::hash(profile(clock,manifestSha,runtime))!=profileFingerprint||
       receipt.value("version")!=2||receipt.value("kind")!="wav48_derived_audio_local_observation_v2"||
       receipt.value("queueQualified")!=false||receipt.value("nativeClock48")!=clock||receipt.value("windows48")!=windows||
       receipt.value("requestedRanges")!=ranges||receipt.value("coverageBasis")!="decoded_pcm_interval_only"||
       receipt.value("metricsClock")!="derived_asr_pcm16k"||receipt.value("speechTiming")!="asr_estimate_on_derived_logical_grid"||
       receipt.value("dependencyStatus")!="caller_inventory_bytes_verified_loader_completeness_unverified"||
       receipt.value("localRuntimeIdentity")!=runtime||receipt.value("evidenceSha256")!=SourceAudioCache::hash(ev)||
       conversion.value("sourceClock")!=clock||conversion.value("nativeFrameCount")!=ms*48||
       conversion.value("nativePcmSha256")!=clock.value("dataSha256")||
       conversion.value("derivedFrameCount")!=ms*16||conversion.value("derivedSampleRate")!=16000||
       conversion.value("nativeFramesPerDerivedFrameNumerator")!=3||conversion.value("nativeFramesPerDerivedFrameDenominator")!=1||
       conversion.value("phaseStatus")!="unverified"||conversion.value("dynamicDependencyIdentity")!="unverified"||
       !SourceAudioCache::digestValid(conversion.value("derivedPcmSha256").toString()))return false;
    if(ev.value("factEvidenceVersion")!=runtime.value("factVersion")||
        !QStringList{"transcribed","no_clear_words","silence","unavailable"}.contains(ev.value("status").toString()))return false;
    for(auto key:{"speech","levels","speakers","reviewCandidates","unverifiedAudioRanges","voiceReferences"}){
        if(!ev.value(key).isArray())return false;
        for(auto v:ev.value(key).toArray()){
            const auto o=v.toObject();
            const auto a=o.value("startMs").toInteger(-1),b=o.value("endMs").toInteger(-1);
            if(!v.isObject()||a<0||b<=a||b>ms||o.value("startMs")!=a||o.value("endMs")!=b)return false;
        }
    }
    const auto levels=ev.value("levels").toArray();
    qint64 levelAt=0;
    for(auto v:levels){
        const auto l=v.toObject();const auto end=qMin(ms,levelAt+1000);
        if(levelAt>=ms||l.value("startMs")!=levelAt||l.value("endMs")!=end||
            !l.value("rmsDbfs").isDouble()||!l.value("peakDbfs").isDouble()||
            !std::isfinite(l.value("rmsDbfs").toDouble())||!std::isfinite(l.value("peakDbfs").toDouble()))return false;
        levelAt=end;
    }
    if(levelAt!=ms||(ev.value("status")=="transcribed"&&ev.value("speech").toArray().isEmpty())||
        (ev.value("status")=="silence"&&!ev.value("speech").toArray().isEmpty()))return false;
    qint64 at=0;
    for(qsizetype i=0;i<windows.size();++i){
        const auto w=windows.at(i).toObject(),native=expectedNativeWindows.at(i).toObject();const auto end=qMin(ms,at+60000);
        if(w.size()!=10||w["startMs"]!=at||w["endMs"]!=end||end<=at||w["nativeFirstFrame"]!=at*48||
           w["nativeFrameCount"]!=(end-at)*48||w["nativeByteCount"]!=(end-at)*96||
           w["nativePcmSha256"]!=native["sha"]||native["startMs"]!=at||native["endMs"]!=end||
           w["asrFirstSample"]!=at*16||w["asrSampleCount"]!=(end-at)*16||w["asrByteCount"]!=(end-at)*32||
           !SourceAudioCache::digestValid(w["asrPcmSha256"].toString()))return false;
        at=end;
    }
    return at==ms&&(windows.size()!=1||windows.first().toObject()["asrPcmSha256"]==conversion["derivedPcmSha256"]);
}
} // namespace Source48QueueProof
