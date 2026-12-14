// Independent B3d native three-source fixture; B3c's historical render
// oracle remains unchanged. Uses genuine bin imports, A2 recognition,
// separate visual/planning model requests, durable native transaction,
// and actual independent rendered PCM/RGB. Only synthetic local media.
#define main manual_source_understanding_regression_main
#include "source_understanding_host_actual.cpp"
#undef main
#include "sourceunderstandingplanproof.h"
#include "emptycreativeconstraints.h"
#include <cmath>

namespace SP=SourceUnderstandingPlanProof;
namespace CP=SourceUnderstandingCatalog;
namespace {
QString waitNewJob(Store&db,const QSet<QString>&before,const QString&pid,const QString&field=QString{}){
    QString result;
    wait([&]{for(auto v:db.list("jobs")){
        const auto j=v.toObject();const auto id=j.value("id").toString();
        if(!before.contains(id)&&j.value("projectId")==pid&&(field.isEmpty()||j.contains(field))){
            result=id;return true;}
    }return false;},"bounded native job",30000);
    return result;
}
QString send(Studio&s,Store&db,const QString&pid,const QString&prompt,bool marked=true){
    const auto before=jobIds(db);require(s.send(prompt),s.error());
    return waitNewJob(db,before,pid,marked?"sourceUnderstandingPlanAtSend":QString{});
}
void quiet(Endpoint&ep,int count,int ms=350){
    QElapsedTimer t;t.start();while(t.elapsed()<ms){QCoreApplication::processEvents(QEventLoop::AllEvents,20);QThread::msleep(4);}
    require(ep.models.size()==count&&!ep.pending,"unexpected actual external request");
}
void untouched(Store&db,const QString&pid,const QString&id,const QJsonObject&before){
    require(!db.hasRoundEdits(pid,id)&&ScopeEvidence::semanticHash(db.get("documents",pid))==ScopeEvidence::semanticHash(before)&&
        db.get("jobs",id).value("status")!="completed","unexpected native publication");
}
QJsonObject importBin(Studio&s,Store&db,const QString&pid,const QStringList&paths){
    QVariantList urls;for(const auto&path:paths)urls.append(QUrl::fromLocalFile(path));
    s.importBinUrls(urls);
    wait([&]{return db.get("documents",pid).value("assets").toArray().size()==paths.size()&&!s.busy();},"actual bin-only import");
    const auto doc=db.get("documents",pid);
    require(doc.value("clips").toArray().isEmpty(),"fixture must have actual empty timeline");
    return doc;
}
QString audibleVideo(const QTemporaryDir&tmp,const QString&speech){
    // A sustained low-amplitude deterministic tone makes the independent
    // audio measurement robust to long pauses in the approved speech WAV.
    // The same actual combined original bytes feed A2 and the native edit.
    const auto out=tmp.filePath("B3d-private-blue.mp4");
#ifdef Q_OS_WIN
    const QString encoder="libopenh264";
#else
    const QString encoder="libx264";
#endif
    const QStringList args{"-nostdin","-v","error","-f","lavfi","-i","color=blue:s=160x90:r=25:d=6",
        "-i",speech,"-f","lavfi","-i","sine=frequency=503:sample_rate=16000:duration=6",
        "-filter_complex","[1:a]aresample=16000,apad=pad_dur=6[a];[2:a]volume=0.35[t];[a][t]amix=inputs=2:duration=longest:normalize=0[o]",
        "-map","0:v:0","-map","[o]","-t","6","-threads","1","-c:a","aac","-c:v",encoder,"-pix_fmt","yuv420p",out};
    require(QProcess::execute(AudioTiming::executable("ffmpeg"),args)==0,"actual deterministic speech+tone source");
    return QFileInfo(out).canonicalFilePath();
}
QString pixelKind(const QImage&im){
    require(!im.isNull(),"actual JPEG decode failed");
    const auto p=im.pixelColor(im.width()/2,im.height()/2);
    if(p.blue()>p.red()+70&&p.blue()>p.green()+70)return "blue";
    if(p.red()>p.blue()+70&&p.red()>p.green()+70)return "red";
    if(p.green()>p.red()+70&&p.green()>p.blue()+70)return "green";
    return "foreign";
}
void answerVision(Endpoint&ep,const QStringList&privateMarkers){
    require(ep.pending&&ep.models.last()=="image-model"&&!ep.lastImages.isEmpty()&&ep.textCount==1&&
        ep.lastImages.size()==ep.imageCount,"actual vision request missing");
    const auto frames=ep.lastPlan.value("frames").toArray();
    require(ep.lastPlan.size()==1&&frames.size()==ep.imageCount,"vision scope wire mismatch");
    for(const auto&marker:privateMarkers)require(!ep.lastRaw.contains(marker.toUtf8()),"vision leaked source identity");
    QJsonArray observations;QString kind;
    for(qsizetype i=0;i<frames.size();++i){
        const auto frame=frames.at(i).toObject();const auto color=pixelKind(ep.lastImages.at(i));
        require(color!="foreign"&&(kind.isEmpty()||kind==color)&&frame.size()==4&&
            frame.value("startMs").toInteger(-1)>=0&&frame.value("sampleMs").toInteger(-1)>=frame.value("startMs").toInteger()&&
            frame.value("sampleMs").toInteger(-1)<frame.value("endMs").toInteger()&&frame.value("endMs").toInteger()<=6000,
            "wrong source or scope at actual visual request");
        kind=color;
        const auto scene=color=="blue"?"blue quiet spoken introduction":color=="red"?"red quiet conclusion":"green busy unrelated scene";
        observations.append(QJsonObject{{"frameId",frame.value("frameId")},{"scene",scene},{"events",QJsonArray{}},{"visibleText",QJsonArray{}}});
    }
    ep.answer(3,0,QString::fromUtf8(QJsonDocument(QJsonObject{{"frames",observations}}).toJson(QJsonDocument::Compact)));
}
QJsonObject actualPlan(Endpoint&ep,const QString&prompt,const QStringList&privateMarkers){
    require(ep.pending&&ep.models.last()=="edit-model"&&ep.imageCount==0,"actual independent planning request missing");
    const auto request=QJsonDocument::fromJson(ep.lastRaw).object();
    const auto messages=request.value("messages").toArray();
    require(messages.size()==2,"actual planner envelope");
    const auto payload=QJsonDocument::fromJson(messages.last().toObject().value("content").toString().toUtf8()).object();
    require(payload.size()==2&&payload.value("prompt")==prompt,"actual owner brief not scoped");
    for(const auto&marker:privateMarkers)require(!ep.lastRaw.contains(marker.toUtf8()),"private path/identifier/receipt reached planner");
    for(const auto*key:{"sourceUnderstandingEnvelope","plannerRoute","payloadJson","contentId","catalogKey","rawRef"})
        require(!ep.lastRaw.contains(key),"private host proof reached planner");
    const auto projection=payload.value("projection").toObject();
    require(projection.value("sourceAccess")=="explicit_source_evidence"&&projection.value("status")=="scoped_projection"&&
        projection.value("writeAuthority")==false&&projection.value("clips").toArray().isEmpty()&&
        projection.value("sources").toArray().size()==3,"authorized collection projected incompletely");
    QJsonObject first,last;int unrelated=0;
    for(auto v:projection.value("sources").toArray()){
        const auto source=v.toObject(),obs=source.value("observations").toObject();
        require(source.value("evidenceStatus")=="observations_only","authorized source silently skipped");
        const auto frames=obs.value("frames").toArray();
        require(!frames.isEmpty(),"actual sampled observation absent");
        bool found=false;
        for(auto fv:frames){
            const auto f=fv.toObject();const auto scene=f.value("scene").toString();
            if(f.value("sampleMs").toInteger(-1)<0||f.value("sampleMs").toInteger()>=2000)continue;
            const QJsonObject shot{{"sourceAlias",source.value("source")},{"inMs",0},{"durationMs",2000},
                {"evidenceUses",QJsonArray{QJsonObject{{"kind","frame"},{"ordinal",f.value("id")}}}}};
            if(scene=="blue quiet spoken introduction"){
                require(!obs.value("speech").toArray().isEmpty(),"real independent speech missing");first=shot;found=true;
            }else if(scene=="red quiet conclusion"){
                require(obs.value("speech").toArray().isEmpty(),"red source fabricated speech");last=shot;found=true;
            }else if(scene=="green busy unrelated scene"){
                require(obs.value("speech").toArray().isEmpty(),"green source fabricated speech");
                ++unrelated;found=true;
            }
            if(found)break;
        }
        require(found,"actual selected/rejected source lacks observed point");
    }
    require(!first.isEmpty()&&!last.isEmpty()&&unrelated==1&&first.value("sourceAlias")!=last.value("sourceAlias"),
        "all three actual sources weren't independently compared");
    // Select a relevant subset for this ordinary brief. Model never gets
    // native command authority, and the excluded C stays imported intact.
    return {{"version",1},{"disposition","assemble"},{"segments",QJsonArray{first,last}}};
}
void respond(Endpoint&ep,const QJsonObject&candidate){
    ep.answer(5,0,QString::fromUtf8(QJsonDocument(candidate).toJson(QJsonDocument::Compact)));
}
QByteArray decode(const QString&file,QStringList args){
    QProcess p;p.start(AudioTiming::executable("ffmpeg"),QStringList{"-nostdin","-v","error","-i",file}+args);
    require(p.waitForFinished(30000)&&p.exitStatus()==QProcess::NormalExit&&p.exitCode()==0,"independent actual decode failed");
    return p.readAllStandardOutput();
}
double sample(const QByteArray&bytes,int n){return qint16(quint16(quint8(bytes[2*n]))|(quint16(quint8(bytes[2*n+1]))<<8));}
double rms(const QByteArray&bytes,int from,int count){
    require(bytes.size()>=(from+count)*2,"actual PCM short");double sum=0;
    for(int i=from;i<from+count;++i){const auto x=sample(bytes,i);sum+=x*x;}
    return std::sqrt(sum/count);
}
double correlate(const QByteArray&src,const QByteArray&out){
    require(src.size()>=48000&&out.size()>=48000,"actual PCM short");
    double best=-1;
    for(int shift=-320;shift<=320;shift+=4){
        double x=0,y=0,xy=0;
        for(int i=4000;i<22000;i+=2){const auto a=sample(src,i),b=sample(out,i+shift);x+=a*a;y+=b*b;xy+=a*b;}
        if(x>0&&y>0)best=qMax(best,xy/std::sqrt(x*y));
    }return best;
}
void verifyRender(const QString&out,const QString&blue){
    const auto src=decode(blue,{"-map","0:a:0","-ac","1","-ar","16000","-f","s16le","-"});
    const auto pcm=decode(out,{"-map","0:a:0","-ac","1","-ar","16000","-f","s16le","-"});
    const auto rgb=decode(out,{"-vf","fps=4,scale=1:1","-pix_fmt","rgb24","-f","rawvideo","-"});
    require(pcm.size()>=2*int(3.7*16000)&&pcm.size()<=2*int(4.2*16000),"actual rendered audio duration");
    const auto a=rms(src,4000,20000),b=rms(pcm,4000,20000),silent=rms(pcm,40000,16000),corr=correlate(src,pcm);
    std::cerr<<"B3D_RENDER_PCM samples="<<pcm.size()/2<<" sourceRMS="<<a<<" outputRMS="<<b<<" silentRMS="<<silent<<" correlation="<<corr<<"\n";
    require(a>300&&b>100&&silent<15&&corr>.65,"actual original audible waveform selection or silent tail incorrect");
    require(rgb.size()>=42&&rgb.size()<=54&&rgb.size()%3==0,"actual rendered frame duration");
    for(int i=0;i<rgb.size()/3;++i){
        const auto r=quint8(rgb[3*i]),g=quint8(rgb[3*i+1]),b=quint8(rgb[3*i+2]);
        require(i<8?b>r+70&&b>g+70:r>b+70&&r>g+70,"actual subset RGB wrong");
    }
}
void capture(const QString&file,const QString&name){
    const auto dir=qEnvironmentVariable("ANTCUT_SOURCE_UNDERSTANDING_CAPTURE");
    if(!dir.isEmpty()){require(QDir().mkpath(dir)&&QFile::copy(file,QDir(dir).filePath(name)),"actual synthetic capture failed");}
}
}
int main(int argc,char**argv){
    QGuiApplication app(argc,argv);app.setQuitOnLastWindowClosed(false);
    qputenv("ANTCUT_EMPTY_CREATIVE_V2_ENABLE","1");qputenv("ANTCUT_SOURCE_UNDERSTANDING_ENABLE","1");
    qputenv("ANTCUT_SOURCE_AUDIO_CACHE_ENABLE","1");qputenv("ANTCUT_SOURCE_UNDERSTANDING_PLAN_ENABLE","1");
    try{
        require(!SP::boundedSourceCount(0)&&SP::boundedSourceCount(1)&&SP::boundedSourceCount(2)&&SP::boundedSourceCount(3)&&
            SP::boundedSourceCount(8)&&!SP::boundedSourceCount(9)&&SP::maxTotalSourceBytes==2*CP::maxSourceBytes,
            "host count and aggregate-byte scope contract");
        QTemporaryDir tmp;require(tmp.isValid(),"bounded fixture temp");
        const auto wav=qEnvironmentVariable("ANTCUT_OPTIONAL_VOICE_SYNTH_WAV"),wavHash=qEnvironmentVariable("ANTCUT_OPTIONAL_VOICE_SYNTH_SHA");
        require(CP::fingerprint(wavHash)&&sha(wav)==wavHash,"approved synthetic speech");
        const auto blue=audibleVideo(tmp,wav),red=makeVideo(tmp,"B3d-private-red","red"),
            green=makeVideo(tmp,"B3d-private-green","green"),peer=makeVideo(tmp,"B3d-private-peer","yellow");
        const auto blueHash=sha(blue),redHash=sha(red),greenHash=sha(green),peerHash=sha(peer);
        const QSet<QString> distinct{blueHash,redHash,greenHash,peerHash};
        require(distinct.size()==4&&std::all_of(distinct.cbegin(),distinct.cend(),[](const QString&h){return CP::fingerprint(h);}),
            "distinct actual synthetic sources required");
        const auto root=tmp.filePath("library");
        const QString prompt="做一部约4秒旅行短片，让观众感到安静舒适，不添加字幕和音乐，保留原声";
        Endpoint ep;ep.captureImages=true;
        QString pid,peerPid,aid,bid,cid,completed,driftJob;
        QJsonObject initial,after,peerBefore;
        QStringList markers{blue,red,green,peer,blueHash,redHash,greenHash,peerHash,"B3d-private"};
        {
            MediaEngine media;Studio studio(root,&media);Store db(root);
            for(const auto&entry:{qMakePair(QString("vision-loopback"),QString("image-model")),qMakePair(QString("planner-loopback"),QString("edit-model"))})
                require(studio.saveConnection({{"id",entry.first},{"name",entry.first},{"kind","api"},{"model",entry.second},
                    {"vision",entry.first=="vision-loopback"},{"visionModel",entry.second},{"visionAuto",false},{"endpoint",ep.url().section('?',0,0)}}),studio.error());
            studio.newProject("B3d foreign");peerPid=studio.projectId();peerBefore=importBin(studio,db,peerPid,{peer});
            markers.append(peerPid);
            // Real nine imported paths, no silent first-eight truncation.
            QStringList nine{blue,red,green};
            for(int i=0;i<6;++i){const auto copy=tmp.filePath(QString("limit-source-%1.mp4").arg(i));
                require(QFile::copy(i%2?red:green,copy),"limit fixture copy");nine.append(copy);}
            studio.newProject("B3d source cap");const auto capPid=studio.projectId();const auto capBefore=importBin(studio,db,capPid,nine);
            studio.setActiveConnectionId("planner-loopback");
            const auto capped=send(studio,db,capPid,prompt);
            wait([&]{return terminal(db.get("jobs",capped));},"nine-source bounded clarification");
            const auto capJob=db.get("jobs",capped);
            require(capJob.value("status")=="awaiting_input"&&capJob.value("reply")=="请选择1至8个视频。"&&
                !capJob.value("sourceUnderstandingPlanAttempted").toBool(),"nine-source scope did not stop before byte/provider work");
            untouched(db,capPid,capped,capBefore);quiet(ep,0);
            studio.newProject("B3d real subset");pid=studio.projectId();initial=importBin(studio,db,pid,{blue,red,green});
            markers.append(pid);
            for(auto v:initial.value("assets").toArray()){
                const auto a=v.toObject();const auto path=QFileInfo(a.value("path").toString()).canonicalFilePath();
                const auto id=a.value("id").toString();markers.append(id);
                if(path==blue)aid=id;if(path==red)bid=id;if(path==green)cid=id;
            }
            require(!aid.isEmpty()&&!bid.isEmpty()&&!cid.isEmpty(),"three actual identities");
            studio.setActiveConnectionId("planner-loopback");
            const auto missing=send(studio,db,pid,prompt);
            wait([&]{return terminal(db.get("jobs",missing));},"missing recognition");
            require(db.get("jobs",missing).value("status")=="awaiting_input"&&
                db.get("jobs",missing).value("reply")=="请先识别当前素材。","unknown source silently treated as rejected");
            untouched(db,pid,missing,initial);quiet(ep,0);
            // An explicit per-source coverage requirement outside this
            // qualified simple pilot must not degrade into subset editing.
            const QString each="做一部约4秒旅行短片，每个素材都必须选一段，不能遗漏任何一个，不添加字幕和音乐，保留原声";
            require(EmptyCreativeConstraints::unsupported(each),"each-source request not independently classified unsupported");
            const auto unsupported=send(studio,db,pid,each,false);
            wait([&]{return terminal(db.get("jobs",unsupported));},"explicit each-source unsupported clarification");
            const auto denied=db.get("jobs",unsupported);
            require(denied.value("status")=="awaiting_input"&&denied.value("providerWholeClarification").toObject().value("emptyCreativeUnsupported")==true&&
                !denied.contains("sourceUnderstandingPlanAtSend")&&denied.value("commands").toArray().isEmpty(),"unsupported each-source constraint was silently dropped");
            untouched(db,pid,unsupported,initial);quiet(ep,0);
            studio.setActiveConnectionId("vision-loopback");const auto beforeJobs=jobIds(db);
            studio.reidentifyAllSource(true);const auto recognized=waitNewJob(db,beforeJobs,pid,"sourceUnderstandingQueue");
            const auto queue=db.get("jobs",recognized).value("sourceUnderstandingQueue").toString();
            wait([&]{if(ep.pending)answerVision(ep,markers);return terminal(db.get("jobs",recognized));},"all three actual A2 observations");
            require(db.get("jobs",recognized).value("status")=="completed"&&ep.models.size()==3,"actual recognition incomplete");
            QJsonObject receipts;
            for(const auto&asset:{aid,bid,cid}){
                const auto item=CP::item(CP::state(db,queue),asset);
                const auto rid=item.value("chunks").toArray().first().toObject().value("receiptId").toString();
                const auto r=CP::verifiedReceipt(db,rid,db.get(CP::catalogSpace,item.value("catalogKey").toString()));
                require(!r.isEmpty(),"each actual qualified current receipt");
                receipts[asset]=rid;markers.append(rid);markers.append(r.value("rawRef").toString());markers.append(r.value("chunkId").toString());
            }
            studio.setActiveConnectionId("planner-loopback");
            const auto malformed=send(studio,db,pid,prompt);
            wait([&]{return ep.pending||terminal(db.get("jobs",malformed));},"bounded malformed in flight");
            auto bad=actualPlan(ep,prompt,markers);auto shots=bad.value("segments").toArray();
            auto shot=shots.first().toObject();shot["sourceAlias"]="s999";shots[0]=shot;bad["segments"]=shots;
            respond(ep,bad);
            const int malformedPosts=ep.models.size();
            wait([&]{if(ep.pending){actualPlan(ep,prompt,markers);respond(ep,bad);}return terminal(db.get("jobs",malformed));},"bounded malformed rejection");
            require(ep.models.size()<=malformedPosts+1,"host issued extra fallback request");untouched(db,pid,malformed,initial);
            const int posts=ep.models.size();
            completed=send(studio,db,pid,prompt);
            wait([&]{return ep.pending||terminal(db.get("jobs",completed));},"actual relevant subset plan");
            respond(ep,actualPlan(ep,prompt,markers));
            wait([&]{return terminal(db.get("jobs",completed));},"native subset commit and post SHA");
            const auto j=db.get("jobs",completed);after=db.get("documents",pid);
            const auto seal=db.get(SP::sealSpace,completed),cmd=j.value("commands").toArray().first().toObject();
            const auto step=completed+"/"+cmd.value("stepId").toString();const auto native=db.get("wholeStyleWriteReceipts",step);
            const auto rows=after.value("clips").toArray();
            require(j.value("status")=="completed"&&j.value("outcomeVerified")==true&&
                CP::fingerprint(j.value("sourceUnderstandingPlanPostProof").toString())&&ep.models.size()==posts+1&&
                seal.value("sources").toObject().size()==3&&rows.size()==2&&rows.first().toObject().value("assetId")==aid&&
                rows.last().toObject().value("assetId")==bid&&db.applied(step)&&db.applied("delta/"+pid+"/"+step)&&
                native.value("sourceUnderstandingPlanSeal")==j.value("sourceUnderstandingPlanSeal")&&
                native.value("afterHash")==ScopeEvidence::snapshotHash(after)&&after.value("assets")==initial.value("assets"),
                "actual relevant subset publication or excluded source protection failed");
            for(const auto&asset:{aid,bid,cid})
                require(CP::item(CP::state(db,queue),asset).value("chunks").toArray().first().toObject().value("receiptId")==receipts.value(asset),
                    "planner replaced independent prior recognition");
            require(studio.exportTasks().isEmpty(),"automatic export not authorized");
            const auto output=tmp.filePath("bounded-actual.mp4");studio.exportTo(QUrl::fromLocalFile(output));
            wait([&]{return QFileInfo(output).size()>0&&!media.exporting();},"actual subset output");
            capture(blue,"bounded-blue.mp4");capture(red,"bounded-red.mp4");capture(green,"bounded-green.mp4");
            capture(peer,"bounded-peer.mp4");capture(output,"bounded-actual.mp4");
            verifyRender(output,blue);
            require(sha(blue)==blueHash&&sha(red)==redHash&&sha(green)==greenHash&&sha(peer)==peerHash&&
                ScopeEvidence::semanticHash(db.get("documents",peerPid))==ScopeEvidence::semanticHash(peerBefore),"actual original/peer changed");
            studio.undoRound();require(ScopeEvidence::semanticHash(db.get("documents",pid))==ScopeEvidence::semanticHash(initial),"actual subset undo");
            studio.redo();require(ScopeEvidence::semanticHash(db.get("documents",pid))==ScopeEvidence::semanticHash(after),"actual subset redo");
        }
        const int coldPosts=ep.models.size();
        {
            MediaEngine media;Studio studio(root,&media);Store db(root);studio.openProject(pid);studio.resumeAfterOpen();quiet(ep,coldPosts);
            require(db.get("jobs",completed).value("status")=="completed"&&ScopeEvidence::semanticHash(db.get("documents",pid))==ScopeEvidence::semanticHash(after),"cold completed subset lost");
            studio.undoRound();require(db.get("documents",pid).value("clips").toArray().isEmpty(),"cold undo must restore empty bin");
            studio.setActiveConnectionId("planner-loopback");
            const auto beforeDrift=db.get("documents",pid);
            driftJob=send(studio,db,pid,prompt);
            wait([&]{return ep.pending||terminal(db.get("jobs",driftJob));},"post-save drift candidate held");
            const auto candidate=actualPlan(ep,prompt,markers);
            bool mutated=false;QString mutatedDigest,driftFault;QJsonObject savedReceipt,savedDoc;
            const auto connection=QObject::connect(&studio,&Studio::jobsChanged,&studio,[&]{
                const auto j=db.get("jobs",driftJob);
                if(mutated||!driftFault.isEmpty()||j.value("status")!="running"||j.value("index")!=1)return;
                const auto cmd=j.value("commands").toArray().first().toObject();
                const auto step=driftJob+"/"+cmd.value("stepId").toString();
                const auto doc=db.get("documents",pid),receipt=db.get("wholeStyleWriteReceipts",step);
                // Reentrant deterministic edge: real native transaction
                // and index advance observable before next queueAdvance.
                if(receipt.isEmpty()||!db.applied(step)||!db.applied("delta/"+pid+"/"+step)||
                   receipt.value("afterHash")!=ScopeEvidence::snapshotHash(doc)||doc.value("clips").toArray().size()!=2){
                    driftFault="drift edge lacked true native save";return;
                }
                savedReceipt=receipt;savedDoc=doc;
                QFile changed(red);
                if(!changed.open(QIODevice::Append)||changed.write("post-save synthetic drift")<=0||!changed.flush()){
                    driftFault="synthetic post-save mutation failed";return;
                }
                changed.close();mutatedDigest=sha(red);
                if(mutatedDigest==redHash){driftFault="actual post-save bytes did not change";return;}
                mutated=true;
            },Qt::DirectConnection);
            respond(ep,candidate);
            wait([&]{return terminal(db.get("jobs",driftJob));},"post-save source drift must not report verified");
            QObject::disconnect(connection);
            const auto j=db.get("jobs",driftJob),doc=db.get("documents",pid);
            const auto cmd=j.value("commands").toArray().first().toObject();const auto step=driftJob+"/"+cmd.value("stepId").toString();
            require(driftFault.isEmpty(),driftFault);
            require(mutated&&j.value("status")=="failed"&&j.value("outcomePartial")==true&&j.value("outcomeNotVerified")==true&&
                !j.value("outcomeVerified").toBool()&&!j.contains("sourceUnderstandingPlanPostProof")&&
                db.hasRoundEdits(pid,driftJob)&&db.get("wholeStyleWriteReceipts",step)==savedReceipt&&doc==savedDoc&&
                doc.value("assets")==beforeDrift.value("assets")&&ep.models.size()==coldPosts+1&&sha(blue)==blueHash&&
                sha(green)==greenHash&&sha(peer)==peerHash,"actual post-save drift must preserve real draft without completion/replay");
            const auto cap=qEnvironmentVariable("ANTCUT_SOURCE_UNDERSTANDING_CAPTURE");
            if(!cap.isEmpty()){
                QFile f(QDir(cap).filePath("postsave-drift-proof.json"));
                const QJsonObject evidence{{"job",j},{"nativeReceipt",savedReceipt},{"savedDocument",savedDoc},
                    {"originalRedSha",redHash},{"mutatedRedSha",mutatedDigest},{"posts",ep.models.size()}};
                require(f.open(QIODevice::WriteOnly|QIODevice::NewOnly)&&f.write(QJsonDocument(evidence).toJson())>0,"actual post-save receipt capture");
                capture(red,"bounded-postsave-mutated-red.mp4");
            }
        }
        {
            MediaEngine media;Studio studio(root,&media);Store db(root);studio.openProject(pid);studio.resumeAfterOpen();quiet(ep,coldPosts+1);
            const auto j=db.get("jobs",driftJob);
            require(j.value("status")=="failed"&&j.value("outcomePartial")==true&&db.hasRoundEdits(pid,driftJob)&&
                db.get("documents",pid).value("clips").toArray().size()==2,"cold drift replay or false rollback");
        }
        std::cerr<<"SOURCE_UNDERSTANDING_PLAN_BOUNDED_NATIVE_ACTUAL subset_3=1 cap_9=1 unknown_zero_post=1 original_audio=1 undo_cold=1 postsave_partial=1\n";
        return 0;
    }catch(const std::exception&e){std::cerr<<e.what()<<"\n";return 1;}
}
