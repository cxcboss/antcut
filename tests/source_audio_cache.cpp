#include "media/audiotiming.h"
#include "media/sourceaudiocache.h"
#include "media/sourceaudioscheduler.h"
#include <QCoreApplication>
#include <QDataStream>
#include <QElapsedTimer>
#include <QProcess>
#ifndef Q_OS_WIN
#include <signal.h>
#include <errno.h>
#endif
#include <QTemporaryDir>
#include <QTextStream>
#include <atomic>
#include <future>

namespace {
void check(bool ok,const char *reason){if(!ok)throw std::runtime_error(reason);}
void put(const QString &path,const QByteArray &bytes) {
    QFile f(path);check(f.open(QIODevice::WriteOnly)&&f.write(bytes)==bytes.size(),"write synthetic fixture");
}
void wave(const QString &path,int amplitude) {
    QFile f(path);check(f.open(QIODevice::WriteOnly),"create WAV");
    QDataStream data(&f);data.setByteOrder(QDataStream::LittleEndian);
    constexpr quint32 bytes=4*16000*2;
    data.writeRawData("RIFF",4);data<<quint32(36+bytes);
    data.writeRawData("WAVEfmt ",8);data<<quint32(16)<<quint16(1)<<quint16(1)<<quint32(16000)
        <<quint32(32000)<<quint16(2)<<quint16(16);
    data.writeRawData("data",4);data<<bytes;
    for(int i=0;i<4*16000;++i)data<<qint16(i%2?amplitude:-amplitude);
}
int syntheticRecognizer(const QStringList &args) {
    const auto modelIndex=args.indexOf("-m")+1,outputIndex=args.indexOf("-of")+1;
    if(!modelIndex||!outputIndex||!args.contains("-ojf")||!args.contains("-t"))return 2;
    QFile model(args.value(modelIndex));if(!model.open(QIODevice::ReadOnly))return 3;
    const auto bytes=model.readAll();
    // This is an intentionally simulated ASR child; only cache/control
    // protocol is tested. A real model must never be inferred from these rows.
    if(bytes=="fail")return 4;
    if(bytes=="slow"){
        put(qEnvironmentVariable("ANT_TEST_CHILD_PID"),QByteArray::number(QCoreApplication::applicationPid()));
        QThread::msleep(10000);
    }
    put(args.value(outputIndex)+".json",R"({"transcription":[{"offsets":{"from":0,"to":1000},"text":"A spoken line"}]})");
    return 0;
}
QJsonObject r(qint64 from,qint64 to){return {{"startMs",from},{"endMs",to}};}
AudioTiming::SourceEvidenceOptions options(const QString &path,const QString &cache) {
    AudioTiming::SourceEvidenceOptions o;
    o.digest=SourceAudioCache::fileDigest(path);o.signature=SourceAudioCache::signature(path);o.cacheDirectory=cache;
    return o;
}
}

