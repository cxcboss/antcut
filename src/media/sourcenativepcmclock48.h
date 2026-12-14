#pragma once

#include "sourceaudiocache.h"
#include <QtEndian>
#include <QJsonArray>
#include <QElapsedTimer>
#include <QProcess>
#include <QProcessEnvironment>
#include <QTemporaryDir>
#include <utility>
#include <optional>

// Private, finite source-clock producer. This only admits canonical physical
// RIFF PCM16 mono 48 kHz logical sample frames. No timestamp repairing filter,
// decoding fallback, nominal editor duration, or silent padding is involved.
// It does not claim an OS-level proof that the original storage is dense.
namespace SourceNativePcmClock48 {
inline constexpr qint64 rate=48000, samplesPerMs=48, maxMs=600000;
inline constexpr qint64 maxFile=2*rate*600+1024*1024;
using Current=std::function<bool()>;
inline bool active(const Current &f){try{return f&&f();}catch(...){return false;}}

// The derived bytes are distinct from source PCM; the grid mapping describes
// sample counts only, not measured filter phase or exact waveform alignment.
struct Derived {
    QByteArray asrPcm;
    QJsonObject evidence;
};

class Observed {
    QString path_,digest_,stamp_;
    qint64 offset_=0,frames_=0;
    QByteArray pcm_;
    Observed(QString path,QString digest,QString stamp,qint64 offset,QByteArray pcm):
        path_(std::move(path)),digest_(std::move(digest)),stamp_(std::move(stamp)),
        offset_(offset),frames_(pcm.size()/2),pcm_(std::move(pcm)){}
    friend std::optional<Observed> observe(const QString &,const QString &,const Current &);
public:
    qint64 frames()const{return frames_;}
    qint64 durationMs()const{return frames_/samplesPerMs;}
    qint64 dataOffset()const{return offset_;}
    qint64 dataBytes()const{return pcm_.size();}
    QString dataSha256()const{return QString::fromLatin1(QCryptographicHash::hash(pcm_,QCryptographicHash::Sha256).toHex());}
    QString sourceSha256()const{return digest_;}
    // Metadata is corroboration only. Missing WAV demux origin is preserved;
    // source-relative zero derives from the first complete physical RIFF frame.
    // The caller must supply SourceProfileProbe::inspect + explicit selection.
    QJsonObject corroborate(const QJsonObject &report,qint64 editorNominalMs)const{
        const auto knownEquals=[](const QJsonValue &v,qint64 n){
            return v.isNull()||(v.isDouble()&&v.toDouble()==double(n));
        };
        if(report.value("version")!=1||report.value("status")!="metadata_observed"||
           report.value("hostFreshnessObserved")!=true||report.value("sourceSha256")!=digest_||
           !SourceAudioCache::digestValid(report.value("probeFingerprint").toString())||
           report.value("formatName")!="wav"||editorNominalMs<=0||editorNominalMs>durationMs()||
           !knownEquals(report.value("formatOriginMicros"),0)||
           !knownEquals(report.value("formatDurationMicros"),durationMs()*1000)||
           !report.value("streams").isArray()||report.value("streams").toArray().size()!=1||
           report.value("video").toObject().value("status")!="confirmed_absent")return {};
        const auto stream=report.value("streams").toArray().first().toObject();
        const auto audio=report.value("audio").toObject(),tb=stream.value("timeBase").toObject();
        if(audio.value("status")!="confirmed_selection_metadata"||audio.value("selectionKind")!="absolute_index"||
           audio.value("stream")!=stream||stream.value("index")!=0||stream.value("demuxTypeOrdinal")!=0||
           stream.value("type")!="audio"||stream.value("codec")!="pcm_s16le"||
           stream.value("sampleRate")!=rate||stream.value("channels")!=1||
           tb.value("numerator")!=1||tb.value("denominator")!=rate||
           !knownEquals(stream.value("startPts"),0)||!knownEquals(stream.value("startTimeReportedMicros"),0)||
           !knownEquals(stream.value("startPtsMicrosFloor"),0)||!knownEquals(stream.value("startOffsetMs"),0)||
           !knownEquals(stream.value("durationPts"),frames_)||
           !knownEquals(stream.value("durationReportedMicros"),durationMs()*1000)||
           !knownEquals(stream.value("durationPtsMicrosFloor"),durationMs()*1000)||
           stream.value("offsetProvenance")=="timestamp_conflict"||stream.value("durationStatus")=="timestamp_conflict")return {};
        return {{"version",1},{"kind","canonical_riff_pcm48_v1"},{"digest",digest_},
                {"originProvenance","riff_pcm_data_first_complete_frame"},{"nativeFrameCount",frames_},
                {"sourceDurationMs",durationMs()},{"editorNominalMs",editorNominalMs},
                {"nativeSampleRate",rate},{"nativeChannels",1},{"sampleBits",16},{"blockAlign",2},
                {"dataOffset",offset_},{"dataBytes",dataBytes()},{"dataSha256",dataSha256()},
                {"streamIndex",0},{"probeFingerprint",report.value("probeFingerprint")},
                {"rawReportFingerprint",SourceAudioCache::hash(report)},{"storageExtent","unknown"}};
    }
    bool fresh(const Current &current)const{
        return active(current)&&SourceAudioCache::strongFileStamp(path_)==stamp_&&
            SourceAudioCache::fileDigest(path_,[&]{return !active(current);})==digest_&&
            active(current)&&SourceAudioCache::strongFileStamp(path_)==stamp_;
    }

