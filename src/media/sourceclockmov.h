#pragma once
#include "sourceclock16.h"
#include <QSet>

// MOV feasibility proof only. No Store/host/planner/ASR integration and no new runtime
// toggle: independent qualification caller must use existing pinned runtime,
// current callback and explicit selected absolute stream index and native sample rate.
namespace SourceClockMov {
namespace V1=SourceClock16;
namespace Detail=V1::Detail;
using V1::Current;
using V1::Pins;
using V1::live;
using V1::load;
using V1::maxText;
using V1::exact;
struct Profile {
    V1::LedgerSpec ledger;
    QString probeFingerprint;
};
inline std::optional<Profile> profile(const QJsonObject&r,const QString&digest,int authorizedStream,int authorizedRate){
    if((authorizedRate!=16000&&authorizedRate!=48000)||authorizedStream<0||r["version"]!=1||r["status"]!="metadata_observed"||r["hostFreshnessObserved"]!=true||
       r["sourceSha256"]!=digest||!SourceAudioCache::digestValid(digest)||
       !SourceAudioCache::digestValid(r["probeFingerprint"].toString())||r["formatName"]!="mov,mp4,m4a,3gp,3g2,mj2"||
       r["formatOriginMicros"]!=0||!r["streams"].isArray()||r["streams"].toArray().size()!=2)return {};
    const auto us=exact(r["formatDurationMicros"],65000000);
    if(!us||*us==0||(*us*authorizedRate)%1000000)return {};
    QJsonObject audio,video;QSet<int> indices;
    for(auto v:r["streams"].toArray()){
        const auto obj=v.toObject();
        const auto index=exact(obj["index"],1000000);
        if(!v.isObject()||!index||indices.contains(int(*index)))return {};
        indices.insert(int(*index));
        if(obj["type"]=="audio"){
            if(*index==authorizedStream)audio=obj;
        }else if(obj["type"]=="video"&&video.isEmpty())video=obj;
        else return {};
    }
    if(audio.isEmpty()||video.isEmpty())return {};
    const auto selected=r["audio"].toObject(),selectedVideo=r["video"].toObject(),tb=audio["timeBase"].toObject();
    const auto num=exact(tb["numerator"],1000000),den=exact(tb["denominator"],1000000000);
    if(!num||!*num||!den||!*den||audio["startPts"]!=0||audio["startPtsMicrosFloor"]!=0||
       audio["startOffsetMs"]!=0||audio["offsetProvenance"]=="timestamp_conflict"||
       audio["durationStatus"]=="timestamp_conflict"||video["startPts"]!=0||video["attachedPicture"]!=false||
       video["codec"]!="h264"||audio["codec"]!="pcm_s16le"||audio["sampleRate"]!=authorizedRate||audio["channels"]!=1||
       selected["status"]!="confirmed_selection_metadata"||selected["selectionKind"]!="absolute_index"||selected["stream"]!=audio||
       selectedVideo["status"]!="confirmed_selection_metadata"||selectedVideo["selectionKind"]!="absolute_index"||selectedVideo["stream"]!=video)return {};
    // MOV LPCM first qualification requires native sample tick time base.
    if(*num!=1||*den!=authorizedRate)return {};
    const V1::LedgerSpec ledger{authorizedStream,*us*authorizedRate/1000000,authorizedRate,*num,*den,1000000000,true};
    if(!ledger.valid())return {};
    return Profile{ledger,r["probeFingerprint"].toString()};
}
class Result {
    QJsonObject evidence_;
    std::optional<Pins> pins_;
    QString staged_,stamp_;
    Result(QJsonObject e,Pins p,QString staged,QString stamp):evidence_(std::move(e)),pins_(std::move(p)),staged_(std::move(staged)),stamp_(std::move(stamp)){}
    friend Result observe(const QString&,const QString&,const QJsonObject&,int,int,const QString&,const QString&,const QString&,qint64,const Current&);
public:
    Result()=default;
    const QJsonObject &evidence()const{return evidence_;}
    bool current(const Current&active)const{
        return !evidence_.isEmpty()&&pins_&&!stamp_.isEmpty()&&!QFileInfo(staged_).isSymLink()&&
            SourceAudioCache::strongFileStamp(staged_)==stamp_&&pins_->current(active);
    }
    bool verify(const Current&active)const{
        return current(active)&&SourceAudioCache::fileDigest(staged_,[&]{return !current(active);})==evidence_.value("sourceSha256").toString()&&
            pins_->verify(active)&&current(active);
    }
};
inline Result observe(const QString&staged,const QString&digest,const QJsonObject&selectedReport,int authorizedStream,int authorizedRate,
                      const QString&actualProbe,const QString&actualProbeSha,const QString&expectedRuntime,qint64 authorizedMs,const Current&current){
    const auto scope=profile(selectedReport,digest,authorizedStream,authorizedRate);
    if(!scope||authorizedMs<=0||authorizedMs>65000||scope->ledger.durationSamples!=authorizedMs*authorizedRate/1000||!live(current)||!QFileInfo(staged).isAbsolute()||!QFileInfo(staged).isFile()||QFileInfo(staged).isSymLink())return {};
    const auto stamp=SourceAudioCache::strongFileStamp(staged);
    const auto still=[&]{return live(current)&&!stamp.isEmpty()&&SourceAudioCache::strongFileStamp(staged)==stamp;};
    if(!still()||SourceAudioCache::fileDigest(staged,[&]{return !still();})!=digest)return {};
    auto pins=load(expectedRuntime,still);if(!pins||pins->probe!=actualProbe||pins->hashes.value(pins->probe)!=actualProbeSha)return {};
    // Existing SourceProfileProbe observation comes from the current host,
    // not the provider. Bind its binary/version, then independently repeat
    // metadata inspection below in the constrained private process environment.
    const auto probeIdentity=SourceAudioCache::hash(QJsonObject{{"schema",1},{"binarySha256",actualProbeSha},
        {"observedVersion",selectedReport["probeVersion"]}});
    if(probeIdentity!=scope->probeFingerprint||!pins->verify(still))return {};
    QTemporaryDir temp(QDir::temp().filePath("antcut-clockmov-XXXXXX"));
    if(!temp.isValid())return {};
    const auto path="file:"+QFileInfo(staged).absoluteFilePath(),ledger=temp.filePath("packets.framehash");
    const QStringList local{"-hide_banner","-protocol_whitelist","file,pipe","-format_whitelist","mov,mp4,m4a,3gp,3g2,mj2"};
    QElapsedTimer deadline;deadline.start();QByteArray inventoryBytes,inventoryErr,source,probeErr,pcm,filter;
    const auto inventoryArgs=local+QStringList{"-v","error","-probesize","5242880","-analyzeduration","5000000",
        "-show_streams","-show_format","-show_program_version",
        "-show_entries","stream=index,codec_type,codec_name,time_base,start_pts,start_time,duration_ts,duration,avg_frame_rate,r_frame_rate,width,height,sample_rate,channels,sample_fmt:stream_disposition=attached_pic:format=format_name,start_time,duration:program_version=version",
        "-of","json","-i",path};
    if(!Detail::run(pins->probe,inventoryArgs,temp.path(),*pins,still,deadline,512*1024,inventoryBytes,inventoryErr))return {};
    using SM=SourceProfileProbe::SelectionMode;
    const auto vid=selectedReport["video"].toObject()["stream"].toObject()["index"].toInt(-1);
    QJsonParseError inventoryError;const auto rawInventory=QJsonDocument::fromJson(inventoryBytes,&inventoryError);
    if(inventoryError.error!=QJsonParseError::NoError||!rawInventory.isObject()||
       !rawInventory.object().value("streams").isArray()||rawInventory.object().value("streams").toArray().size()!=selectedReport.value("streams").toArray().size())return {};
    bool exactRawAudio=false,exactRawVideo=false;
    for(auto item:rawInventory.object().value("streams").toArray()){
        const auto row=item.toObject();
        if(row.value("index")==scope->ledger.index&&row.value("codec_type")=="audio"&&row.value("sample_fmt")=="s16")exactRawAudio=true;
        if(row.value("index")==vid&&row.value("codec_type")=="video")exactRawVideo=true;
    }
    if(!exactRawAudio||!exactRawVideo)return {};
    const auto independent=SourceProfileProbe::inventory(inventoryBytes,{SM::AbsoluteIndex,vid},{SM::AbsoluteIndex,scope->ledger.index});
    auto expectedInventory=selectedReport;
    for(auto key:{"sourceSha256","hostFreshnessObserved","probeFingerprint"})expectedInventory.remove(key);
    if(independent!=expectedInventory)return {};
    const auto probeArgs=local+QStringList{"-v","error","-select_streams",QString::number(scope->ledger.index),"-show_frames","-show_entries",
        "frame=media_type,stream_index,pts,best_effort_timestamp,nb_samples,sample_fmt,channels,sample_rate","-of","json","-i",path};
    if(!Detail::run(pins->probe,probeArgs,temp.path(),*pins,still,deadline,maxText,source,probeErr)||!V1::sourceRowsFor(source,scope->ledger))return {};
    const auto decodeArgs=local+QStringList{"-loglevel","info","-nostdin","-copyts","-n","-i",path,"-map",QString("0:%1").arg(scope->ledger.index),
        "-af",QString("asettb=1/%1,ashowinfo").arg(authorizedRate),"-c:a","pcm_s16le","-enc_time_base:a",QString("1/%1").arg(authorizedRate),"-threads","1","-f","tee",
        "[f=s16le:onfail=abort]pipe:1|[f=framehash:onfail=abort]packets.framehash"};
    if(!Detail::run(pins->ffmpeg,decodeArgs,temp.path(),*pins,still,deadline,2*scope->ledger.maxSamples(),pcm,filter,ledger))return {};
    QFile hashFile(ledger);
    if(QFileInfo(ledger).isSymLink()||!hashFile.open(QIODevice::ReadOnly)||hashFile.size()>maxText)return {};
    const auto packet=hashFile.read(maxText+1);if(!hashFile.atEnd()||hashFile.error()!=QFileDevice::NoError)return {};
    const auto ev=V1::reconcileFor(scope->ledger,source,filter,packet,pcm);
    // No raw PCM file was created; byte array never leaves the worker.
    if(ev.isEmpty()||!still()||SourceAudioCache::fileDigest(staged,[&]{return !still();})!=digest||!pins->verify(still))return {};
    auto out=ev;
    out["sourceSha256"]=digest;out["containerFamily"]="mov,mp4,m4a,3gp,3g2,mj2";out["sourceOriginMicros"]=0;out["streamSelection"]="explicit_host_absolute_index";
    out["selectedStreamDescriptorSha256"]=SourceAudioCache::hash(selectedReport["audio"].toObject()["stream"].toObject());out["probeFingerprint"]=scope->probeFingerprint;
    out["independentInventorySha256"]=SourceAudioCache::hash(inventoryBytes);
    out["runtimeManifestSha256"]=pins->identity;out["ffmpegSha256"]=pins->hashes.value(pins->ffmpeg);
    out["ffprobeSha256"]=pins->hashes.value(pins->probe);out["runtimeProof"]="declared_pins_bytes_verified_loader_not_attested";
    return Result(out,std::move(*pins),staged,stamp);
}
} // namespace SourceClockMov