int main(int argc,char **argv) {
    QCoreApplication app(argc,argv);
    if(app.arguments().contains("-m"))return syntheticRecognizer(app.arguments());
    if(app.arguments().value(1)=="--restart-receipt"){
        QFile f(app.arguments().value(2));if(!f.open(QIODevice::ReadOnly))return 2;
        const auto receipt=QJsonDocument::fromJson(f.readAll()).object();
        return SourceAudioCache::validReceipt(receipt)?3:0;
    }
    QTextStream out(stdout);
    if(AudioTiming::executable("ffmpeg").isEmpty())return 77;
    try {
        QTemporaryDir root;check(root.isValid(),"temp root");
        const auto dir=QDir(root.path());
        const auto source=root.filePath("synthetic.wav"),copy=root.filePath("clone.wav");
        const auto model=root.filePath("primary.bin"),comparison=root.filePath("comparison.bin"),cloneModel=root.filePath("clone.bin");
        const auto cache=root.filePath("library");
        const QJsonArray ranges{r(0,2000),r(2500,4000)};
        wave(source,3000);check(QFile::copy(source,copy),"clone source");
        put(model,"primary");put(comparison,"comparison");put(cloneModel,"primary");
        qputenv("ANT_WHISPER_CLI",QCoreApplication::applicationFilePath().toUtf8());
        qputenv("ANT_SOURCE_WHISPER_MODEL",model.toUtf8());
        qputenv("ANT_WHISPER_MODEL",comparison.toUtf8());
        qputenv("ANT_SPEAKER_DIARIZER",root.filePath("absent-speaker").toUtf8());
        qputenv("ANT_SPEAKER_SEGMENTATION",root.filePath("absent-segmentation").toUtf8());
        qputenv("ANT_SPEAKER_EMBEDDING",root.filePath("absent-embedding").toUtf8());
        qunsetenv("ANTCUT_SOURCE_AUDIO_CACHE_ENABLE");
        qunsetenv("ANTCUT_SOURCE_AUDIO_PHASE_ENABLE");
        qunsetenv("ANTCUT_SOURCE_AUDIO_SCHEDULER_ENABLE");
        auto o=options(source,cache);
        int primary=0,comparisonPasses=0;
        o.progress=[&](const QString &phase,int part,int total,qint64){
            if(phase=="primary"){check(part>=1&&part<=total,"invalid progress");++primary;}
            if(phase=="comparison")++comparisonPasses;
        };
        const auto off=AudioTiming::sourceEvidenceCandidate(source,ranges,o);
        check(off["evidence"].toObject()["status"]=="transcribed"&&off["receipt"].toObject().isEmpty()&&primary==0&&
            !AudioTiming::publishSourceEvidence(off,o)&&!QFileInfo::exists(cache),"default-off changed cache/phase path");
        out<<"PASS default-off; genuine synthetic PCM decode + simulated ASR\n";out.flush();
        qputenv("ANTCUT_SOURCE_AUDIO_CACHE_ENABLE","1");
        const auto cold=AudioTiming::sourceEvidenceCandidate(source,ranges,o),audio=cold["evidence"].toObject(),receipt=cold["receipt"].toObject();
        check(audio==off["evidence"]&&receipt["cacheable"]==true&&!cold["cacheHit"].toBool()&&primary==2&&comparisonPasses==2,
              "cold two-range, both models, evidence parity");
        check(AudioTiming::sourceEvidenceReceiptCurrent(receipt,audio,source,ranges,o.digest,o.signature),"current in-run receipt");
        check(!QFileInfo::exists(cache)&&AudioTiming::publishSourceEvidence(cold,o),"candidate must be unpublished until active caller commit");
        auto warm=AudioTiming::sourceEvidenceCandidate(source,ranges,o);
        check(warm["cacheHit"]==true&&warm["evidence"]==audio&&primary==2&&comparisonPasses==2,"warm should not launch ASR");
        auto clone=options(copy,cache);
        check(AudioTiming::sourceEvidenceCandidate(copy,ranges,clone)["cacheHit"]==true,"same full bytes different path");
        check(AudioTiming::sourceEvidenceCandidate(source,{r(1,2000),r(2500,4000)},o)["cacheHit"]==false,"1ms scope change");
        check(AudioTiming::sourceEvidenceCandidate(source,{ranges[1],ranges[0]},o)["cacheHit"]==false,"scope reorder");
        check(AudioTiming::sourceEvidenceCandidate(source,{r(0,4000)},o)["cacheHit"]==false,"scope merge");
        auto forged=receipt;forged["digest"]=QString(64,'f');
        check(!AudioTiming::sourceEvidenceReceiptCurrent(forged,audio,source,ranges,o.digest,o.signature),"forged receipt");
        auto altered=audio;altered["speech"]=QJsonArray{};
        check(!AudioTiming::sourceEvidenceReceiptCurrent(receipt,altered,source,ranges,o.digest,o.signature),"altered evidence");
        auto old=receipt;old.remove("stamp");
        check(!AudioTiming::sourceEvidenceReceiptCurrent(old,audio,source,ranges,o.digest,o.signature),"legacy receipt");
        check(!AudioTiming::sourceEvidenceReceiptCurrent(receipt,audio,copy,ranges,clone.digest,clone.signature),"job snapshot moved path");
        const auto receiptPath=root.filePath("receipt.json");put(receiptPath,QJsonDocument(receipt).toJson());
        QProcess restarted;restarted.start(QCoreApplication::applicationFilePath(),{"--restart-receipt",receiptPath});
        check(restarted.waitForFinished(5000)&&restarted.exitStatus()==QProcess::NormalExit&&restarted.exitCode()==0,"restart accepted expired receipt");
        const auto file=SourceAudioCache::directory(cache).filePath(SourceAudioCache::alias(receipt["identity"].toObject()));
        // Even a self-consistent checksum cannot authorize evidence outside its exact range.
        auto invalid=audio;invalid["levels"]=QJsonArray{r(0,5000)};
        put(file,QJsonDocument(QJsonObject{{"identity",receipt["identity"]},{"evidence",invalid},{"evidenceHash",SourceAudioCache::hash(invalid)}}).toJson());
        check(AudioTiming::sourceEvidenceCandidate(source,ranges,o)["cacheHit"]==false,"out-of-scope evidence with valid checksum");
        put(file,"truncated");check(AudioTiming::sourceEvidenceCandidate(source,ranges,o)["cacheHit"]==false,"truncated cache");
        check(AudioTiming::publishSourceEvidence(cold,o),"restore valid envelope");
        auto refreshed=o;refreshed.refresh=true;
        check(AudioTiming::sourceEvidenceCandidate(source,ranges,refreshed)["cacheHit"]==false,"explicit refresh");
        auto another=o;another.cacheDirectory=root.filePath("other-library");
        check(!AudioTiming::publishSourceEvidence(cold,another)&&AudioTiming::sourceEvidenceCandidate(source,ranges,another)["cacheHit"]==false,
              "library isolation");
        out<<"PASS source SHA/clone exact ordered ranges/legacy/forged/corrupt/refresh/library isolation\n";out.flush();

        const auto modelTime=QFileInfo(comparison).lastModified();
        const auto modelSha=SourceAudioCache::stableRuntimeDigest(comparison);
        put(comparison,"different?");
        {QFile f(comparison);check(f.open(QIODevice::ReadOnly)&&f.setFileTime(modelTime,QFileDevice::FileModificationTime),"restore model mtime");}
        check(SourceAudioCache::stableRuntimeDigest(comparison)!=modelSha&&
              !AudioTiming::sourceEvidenceReceiptCurrent(receipt,audio,source,ranges,o.digest,o.signature)&&
              !AudioTiming::sourceEvidenceCandidate(source,ranges,o)["cacheHit"].toBool(),"model overwrite same size/mtime");
        put(comparison,"fail");
        check(!AudioTiming::sourceEvidenceReceiptCurrent(receipt,audio,source,ranges,o.digest,o.signature),"model replacement");
        auto partial=AudioTiming::sourceEvidenceCandidate(source,ranges,o);
        check(!partial["cacheHit"].toBool()&&partial["evidence"].toObject()["status"]=="transcribed"&&
            !partial["receipt"].toObject()["cacheable"].toBool()&&!AudioTiming::publishSourceEvidence(partial,o),"selected comparison failure was cacheable");
        qputenv("ANT_WHISPER_MODEL",cloneModel.toUtf8());
        const auto counter= comparisonPasses;
        auto same=AudioTiming::sourceEvidenceCandidate(source,ranges,o);
        check(same["receipt"].toObject()["cacheable"]==true&&same["evidence"].toObject()["speech"].toArray().first().toObject()["verificationStatus"]=="single_model"&&
            comparisonPasses==counter,"same-byte model paths claimed independence");
        qputenv("ANT_WHISPER_MODEL",comparison.toUtf8());
        put(comparison,"comparison");
        const auto previousTime=QFileInfo(source).lastModified();
        wave(source,4000);{QFile f(source);check(f.open(QIODevice::ReadOnly)&&f.setFileTime(previousTime,QFileDevice::FileModificationTime),"restore source mtime");}
        check(AudioTiming::sourceEvidenceCandidate(source,ranges,o)["evidence"].toObject()["status"]=="source_changed","stale full content accepted");
        o=options(source,cache);check(AudioTiming::sourceEvidenceCandidate(source,ranges,o)["cacheHit"]==false,"same-size SHA change");
        out<<"PASS model change / selected comparison unavailable / same bytes / source changed with mtime restore\n";out.flush();

        auto cancelled=options(source,cache);cancelled.cancelled=[] {return true;};
        check(AudioTiming::sourceEvidenceCandidate(source,ranges,cancelled)["evidence"].toObject()["status"]=="cancelled"&&
            !AudioTiming::publishSourceEvidence(cold,cancelled),"pre-cancel or deferred publication");
        const auto shortRead=AudioTiming::sourceEvidenceCandidate(source,{r(0,5000)},o);
        check(!shortRead["receipt"].toObject()["cacheable"].toBool()&&!AudioTiming::publishSourceEvidence(shortRead,o),"truncated PCM was cacheable");
        const auto silent=root.filePath("silence.wav");wave(silent,0);
        auto quietOpts=options(silent,cache);auto quiet=AudioTiming::sourceEvidenceCandidate(silent,ranges,quietOpts);
        check(quiet["evidence"].toObject()["status"]=="silence"&&quiet["receipt"].toObject()["cacheable"].toBool()&&
              AudioTiming::publishSourceEvidence(quiet,quietOpts)&&AudioTiming::sourceEvidenceCandidate(silent,ranges,quietOpts)["cacheHit"]==true,"complete silence cache");
        put(model,"slow");
        const auto childPid=root.filePath("child.pid");qputenv("ANT_TEST_CHILD_PID",childPid.toUtf8());
        std::atomic_bool stop=false;QElapsedTimer timer;timer.start();
        auto active=options(source,cache);active.cancelled=[&]{return stop.load();};
        active.progress=[&](const QString &step,int,int,qint64){if(step=="primary_running")stop.store(true);};
        auto stopped=AudioTiming::sourceEvidenceCandidate(source,ranges,active);
        check(stopped["evidence"].toObject()["status"]=="cancelled"&&stopped["receipt"].toObject().isEmpty()&&
              timer.elapsed()<8000&&!AudioTiming::publishSourceEvidence(stopped,active),"running child cancel");
        QFile child(childPid);check(child.open(QIODevice::ReadOnly),"mock child did not start");
        const auto pid=child.readAll().toLongLong();check(pid>0,"invalid child pid");
#ifdef Q_OS_WIN
        const auto process=OpenProcess(SYNCHRONIZE,FALSE,DWORD(pid));
        if(process){const auto wait=WaitForSingleObject(process,0);CloseHandle(process);check(wait==WAIT_OBJECT_0,"cancelled child still alive");}
#else
        check(::kill(pid,0)==-1&&errno==ESRCH,"cancelled child still alive");
#endif
        out<<"PASS cancellation before work, before publication, live child reaped (elapsed "<<timer.elapsed()<<"ms)\n";out.flush();

        // Deterministic scheduler control, independent of actual host capacity.
        SourceAudioScheduler::Gate gate;check(gate.enter({},[]{return 1;}),"first slot");
        std::atomic_bool cancelWaiter=false;
        auto waiting=std::async(std::launch::async,[&]{return gate.enter([&]{return cancelWaiter.load();},[]{return 1;});});
        QThread::msleep(100);cancelWaiter.store(true);
        check(waiting.wait_for(std::chrono::seconds(1))==std::future_status::ready&&!waiting.get(),"queued cancel");
        auto next=std::async(std::launch::async,[&]{const auto result=gate.enter({},[]{return 1;});if(result)gate.leave();return result;});
        check(next.wait_for(std::chrono::milliseconds(100))==std::future_status::timeout,"one-slot bound");
        gate.leave();check(next.wait_for(std::chrono::seconds(1))==std::future_status::ready&&next.get(),"admission after release");
        check(gate.enter({},[]{return 2;})&&gate.enter({},[]{return 2;}),"second slot admission");
        auto third=std::async(std::launch::async,[&]{const auto result=gate.enter({},[]{return 2;});if(result)gate.leave();return result;});
        check(third.wait_for(std::chrono::milliseconds(100))==std::future_status::timeout,"two-slot bound");
        gate.leave();check(third.wait_for(std::chrono::seconds(1))==std::future_status::ready&&third.get(),"queued third admission");
        gate.leave();
        out<<"PASS bounded scheduler and cancelled waiter release\nPASS source audio cache control harness\n";return 0;
    }catch(const std::exception &error){out<<"FAIL "<<error.what()<<"\n";return 1;}
}
