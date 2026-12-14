// Native Studio/actual local staged video and real helper JPEG loopback
// qualification. Media is independently generated synthetic only. No
// real user media, online provider, or fabricated native receipts.
#define main long_source_existing_fixture_main
#include "source_understanding_host_actual.cpp"
#undef main
#include "longsourcerecognitionhost.h"
#include "core/connectionkeys.h"
#include "core/diagnostics.h"
#include "sourceunderstandingplanproof.h"
#include <QProcess>
#include <QFile>
#include <QDir>
#include <QDirIterator>
#include <QCryptographicHash>
#include <cmath>
#include <numeric>
#include <algorithm>
#include <limits>
#include <exception>
namespace H=LongSourceNativeHost;
namespace C=SourceUnderstandingCatalog;
namespace {
int captureOrdinal=0;
bool noFixtureCredential(const QByteArray&bytes){
    const auto lower=bytes.toLower();
    return !lower.contains("synthetic-loopback-fixture-")&&!lower.contains("authorization: bearer ")&&
        !lower.contains("\"authorization\":\"bearer ")&&!lower.contains("\"authorization\": \"bearer ");
}
bool cleanFixtureEvidence(const QString&root,const QString&capture){
    // Scan the whole SQLite file and sidecars, including otherwise unlisted
    // tables/history; the existing private credential file is excluded.
    for(const auto&suffix:QStringList{"","-wal","-shm","-journal"}){
        QFile db(QDir(root).filePath("library.sqlite3"+suffix));
        if(!db.exists())continue;
        if(!db.open(QIODevice::ReadOnly)||!noFixtureCredential(db.readAll())||db.error()!=QFileDevice::NoError)return false;
    }
    QDirIterator i(capture,QDir::Files|QDir::Hidden,QDirIterator::Subdirectories);
    while(i.hasNext()){
        QFile file(i.next());if(!file.open(QIODevice::ReadOnly)||!noFixtureCredential(file.readAll())||file.error()!=QFileDevice::NoError)return false;
    }
    return true;
}
bool actualDiagnosticLogPresent(const QString&logRoot){
    const QDir folder(logRoot);
    const auto logs=folder.entryInfoList({"AntCut-*.log"},QDir::Files|QDir::NoSymLinks);
    if(logs.isEmpty())return false;
    bool projectEvent=false;
    for(const auto&entry:logs){
        QFile f(entry.absoluteFilePath());if(!f.open(QIODevice::ReadOnly)||f.size()<=0)return false;
        while(!f.atEnd()){
            const auto row=QJsonDocument::fromJson(f.readLine()).object();
            if(row.value("event")=="project.opened")projectEvent=true;
            if(row.isEmpty())return false;
        }
        if(f.error()!=QFileDevice::NoError)return false;
    }
    return projectEvent;
}
void raw(const QString&label,const QJsonObject&body){
    const auto root=qEnvironmentVariable("ANTCUT_LONG_NATIVE_CAPTURE");
    QFile out(QDir(root).filePath(QString("%1-%2.json").arg(++captureOrdinal,3,10,QChar('0')).arg(label)));
    const auto bytes=QJsonDocument(body).toJson(QJsonDocument::Indented);
    require(noFixtureCredential(bytes),"fixture credential excluded from raw evidence");
    require(out.open(QIODevice::WriteOnly|QIODevice::NewOnly)&&out.write(bytes)==bytes.size()&&out.flush(),"preserve private actual evidence");
}
QString sourceVideo(const QTemporaryDir&tmp,const QString&mode){
    const auto out=tmp.filePath("synthetic-"+mode+".mp4"),ffmpeg=AudioTiming::executable("ffmpeg");
#ifdef Q_OS_WIN
    constexpr auto encoder="libopenh264";
#else
    constexpr auto encoder="libx264";
#endif
    QStringList args{"-nostdin","-v","error","-filter_complex_threads","1"};
    if(mode=="long"){
        // Distinct rates with actual independent ffprobe frame timestamps.
        args+=QStringList{"-f","lavfi","-i","color=blue:s=160x90:r=1:d=300",
            "-f","lavfi","-i","color=red:s=160x90:r=2:d=310",
            "-filter_complex","[0:v][1:v]concat=n=2:v=1:a=0[v]","-map","[v]"};
    }else if(mode=="audio"){
        args+=QStringList{"-f","lavfi","-i","color=blue:s=160x90:r=2:d=65",
            "-f","lavfi","-i","sine=frequency=440:sample_rate=48000:duration=65","-map","0:v:0","-map","1:a:0","-c:a","aac"};
    }else{
        args+=QStringList{"-f","lavfi","-i","color=blue:s=160x90:r=2:d=30",
            "-f","lavfi","-i","color=red:s=160x90:r=2:d=30",
            "-f","lavfi","-i","color=green:s=160x90:r=2:d=5",
            "-filter_complex","[0:v][1:v][2:v]concat=n=3:v=1:a=0[v]","-map","[v]"};
    }
    args+=QStringList{"-fps_mode","vfr","-threads","1","-c:v",encoder,"-pix_fmt","yuv420p",out};
    require(!ffmpeg.isEmpty()&&QProcess::execute(ffmpeg,args)==0,"actual independent synthetic video generation");
    return QFileInfo(out).canonicalFilePath();
}
// Reduce exact integer ticks * numerator / denominator before multiplication.
// Checked qint64 is portable to MSVC; fail closed on unrepresentable fixtures.
using Rational=QPair<qint64,qint64>;
using PtsInventory=QHash<qint64,Rational>;
Rational rational(qint64 ticks,qint64 num,qint64 den){
    require(ticks>=0&&num>0&&den>0,"nonnegative actual rational timestamp");
    auto g=std::gcd(ticks,den);ticks/=g;den/=g;
    g=std::gcd(num,den);num/=g;den/=g;
    require(ticks<=std::numeric_limits<qint64>::max()/num,"exact rational overflow");
    return {ticks*num,den};
}
qint64 pointMs(const Rational&r){
    require(r.first<=std::numeric_limits<qint64>::max()/1000,"actual PTS ms overflow");
    return r.first*1000/r.second;
}
bool exactSample(const QJsonObject&t,qint64 at,const PtsInventory&pts){
    qint64 tick,n,d,epoch=0;
    constexpr qint64 bound=9007199254740991LL;
    if(t.value("status")!="exact"||!C::n(t.value("pts"),tick,bound)||
       !C::n(t.value("timeBaseNumerator"),n,bound)||!n||
       !C::n(t.value("timeBaseDenominator"),d,bound)||!d||
       (t.contains("epoch")&&(!C::n(t.value("epoch"),epoch,bound)||epoch))||!pts.contains(at))return false;
    return rational(tick,n,d)==pts.value(at);
}
PtsInventory independentPts(const QString&path,bool expectVfr){
    QProcess probe;
    probe.start(AudioTiming::executable("ffprobe"),{"-v","error","-select_streams","v:0","-show_frames","-show_streams",
        "-show_entries","frame=best_effort_timestamp:stream=time_base","-of","json",path});
    require(probe.waitForFinished(30000)&&probe.exitStatus()==QProcess::NormalExit&&probe.exitCode()==0,"actual independent source PTS inventory");
    const auto bytes=probe.readAllStandardOutput();
    const auto obj=QJsonDocument::fromJson(bytes).object();
    const auto frames=obj.value("frames").toArray(),streams=obj.value("streams").toArray();
    raw("independent-probe-raw",obj);
    require(streams.size()==1,"one independently probed video stream");
    const auto base=streams.at(0).toObject().value("time_base").toString().split('/');
    bool nOk=false,dOk=false;require(base.size()==2,"actual ffprobe rational timebase");
    const auto num=base.at(0).toLongLong(&nOk),den=base.at(1).toLongLong(&dOk);
    require(nOk&&dOk&&num>0&&den>0,"positive actual ffprobe timebase");
    PtsInventory seen;QSet<qint64> deltas;qint64 previous=-1,priorTick=-1;
    QJsonArray points;
    for(auto v:frames){
        const auto t=v.toObject().value("best_effort_timestamp");qint64 tick=-1;
        require(C::n(t,tick,9007199254740991LL)&&tick>priorTick,"actual monotonic integer frame timestamp");
        const auto r=rational(tick,num,den);const auto ms=pointMs(r);
        require(ms>previous,"unique fixture sample ms index");
        if(priorTick>=0)deltas.insert(tick-priorTick);seen.insert(ms,r);previous=ms;priorTick=tick;
        points.append(QJsonObject{{"sampleMs",ms},{"pts",tick},{"reducedNumerator",r.first},{"reducedDenominator",r.second}});
    }
    QJsonArray deltaRows;for(auto n:deltas)deltaRows.append(n);
    raw("independent-pts",{{"frames",frames.size()},{"actualPoints",points},{"timeBaseNumerator",num},{"timeBaseDenominator",den},{"deltasTicks",deltaRows}});
    require(!seen.isEmpty()&&seen.value(0)==Rational{0,1}&&(!expectVfr||deltas.size()>1),"actual zero-origin PTS and rational VFR if requested");
    // Oracle positive nonzero cross-timescale equality and negative same-ms alias.
    const PtsInventory halfSecond{{500,Rational{1,2}}};
    require(exactSample({{"status","exact"},{"pts",45000},{"timeBaseNumerator",1},{"timeBaseDenominator",90000}},500,halfSecond)&&
        !exactSample({{"status","exact"},{"pts",45001},{"timeBaseNumerator",1},{"timeBaseDenominator",90000}},500,halfSecond)&&
        exactSample({{"status","exact"},{"pts",0},{"timeBaseNumerator",1},{"timeBaseDenominator",90000}},0,seen)&&
        !exactSample({{"status","exact"},{"pts",1},{"timeBaseNumerator",1},{"timeBaseDenominator",90000}},0,seen),
        "exact rational comparison rejects same-floor-ms alias");
    return seen;
}
QString markedJob(Store&db,const QString&pid,const QSet<QString>&before){
    QString id;
    wait([&]{for(auto v:db.list("jobs")){
        const auto j=v.toObject();const auto key=j.value("id").toString();
        if(!before.contains(key)&&j.value("projectId")==pid&&j.value(H::ownerField)==H::version){id=key;return true;}
    }return false;},"new actual long native job");
    return id;
}
QString start(Studio&s,Store&db,const QString&pid,bool resume){
    const auto ownerCount=[&]{int n=0;for(auto v:db.list("chat/"+pid))if(v.toObject()["role"]=="user"&&v.toObject()[H::ownerField]==H::version)++n;return n;};
    const auto oldOwners=ownerCount();const auto before=jobIds(db);s.prepareLongSourceRecognition(resume?"resume":"start");
    wait([&]{const auto state=s.longSourceNativeConsent().value("state").toString();return state=="ready"||state=="stale";},"actual native physical consent");
    const auto consent=s.longSourceNativeConsent();
    raw("owner-preview",QJsonObject::fromVariantMap(consent));
    require(consent.value("state").toString()=="ready"&&consent.value("visualOnly").toBool()&&
        consent.value("noAudioTrackRequired").toBool(),"explicit native visual-only owner consent");
    const auto token=consent.value("token").toString();s.confirmLongSourceRecognition(token);
    s.confirmLongSourceRecognition(token); // duplicate consumed token cannot mint a second owner
    const auto id=markedJob(db,pid,before);
    const auto nativeJob=db.get("jobs",id),owner=db.get("chat/"+pid,nativeJob.value("messageId").toString());
    const auto ownerRoute=owner.value("ownerProjectRoute").toObject();
    raw("owner-consumption",{{"before",oldOwners},{"after",ownerCount()},{"job",nativeJob},{"ownerProjectRoute",ownerRoute}});
    require(nativeJob.value("commands").isArray()&&nativeJob.value("commands").toArray().isEmpty()&&
        nativeJob.value("manager")==false&&nativeJob.value("batch")==false&&nativeJob.value("analysisOnly")==true&&
        nativeJob.value("adviceOnly")==true&&nativeJob.value("wantsExport")==false&&nativeJob.value("requiresTimelineEdit")==false&&
        nativeJob.value("attachments").isArray()&&nativeJob.value("attachments").toArray().isEmpty()&&
        nativeJob.value("sourcePaths").isArray()&&nativeJob.value("sourcePaths").toArray().isEmpty()&&
        !ownerRoute.isEmpty()&&nativeJob.value("ownerProjectRoute")==ownerRoute&&ProjectRoute::jobValid(db,nativeJob)&&
        ownerRoute.value("origin")==pid&&ownerRoute.value("target")==pid&&ownerRoute.value("turnId")==nativeJob.value("messageId")&&
        !db.hasRoundEdits(pid,id),"native builder generated strict empty-command/no-write job and active project route");
    require(ownerCount()==oldOwners+1,"one native owner after duplicate confirmation");return id;
}
QString assetId(Store&db,const QString&pid,const QString&path){
    QString id;
    wait([&]{const auto d=db.get("documents",pid);for(auto v:d["assets"].toArray()){
        const auto row=v.toObject();if(QFileInfo(row["path"].toString()).canonicalFilePath()==path&&C::fingerprint(row["contentId"].toString())){
            id=row["id"].toString();return true;}
    }return false;},"actual native imported asset digest");
    return id;
}
QString colorAt(const QString&mode,qint64 at){
    return mode=="long"?(at<300000?QString("blue"):QString("red")):
        at<30000?QString("blue"):at<60000?QString("red"):QString("green");
}
void respond(Endpoint&ep,const QString&mode,Store&db,const QString&job,const QString&digest,const QString&path,
             const PtsInventory&pts,const QString&queue,const QString&aid,int minOrdinal,QHash<qint64,QString>&jpegDigests){
    require(ep.pending&&ep.imageCount>0&&ep.lastImages.size()==ep.imageCount,"actual JPEG response fixture");
    const auto j=db.get("jobs",job);const int ordinal=j["longSourceNativeOrdinal"].toInt(-1);
    const auto chunks=C::item(C::state(db,queue),aid)["chunks"].toArray();
    if(ordinal<0||ordinal>=chunks.size())raw("invalid-ordinal",{{"job",j},{"chunks",chunks},{"wirePlan",ep.lastPlan}});
    require(ordinal>=0&&ordinal<chunks.size(),"actual admitted ordinal");
    const auto chunk=chunks.at(ordinal).toObject();
    const auto plan=chunk["plan"].toObject();const auto frames=ep.lastPlan["frames"].toArray();
    raw("actual-visual-request",{{"ordinal",ordinal},{"job",job},{"activeChunk",chunk},{"wirePlan",ep.lastPlan},{"postCount",ep.models.size()}});
    require(ordinal>=minOrdinal&&chunk["state"]=="running"&&j["longSourceNativeStage"]=="visual"&&
        frames.size()==ep.imageCount&&ep.textCount==1&&ep.lastPlan.size()==1&&
        !ep.lastRaw.contains(digest.toUtf8())&&!ep.lastRaw.contains(path.toUtf8()),"exact active scope and no source identifier egress");
    // Independently decode the actual provider-wire JPEG bytes and bind
    // their SHA to exact captured sample times for later receipt verification.
    QList<QByteArray> jpeg;
    const auto messages=QJsonDocument::fromJson(ep.lastRaw).object()["messages"].toArray();
    if(!messages.isEmpty())for(auto part:messages.last().toObject()["content"].toArray()){
        const auto item=part.toObject();if(item["type"]!="image_url")continue;
        const auto uri=item["image_url"].toObject()["url"].toString().toLatin1();
        jpeg.append(QByteArray::fromBase64(uri.mid(uri.indexOf(',')+1)));
    }
    require(jpeg.size()==frames.size(),"actual wire JPEG count");
    QJsonArray observations,actualDigests;
    for(qsizetype i=0;i<frames.size();++i){
        const auto f=frames.at(i).toObject();const auto at=f["sampleMs"].toInteger(-1);
        require(f["startMs"].toInteger()>=plan["startMs"].toInteger()&&f["endMs"].toInteger()<=plan["endMs"].toInteger()&&
            at>=f["startMs"].toInteger()&&at<f["endMs"].toInteger()&&pts.contains(at),"actual frame sample lies on independent real source PTS");
        const auto color=colorAt(mode,at);const auto img=ep.lastImages.at(i);require(!img.isNull(),"actual decoded JPEG");
        const auto p=img.pixelColor(img.width()/2,img.height()/2);
        const bool match=color=="blue"?p.blue()>p.red()+55&&p.blue()>p.green()+55:
            color=="red"?p.red()>p.blue()+55&&p.red()>p.green()+55:p.green()>p.red()+45&&p.green()>p.blue()+45;
        require(match,"actual source visual color at declared sample point");
        const auto actual=QString::fromLatin1(QCryptographicHash::hash(jpeg.at(i),QCryptographicHash::Sha256).toHex());
        require(C::fingerprint(actual),"actual wire JPEG SHA");jpegDigests[at]=actual;
        actualDigests.append(QJsonObject{{"sampleMs",at},{"jpegSha256",actual}});
        observations.append(QJsonObject{{"frameId",f["frameId"]},{"scene",color+" frame"},{"events",QJsonArray{}},{"visibleText",QJsonArray{}}});
    }
    raw("actual-wire-jpeg-digests",{{"ordinal",ordinal},{"rows",actualDigests}});
    ep.answer(3,0,QString::fromUtf8(QJsonDocument(QJsonObject{{"frames",observations}}).toJson(QJsonDocument::Compact)));
}
void verifyReceipts(Store&db,const QString&queue,const QString&aid,const PtsInventory&pts,int expected,const QString&digest,const QHash<qint64,QString>&jpegDigests){
    const auto item=C::item(C::state(db,queue),aid),cat=db.get(C::catalogSpace,item["catalogKey"].toString());
    const auto pointers=cat["pointers"].toArray(),chunks=item["chunks"].toArray();
    raw("actual-catalogue",{{"item",item},{"catalog",cat},{"expectedChunks",expected}});
    require(pointers.size()==expected&&chunks.size()==expected&&C::pointersValid(pointers)&&item["state"]=="complete"&&
        item["digest"]==digest&&item["profile"].toObject()["audioStream"].isNull(),"actual exact all chunk receipt pointers");
    qint64 next=0;int captured=0;
    for(qsizetype i=0;i<chunks.size();++i){
        const auto c=chunks.at(i).toObject(),p=pointers.at(i).toObject(),plan=c["plan"].toObject();
        const auto r=C::verifiedReceipt(db,c["receiptId"].toString(),cat,plan),rawData=db.get(SourceAnalysis::dataSpace,r["rawRef"].toString());
        raw("actual-receipt",{{"chunk",c},{"receipt",r},{"rawObservations",rawData}});
        require(!r.isEmpty()&&p["receiptId"]==c["receiptId"]&&plan["startMs"]==next&&
            r["coverage"].toObject()["processingStatus"]=="complete"&&rawData["audio"].toObject()["status"]=="no_audio_track",
            "actual raw/derived/receipt exact half-open processing");
        next=plan["endMs"].toInteger();
        for(auto value:rawData["segments"].toArray()){
            const auto f=value.toObject(),identity=f["visualSampleIdentity"].toObject(),ts=identity["timestamp"].toObject();
            const auto at=f["sampleMs"].toInteger(-1);
            require(exactSample(ts,at,pts)&&MultimodalEvidence::frameDigest(identity["jpegSha256"])&&pts.contains(at)&&
                jpegDigests.contains(at)&&identity["jpegSha256"]==jpegDigests.value(at)&&
                at>=plan["startMs"].toInteger()&&at<plan["endMs"].toInteger(),"actual PTS/JPEG identity in selected chunk");
            ++captured;
        }
    }
    require(captured>0,"actual sampled observations");
}
}
int main(int argc,char**argv){
    QGuiApplication app(argc,argv);app.setQuitOnLastWindowClosed(false);
    try{
        require(!H::enabled(),"native long default disabled before fixture opt-in");
        qputenv("ANTCUT_LONG_SOURCE_RECOGNITION_ENABLE","1");qputenv("ANTCUT_LONG_SOURCE_NATIVE_B1_ENABLE","1");
        qputenv("ANTCUT_SOURCE_UNDERSTANDING_ENABLE","1");
        const auto requested=app.arguments().value(1,"short");
        const bool rangeMode=requested=="range";
        const auto mode=rangeMode?QString("long"):requested;
        qunsetenv("ANTCUT_LONG_SOURCE_RANGE_READ_ENABLE");
        require(QStringList{"short","long","audio","credentials","credentials_aba","route_aba","connection_aba","project_aba"}.contains(mode),"explicit fixture mode");
        const auto capture=qEnvironmentVariable("ANTCUT_LONG_NATIVE_CAPTURE");
        require(!capture.isEmpty()&&QFileInfo(capture).isDir()&&QDir(capture).entryList(QDir::AllEntries|QDir::NoDotAndDotDot).isEmpty(),"fresh private actual capture");
        require(QDir(capture).mkdir("visual-wire"),"fresh raw actual helper wire");
        qputenv("ANTCUT_SOURCE_UNDERSTANDING_CAPTURE",QDir(capture).filePath("visual-wire").toUtf8());
        QTemporaryDir tmp;require(tmp.isValid(),"isolated synthetic fixture");
        const auto root=tmp.filePath("library"),logRoot=QDir(capture).filePath("diagnostics");
        require(QDir(capture).mkdir("diagnostics"),"fresh isolated actual diagnostic directory");
        std::exception_ptr fixtureFailure;
        int result=1;
        {
            Diagnostics::Session diagnostics(logRoot);
            try{result=[&]()->int{
        const auto path=sourceVideo(tmp,mode),digest=sha(path);
        const bool credentialMode=mode=="credentials"||mode=="credentials_aba"||mode=="route_aba";
        // Synthetic key namespace is the fresh isolated library only.
        struct FixtureKeyCleanup {QString root;~FixtureKeyCleanup(){try{if(!root.isEmpty())ConnectionKeys::remove(root,"long-loopback");}catch(...){}}};
        FixtureKeyCleanup keyCleanup{credentialMode?root:QString{}};
        const auto pts=independentPts(path,mode=="long");
        Endpoint ep;ep.captureImages=true;QHash<qint64,QString> jpegDigests;
        QString pid,aid,queue,firstReceipt;QJsonObject original;
        {
            MediaEngine media;Studio s(root,&media);Store db(root);
            QVariantMap conn{{"id","long-loopback"},{"name","long-loopback"},{"kind","api"},{"model","image-model"},
                {"vision",true},{"visionModel","image-model"},{"visionAuto",false},{"endpoint",ep.url().section('?',0,0)}};
            if(credentialMode)conn["apiKey"]="synthetic-loopback-fixture-alpha";
            require(s.saveConnection(conn),s.error());
            s.newProject("synthetic long visual source");pid=s.projectId();
            s.importBinUrls({QUrl::fromLocalFile(path)});aid=assetId(db,pid,path);
            s.setActiveConnectionId("long-loopback");original=db.get("documents",pid);
            const auto imported=C::assetRow(original,aid);
            raw("actual-import",{{"asset",imported},{"expectedSha",digest}});
            require(imported["contentId"]==digest&&(mode!="long"||imported["durationMs"].toInteger()>600000),
                "actual imported source SHA and >600s fixture duration");
            if(mode=="connection_aba"||mode=="project_aba"){
                // Prepare a real second project/connection before capturing
                // the authority; its unrelated edit must not revoke A.
                auto alternate=conn;alternate["id"]="alternate-loopback";
                alternate["name"]="alternate-loopback";alternate.remove("apiKey");
                require(s.saveConnection(alternate),s.error());
                s.newProject("synthetic peer for native preview");const auto peer=s.projectId();
                require(!peer.isEmpty()&&peer!=pid,"actual distinct peer project");
                s.openProject(pid);s.setActiveConnectionId("long-loopback");
                require(s.projectId()==pid&&s.activeConnectionId()=="long-loopback","actual original active project/connection");
                const auto before=jobIds(db);
                const auto ownerCount=[&]{int n=0;for(auto v:db.list("chat/"+pid))if(v.toObject().value(H::ownerField)==H::version)++n;return n;};
                const int owners=ownerCount();
                s.prepareLongSourceRecognition("start");
                wait([&]{return s.longSourceNativeConsent().value("state").toString()=="ready";},"actual ABA preview ready");
                const auto token=s.longSourceNativeConsent().value("token").toString();
                require(!token.isEmpty(),"actual preview captured token");
                s.perform("rename",{{"projectId",peer},{"name","synthetic peer renamed independently"}});
                const bool unrelatedOk=db.get("documents",peer).value("name")=="synthetic peer renamed independently"&&
                    s.projectId()==pid&&s.longSourceNativeConsent().value("state").toString()=="ready"&&
                    s.longSourceNativeConsent().value("token").toString()==token;
                raw("unrelated-project-positive",{{"nativePeerRenamePreservedPreview",unrelatedOk}});
                require(unrelatedOk,"actual unrelated project edit preserves native preview");
                bool changed=false,restored=false;
                if(mode=="connection_aba"){
                    s.setActiveConnectionId("alternate-loopback");changed=s.activeConnectionId()=="alternate-loopback";
                    s.setActiveConnectionId("long-loopback");restored=s.activeConnectionId()=="long-loopback";
                }else{
                    s.openProject(peer);changed=s.projectId()==peer;
                    s.openProject(pid);restored=s.projectId()==pid&&s.activeConnectionId()=="long-loopback";
                }
                const bool stale=s.longSourceNativeConsent().value("state").toString()=="stale";
                s.confirmLongSourceRecognition(token);
                const bool noDispatch=jobIds(db)==before&&ownerCount()==owners&&ep.models.isEmpty()&&
                    db.get(H::pointerSpace,pid).isEmpty()&&db.get(H::pointerSpace,peer).isEmpty();
                raw("native-preview-aba",{{"authorityActuallyChanged",changed},{"authorityActuallyRestored",restored},
                    {"previewStale",stale},{"noOwnerJobPointerOrPost",noDispatch},{"unchangedSource",sha(path)==digest}});
                require(changed&&restored&&stale&&noDispatch&&sha(path)==digest,
                    "actual switch and restore cannot authorize old preview");
                return 0;
            }
            if(credentialMode){
                const auto route=SourceUnderstandingPlanProof::recognitionRoute(db.get("connections","long-loopback"),"image-model");
                const auto before=jobIds(db);
                s.prepareLongSourceRecognition("start");
                wait([&]{return s.longSourceNativeConsent().value("state").toString()=="ready";},"credential fixture initial preview");
                const auto previewToken=s.longSourceNativeConsent().value("token").toString();
                require(!previewToken.isEmpty(),"credential fixture token");
                // Same-key no-op and unrelated connection are not authority changes.
                require(s.saveConnection(conn),s.error());
                auto unrelated=conn;unrelated["id"]="unrelated-fixture";unrelated.remove("apiKey");
                require(s.saveConnection(unrelated),s.error());
                require(s.longSourceNativeConsent().value("state").toString()=="ready"&&
                    s.longSourceNativeConsent().value("token").toString()==previewToken,"unchanged/unrelated config preserves live preview");
                if(mode=="route_aba"){
                    require(s.selectChatModel("long-loopback","alternate-model",false),s.error());
                    require(s.editorModelChoices().value("long-loopback").toString()=="alternate-model","actual selected model changed");
                    require(s.selectChatModel("long-loopback","image-model",false),s.error());
                    require(s.editorModelChoices().value("long-loopback").toString()=="image-model","actual selected model restored");
                }else{
                    conn["apiKey"]="synthetic-loopback-fixture-beta";require(s.saveConnection(conn),s.error());
                    if(mode=="credentials_aba"){
                        conn["apiKey"]="synthetic-loopback-fixture-alpha";require(s.saveConnection(conn),s.error());
                    }
                }
                require(SourceUnderstandingPlanProof::recognitionRoute(db.get("connections","long-loopback"),"image-model")==route,
                        "actual same endpoint/model public route after mutation/restoration");
                s.confirmLongSourceRecognition(previewToken);
                wait([&]{return s.longSourceNativeConsent().value("state").toString()=="stale";},"stale credential preview rejected");
                raw("credential-preconfirm",{{"state",s.longSourceNativeConsent().value("state").toString()},{"jobCount",jobIds(db).size()},{"postCount",ep.models.size()}});
                require(jobIds(db)==before&&ep.models.isEmpty()&&db.get(H::pointerSpace,pid).isEmpty(),"changed credential cannot admit old confirmation");
                // Observe the actual Authorization header as a boolean only.
                // All same-helper requests must use the frozen alpha/beta key.
                const QByteArray expected=mode=="credentials"?"Bearer synthetic-loopback-fixture-beta":"Bearer synthetic-loopback-fixture-alpha";
                ep.authorizationCheck=[expected](const QByteArray&actual){return actual==expected;};
                ep.privateBodyCheck=noFixtureCredential;
                const auto active=start(s,db,pid,false);
                const auto activeQueue=db.get("jobs",active).value("sourceUnderstandingQueue").toString();
                wait([&]{
                    require(!terminal(db.get("jobs",active)),"actual credential control must reach pending visual POST");
                    return bool(ep.pending);
                },"actual credential control pending response",420000);
                const auto pre=C::state(db,activeQueue);
                raw("credential-before-return",{{"job",db.get("jobs",active)},{"queue",pre},{"postCount",ep.models.size()}});
                require(C::item(pre,aid).value("chunks").toArray().at(0).toObject().value("state")=="running"&&pre.value("usedRemotePosts")==4,
                        "actual first lease active prior to changed credentials");
                require(ep.authorizationMatches.size()==ep.models.size()&&std::all_of(ep.authorizationMatches.cbegin(),ep.authorizationMatches.cend(),[](bool ok){return ok;}),
                    "actual first helper request uses frozen fixture credential");
                if(mode=="route_aba"){
                    require(s.selectChatModel("long-loopback","alternate-model",false),s.error());
                    require(s.editorModelChoices().value("long-loopback").toString()=="alternate-model","actual pending route changed");
                    require(s.selectChatModel("long-loopback","image-model",false),s.error());
                    require(s.editorModelChoices().value("long-loopback").toString()=="image-model","actual pending route restored");
                }else{
                    conn["apiKey"]="synthetic-loopback-fixture-gamma";require(s.saveConnection(conn),s.error());
                    if(mode=="credentials_aba"){
                        conn["apiKey"]="synthetic-loopback-fixture-alpha";require(s.saveConnection(conn),s.error());
                    }
                }
                require(SourceUnderstandingPlanProof::recognitionRoute(db.get("connections","long-loopback"),"image-model")==route,
                        "same public route during actual in-flight mutation/restoration");
                const int posts=ep.models.size();
                respond(ep,mode,db,active,digest,path,pts,activeQueue,aid,0,jpegDigests);
                wait([&]{
                    const auto liveJob=db.get("jobs",active);
                    // Existing in-flight helper can drain additional requests
                    // within its reserved first ordinal; no new ordinal.
                    require(liveJob.value("longSourceNativeOrdinal")==0&&ep.models.size()<=4,
                        "revoked owner has no subsequent ordinal or unreserved POST");
                    if(ep.pending)respond(ep,mode,db,active,digest,path,pts,activeQueue,aid,0,jpegDigests);
                    return terminal(liveJob);
                },"credential/route mutation terminal after reply");
                const auto end=C::state(db,activeQueue),final=db.get("jobs",active);
                const auto durable=QJsonDocument(QJsonObject{{"job",final},{"queue",end},{"owner",db.get("chat/"+pid,final.value("messageId").toString())},
                    {"connection",db.get("connections","long-loopback")}}).toJson(QJsonDocument::Compact);
                require(!durable.contains("synthetic-loopback-fixture-")&&!ep.lastRaw.contains("synthetic-loopback-fixture-"),
                    "credentials absent from durable records and provider body");
                const auto item=C::item(end,aid);const auto chunks=item.value("chunks").toArray();
                QJsonArray auth;for(bool matched:ep.authorizationMatches)auth.append(matched);
                const bool headersOk=ep.authorizationMatches.size()==ep.models.size()&&std::all_of(ep.authorizationMatches.cbegin(),ep.authorizationMatches.cend(),[](bool ok){return ok;});
                raw("credential-after-return",{{"job",final},{"queue",end},{"firstPostCount",posts},{"totalPostCount",ep.models.size()},{"frozenAuthorizationBooleans",auth}});
                const bool evidenceClean=cleanFixtureEvidence(root,capture);
                raw("credential-evidence-scan",{{"allHeaderMatches",headersOk},{"wholeDatabaseAndNewEvidenceClean",evidenceClean}});
                require(headersOk&&evidenceClean,"all actual in-flight headers equal frozen fixture credential; no durable or evidence credential");
                require(final.value("status")!="completed"&&end.value("runAllowed")==false&&end.value("usedRemotePosts")==4&&
                    !chunks.isEmpty()&&chunks.at(0).toObject().value("receiptId").toString().isEmpty()&&
                    db.get("documents",pid)==original&&sha(path)==digest&&!db.hasRoundEdits(pid,active),
                    "revoked owner no receipt, no subsequent ordinal, no refund or timeline edit");
                return 0;
            }
            const auto j=start(s,db,pid,false);queue=db.get("jobs",j)["sourceUnderstandingQueue"].toString();
            require(C::fingerprint(queue),"actual native long queue identity");
            if(mode=="audio"){
                wait([&]{require(!ep.pending&&ep.models.isEmpty(),"unsupported audio must not POST");return terminal(db.get("jobs",j));},"unsupported actual audio stream");
                const auto state=C::state(db,queue);raw("unsupported-audio",{{"job",db.get("jobs",j)},{"queue",state}});
                require(C::item(state,aid)["state"]=="unsupported_stream"&&state["usedRemotePosts"]==0&&ep.models.isEmpty()&&
                    db.get("documents",pid)==original&&sha(path)==digest,"unsupported audio no false evidence/write");
                return 0;
            }
            if(mode=="short"){
                wait([&]{
                    const auto state=C::state(db,queue),item=C::item(state,aid);const auto chunks=item["chunks"].toArray();
                    if(chunks.size()==3&&chunks.at(0).toObject()["state"]=="complete"&&chunks.at(1).toObject()["state"]=="running"&&ep.pending){
                        firstReceipt=chunks.at(0).toObject()["receiptId"].toString();
                        raw("before-cancel",{{"job",db.get("jobs",j)},{"queue",state},{"postCount",ep.models.size()}});
                        return true;
                    }
                    if(ep.pending)respond(ep,mode,db,j,digest,path,pts,queue,aid,0,jpegDigests);
                    require(!terminal(db.get("jobs",j)),"must reach actual active second lease before cancel");
                    return false;
                },"actual first receipt then second request pending",420000);
                require(!firstReceipt.isEmpty(),"actual first committed receipt");s.stopLongSourceRecognition();
                if(ep.pending){ep.pending->disconnectFromHost();ep.pending=nullptr;}
                wait([&]{return terminal(db.get("jobs",j));},"actual cancellation terminal");
                const auto state=C::state(db,queue);
                raw("after-cancel",{{"job",db.get("jobs",j)},{"queue",state},{"postCount",ep.models.size()}});
                require(state["runAllowed"]==false&&state["usedRemotePosts"]==8&&
                    C::item(state,aid)["chunks"].toArray().at(0).toObject()["receiptId"]==firstReceipt&&
                    db.get("documents",pid)==original&&sha(path)==digest,"cancel preserves first receipt and consumes uncertain budget");
            }else{
                wait([&]{if(ep.pending)respond(ep,mode,db,j,digest,path,pts,queue,aid,0,jpegDigests);return terminal(db.get("jobs",j));},
                    "actual >600s variable-rate visual recognition",1200000);
                const auto final=db.get("jobs",j);raw("long-terminal",{{"job",final},{"queue",C::state(db,queue)},{"posts",ep.models.size()}});
                require(final["status"]=="completed"&&final["longSourceNativeStats"].toObject()["stagedCopies"]==1&&
                    db.get("documents",pid)==original&&sha(path)==digest&&!db.hasRoundEdits(pid,j),"actual one staged source, no edit");
                verifyReceipts(db,queue,aid,pts,21,digest,jpegDigests);
                if(!rangeMode)return 0;
                // Explicit operator queries against the actual 21 immutable
                // native long receipts. No source model or timeline action.
                s.queryLongSourceRange(aid,595000,608000);
                require(s.longSourceRangeView().isEmpty(),"range read default disabled");
                qputenv("ANTCUT_LONG_SOURCE_RANGE_READ_ENABLE","1");
                const auto before=C::state(db,queue);const auto catalog=C::item(before,aid)["catalogKey"].toString();
                const auto cat=db.get(C::catalogSpace,catalog);const auto chat=db.list("chat/"+pid);
                const auto jobs=jobIds(db);const int posts=ep.models.size();
                const auto read=[&](qint64 a,qint64 z){
                    s.queryLongSourceRange(aid,a,z);
                    wait([&]{return s.longSourceRangeView().value("state").toString()!="reading";},"local bounded range read terminal");
                    const auto result=QJsonObject::fromVariantMap(s.longSourceRangeView());
                    raw("local-range-before-oracle",result);
                    require(result["state"]=="ready"&&result["writeAuthority"]==false&&result["wholeSourceCoverage"]=="not_asserted",
                        "actual qualified local range projection");
                    const auto projection=result["projection"].toObject();const auto sources=projection["sources"].toArray();
                    require(sources.size()==1&&projection["writeAuthority"]==false&&projection["clips"].toArray().isEmpty(),
                        "local projection one source, no edit authority");
                    const auto obs=sources.first().toObject()["observations"].toObject();
                    require(obs.value("requestedRanges")==QJsonValue(QJsonArray{C::span({a,z})})&&obs["unsampledTime"]=="unknown"&&
                        obs["speech"].toArray().isEmpty(),"exact original half-open range, visual samples only");
                    for(auto v:obs["frames"].toArray()){
                        const auto f=v.toObject();const auto at=f["sampleMs"].toInteger(-1);
                        require(at>=a&&at<z&&exactSample(f["timestamp"].toObject(),at,pts),"actual original timestamp inside exact selected range");
                    }
                    const auto wire=QJsonDocument(result).toJson(QJsonDocument::Compact);
                    require(!wire.contains(path.toUtf8())&&!wire.contains(digest.toUtf8())&&!wire.contains(catalog.toUtf8()),
                        "no private path/digest/catalogue in result");
                    require(C::state(db,queue)==before&&db.get(C::catalogSpace,catalog)==cat&&db.get("documents",pid)==original&&
                        db.list("chat/"+pid)==chat&&jobIds(db)==jobs&&ep.models.size()==posts&&!ep.pending,
                        "local range read no queue/catalog/document/chat/job/provider writes");
                    return result;
                };
                // Real B1 success retains runAllowed:true because no
                // pending ordinals exist. It is not permission. Mutated
                // nonterminal/active fixtures must not borrow this status.
                require(before["runAllowed"]==true&&final["status"]=="completed",
                    "actual successful complete queue retains historical runAllowed boolean");
                const auto denyRange=[&](const QString&label){
                    s.queryLongSourceRange(aid,595000,608000);
                    const auto observed=QJsonObject::fromVariantMap(s.longSourceRangeView());
                    raw(label,observed);
                    require(observed["state"]=="unavailable"&&observed["projection"].isUndefined(),
                        "nonterminal durable fixture denied before any range read");
                };
                auto nonterminal=final;nonterminal["status"]="failed";db.put("jobs",j,nonterminal);
                denyRange("local-range-nonterminal-runAllowed-true");
                auto stopped=before;stopped["runAllowed"]=false;db.put(C::queueSpace,queue,stopped);
                denyRange("local-range-nonterminal-runAllowed-false");
                db.put(C::queueSpace,queue,before);db.put("jobs",j,final);
                auto fakeActive=cat;fakeActive["active"]=QJsonObject{{"token","synthetic-no-grant"}};
                db.put(C::catalogSpace,catalog,fakeActive);denyRange("local-range-active-catalogue");
                db.put(C::catalogSpace,catalog,cat);
                auto pending=before;auto items=pending["items"].toObject();auto currentItem=items[aid].toObject();
                auto changedChunks=currentItem["chunks"].toArray();auto changed=changedChunks.first().toObject();
                changed["state"]="queued";changed["token"]="synthetic-no-grant";changedChunks[0]=changed;
                currentItem["chunks"]=changedChunks;items[aid]=currentItem;pending["items"]=items;
                db.put(C::queueSpace,queue,pending);denyRange("local-range-pending-ordinal");
                db.put(C::queueSpace,queue,before);
                const auto cross=read(595000,608000);
                require(cross["receiptCount"]==2&&cross["projection"].toObject()["sources"].toArray().first().toObject()["observations"].toObject()["frames"].toArray().size()==3,
                    "true cross-chunk 595–608s projection with three exact sample points");
                raw("local-range-cross-boundary",cross);
                const auto late=read(600000,610000);
                require(late["receiptCount"]==1&&late["projection"].toObject()["sources"].toArray().first().toObject()["observations"].toObject()["frames"].toArray().size()==2,
                    "exact chunk boundary late query not rebased");
                const auto tiny=read(600001,600002);
                require(tiny["projection"].toObject()["sources"].toArray().first().toObject()["evidenceStatus"]=="unknown",
                    "no in-range sample remains unknown");
                for(const auto &range:QList<QPair<qint64,qint64>>{{-1,1},{1000,1000},{0,120001},{600000,700000}}){
                    s.queryLongSourceRange(aid,range.first,range.second);
                    require(s.longSourceRangeView().value("state").toString()=="unavailable","invalid range denied");
                }
                s.queryLongSourceRange(path,600000,610000);
                require(s.longSourceRangeView().value("state").toString()=="unavailable","arbitrary path cannot select asset");
                s.queryLongSourceRange(aid,600000,610000);s.cancelLongSourceRange();
                require(s.longSourceRangeView().value("state").toString()=="cancelled","local explicit cancellation");
                // Missing selected receipt is never reinterpreted as zero observations.
                const auto rid=C::item(before,aid)["chunks"].toArray().last().toObject()["receiptId"].toString();
                const auto receipt=db.get(C::receiptSpace,rid);db.put(C::receiptSpace,rid,QJsonObject{});
                s.queryLongSourceRange(aid,600000,610000);
                wait([&]{return s.longSourceRangeView().value("state").toString()!="reading";},"missing selected receipt read terminal");
                require(s.longSourceRangeView().value("state").toString()=="unavailable","missing selected receipt denied");
                db.put(C::receiptSpace,rid,receipt);
                read(600000,610000);
            }
        }
        if(rangeMode){
            MediaEngine media;Studio s(root,&media);Store db(root);
            wait([&]{return nowISO()!=original["openedAt"].toString();},"fixture clock advances before completed cold query",1000);
            s.openProject(pid);s.resumeAfterOpen();
            auto coldDoc=original;coldDoc["openedAt"]=db.get("documents",pid).value("openedAt");
            require(db.get("documents",pid)==coldDoc&&!coldDoc.value("openedAt").toString().isEmpty()&&
                coldDoc.value("openedAt")!=original.value("openedAt")&&s.longSourceRangeView().value("state").toString()=="idle",
                "cold open restores no live local query");
            const auto jobs=jobIds(db);const auto state=C::state(db,queue);const int posts=ep.models.size();
            const auto run=[&]{
                s.queryLongSourceRange(aid,600000,610000);
                wait([&]{return s.longSourceRangeView().value("state").toString()!="reading";},"actual cold range query terminal");
                const auto observed=QJsonObject::fromVariantMap(s.longSourceRangeView());
                raw("local-range-cold-before-oracle",observed);
                require(observed["state"]=="ready","fresh cold read current original evidence");
            };
            run();raw("local-range-cold",QJsonObject::fromVariantMap(s.longSourceRangeView()));
            require(db.get("documents",pid)==coldDoc&&jobIds(db)==jobs&&C::state(db,queue)==state&&ep.models.size()==posts,
                "cold read no job/document/queue/provider writes");
            s.setActiveConnectionId("local");s.setActiveConnectionId("long-loopback");
            require(s.longSourceRangeView().value("state").toString()=="stale","route ABA revokes prior local read");
            run();
            s.newProject("synthetic foreign range query");const auto peer=s.projectId();
            s.importBinUrls({QUrl::fromLocalFile(path)});const auto peerAid=assetId(db,peer,path);
            s.queryLongSourceRange(peerAid,600000,610000);
            require(s.longSourceRangeView().value("state").toString()=="unavailable","same-byte foreign project cannot reuse evidence");
            s.openProject(pid);s.setActiveConnectionId("long-loopback");run();
            QFile file(path);require(file.open(QIODevice::ReadWrite),"actual local read stale fixture open");
            const auto mtime=file.fileTime(QFileDevice::FileModificationTime);require(file.seek(32),"actual drift seek");
            const auto byte=file.read(1);require(byte.size()==1&&file.seek(32)&&file.write(QByteArray(1,char(byte[0]^1)))==1&&file.flush()&&
                file.setFileTime(mtime,QFileDevice::FileModificationTime),"actual local read same-size/mtime fixture mutation");file.close();
            require(sha(path)!=digest&&s.longSourceRangeView().value("state").toString()=="stale","retained result revoked by source drift");
            s.queryLongSourceRange(aid,600000,610000);
            wait([&]{return s.longSourceRangeView().value("state").toString()!="reading";},"actual stale byte query terminal");
            require(s.longSourceRangeView().value("state").toString()=="unavailable"&&ep.models.size()==posts&&C::state(db,queue)==state,
                "stale source cannot authorize local read; no provider/queue write");
            return 0;
        }
        {
            MediaEngine media;Studio s(root,&media);Store db(root);
            wait([&]{return nowISO()!=original["openedAt"].toString();},"fixture clock advances before cold open",1000);
            s.openProject(pid);s.resumeAfterOpen();
            // Opening is expected to update only openedAt. Compare every
            // remaining document field exactly before any resume is attempted.
            auto coldOriginal=original;coldOriginal["openedAt"]=db.get("documents",pid).value("openedAt");
            require(db.get("documents",pid)==coldOriginal&&!coldOriginal.value("openedAt").toString().isEmpty()&&
                coldOriginal.value("openedAt")!=original.value("openedAt"),
                "actual cold open strictly changes only expected openedAt bookkeeping");
            const auto paused=C::state(db,queue),prior=H::ownerPreview(db,pid,paused["activeOwner"].toString());
            require(s.activeConnectionId()=="long-loopback"&&
                SourceUnderstandingPlanProof::recognitionRoute(db.get("connections",s.activeConnectionId()),"image-model")==prior["route"]&&
                paused["runAllowed"]==false&&paused["usedRemotePosts"]==8&&sha(path)==digest&&
                C::item(paused,aid)["chunks"].toArray().at(0).toObject()["receiptId"]==firstReceipt,
                "actual cold original route, source identity, budget and first receipt retained");
            raw("cold-resume-view",QJsonObject::fromVariantMap(s.longSourceNativeView()));
            require(s.longSourceNativeView().value("canResume").toBool(),"actual cold paused queue offers new explicit resume");
            // Same-revision durable fixture mutation must not be silently
            // treated like open-time bookkeeping, even if asset rows match.
            const auto coldJobs=jobIds(db);const int coldPosts=ep.models.size();
            auto driftDoc=coldOriginal;driftDoc["name"]="synthetic unauthorized same-revision drift";db.saveDocument(driftDoc);
            require(s.longSourceNativeView().value("status").toString()=="stale"&&
                !s.longSourceNativeView().value("canResume").toBool(),"actual same-revision document drift denies passive resume");
            s.prepareLongSourceRecognition("resume");
            require(s.longSourceNativeConsent().value("state").toString()!="ready"&&jobIds(db)==coldJobs&&
                ep.models.size()==coldPosts&&C::state(db,queue)==paused,"actual drift cannot admit preview, job or posts");
            db.saveDocument(coldOriginal);
            const int oldPosts=ep.models.size();const auto j=start(s,db,pid,true);
            require(db.get("jobs",j)["sourceUnderstandingQueue"]==queue,"fresh owner resumes same durable queue");
            wait([&]{if(ep.pending)respond(ep,mode,db,j,digest,path,pts,queue,aid,1,jpegDigests);return terminal(db.get("jobs",j));},
                "actual cold resume missing ordinals only",420000);
            const auto final=db.get("jobs",j),state=C::state(db,queue);
            raw("resume-terminal",{{"job",final},{"queue",state},{"previousPosts",oldPosts},{"posts",ep.models.size()}});
            require(final["status"]=="completed"&&final["longSourceNativeStats"].toObject()["stagedCopies"]==1&&
                C::item(state,aid)["chunks"].toArray().at(0).toObject()["receiptId"]==firstReceipt&&state["usedRemotePosts"]==14&&
                db.get("documents",pid)==coldOriginal&&sha(path)==digest&&!db.hasRoundEdits(pid,j),"actual resume preserved first receipt, no edit or refund");
            verifyReceipts(db,queue,aid,pts,3,digest,jpegDigests);
            s.newProject("synthetic unrecognized peer");const auto peer=s.projectId();
            s.importBinUrls({QUrl::fromLocalFile(path)});assetId(db,peer,path);
            require(s.longSourceNativeView().value("status").toString()=="waiting"&&!s.longSourceNativeView().value("canResume").toBool(),"same bytes foreign project no queue reuse");
            s.prepareLongSourceRecognition("resume");
            require(s.longSourceNativeConsent().value("state").toString()!="ready","foreign resume refused");
            const auto priorOpenedAt=coldOriginal.value("openedAt");
            wait([&]{return nowISO()!=priorOpenedAt.toString();},"fixture clock advances before second open",1000);
            s.openProject(pid);s.setActiveConnectionId("long-loopback");
            coldOriginal["openedAt"]=db.get("documents",pid).value("openedAt");
            require(db.get("documents",pid)==coldOriginal&&!coldOriginal.value("openedAt").toString().isEmpty()&&
                coldOriginal.value("openedAt")!=priorOpenedAt,"actual second open strictly changes only expected openedAt bookkeeping");
            // Synthetic fixture only: source replacement with same size and
            // mtime must not borrow prior original digest on new start.
            QFile f(path);require(f.open(QIODevice::ReadWrite),"actual stale source fixture open");
            const auto mtime=f.fileTime(QFileDevice::FileModificationTime);require(f.seek(32),"stale source seek");
            const auto byte=f.read(1);require(byte.size()==1&&f.seek(32)&&f.write(QByteArray(1,char(byte[0]^1)))==1&&f.flush()&&
                f.setFileTime(mtime,QFileDevice::FileModificationTime),"actual same-size/mtime source mutation");f.close();
            require(sha(path)!=digest,"actual changed original bytes");
            const int posts=ep.models.size();const auto drift=start(s,db,pid,false);
            wait([&]{require(!ep.pending&&ep.models.size()==posts,"stale original reached provider");return terminal(db.get("jobs",drift));},
                "actual stale source denied");
            raw("stale-source",{{"job",db.get("jobs",drift)},{"oldQueue",C::state(db,queue)},{"posts",ep.models.size()}});
            require(db.get("jobs",drift)["status"]!="completed"&&C::state(db,queue)==state&&db.get("documents",pid)==coldOriginal,
                "stale source no pointer or timeline mutation");
        }
        return 0;
            }();}catch(...){fixtureFailure=std::current_exception();}
        } // Studio/store and session closed before complete actual log/DB scan.
        const bool logsPresent=actualDiagnosticLogPresent(logRoot);
        const bool completeScan=QFileInfo(QDir(root).filePath("library.sqlite3")).isFile()&&cleanFixtureEvidence(root,capture);
        try{raw("complete-diagnostic-evidence-scan",{{"actualDiagnosticEventsPresent",logsPresent},
            {"wholeDatabaseLogsAndCapturesClean",completeScan}});}catch(...){
            if(fixtureFailure)std::rethrow_exception(fixtureFailure);
            throw;
        }
        if(fixtureFailure)std::rethrow_exception(fixtureFailure); // preserve original failure
        require(logsPresent&&completeScan,"actual isolated diagnostics present and whole database/log/capture scan excludes fixture credentials");
        return result;
    }catch(const std::exception&e){qCritical()<<e.what();return 1;}
}
