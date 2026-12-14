// Independent synthetic native repeat-direction lifecycle; no real user
// data or remote provider. Verify actual Store, source and wire boundaries.
#define main original_provider_rebuild_main
#include "provider_rebuild_actual.cpp"
#undef main
#include "legacyscoped.h"
#include "sourcescopecertificate.h"
#include <memory>
namespace {
void retainPrior(const QString&dir,const QString&name,const QJsonObject&value){
    QFile f(QDir(dir).filePath(name));const auto bytes=QJsonDocument(value).toJson(QJsonDocument::Indented);
    require(f.open(QIODevice::WriteOnly|QIODevice::NewOnly)&&f.write(bytes)==bytes.size(),"retain actual prior proof");
}
void actualPrior(const QString&mode,const QString&root){
    QTemporaryDir tmp(QDir(root).filePath("prior-"+mode+"-XXXXXX"));
    require(tmp.isValid(),"isolated prior fixture");tmp.setAutoRemove(false);
    const auto red=video(tmp,"PRIVACY_PRIOR_SOURCE.mp4","red"),blue=video(tmp,"PRIVACY_OTHER_SOURCE.mp4","blue");
    const auto digest=[](const QString&path){QFile f(path);QCryptographicHash h(QCryptographicHash::Sha256);
        require(f.open(QIODevice::ReadOnly)&&h.addData(&f),"actual media hash");return h.result();};
    const auto redHash=digest(red),blueHash=digest(blue);const auto store=tmp.filePath("store");
    Store db(store);Loopback ep;
    auto engine=std::make_unique<MediaEngine>();auto studio=std::make_unique<Studio>(store,engine.get());
    require(studio->saveConnection({{"id","prior-provider"},{"name","synthetic"},{"kind","api"},{"model","prior-model"},
        {"vision",false},{"visionAuto",false},{"endpoint",ep.url()}}),studio->error());
    studio->newProject("Synthetic prior");const auto pid=studio->projectId();
    studio->setActiveConnectionId("prior-provider");
    studio->importUrls({QUrl::fromLocalFile(red),QUrl::fromLocalFile(blue)});
    waitFor([&]{return studio->timelineClips().size()==2&&!studio->busy();},"actual imported pair");
    const auto initial=db.get("documents",pid);const auto rows=initial.value("clips").toArray();
    const auto wanted=rows.first().toObject().value("id").toString(),peer=rows.at(1).toObject().value("id").toString();
    QString firstJob,firstStep;QJsonObject firstReceipt;
    const QString firstOwner="第一段太长了，节奏快一点";
    if(mode!="no-prior"){
        ep.received=[&](const Capture&c,QTcpSocket*s){
            const auto clips=c.context.value("project").toObject().value("clips").toArray();
            require(c.context.value("prompt")==firstOwner&&clips.size()==1&&clips.first().toObject().value("id")==wanted&&
                c.images.isEmpty()&&!containsPrivate(c.context),"actual first bounded turn");
            const auto alias=clips.first().toObject().value("editRef").toString(wanted);
            Loopback::answer(s,{{"reply","candidate"},{"commands",QJsonArray{QJsonObject{
                {"type","trim"},{"clipId",alias},{"inMs",0},{"durationMs",2000}}}}});
        };
        require(studio->send(firstOwner),studio->error());
        waitFor([&]{return terminal(jobFor(db,pid,firstOwner))&&!studio->busy();},"initial actual trim terminal");
        const auto job=jobFor(db,pid,firstOwner),after=db.get("documents",pid);
        require(ep.error.isEmpty()&&ep.posts.size()==1&&job.value("status")=="completed"&&
            ScopeEvidence::referenceRow(after,wanted).value("durationMs")==2000,"real prior native trim");
        firstJob=job.value("id").toString();firstStep=job.value("scopeBoundSteps").toArray().first().toObject().value("stepId").toString();
        firstReceipt=db.get("scopedWriteReceipts",firstJob+"/"+firstStep);
        require(firstReceipt.value("version")==2&&db.hasSingleActiveAIRoundEdit(pid,firstJob)&&
            firstReceipt.value("afterHash")==ScopeEvidence::snapshotHash(after),"actual v2 active prior receipt");
        retainPrior(tmp.path(),"prior-receipt.json",firstReceipt);
        if(mode=="undone"){
            studio->undo();
            require(!db.hasSingleActiveAIRoundEdit(pid,firstJob),"actual native previous undo");
            studio->perform("trim",{{"clipId",wanted},{"inMs",0},{"durationMs",2000}});
            require(ScopeEvidence::snapshotHash(ScopeEvidence::referenceRow(db.get("documents",pid),wanted))==
                firstReceipt.value("targetRowHash"),"manual reconstruction of same target does not revive prior round");
        }
        if(mode=="bad-prior"){
            auto bad=firstReceipt;bad["targetRowHash"]=QString(64,'0');db.put("scopedWriteReceipts",firstJob+"/"+firstStep,bad);
        }
    }else{
        studio->perform("trim",{{"clipId",wanted},{"inMs",0},{"durationMs",2000}});
    }
    studio->perform("subtitle",{{"text","PRIVACY_PRIOR_PROTECTED_CAPTION"},{"startMs",100},{"durationMs",600}});
    if(mode=="foreign"){
        const auto original=ScopeEvidence::snapshotHash(db.get("documents",pid));const auto count=ep.posts.size();
        studio->newProject("Synthetic other project");const auto other=studio->projectId();
        studio->setActiveConnectionId("prior-provider");
        studio->importUrls({QUrl::fromLocalFile(red),QUrl::fromLocalFile(blue)});
        waitFor([&]{return studio->timelineClips().size()==2&&!studio->busy();},"actual independent foreign project");
        const auto before=db.get("documents",other);const QString owner="再剪短一点，现有字幕保持不变";
        ep.received=[&](const Capture&,QTcpSocket*s){ep.error="foreign prior egress";Loopback::answer(s,{{"reply","unexpected"},{"commands",QJsonArray{}}});};
        require(studio->send(owner),studio->error());
        waitFor([&]{return terminal(jobFor(db,other,owner));},"actual foreign no-prior terminal");
        const auto j=jobFor(db,other,owner);
        require(ep.error.isEmpty()&&ep.posts.size()==count&&j.value("status")=="awaiting_input"&&
            j.value("analysis").toArray().isEmpty()&&!db.hasRoundEdits(other,j.value("id").toString())&&
            db.get("documents",other)==before&&ScopeEvidence::snapshotHash(db.get("documents",pid))==original&&
            digest(red)==redHash&&digest(blue)==blueHash,"foreign project cannot borrow a real prior receipt");
        std::cerr<<"PRIOR_DIRECTIONAL foreign PASS\n";return;
    }
    if(mode=="cold"){
        studio.reset();engine.reset();
        engine=std::make_unique<MediaEngine>();studio=std::make_unique<Studio>(store,engine.get());
        studio->openProject(pid);studio->setActiveConnectionId("prior-provider");
        waitFor([&]{return studio->projectId()==pid&&!studio->busy();},"actual cold owner reopen");
    }
    studio->setSelectedClipId(peer); // independent continuation relation, not selected peer.
    const QString owner=mode=="positive"?"继续缩短一些，现有字幕保持不变":"再剪短点，保留已有字幕";
    const auto before=db.get("documents",pid);const auto count=ep.posts.size();QPointer<QTcpSocket> held;QString alias;
    const bool noPost=mode=="no-prior"||mode=="bad-prior"||mode=="undone";
    ep.received=[&](const Capture&c,QTcpSocket*s){
        require(!noPost&&!held&&ep.posts.size()==count+1,"no broad or repeated prior route");
        const auto project=c.context.value("project").toObject();const auto clips=project.value("clips").toArray(),assets=project.value("assets").toArray();
        const auto aid=ScopeEvidence::referenceRow(before,wanted).value("assetId");
        const auto observed=c.context.value("analysis").toArray();
        require(c.context.value("prompt")==owner&&clips.size()==1&&assets.size()==1&&observed.size()==1&&
            clips.first().toObject().value("id")==wanted&&assets.first().toObject().value("id")==aid&&
            observed.first().toObject().value("sourceRanges")==QJsonArray{QJsonObject{{"startMs",0},{"endMs",2000}}}&&
            c.images.isEmpty()&&!containsPrivate(c.context)&&!c.rawBody.contains(peer.toUtf8())&&!c.rawBody.contains(firstOwner.toUtf8())&&
            !c.rawBody.contains("referencePriorProof")&&!c.rawBody.contains("PRIVACY_PRIOR_PROTECTED_CAPTION"),
            "actual repeat wire only independent current source and target");
        const auto job=jobFor(db,pid,owner);
        require(LegacyScoped::priorDirectionalCurrent(db,job,before),"actual retained prior proof independently valid");
        alias=clips.first().toObject().value("editRef").toString(wanted);held=s;
        QFile raw(tmp.filePath("repeat-wire.json"));require(raw.open(QIODevice::WriteOnly|QIODevice::NewOnly)&&raw.write(c.rawBody)==c.rawBody.size(),"actual raw repeat");
    };
    require(studio->send(owner),studio->error());
    waitFor([&]{return held||!ep.error.isEmpty()||terminal(jobFor(db,pid,owner));},"actual repeat admission or local denial");
    require(ep.error.isEmpty(),ep.error);
    if(noPost){
        const auto job=jobFor(db,pid,owner);
        require(!held&&ep.posts.size()==count&&job.value("status")=="awaiting_input"&&
            job.value("analysis").toArray().isEmpty()&&!db.hasRoundEdits(pid,job.value("id").toString())&&
            db.get("documents",pid)==before,"invalid prior no native read, no remote egress, no write");
    }else{
        require(held,"real repeat request");
        if(mode=="stale-receipt"){
            auto bad=firstReceipt;bad["targetRowHash"]=QString(64,'9');db.put("scopedWriteReceipts",firstJob+"/"+firstStep,bad);
        }
        Loopback::answer(held,{{"reply","candidate"},{"commands",QJsonArray{QJsonObject{{"type","trim"},
            {"clipId",mode=="wrong-target"?peer:alias},{"inMs",0},{"durationMs",1200}}}}});
        waitFor([&]{return terminal(jobFor(db,pid,owner))&&!studio->busy();},"actual repeat terminal");
        const auto job=jobFor(db,pid,owner),after=db.get("documents",pid);
        retainPrior(tmp.path(),"repeat-terminal.json",{{"before",before},{"after",after},{"job",job}});
        if(mode=="stale-receipt"||mode=="wrong-target"){
            require(job.value("status")!="completed"&&after==before&&!db.hasRoundEdits(pid,job.value("id").toString()),"late invalid receipt/candidate preserved exact draft");
        }else{
            require(job.value("status")=="completed"&&after.value("assets")==before.value("assets")&&
                after.value("revision").toInteger()==before.value("revision").toInteger()+1&&
                db.hasSingleActiveAIRoundEdit(pid,job.value("id").toString()),"actual repeat native edit");
            auto expected=ScopeEvidence::referenceRow(before,wanted);expected["durationMs"]=1200;expected["sourceDurationMs"]=1200;
            require(ScopeEvidence::referenceRow(after,wanted)==expected,"repeat exact target");
            for(auto v:before.value("clips").toArray()){
                const auto row=v.toObject();if(row.value("id")!=wanted)require(ScopeEvidence::referenceRow(after,row.value("id").toString())==row,"all other native rows exact");
            }
            const auto step=job.value("scopeBoundSteps").toArray().first().toObject();const auto sid=step.value("stepId").toString();
            const auto saved=db.get("scopedWriteReceipts",job.value("id").toString()+"/"+sid);
            require(saved.value("beforeHash")==ScopeEvidence::snapshotHash(before)&&saved.value("afterHash")==ScopeEvidence::snapshotHash(after),"repeat actual transactional proof");
            if(mode=="fresh")require(saved.value("directionalSourceProof").isObject(),"real repeat full-source proof receipt");
            studio->undo();require(db.get("documents",pid).value("clips")==before.value("clips"),"repeat actual undo");
            studio->redo();require(db.get("documents",pid).value("clips")==after.value("clips"),"repeat actual redo");
        }
    }
    require(ep.error.isEmpty()&&ep.posts.size()==count+(noPost?0:1)&&digest(red)==redHash&&digest(blue)==blueHash,"actual bounded requests, original source bytes");
    std::cerr<<"PRIOR_DIRECTIONAL "<<mode.toStdString()<<" PASS\n";
}
}
int main(int argc,char**argv){
    QGuiApplication app(argc,argv);app.setQuitOnLastWindowClosed(false);
    for(auto k:{"ANTCUT_TYPED_INTENT_ENABLE","ANTCUT_STRUCTURED_INTENT_ENABLE","ANTCUT_CREATIVE_DRAFT_ENABLE","ANTCUT_CLAUSE_AUTHORITY_ENABLE","ANTCUT_OWNER_ROUTE_ENABLE"})qputenv(k,"0");
    QTemporaryDir base;const auto root=qEnvironmentVariable("ANTCUT_PRIOR_DIRECTIONAL_CAPTURE_DIR",base.path());
    try{require(QDir().mkpath(root),"capture folder");for(const auto&mode:QStringList{"positive","cold","no-prior","bad-prior","undone","foreign","wrong-target","stale-receipt","fresh"}){
        qputenv("ANTCUT_DIRECTIONAL_SOURCE_FRESH_ENABLE",mode=="fresh"?"1":"0");actualPrior(mode,root);}
        return 0;
    }catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}
}
