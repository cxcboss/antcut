#include "media/sourceclock16.h"
#include "core/sourceclock16store.h"
#include <QCoreApplication>
#include <QBuffer>
#include <QTemporaryDir>
#include <iostream>
#include <string>
#include <stdexcept>

namespace {
void check(bool ok,const char *why){if(!ok)throw std::runtime_error(why);}
QByteArray json(const QJsonObject&o){return QJsonDocument(o).toJson(QJsonDocument::Compact);}
QJsonObject sourceFrame(int pts,int n){
    return {{"media_type","audio"},{"stream_index",1},{"pts",pts},{"best_effort_timestamp",pts},
        {"nb_samples",n},{"sample_fmt","s16"},{"channels",1}};
}
QByteArray info(int n,int pts,int count){
    return QString("[Parsed_ashowinfo_1 @ private] n:%1 pts:%2 pts_time:0 fmt:s16 channels:1 chlayout:mono rate:16000 nb_samples:%3 checksum:00000000\n")
        .arg(n).arg(pts).arg(count).toLatin1();
}
QByteArray packet(int pts,int n,const QByteArray&b){
    return QString("0, %1, %1, %2, %3, %4\n").arg(pts).arg(n).arg(b.size()).arg(SourceAudioCache::hash(b)).toLatin1();
}
void boundedProcessNegative(const QString&mode){
    QProcess child;child.start(QCoreApplication::applicationFilePath(),{mode},QIODevice::ReadOnly);
    QElapsedTimer elapsed;elapsed.start();QByteArray out,err;bool rejected=false;
    while(child.state()!=QProcess::NotRunning&&elapsed.elapsed()<3000){
        child.waitForReadyRead(20);
        if(!SourceClock16::Detail::boundedDrain(child,out,err,1024,1024)){rejected=true;break;}
    }
    if(!rejected)rejected=!SourceClock16::Detail::boundedDrain(child,out,err,1024,1024);
    if(child.state()!=QProcess::NotRunning){child.kill();child.waitForFinished(2000);}
    check(rejected&&out.size()<=1024&&err.size()<=1024,"actual child oversized retained output rejected");
}
void pure(){
    const SourceClock16::Profile p{1,32,QString(64,'a')};
    const QByteArray a=QByteArray::fromHex("0100ffff"),b=QByteArray::fromHex("00000500"),data=a+b;
    const auto frames=json({{"frames",QJsonArray{sourceFrame(0,2),sourceFrame(1,2)}}});
    const auto filter=info(0,0,2)+info(1,16,2);
    const auto ledger=QByteArray("#hash: SHA256\n#tb 0: 1/16000\n")+packet(0,2,a)+packet(16,2,b);
    const auto e=SourceClock16::reconcile(p,frames,filter,ledger,data);
    check(!e.isEmpty()&&e["decodedSamples"]==4&&e["durationSamplesReported"]==32&&e["sampleSpans"].toArray().size()==2,
          "actual decoded intervals, no missing-span padding");
    const auto chunk=e["chunks"].toArray().first().toObject();
    check(chunk["status"]=="partial_or_unknown"&&chunk["decodedSamples"]==4&&chunk["exactSumSquares"]==27&&chunk["absolutePeak"]==5,
          "gap metrics on decoded bytes only");
    check(SourceClock16::reconcile(p,frames,info(0,0,2)+info(1,2,2),ledger,data).isEmpty(),"retimed gap rejected");
    check(SourceClock16::reconcile(p,frames,filter,ledger,data+"xx").isEmpty(),"extra PCM rejected");
    check(SourceClock16::reconcile(p,frames,filter,ledger,QByteArray(8,'x')).isEmpty(),"packet bytes rejected");
    check(SourceClock16::reconcile(p,json({{"frames",QJsonArray{sourceFrame(0,2),sourceFrame(0,2)}}}),filter,ledger,data).isEmpty(),"overlap rejected");
    QByteArray changed=ledger;changed.replace("#tb 0: 1/16000","#tb 0: 1/1000");
    check(SourceClock16::reconcile(p,frames,filter,changed,data).isEmpty(),"packet rational rejected");
    check(SourceClock16::reconcile(p,frames,filter,ledger+packet(17,1,b.left(2)),data).isEmpty(),"extra packet rejected");
    const auto wrong=sourceFrame(0,2);auto wrongStream=wrong;wrongStream["stream_index"]=2;
    check(SourceClock16::reconcile(p,json({{"frames",QJsonArray{wrongStream,sourceFrame(1,2)}}}),filter,ledger,data).isEmpty(),"foreign stream rejected");
    check(!SourceClock16::Result{}.current([]{return true;}),"synthetic cannot mint real worker result");
    QBuffer hostile;hostile.setData(QByteArray(4096,'x'));check(hostile.open(QIODevice::ReadOnly),"bounded reader fixture");
    QByteArray sink("kept");check(!SourceClock16::Detail::boundedRead(hostile,sink,1024)&&sink=="kept"&&hostile.pos()==0,
        "oversized available bytes rejected before copying");
    boundedProcessNegative("--emit-overcap-out");
    boundedProcessNegative("--emit-overcap-err");
    QTemporaryDir d;check(d.isValid(),"isolated Store");Store db(d.path());
    const SourceClock16Store::Permit noAuthority;
    db.transaction([&]{check(SourceClock16Store::stageInside(db,noAuthority,SourceClock16::Result{},{}).isEmpty(),"default authority denies");});
    check(db.count(SourceClock16Store::receiptSpace)==0&&db.count(SourceClock16Store::currentSpace)==0,"no durable synthetic receipt");
}
void actual(const QStringList&args){
    // Separately sealed synthetic W50 assets and independently inventoried
    // canonical runtime are mandatory. No generation or runtime discovery.
    check(args.size()==5,"--actual <synthetic-mkv> <source-sha> <small|long65|gap65|foreign>");
    const auto path=args[2],digest=args[3],mode=args[4],runtime=SourceClock16::configured();
    const auto live=[] {return true;};
    check(SourceAudioCache::fileDigest(path)==digest,"actual source SHA");
    const auto pins=SourceClock16::load(runtime,live);check(bool(pins),"actual runtime pins");
    SourceProfileProbe::Options o;o.ffprobe=pins->probe;o.ffprobeSha256=pins->hashes.value(pins->probe);o.sourceSha256=digest;o.current=live;
    const auto unselected=SourceProfileProbe::inspect(path,o);
    check(unselected["status"]=="metadata_observed","actual native probe");
    QList<int> audio,video;
    for(auto v:unselected["streams"].toArray()){const auto row=v.toObject();if(row["type"]=="audio")audio.append(row["index"].toInt(-1));if(row["type"]=="video")video.append(row["index"].toInt(-1));}
    check(video.size()==1&&!audio.isEmpty(),"actual stream inventory");
    using SM=SourceProfileProbe::SelectionMode;
    const auto report=SourceProfileProbe::select(unselected,{SM::AbsoluteIndex,video.first()},{SM::AbsoluteIndex,audio.first()});
    const qint64 authorizedMs=(mode=="small"||mode=="foreign")?2100:65000;
    check(SourceClock16::observe(path,digest,report,pins->probe,pins->hashes.value(pins->probe),runtime,authorizedMs-1,live).evidence().isEmpty(),
        "narrower authorized duration rejected before worker");
    const auto result=SourceClock16::observe(path,digest,report,pins->probe,pins->hashes.value(pins->probe),runtime,authorizedMs,live);
    const auto ev=result.evidence();
    if(mode=="foreign"){check(audio.size()==2&&ev.isEmpty(),"foreign actual multistream denied");return;}
    check(audio.size()==1&&!ev.isEmpty()&&result.verify(live),"actual selected PCM producer");
    const qint64 expected=mode=="small"?33600:mode=="long65"?1040000:mode=="gap65"?1024000:0;
    check(expected>0&&ev["decodedSamples"]==expected,"actual sample count");
    const auto expectedSha=mode=="small"?QStringLiteral("a83d95df244b8b1cc9d09c34f883de069ebcb7c3e4c3a81b71708ea7b03f5cae"):
        mode=="long65"?QStringLiteral("bbf523edaa5f82dbdd7f985b964ae30409b72547a198e9a7bb3eba2ac44e97c5"):
        QStringLiteral("8870beff82ce82eb88bfc5356c4119d2355d936a0287d60f0dab129ab6346862");
    check(ev["decodedPcmSha256"]==expectedSha,"actual independently reviewed PCM SHA");
    if(mode=="gap65"){
        check(ev["sampleSpans"]==QJsonArray{QJsonObject{{"startSample",0},{"endSampleExclusive",480000}},
            QJsonObject{{"startSample",496000},{"endSampleExclusive",1040000}}},"physical gap not normalized");
        check(ev["chunks"].toArray().at(1).toObject()["status"]=="partial_or_unknown","gapped chunk partial");
    }else check(ev["sampleSpans"]==QJsonArray{QJsonObject{{"startSample",0},{"endSampleExclusive",expected}}},"actual contiguous native interval");
    // Actual returned proof cannot be published without the native owner
    // basis: exercise private Store binding/CAS and cold reopening on a
    // synthetic owner/row, not a provider.
    check(result.current(live)&&!result.current([]{return false;}),"cancelled proof is not current");
    QTemporaryDir isolated;check(isolated.isValid(),"private store");
    const auto row=QJsonObject{{"id","synthetic-video-A"},{"kind","video"},{"imported",true},{"path",path},
        {"contentId",digest},{"size",QFileInfo(path).size()},{"durationMs",ev.value("durationSamplesReported").toInteger()/16}};
    const auto doc=QJsonObject{{"id","synthetic-project-A"},{"revision",7},{"assets",QJsonArray{row}},{"clips",QJsonArray{}}};
    const QJsonObject connection{{"id","synthetic-connection-A"},{"kind","api"},{"endpoint","http://127.0.0.1:9/v1"},
        {"vision",true},{"authMode","custom"}};
    const auto route=SourceUnderstandingPlanProof::recognitionRoute(connection,"fixture-model");
    check(!route.isEmpty(),"synthetic route");
    const auto basis=QJsonObject{{"version",1},{"projectId","synthetic-project-A"},{"owner","synthetic-owner-A"},
        {"assetId",row["id"]},{"assetHash",SourceUnderstanding::hash(row)},{"revision",7},
        {"stamp",SourceAudioCache::strongFileStamp(path)},{"route",route},{"sourceClock16RuntimeFingerprint",runtime}};
    auto permit=SourceClock16Store::Permit{"synthetic-project-A","synthetic-owner-A","synthetic-video-A","synthetic-job-A",7,row,basis,live};
    const QJsonObject request{{"assetId",permit.asset},{"refresh",true}};
    QJsonObject owner{{"id",permit.owner},{"role","user"},{"analysisOnly",true},{"status","running"},{"manualSourceUnderstanding",basis},
        {"analysisRequest",request},{"connectionId",connection["id"]},{"requestedModel","fixture-model"},{"text","重新识别素材"}};
    QJsonObject job{{"id",permit.job},{"messageId",permit.owner},{"projectId",permit.project},{"scope",permit.project},{"status","running"},
        {"stage","analyze"},{"analysisAssetId",permit.asset},{"analysisOnly",true},{"adviceOnly",true},{"manualSourceUnderstanding",basis},
        {"analysisRequest",request},{"connectionId",connection["id"]},{"requestedModel","fixture-model"},{"prompt",owner["text"]}};
    // The native-clock worker is real. The separately existing visual/speech
    // completion rows below are only synthetic Store fixtures for the
    // terminal-link protocol, not real visual/ASR/native Studio evidence.
    QJsonObject fingerprints;for(auto k:{"decoderFingerprint","samplingFingerprint","visualFingerprint","asrFingerprint",
         "asrParamsFingerprint","diarizerFingerprint","resampleFingerprint"})fingerprints[k]=QString(64,'a');
    const auto completionProfile=SourceProfileProbe::profile(report,digest,fingerprints);
    check(SourceUnderstanding::profileValid(completionProfile),"synthetic independently picked source profile");
    const QJsonObject raw{{"fixture",true}};const auto rawRef=digest+"/"+SourceUnderstanding::hash(raw);
    const QJsonObject chunk{{"digest",digest},{"rawRef",rawRef},{"profile",completionProfile},{"startMs",0},
        {"endMs",row["durationMs"]},{"audioStatus","unavailable"}};
    const auto chunkId=SourceUnderstanding::hash(chunk);
    const QJsonObject completion{{"version",1},{"assetId",permit.asset},{"digest",digest},{"coverage","sampled_points_only"},
        {"profile",completionProfile},{"rawRef",rawRef},{"chunk",chunkId},{"pointQueryVerified",true},
        {"ranges",QJsonArray{QJsonObject{{"startMs",0},{"endMs",row["durationMs"]}}}},{"audioStatus","unavailable"}};
    QString receipt;
    {
        Store db(isolated.filePath("store"));
        const auto writeJob=[&]{db.put("jobs",permit.job,job);db.put("jobHeads",permit.job,jobSummary(job));};
        db.put("projects",permit.project,{{"id",permit.project}});
        db.put("documents",permit.project,doc);db.put("connections",connection["id"].toString(),connection);
        db.put(SourceAnalysis::dataSpace,rawRef,raw);db.put(SourceUnderstanding::chunkSpace,chunkId,chunk);
        db.transaction([&]{check(SourceClock16Store::stageInside(db,permit,result,completion).isEmpty(),"import alone grants no persistence");});
        db.put("chat/"+permit.project,permit.owner,owner);writeJob();
        check(SourceClock16Store::stageInside(db,permit,result,completion).isEmpty(),"transaction obligatory");
        auto cancelled=permit;cancelled.current=[&]{return db.count(SourceClock16Store::receiptSpace)==0;};
        bool rolled=false;try{
            db.transaction([&]{(void)SourceClock16Store::stageInside(db,cancelled,result,completion);});
        }catch(const StoreError&){rolled=true;}
        check(rolled&&db.count(SourceClock16Store::receiptSpace)==0&&db.count(SourceClock16Store::currentSpace)==0,
            "cancellation after provisional receipt rolls back");
        db.transaction([&]{receipt=SourceClock16Store::stageInside(db,permit,result,completion);
            check(!receipt.isEmpty(),"actual worker provisional receipt persisted");});
        check(db.get("documents",permit.project)==doc&&db.count(SourceClock16Store::currentSpace)==0,"timeline/pointer untouched");
        check(SourceClock16Store::readCurrent(db,permit).isEmpty(),"running owner/job has not completed");
        owner["status"]="done";db.put("chat/"+permit.project,permit.owner,owner);
        check(SourceClock16Store::readCurrent(db,permit).isEmpty(),"arbitrary owner done with running job cannot authorize");
        job["sourceUnderstanding"]=completion;
        job[SourceClock16Store::linkKey]=receipt;
        for(auto status:{"failed","cancelled","paused","awaiting_input"}){
            job["status"]=status;writeJob();
            check(SourceClock16Store::readCurrent(db,permit).isEmpty(),"non-completed job with link inaccessible");
        }
        job["status"]="completed";job.remove(SourceClock16Store::linkKey);writeJob();
        check(SourceClock16Store::readCurrent(db,permit).isEmpty(),"completed job missing exact receipt cannot authorize");
        job[SourceClock16Store::linkKey]=QString(64,'e');writeJob();
        check(SourceClock16Store::readCurrent(db,permit).isEmpty(),"wrong terminal receipt denied");
        job[SourceClock16Store::linkKey]=receipt;writeJob();
        check(!db.get("jobHeads",permit.job).contains(SourceClock16Store::linkKey),"private receipt absent from head");
        auto duplicate=jobSummary(job);duplicate["id"]="synthetic-extra-job";
        db.put("jobHeads","synthetic-extra-job",duplicate);
        check(SourceClock16Store::readCurrent(db,permit).isEmpty(),"non-unique native job denied");
        db.erase("jobHeads","synthetic-extra-job");
        auto tampered=completion;tampered["pointQueryVerified"]=false;
        job["sourceUnderstanding"]=tampered;writeJob();
        check(SourceClock16Store::readCurrent(db,permit).isEmpty(),"stale completion hash denied");
        job["sourceUnderstanding"]=completion;writeJob();
        owner["status"]="running";db.put("chat/"+permit.project,permit.owner,owner);
        check(SourceClock16Store::readCurrent(db,permit).isEmpty(),"completed job with interrupted owner status denied");
        owner["status"]="done";db.put("chat/"+permit.project,permit.owner,owner);
    }
    {
        Store cold(isolated.filePath("store"));
        check(SourceClock16Store::readCurrent(cold,permit).value("evidence")==ev,"cold exact terminal verified receipt");
        auto denied=permit;denied.current=[] {return false;};
        check(SourceClock16Store::readCurrent(cold,denied).isEmpty(),"withdrawn owner no cold read");
        auto foreign=permit;foreign.asset="synthetic-video-B";
        check(SourceClock16Store::readCurrent(cold,foreign).isEmpty(),"foreign row no cold read");
        auto otherJob=permit;otherJob.job="synthetic-unrelated-job";
        check(SourceClock16Store::readCurrent(cold,otherJob).isEmpty(),"unrelated native job no cold read");
        auto swapped=connection;swapped["endpoint"]="http://127.0.0.1:8/v1";
        cold.put("connections",connection["id"].toString(),swapped);
        check(SourceClock16Store::readCurrent(cold,permit).isEmpty(),"changed current route denies");
        cold.put("connections",connection["id"].toString(),connection);
        cold.erase(SourceUnderstanding::chunkSpace,chunkId);
        check(SourceClock16Store::readCurrent(cold,permit).isEmpty(),"missing original completion observation denies");
        cold.put(SourceUnderstanding::chunkSpace,chunkId,chunk);
        auto changed=doc;changed["revision"]=8;cold.put("documents",permit.project,changed);
        check(SourceClock16Store::readCurrent(cold,permit).isEmpty(),"revision CAS prevents stale cold query");
    }
}
}
int main(int argc,char**argv){QCoreApplication app(argc,argv);try{
    if(app.arguments()==QStringList{app.arguments().first(),"--emit-overcap-out"}){std::cout<<std::string(4096,'x');return 0;}
    if(app.arguments()==QStringList{app.arguments().first(),"--emit-overcap-err"}){std::cerr<<std::string(4096,'x');return 0;}
    if(app.arguments().size()>1)actual(app.arguments());else pure();
    std::cout<<"SOURCE_CLOCK16_NATIVE_PILOT PASS\n";return 0;
}catch(const std::exception&e){std::cerr<<"SOURCE_CLOCK16_NATIVE_PILOT failure: "<<e.what()<<"\n";return 1;}}
