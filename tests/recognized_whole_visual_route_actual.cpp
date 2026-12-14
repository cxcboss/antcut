#include "native_acceptance_capture.h"
// Native synthetic media only; the established fixture supplies the HTTP
// harness and physical encoding helper, not the new planner acceptance oracle.
#define main source_understanding_fixture_main
#include "source_understanding_host_actual.cpp"
#undef main
#include "providerwholescope.h"
#include "sourceunderstandingplanproof.h"
#include <cmath>
namespace W=ProviderWholeScope;
namespace SP=SourceUnderstandingPlanProof;
namespace CP=SourceUnderstandingCatalog;
namespace {
QString next(Store&db,const QSet<QString>&before,const QString&pid){
    QString out;
    wait([&]{for(auto v:db.list("jobs")){
        auto j=v.toObject();auto id=j.value("id").toString();
        if(j.value("projectId")==pid&&!before.contains(id)){out=id;return true;}
    }return false;},"new whole native job",30000);
    return out;
}
QString send(Studio&studio,Store&db,const QString&pid,const QString&prompt){
    const auto prior=jobIds(db);require(studio.send(prompt),studio.error());return next(db,prior,pid);
}
void quiet(Endpoint&ep,int count){
    QElapsedTimer t;t.start();while(t.elapsed()<400){QCoreApplication::processEvents(QEventLoop::AllEvents,20);QThread::msleep(4);}
    require(ep.models.size()==count&&!ep.pending,"unexpected raw or duplicate provider request");
}
void noWrite(Store&db,const QString&pid,const QString&job,const QJsonObject&before){
    const auto j=db.get("jobs",job);
    require(j.value("status")!="completed"&&j.value("commands").toArray().isEmpty()&&
        !db.hasRoundEdits(pid,job)&&db.get(SP::sealSpace,job).isEmpty()&&
        ScopeEvidence::snapshotHash(db.get("documents",pid))==ScopeEvidence::snapshotHash(before),"unproved draft mutated");
}
QJsonObject payload(Endpoint&ep,const QString&prompt,const QStringList&privateMarkers){
    require(ep.pending&&ep.models.last()=="edit-model"&&ep.imageCount==0,"separate opaque text planner missing");
    const auto body=QJsonDocument::fromJson(ep.lastRaw).object();
    const auto msgs=body.value("messages").toArray();
    require(msgs.size()==2,"unexpected history on planner wire");
    const auto raw=msgs.last().toObject().value("content").toString();
    const auto p=QJsonDocument::fromJson(raw.toUtf8()).object();
    require(p.size()==2&&p.value("prompt")==prompt,"owner brief not delivered independently");
    for(const auto&s:privateMarkers)if(!s.isEmpty())require(!ep.lastRaw.contains(s.toUtf8()),"private marker leaked to provider");
    for(const auto *key:{"projectId","assetId","contentId","receiptId","rawRef","catalogKey","sourceUnderstandingPlanAtSend"})
        require(!ep.lastRaw.contains(key),"native IDs or proof keys on provider wire");
    const auto projection=p.value("projection").toObject();
    require(projection.value("sourceAccess")=="explicit_source_evidence"&&projection.value("writeAuthority")==false&&
        projection.value("clips").toArray().isEmpty()&&projection.value("sources").toArray().size()==2,"wrong B2 scope");
    return projection;
}
QJsonObject selected(const QJsonObject&p){
    QJsonObject blue,red;
    for(auto v:p.value("sources").toArray()){
        const auto row=v.toObject(),obs=row.value("observations").toObject();
        require(row.value("evidenceStatus")=="observations_only","unknown evidence promoted");
        for(auto f:obs.value("frames").toArray()){
            const auto frame=f.toObject();const auto at=frame.value("sampleMs").toInteger(-1);
            if(at<0||at>=2000)continue;
            require(frame.value("coverage")=="sample_point_only","sample was promoted to continuous observation");
            QJsonObject segment{{"sourceAlias",row.value("source")},{"inMs",0},{"durationMs",2000},
                {"evidenceUses",QJsonArray{QJsonObject{{"kind","frame"},{"ordinal",frame.value("id")}}}}};
            if(frame.value("scene")=="blue frame")blue=segment;
            if(frame.value("scene")=="red frame")red=segment;
        }
    }
    require(!blue.isEmpty()&&!red.isEmpty()&&blue.value("sourceAlias")!=red.value("sourceAlias"),"both actual observed excerpts needed");
    return {{"version",1},{"disposition","assemble"},{"segments",QJsonArray{blue,red}}};
}
void answer(Endpoint&ep,const QJsonObject&r){ep.answer(5,0,QString::fromUtf8(QJsonDocument(r).toJson(QJsonDocument::Compact)));}
QByteArray decode(QString file,QStringList opts){
    QProcess p;p.start(AudioTiming::executable("ffmpeg"),QStringList{"-nostdin","-v","error","-i",file}+opts);
    require(p.waitForFinished(30000)&&p.exitStatus()==QProcess::NormalExit&&p.exitCode()==0,"physical output decode failed");
    return p.readAllStandardOutput();
}
double sample(const QByteArray&pcm,int n){return qint16(quint16(quint8(pcm[2*n]))|(quint16(quint8(pcm[2*n+1]))<<8));}
double rms(const QByteArray&pcm,int start,int n){
    require(pcm.size()>=(start+n)*2,"physical PCM span missing");double power=0;
    for(int i=start;i<start+n;++i){const auto v=sample(pcm,i);power+=v*v;}return std::sqrt(power/n);
}
void verifyRendered(const QString&file,const QString&source){
    const auto rgb=decode(file,{"-vf","fps=4,scale=1:1","-pix_fmt","rgb24","-f","rawvideo","-"});
    require(rgb.size()==16*3,"4 second output frame timeline");
    for(int i=0;i<16;++i){
        const auto r=quint8(rgb[i*3]),g=quint8(rgb[i*3+1]),b=quint8(rgb[i*3+2]);
        require(i<8?b>r+65&&b>g+65:r>b+65&&r>g+65,"actual composed source pixels in wrong order");
    }
    const QStringList opts{"-map","0:a:0","-ac","1","-ar","16000","-f","s16le","-"};
    const auto a=decode(source,opts),b=decode(file,opts);
    require(b.size()>=int(3.75*16000)*2&&b.size()<=int(4.25*16000)*2&&rms(a,4000,20000)>10&&
        rms(b,4000,20000)>5&&rms(b,40000,16000)<15,"actual source audio or silent peer mismatch");
    double best=-1;
    for(int shift=-320;shift<=320;shift+=4){double xx=0,yy=0,xy=0;
        for(int i=4000;i<22000;i+=2){const auto x=sample(a,i),y=sample(b,i+shift);xx+=x*x;yy+=y*y;xy+=x*y;}
        if(xx>0&&yy>0)best=qMax(best,xy/std::sqrt(xx*yy));
    }
    require(best>.65,"decoded selected source PCM not preserved");
}
// Distinct all-video, no-audio control. Independent test labels come from
// actual returned JPEG pixels and only alias/evidence IDs leave the planner.
QString fixtureVisual(Endpoint&ep,const QString&first,const QString&second,const QStringList&markers,bool rejectFirst=false){
    require(ep.pending&&ep.models.last()=="image-model"&&ep.imageCount>0&&ep.lastImages.size()==ep.imageCount,"actual counted visual request absent");
    const auto frames=ep.lastPlan.value("frames").toArray();
    for(const auto&m:markers)if(!m.isEmpty())require(!ep.lastRaw.contains(m.toUtf8()),"private native marker on recognition wire");
    require(ep.textCount==1&&ep.lastPlan.size()==1&&frames.size()==ep.imageCount,"counted visual scope expanded");
    QString seen;QJsonArray observations;
    for(qsizetype k=0;k<frames.size();++k){
        const auto row=frames.at(k).toObject();const auto frame=ep.lastImages.at(k);
        require(!frame.isNull()&&row.size()==4&&row.value("frameId").isString()&&
            row.value("startMs").toInteger(-1)>=0&&row.value("sampleMs").toInteger(-1)>=row.value("startMs").toInteger()&&
            row.value("sampleMs").toInteger(-1)<row.value("endMs").toInteger(-1)&&row.value("endMs").toInteger()<=6000,
            "actual sample clock or JPEG absent");
        const auto c=frame.pixelColor(frame.width()/2,frame.height()/2);
        const QString label=c.green()>c.red()+80&&c.blue()>c.red()+80?first:
            c.red()>c.green()+80&&c.blue()>c.green()+80?second:QString{};
        require(!label.isEmpty()&&(seen.isEmpty()||seen==label),"unrelated or mixed source pixels sent");seen=label;
        observations.append(QJsonObject{{"frameId",row.value("frameId")},{"scene",label},{"events",QJsonArray{}},{"visibleText",QJsonArray{}}});
    }
    // Native worker must produce any partial receipt itself. Deliberately
    // fail this one synthetic visual response, never touch Store status.
    const auto observed=rejectFirst&&seen==first?QJsonArray{}:observations;
    ep.answer(4,0,QString::fromUtf8(QJsonDocument(QJsonObject{{"frames",observed}}).toJson(QJsonDocument::Compact)));
    return seen;
}
QJsonObject countedProjection(Endpoint&ep,const QString&prompt,const QStringList&privateMarkers){
    require(ep.pending&&ep.models.last()=="edit-model","planner was not independently routed");
    return payload(ep,prompt,privateMarkers);
}
QJsonObject countedCandidate(const QJsonObject&p,const QStringList&wanted){
    QHash<QString,QJsonObject> byObservation;QSet<QString> aliases;
    for(auto v:p.value("sources").toArray()){
        const auto row=v.toObject(),obs=row.value("observations").toObject();
        require(row.value("evidenceStatus")=="observations_only","counted source evidence unknown");
        const auto alias=row.value("source").toString();
        require(!alias.isEmpty()&&!aliases.contains(alias),"opaque aliases collide");aliases.insert(alias);
        for(auto fv:obs.value("frames").toArray()){
            const auto f=fv.toObject();
            if(f.value("sampleMs").toInteger(-1)<0||f.value("sampleMs").toInteger()>=2000)continue;
            const auto label=f.value("scene").toString();
            require(wanted.contains(label)&&f.value("coverage")=="sample_point_only","wrong visual observation");
            const QJsonObject piece{{"sourceAlias",alias},{"inMs",0},{"durationMs",2000},
                {"evidenceUses",QJsonArray{QJsonObject{{"kind","frame"},{"ordinal",f.value("id")}}}}};
            if(byObservation.contains(label))require(byObservation.value(label).value("sourceAlias")==alias,"ambiguous source observation");
            byObservation[label]=piece;
        }
    }
    QJsonArray ordered;
    for(const auto&label:wanted){require(byObservation.contains(label),"actual evidence point absent in requested head");ordered.append(byObservation.value(label));}
    require(ordered.size()==aliases.size(),"incomplete candidate collection");
    return {{"version",1},{"disposition","assemble"},{"segments",ordered}};
}
void verifyCountedRender(const QString&out,const QStringList&wanted){
    const auto rgb=decode(out,{"-vf","fps=4,scale=1:1","-pix_fmt","rgb24","-f","rawvideo","-"});
    require(rgb.size()==48,"counted exact four-second RGB output");
    for(int i=0;i<16;++i){
        const auto r=quint8(rgb[i*3]),g=quint8(rgb[i*3+1]),b=quint8(rgb[i*3+2]);
        require(wanted.at(i/8)=="cyan scene"?g>r+65&&b>r+65:r>g+65&&b>g+65,"actual head/ordered video pixels differ");
    }
    QProcess probe;probe.start(AudioTiming::executable("ffprobe"),{"-v","error","-show_streams","-of","json",out});
    require(probe.waitForFinished(30000)&&probe.exitStatus()==QProcess::NormalExit&&probe.exitCode()==0,"counted output streams unknown");
    const auto streams=QJsonDocument::fromJson(probe.readAllStandardOutput()).object().value("streams").toArray();
    int audio=0;for(auto v:streams)audio+=v.toObject().value("codec_type")=="audio";
    require(audio<=1,"unexpected generated audio");
    if(audio){
        const auto pcm=decode(out,{"-map","0:a:0","-ac","1","-ar","16000","-f","s16le","-"});
        require(pcm.size()>=int(3.75*16000)*2&&pcm.size()<=int(4.25*16000)*2&&rms(pcm,4000,48000)<2,
            "unexpected non-silent audio added to silent original");
    }
}
int countedPartialActual(){
    QTemporaryDir t;require(t.isValid(),"isolated partial media fixture");
    const auto wav=qEnvironmentVariable("ANTCUT_OPTIONAL_VOICE_SYNTH_WAV"),wavHash=qEnvironmentVariable("ANTCUT_OPTIONAL_VOICE_SYNTH_SHA");
    require(CP::fingerprint(wavHash)&&sha(wav)==wavHash,"qualified synthetic voice input necessary for real partial evidence");
    const auto one=makeVideo(t,"partial-cyan-private","cyan",wav),two=makeVideo(t,"partial-magenta-private","magenta");
    const auto oneHash=sha(one),twoHash=sha(two),root=t.filePath("library");
    Endpoint ep;ep.captureImages=true;
    MediaEngine media;Studio studio(root,&media);Store db(root);
    for(const auto&entry:{qMakePair(QString("partial-recognition"),QString("image-model")),qMakePair(QString("partial-planner"),QString("edit-model"))})
        require(studio.saveConnection({{"id",entry.first},{"name",entry.first},{"kind","api"},{"model",entry.second},{"vision",true},
            {"visionModel",entry.second},{"visionAuto",false},{"endpoint",ep.url().section('?',0,0)}}),studio.error());
    studio.newProject("partial counted current");const auto pid=studio.projectId();
    studio.importBinUrls({QUrl::fromLocalFile(one),QUrl::fromLocalFile(two)});
    wait([&]{return db.get("documents",pid).value("assets").toArray().size()==2&&!studio.busy();},"partial actual imported source");
    const auto before=db.get("documents",pid);
    QStringList markers{pid,one,two,oneHash,twoHash,"partial-cyan-private","partial-magenta-private"};
    for(auto v:before.value("assets").toArray())markers<<v.toObject().value("id").toString();
    studio.setActiveConnectionId("partial-recognition");
    const auto prior=jobIds(db);studio.reidentifyAllSource(true);const auto rid=next(db,prior,pid);
    wait([&]{if(ep.pending)fixtureVisual(ep,"cyan scene","magenta scene",markers,true);return terminal(db.get("jobs",rid));},
         "real partial recognition owner");
    const auto job=db.get("jobs",rid);const auto queue=job.value("sourceUnderstandingQueue").toString();
    const auto state=CP::state(db,queue);
    bool complete=false,partial=false;
    for(auto v:before.value("assets").toArray()){
        const auto row=v.toObject();const auto aid=row.value("id").toString();
        const auto item=CP::item(state,aid);const auto chunks=item.value("chunks").toArray();
        if(chunks.size()!=1)continue;
        const auto id=chunks.first().toObject().value("receiptId").toString();
        const auto receipt=CP::verifiedReceipt(db,id,db.get(CP::catalogSpace,item.value("catalogKey").toString()));
        const auto cover=receipt.value("coverage").toObject();
        if(row.value("contentId")==oneHash)partial=item.value("state")=="partial"&&cover.value("processingStatus")=="partial"&&
            cover.value("audio").toObject().value("decodedMs").toInteger()>0;
        if(row.value("contentId")==twoHash)complete=item.value("state")=="complete"&&cover.value("processingStatus")=="complete";
    }
    require(job.value("status")=="completed"&&partial&&complete,"actual partial audio evidence or complete visual peer not established");
    const int posts=ep.models.size();require(posts>=3,"missing actual failed provider response and retry");
    studio.setActiveConnectionId("partial-planner");
    QJsonArray refused;
    for(const QString&p:QStringList{"把导入的两个视频剪成一条宣传片，成片时长4秒，按素材导入顺序，各用开头2秒",
        "把这些素材剪成一条宣传片，成片时长4秒，按素材导入顺序，每个视频用开头2秒"}){
        const auto edit=send(studio,db,pid,p);
        wait([&]{return terminal(db.get("jobs",edit));},"actual partial recognition must not authorize newly exact planner");
        noWrite(db,pid,edit,before);quiet(ep,posts);refused.append(db.get("jobs",edit));
    }
    require(sha(one)==oneHash&&sha(two)==twoHash,"partial fixture originals modified");
    const auto capture=NativeAcceptanceCapture::folder("recognized-counted-partial-distinct");
    NativeAcceptanceCapture::json(capture,"partial-native.json",{{"before",before},{"recognition",job},{"state",state},{"refused",refused}});
    std::cout<<"RECOGNIZED_COUNTED_PARTIAL_ACTUAL real_partial_receipt=1 complete_peer=1 no_egress_no_edit=1\n";return 0;
}

int countedActual(bool uncounted=false){
    QTemporaryDir t;require(t.isValid(),"isolated counted media");
    const auto capture=NativeAcceptanceCapture::folder(uncounted?"recognized-uncounted-distinct-synthetic":"recognized-counted-distinct-synthetic");
    const auto one=makeVideo(t,"counted-private-c","cyan"),two=makeVideo(t,"counted-private-m","magenta"),
        peer=makeVideo(t,"counted-private-peer","yellow");
    const auto oneHash=sha(one),twoHash=sha(two),peerHash=sha(peer),root=t.filePath("library");
    const QString prompt=uncounted?QStringLiteral("把这些素材剪成一条宣传片，整体节奏轻快，成片时长4秒，按素材导入顺序，每个视频用开头2秒，不添加字幕，不导出"):
        QStringLiteral("把导入的两个视频剪成一条宣传片，整体节奏轻快，成片时长4秒，按素材导入顺序，各用开头2秒，不添加字幕，不导出");
    const auto constraints=W::recognizedWholePurpose(prompt).constraints;
    require(SP::requiresCompletedRecognition(constraints)&&constraints.value("headTrim")==2000&&
        (uncounted?!constraints.contains("importedSourceCount"):constraints.value("importedSourceCount")==2),"newly exact owner grammar unavailable");
    Endpoint ep;ep.captureImages=true;Endpoint other;other.captureImages=true;
    QString pid,peerPid,finalJob;QJsonObject before,after,peerBefore,receiptIds,savedReconstructed,savedPlan;
    QStringList wanted,privateMarkers{one,two,peer,oneHash,twoHash,peerHash,
        "counted-private-c","counted-private-m","counted-private-peer"};
    const auto config=[&](QString id,QString model,const Endpoint&e,bool vision){
        return QJsonObject{{"id",id},{"name",id},{"kind","api"},{"model",model},{"vision",vision},
            {"visionModel",model},{"visionAuto",false},{"endpoint",e.url().section('?',0,0)}}.toVariantMap();
    };
    {
        MediaEngine media;Studio studio(root,&media);Store db(root);
        const auto vision=config("counted-vision-loop","image-model",ep,true);
        require(studio.saveConnection(vision)&&studio.saveConnection(config("counted-editor-loop","edit-model",ep,false)),studio.error());
        studio.newProject("counted foreign workspace");peerPid=studio.projectId();
        studio.importBinUrls({QUrl::fromLocalFile(peer)});
        wait([&]{return db.get("documents",peerPid).value("assets").toArray().size()==1&&!studio.busy();},"counted peer import");
        peerBefore=db.get("documents",peerPid);privateMarkers<<peerPid;
        studio.newProject("counted current workspace");pid=studio.projectId();privateMarkers<<pid;
        studio.importBinUrls({QUrl::fromLocalFile(one),QUrl::fromLocalFile(two)});
        wait([&]{return db.get("documents",pid).value("assets").toArray().size()==2&&!studio.busy();},"counted current imports");
        before=db.get("documents",pid);
        for(auto v:before.value("assets").toArray()){
            const auto row=v.toObject();const auto digest=row.value("contentId").toString();
            require(digest==oneHash||digest==twoHash,"actual imported digest mismatch");
            wanted<<(digest==oneHash?"cyan scene":"magenta scene");privateMarkers<<row.value("id").toString();
        }
        require(wanted.size()==2&&wanted.at(0)!=wanted.at(1),"imported order cannot be bound");
        studio.setActiveConnectionId("counted-editor-loop");
        const auto no=[&](const QString&p,int posts){
            const auto job=send(studio,db,pid,p);
            wait([&]{return terminal(db.get("jobs",job));},"counted input must not upload or edit");
            noWrite(db,pid,job,before);quiet(ep,posts);quiet(other,0);return job;
        };
        no(prompt,0);
        no("把导入的三个视频剪成一条宣传片，成片时长6秒，按素材导入顺序，各用开头2秒",0);
        no("把导入的两个视频剪成一条短片，按开场、结尾的顺序，各用开头2秒",0);
        studio.setActiveConnectionId("counted-vision-loop");
        const auto prior=jobIds(db);studio.reidentifyAllSource(true);const auto recognition=next(db,prior,pid);
        QSet<QString> seen;
        wait([&]{if(ep.pending)seen.insert(fixtureVisual(ep,"cyan scene","magenta scene",privateMarkers));return terminal(db.get("jobs",recognition));},
            "counted explicit source recognition");
        const auto rec=db.get("jobs",recognition);const auto queue=rec.value("sourceUnderstandingQueue").toString();
        require(rec.value("status")=="completed"&&seen.size()==2&&ep.models.size()==2,"counted complete actual recognition");
        const auto manifest=CP::manifest(db,queue),state=CP::state(db,queue);
        const auto recOwner=db.get("chat/"+pid,rec.value("messageId").toString());
        require(recOwner.value("status")=="done"&&state.value("activeOwner")==recOwner.value("id")&&
            recOwner.value("sourceUnderstandingConsent")==manifest.value("consent"),"recognition owner/consent absent");
        for(auto v:before.value("assets").toArray()){
            const auto row=v.toObject();const auto aid=row.value("id").toString();
            const auto item=CP::item(state,aid);const auto chunks=item.value("chunks").toArray();
            require(chunks.size()==1,"actual receipt missing");
            const auto rid=chunks.first().toObject().value("receiptId").toString();
            const auto receipt=CP::verifiedReceipt(db,rid,db.get(CP::catalogSpace,item.value("catalogKey").toString()));
            require(item.value("state")=="complete"&&!receipt.isEmpty()&&item.value("digest")==row.value("contentId")&&
                receipt.value("coverage").toObject().value("processingStatus")=="complete","actual complete receipt required; no forced state");
            receiptIds[aid]=rid;privateMarkers<<rid<<receipt.value("rawRef").toString()<<receipt.value("chunkId").toString();
        }
        studio.setActiveConnectionId("counted-editor-loop");
        // Actual saved recognition connection changed while planner endpoint
        // remains identical. Neither old nor newly configured provider is contacted.
        require(studio.saveConnection(config("counted-vision-loop","image-model",other,true)),studio.error());
        studio.setActiveConnectionId("counted-editor-loop");no(prompt,2);
        require(studio.saveConnection(vision),studio.error());studio.setActiveConnectionId("counted-editor-loop");
        for(int mode=0;mode<2;++mode){
            const auto job=send(studio,db,pid,prompt);
            wait([&]{return ep.pending||terminal(db.get("jobs",job));},"counted planner negative");
            auto bad=countedCandidate(countedProjection(ep,prompt,privateMarkers),wanted);
            auto rows=bad.value("segments").toArray();
            if(mode==0)rows=QJsonArray{rows.last(),rows.first()};
            else{auto step=rows.first().toObject();step["inMs"]=1;rows[0]=step;}
            bad["segments"]=rows;answer(ep,bad);
            wait([&]{return terminal(db.get("jobs",job));},"counted wrong native candidate rejected");
            noWrite(db,pid,job,before);quiet(ep,3+mode);
        }
        finalJob=send(studio,db,pid,prompt);
        wait([&]{return ep.pending||terminal(db.get("jobs",finalJob));},"counted opaque planner");
        const auto projection=countedProjection(ep,prompt,privateMarkers);
        answer(ep,countedCandidate(projection,wanted));
        wait([&]{return terminal(db.get("jobs",finalJob));},"counted native terminal");
        const auto j=db.get("jobs",finalJob);after=db.get("documents",pid);
        const auto commands=j.value("commands").toArray();
        const auto cmd=commands.size()==1?commands.first().toObject():QJsonObject{};const auto step=finalJob+"/"+cmd.value("stepId").toString();
        const auto receipt=db.get("wholeStyleWriteReceipts",step);
        const auto wholeProof=j.value("providerWholeScopeAtSend").toObject();
        QJsonObject reconstructed;const bool replayCurrent=W::nativeRoundCurrent(db,j,after,wholeProof,&reconstructed);
        const auto planSeal=db.get(SP::sealSpace,finalJob);
        const QJsonObject gateBreakdown{{"nativeRoundCurrent",replayCurrent},
            {"reconstructedRevision",reconstructed.value("revision")},{"sealedRevision",wholeProof.value("revision")},
            {"actualReceipt",!receipt.isEmpty()},{"actualRound",db.hasSingleActiveAIRoundEdit(pid,finalJob)},
            {"oldPreimageDurable",!SP::durable(db,j,wholeProof,before).isEmpty()},
            {"reconstructedDurable",replayCurrent&&!planSeal.isEmpty()&&SP::durable(db,j,wholeProof,reconstructed)==planSeal},
            {"outcomeVerified",j.value("outcomeVerified")},{"status",j.value("status")}};
        // Preserve the actual terminal state even on an assertion failure.
        // This diagnostic has no effect on admission, receipts or oracle.
        NativeAcceptanceCapture::json(capture,"native-counted-preassert.json",{{"before",before},{"after",after},{"job",j},{"receipt",receipt},
            {"recognitionOwner",recOwner},{"recognitionReceipts",receiptIds},{"recognitionManifest",manifest},{"recognitionState",CP::state(db,queue)},
            {"planSeal",planSeal},{"gateBreakdown",gateBreakdown},{"reconstructed",reconstructed},
            {"history",db.history(pid,2,false)},{"hasRound",db.hasRoundEdits(pid,finalJob)},
            {"singleActiveAIRound",db.hasSingleActiveAIRoundEdit(pid,finalJob)},{"applied",db.applied(step)},{"deltaApplied",db.applied("delta/"+pid+"/"+step)}});
        require(j.value("status")=="completed"&&j.value("outcomeVerified")==true&&j.value("creativeGoalVerified")==false&&
            CP::fingerprint(j.value("sourceUnderstandingPlanPostProof").toString())&&j.value("commands").toArray().size()==1&&
            after.value("revision").toInteger()==before.value("revision").toInteger()+1&&after.value("clips").toArray().size()==2&&
            after.value("assets")==before.value("assets")&&receipt.value("sourceUnderstandingPlanSeal")==j.value("sourceUnderstandingPlanSeal")&&
            receipt.value("beforeHash")==ScopeEvidence::snapshotHash(before)&&receipt.value("afterHash")==ScopeEvidence::snapshotHash(after)&&
            db.hasRoundEdits(pid,finalJob)&&db.applied(step)&&studio.exportTasks().isEmpty(),"counted native proof failed");
        for(qsizetype k=0;k<2;++k){
            const auto clip=after.value("clips").toArray().at(k).toObject(),asset=CP::assetRow(after,clip.value("assetId").toString());
            require(clip.value("startMs").toInteger()==k*2000&&clip.value("inMs")==0&&clip.value("durationMs")==2000&&
                asset.value("contentId")== (wanted.at(k)=="cyan scene"?oneHash:twoHash),"counted actual row/alias mismatch");
        }
        for(auto it=receiptIds.begin();it!=receiptIds.end();++it)
            require(CP::item(CP::state(db,queue),it.key()).value("chunks").toArray().first().toObject().value("receiptId")==it.value(),
                "existing recognition receipt replaced");
        quiet(ep,5);quiet(other,0);
        require(db.get("documents",peerPid)==peerBefore&&sha(one)==oneHash&&sha(two)==twoHash&&sha(peer)==peerHash,"source/peer modified");
        const auto out=t.filePath("counted-output.mp4");studio.exportTo(QUrl::fromLocalFile(out));
        wait([&]{return QFileInfo(out).size()>0&&!media.exporting();},"counted explicit export");
        verifyCountedRender(out,wanted);
        NativeAcceptanceCapture::files(capture,{{one,"source-cyan.mp4"},{two,"source-magenta.mp4"},{peer,"peer.mp4"},{out,"counted-output.mp4"}});
        NativeAcceptanceCapture::json(capture,"native-counted.json",{{"before",before},{"after",after},{"job",j},{"receipt",receipt},
            {"recognitionOwner",recOwner},{"recognitionReceipts",receiptIds},{"recognitionManifest",manifest},{"providerProjection",projection}});
        // Positive durable check and adversarial stale proof controls use
        // the actual single saved AI round and exact historical recognition
        // owner. Mutate only this isolated synthetic Store's owner consent
        // as a corruption oracle, restoring the exact row immediately.
        require(replayCurrent&&reconstructed.value("revision")==after.value("revision")&&
            reconstructed.value("revision").toInteger()==before.value("revision").toInteger()+1&&
            SP::durable(db,j,wholeProof,reconstructed)==planSeal&&!planSeal.isEmpty()&&
            SP::durable(db,j,wholeProof,before).isEmpty(),"postcommit replay proof was not independently bound");
        savedReconstructed=reconstructed;savedPlan=wholeProof;
        auto invalidConsent=recOwner;auto consent=invalidConsent.value("sourceUnderstandingConsent").toObject();
        consent["remoteVisual"]=false;invalidConsent["sourceUnderstandingConsent"]=consent;
        const auto recOwnerId=recOwner.value("id").toString();
        db.put("chat/"+pid,recOwnerId,invalidConsent);
        const bool corruptConsentRejected=SP::durable(db,j,wholeProof,reconstructed).isEmpty();
        db.put("chat/"+pid,recOwnerId,recOwner);
        require(corruptConsentRejected&&SP::durable(db,j,wholeProof,reconstructed)==planSeal,
            "corrupted historical recognition consent was accepted");
        studio.undoRound();require(ScopeEvidence::semanticHash(db.get("documents",pid))==ScopeEvidence::semanticHash(before),"counted undo");
        require(SP::durable(db,j,wholeProof,reconstructed).isEmpty()&&SP::durable(db,j,wholeProof,before).isEmpty(),
            "undone actual round stale source proof accepted");
        studio.redo();require(ScopeEvidence::semanticHash(db.get("documents",pid))==ScopeEvidence::semanticHash(after),"counted redo");
    }
    {
        MediaEngine media;Studio studio(root,&media);Store db(root);studio.openProject(pid);studio.resumeAfterOpen();
        require(ScopeEvidence::semanticHash(db.get("documents",pid))==ScopeEvidence::semanticHash(after)&&
            db.get("documents",peerPid)==peerBefore&&db.get("jobs",finalJob).value("outcomeVerified")==true,"counted cold proof");
        quiet(ep,5);quiet(other,0);
        const auto reopened=db.get("documents",pid);const auto j=db.get("jobs",finalJob);
        NativeAcceptanceCapture::json(capture,"cold-counted.json",{{"document",reopened},{"peer",db.get("documents",peerPid)}});
        // A later real manual edit advances the actual revision and
        // history. Replaying the original proof is no longer admissible.
        const auto clip=reopened.value("clips").toArray().first().toObject();
        studio.perform("trim",{{"clipId",clip.value("id").toString()},{"inMs",0},{"durationMs",1500}});
        const auto changed=db.get("documents",pid);const bool staleRejected=
            SP::durable(db,j,savedPlan,savedReconstructed).isEmpty()&&SP::durable(db,j,savedPlan,before).isEmpty();
        NativeAcceptanceCapture::json(capture,"stale-after-manual.json",{{"beforeManual",reopened},{"afterManual",changed},
            {"history",db.history(pid,2,false)},{"staleRejected",staleRejected},{"consentCorruptionRejected",true},{"undoRejected",true}});
        require(changed.value("revision").toInteger()==reopened.value("revision").toInteger()+1&&
            ScopeEvidence::semanticHash(changed)!=ScopeEvidence::semanticHash(reopened)&&staleRejected&&db.get("documents",peerPid)==peerBefore,
            "later actual manual revision reused stale proof");
        quiet(ep,5);quiet(other,0);
    }
    std::cout<<"RECOGNIZED_COUNTED_ACTUAL two_complete_sources=1 opaque_planner=1 exact_count_order_head=1 stale_config=1 unsupported_no_egress=1 RGB_silence=1 undo_redo_cold=1\n";
    return 0;
}

}
int main(int argc,char**argv){
    QGuiApplication app(argc,argv);app.setQuitOnLastWindowClosed(false);
    qputenv("ANTCUT_EMPTY_CREATIVE_V2_ENABLE","1");qputenv("ANTCUT_SOURCE_UNDERSTANDING_ENABLE","1");
    qputenv("ANTCUT_SOURCE_AUDIO_CACHE_ENABLE","1");qputenv("ANTCUT_SOURCE_UNDERSTANDING_PLAN_ENABLE","1");
    qputenv("ANTCUT_RECOGNIZED_WHOLE_VISUAL_ROUTE_ENABLE","1");
    qputenv("ANTCUT_PROVIDER_EGRESS_GUARD_ENABLE","1");
    try{
        if(qEnvironmentVariableIntValue("ANTCUT_RECOGNIZED_COUNTED_ACTUAL")==1)return countedActual();
        if(qEnvironmentVariableIntValue("ANTCUT_RECOGNIZED_COUNTED_ACTUAL")==2)return countedPartialActual();
        if(qEnvironmentVariableIntValue("ANTCUT_RECOGNIZED_COUNTED_ACTUAL")==3)return countedActual(true);
        QTemporaryDir t;require(t.isValid(),"isolated media fixture");
        const auto capture=NativeAcceptanceCapture::folder("recognized-whole-owned-synthetic");
        const auto wav=qEnvironmentVariable("ANTCUT_OPTIONAL_VOICE_SYNTH_WAV"),wavHash=qEnvironmentVariable("ANTCUT_OPTIONAL_VOICE_SYNTH_SHA");
        require(CP::fingerprint(wavHash)&&sha(wav)==wavHash,"qualified synthetic WAV required");
        const auto blue=makeVideo(t,"recognition-private-blue","blue",wav),red=makeVideo(t,"recognition-private-red","red"),
            peer=makeVideo(t,"foreign-private-yellow","yellow"),blueHash=sha(blue),redHash=sha(red),peerHash=sha(peer),root=t.filePath("library");
        const QString prompt="把这些素材剪成一条宣传片，整体节奏轻快，成片时长4秒，共2个镜头，每个镜头2秒，不添加字幕，不导出";
        require(W::purposeV1(prompt).valid()&&!W::purpose(prompt).constraints.contains("emptyCreativeV2")&&
            W::recognizedWholePurpose(prompt).valid(),"independent V1-only native positive");
        QString pid,peerPid,blueId,redId,planJob;QJsonObject before,after,peerBefore,savedReceipt;
        Endpoint ep;ep.captureImages=true;
        QStringList privateMarkers{blue,red,peer,blueHash,redHash,peerHash,"recognition-private-blue","recognition-private-red","foreign-private-yellow"};
        {
            MediaEngine media;Studio studio(root,&media);Store db(root);
            for(const auto&entry:{qMakePair(QString("vision-loopback"),QString("image-model")),qMakePair(QString("planner-loopback"),QString("edit-model"))})
                require(studio.saveConnection({{"id",entry.first},{"name",entry.first},{"kind","api"},{"model",entry.second},
                    {"vision",entry.first=="vision-loopback"},{"visionModel",entry.second},{"visionAuto",false},{"endpoint",ep.url().section('?',0,0)}}),studio.error());
            studio.newProject("foreign private canary workspace");peerPid=studio.projectId();
            studio.importBinUrls({QUrl::fromLocalFile(peer)});
            wait([&]{return db.get("documents",peerPid).value("assets").toArray().size()==1&&!studio.busy();},"foreign current project isolated");
            peerBefore=db.get("documents",peerPid);privateMarkers<<peerPid<<peerBefore.value("assets").toArray().first().toObject().value("id").toString();
            studio.newProject("recognition current private workspace");pid=studio.projectId();privateMarkers<<pid;
            studio.importBinUrls({QUrl::fromLocalFile(blue),QUrl::fromLocalFile(red)});
            wait([&]{return db.get("documents",pid).value("assets").toArray().size()==2&&!studio.busy();},"two actual imported sources");
            before=db.get("documents",pid);
            for(auto v:before.value("assets").toArray()){
                const auto row=v.toObject();auto id=row.value("id").toString();
                if(row.value("contentId")==blueHash)blueId=id;
                if(row.value("contentId")==redHash)redId=id;
                privateMarkers<<id;
            }
            require(!blueId.isEmpty()&&!redId.isEmpty()&&W::recognizedWholeDraft(before),"current blank draft/source IDs");
            studio.setActiveConnectionId("planner-loopback");quiet(ep,0);
            const auto absent=send(studio,db,pid,prompt);
            wait([&]{return terminal(db.get("jobs",absent));},"missing catalog locally asks");
            noWrite(db,pid,absent,before);quiet(ep,0);
            const auto unsafe=send(studio,db,pid,"把这些素材剪成一条宣传片，添加字幕");
            wait([&]{return terminal(db.get("jobs",unsafe));},"unsupported addition locally asks");
            noWrite(db,pid,unsafe,before);quiet(ep,0);
            studio.setActiveConnectionId("vision-loopback");
            const auto prior=jobIds(db);studio.reidentifyAllSource(true);const auto job=next(db,prior,pid);
            wait([&]{if(ep.pending){
                require(ep.models.last()=="image-model"&&!ep.lastImages.isEmpty(),"actual independent recognition");
                const auto im=ep.lastImages.first();const auto pixel=im.pixelColor(im.width()/2,im.height()/2);
                if(pixel.blue()>pixel.red()+70)answerVisual(ep,"blue",blueHash,blue);
                else answerVisual(ep,"red",redHash,red);
            }return terminal(db.get("jobs",job));},"actual source catalog recognition");
            const auto rec=db.get("jobs",job);require(rec.value("status")=="completed"&&ep.models.size()==2,"two actual source receipts");
            const auto queue=rec.value("sourceUnderstandingQueue").toString();
            QJsonObject receiptIds;
            for(const auto&aid:{blueId,redId}){
                const auto item=CP::item(CP::state(db,queue),aid);const auto rid=item.value("chunks").toArray().first().toObject().value("receiptId").toString();
                const auto receipt=CP::verifiedReceipt(db,rid,db.get(CP::catalogSpace,item.value("catalogKey").toString()));
                require(!receipt.isEmpty(),"actual current durable source receipt missing");receiptIds[aid]=rid;
                privateMarkers<<rid<<receipt.value("rawRef").toString()<<receipt.value("chunkId").toString();
            }
            studio.setActiveConnectionId("planner-loopback");
            // An otherwise legitimate candidate cannot bypass exact 2-second
            // shot/4-second total native bounds or silently apply one row.
            const auto wrong=send(studio,db,pid,prompt);
            wait([&]{return ep.pending||terminal(db.get("jobs",wrong));},"actual opaque invalid candidate");
            auto bad=selected(payload(ep,prompt,privateMarkers));auto seg=bad.value("segments").toArray();
            auto first=seg.first().toObject();first["durationMs"]=3000;seg[0]=first;bad["segments"]=seg;answer(ep,bad);
            wait([&]{return terminal(db.get("jobs",wrong));},"actual invalid duration rejected");
            noWrite(db,pid,wrong,before);quiet(ep,3);
            planJob=send(studio,db,pid,prompt);
            wait([&]{return ep.pending||terminal(db.get("jobs",planJob));},"actual separate planner");
            const auto plan=payload(ep,prompt,privateMarkers);
            answer(ep,selected(plan));
            wait([&]{return terminal(db.get("jobs",planJob));},"actual native atomic commit");
            const auto j=db.get("jobs",planJob);after=db.get("documents",pid);
            const auto cmd=j.value("commands").toArray().first().toObject();const auto step=planJob+"/"+cmd.value("stepId").toString();
            savedReceipt=db.get("wholeStyleWriteReceipts",step);
            const auto owner=db.get("chat/"+pid,j.value("messageId").toString());
            require(j.value("status")=="completed"&&j.value("outcomeVerified")==true&&j.value("creativeGoalVerified")==false&&
                owner.value("recognizedWholeVisualAtSend").isObject()&&CP::fingerprint(j.value("sourceUnderstandingPlanPostProof").toString())&&
                j.value("commands").toArray().size()==1&&after.value("clips").toArray().size()==2&&
                savedReceipt.value("sourceUnderstandingPlanSeal")==j.value("sourceUnderstandingPlanSeal")&&
                savedReceipt.value("beforeHash")==ScopeEvidence::snapshotHash(before)&&
                savedReceipt.value("afterHash")==ScopeEvidence::snapshotHash(after)&&db.hasRoundEdits(pid,planJob)&&
                db.applied(step)&&db.applied("delta/"+pid+"/"+step)&&before.value("assets")==after.value("assets"),
                "sealed one-step native receipt/draft mismatch");
            require(studio.exportTasks().isEmpty(),"no automatic export");
            for(const auto&aid:{blueId,redId})require(CP::item(CP::state(db,queue),aid).value("chunks").toArray().first().toObject().value("receiptId")==receiptIds.value(aid),"recognition reran");
            quiet(ep,4);require(db.get("documents",peerPid)==peerBefore&&sha(blue)==blueHash&&sha(red)==redHash&&sha(peer)==peerHash,"foreign or original changed");
            const auto out=t.filePath("recognized-current-render.mp4");studio.exportTo(QUrl::fromLocalFile(out));
            wait([&]{return QFileInfo(out).size()>0&&!media.exporting();},"explicit owner export");
            verifyRendered(out,blue);
            NativeAcceptanceCapture::files(capture,{{blue,"blue-original.mp4"},{red,"red-original.mp4"},{peer,"unrelated-original.mp4"},{out,"draft-export.mp4"}});
            NativeAcceptanceCapture::json(capture,"native-round.json",{{"before",before},{"after",after},{"job",j},{"receipt",savedReceipt},{"recognitionReceipts",receiptIds},{"providerProjection",plan}});
            studio.undoRound();require(ScopeEvidence::semanticHash(db.get("documents",pid))==ScopeEvidence::semanticHash(before),"actual round undo");
            studio.redo();require(ScopeEvidence::semanticHash(db.get("documents",pid))==ScopeEvidence::semanticHash(after),"actual round redo");
        }
        {
            MediaEngine media;Studio studio(root,&media);Store db(root);studio.openProject(pid);studio.resumeAfterOpen();
            require(ScopeEvidence::semanticHash(db.get("documents",pid))==ScopeEvidence::semanticHash(after)&&
                db.get("documents",peerPid)==peerBefore&&db.get("jobs",planJob).value("outcomeVerified")==true,"cold reopened durable result");
            NativeAcceptanceCapture::json(capture,"cold.json",{{"document",db.get("documents",pid)},{"peer",db.get("documents",peerPid)},{"job",db.get("jobs",planJob)}});
            quiet(ep,4);studio.undoRound();
            require(ScopeEvidence::semanticHash(db.get("documents",pid))==ScopeEvidence::semanticHash(before),"cold actual undo");
            // Actual source path changes after recognition: keep its original
            // catalog/asset row, no synthetic re-identification. No request.
            QFile f(blue);require(f.open(QIODevice::Append)&&f.write("changed-current-bytes")==21,"mutate own synthetic source");f.close();
            studio.setActiveConnectionId("planner-loopback");
            const auto staleBefore=db.get("documents",pid);
            const auto stale=send(studio,db,pid,prompt);
            wait([&]{return terminal(db.get("jobs",stale));},"stale recognized source never sent");
            noWrite(db,pid,stale,staleBefore);quiet(ep,4);
        }
        std::cout<<"RECOGNIZED_WHOLE_VISUAL_ROUTE_ACTUAL native_receipt=1 source_bound=1 rgb_pcm=1 undo_redo_cold=1 no_raw_fallback=1\n";
        return 0;
    }catch(const std::exception&e){std::cerr<<e.what()<<"\n";return 1;}
}
