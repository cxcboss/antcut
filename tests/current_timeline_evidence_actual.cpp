// A native Studio journey with actual recognition/Store data; the endpoint
// recognizes synthetic pixels independently and no subsequent inquiry posts.
#define main source_understanding_existing_main
#include "source_understanding_host_actual.cpp"
#undef main
#include "currenttimelineevidence.h"
#include "core/sourceunderstandingcatalog.h"
#include "turnexecutioncontract.h"
namespace C=SourceUnderstandingCatalog;
namespace E=CurrentTimelineEvidence;
namespace {
QString newJob(Store&db,const QString&pid,const QSet<QString>&before,const char*marker){
    QString id;
    wait([&]{for(auto v:db.list("jobs")){
        const auto row=v.toObject();const auto key=row.value("id").toString();
        if(!before.contains(key)&&row.value("projectId")==pid&&row.contains(marker)){id=key;return true;}
    }return false;},"new marked native job");
    return id;
}
QJsonObject byAsset(const QJsonObject&doc,const QString&aid){
    for(auto v:doc.value("clips").toArray())if(v.toObject().value("assetId")==aid)return v.toObject();
    return {};
}
QString prompt(qint64 a,qint64 b,bool speech=false){
    return QStringLiteral("选中片段在时间线%1毫秒到%2毫秒的%3？").arg(a).arg(b).arg(speech?"原话是什么":"画面是什么");
}
void verifyNoPost(Endpoint&ep,int count){
    QCoreApplication::processEvents();require(ep.models.size()==count&&!ep.pending,"local query called provider");
}
QString inquiry(Studio&s,Store&db,Endpoint&ep,int posts,const QString&pid,const QString&text,bool completed){
    const auto before=db.get("documents",pid);const auto jobs=jobIds(db);
    require(s.send(text),s.error());
    const auto id=newJob(db,pid,jobs,"currentTimelineEvidenceAtSend");
    wait([&]{verifyNoPost(ep,posts);return terminal(db.get("jobs",id));},"actual local timeline observation");
    const auto j=db.get("jobs",id);
    const auto after=db.get("documents",pid);
    const bool statusMatches=j.value("status")== (completed?"completed":"awaiting_input"),
        commandsEmpty=j.value("commands").toArray().isEmpty(),noRound=!db.hasRoundEdits(pid,id),
        receipt=db.applied("dialogue-terminal/"+id),documentEqual=after==before;
    // Preserve the original conjunction; independently report the actual
    // failed predicate if the fixture or product fails again.
    if(!(statusMatches&&commandsEmpty&&noRound&&receipt&&documentEqual))
        qCritical()<<"D2 actual terminal diagnostic"
            << "requested" << text << "expected" << (completed?"completed":"awaiting_input")
            << "status" << j.value("status") << "stage" << j.value("stage")
            << "reply" << j.value("reply") << "boundCertificate" << !j.value("currentTimelineEvidenceAtSend").toObject().isEmpty()
            << "commandsEmpty" << commandsEmpty << "noRound" << noRound << "receipt" << receipt
            << "documentEqual" << documentEqual << "beforeRev" << before.value("revision") << "afterRev" << after.value("revision");
    require(statusMatches&&commandsEmpty&&noRound&&receipt&&documentEqual,
        "query changed draft, lacked exact terminal receipt or coverage");
    verifyNoPost(ep,posts);
    return j.value("reply").toString();
}
}
int main(int argc,char**argv){
    QGuiApplication app(argc,argv);app.setQuitOnLastWindowClosed(false);
    qputenv("ANTCUT_CURRENT_TIMELINE_EVIDENCE_ENABLE","1");
    qputenv("ANTCUT_SOURCE_UNDERSTANDING_ENABLE","1");
    qputenv("ANTCUT_SOURCE_AUDIO_CACHE_ENABLE","1");
    try{
        QTemporaryDir tmp;require(tmp.isValid(),"isolated fixture required");
        const auto wav=qEnvironmentVariable("ANTCUT_OPTIONAL_VOICE_SYNTH_WAV"),expected=qEnvironmentVariable("ANTCUT_OPTIONAL_VOICE_SYNTH_SHA");
        require(C::fingerprint(expected)&&sha(wav)==expected,"qualified synthetic audio required");
        const auto blue=makeVideo(tmp,"scoped-blue","blue",wav),red=makeVideo(tmp,"scoped-red","red");
        const auto blueHash=sha(blue),redHash=sha(red),root=tmp.filePath("library");
        Endpoint ep;ep.captureImages=true;
        QString pid,aid,rid,clip,queue;int posts=0;
        QJsonObject finalDoc,catState;
        {
            MediaEngine media;Studio s(root,&media);Store db(root);
            require(s.saveConnection({{"id","evidence-loopback"},{"name","evidence-loopback"},{"kind","api"},{"model","image-model"},
                {"vision",true},{"visionModel","image-model"},{"visionAuto",false},{"endpoint",ep.url().section('?',0,0)}}),s.error());
            s.newProject("editable current evidence");pid=s.projectId();
            // This journey deliberately places the recognized sources by
            // hand only AFTER recognition. Default importUrls already
            // appends clips and would insert them a second time below.
            s.importBinUrls({QUrl::fromLocalFile(blue),QUrl::fromLocalFile(red)});
            wait([&]{return db.get("documents",pid).value("assets").toArray().size()==2;},"real source imports");
            require(db.get("documents",pid).value("clips").toArray().isEmpty(),"fixture bin import must not pre-place timeline");
            for(auto v:db.get("documents",pid).value("assets").toArray()){
                const auto row=v.toObject();
                if(QFileInfo(row.value("path").toString()).canonicalFilePath()==blue)aid=row.value("id").toString();
                else rid=row.value("id").toString();
            }
            require(!aid.isEmpty()&&!rid.isEmpty(),"actual asset IDs");
            s.setActiveConnectionId("evidence-loopback");
            const auto before=jobIds(db);s.reidentifyAllSource(true);
            const auto job=newJob(db,pid,before,"sourceUnderstandingQueue");
            queue=db.get("jobs",job).value("sourceUnderstandingQueue").toString();
            wait([&]{
                if(ep.pending){
                    const auto im=ep.lastImages.first();const auto color=im.pixelColor(im.width()/2,im.height()/2);
                    if(color.blue()>color.red()+70)answerVisual(ep,"blue",blueHash,blue);
                    else answerVisual(ep,"red",redHash,red);
                }
                return terminal(db.get("jobs",job));
            },"actual independent A2 recognition");
            require(db.get("jobs",job).value("status")=="completed"&&ep.models.size()==2,"actual source queue must finish");
            posts=ep.models.size();catState=C::state(db,queue);
            s.dropTimelineAsset(aid,0);
            s.dropTimelineAsset(rid,6000);
            auto doc=db.get("documents",pid);auto row=byAsset(doc,aid);clip=row.value("id").toString();
            const auto otherRow=byAsset(doc,rid);
            require(doc.value("clips").toArray().size()==2&&!clip.isEmpty()&&!otherRow.isEmpty()&&
                row.value("startMs")==0&&row.value("inMs")==0&&row.value("durationMs")==6000&&
                otherRow.value("startMs")==6000&&otherRow.value("inMs")==0&&otherRow.value("durationMs")==6000,
                "fixture must contain exactly two manually placed source intervals");
            s.setClipSelection({clip},clip);
            const auto beforeReply=inquiry(s,db,ep,posts,pid,prompt(0,row.value("durationMs").toInteger()),true);
            require(beforeReply.contains("blue frame")&&!beforeReply.contains("red frame"),"query crossed source scope");
            const auto originalSpeech=inquiry(s,db,ep,posts,pid,prompt(0,row.value("durationMs").toInteger(),true),true);
            require(originalSpeech.contains("转录待核对"),"actual source speech not returned");
            s.perform("volume",{{"clipId",clip},{"volume",0.0}});
            const auto mutedSpeech=inquiry(s,db,ep,posts,pid,prompt(0,row.value("durationMs").toInteger(),true),true);
            require(mutedSpeech.contains("静音")&&mutedSpeech.contains(originalSpeech),"current mute state and source speech conflated");
            s.perform("trim",{{"clipId",clip},{"inMs",500},{"durationMs",2000}});
            s.perform("setSpeed",{{"clipId",clip},{"speed",2.0}});
            s.perform("move",{{"clipId",clip},{"startMs",12000},{"magnetic",false}});
            doc=db.get("documents",pid);row=byAsset(doc,aid);
            require(row.value("volume")==0&&row.value("speed")==2&&row.value("inMs")==500,"manual edits not real");
            const auto start=row.value("startMs").toInteger(),end=start+row.value("durationMs").toInteger();
            const auto bound=E::bind(doc,{clip},E::parse(prompt(start,end)));
            require(bound&&bound->source.start==500&&bound->source.end==2500,"inverse edited map incorrect");
            s.setClipSelection({clip},clip);
            const auto editedReply=inquiry(s,db,ep,posts,pid,prompt(start,end),true);
            require(editedReply.contains("blue frame")&&!editedReply.contains("red frame")&&editedReply!=beforeReply,"updated source/time facts not recomputed");
            // Out-of-clip and multi-selection never read or fallback.
            inquiry(s,db,ep,posts,pid,prompt(start,end+1),false);
            const auto other=byAsset(doc,rid).value("id").toString();
            s.setClipSelection({clip,other},clip);inquiry(s,db,ep,posts,pid,prompt(start,end),false);
            s.undo();const auto undoDoc=db.get("documents",pid),undoRow=byAsset(undoDoc,aid);
            const auto us=undoRow.value("startMs").toInteger(),ue=us+undoRow.value("durationMs").toInteger();
            s.setClipSelection({clip},clip);inquiry(s,db,ep,posts,pid,prompt(us,ue),true);
            s.redo();finalDoc=db.get("documents",pid);
            require(ScopeEvidence::semanticHash(doc)==ScopeEvidence::semanticHash(finalDoc),"local query corrupted native undo/redo");
            // Identical bytes imported in another project do not inherit
            // the first project's queue receipt.
            s.newProject("separate unrecognized project");const auto otherPid=s.projectId();
            s.importBinUrls({QUrl::fromLocalFile(blue)});
            wait([&]{return db.get("documents",otherPid).value("assets").toArray().size()==1;},"peer same-byte import");
            require(db.get("documents",otherPid).value("clips").toArray().isEmpty(),"peer bin import must not pre-place timeline");
            const auto otherAid=db.get("documents",otherPid).value("assets").toArray().first().toObject().value("id").toString();
            s.dropTimelineAsset(otherAid,0);
            const auto peer=byAsset(db.get("documents",otherPid),otherAid);const auto peerClip=peer.value("id").toString();
            require(!peerClip.isEmpty()&&peer.value("startMs")==0&&peer.value("inMs")==0&&
                peer.value("durationMs")==6000&&db.get("documents",otherPid).value("clips").toArray().size()==1,
                "peer must contain exactly one manually placed source interval");
            s.setClipSelection({peerClip},peerClip);inquiry(s,db,ep,posts,otherPid,prompt(0,peer.value("durationMs").toInteger()),false);
            require(ScopeEvidence::semanticHash(db.get("documents",pid))==ScopeEvidence::semanticHash(finalDoc),"peer query altered first project");
            require(C::state(db,queue)==catState&&sha(blue)==blueHash&&sha(red)==redHash,"recognition cache/original changed");
        }
        {
            MediaEngine media;Studio s(root,&media);Store db(root);s.openProject(pid);s.resumeAfterOpen();
            const auto doc=db.get("documents",pid),row=byAsset(doc,aid);
            require(ScopeEvidence::semanticHash(doc)==ScopeEvidence::semanticHash(finalDoc),"cold edited state changed");
            const auto start=row.value("startMs").toInteger(),end=start+row.value("durationMs").toInteger();
            s.setClipSelection({clip},clip);inquiry(s,db,ep,posts,pid,prompt(start,end),true);
            // Preserve length and mtime, but change actual bytes. Only
            // synthetic original is modified deliberately as stale control.
            QFile file(blue);require(file.open(QIODevice::ReadWrite),"stale fixture open");
            const auto mtime=file.fileTime(QFileDevice::FileModificationTime);
            require(file.seek(32),"stale position");const auto old=file.read(1);require(old.size()==1&&file.seek(32),"stale byte");
            require(file.write(QByteArray(1,char(old[0]^1)))==1&&file.flush()&&file.setFileTime(mtime,QFileDevice::FileModificationTime),"stale write");
            file.close();require(sha(blue)!=blueHash,"stale fixture unchanged");
            inquiry(s,db,ep,posts,pid,prompt(start,end),false);
            require(C::state(db,queue)==catState,"query republished source cache");
        }
        return 0;
    }catch(const std::exception&e){qCritical()<<e.what();return 1;}
}
