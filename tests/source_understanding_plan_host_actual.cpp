// Native two-stage actual fixture. The established manual source test owns
// its HTTP/JPEG/media helper, not this new planner acceptance oracle.
#define main manual_source_understanding_regression_main
#include "source_understanding_host_actual.cpp"
#undef main
#include "sourceunderstandingplanproof.h"
#include "core/sourceunderstandingplan.h"
#include <cmath>

namespace SP=SourceUnderstandingPlanProof;
namespace CP=SourceUnderstandingCatalog;
namespace {
QString newMarkedJob(Store&db,const QSet<QString>&before,const QString&project,bool recognition){
    QString id;
    wait([&]{
        for(auto v:db.list("jobs")){
            const auto j=v.toObject();const auto key=j.value("id").toString();
            if(before.contains(key)||j.value("projectId")!=project)continue;
            if(recognition?j.contains("sourceUnderstandingQueue"):j.contains("sourceUnderstandingPlanAtSend")){id=key;return true;}
        }return false;
    },"actual native marked source job",30000);
    return id;
}
QString sendPlan(Studio&s,Store&db,const QString&pid,const QString&prompt){
    const auto before=jobIds(db);require(s.send(prompt),s.error());
    return newMarkedJob(db,before,pid,false);
}
void quiet(Endpoint&ep,int count,int ms=400){
    QElapsedTimer t;t.start();while(t.elapsed()<ms){QCoreApplication::processEvents(QEventLoop::AllEvents,20);QThread::msleep(4);}
    require(ep.models.size()==count&&!ep.pending,"unexpected request");
}
QJsonObject actualPlannerPayload(Endpoint&ep,const QString&prompt,const QStringList&privateMarkers){
    require(ep.pending&&ep.models.last()=="edit-model"&&ep.imageCount==0,"independent text-only selected planner request missing");
    const auto request=QJsonDocument::fromJson(ep.lastRaw).object();const auto messages=request.value("messages").toArray();
    require(request.value("model")=="edit-model"&&messages.size()==2,"actual planner model or envelope mismatch");
    const auto text=messages.last().toObject().value("content").toString();
    const auto payload=QJsonDocument::fromJson(text.toUtf8()).object();
    require(payload.size()==2&&payload.value("prompt")==prompt&&payload.value("projection").isObject(),"planner wire is not scoped B2 evidence");
    for(const auto&marker:privateMarkers)if(!marker.isEmpty())
        require(!ep.lastRaw.contains(marker.toUtf8()),"private file/project/receipt reached planner");
    for(const auto*key:{"sourceUnderstandingEnvelope","plannerRoute","payloadJson","apiKey","catalogKey","rawRef","contentId","peer-canary"})
        require(!ep.lastRaw.contains(key),"private proof/peer data reached planner");
    const auto projection=payload.value("projection").toObject();
    require(projection.value("sourceAccess")=="explicit_source_evidence"&&projection.value("status")=="scoped_projection"&&
        projection.value("writeAuthority")==false&&projection.value("clips").toArray().isEmpty()&&
        projection.value("sources").toArray().size()==2,"whole source permission not independently scoped");
    return projection;
}
QJsonObject candidate(const QJsonObject&projection){
    QJsonObject blue,red;
    for(auto v:projection.value("sources").toArray()){
        const auto source=v.toObject(),obs=source.value("observations").toObject();
        require(source.value("evidenceStatus")=="observations_only","unqualified source reached planner");
        const auto frames=obs.value("frames").toArray();require(!frames.isEmpty(),"no actual per-frame evidence");
        for(auto f:frames){
            const auto frame=f.toObject();const auto at=frame.value("sampleMs").toInteger(-1);
            if(at<0||at>=2000)continue;
            const auto scene=frame.value("scene").toString();
            QJsonObject choice{{"sourceAlias",source.value("source")},{"inMs",0},{"durationMs",2000},
                {"evidenceUses",QJsonArray{QJsonObject{{"kind","frame"},{"ordinal",frame.value("id")}}}}};
            if(scene=="blue frame"){blue=choice;require(!obs.value("speech").toArray().isEmpty(),"independent ASR missing from scoped planner");}
            if(scene=="red frame"){red=choice;require(obs.value("speech").toArray().isEmpty(),"silent peer fabricated speech");}
        }
    }
    require(!blue.isEmpty()&&!red.isEmpty()&&blue.value("sourceAlias")!=red.value("sourceAlias"),"actual two observed sources not selectable");
    return {{"version",1},{"disposition","assemble"},{"segments",QJsonArray{blue,red}}};
}
void respond(Endpoint&ep,const QJsonObject&c){ep.answer(5,0,QString::fromUtf8(QJsonDocument(c).toJson(QJsonDocument::Compact)));}
QByteArray decode(const QString&file,QStringList options){
    QProcess p;p.start(AudioTiming::executable("ffmpeg"),QStringList{"-nostdin","-v","error","-i",file}+options);
    require(p.waitForFinished(30000)&&p.exitStatus()==QProcess::NormalExit&&p.exitCode()==0,"actual decode failed");
    return p.readAllStandardOutput();
}
double energy(const QByteArray&pcm,int first,int n){
    require(pcm.size()>=(first+n)*2,"actual PCM incomplete");double e=0;
    for(int i=first;i<first+n;++i){
        const auto bits=quint16(quint8(pcm[2*i]))|(quint16(quint8(pcm[2*i+1]))<<8);
        const auto value=qint16(bits);e+=double(value)*value;
    }return std::sqrt(e/n);
}
double correlation(const QByteArray&a,const QByteArray&b,int start,int count){
    auto sample=[](const QByteArray&bytes,int i){
        return double(qint16(quint16(quint8(bytes[2*i]))|(quint16(quint8(bytes[2*i+1]))<<8)));
    };
    require(a.size()>=(start+count+320)*2&&b.size()>=(start+count+320)*2,"actual PCM correlation incomplete");
    double best=-1;
    for(int shift=-320;shift<=320;shift+=4){
        double x=0,y=0,xy=0;
        for(int i=start;i<start+count;i+=2){const auto v=sample(a,i),w=sample(b,i+shift);x+=v*v;y+=w*w;xy+=v*w;}
        if(x>0&&y>0)best=qMax(best,xy/std::sqrt(x*y));
    }return best;
}
void rendered(const QString&mp4,const QString&originalBlue){
    const auto before=decode(originalBlue,{"-map","0:a:0","-ac","1","-ar","16000","-f","s16le","-"});
    const auto pcm=decode(mp4,{"-map","0:a:0","-ac","1","-ar","16000","-f","s16le","-"});
    // Diagnostic output only. Preserve the exact first failed oracle
    // below, including sample windows, correlation and thresholds.
    auto windows=[](const char *label,const QByteArray &bytes){
        std::cerr<<label<<" decoded_samples="<<bytes.size()/2<<" duration_from_samples="<<double(bytes.size()/2)/16000.;
        for(int start:{0,4000,8000,12000,16000,20000,24000,28000,32000,36000,40000,44000,48000,52000,56000,60000})
            if(bytes.size()>=(start+4000)*2)std::cerr<<" rms["<<start<<","<<start+4000<<")="<<energy(bytes,start,4000);
        if(bytes.size()>=(4000+20000)*2)std::cerr<<" original_rms[4000,24000)="<<energy(bytes,4000,20000);
        if(bytes.size()>=(40000+16000)*2)std::cerr<<" original_rms[40000,56000)="<<energy(bytes,40000,16000);
        std::cerr<<"\n";
    };
    windows("SOURCE_PLAN_INPUT_PCM",before);windows("SOURCE_PLAN_OUTPUT_PCM",pcm);
    if(before.size()>=(4000+18000+320)*2&&pcm.size()>=(4000+18000+320)*2)
        std::cerr<<"SOURCE_PLAN_ORIGINAL_CORRELATION start=4000 count=18000 value="<<correlation(before,pcm,4000,18000)<<"\n";
    const auto pixels=decode(mp4,{"-vf","fps=4,scale=1:1","-pix_fmt","rgb24","-f","rawvideo","-"});
    std::cerr<<"SOURCE_PLAN_OUTPUT_RGB samples="<<pixels.size()/3<<" pixels=";
    for(int i=0;i+2<pixels.size();i+=3)std::cerr<<"("<<int(quint8(pixels[i]))<<","<<int(quint8(pixels[i+1]))<<","<<int(quint8(pixels[i+2]))<<")";
    std::cerr<<"\n";
    for(const auto&path:{originalBlue,mp4}){
        QProcess probe;probe.start(AudioTiming::executable("ffprobe"),{"-v","error","-show_entries",
            "format=duration:stream=index,codec_type,duration,start_time,sample_rate","-of","json",path});
        if(probe.waitForFinished(30000)&&probe.exitCode()==0)
            std::cerr<<"SOURCE_PLAN_FFPROBE "<<probe.readAllStandardOutput().toStdString()<<"\n";
    }
    require(pcm.size()>=(int(3.7*16000))*2&&pcm.size()<=int(4.2*16000)*2&&
        energy(before,4000,20000)>10&&energy(pcm,4000,20000)>5&&energy(pcm,40000,16000)<15&&
        correlation(before,pcm,4000,18000)>.65,"actual output audio not the observed selected original then no-audio source");
    require(pixels.size()>=42&&pixels.size()<=54&&pixels.size()%3==0,"actual output duration/frame samples");
    for(int i=0;i<pixels.size()/3;++i){
        const int r=quint8(pixels[3*i]),g=quint8(pixels[3*i+1]),b=quint8(pixels[3*i+2]);
        require(i<8?b>r+70&&b>g+70:r>b+70&&r>g+70,"native export not observed source order");
    }
}
void noWrite(Store&db,const QString&pid,const QString&id,const QJsonObject&before){
    require(!db.hasRoundEdits(pid,id)&&ScopeEvidence::semanticHash(db.get("documents",pid))==ScopeEvidence::semanticHash(before)&&
        db.get("jobs",id).value("status")!="completed","unexpected native publication");
}
}
int main(int argc,char**argv){
    QGuiApplication app(argc,argv);app.setQuitOnLastWindowClosed(false);
    qputenv("ANTCUT_EMPTY_CREATIVE_V2_ENABLE","1");qputenv("ANTCUT_SOURCE_UNDERSTANDING_ENABLE","1");
    qputenv("ANTCUT_SOURCE_AUDIO_CACHE_ENABLE","1");qputenv("ANTCUT_SOURCE_UNDERSTANDING_PLAN_ENABLE","1");
    try{
        QTemporaryDir tmp;require(tmp.isValid(),"isolated fixture required");
        const auto wav=qEnvironmentVariable("ANTCUT_OPTIONAL_VOICE_SYNTH_WAV"),expected=qEnvironmentVariable("ANTCUT_OPTIONAL_VOICE_SYNTH_SHA");
        require(CP::fingerprint(expected)&&sha(wav)==expected,"qualified synthetic audio required");
        const auto blue=makeVideo(tmp,"PRIVATE-blue","blue",wav),red=makeVideo(tmp,"PRIVATE-red","red"),peer=makeVideo(tmp,"peer-canary","yellow");
        const auto blueHash=sha(blue),redHash=sha(red),peerHash=sha(peer),root=tmp.filePath("library");
        require(CP::fingerprint(blueHash)&&CP::fingerprint(redHash)&&CP::fingerprint(peerHash)&&
            blueHash!=redHash&&blueHash!=peerHash&&redHash!=peerHash,"peer canary source is not independently distinguishable");
        // Short descriptive words should not be blanket-blocked.
        const QJsonObject ordinary{{"name","blue"},{"assets",QJsonArray{QJsonObject{{"name","红"}}}}};
        require(!SP::privatePrompt("蓝色和红色，blue sky",ordinary)&&SP::privatePrompt("不要用「blue」",ordinary)&&
            SP::privatePrompt("选择「红」这个素材",ordinary),"private literal guard overblocks ordinary colour terms or misses quoted names");
        const QString prompt="做一部约4秒旅行短片，让观众感到安静舒适，不添加字幕和音乐，保留原声";
        QString pid,peerPid,blueId,redId,planJob;
        QJsonObject initial,after,receipt;
        Endpoint ep;ep.captureImages=true;
        QStringList privateMarkers{blue,red,peer,blueHash,redHash,peerHash,"PRIVATE-blue","PRIVATE-red"};
        {
            MediaEngine media;Studio studio(root,&media);Store db(root);
            for(const auto&entry:{qMakePair(QString("vision-loopback"),QString("image-model")),qMakePair(QString("planner-loopback"),QString("edit-model"))})
                require(studio.saveConnection({{"id",entry.first},{"name",entry.first},{"kind","api"},{"model",entry.second},
                    {"vision",entry.first=="vision-loopback"},{"visionModel",entry.second},{"visionAuto",false},{"endpoint",ep.url().section('?',0,0)}}),studio.error());
            studio.newProject("peer-canary project");peerPid=studio.projectId();
            studio.importBinUrls({QUrl::fromLocalFile(peer)});
            wait([&]{return db.get("documents",peerPid).value("assets").toArray().size()==1&&!studio.busy();},"actual peer import");
            const auto peerBefore=db.get("documents",peerPid);
            require(peerBefore.value("clips").toArray().isEmpty(),"peer bin import must not place a timeline row");
            // Preserve the exact original owner request. The actual
            // ordinary parser may clarify it before the dedicated marked
            // route; this is a valid privacy-preserving no-write outcome.
            studio.newProject("private label fixture");const auto privatePid=studio.projectId();
            studio.importBinUrls({QUrl::fromLocalFile(blue),QUrl::fromLocalFile(red),QUrl::fromLocalFile(peer)});
            wait([&]{return db.get("documents",privatePid).value("assets").toArray().size()==3&&!studio.busy();},"private omitted source fixture");
            const auto privateInitial=db.get("documents",privatePid);
            require(privateInitial.value("clips").toArray().isEmpty(),"private omission fixture must be a genuinely empty timeline");
            studio.setActiveConnectionId("planner-loopback");
            const QString privatePrompt="做一部约4秒旅行短片，不用「peer-canary.mp4」素材，不添加字幕和音乐，保留原声";
            const auto priorPrivateJobs=jobIds(db);
            require(studio.send(privatePrompt),studio.error());
            QString privateJob;
            wait([&]{
                for(auto v:db.list("jobs")){
                    const auto j=v.toObject();const auto id=j.value("id").toString();
                    if(!priorPrivateJobs.contains(id)&&j.value("projectId")==privatePid&&j.value("prompt")==privatePrompt){
                        privateJob=id;return terminal(j);
                    }
                }
                return false;
            },"private omitted label ordinary clarification");
            const auto blocked=db.get("jobs",privateJob);
            const bool markedPrivacy=blocked.value("sourceUnderstandingPlanAtSend").isObject()&&
                blocked.value("reply")=="请描述画面，不用素材名。";
            // Earlier real nonempty-timeline import produced precisely
            // this ordinary refusal; retain it only if the actual grammar
            // also refuses the identical text on a genuine empty bin.
            const bool ordinaryPrivacy=!blocked.contains("sourceUnderstandingPlanAtSend")&&
                blocked.value("providerWholeClarification").isObject()&&blocked.value("reply")=="请明确镜头时长、数量或顺序。";
            require(blocked.value("status")=="awaiting_input"&&(markedPrivacy||ordinaryPrivacy)&&
                !blocked.value("sourceUnderstandingPlanAttempted").toBool()&&!blocked.contains("sourceUnderstandingPlanSeal")&&
                blocked.value("commands").toArray().isEmpty(),"original omitted label did not stop at a verified privacy refusal");
            noWrite(db,privatePid,privateJob,privateInitial);quiet(ep,0);
            studio.newProject("安静舒适自然温暖");pid=studio.projectId();privateMarkers.append(pid);privateMarkers.append(peerPid);
            studio.importBinUrls({QUrl::fromLocalFile(blue),QUrl::fromLocalFile(red)});
            wait([&]{return db.get("documents",pid).value("assets").toArray().size()==2&&!studio.busy();},"actual imported short videos");
            initial=db.get("documents",pid);
            require(initial.value("clips").toArray().isEmpty(),"actual empty-bin source plan cannot begin with timeline rows");
            for(auto v:initial.value("assets").toArray()){
                const auto row=v.toObject();const auto path=QFileInfo(row.value("path").toString()).canonicalFilePath();
                if(path==blue)blueId=row.value("id").toString();if(path==red)redId=row.value("id").toString();
            }
            require(!blueId.isEmpty()&&!redId.isEmpty(),"actual source IDs missing");
            privateMarkers.append(blueId);privateMarkers.append(redId);
            quiet(ep,0);
            studio.setActiveConnectionId("planner-loopback");
            // Same validated descriptive brief form as the positive
            // owner prompt, with the actual current project label present.
            // The project name is minted by native newProject, not a
            // synthetic provider or injected private-marker object.
            require(initial.value("name")=="安静舒适自然温暖","actual private project label missing");
            const auto selectedLabel=sendPlan(studio,db,pid,"做一部约4秒旅行短片，让观众感到安静舒适自然温暖，不添加字幕和音乐，保留原声");
            wait([&]{return terminal(db.get("jobs",selectedLabel));},"private selected label clarification");
            const auto selectedBlocked=db.get("jobs",selectedLabel);
            require(selectedBlocked.value("status")=="awaiting_input"&&selectedBlocked.value("reply")=="请描述画面，不用素材名。"&&
                !selectedBlocked.value("sourceUnderstandingPlanAttempted").toBool(),"actual marked project label escaped host boundary");
            noWrite(db,pid,selectedLabel,initial);quiet(ep,0);
            // A planning request without any A2 evidence cannot start
            // recognition automatically or send ungrounded media/planning.
            studio.setActiveConnectionId("planner-loopback");
            const auto missing=sendPlan(studio,db,pid,prompt);
            wait([&]{return terminal(db.get("jobs",missing));},"missing source observations");
            noWrite(db,pid,missing,initial);quiet(ep,0);
            studio.setActiveConnectionId("vision-loopback");const auto before=jobIds(db);
            studio.reidentifyAllSource(true);const auto qjob=newMarkedJob(db,before,pid,true);
            const auto queue=db.get("jobs",qjob).value("sourceUnderstandingQueue").toString();
            wait([&]{
                if(ep.pending){
                    require(ep.models.last()=="image-model"&&!ep.lastImages.isEmpty(),"recognition not actual independent visual model");
                    const auto image=ep.lastImages.first();
                    const auto p=image.pixelColor(image.width()/2,image.height()/2);
                    if(p.blue()>p.red()+70)answerVisual(ep,"blue",blueHash,blue);
                    else answerVisual(ep,"red",redHash,red);
                }
                return terminal(db.get("jobs",qjob));
            },"actual A2 independent source recognition");
            require(db.get("jobs",qjob).value("status")=="completed"&&ep.models.size()==2,"actual A2 must recognize exactly two short clips");
            const auto queueState=CP::state(db,queue);
            QJsonObject receipts;
            for(const auto&aid:{blueId,redId}){
                const auto item=CP::item(queueState,aid);const auto rid=item.value("chunks").toArray().first().toObject().value("receiptId").toString();
                const auto receipt=CP::verifiedReceipt(db,rid,db.get(CP::catalogSpace,item.value("catalogKey").toString()));
                require(!receipt.isEmpty(),"actual A2 receipt absent");receipts[aid]=rid;privateMarkers.append(rid);
                privateMarkers.append(receipt.value("rawRef").toString());privateMarkers.append(receipt.value("chunkId").toString());
            }
            noWrite(db,pid,missing,initial);studio.setActiveConnectionId("planner-loopback");
            planJob=sendPlan(studio,db,pid,prompt);
            wait([&]{return ep.pending||terminal(db.get("jobs",planJob));},"actual scoped planner");
            const auto projection=actualPlannerPayload(ep,prompt,privateMarkers);respond(ep,candidate(projection));
            wait([&]{return terminal(db.get("jobs",planJob));},"native one step actual assembly");
            const auto job=db.get("jobs",planJob);after=db.get("documents",pid);
            require(job.value("status")=="completed"&&job.value("outcomeVerified")==true&&
                CP::fingerprint(job.value("sourceUnderstandingPlanPostProof").toString())&&ep.models.size()==3&&
                job.value("commands").toArray().size()==1&&db.hasRoundEdits(pid,planJob),"native verified plan didn't commit");
            const auto cmd=job.value("commands").toArray().first().toObject();const auto step=planJob+"/"+cmd.value("stepId").toString();
            receipt=db.get("wholeStyleWriteReceipts",step);
            require(receipt.value("sourceUnderstandingPlanSeal")==job.value("sourceUnderstandingPlanSeal")&&
                receipt.value("beforeHash")==ScopeEvidence::snapshotHash(initial)&&receipt.value("afterHash")==ScopeEvidence::snapshotHash(after)&&
                db.applied(step)&&db.applied("delta/"+pid+"/"+step)&&after.value("clips").toArray().size()==2,
                "actual one-step durable native receipt missing");
            require(studio.exportTasks().isEmpty(),"ordinary source plan exported without owner");
            for(const auto&aid:{blueId,redId})
                require(CP::item(CP::state(db,queue),aid).value("chunks").toArray().first().toObject().value("receiptId")==receipts.value(aid),
                    "planning reran or replaced source recognition");
            const auto out=tmp.filePath("actual-plan.mp4");studio.exportTo(QUrl::fromLocalFile(out));
            wait([&]{return QFileInfo(out).size()>0&&!media.exporting();},"actual separately authorized export");
            const auto capture=qEnvironmentVariable("ANTCUT_SOURCE_UNDERSTANDING_CAPTURE");
            if(!capture.isEmpty()){
                const auto folder=QDir(capture).filePath("render-diagnostic");
                require(QDir().mkpath(folder),"actual export diagnostic capture folder");
                for(const auto&file:{qMakePair(blue,QString("source-blue.mp4")),qMakePair(red,QString("source-red.mp4")),
                     qMakePair(peer,QString("source-peer.mp4")),qMakePair(wav,QString("source-speech.wav")),qMakePair(out,QString("actual-plan.mp4"))})
                    require(QFile::copy(file.first,QDir(folder).filePath(file.second)),"actual synthetic source/export capture");
            }
            std::cerr<<"SOURCE_PLAN_RENDER_SELECTION "<<QJsonDocument(cmd.value("segments").toArray()).toJson(QJsonDocument::Compact).toStdString()<<"\n";
            rendered(out,blue);
            require(sha(blue)==blueHash&&sha(red)==redHash&&sha(peer)==peerHash&&db.get("documents",peerPid)==peerBefore,
                "original source bytes or peer changed");
            studio.undoRound();require(ScopeEvidence::semanticHash(db.get("documents",pid))==ScopeEvidence::semanticHash(initial),"native plan round undo");
            studio.redo();require(ScopeEvidence::semanticHash(db.get("documents",pid))==ScopeEvidence::semanticHash(after),"native plan redo");
            quiet(ep,3);
        }
        {
            MediaEngine media;Studio studio(root,&media);Store db(root);studio.openProject(pid);studio.resumeAfterOpen();
            quiet(ep,3);require(db.get("jobs",planJob).value("status")=="completed"&&
                ScopeEvidence::semanticHash(db.get("documents",pid))==ScopeEvidence::semanticHash(after),"cold saved plan lost or repeated");
            // Undo restored real empty draft, but prior immutable receipt
            // remains audit history, not authority to repeat the old plan.
            studio.undoRound();const auto empty=db.get("documents",pid);
            require(empty.value("clips").toArray().isEmpty(),"actual restored draft not empty");
            studio.setActiveConnectionId("planner-loopback");
            auto bad=[&](const QString&mode){
                const auto original=db.get("documents",pid);const int posts=ep.models.size();const auto id=sendPlan(studio,db,pid,prompt);
                wait([&]{return ep.pending||terminal(db.get("jobs",id));},"actual pending planner negative");
                require(ep.pending,"negative did not reach actual planner");
                auto payload=actualPlannerPayload(ep,prompt,privateMarkers),reply=candidate(payload);
                if(mode=="alias"||mode=="extra"){
                    auto shots=reply.value("segments").toArray();auto first=shots.first().toObject();
                    if(mode=="alias")first["sourceAlias"]="s999";else first["assetId"]="peer-canary";
                    shots[0]=first;reply["segments"]=shots;
                    respond(ep,reply);
                    wait([&]{
                        if(ep.pending){actualPlannerPayload(ep,prompt,privateMarkers);respond(ep,reply);}
                        return terminal(db.get("jobs",id));},"malformed planner bounded rejection");
                    require(ep.models.size()<=posts+2,"host issued correction/fallback POST");
                }else if(mode=="cancel"){
                    studio.cancelJob(id);respond(ep,reply);
                    wait([&]{return terminal(db.get("jobs",id));},"actual planner cancel");
                    require(ep.models.size()==posts+1,"cancel caused replan");
                }else if(mode=="peer"){
                    studio.openProject(peerPid);respond(ep,reply);
                    wait([&]{return terminal(db.get("jobs",id));},"actual planner project switch");studio.openProject(pid);
                }else{
                    QFile changed(red);require(changed.open(QIODevice::Append)&&changed.write("synthetic drift")>0,"actual source mutation");changed.close();
                    require(sha(red)!=redHash,"source mutation not real");respond(ep,reply);
                    wait([&]{return terminal(db.get("jobs",id));},"actual held source drift");
                }
                noWrite(db,pid,id,original);quiet(ep,ep.models.size());
            };
            bad("alias");bad("extra");bad("cancel");bad("peer");
            // Metadata-only path must not activate new source-evidence
            // planning (nor auto recognize); ordinary local metadata remains local.
            studio.setActiveConnectionId("local");const auto prior=ep.models.size();const auto beforeJobs=jobIds(db);
            require(studio.send("这个项目有多少素材？"),studio.error());
            wait([&]{
                for(auto v:db.list("chat/"+pid)){
                    const auto m=v.toObject();
                    if(m.value("role")=="user"&&m.value("text")=="这个项目有多少素材？"&&
                       QStringList{"done","error","stopped"}.contains(m.value("status").toString()))return true;
                }
                return false;
            },"ordinary metadata local");
            for(auto v:db.list("jobs")){const auto j=v.toObject();if(!beforeJobs.contains(j.value("id").toString()))
                require(!j.contains("sourceUnderstandingPlanAtSend"),"metadata acquired source plan authority");}
            quiet(ep,prior);studio.setActiveConnectionId("planner-loopback");
            bad("drift");
            require(sha(blue)==blueHash&&sha(peer)==peerHash,"non-target source bytes changed");
        }
        std::cerr<<"SOURCE_UNDERSTANDING_PLAN_NATIVE_ACTUAL separate_models=1 evidence_only=1 native_receipt=1 export_pixels_pcm=1 undo_cold=1 negative_zero_write=1\n";
        return 0;
    }catch(const std::exception&e){std::cerr<<e.what()<<"\n";return 1;}
}