    // One whole-source conversion before any windowing. No source seek,
    // per-window filter reset, timestamp normalization, async, or padding flag.
    // Caller pins a local FFmpeg executable independently, supplies the explicit
    // selected-stream probe report, and owns cancellation/freshness.
    std::optional<Derived> derive(const QString &ffmpeg,const QString &expectedFfmpegSha,
        const QJsonObject &report,qint64 editorNominalMs,const Current &current)const{
        const auto sourceProof=corroborate(report,editorNominalMs);
        const QFileInfo tool(ffmpeg);
        const auto toolStamp=SourceAudioCache::strongFileStamp(ffmpeg);
        const auto toolFresh=[&]{
            return active(current)&&!toolStamp.isEmpty()&&
                SourceAudioCache::strongFileStamp(ffmpeg)==toolStamp&&
                SourceAudioCache::fileDigest(ffmpeg,[&]{return !active(current);})==expectedFfmpegSha&&
                SourceAudioCache::strongFileStamp(ffmpeg)==toolStamp&&active(current);
        };
        if(sourceProof.isEmpty()||!tool.isAbsolute()||!tool.isFile()||!tool.isExecutable()||
           tool.isSymLink()||!SourceAudioCache::digestValid(expectedFfmpegSha)||
           !fresh(current)||!toolFresh())return {};
        QTemporaryDir scratch;
        if(!scratch.isValid())return {};
        const auto input=scratch.filePath("native.pcm"),output=scratch.filePath("derived.pcm");
        QFile file(input);
        if(!file.open(QIODevice::WriteOnly|QIODevice::NewOnly))return {};
        for(qsizetype at=0;at<pcm_.size();){
            if(!active(current))return {};
            const auto n=qMin<qsizetype>(128*1024,pcm_.size()-at);
            if(file.write(pcm_.constData()+at,n)!=n)return {};
            at+=n;
        }
        if(!file.flush())return {};
        file.close();
        const auto inputStamp=SourceAudioCache::strongFileStamp(input);
        const auto inputFresh=[&]{
            return active(current)&&!inputStamp.isEmpty()&&
                SourceAudioCache::strongFileStamp(input)==inputStamp&&
                SourceAudioCache::fileDigest(input,[&]{return !active(current);})==dataSha256()&&
                SourceAudioCache::strongFileStamp(input)==inputStamp&&active(current);
        };
        if(!inputFresh())return {};
        const QString filter="aresample=16000:resampler=swr:filter_size=32:phase_shift=10:linear_interp=1:exact_rational=1:cutoff=0.97:dither_method=0";
        const QStringList args{"-nostdin","-v","error","-protocol_whitelist","file,pipe",
            "-f","s16le","-ar","48000","-ac","1","-i",input,
            "-map","0:a:0","-af",filter,"-ac","1","-ar","16000","-c:a","pcm_s16le",
            "-f","s16le","-n",output};
        QProcess child;
        child.setWorkingDirectory(scratch.path());
        auto environment=QProcessEnvironment::systemEnvironment();
        for(const auto &name:environment.keys()){
            const auto upper=name.toUpper();
            if(upper.startsWith("DYLD_")||upper.startsWith("LD_")||upper=="FFREPORT")
                environment.remove(name);
        }
        child.setProcessEnvironment(environment);
        child.setStandardOutputFile(QProcess::nullDevice());
        child.setStandardErrorFile(QProcess::nullDevice());
        const auto expectedBytes=frames_/3*2;
        QElapsedTimer timer;timer.start();
        child.start(ffmpeg,args,QIODevice::ReadOnly);
        while(child.state()!=QProcess::NotRunning&&timer.elapsed()<120000&&active(current)&&
              QFileInfo(output).size()<=expectedBytes)
            child.waitForFinished(50);
        if(child.state()!=QProcess::NotRunning){
            child.kill();child.waitForFinished(2000);return {};
        }
        if(child.error()==QProcess::FailedToStart||child.exitStatus()!=QProcess::NormalExit||
           child.exitCode()!=0||!inputFresh()||!toolFresh()||!fresh(current))return {};
        QFile decoded(output);
        if(!decoded.open(QIODevice::ReadOnly)||decoded.size()!=expectedBytes)return {};
        const auto outStamp=SourceAudioCache::strongFileStamp(output);
        if(outStamp.isEmpty())return {};
        const auto derived=decoded.read(expectedBytes);
        if(derived.size()!=expectedBytes||!decoded.atEnd()||decoded.error()!=QFileDevice::NoError||
           SourceAudioCache::strongFileStamp(output)!=outStamp||!fresh(current)||!toolFresh())return {};
        // The binary SHA and explicit algorithm options are the local identity,
        // not a claim of portability across dynamic libraries or builds.
        QJsonObject evidence{{"version",1},{"kind","whole_source_swr48_to16_v1"},
            {"sourceClock",sourceProof},{"ffmpegSha256",expectedFfmpegSha},
            {"filter",filter},{"inputFormat","s16le"},{"outputFormat","s16le"},
            {"nativeFrameCount",frames_},{"nativePcmSha256",dataSha256()},
            {"derivedSampleRate",16000},{"derivedChannels",1},{"derivedSampleBits",16},
            {"derivedFrameCount",frames_/3},{"derivedPcmSha256",SourceAudioCache::hash(derived)},
            {"nativeFramesPerDerivedFrameNumerator",3},{"nativeFramesPerDerivedFrameDenominator",1},
            {"phaseStatus","unverified"},{"dynamicDependencyIdentity","unverified"}};
        if(!active(current)||SourceAudioCache::strongFileStamp(path_)!=stamp_||
           SourceAudioCache::strongFileStamp(ffmpeg)!=toolStamp)return {};
        return Derived{derived,evidence};
    }

