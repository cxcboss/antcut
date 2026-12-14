// Independent 1-source ON/OFF native regression. Do not alter the
// historical B3c or 3-source B3d media oracles.
#define main manual_source_understanding_regression_main
#include "source_understanding_host_actual.cpp"
#undef main
#include "sourceunderstandingplanproof.h"

namespace SP=SourceUnderstandingPlanProof;
namespace CP=SourceUnderstandingCatalog;
namespace {
QString newJob(Store&db,const QSet<QString>&before,const QString&pid,const QString&field={}){
    QString result;
    wait([&]{
        for(auto v:db.list("jobs")){
            const auto j=v.toObject();const auto id=j.value("id").toString();
            if(!before.contains(id)&&j.value("projectId")==pid&&(field.isEmpty()||j.contains(field))){
                result=id;return true;}
        }return false;
    },"single-source current native job",30000);
    return result;
}
void quiet(Endpoint&ep,int count){
    QElapsedTimer t;t.start();while(t.elapsed()<400){QCoreApplication::processEvents(QEventLoop::AllEvents,20);QThread::msleep(4);}
    require(ep.models.size()==count&&!ep.pending,"unexpected additional actual request");
}
QJsonObject context(Endpoint&ep){
    const auto r=QJsonDocument::fromJson(ep.lastRaw).object();
    const auto messages=r.value("messages").toArray();
    require(ep.pending&&r.value("model")=="edit-model"&&messages.size()>=2&&ep.imageCount==0,"real text planner request");
    const auto content=messages.last().toObject().value("content");
    if(content.isString())return QJsonDocument::fromJson(content.toString().toUtf8()).object();
    for(auto v:content.toArray())if(v.toObject().value("type")=="text")
        return QJsonDocument::fromJson(v.toObject().value("text").toString().toUtf8()).object();
    return {};
}
void reply(Endpoint&ep,const QJsonObject&c){ep.answer(5,0,QString::fromUtf8(QJsonDocument(c).toJson(QJsonDocument::Compact)));}
void verifyRed(const QString&out){
    QProcess p;p.start(AudioTiming::executable("ffmpeg"),{"-nostdin","-v","error","-i",out,"-vf","fps=4,scale=1:1","-pix_fmt","rgb24","-f","rawvideo","-"});
    require(p.waitForFinished(30000)&&p.exitStatus()==QProcess::NormalExit&&p.exitCode()==0,"actual one-source MP4 decode");
    const auto rgb=p.readAllStandardOutput();
    require(rgb.size()>=42&&rgb.size()<=54&&rgb.size()%3==0,"actual one-source duration");
    for(int i=0;i<rgb.size();i+=3)
        require(quint8(rgb[i])>quint8(rgb[i+1])+70&&quint8(rgb[i])>quint8(rgb[i+2])+70,"actual one-source red pixels");
}
}
int main(int argc,char**argv){
    QGuiApplication app(argc,argv);app.setQuitOnLastWindowClosed(false);
    qputenv("ANTCUT_EMPTY_CREATIVE_V2_ENABLE","1");qputenv("ANTCUT_SOURCE_UNDERSTANDING_ENABLE","1");
    qputenv("ANTCUT_SOURCE_AUDIO_CACHE_ENABLE","1");qputenv("ANTCUT_SOURCE_UNDERSTANDING_PLAN_ENABLE","1");
    try{
        QTemporaryDir tmp;require(tmp.isValid(),"single-source fixture temp");
        const auto path=makeVideo(tmp,"single-private-original","red"),digest=sha(path);
        require(CP::fingerprint(digest),"actual single-source SHA");
        const auto root=tmp.filePath("library");
        MediaEngine media;Studio studio(root,&media);Store db(root);Endpoint ep;ep.captureImages=true;
        for(const auto&entry:{qMakePair(QString("vision-loopback"),QString("image-model")),qMakePair(QString("planner-loopback"),QString("edit-model"))})
            require(studio.saveConnection({{"id",entry.first},{"name",entry.first},{"kind","api"},{"model",entry.second},
                {"vision",entry.first=="vision-loopback"},{"visionModel",entry.second},{"visionAuto",false},{"endpoint",ep.url().section('?',0,0)}}),studio.error());
        studio.newProject("single native workbench");const auto pid=studio.projectId();
        studio.importBinUrls({QUrl::fromLocalFile(path)});
        wait([&]{return db.get("documents",pid).value("assets").toArray().size()==1&&!studio.busy();},"actual sole bin import");
        const auto initial=db.get("documents",pid);
        require(initial.value("clips").toArray().isEmpty(),"actual sole-source blank timeline");
        const auto aid=initial.value("assets").toArray().first().toObject().value("id").toString();
        quiet(ep,0);studio.setActiveConnectionId("vision-loopback");
        const auto before=jobIds(db);studio.reidentifyAllSource(true);
        const auto recognition=newJob(db,before,pid,"sourceUnderstandingQueue");
        wait([&]{if(ep.pending){require(ep.models.last()=="image-model","separate selected vision model");answerVisual(ep,"red",digest,path);}
            return terminal(db.get("jobs",recognition));},"actual sole source understanding");
        require(db.get("jobs",recognition).value("status")=="completed"&&ep.models.size()==1,"sole-source recognition actual");
        const auto queue=db.get("jobs",recognition).value("sourceUnderstandingQueue").toString();
        const auto item=CP::item(CP::state(db,queue),aid);
        const auto rid=item.value("chunks").toArray().first().toObject().value("receiptId").toString();
        const auto receipt=CP::verifiedReceipt(db,rid,db.get(CP::catalogSpace,item.value("catalogKey").toString()));
        require(!receipt.isEmpty()&&receipt.value("digest")==digest&&item.value("profile").toObject().value("audioStream").isNull(),"actual sole-source qualified receipt");
        const QString prompt="做一部约4秒旅行短片，让观众感到安静舒适，不添加字幕和音乐，保留原声";
        studio.setActiveConnectionId("planner-loopback");auto ids=jobIds(db);require(studio.send(prompt),studio.error());
        const auto on=newJob(db,ids,pid,"sourceUnderstandingPlanAtSend");
        wait([&]{return ep.pending||terminal(db.get("jobs",on));},"sole-source marked planner active");
        const auto payload=context(ep),projection=payload.value("projection").toObject();
        const auto sources=projection.value("sources").toArray();
        require(payload.size()==2&&payload.value("prompt")==prompt&&projection.value("sourceAccess")=="explicit_source_evidence"&&
            projection.value("writeAuthority")==false&&sources.size()==1&&!ep.lastRaw.contains(pid.toUtf8())&&!ep.lastRaw.contains(aid.toUtf8())&&
            !ep.lastRaw.contains(path.toUtf8())&&!ep.lastRaw.contains(digest.toUtf8())&&!ep.lastRaw.contains(rid.toUtf8()),
            "single-source scoped independent wire");
        const auto row=sources.first().toObject(),obs=row.value("observations").toObject();
        qint64 ordinal=-1;
        for(auto v:obs.value("frames").toArray()){
            const auto f=v.toObject();
            if(f.value("sampleMs").toInteger(-1)>=0&&f.value("sampleMs").toInteger(-1)<4000&&f.value("scene")=="red frame"){
                ordinal=f.value("id").toInteger(-1);break;}
        }
        require(row.value("source")=="s0"&&row.value("evidenceStatus")=="observations_only"&&ordinal>=0,"one real authorized observed interval");
        const QJsonObject oneShot{{"sourceAlias","s0"},{"inMs",0},{"durationMs",4000},
            {"evidenceUses",QJsonArray{QJsonObject{{"kind","frame"},{"ordinal",ordinal}}}}};
        reply(ep,{{"version",1},{"disposition","assemble"},{"segments",QJsonArray{oneShot}}});
        wait([&]{return terminal(db.get("jobs",on));},"sole-source actual native save/post proof");
        const auto job=db.get("jobs",on),after=db.get("documents",pid);
        const auto cmd=job.value("commands").toArray().first().toObject();
        const auto step=on+"/"+cmd.value("stepId").toString();const auto native=db.get("wholeStyleWriteReceipts",step);
        require(job.value("status")=="completed"&&job.value("outcomeVerified")==true&&CP::fingerprint(job.value("sourceUnderstandingPlanPostProof").toString())&&
            db.get(SP::sealSpace,on).value("sources").toObject().size()==1&&native.value("sourceUnderstandingPlanSeal")==job.value("sourceUnderstandingPlanSeal")&&
            db.applied(step)&&db.applied("delta/"+pid+"/"+step)&&after.value("clips").toArray().size()==1&&
            after.value("clips").toArray().first().toObject().value("assetId")==aid&&after.value("assets")==initial.value("assets"),
            "actual one-source native receipt or source identity failure");
        quiet(ep,2);require(studio.exportTasks().isEmpty(),"no automatic export");
        const auto output=tmp.filePath("single-bounded-actual.mp4");studio.exportTo(QUrl::fromLocalFile(output));
        wait([&]{return QFileInfo(output).size()>0&&!media.exporting();},"actual single-source explicit export");
        const auto capture=qEnvironmentVariable("ANTCUT_SOURCE_UNDERSTANDING_CAPTURE");
        if(!capture.isEmpty())require(QDir().mkpath(capture)&&QFile::copy(output,QDir(capture).filePath("single-bounded-actual.mp4")),"actual single-source output capture");
        verifyRed(output);require(sha(path)==digest,"actual source bytes unchanged");
        studio.undoRound();require(ScopeEvidence::semanticHash(db.get("documents",pid))==ScopeEvidence::semanticHash(initial),"single-source real undo");
        // Disable ONLY the new planning pilot. Existing genuine one-source
        // empty-bin native workbench is still available with its original
        // local measured analysis and generic provider command contract.
        qputenv("ANTCUT_SOURCE_UNDERSTANDING_PLAN_ENABLE","0");
        ids=jobIds(db);require(studio.send(prompt),studio.error());const auto off=newJob(db,ids,pid);
        wait([&]{return ep.pending||terminal(db.get("jobs",off));},"old one-source workbench planner OFF");
        const auto legacy=context(ep),project=legacy.value("project").toObject();const auto refs=legacy.value("analysis").toArray();
        require(legacy.value("prompt")==prompt&&legacy.value("executionMode")=="plan"&&!legacy.contains("projection")&&
            project.value("id")==pid&&project.value("assets").toArray().size()==1&&project.value("clips").toArray().isEmpty()&&
            refs.size()==1&&refs.first().toObject().value("assetId")==aid&&
            !refs.first().toObject().value("analysis").toObject().value("segments").toArray().isEmpty(),
            "original one-source local-measured planner contract changed OFF");
        const QJsonObject legacyShot{{"assetId",aid},{"inMs",0},{"durationMs",4000}};
        const QJsonObject legacyCommand{{"type","assembleVideo"},{"segments",QJsonArray{legacyShot}}};
        reply(ep,{{"reply","候选主画面"},{"commands",QJsonArray{legacyCommand}}});
        wait([&]{return terminal(db.get("jobs",off));},"actual old one-source native commit OFF");
        const auto old=db.get("jobs",off),oldAfter=db.get("documents",pid);
        const auto oldCmd=old.value("commands").toArray().first().toObject();const auto oldStep=off+"/"+oldCmd.value("stepId").toString();
        require(old.value("status")=="completed"&&old.value("outcomeVerified")==true&&!old.contains("sourceUnderstandingPlanAtSend")&&
            !old.contains("sourceUnderstandingPlanSeal")&&db.get(SP::sealSpace,off).isEmpty()&&
            !db.get("wholeStyleWriteReceipts",oldStep).contains("sourceUnderstandingPlanSeal")&&db.applied("delta/"+pid+"/"+oldStep)&&
            oldAfter.value("clips").toArray().size()==1&&oldAfter.value("assets")==initial.value("assets")&&sha(path)==digest,
            "old one-source native workbench changed when new feature disabled");
        quiet(ep,3);
        studio.undoRound();require(ScopeEvidence::semanticHash(db.get("documents",pid))==ScopeEvidence::semanticHash(initial),"old one-source native undo");
        std::cerr<<"SOURCE_UNDERSTANDING_PLAN_SINGLE_NATIVE_ACTUAL one_source_on=1 separate_models=1 native_receipt=1 rgb_export=1 undo=1 legacy_off=1\n";
        return 0;
    }catch(const std::exception&e){std::cerr<<e.what()<<"\n";return 1;}
}
