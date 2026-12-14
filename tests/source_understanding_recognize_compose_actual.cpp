// Independent actual native recognition-to-edit journey. Only deliberately
// generated fixture media and an in-process local HTTP endpoint are used.
#define main existing_source_understanding_fixture_main
#include "source_understanding_host_actual.cpp"
#undef main
#include "providerwholescope.h"
#include "sourceunderstandingplanproof.h"
#include "native_acceptance_capture.h"
#include <cmath>
namespace SP=SourceUnderstandingPlanProof;
namespace CP=SourceUnderstandingCatalog;
namespace {
QString parentJob(Store&db,const QString&pid,const QString&prompt){
    QString id;wait([&]{for(auto v:db.list("jobs")){const auto j=v.toObject();if(j.value("projectId")==pid&&j.value("prompt")==prompt){id=j.value("id").toString();return true;}}return false;},"parent created");return id;
}
void idle(Endpoint&ep,int count){
    QElapsedTimer t;t.start();while(t.elapsed()<400){QCoreApplication::processEvents(QEventLoop::AllEvents,20);QThread::msleep(4);}
    require(ep.models.size()==count&&!ep.pending,"unexpected provider request");
}
QString actualColor(const QImage &image){
    auto pixel=image.pixelColor(image.width()/2,image.height()/2);
    if(pixel.blue()>pixel.red()+65&&pixel.blue()>pixel.green()+65)return "blue";
    if(pixel.red()>pixel.blue()+65&&pixel.red()>pixel.green()+65)return "red";
    if(pixel.green()>pixel.red()+45&&pixel.green()>pixel.blue()+45)return "green";
    return {};
}
void observeActual(Endpoint&ep,const QHash<QString,QString>&digests,const QHash<QString,QString>&sources,bool invalid=false){
    require(ep.pending&&ep.models.last()=="image-model"&&ep.imageCount>0&&ep.lastImages.size()==ep.imageCount,"actual local visual wire");
    const auto frames=ep.lastPlan.value("frames").toArray();
    require(ep.lastPlan.size()==1&&frames.size()==ep.imageCount&&!ep.lastImages.isEmpty(),"visual scope must be source timestamps only");
    const auto label=actualColor(ep.lastImages.first());require(sources.contains(label),"foreign pixels sent");
    for(auto it=sources.begin();it!=sources.end();++it)require(!ep.lastRaw.contains(it.value().toUtf8())&&!ep.lastRaw.contains(digests.value(it.key()).toUtf8()),"private native source exposed");
    QJsonArray rows;
    if(!invalid)for(qsizetype i=0;i<frames.size();++i){
        const auto sample=frames.at(i).toObject();const auto at=sample.value("sampleMs").toInteger(-1),a=sample.value("startMs").toInteger(-1),b=sample.value("endMs").toInteger(-1);
        require(sample.size()==4&&at>=0&&a<=at&&at<b&&b<=6000&&actualColor(ep.lastImages.at(i))==label,"actual source window or colour mismatch");
        rows.append(QJsonObject{{"frameId",sample.value("frameId")},{"scene",label+" scene"},{"events",QJsonArray{}},{"visibleText",QJsonArray{}}});
    }
    ep.answer(3,0,QString::fromUtf8(QJsonDocument(QJsonObject{{"frames",rows}}).toJson(QJsonDocument::Compact)));
}
QByteArray decoded(const QString&file,QStringList args){
    QProcess p;p.start(AudioTiming::executable("ffmpeg"),QStringList{"-nostdin","-v","error","-i",file}+args);
    require(p.waitForFinished(30000)&&p.exitStatus()==QProcess::NormalExit&&p.exitCode()==0,"actual rendered bytes decode");return p.readAllStandardOutput();
}
double rms(const QByteArray&b,int start,int n){
    require(b.size()>=(start+n)*2,"actual audio samples");double power=0;
    for(int i=start;i<start+n;++i){const auto sample=qint16(quint16(quint8(b[2*i]))|(quint16(quint8(b[2*i+1]))<<8));power+=double(sample)*sample;}
    return std::sqrt(power/n);
}
void verifyMedia(const QString&mp4){
    const auto pixels=decoded(mp4,{"-vf","fps=4,scale=1:1","-pix_fmt","rgb24","-f","rawvideo","-"});require(pixels.size()==24*3,"6-second actual draft");
    for(int i=0;i<24;++i){const int r=quint8(pixels[i*3]),g=quint8(pixels[i*3+1]),b=quint8(pixels[i*3+2]);
        require(i<8?(g>r+45&&g>b+45):i<16?(b>r+65&&b>g+65):(r>b+65&&r>g+65),"actual planned source order");}
    const auto pcm=decoded(mp4,{"-map","0:a:0","-ac","1","-ar","16000","-f","s16le","-"});
    require(pcm.size()>=int(5.9*16000)*2&&pcm.size()<=int(6.2*16000)*2&&rms(pcm,35000,20000)>5&&rms(pcm,4000,18000)<15&&rms(pcm,70000,18000)<15,"actual original-source sound and silent neighbours");
}
}
int main(int argc,char**argv){
    QGuiApplication app(argc,argv);app.setQuitOnLastWindowClosed(false);
    for(auto k:{"ANTCUT_SOURCE_UNDERSTANDING_ENABLE","ANTCUT_SOURCE_UNDERSTANDING_PLAN_ENABLE","ANTCUT_RECOGNIZED_WHOLE_VISUAL_ROUTE_ENABLE","ANTCUT_SOURCE_UNDERSTANDING_RECOGNIZE_COMPOSE_ENABLE","ANTCUT_PROVIDER_EGRESS_GUARD_ENABLE"})qputenv(k,"1");
    const auto mode=app.arguments().value(1,"positive");
    try{
        require(QStringList{"positive","deny","switch","cold","cancel","stale","invalid"}.contains(mode),"unknown fixture mode");
        QTemporaryDir tmp;require(tmp.isValid(),"test root");const auto root=tmp.filePath("library");
        const auto wav=qEnvironmentVariable("ANTCUT_OPTIONAL_VOICE_SYNTH_WAV"),wavSha=qEnvironmentVariable("ANTCUT_OPTIONAL_VOICE_SYNTH_SHA");
        require(CP::fingerprint(wavSha)&&sha(wav)==wavSha,"pinned synthetic voice source");
        QHash<QString,QString> sources{{"green",makeVideo(tmp,"OWNED-green","green")},{"blue",makeVideo(tmp,"OWNED-blue","blue",wav)},{"red",makeVideo(tmp,"OWNED-red","red")}};
        QHash<QString,QString> digests;for(auto it=sources.begin();it!=sources.end();++it)digests[it.key()]=sha(it.value());
        const auto peer=makeVideo(tmp,"OWNED-unrelated","yellow");const auto peerSHA=sha(peer);
        const QString prompt="把这些素材剪成一条纪录片，成片时长6秒，共3个镜头，每个镜头2秒，不添加字幕，不导出";
        require(ProviderWholeScope::recognizedWholePurpose(prompt).valid(),"fixture owner is independently legal");
        QString pid,peerPid,parent,owner,token;QJsonObject before,after,peerBefore,savedReceipt;Endpoint ep;ep.captureImages=true;
        {
            MediaEngine media;Studio studio(root,&media);Store db(root);
            require(studio.saveConnection({{"id","compose-loopback"},{"name","compose-loopback"},{"kind","api"},{"model","edit-model"},
                {"vision",true},{"visionModel","image-model"},{"visionAuto",false},{"endpoint",ep.url().section('?',0,0)}}),studio.error());
            studio.newProject("peer-canary-workspace");peerPid=studio.projectId();studio.importBinUrls({QUrl::fromLocalFile(peer)});
            wait([&]{return db.get("documents",peerPid).value("assets").toArray().size()==1&&!studio.busy();},"actual peer import");peerBefore=db.get("documents",peerPid);
            studio.newProject("current-canary-workspace");pid=studio.projectId();studio.importBinUrls({QUrl::fromLocalFile(sources.value("blue")),QUrl::fromLocalFile(sources.value("green")),QUrl::fromLocalFile(sources.value("red"))});
            wait([&]{return db.get("documents",pid).value("assets").toArray().size()==3&&!studio.busy();},"three actual imports");before=db.get("documents",pid);
            studio.setActiveConnectionId("compose-loopback");require(studio.send(prompt),studio.error());parent=parentJob(db,pid,prompt);
            wait([&]{return studio.sourceRecognitionConsent().value("state").toString()=="ready";},"one explicit consent preview");
            const auto consent=studio.sourceRecognitionConsent();token=consent.value("token").toString();owner=db.get("jobs",parent).value("messageId").toString();
            require(consent.value("action")=="compose"&&consent.value("sourceCount").toInt()==3&&!token.isEmpty()&&
                db.get("jobs",parent).value("stage")=="await_recognition"&&db.get("jobs",parent).value("status")=="awaiting_input"&&!studio.busy(),"parent must suspend without taking native slot");
            idle(ep,0);require(db.get("documents",pid)==before&&!db.hasRoundEdits(pid,parent),"no approval, no draft mutation");
            if(mode=="deny"){studio.discardSourceRecognitionPreview();studio.confirmSourceRecognition(token);idle(ep,0);}
            else if(mode=="switch"){studio.openProject(peerPid);studio.openProject(pid);studio.confirmSourceRecognition(token);idle(ep,0);}
            else if(mode!="cold"){
                studio.confirmSourceRecognition(token);studio.confirmSourceRecognition(token); // duplicate must not mint another queue
                QString child;wait([&]{for(auto v:db.list("jobs")){const auto j=v.toObject();if(j.value("analysisOnly")==true&&j.value("projectId")==pid){child=j.value("id").toString();return true;}}return false;},"actual approved child queue");
                if(mode=="cancel"){
                    studio.cancelJob(parent);wait([&]{return terminal(db.get("jobs",child));},"approved child cancelled");
                }else{
                    bool damaged=false;wait([&]{
                        if(ep.pending&&ep.models.last()=="image-model"){
                            if(mode=="stale"&&!damaged){const auto path=sources.value(actualColor(ep.lastImages.first()));QFile f(path);require(f.open(QIODevice::Append)&&f.write("owned-drift")==11,"owned fixture drift");f.close();damaged=true;}
                            observeActual(ep,digests,sources,mode=="invalid");
                        }
                        return ep.pending&&ep.models.last()=="edit-model"||db.get("jobs",parent).value("status")=="cancelled"||db.get("jobs",parent).value("status")=="failed";
                    },"approval, exactly current source evidence, then planner");
                    if(mode=="positive"){
                        require(ep.pending&&ep.models==QStringList{"image-model","image-model","image-model","edit-model"}&&ep.imageCount==0,"exact three visual requests and one text planner");
                        const auto body=QJsonDocument::fromJson(ep.lastRaw).object();const auto messages=body.value("messages").toArray();
                        const auto p=QJsonDocument::fromJson(messages.last().toObject().value("content").toString().toUtf8()).object();
                        const auto projection=p.value("projection").toObject();require(p.size()==2&&p.value("prompt")==prompt&&projection.value("sources").toArray().size()==3&&projection.value("writeAuthority")==false,"exact original owner and three qualified sources");
                        for(const auto&privateId:{pid,peerPid,parent,owner,peer,peerSHA})require(!ep.lastRaw.contains(privateId.toUtf8()),"native identity escaped");
                        QHash<QString,QJsonObject> segments;
                        for(auto v:projection.value("sources").toArray()){
                            const auto row=v.toObject();for(auto f:row.value("observations").toObject().value("frames").toArray()){
                                const auto frame=f.toObject();if(frame.value("sampleMs").toInteger(-1)>=0&&frame.value("sampleMs").toInteger(-1)<2000&&frame.value("coverage")=="sample_point_only")segments[frame.value("scene").toString()]=QJsonObject{{"sourceAlias",row.value("source")},{"inMs",0},{"durationMs",2000},{"evidenceUses",QJsonArray{QJsonObject{{"kind","frame"},{"ordinal",frame.value("id")}}}}};
                            }
                        }
                        require(segments.size()==3,"three qualified observation samples");
                        ep.answer(5,0,QString::fromUtf8(QJsonDocument(QJsonObject{{"version",1},{"disposition","assemble"},{"segments",QJsonArray{segments.value("green scene"),segments.value("blue scene"),segments.value("red scene")}}}).toJson(QJsonDocument::Compact)));
                        wait([&]{return terminal(db.get("jobs",parent))&&db.get("jobs",parent).value("stage")!="await_recognition";},"actual same parent native commit");
                        const auto job=db.get("jobs",parent);after=db.get("documents",pid);require(job.value("commands").toArray().size()==1,"one actual native command");const auto cmd=job.value("commands").toArray().first().toObject();const auto step=parent+"/"+cmd.value("stepId").toString();
                        savedReceipt=db.get("wholeStyleWriteReceipts",step);
                        require(job.value("status")=="completed"&&job.value("outcomeVerified")==true&&job.value("messageId")==owner&&job.value("prompt")==prompt&&
                            db.get("chat/"+pid,owner).value("text")==prompt&&db.hasRoundEdits(pid,parent)&&db.applied(step)&&db.applied("delta/"+pid+"/"+step)&&
                            savedReceipt.value("beforeHash")==ScopeEvidence::snapshotHash(before)&&savedReceipt.value("afterHash")==ScopeEvidence::snapshotHash(after)&&
                            after.value("clips").toArray().size()==3&&after.value("assets")==before.value("assets")&&studio.exportTasks().isEmpty(),"same immutable parent native one-round receipt and no automatic export");
                        const auto output=tmp.filePath("draft.mp4");studio.exportTo(QUrl::fromLocalFile(output));wait([&]{return QFileInfo(output).size()>0&&!media.exporting();},"explicit native rendered result");verifyMedia(output);
                        const auto cap=NativeAcceptanceCapture::folder("recognize-compose-owned");
                        NativeAcceptanceCapture::files(cap,{{sources.value("green"),"green.mp4"},{sources.value("blue"),"blue.mp4"},{sources.value("red"),"red.mp4"},{output,"draft.mp4"}});
                        NativeAcceptanceCapture::json(cap,"round.json",{{"before",before},{"after",after},{"job",job},{"receipt",savedReceipt},{"planner",p}});
                        studio.undoRound();require(ScopeEvidence::semanticHash(db.get("documents",pid))==ScopeEvidence::semanticHash(before),"actual one-round undo");
                        studio.redo();require(ScopeEvidence::semanticHash(db.get("documents",pid))==ScopeEvidence::semanticHash(after),"actual redo");idle(ep,4);
                    }else require(!ep.models.contains("edit-model")&&!db.hasRoundEdits(pid,parent),"unknown source coverage incorrectly granted planner");
                }
            }
            if(mode!="positive")require(!db.hasRoundEdits(pid,parent)&&ScopeEvidence::snapshotHash(db.get("documents",pid))==ScopeEvidence::snapshotHash(before),"negative path wrote editable draft");
            require(ScopeEvidence::snapshotHash(db.get("documents",peerPid))==ScopeEvidence::snapshotHash(peerBefore)&&sha(peer)==peerSHA,"peer scope changed");
        }
        {
            MediaEngine media;Studio studio(root,&media);Store db(root);studio.openProject(pid);const auto posts=ep.models.size();studio.resumeAfterOpen();
            if(mode=="cold")wait([&]{return db.get("jobs",parent).value("status")=="cancelled";},"lost local lease never recovers edit authority");
            if(mode=="positive")require(db.get("jobs",parent).value("status")=="completed"&&ScopeEvidence::semanticHash(db.get("documents",pid))==ScopeEvidence::semanticHash(after),"cold native draft receipt intact");
            else require(!db.hasRoundEdits(pid,parent)&&ScopeEvidence::snapshotHash(db.get("documents",pid))==ScopeEvidence::snapshotHash(before),"cold negative wrote result");
            if(mode!="cancel")idle(ep,posts);else require(ep.models.size()==posts,"cancelled child replayed");
        }
        if(mode!="stale")for(auto it=sources.begin();it!=sources.end();++it)require(sha(it.value())==digests.value(it.key()),"owned originals mutated");
        std::cout<<"RECOGNIZE_COMPOSE_NATIVE "<<mode.toStdString()<<" actual receipt/zero-write gate\n";return 0;
    }catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}
}
