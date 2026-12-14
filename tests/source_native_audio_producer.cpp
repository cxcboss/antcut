#include "media/audiotiming.h"
#include "media/sourceaudiocache.h"
#include <QCoreApplication>
#include <QTemporaryDir>
#include <QTextStream>
#include <cmath>

namespace {
void check(bool pass,const char *message){if(!pass)throw std::runtime_error(message);}
QByteArray le16(quint16 n){return QByteArray(1,char(n))+QByteArray(1,char(n>>8));}
QByteArray le32(quint32 n){return le16(n&65535)+le16(n>>16);}
QByteArray wav(const QByteArray &payload,int channels=1) {
    const auto fmt=le16(1)+le16(channels)+le32(16000)+le32(32000*channels)+le16(channels*2)+le16(16);
    return QByteArray("RIFF")+le32(36+payload.size())+"WAVEfmt "+le32(16)+fmt+"data"+le32(payload.size())+payload;
}
void put(const QString &path,const QByteArray &data){
    QFile f(path);check(f.open(QIODevice::WriteOnly)&&f.write(data)==data.size()&&f.flush(),"write private synthetic fixture");
}
QString sha(const QByteArray &data){return QString::fromLatin1(QCryptographicHash::hash(data,QCryptographicHash::Sha256).toHex());}
QJsonObject range(qint64 from,qint64 to){return {{"startMs",from},{"endMs",to}};}
AudioTiming::CanonicalSourceOptions options(const QString &path,qint64 nominal){
    AudioTiming::CanonicalSourceOptions o;
    o.digest=SourceAudioCache::fileDigest(path);
    o.ffprobe=AudioTiming::executable("ffprobe");
    o.ffprobeSha256=SourceAudioCache::fileDigest(QFileInfo(o.ffprobe).canonicalFilePath());
    o.editorNominalMs=nominal;o.streamIndex=0;o.current=[] {return true;};
    check(!o.ffprobeSha256.isEmpty(),"trusted local FFprobe needed");return o;
}
void rejected(const QJsonObject &v,const QString &status){
    check(v["status"]==status&&v["clock"].toObject().isEmpty()&&v["windows"].toArray().isEmpty()&&
        v["evidence"].toObject().isEmpty()&&!v.contains("receipt"),"rejected candidate must retain no measurements");
}
void synthetic(){
    QTemporaryDir tmp;check(tmp.isValid(),"private scratch");
    const auto path=tmp.filePath("physical.wav");
    // Two independent fixed-value phases below speech activity threshold;
    // metrics derive from physical sample values, not a mocked response.
    const auto first=le16(1).repeated(16000),second=le16(65534).repeated(16000);
    put(path,wav(first+second));
    auto o=options(path,1900);
    const QJsonArray ranges{range(999,1001),range(1999,2000)};
    auto actual=AudioTiming::canonicalSourceEvidence(path,ranges,o);
    check(actual["status"]=="observed"&&!actual.contains("receipt"),"native candidate no cache receipt");
    auto clock=actual["clock"].toObject();
    check(clock["nativeFrameCount"]==32000&&clock["dataSha256"]==sha(first+second)&&clock["sourceDurationMs"]==2000&&
          clock["editorNominalMs"]==1900&&clock["streamIndex"]==0,"independent native frame and stream identity");
    const auto w=actual["windows"].toArray();const auto e=actual["evidence"].toObject();const auto levels=e["levels"].toArray();
    check(w.size()==2&&levels.size()==2&&e["status"]=="silence"&&e["speech"].toArray().isEmpty(),"exact low-level PCM metrics without speech");
    check(w.first().toObject()["pcmSha256"]==sha(le16(1).repeated(16)+le16(65534).repeated(16))&&
          w.first().toObject()["firstSample"]==15984&&w.first().toObject()["sampleCount"]==32&&w.first().toObject()["byteCount"]==64,
          "cross-phase sample count/hash");
    check(w.last().toObject()["pcmSha256"]==sha(le16(65534).repeated(16))&&w.last().toObject()["firstSample"]==31984&&
          w.last().toObject()["sampleCount"]==16&&w.last().toObject()["byteCount"]==32,"terminal sample bytes preserved");
    check(levels.first().toObject()["startMs"]==999&&levels.first().toObject()["endMs"]==1001&&
          qAbs(levels.first().toObject()["rmsDbfs"].toDouble()-(-86.3))<=0.11&&
          qAbs(levels.last().toObject()["peakDbfs"].toDouble()-(-84.3))<=0.11,"independently calculated PCM RMS/peak");
    check(!actual["localRuntimeIdentity"].toObject()["files"].toObject().contains("decoder"),"non-decoding canonical path independent of ffmpeg");
    rejected(AudioTiming::canonicalSourceEvidence(path,QJsonArray{range(1999,2001)},o),"unsupported_range");
    rejected(AudioTiming::canonicalSourceEvidence(path,QJsonArray{range(0,1000),range(999,1001)},o),"unsupported_range");
    auto wrong=o;wrong.streamIndex=1;rejected(AudioTiming::canonicalSourceEvidence(path,ranges,wrong),"unsupported");
    wrong=o;wrong.ffprobeSha256=QString(64,'0');rejected(AudioTiming::canonicalSourceEvidence(path,ranges,wrong),"source_unqualified");
    wrong=o;wrong.editorNominalMs=2001;rejected(AudioTiming::canonicalSourceEvidence(path,ranges,wrong),"source_unqualified");
    bool active=true;wrong=o;wrong.current=[&]{return active;};wrong.progress=[&](const QString &phase,int,int,qint64){if(phase=="decode_done")active=false;};
    rejected(AudioTiming::canonicalSourceEvidence(path,ranges,wrong),"cancelled");
    wrong=o;wrong.progress=[&](const QString &phase,int,int,qint64){if(phase=="decode_done")put(path,wav(second+first));};
    rejected(AudioTiming::canonicalSourceEvidence(path,ranges,wrong),"source_changed");
    put(path,wav(first+second,2));wrong=options(path,1000);
    rejected(AudioTiming::canonicalSourceEvidence(path,QJsonArray{range(0,1000)},wrong),"source_unqualified");
    // Audible local samples remain measurable if actual engines cannot run.
    // No fake transcript or silent fallback can mark such analysis complete.
    put(path,wav(le16(4096).repeated(16000)));
    const auto previousCli=qgetenv("ANT_WHISPER_CLI"),previousSpeaker=qgetenv("ANT_SPEAKER_DIARIZER");
    const auto hadCli=qEnvironmentVariableIsSet("ANT_WHISPER_CLI"),hadSpeaker=qEnvironmentVariableIsSet("ANT_SPEAKER_DIARIZER");
    qputenv("ANT_WHISPER_CLI",tmp.filePath("missing-asr").toUtf8());
    qputenv("ANT_SPEAKER_DIARIZER",tmp.filePath("missing-diarizer").toUtf8());
    wrong=options(path,1000);
    actual=AudioTiming::canonicalSourceEvidence(path,QJsonArray{range(0,1000)},wrong);
    if(hadCli)qputenv("ANT_WHISPER_CLI",previousCli);else qunsetenv("ANT_WHISPER_CLI");
    if(hadSpeaker)qputenv("ANT_SPEAKER_DIARIZER",previousSpeaker);else qunsetenv("ANT_SPEAKER_DIARIZER");
    const auto unavailable=actual["evidence"].toObject();
    check(actual["status"]=="observed"&&actual["localAnalysisComplete"]==false&&
        unavailable["status"]=="unavailable"&&unavailable["levels"].toArray().size()==1&&
        unavailable["speech"].toArray().isEmpty()&&unavailable["speakerStatus"]=="uncertain","measured metrics do not establish ASR or diarization");

}
void speech(){
    // Separate opt-in actual fixture: stage independent generated utterance,
    // native PCM SHA, intended phrase and expected source range beforehand.
    // The test does not generate output text or consume a prewritten ASR result.
    const auto path=qEnvironmentVariable("ANTCUT_NATIVE_AUDIO_SYNTH_WAV");
    const auto expectedSha=qEnvironmentVariable("ANTCUT_NATIVE_AUDIO_SYNTH_SHA");
    const auto phrase=qEnvironmentVariable("ANTCUT_NATIVE_AUDIO_SYNTH_PHRASE");
    const auto start=qEnvironmentVariableIntValue("ANTCUT_NATIVE_AUDIO_SYNTH_START_MS");
    const auto end=qEnvironmentVariableIntValue("ANTCUT_NATIVE_AUDIO_SYNTH_END_MS");
    const auto pcmSha=qEnvironmentVariable("ANTCUT_NATIVE_AUDIO_SYNTH_PCM_SHA");
    check(!path.isEmpty()&&!expectedSha.isEmpty()&&!phrase.isEmpty()&&!pcmSha.isEmpty()&&start>=0&&end>start,"independent true ASR fixture required");
    auto o=options(path,end);
    check(o.digest==expectedSha,"physical synthetic file SHA must match independent manifest");
    auto actual=AudioTiming::canonicalSourceEvidence(path,QJsonArray{range(start,end)},o);
    const auto e=actual["evidence"].toObject();const auto w=actual["windows"].toArray();
    check(actual["status"]=="observed"&&w.size()==1&&w.first().toObject()["pcmSha256"]==pcmSha&&
          w.first().toObject()["sampleCount"]==(end-start)*16,"physical selected window SHA and count");
    check(e["status"]=="transcribed"&&!e["speech"].toArray().isEmpty(),"actual local ASR needed, not fabricated transcript");
    QString transcript;
    for(const auto &v:e["speech"].toArray()){
        const auto cue=v.toObject();const auto from=cue["startMs"].toInteger(-1),to=cue["endMs"].toInteger(-1);
        check(from>=start&&to<=end&&to>from,"actual ASR cue within native source window");
        transcript+=cue["text"].toString()+" ";
    }
    check(transcript.contains(phrase,Qt::CaseInsensitive),"actual ASR recognized independently scripted phrase");
    check(SourceAudioCache::fileDigest(path)==expectedSha,"original fixture unchanged");
    QTextStream(stdout)<<"actual speech cues "<<e["speech"].toArray().size()<<", source windows "<<w.size()<<'\n';
}
}
int main(int argc,char **argv){
    QCoreApplication app(argc,argv);
    try{
        if(app.arguments().contains("--actual-speech"))speech();else synthetic();
        QTextStream(stdout)<<"native local audio producer passed\n";return 0;
    }catch(const std::exception &e){QTextStream(stderr)<<e.what()<<'\n';return 1;}
}
