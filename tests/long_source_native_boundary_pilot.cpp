// Synthetic SQLite and metadata parser fixture only, no actual probe,
// media, helper, remote or native Studio worker.
#include "../src/longsourcerecognitionhost.h"
#include <QCoreApplication>
#include <QTemporaryDir>
#include <cstdio>
#include <stdexcept>
namespace H=LongSourceNativeHost;
namespace L=LongSourceRecognition;
namespace C=SourceUnderstandingCatalog;
namespace U=SourceUnderstanding;
namespace {
void check(bool yes,const char*why){std::fprintf(stdout,"%s %s\n",yes?"PASS":"RED",why);std::fflush(stdout);if(!yes)throw std::runtime_error(why);}
QString hex(QChar c){return QString(64,c);}
QJsonObject asset(QString id,int ms,QString kind="video"){
    return {{"id",id},{"kind",kind},{"durationMs",ms},{"contentId",hex('a')},{"imported",true},{"path","/private/synthetic-"+id+".mp4"},{"name","synthetic-"+id}};
}
QJsonObject doc(QString id,int ms){
    auto d=Edit::newDocument("synthetic native boundary");d["id"]=id;d["revision"]=7;
    d["assets"]=QJsonArray{asset("A",ms),asset("B",1000,"audio")};return d;
}
QJsonObject inventory(const QJsonObject&d){
    const auto row=C::assetRow(d,"A");
    return {{"A",QJsonObject{{"rowHash",C::hash(row)},{"bytes",123},{"signature","fixture-signature"},{"stamp","fixture-stamp"}}}};
}
QJsonObject config(){
    return {{"id","CID"},{"kind","api"},{"endpoint","https://fixture.invalid/v1"},{"vision",true},{"visionModel","fixture"}};
}
QJsonObject pins(){
    return {{"version",1},{"helper",hex('b')},{"probe",hex('c')},{"visualDecoder","native_AVFoundation"},
        {"platform","darwin"},{"os","fixture"},{"architecture","arm64"}};
}
QJsonObject report(int duration,bool audio=false,bool attached=false,bool nonzero=false){
    const auto origin=nonzero?1000:0;
    QJsonArray streams{QJsonObject{{"index",0},{"codec_type","video"},{"codec_name","h264"},{"time_base","1/1000"},
        {"start_pts",origin},{"start_time",nonzero?"1.000000":"0.000000"},{"duration_ts",duration},
        {"duration",QString::number(double(duration)/1000,'f',6)},{"avg_frame_rate","2/1"},{"r_frame_rate","5/1"},
        {"width",160},{"height",90},{"disposition",QJsonObject{{"attached_pic",attached?1:0}}}}};
    if(audio)streams.append(QJsonObject{{"index",1},{"codec_type","audio"},{"codec_name","aac"},{"time_base","1/48000"},
        {"start_pts",0},{"start_time","0.000000"},{"sample_rate","48000"},{"channels",2}});
    const QJsonObject raw{{"streams",streams},{"format",QJsonObject{{"format_name","mov,mp4,m4a"},{"start_time",nonzero?"1.000000":"0.000000"},
        {"duration",QString::number(double(duration)/1000,'f',6)}}},{"program_version",QJsonObject{{"version","fixture"}}}};
    auto parsed=SourceProfileProbe::inventory(QJsonDocument(raw).toJson(QJsonDocument::Compact));
    // Test-only simulated qualification; native worker must obtain these
    // values through actual held staged SHA/actual trusted local FFprobe.
    parsed["sourceSha256"]=hex('a');parsed["hostFreshnessObserved"]=true;
    parsed["probeFingerprint"]=C::hash({{"schema",1},{"binarySha256",pins()["probe"]},{"observedVersion",parsed["probeVersion"]}});
    return parsed;
}
QString create(Store&db,const QJsonObject&preview,const QString&owner){
    const auto row=H::ownerRecord(preview,preview,preview["token"].toString(),owner);
    check(!row.isEmpty()&&row["ownerProjectRoute"].isObject()&&row["ownerProjectRoute"]==H::ownerRouteCertificate(preview,owner),"explicit fresh owner record and native project certificate");
    const auto pid=preview["project"].toString();
    db.transaction([&]{db.put("chat/"+pid,owner,row);H::freeze(db,preview,owner);});
    const auto queue=H::createQueue(db,pid,owner,preview,[]{return true;});
    check(!queue.isEmpty(),"real Store native/StageA queue create");
    db.transaction([&]{auto linked=row;linked["sourceUnderstandingQueue"]=queue;db.put("chat/"+pid,owner,linked);
        H::rememberLinked(db,pid,owner,queue,preview,[]{return true;});});
    return queue;
}
void job(Store&db,const QJsonObject&preview,const QString&owner,const QString&queue,const QString&id){
    const auto pid=preview["project"].toString();
    auto row=db.get("chat/"+pid,owner);row["status"]="running";db.put("chat/"+pid,owner,row);
    const QJsonObject j{{"id",id},{"projectId",pid},{"scope",pid},{"messageId",owner},{"status","running"},{"stage","analyze"},
        {H::ownerField,H::version},{H::proofField,row[H::proofField]},{"sourceUnderstandingQueue",queue},{"ownerProjectRoute",row["ownerProjectRoute"]},
        {"prompt",row["text"]},{"analysisOnly",true},{"adviceOnly",true},{"analysisRequest",row["analysisRequest"]},
        {"analysisAssetId","A"},{"connectionId","CID"},{"requestedModel","fixture"},{"wantsExport",false},{"requiresTimelineEdit",false},
        {"commands",QJsonArray{}}};
    db.put("jobs",id,j);db.put("jobHeads",id,j);
}
H::StageProof stage(int duration,const std::function<bool()>&live){
    return {hex('a'),hex('a'),"fixture-signature","fixture-stamp","staged-signature","staged-stamp",123,123,report(duration),pins(),live};
}
void commitFirst(Store&db,L::Session&s,const H::WorkerAdmission&a,const C::Lease&lease){
    const auto plan=s.activePlan();
    check(!plan.isEmpty()&&s.phase(lease,"visual")&&s.phase(lease,"fusion"),"exact first visual phases");
    QJsonArray frames;qsizetype n=0;
    for(auto v:plan["sampling"].toObject()["samples"].toArray()){
        auto row=v.toObject();const auto at=row["sampleMs"];
        row["visualProvider"]="fixture-vision";
        row["visualObservation"]=QJsonObject{{"frameId",QString("f%1").arg(n++)},{"scene","synthetic visual fixture"},
            {"events",QJsonArray{}},{"visibleText",QJsonArray{}}};
        row["visualSampleIdentity"]=QJsonObject{{"jpegSha256",hex('d')},{"timestamp",QJsonObject{{"status","exact"},
            {"pts",at},{"timeBaseNumerator",1},{"timeBaseDenominator",1000}}}};
        frames.append(row);
    }
    const QJsonObject raw{{"visualEvidenceVersion",1},{"segments",frames},{"audio",QJsonObject{{"status","no_audio_track"},{"speech",QJsonArray{}}}}};
    const QJsonArray ranges{C::span({plan["startMs"].toInteger(),plan["endMs"].toInteger()})};
    const auto ref=SourceAnalysis::save(db,a.source.digest,ranges,raw,"native-boundary-test/"+lease.token,"fixture",false,false);
    U::Grant g{a.owner.permit.project,a.owner.permit.owner,a.source.asset,a.source.digest,a.profile,ranges,{ref},a.source.current};
    const auto chunk=U::publish(db,g,ref,ranges.first().toObject());
    const C::ProducerProof p{ref,chunk,C::hash(plan),hex('e'),{},lease.token,a.source.digest,C::hash(a.profile),
        a.source.configurationFingerprint,a.source.current};
    check(!chunk.isEmpty()&&s.commit(lease,p),"synthetic Store exact first receipt (not actual helper)");
}
}
int main(int argc,char**argv){
    QCoreApplication app(argc,argv);QTemporaryDir dir;
    try{
        check(dir.isValid()&&!H::enabled(),"private fixture default OFF");
        qputenv("ANTCUT_LONG_SOURCE_RECOGNITION_ENABLE","1");
        check(!H::enabled(),"StageA flag alone not native host authority");
        qputenv("ANTCUT_LONG_SOURCE_NATIVE_B1_ENABLE","1");
        Store db(dir.path());auto d=doc("P",65000);db.saveDocument(d);db.put("connections","CID",config());
        const auto inv=inventory(d),preview=H::prepare(db,"P","CID","fixture",inv,"TOKEN1");
        check(!preview.isEmpty()&&preview["counts"].toObject()["chunks"]==3&&preview["counts"].toObject()["samplePoints"]==13,
            "65s explicit three partitions");
        const auto view=H::consentView(preview);
        check(view.value("visualOnly").toBool()&&view.value("noAudioTrackRequired").toBool()&&
            !view.contains("inventory")&&!view.contains("route")&&view.value("worstCasePosts").toInt()==10,"UI exact bounded visible policy only");
        auto changed=preview;changed["token"]="TOKEN2";
        check(H::ownerRecord(preview,changed,"TOKEN1","O1").isEmpty(),"stale prepare/confirm rejected");
        auto newer=inv;auto entry=inv["A"].toObject();entry["stamp"]="changed";newer["A"]=entry;
        check(H::prepare(db,"P","CID","fixture",newer,"TOKEN1")!=preview,"actual host physical stamp recheck matters");
        const auto queue=create(db,preview,"O1");job(db,preview,"O1",queue,"J1");
        check(H::prepare(db,"P","CID","fixture",inv,"OTHER").isEmpty(),"active long queue cannot mint parallel UI authorization");
        bool ownerLive=true,held=true;
        auto proof=stage(65000,[&]{return held;});
        check(H::profile(report(65000,true),pins(),preview["consent"].toObject(),hex('a'),65000).isEmpty(),"audio track unsupported");
        check(H::profile(report(65000,false,true),pins(),preview["consent"].toObject(),hex('a'),65000).isEmpty(),"attached picture unsupported");
        check(H::profile(report(65000,false,false,true),pins(),preview["consent"].toObject(),hex('a'),65000).isEmpty(),"nonzero origin unsupported");
        auto multi=proof.report;auto streams=multi["streams"].toArray();auto extra=streams.first().toObject();
        extra["index"]=2;streams.append(extra);multi["streams"]=streams;
        check(H::profile(multi,pins(),preview["consent"].toObject(),hex('a'),65000).isEmpty(),"multiple video streams unsupported");
        auto invalidProbe=pins();invalidProbe["probe"]=hex('f');
        check(H::profile(proof.report,invalidProbe,preview["consent"].toObject(),hex('a'),65000).isEmpty(),"actual probe binary identity mismatch");
        const auto originalJob=db.get("jobs","J1");auto missingMarker=originalJob;missingMarker.remove(H::ownerField);db.put("jobs","J1",missingMarker);
        check(!H::admitWorker(db,"J1","P","O1",queue,"A",preview,proof,[&]{return ownerLive;}),"legacy/generic job cannot borrow native long grant");
        db.put("jobs","J1",originalJob);
        auto missingRoute=originalJob;missingRoute.remove("ownerProjectRoute");db.put("jobs","J1",missingRoute);
        check(!H::admitWorker(db,"J1","P","O1",queue,"A",preview,proof,[&]{return ownerLive;}),"missing native job route denied");
        db.put("jobs","J1",originalJob);
        const auto originalOwner=db.get("chat/P","O1");auto shiftedRoute=originalOwner;
        auto routeProof=shiftedRoute.value("ownerProjectRoute").toObject();routeProof["targetRevision"]=8;shiftedRoute["ownerProjectRoute"]=routeProof;
        db.put("chat/P","O1",shiftedRoute);
        check(H::ownerPreview(db,"P","O1").isEmpty()&&!H::admitWorker(db,"J1","P","O1",queue,"A",preview,proof,[&]{return ownerLive;}),"mutated owner project certificate denied");
        db.put("chat/P","O1",originalOwner);
        auto admission=H::admitWorker(db,"J1","P","O1",queue,"A",preview,proof,[&]{return ownerLive;});
        check(admission&&admission->profile["audioStream"].isNull(),"independently reconstructed no-audio profile");
        H::FinalProof post{proof.originalSha,proof.stagedSha,proof.signature,proof.stamp,proof.stagedSignature,
            proof.stagedStamp,proof.originalBytes,proof.stagedBytes,proof.runtimePins,[&]{return held;}};
        check(H::finalProofCurrent(proof,post),"fresh post source/staged/runtime bytes must match");
        auto stalePost=post;stalePost.stagedSha=hex('f');check(!H::finalProofCurrent(proof,stalePost),"post-stage SHA drift denied");
        stalePost=post;stalePost.runtimePins["helper"]=hex('f');check(!H::finalProofCurrent(proof,stalePost),"post runtime bytes drift denied");
        auto invalid=proof;invalid.stagedSha=hex('f');
        check(!H::admitWorker(db,"J1","P","O1",queue,"A",preview,invalid,[&]{return ownerLive;}),"staged byte drift denied");
        L::Session run;
        check(run.admit(db,queue,admission->owner,admission->source,admission->profile,admission->generation)&&run.nextOrdinal()==0,"actual Store exact owner session");
        const auto first=run.reserve(0);check(bool(first),"first lease, debit before visual");commitFirst(db,run,*admission,first);
        auto progress=H::progress(db,"P","CID","fixture"),c=progress.value("counts").toMap();
        check(c.value("complete").toInt()==1&&c.value("queued").toInt()==2&&progress.value("capturedPoints").toInt()==6&&
            progress.value("freshness").toString()=="recorded_not_rechecked","recorded exact chunks/sample points, not fact certainty");
        const auto second=run.reserve(1);check(bool(second),"second lease");
        held=false;check(!run.phase(second,"visual"),"native held source drift stops visual phase");held=true;
        check(C::recoverCold(db,queue,C::state(db,queue)["generation"].toInteger(-1)),"cold recovery simulated");
        auto old=db.get("jobs","J1");old["status"]="cancelled";db.put("jobs","J1",old);
        auto owner=db.get("chat/P","O1");owner["status"]="stopped";db.put("chat/P","O1",owner);
        check(!H::admitWorker(db,"J1","P","O1",queue,"A",preview,proof,[&]{return ownerLive;}),"cold old native worker denied");
        // Real Store persistence of the exact field written by activateProject.
        auto reopened=d;reopened["openedAt"]="2026-12-11T08:50:00.000Z";db.saveDocument(reopened);
        auto legacyPreview=preview;legacyPreview.remove("historicalDocumentHash");
        check(H::historicalDocumentCurrent(legacyPreview,d)&&!H::historicalDocumentCurrent(legacyPreview,reopened),
            "legacy proof only has exact full snapshot fallback");
        check(!H::ownerPermit(db,"P","O1",preview,[]{return true;}).permit.current(),
            "historical open never reauthorizes old live permit");
        auto changedDoc=reopened;changedDoc["name"]="unexpected same revision content change";db.saveDocument(changedDoc);
        check(H::progress(db,"P","CID","fixture").value("status").toString()=="stale"&&
            H::prepare(db,"P","CID","fixture",inv,"TOKEN2",queue).isEmpty(),"paused same-revision content drift denied");
        db.saveDocument(reopened);
        const auto sealedOwner=db.get(H::proofSpace,"P/O1");auto tamperedOwner=sealedOwner;
        auto tamperedPreview=tamperedOwner["preview"].toObject();tamperedPreview["historicalDocumentHash"]=hex('f');
        tamperedOwner["preview"]=tamperedPreview;db.put(H::proofSpace,"P/O1",tamperedOwner);
        check(H::ownerPreview(db,"P","O1").isEmpty()&&
            H::progress(db,"P","CID","fixture").value("status").toString()=="stale"&&
            H::prepare(db,"P","CID","fixture",inv,"TOKEN2",queue).isEmpty(),
            "unsealed historical hash tamper cannot authorize passive progress or resume");
        db.put(H::proofSpace,"P/O1",sealedOwner);
        progress=H::progress(db,"P","CID","fixture");c=progress.value("counts").toMap();
        check(c.value("complete").toInt()==1&&c.value("interrupted").toInt()==1&&c.value("queued").toInt()==1&&
            progress.value("postBudgetConsumed").toInt()==8&&progress.value("canResume").toBool(),"partial recorded and no refund");
        check(H::prepare(db,"P","CID","fixture",newer,"TOKEN2",queue).isEmpty(),"resume source stamp changed");
        const auto next=H::prepare(db,"P","CID","fixture",inv,"TOKEN2",queue);
        check(!next.isEmpty()&&next["resume"].toObject()["queueId"]==queue,"new exact owner resume preview");
        check(create(db,next,"O2")==queue,"same original long envelope, new native owner");job(db,next,"O2",queue,"J2");
        auto resumed=H::admitWorker(db,"J2","P","O2",queue,"A",next,proof,[&]{return ownerLive;});
        L::Session newRun;check(resumed&&newRun.admit(db,queue,resumed->owner,resumed->source,resumed->profile,resumed->generation)&&
            newRun.nextOrdinal()==1&&!newRun.reserve(0),"resume only exact missing ordinal");
        ownerLive=false;check(!newRun.reserve(1),"native job/epoch stale");ownerLive=true;
        auto route=config();route["endpoint"]="https://changed.invalid/v1";db.put("connections","CID",route);
        check(!newRun.reserve(1)&&H::progress(db,"P","CID","fixture").value("status").toString()=="stale","actual route drift");
        db.put("connections","CID",config());
        auto longDoc=doc("P2",610000);db.saveDocument(longDoc);
        const auto longPreview=H::prepare(db,"P2","CID","fixture",inventory(longDoc),"LONG");
        check(!longPreview.isEmpty()&&longPreview["counts"].toObject()["chunks"]==21,"explicit bounded >600s plan accepted");
        check(!H::admitWorker(db,"J2","P2","O2",queue,"A",next,proof,[]{return true;}),"same-byte foreign project denied");
        auto tooLong=doc("P3",660001);db.saveDocument(tooLong);
        check(H::prepare(db,"P3","CID","fixture",inventory(tooLong),"TOO").isEmpty(),"B1 duration cap not silently increased");
        std::puts("native long boundary synthetic Store fixture passed");return 0;
    }catch(const std::exception&e){std::fprintf(stderr,"%s\n",e.what());return 1;}
}