    // The snapshot bytes are never returned for inactive/changed owners.
    QByteArray window(qint64 fromMs,qint64 toMs,const Current &current)const{
        if(fromMs<0||toMs<=fromMs||toMs>durationMs()||!active(current)||
           !fresh(current))return {};
        return pcm_.mid(fromMs*samplesPerMs*2,(toMs-fromMs)*samplesPerMs*2);
    }
};

inline std::optional<Observed> observe(const QString &path,const QString &expectedSha,const Current &current){
    if(!active(current)||!SourceAudioCache::digestValid(expectedSha))return {};
    const QFileInfo info(path);
    const QString stamp=SourceAudioCache::strongFileStamp(path);
    QFile file(path);
    if(!info.isAbsolute()||!info.isFile()||info.isSymLink()||stamp.isEmpty()||
       info.size()<44||info.size()>maxFile||!file.open(QIODevice::ReadOnly))return {};
    // Bound full logical bytes (P0 <= 10 minutes PCM plus 1 MiB metadata),
    // hash actual read snapshot. Compare to independently granted full SHA.
    QByteArray all;all.reserve(info.size());
    QCryptographicHash sha(QCryptographicHash::Sha256);
    while(!file.atEnd()){
        if(!active(current))return {};
        const auto block=file.read(128*1024);
        if(block.isEmpty()||all.size()+block.size()>maxFile)return {};
        sha.addData(block);all+=block;
    }
    if(file.error()!=QFileDevice::NoError||all.size()!=info.size()||
       QString::fromLatin1(sha.result().toHex())!=expectedSha||!active(current)||
       SourceAudioCache::strongFileStamp(path)!=stamp)return {};
    auto id=[&](qint64 at,const char *s){return all.mid(at,4)==QByteArray(s,4);};
    auto u16=[&](qint64 at){return qFromLittleEndian<quint16>(all.constData()+at);};
    auto u32=[&](qint64 at){return qFromLittleEndian<quint32>(all.constData()+at);};
    if(!id(0,"RIFF")||!id(8,"WAVE")||qint64(u32(4))+8!=all.size())return {};
    bool fmt=false;
    qint64 offset=-1,bytes=0,at=12;
    int chunks=0;
    while(at<all.size()){
        if(++chunks>128||all.size()-at<8||!active(current))return {};
        const qint64 length=u32(at+4),body=at+8;
        if(length>all.size()-body||length+(length&1)>all.size()-body)return {};
        if((length&1)&&all.at(body+length)!=0)return {};
        if(id(at,"fmt ")){
            if(fmt||offset>=0||length!=16||u16(body)!=1||u16(body+2)!=1||
               u32(body+4)!=rate||u32(body+8)!=rate*2||u16(body+12)!=2||u16(body+14)!=16)return {};
            fmt=true;
        } else if(id(at,"data")){
            if(!fmt||offset>=0||length<=0||length%(samplesPerMs*2)||length>2*rate*600)return {};
            offset=body;bytes=length;
        } else if(!id(at,"JUNK"))return {}; // All other chunks unsupported first slice.
        at=body+length+(length&1);
    }
    if(at!=all.size()||!fmt||offset<0||!active(current)||
       SourceAudioCache::strongFileStamp(path)!=stamp)return {};
    return Observed(path,expectedSha,stamp,offset,all.mid(offset,bytes));
}
} // namespace SourceNativePcmClock48
