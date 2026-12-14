#include "media/audiotiming.h"
#include "media/sourceaudiocache.h"
#include <QCoreApplication>
#include <QTemporaryDir>
#include <QTextStream>
#include <QJsonDocument>

namespace {
void check(bool pass,const char *label){if(!pass)throw std::runtime_error(label);}
QByteArray le16(quint16 n){return QByteArray(1,char(n))+QByteArray(1,char(n>>8));}
QByteArray le32(quint32 n){return le16(n&65535)+le16(n>>16);}
QByteArray wav(const QByteArray &payload,int channels=1){
    const auto fmt=le16(1)+le16(channels)+le32(48000)+le32(96000*channels)+le16(channels*2)+le16(16);
    return QByteArray("RIFF")+le32(36+payload.size())+"WAVEfmt "+le32(16)+fmt+"data"+le32(payload.size())+payload;
}
void put(const QString &path,const QByteArray &bytes){
    QFile f(path);check(f.open(QIODevice::WriteOnly)&&f.write(bytes)==bytes.size()&&f.flush(),"write private fixture");
}
QJsonObject range(qint64 from,qint64 to){return {{"startMs",from},{"endMs",to}};}
AudioTiming::CanonicalSource48Options options(const QString &path,qint64 nominal){
    AudioTiming::CanonicalSource48Options o;
    o.digest=SourceAudioCache::fileDigest(path);
    o.ffprobe=QFileInfo(qEnvironmentVariable("ANTCUT_AUDIO48_FFPROBE")).canonicalFilePath();
    o.ffprobeSha256=qEnvironmentVariable("ANTCUT_AUDIO48_FFPROBE_SHA");
    o.ffmpeg=QFileInfo(qEnvironmentVariable("ANTCUT_AUDIO48_FFMPEG")).canonicalFilePath();
    o.ffmpegSha256=qEnvironmentVariable("ANTCUT_AUDIO48_FFMPEG_SHA");
    QFile inventory(qEnvironmentVariable("ANTCUT_AUDIO48_DEPENDENCY_INVENTORY"));
    check(inventory.open(QIODevice::ReadOnly),"independent pinned local loader inventory required");
    const auto deps=QJsonDocument::fromJson(inventory.readAll()).object();
    o.dependencyInventoryFingerprint=SourceAudioCache::hash(deps);
    for(auto it=deps.constBegin();it!=deps.constEnd();++it)o.ffmpegDependencySha256[it.key()]=it.value().toString();
    check(!o.ffmpegDependencySha256.isEmpty(),"nonempty independent pin inventory");
    o.editorNominalMs=nominal;o.streamIndex=0;o.current=[] {return true;};
    return o;
}
void refreshManifest(AudioTiming::CanonicalSource48Options &o){
    QJsonObject manifest;
    for(auto it=o.ffmpegDependencySha256.cbegin();it!=o.ffmpegDependencySha256.cend();++it)
        manifest[it.key()]=it.value();
    o.dependencyInventoryFingerprint=SourceAudioCache::hash(manifest);
}
void reject(const QJsonObject &r,const QString &status){
    check(r["status"]==status&&r["evidence"].toObject().isEmpty()&&r["nativeClock48"].toObject().isEmpty()&&
          r["windows48"].toArray().isEmpty()&&!r.contains("receipt")&&!r.contains("localReceipt48")&&
          r["queueQualified"]==false,"rejection exposes no observations or queue authority");
}
void checkSchema(const QJsonObject &r){
    const auto receipt=r["localReceipt48"].toObject();
    check(r["status"]=="observed"&&r["version"]==2&&r["queueQualified"]==false&&!r.contains("clock")&&!r.contains("windows")&&
          !r.contains("receipt")&&receipt["version"]==2&&receipt["coverageBasis"]=="decoded_pcm_interval_only"&&
          receipt["metricsClock"]=="derived_asr_pcm16k"&&receipt["speechTiming"]=="asr_estimate_on_derived_logical_grid"&&
          receipt["conversion"].toObject()["phaseStatus"]=="unverified"&&
          receipt["dependencyStatus"]=="caller_inventory_bytes_verified_loader_completeness_unverified"&&
          receipt["evidenceSha256"]==SourceAudioCache::hash(r["evidence"].toObject()),"separate local-only byte-bound v2 schema");
}
void silent(){
    QTemporaryDir temp;check(temp.isValid(),"isolated scratch");
    const auto path=temp.filePath("silence.wav");
    const auto pcm=QByteArray(192000,'\0');
    put(path,wav(pcm));
    auto o=options(path,1900);
    const QJsonArray ranges{range(999,1001),range(1999,2000)};
    const auto actual=AudioTiming::canonicalSourceEvidence48(path,ranges,o);
    checkSchema(actual);
    const auto clock=actual["nativeClock48"].toObject(),receipt=actual["localReceipt48"].toObject(),
        conversion=receipt["conversion"].toObject(),e=actual["evidence"].toObject();
    const auto w=actual["windows48"].toArray();
    check(clock["nativeFrameCount"]==96000&&clock["sourceDurationMs"]==2000&&clock["dataSha256"]==SourceAudioCache::hash(pcm),
          "native full unmodified source count and bytes");
    check(conversion["derivedFrameCount"]==32000&&conversion["derivedPcmSha256"]==SourceAudioCache::hash(QByteArray(64000,'\0'))&&
          conversion["nativeFramesPerDerivedFrameNumerator"]==3&&conversion["nativeFramesPerDerivedFrameDenominator"]==1,
          "independent all-zero full derived hash and ratio");
    check(w.size()==2&&e["status"]=="silence"&&e["speech"].toArray().isEmpty(),"silence remains silence");
    const auto first=w.first().toObject(),last=w.last().toObject();
    check(first["nativeFirstFrame"]==47952&&first["nativeFrameCount"]==96&&first["nativeByteCount"]==192&&
          first["nativePcmSha256"]==SourceAudioCache::hash(QByteArray(192,'\0'))&&
          first["asrFirstSample"]==15984&&first["asrSampleCount"]==32&&first["asrByteCount"]==64&&
          first["asrPcmSha256"]==SourceAudioCache::hash(QByteArray(64,'\0')),"dual coordinate/hash domains");
    check(last["nativeFirstFrame"]==95952&&last["nativeFrameCount"]==48&&last["asrFirstSample"]==31984&&last["asrSampleCount"]==16,
          "last whole millisecond has both physical and derived frame counts");
    auto wrong=o;wrong.ffmpegDependencySha256.clear();
    reject(AudioTiming::canonicalSourceEvidence48(path,ranges,wrong),"runtime_unqualified");
    wrong=o;wrong.ffmpegDependencySha256.begin().value()=QString(64,'0');
    reject(AudioTiming::canonicalSourceEvidence48(path,ranges,wrong),"runtime_unqualified");
    // Rebinding the fingerprint to a wrong SHA still must fail actual byte verification.
    refreshManifest(wrong);
    reject(AudioTiming::canonicalSourceEvidence48(path,ranges,wrong),"runtime_unqualified");
    wrong=o;wrong.ffmpegSha256=QString(64,'0');
    reject(AudioTiming::canonicalSourceEvidence48(path,ranges,wrong),"runtime_unqualified");
    reject(AudioTiming::canonicalSourceEvidence48(path,QJsonArray{range(1999,2001)},o),"unsupported_range");
    reject(AudioTiming::canonicalSourceEvidence48(path,QJsonArray{range(0,1000),range(999,1001)},o),"unsupported_range");
    wrong=o;wrong.ffprobeSha256=QString(64,'0');
    reject(AudioTiming::canonicalSourceEvidence48(path,ranges,wrong),"source_unqualified");
    wrong=o;wrong.streamIndex=1;
    reject(AudioTiming::canonicalSourceEvidence48(path,ranges,wrong),"unsupported");
    bool active=true;wrong=o;wrong.current=[&]{return active;};
    wrong.progress=[&](const QString &phase,int,int,qint64){if(phase=="decode_done")active=false;};
    reject(AudioTiming::canonicalSourceEvidence48(path,ranges,wrong),"cancelled");
    // Additional synthetic pin checks that a live replacement is invalidated;
    // it makes no claim that this artificial file is a true loaded library.
    const auto extra=temp.filePath("synthetic-inventory-mutation");
    put(extra,"before");
    wrong=o;wrong.ffmpegDependencySha256[QFileInfo(extra).canonicalFilePath()]=SourceAudioCache::fileDigest(extra);
    refreshManifest(wrong);
    wrong.progress=[&](const QString &phase,int,int,qint64){if(phase=="decode_done")put(extra,"after!");};
    reject(AudioTiming::canonicalSourceEvidence48(path,ranges,wrong),"runtime_changed");
    wrong=o;wrong.progress=[&](const QString &phase,int,int,qint64){if(phase=="decode_done")put(path,wav(QByteArray(192000,'x')));};
    reject(AudioTiming::canonicalSourceEvidence48(path,ranges,wrong),"source_changed");
    put(path,wav(pcm,2));wrong=options(path,1000);
    reject(AudioTiming::canonicalSourceEvidence48(path,QJsonArray{range(0,1000)},wrong),"source_unqualified");
}
void voice(){
    // External independently produced 48k canonical fixture and window hashes.
    // No model text or decoder results injected into this executable.
    const auto path=qEnvironmentVariable("ANTCUT_AUDIO48_VOICE_WAV");
    const auto fileSha=qEnvironmentVariable("ANTCUT_AUDIO48_VOICE_SHA");
    const auto phrase=qEnvironmentVariable("ANTCUT_AUDIO48_VOICE_PHRASE");
    const auto nativeWindowSha=qEnvironmentVariable("ANTCUT_AUDIO48_VOICE_NATIVE_WINDOW_SHA");
    const auto derivedWindowSha=qEnvironmentVariable("ANTCUT_AUDIO48_VOICE_ASR_WINDOW_SHA");
    const auto derivedWholeSha=qEnvironmentVariable("ANTCUT_AUDIO48_VOICE_ASR_WHOLE_SHA");
    const auto start=qEnvironmentVariableIntValue("ANTCUT_AUDIO48_VOICE_START_MS"),end=qEnvironmentVariableIntValue("ANTCUT_AUDIO48_VOICE_END_MS");
    for(const auto &sha:{fileSha,nativeWindowSha,derivedWindowSha,derivedWholeSha})check(SourceAudioCache::digestValid(sha),"independent manifest SHA");
    check(!phrase.isEmpty()&&start>=0&&end>start&&end-start<=60000,"independent spoken phrase window");
    auto o=options(path,end);check(o.digest==fileSha,"independent full WAV SHA");
    const auto actual=AudioTiming::canonicalSourceEvidence48(path,QJsonArray{range(start,end)},o);
    checkSchema(actual);
    const auto w=actual["windows48"].toArray();const auto e=actual["evidence"].toObject();
    check(w.size()==1&&w.first().toObject()["nativeFrameCount"]==(end-start)*48&&
          w.first().toObject()["nativePcmSha256"]==nativeWindowSha&&w.first().toObject()["asrSampleCount"]==(end-start)*16&&
          w.first().toObject()["asrPcmSha256"]==derivedWindowSha&&
          actual["localReceipt48"].toObject()["conversion"].toObject()["derivedPcmSha256"]==derivedWholeSha,
          "independent native window and whole-conversion derived hashes");
    check(e["status"]=="transcribed"&&!e["speech"].toArray().isEmpty(),"actual local ASR required");
    QString transcript;
    for(const auto &v:e["speech"].toArray()){
        const auto cue=v.toObject();const auto from=cue["startMs"].toInteger(-1),to=cue["endMs"].toInteger(-1);
        check(from>=start&&to<=end&&to>from,"estimated cue bounded within derived logical window");
        transcript+=cue["text"].toString()+" ";
    }
    check(transcript.contains(phrase,Qt::CaseInsensitive),"actual recognized phrase matching independent script");
    check(SourceAudioCache::fileDigest(path)==fileSha,"original voice WAV unchanged");
    QTextStream(stdout)<<"Actual local ASR cue count: "<<e["speech"].toArray().size()<<'\n';
}
}
int main(int argc,char **argv){
    QCoreApplication app(argc,argv);
    try{
        if(app.arguments().contains("--actual-voice"))voice();else silent();
        QTextStream(stdout)<<"48k local source producer pilot passed; no queue qualification\n";return 0;
    }catch(const std::exception &e){QTextStream(stderr)<<e.what()<<'\n';return 1;}
}
