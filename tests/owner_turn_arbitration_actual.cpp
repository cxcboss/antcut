// Original Studio + real localhost HTTP, native synthetic source, native
// receipt/export/undo/cold. Independent ordinary owner forms; no external service.
#define main original_provider_rebuild_main
#include "provider_rebuild_actual.cpp"
#undef main
#include "sourcescopecertificate.h"
#include "core/sourceanalysis.h"
#include <QDir>
#include <QFile>
#include <QCryptographicHash>
namespace {
void storeProof(const QString&p,const QJsonObject&o){
    QFile f(p);const auto bytes=QJsonDocument(o).toJson(QJsonDocument::Indented);
    require(f.open(QIODevice::WriteOnly|QIODevice::NewOnly)&&f.write(bytes)==bytes.size(),"save independent actual evidence");
}
QString hashFile(const QString&p){QFile f(p);QCryptographicHash h(QCryptographicHash::Sha256);require(f.open(QIODevice::ReadOnly)&&h.addData(&f),"source bytes");return QString::fromLatin1(h.result().toHex());}
struct Case{QString name,owner,kind;int wanted=0;bool enabled=true;};
void flags(bool enabled){
    for(auto k:{"ANTCUT_TYPED_INTENT_ENABLE","ANTCUT_STRUCTURED_INTENT_ENABLE","ANTCUT_CLAUSE_AUTHORITY_ENABLE",
        "ANTCUT_OWNER_ROUTE_ENABLE","ANTCUT_CREATIVE_DRAFT_ENABLE","ANTCUT_READ_EVIDENCE_SELECTION_ENABLE",
        "ANTCUT_OBSERVATION_NECESSITY_ENABLE","ANTCUT_PROVIDER_READ_ALIAS_ENABLE","ANTCUT_PROVIDER_DIRECTIONAL_ALIAS_ENABLE",
        "ANTCUT_PROVIDER_EGRESS_GUARD_ENABLE","ANTCUT_OWNER_DISCUSSION_CONTRACT_ENABLE","ANTCUT_DIRECTIONAL_SOURCE_FRESH_ENABLE"})
        qputenv(k,"1");
    qputenv("ANTCUT_OWNER_TURN_ARBITRATION_ENABLE",enabled?"1":"0");
}
void runCase(const Case&c,const QTemporaryDir&tmp,const QString&red,const QString&blue,const QString&green){
    flags(c.enabled);
    const auto baseDir=tmp.filePath(c.name);require(QDir().mkpath(baseDir),"fixture case directory");
    const auto path=QDir(baseDir).filePath("studio"),out=QDir(baseDir).filePath("edited.mp4");
    const auto hR=hashFile(red),hB=hashFile(blue),hG=hashFile(green);
    QJsonObject final;QString pid;
    {
        MediaEngine media;Studio studio(path,&media);Store db(path);Loopback ep;
        require(studio.saveConnection({{"id","owner-arb-provider"},{"name","fixture"},{"kind","api"},{"model","owner-arb-fixture"},
            {"endpoint",ep.url()},{"vision",false},{"visionAuto",false}}),studio.error());
        studio.newProject("Private branch current");pid=studio.projectId();studio.setActiveConnectionId("owner-arb-provider");
        studio.importUrls({QUrl::fromLocalFile(red),QUrl::fromLocalFile(blue),QUrl::fromLocalFile(green)});
        waitFor([&]{return studio.timelineClips().size()==3&&!studio.busy();},"three placed actual originals");
        const auto imported=db.get("documents",pid).value("clips").toArray();
        const auto rid=imported.at(c.wanted).toObject().value("id").toString();
        const auto other=imported.at((c.wanted+1)%3).toObject().value("id").toString();
        studio.perform("trim",{{"clipId",rid},{"inMs",100},{"durationMs",1900}});
        studio.perform("subtitle",{{"text","PRIVACY_CAPTION"},{"startMs",2500},{"durationMs",500}});
        const auto before=db.get("documents",pid),row=ScopeEvidence::referenceRow(before,rid);const auto aid=row.value("assetId").toString();
        const auto targetHash=c.wanted==0?hR:c.wanted==1?hB:hG;
        studio.setSelectedClipId(other);
        QString alias,dispatch;QTcpSocket*held=nullptr;QJsonObject picked;
        ep.received=[&](const Capture&cap,QTcpSocket*s){
            const auto ctx=cap.context;const auto job=jobFor(db,pid,c.owner);
            storeProof(QDir(baseDir).filePath("first-wire.json"),QJsonDocument::fromJson(cap.rawBody).object());
            require(!held&&ep.posts.size()==1&&!containsPrivate(ctx)&&cap.images.isEmpty(),"one minimal actual loopback request");
            for(const auto &native:QStringList{pid,rid,other,aid,job.value("messageId").toString(),job.value("id").toString()})
                require(!native.isEmpty()&&!cap.rawBody.contains(native.toUtf8()),"native identity escaped");
            require(!cap.rawBody.contains("PRIVACY_")&&!cap.rawBody.contains("Private branch current"),"private fixture labels escaped");
            if(c.kind=="advice"){
                require(ctx.value("dialogueContract")==TurnExecutionContract::schema()&&ctx.value("requiresTimelineEdit")==false&&
                    ctx.value("project").toObject()==QJsonObject{{"revision",before.value("revision")}}&&!ctx.contains("analysis"),"revision-only answer route");
            }else if(c.kind=="read"){
                const auto cert=job.value("sourceScopeCertificate").toObject(),scope=job.value("readEvidenceScope").toObject();
                require(cert.value("kind")=="read"&&cert.value("ranges").toObject()==QJsonObject{{aid,QJsonArray{QJsonObject{{"startMs",100},{"endMs",2000}}}}}&&
                    job.value("analysis").toArray().size()==1&&scope.value("strict")==true,"current placed evidence exact source offset");
                const auto ref=job.value("analysis").toArray().first().toObject(),data=db.get(SourceAnalysis::dataSpace,ref.value("ref").toString());
                require(ref.value("contentId")==targetHash&&!data.value("segments").toArray().isEmpty(),"actual visual source bytes and local observation");
                const auto wire=ctx.value("readEvidence").toObject();
                for(auto v:wire.value("observations").toArray()){
                    const auto observation=v.toObject();
                    if(observation.value("literal").toString().contains(c.wanted==1?"蓝":"红")){picked=observation;break;}
                }
                require(!picked.isEmpty()&&ctx.value("creativeStudyOnly")==true,"observed color alias");
                storeProof(QDir(baseDir).filePath("native-read-proof.json"),{{"job",job},{"source",data}});
            }else if(c.kind=="trim"||c.kind=="wrong"||c.kind=="stale"){
                const auto cert=job.value("sourceScopeCertificate").toObject(),turn=job.value("turnExecutionContract").toObject();
                const auto owner=db.get("chat/"+pid,job.value("messageId").toString());
                require(TurnExecutionContract::directional(turn)&&SourceScope::finiteCurrent(cert,turn,job,owner,before)&&cert.value("rowId")==rid,
                    "independent owner fixed-target direction");
                const auto ref=job.value("analysis").toArray().first().toObject(),data=db.get(SourceAnalysis::dataSpace,ref.value("ref").toString());
                require(ref.value("contentId")==targetHash&&SourceScope::directionalRecordCurrent(cert,before,ref,data),"actual scoped source observations");
                const auto project=ctx.value("project").toObject();
                require(project.value("clips").toArray().size()==1&&project.value("assets").toArray().size()==1&&ctx.value("analysis").toArray().size()==1,
                    "only bound target/source/time");
                alias=project.value("clips").toArray().first().toObject().value("id").toString();
                dispatch=ctx.value("dispatch").toString();require(!alias.isEmpty()&&!dispatch.isEmpty(),"opaque actual alias");
                storeProof(QDir(baseDir).filePath("native-edit-proof.json"),{{"job",job},{"source",data}});
            }else{
                require(ctx.value("requiresTimelineEdit")!=true&&!ctx.contains("analysis"),"unresolved turn may not send source or writer");
            }
            held=s;
        };
        require(studio.send(c.owner),studio.error());
        waitFor([&]{return held||!ep.error.isEmpty()||terminal(jobFor(db,pid,c.owner));},"actual current owner dispatch/terminal",120000);
        require(ep.error.isEmpty(),ep.error);
        auto expected=before;
        if(c.kind=="negative"){
            if(held)Loopback::answer(held,{{"reply","请确认当前范围"},{"commands",QJsonArray{}},{"readOnlyDisposition","clarify"}});
        }else{
            require(held,"expected real bounded HTTP dispatch");
            if(c.kind=="advice")Loopback::answer(held,{{"reply","可先突出关键镜头，再对次要镜头安排节奏。"},{"commands",QJsonArray{}},{"readOnlyDisposition","answer"}});
            else if(c.kind=="read"){
                QJsonObject choice;for(auto k:{"id","modality","startMs","endMs","literal"})choice[k]=picked.value(k);
                Loopback::answer(held,{{"reply","未核实的模型叙述"},{"commands",QJsonArray{}},{"readOnlyDisposition","answer"},{"readEvidenceSelections",QJsonArray{choice}}});
            }else{
                if(c.kind=="stale"){
                    auto clips=expected.value("clips").toArray();for(qsizetype i=0;i<clips.size();++i){
                        auto item=clips.at(i).toObject();if(item.value("id")==other){item["volume"]=.76;clips.replace(i,item);}}
                    expected["clips"]=clips;db.saveDocument(expected);
                }
                const auto sentId=c.kind=="wrong"?other:alias;
                Loopback::answer(held,{{"version",1},{"dispatch",dispatch},{"reply","candidate"},{"commands",QJsonArray{QJsonObject{{"type","trim"},{"clipId",sentId},{"inMs",300},{"durationMs",1000}}}}});
            }
        }
        waitFor([&]{return terminal(jobFor(db,pid,c.owner));},"actual owner terminal");
        const auto done=jobFor(db,pid,c.owner),after=db.get("documents",pid);
        storeProof(QDir(baseDir).filePath("terminal.json"),{{"before",before},{"after",after},{"job",done}});
        if(c.kind=="trim"){
            require(done.value("status")=="completed"&&after.value("revision").toInteger()==before.value("revision").toInteger()+1,"actual semantic edit completion");
            const auto edited=ScopeEvidence::referenceRow(after,rid);
            require(edited.value("inMs")==300&&edited.value("durationMs")==1000&&edited.value("startMs")==row.value("startMs"),"actual fixed placement trim");
            for(auto v:before.value("clips").toArray()){auto peer=v.toObject();if(peer.value("id")!=rid)require(ScopeEvidence::referenceRow(after,peer.value("id").toString())==peer,"unchanged actual peer row");}
            const auto steps=done.value("scopeBoundSteps").toArray();require(steps.size()==1,"one independently bound step");
            const auto jid=done.value("id").toString(),sid=steps.first().toObject().value("stepId").toString();
            const auto receipt=db.get("scopedWriteReceipts",jid+"/"+sid);
            require(receipt.value("afterHash")==ScopeEvidence::snapshotHash(after)&&db.applied("delta/"+pid+"/"+jid+"/"+sid),"actual native receipt");
            storeProof(QDir(baseDir).filePath("receipt.json"),receipt);
            studio.exportTo(QUrl::fromLocalFile(out));waitFor([&]{return QFileInfo(out).size()>0&&!media.exporting();},"actual edited MP4");
            const auto frame=QDir(baseDir).filePath("retained.png");
            const auto at=QString::number((row.value("startMs").toInteger()+500)/1000.,'f',3);
            require(QProcess::execute("ffmpeg",{"-nostdin","-v","error","-ss",at,"-i",out,"-frames:v","1","-y",frame})==0&&
                colorFraction(QImage(frame),c.wanted==1)>.75,"actual rendered retained source");
            studio.undo();require(db.get("documents",pid).value("clips")==before.value("clips"),"native exact undo");
            studio.redo();require(db.get("documents",pid).value("clips")==after.value("clips"),"native exact redo");
        }else{
            require(after==expected&&!db.hasRoundEdits(pid,done.value("id").toString())&&done.value("outputPath").toString().isEmpty(),"zero native edit/export");
            if(c.kind=="advice")require(done.value("status")=="completed"&&done.value("stage")=="dialogue_answer","actual pure advice completed");
            else if(c.kind=="read")require(done.value("readEvidenceHostAnswer")==true&&!done.value("reply").toString().contains("未核实的模型叙述"),"host-verified actual source answer");
            else require(done.value("status")!="completed","unsafe or missing scope must not complete edit");
        }
        require(ep.posts.size()<=1,"no extra model call");final=db.get("documents",pid);
    }
    {
        MediaEngine media;Studio reopened(path,&media);Store db(path);
        reopened.openProject(pid);
        require(db.get("documents",pid).value("clips")==final.value("clips")&&db.get("documents",pid).value("assets")==final.value("assets"),"cold persisted timeline and assets");
    }
    require(hashFile(red)==hR&&hashFile(blue)==hB&&hashFile(green)==hG,"actual original source bytes unmodified");
}
}
#ifndef ANTCUT_OWNER_ARB_FIXTURE_ONLY
int main(int argc,char**argv){
    QGuiApplication app(argc,argv);app.setQuitOnLastWindowClosed(false);
    const auto capture=qEnvironmentVariable("ANTCUT_OWNER_ARB_CAPTURE");
    require(!capture.isEmpty()&&QDir().mkpath(capture),"private capture");
    QTemporaryDir t(QDir(capture).filePath("owner-arb-XXXXXX"));require(t.isValid(),"private isolated case root");t.setAutoRemove(false);
    const auto red=video(t,"PRIVACY_RED.mp4","red"),blue=video(t,"PRIVACY_BLUE.mp4","blue"),green=video(t,"PRIVACY_GREEN.mp4","green");
    const QList<Case> cases{
        {"off-advice","讨论一下剪辑思路","advice",0,false},
        {"off-direction","第一段太长了，节奏快一点","trim",0,false},
        {"advice","聊聊第二段素材的剪辑取舍，不要动草稿","advice"},
        {"advice-two","想探讨一下叙事的取舍，给我两种思路","advice"},
        {"source-advice","探讨一下构图层次，第二段视频的画面里有什么，不要动草稿","read",1},
        {"first-direction","其余片段不动，第二段视频，剪短一点","trim",1},
        {"second-direction","第一段视频有点长，剪短一点，其他视频保持原样，其他轨道不动","trim",0},
        {"third-direction","第二段视频，缩短一些","trim",1},
        {"unknown-target","第八段视频，缩短一些","negative"},
        {"conflict","聊聊第一段是否值得删除，删掉第二段，不要动草稿","negative"},
        {"wrong-alias","第二段视频，剪短一点，其他视频不变","wrong",1},
        {"stale-peer","其余片段不动，第一段视频，缩短一点","stale",0}
    };
    int passed=0;
    for(const auto&c:cases){
        try{runCase(c,t,red,blue,green);++passed;std::cerr<<"PASS "<<qPrintable(c.name)<<"\n";}
        catch(const std::exception&e){std::cerr<<"FAIL "<<qPrintable(c.name)<<" "<<e.what()<<"\n";}
    }
    std::cout<<"OWNER_ARB_ACTUAL "<<passed<<"/"<<cases.size()<<" path="<<qPrintable(t.path())<<"\n";
    return passed==cases.size()?0:1;
}

#endif // ANTCUT_OWNER_ARB_FIXTURE_ONLY
