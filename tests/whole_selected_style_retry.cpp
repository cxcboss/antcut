#define main provider_rebuild_fixture_main
#include "provider_rebuild_actual.cpp"
#undef main
#include "core/transitions.h"

namespace {
QString toneVideo(const QTemporaryDir&tmp,const QString&name,const QString&color,int hz){
    const auto path=tmp.filePath(name);
#ifdef Q_OS_WIN
    constexpr auto encoder="libopenh264";
#else
    constexpr auto encoder="libx264";
#endif
    require(QProcess::execute("ffmpeg",{"-nostdin","-v","error","-y","-f","lavfi","-i","color="+color+":s=160x90:r=25:d=3",
        "-f","lavfi","-i",QString("sine=frequency=%1:sample_rate=48000:duration=3").arg(hz),
        "-t","3","-threads","1","-c:v",encoder,"-pix_fmt","yuv420p","-c:a","aac",path})==0,"synthetic real audio/video");
    return path;
}
QString sourceSha(const QString&p){QFile f(p);require(f.open(QIODevice::ReadOnly),"open source");QCryptographicHash h(QCryptographicHash::Sha256);require(h.addData(&f),"hash source");return QString::fromLatin1(h.result().toHex());}
void actualExport(const QString&p){
    QProcess rgb;rgb.start("ffmpeg",{"-nostdin","-v","error","-i",p,"-map","0:v:0","-vf","scale=16:16,format=rgb24","-f","rawvideo","-threads","1","-"});
    require(rgb.waitForFinished(30000)&&rgb.exitCode()==0,"decode actual video");
    const auto b=rgb.readAllStandardOutput();constexpr int frame=16*16*3;
    require(b.size()%frame==0&&b.size()/frame==75,"actual film clock");
    const auto channel=[&](int f,int ch){
        int sum=0;for(int n=0;n<256;++n)sum+=uchar(b[f*frame+n*3+ch]);return double(sum)/256;
    };
    require(channel(10,0)>180&&channel(10,2)<60&&channel(65,2)>180&&channel(65,0)<60,"actual selected source order");
    bool blend=false;for(int k=37;k<49;++k)blend|=channel(k,0)>20&&channel(k,2)>20;
    require(blend,"actual dissolve frames");
    QProcess pcm;pcm.start("ffmpeg",{"-nostdin","-v","error","-i",p,"-map","0:a:0","-f","s16le","-ac","1","-ar","48000","-"});
    require(pcm.waitForFinished(30000)&&pcm.exitCode()==0,"decode actual original sound");
    const auto audio=pcm.readAllStandardOutput();require(audio.size()>=2*143000,"actual original audio span");
    const auto power=[&](int first,int hz){
        double re=0,im=0;for(int i=0;i<12000;++i){
            const auto j=2*(first+i);const auto sample=qint16(quint16(uchar(audio[j]))|(quint16(uchar(audio[j+1]))<<8));
            const auto phase=6.283185307179586*hz*i/48000.;re+=sample*std::cos(phase);im+=sample*std::sin(phase);
        }return re*re+im*im;
    };
    require(power(12000,440)>100*power(12000,740)&&power(100000,740)>100*power(100000,440),"actual distinct original source tones");
}
void runWholeSelectedStyle(){
    const auto captureRoot=qEnvironmentVariable("ANTCUT_WHOLE_STYLE_CAPTURE");
    QTemporaryDir tmp(captureRoot.isEmpty()?QDir::temp().filePath("whole-style-XXXXXX"):
        QDir(captureRoot).filePath("whole-style-XXXXXX"));
    require(tmp.isValid(),"private synthetic root");
    if(!captureRoot.isEmpty()){tmp.setAutoRemove(false);qInfo()<<"WHOLE_STYLE_SYNTHETIC_EVIDENCE_ROOT"<<tmp.path();}
    const auto red=toneVideo(tmp,"PRIVACY_STYLE_RED.mp4","red",440),blue=toneVideo(tmp,"PRIVACY_STYLE_BLUE.mp4","blue",740);
    const auto redSha=sourceSha(red),blueSha=sourceSha(blue);
    const auto root=tmp.filePath("store");auto media=std::make_unique<MediaEngine>();auto studio=std::make_unique<Studio>(root,media.get());
    Store db(root);Loopback ep;
    require(studio->saveConnection({{"id","whole-style-fixture"},{"name","fixture"},{"kind","api"},{"model","mimo-fixture"},
        {"endpoint",ep.url()},{"vision",false}}),studio->error());
    studio->newProject("private whole style fixture");const auto pid=studio->projectId();studio->setActiveConnectionId("whole-style-fixture");
    studio->saveStyle({{"id","visual-style"},{"name","original visual style"},{"pace","steady"},{"writing","PRIVACY_WRITING_SECRET"},{"voice","PRIVACY_VOICE_SECRET"}});
    studio->setActiveStyleId("visual-style");studio->importUrls({QUrl::fromLocalFile(red),QUrl::fromLocalFile(blue)});
    waitFor([&]{return studio->timelineClips().size()==2&&!studio->busy();},"actual two media");
    const auto before=db.get("documents",pid);QString redId,blueId;
    for(auto v:before.value("assets").toArray()){
        const auto a=v.toObject();const auto path=QFileInfo(a.value("path").toString()).canonicalFilePath();
        if(path==QFileInfo(red).canonicalFilePath())redId=a.value("id").toString();
        if(path==QFileInfo(blue).canonicalFilePath())blueId=a.value("id").toString();
    }
    require(!redId.isEmpty()&&!blueId.isEmpty(),"actual imported identities");
    const QString owner="依照所选剪辑风格把当前已导入素材编排成一部3秒旅行短片，适当加入转场，保留原声，只保存草稿";
    require(ProviderWholeScope::purpose(owner).valid(),"actual structural whole owner");
    auto assembly=QJsonObject{{"type","assembleVideo"},{"segments",QJsonArray{
        QJsonObject{{"assetId",redId},{"inMs",0},{"durationMs",1500}},
        QJsonObject{{"assetId",blueId},{"inMs",0},{"durationMs",1500}}}}};
    bool valid=false,malicious=false,tail=false,overlayPositive=false,overlayMalicious=false;
    QString peerId,overlayAsset,overlayId;QString activeOwner=owner;int overlayReviewImages=0;int plans=0,verifies=0;QStringList jobIds;
    int captured=0;
    ep.received=[&](const Capture&c,QTcpSocket*s){
        if(!captureRoot.isEmpty()){
            QFile raw(tmp.filePath(QString("wire-%1.json").arg(++captured,3,10,QChar('0'))));
            require(raw.open(QIODevice::WriteOnly|QIODevice::NewOnly)&&raw.write(c.rawBody)==c.rawBody.size(),
                "retained actual synthetic provider raw");
        }
        require(!containsPrivate(c.context)&&!c.rawBody.contains("PRIVACY_WRITING_SECRET")&&!c.rawBody.contains("PRIVACY_VOICE_SECRET")&&
            (peerId.isEmpty()||!c.rawBody.contains(peerId.toUtf8()))&&
            (overlayId.isEmpty()||!c.rawBody.contains(overlayId.toUtf8()))&&
            (overlayAsset.isEmpty()||!c.rawBody.contains(overlayAsset.toUtf8()))&&!encoded(c.context).contains("selectedStyleHash")&&!encoded(c.context).contains("retryHash"),
            "actual outbound unauthorized data");
        if(c.system=="Answer in plain English."){Loopback::replyObject(s,{{"choices",QJsonArray{QJsonObject{{"message",QJsonObject{{"content","red, green, blue"}}}}}}});return;}
        if(overlayPositive||overlayMalicious){
            for(const auto&img:c.images){
                int green=0,total=0;for(int y=1;y<img.height();y+=4)for(int x=1;x<img.width();x+=4){
                    const auto px=img.pixelColor(x,y);++total;
                    if(px.green()>px.red()+55&&px.green()>px.blue()+55)++green;
                }
                require(total>0&&double(green)/total<.01,"protected overlay pixels leaked to provider");
            }
            if(c.context.value("timeline").isObject())overlayReviewImages+=c.images.size();
        }
        if(c.context.value("prompt").isString()){
            require(c.context.value("prompt")==activeOwner&&c.context.value("project").toObject().value("id")==pid,"current owner route");
            require(c.context.value("style").toObject().value("name")=="original visual style","actual frozen prior style");
            require(c.context.value("analysis").toArray().size()==2,"actual authorized source extent");
            if(overlayPositive||overlayMalicious)for(auto v:c.context.value("analysis").toArray()){
                const auto ref=v.toObject();const auto ranges=ref.value("sourceRanges").toArray();
                require(ref.value("assetId")!=overlayAsset&&ranges.size()==1&&
                    ranges.first().toObject().value("endMs").toInteger()==(overlayPositive?1500:3000),
                    "actual primary timeline versus explicit imported source range");
            }
            if(c.context.value("executionMode")=="verify"){
                ++verifies;Loopback::answer(s,{{"reply","已核对"},{"commands",QJsonArray{}},
                    {"completionCheck",QJsonObject{{"status","passed"},{"summary","已核对真实切点"}}}});return;
            }
            ++plans;
            auto cut=QJsonObject{{"type","setTransition"},{"transitionId","dissolve"},{"atMs",valid?1500:700},{"durationMs",280}};
            QJsonArray commands{assembly,cut};
            if(overlayPositive||overlayMalicious){
                const auto rows=c.context.value("project").toObject().value("clips").toArray();
                require(rows.size()==2,"only authorized primary rows projected");
                const auto right=rows.at(1).toObject();
                commands=QJsonArray{
                    QJsonObject{{"type","trim"},{"clipId",right.value("id")},{"inMs",right.value("inMs")},{"durationMs",1300}},
                    QJsonObject{{"type","setTransition"},{"transitionId","dissolve"},{"atMs",1500},{"durationMs",320}}};
                if(overlayMalicious)commands.append(QJsonObject{{"type","remove"},{"clipId",overlayId}});
            }
            if(tail){
                const auto rows=c.context.value("project").toObject().value("clips").toArray();
                require(rows.size()==2,"actual primary-only native fixture");
                const auto left=rows.at(0).toObject(),right=rows.at(1).toObject();
                commands=QJsonArray{
                    QJsonObject{{"type","trim"},{"clipId",left.value("id")},{"inMs",left.value("inMs")},{"durationMs",1000}},
                    QJsonObject{{"type","trim"},{"clipId",right.value("id")},{"inMs",right.value("inMs")},{"durationMs",1000}},
                    QJsonObject{{"type","move"},{"clipId",right.value("id")},{"startMs",1000}},
                    QJsonObject{{"type","setTransition"},{"transitionId","dissolve"},{"atMs",1000},{"durationMs",280}}};
                // Prove an otherwise native-legal shortening would lose
                // a previously covered cue; review may not truncate it.
            }
            if(malicious)commands.append(QJsonObject{{"type","remove"},{"clipId",peerId}});
            Loopback::answer(s,{{"reply","剪輯方案"},{"commands",commands}});return;
        }
        if(c.context.value("timeline").isObject()){
            Loopback::answer(s,{{"approved",true},{"summary","实际画面复检"},{"fix",""}});return;
        }
        QJsonArray descriptions;for(const auto&i:c.images){Q_UNUSED(i);descriptions.append("synthetic visual");}
        Loopback::answer(s,{{"descriptions",descriptions}});
    };
    const auto nextJob=[&]{
        QJsonObject j;waitFor([&]{for(auto v:db.list("jobs")){const auto x=v.toObject();
            if(x.value("scope")==pid&&!jobIds.contains(x.value("id").toString())&&x.value("prompt")==activeOwner){j=x;break;}}
            return !j.isEmpty();},"actual owner job");
        const auto id=j.value("id").toString();jobIds.append(id);
        waitFor([&]{return !ep.error.isEmpty()||terminal(db.get("jobs",id));},"actual terminal",120000);
        require(ep.error.isEmpty(),ep.error);return db.get("jobs",id);
    };
    require(studio->send(owner),studio->error());auto failed=nextJob();
    require(plans>=2&&plans<=4&&failed.value("status")=="failed"&&!db.hasRoundEdits(pid,failed.value("id").toString())&&
        ScopeEvidence::snapshotHash(db.get("documents",pid))==ScopeEvidence::snapshotHash(before),"invalid native cut bounded zero writes");
    const auto prior=failed.value("providerWholeScopeAtSend").toObject();
    require(!prior.isEmpty()&&prior.value("selectedStyleHash").isString(),"whole prior certificate");
    studio.reset();media.reset();media=std::make_unique<MediaEngine>();studio=std::make_unique<Studio>(root,media.get());
    studio->openProject(pid);studio->setActiveConnectionId("whole-style-fixture");
    studio->saveStyle({{"id","visual-style"},{"name","changed current style"},{"pace","different"}});
    studio->setActiveStyleId("visual-style");valid=true;const int beforeRetry=plans;
    require(studio->send("重试"),studio->error());const auto retry=nextJob();
    require(retry.value("status")=="completed"&&plans==beforeRetry+1&&verifies>=1&&db.hasRoundEdits(pid,retry.value("id").toString()),
        "actual cold retry must complete via independent native proof: "+retry.value("error").toString());
    const auto proof=retry.value("providerWholeScopeAtSend").toObject();
    require(proof.value("turnId")!=prior.value("turnId")&&proof.value("retryHash").isString()&&
        proof.value("selectedStyleHash")==prior.value("selectedStyleHash"),"fresh retry owner proof");
    const auto after=db.get("documents",pid);const auto cuts=Transition::cuts(after);
    const auto commands=retry.value("commands").toArray();
    require(commands.size()==2,"actual native planned step count");
    QString lastHash;
    for(qsizetype i=0;i<commands.size();++i){
        const auto c=commands.at(i).toObject();const auto step=retry.value("id").toString()+"/"+c.value("stepId").toString();
        const auto receipt=db.get("wholeStyleWriteReceipts",step);
        require(receipt.value("version")==1&&receipt.value("index").toInt(-1)==i&&
            receipt.value("commandHash")==ScopeEvidence::snapshotHash(without(c,{"stepId"}))&&
            (lastHash.isEmpty()||receipt.value("beforeHash")==lastHash)&&db.applied("delta/"+pid+"/"+step),
            "actual native step receipt");
        lastHash=receipt.value("afterHash").toString();
    }
    require(lastHash==ScopeEvidence::snapshotHash(after),"actual final native receipt");
    require(cuts.size()==1&&cuts.first().at==1500&&cuts.first().kind==Transition::Kind::Dissolve&&Edit::filmEnd(after)==3000,
        "actual native valid cut");
    const auto out=tmp.filePath("actual.mp4");studio->exportTo(QUrl::fromLocalFile(out));
    waitFor([&]{return QFileInfo(out).size()>0&&!media->exporting();},"native rendered mp4");actualExport(out);
    studio->undoRound();require(db.get("documents",pid).value("clips")==before.value("clips"),"native undo round");
    // Existing redo API applies native steps; redo until exact round result,
    // not assume a single per-step redo represents the whole round.
    for(int i=0;i<4&&db.get("documents",pid).value("clips")!=after.value("clips");++i)studio->redo();
    require(db.get("documents",pid).value("clips")==after.value("clips"),"native redo exact");
    studio.reset();media.reset();media=std::make_unique<MediaEngine>();studio=std::make_unique<Studio>(root,media.get());studio->openProject(pid);
    require(db.get("documents",pid).value("clips")==after.value("clips")&&sourceSha(red)==redSha&&sourceSha(blue)==blueSha,"cold persisted and source untouched");
    studio->setActiveConnectionId("whole-style-fixture");
    studio->saveStyle({{"id","visual-style"},{"name","original visual style"},{"pace","steady"},{"writing","PRIVACY_WRITING_SECRET"}});
    studio->setActiveStyleId("visual-style");
    const auto green=video(tmp,"PRIVACY_PROTECTED_OVERLAY.mp4","green"),greenSha=sourceSha(green);
    studio->importUrls({QUrl::fromLocalFile(green)});
    waitFor([&]{return studio->timelineClips().size()==3&&!studio->busy();},"native overlay source import");
    auto importedOverlay=db.get("documents",pid);
    for(auto v:importedOverlay.value("assets").toArray()){
        const auto a=v.toObject();if(QFileInfo(a.value("path").toString()).canonicalFilePath()==QFileInfo(green).canonicalFilePath())
            overlayAsset=a.value("id").toString();
    }
    for(auto v:importedOverlay.value("clips").toArray()){
        const auto c=v.toObject();if(c.value("assetId")==overlayAsset)overlayId=c.value("id").toString();
    }
    require(!overlayAsset.isEmpty()&&!overlayId.isEmpty(),"actual imported overlay identifiers");
    studio->perform("move",{{"clipId",overlayId},{"newVideoLane",true},{"startMs",0}});
    studio->perform("trim",{{"clipId",overlayId},{"inMs",0},{"durationMs",1000}});
    require(studio->error().isEmpty(),studio->error());
    const auto overlayBefore=db.get("documents",pid);
    require(!ScopeEvidence::referenceRow(overlayBefore,overlayId).value("videoLane").toString().isEmpty(),"actual protected overlay lane");
    require(studio->saveConnection({{"id","whole-style-fixture"},{"name","fixture"},{"kind","api"},{"model","mimo-fixture"},
        {"endpoint",ep.url()},{"vision",true},{"visionModel","mimo-fixture"}}),studio->error());
    activeOwner="依照所选剪辑风格把当前时间线编排成一部2.8秒旅行短片，适当加入转场，保留原声，只保存草稿";
    overlayPositive=true;const int overlayPlans=plans;
    require(studio->send(activeOwner),studio->error());const auto overlayJob=nextJob();
    const auto overlayAfter=db.get("documents",pid);
    require(overlayJob.value("status")=="completed"&&plans==overlayPlans+1&&overlayReviewImages>0&&
        Edit::filmEnd(overlayAfter)==2800&&
        WholePurpose::selectedStylePeersMatch(overlayBefore,overlayAfter)&&sourceSha(green)==greenSha,
        "native selected whole leaves protected imported overlay unchanged");
    const auto overlayOut=tmp.filePath("protected-overlay-actual.mp4");studio->exportTo(QUrl::fromLocalFile(overlayOut));
    waitFor([&]{return QFileInfo(overlayOut).size()>0&&!media->exporting();},"actual protected overlay export");
    QProcess overlayDecode;overlayDecode.start("ffmpeg",{"-nostdin","-v","error","-ss","0.2","-i",overlayOut,
        "-frames:v","1","-vf","scale=16:16,format=rgb24","-f","rawvideo","-threads","1","-"});
    require(overlayDecode.waitForFinished(30000)&&overlayDecode.exitCode()==0,"actual protected overlay frame decode");
    const auto overlayPixels=overlayDecode.readAllStandardOutput();int greenPixels=0;
    require(overlayPixels.size()==16*16*3,"actual overlay frame shape");
    for(int n=0;n<overlayPixels.size();n+=3)
        if(uchar(overlayPixels[n+1])>uchar(overlayPixels[n])+55&&uchar(overlayPixels[n+1])>uchar(overlayPixels[n+2])+55)++greenPixels;
    require(greenPixels>220,"actual output retains protected green overlay, remote review excludes it");
    studio->undoRound();
    require(db.get("documents",pid).value("clips")==overlayBefore.value("clips"),"overlay visual edit undo exact");
    overlayPositive=false;overlayMalicious=true;const int overlayNegativePlans=plans;
    activeOwner="依照所选剪辑风格把当前已导入素材编排成一部2.8秒旅行短片，适当加入转场，保留原声，只保存草稿";
    const auto overlayNegativeBefore=db.get("documents",pid);
    require(studio->send(activeOwner),studio->error());const auto overlayRejected=nextJob();
    require(overlayRejected.value("status")=="failed"&&plans>overlayNegativePlans&&
        !db.hasRoundEdits(pid,overlayRejected.value("id").toString())&&
        ScopeEvidence::snapshotHash(db.get("documents",pid))==ScopeEvidence::snapshotHash(overlayNegativeBefore),
        "protected imported overlay malicious candidate zero writes");
    overlayMalicious=false;activeOwner=owner;
    require(studio->saveConnection({{"id","whole-style-fixture"},{"name","fixture"},{"kind","api"},{"model","mimo-fixture"},
        {"endpoint",ep.url()},{"vision",false}}),studio->error());
    studio->perform("subtitle",{{"text","PRIVACY_PEER_TEXT"},{"startMs",2500},{"durationMs",500}});
    require(studio->error().isEmpty(),studio->error());
    const auto maliciousBefore=db.get("documents",pid);
    for(auto v:maliciousBefore.value("clips").toArray()){
        const auto c=v.toObject();if(c.value("track")=="subtitle"&&c.value("text")=="PRIVACY_PEER_TEXT")peerId=c.value("id").toString();
    }
    require(!peerId.isEmpty(),"actual protected subtitle fixture");
    malicious=true;const int previousPlans=plans;
    require(studio->send(owner),studio->error());const auto rejected=nextJob();
    require(plans>previousPlans&&plans<=previousPlans+4&&rejected.value("status")=="failed"&&
        !db.hasRoundEdits(pid,rejected.value("id").toString())&&
        ScopeEvidence::snapshotHash(maliciousBefore)==ScopeEvidence::snapshotHash(db.get("documents",pid)),"actual extra unauthorized command zero writes");
    malicious=false;tail=true;
    activeOwner="依照所选剪辑风格把当前已导入素材编排成一部2秒旅行短片，适当加入转场，保留原声，只保存草稿";
    const auto postsBefore=plans;
    require(studio->send(activeOwner),studio->error());const auto tailRejected=nextJob();
    require(plans>postsBefore&&plans<=postsBefore+4&&tailRejected.value("status")=="failed"&&
        !db.hasRoundEdits(pid,tailRejected.value("id").toString())&&
        ScopeEvidence::snapshotHash(maliciousBefore)==ScopeEvidence::snapshotHash(db.get("documents",pid)),"actual review-tail protected cue never modified");
    std::cout<<"PASS actual selected whole cold retry, transition/PCM/undo/redo, unauthorized extra command and protected tail zero writes\n";
}
}
int main(int argc,char**argv){
    QGuiApplication app(argc,argv);
    try{runWholeSelectedStyle();return 0;}catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}
}
