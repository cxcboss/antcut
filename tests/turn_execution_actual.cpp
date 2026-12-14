// Actual default-safe owner turn -> native source worker -> real helper
// loopback capture -> durable terminal. Synthetic media only.
#define main old_rebuild_fixture_main
#include "provider_rebuild_actual.cpp"
#undef main
#include "sourcescopecertificate.h"
#include "core/sourceanalysis.h"
#include <cmath>

namespace {
QString wave(const QTemporaryDir&tmp,bool spoken){
    const auto path=tmp.filePath(spoken?"local-utterance.wav":"existing-voice.wav");
    if(spoken){
#ifdef Q_OS_MACOS
        const auto aiff=tmp.filePath("spoken-fixture.aiff");
        require(QProcess::execute("/usr/bin/say",{"-r","155","-o",aiff,"The yellow garden is open. The yellow garden is open. The yellow garden is open."})==0,
            "actual synthetic local speech generator");
        require(QProcess::execute("ffmpeg",{"-nostdin","-v","error","-y","-i",aiff,"-ar","16000","-ac","1","-c:a","pcm_s16le",path})==0,
            "actual synthetic speech PCM");
#else
        throw std::runtime_error("spoken synthetic fixture requires native Mac say; not a Windows qualification");
#endif
    }else require(QProcess::execute("ffmpeg",{"-nostdin","-v","error","-y","-f","lavfi","-i",
        "sine=frequency=460:sample_rate=16000:duration=2.4","-ar","16000","-ac","1","-c:a","pcm_s16le",path})==0,"synthetic protected voice");
    return path;
}
void saveRaw(const QString&name,const Capture&capture){
    const auto dir=qEnvironmentVariable("ANTCUT_TURN_EXECUTION_CAPTURE");if(dir.isEmpty())return;
    QDir().mkpath(dir);QFile f(QDir(dir).filePath(name));require(f.open(QIODevice::WriteOnly)&&f.write(capture.rawBody)==capture.rawBody.size(),"raw capture");
}
void runTurns(bool speechOnly,bool commandlessOnly,bool ambiguityOnly=false,bool boundCommandlessOnly=false,bool styleOnly=false,bool styleSafeOnly=false){
    QTemporaryDir tmp;require(tmp.isValid(),"private fixture");
    const auto r=video(tmp,"A1.mp4","red"),b=video(tmp,"A11.mp4","blue"),p=video(tmp,"PRIVACY_OTHER.mp4","green"),v=wave(tmp,false);
    const auto speech=speechOnly?wave(tmp,true):QString();
    const auto sha=[](const QString&path){QFile f(path);require(f.open(QIODevice::ReadOnly),"actual synthetic source bytes");
        QCryptographicHash h(QCryptographicHash::Sha256);require(h.addData(&f),"actual synthetic source SHA");return h.result();};
    QMap<QString,QByteArray> hashes;for(const auto&path:QStringList{r,b,p,v})hashes[path]=sha(path);
    if(speechOnly)hashes[speech]=sha(speech);
    const auto sourceIntact=[&]{for(auto it=hashes.constBegin();it!=hashes.constEnd();++it)require(sha(it.key())==it.value(),"source bytes unexpectedly changed");};
    MediaEngine media;Studio studio(tmp.filePath("store"),&media);Store db(tmp.filePath("store"));Loopback ep;
    require(studio.saveConnection({{"id","turn-provider"},{"name","synthetic"},{"kind","api"},{"model","mimo-turn-fixture"},
        {"vision",false},{"visionAuto",false},{"visionModel",QString()},{"endpoint",ep.url()}}),studio.error());
    studio.newProject("PRIVACY_PEER_PROJECT");const auto peer=studio.projectId();studio.importUrls({QUrl::fromLocalFile(p)});
    waitFor([&]{return studio.timelineClips().size()==1&&!studio.busy();},"peer imported");
    const auto peerHash=ScopeEvidence::snapshotHash(db.get("documents",peer));
    studio.newProject("Synthetic turn contract");const auto pid=studio.projectId();studio.setActiveConnectionId("turn-provider");
    studio.importUrls({QUrl::fromLocalFile(r),QUrl::fromLocalFile(b)});
    waitFor([&]{return studio.timelineClips().size()==2&&!studio.busy();},"current pictures imported");
    QVariantList audio{QUrl::fromLocalFile(v)};if(speechOnly)audio.append(QUrl::fromLocalFile(speech));
    studio.importBinUrls(audio);
    waitFor([&]{return studio.assets().size()==(speechOnly?4:3)&&!studio.busy();},"audio bin imported");
    auto doc=db.get("documents",pid);auto assets=doc.value("assets").toArray();QString red,blue,voice,recording;
    for(qsizetype i=0;i<assets.size();++i){auto a=assets.at(i).toObject();
        const auto id=a.value("id").toString(),name=a.value("name").toString();
        if(name=="A1.mp4"){red=id;a["name"]="A1";}
        else if(name=="A11.mp4"){blue=id;a["name"]="A11";}
        else if(name=="existing-voice.wav"){voice=id;a["name"]="PRIVACY_VOICE";}
        else if(name=="local-utterance.wav"){recording=id;a["name"]="B11";}
        assets.replace(i,a);
    }
    require(!red.isEmpty()&&!blue.isEmpty()&&!voice.isEmpty()&&(!speechOnly||!recording.isEmpty()),"actual imported IDs");
    doc["assets"]=assets;
    QJsonArray rows;QString redRow,blueRow;
    for(auto e:doc.value("clips").toArray()){
        auto c=e.toObject();if(c.value("assetId")==red){redRow=c.value("id").toString();c["startMs"]=0;rows.append(c);}
    }
    for(auto e:doc.value("clips").toArray()){
        auto c=e.toObject();if(c.value("assetId")==blue){blueRow=c.value("id").toString();c["startMs"]=3000;c["inMs"]=1000;
            c["durationMs"]=2000;if(c.contains("sourceDurationMs"))c["sourceDurationMs"]=2000;rows.append(c);}
    }
    const QString voiceRow=newId();
    rows.append(QJsonObject{{"id",voiceRow},{"assetId",voice},{"track","voice"},{"startMs",0},{"inMs",0},{"durationMs",2400},
        {"volume",1.0},{"text","PRIVACY_VOICE_SCRIPT"}});
    const QString captionRow=styleSafeOnly?newId():QString();
    if(styleSafeOnly)rows.append(QJsonObject{{"id",captionRow},{"track","subtitle"},{"startMs",3900},
        {"durationMs",500},{"text","PRIVACY_CAPTION_SCRIPT"}});
    doc["clips"]=rows;db.saveDocument(doc);studio.openProject(pid);studio.setActiveConnectionId("turn-provider");
    const auto baseline=db.get("documents",pid);const auto baseHash=ScopeEvidence::snapshotHash(baseline);
    db.put("chat/"+pid,newId(),{{"id",newId()},{"role","user"},{"status","done"},{"text","PRIVACY_CONTEXT"},{"createdAt",nowISO()}});
    const auto unchanged=[&]{
        require(ScopeEvidence::snapshotHash(db.get("documents",pid))==baseHash,"public project changed during read");
        require(ScopeEvidence::snapshotHash(db.get("documents",peer))==peerHash,"peer project changed");
        sourceIntact();
    };
    int awaitSequence=0;
    const auto await=[&](const QString&owner,int timeout=120000){
        ++awaitSequence;
        require(studio.send(owner),studio.error());
        waitFor([&]{return !ep.error.isEmpty()||terminal(jobFor(db,pid,owner));},"actual terminal",timeout);
        const auto actual=jobFor(db,pid,owner);
        const auto capture=qEnvironmentVariable("ANTCUT_TURN_EXECUTION_CAPTURE");
        if(!capture.isEmpty()){
            const auto source=db.get("chat/"+pid,actual.value("messageId").toString());
            QFile f(QDir(capture).filePath("terminal-"+QString::number(awaitSequence)+".json"));
            if(f.open(QIODevice::WriteOnly))f.write(QJsonDocument(QJsonObject{{"job",actual},{"owner",source},{"fixtureError",ep.error}}).toJson(QJsonDocument::Indented));
            if(!ep.error.isEmpty()&&!ep.posts.isEmpty())saveRaw("failed-wire-"+QString::number(ep.posts.size())+".json",ep.posts.last());
        }
        require(ep.error.isEmpty(),ep.error);
        return actual;
    };
    const auto safe=[&](const Capture&c,const QString&owner){
        require(c.context.value("prompt")==owner&&c.images.isEmpty()&&!containsPrivate(c.context),"bounded raw provider projection");
        require(!c.rawBody.contains("sourceScopeCertificate")&&!c.rawBody.contains("turnExecutionContract")&&
            !c.rawBody.contains("PRIVACY_CONTEXT")&&!c.rawBody.contains("PRIVACY_VOICE_SCRIPT")&&!c.rawBody.contains(peer.toUtf8()),
            "raw provider got unrelated authority/private data");
    };
    if(ambiguityOnly){
        // Retain the original unbound owner phrases unchanged. This is
        // separate from the old generic planner terminal fixture below.
        for(const auto&owner:QStringList{"请缩短主画面","请剪短主画面","请剪短视频","请调整视频长度","请缩短视频"}){
            require(TurnExecutionContract::inspect(owner).kind==TurnExecutionContract::Kind::Clarify,"actual unbound picture edit");
            const auto posts=ep.posts.size();
            ep.received=[&](const Capture&,QTcpSocket*s){
                ep.error="unbound picture request reached provider";Loopback::answer(s,{{"reply","unexpected"},{"commands",QJsonArray{}}});
            };
            const auto done=await(owner);
            require(done.value("status")=="awaiting_input"&&done.value("needsInputQuestion")=="请指定片段或整片。"&&
                ep.posts.size()==posts&&done.value("analysis").toArray().isEmpty()&&
                !db.hasRoundEdits(pid,done.value("id").toString()),"actual local ambiguity/no POST/no write");
            unchanged();
        }
        return;
    }
    if(boundCommandlessOnly){
        // Same old response semantics, now under an independently complete
        // explicit finite visual target. Keep old fixture/expectations.
        struct Case{QString owner,reply,disposition;int plans;bool question;};
        for(const auto&test:QList<Case>{
            {"第2段视频太长，剪短一点","没有计划","",2,false},
            {"请缩短第2段视频","已修改成片","clarify",2,false},
            {"请把第二段视频剪短","已完成剪辑，请确认还有哪一段？","clarify",2,false},
            {"请把第2个视频缩短一些","Finished editing. Please confirm which clip?","clarify",2,false},
            {"第二个视频缩短一点","请确认需要保留哪一部分？","",1,true}}){
            require(TurnExecutionContract::inspect(test.owner).directionalShorten,"independently finite present direction");
            const auto posts=ep.posts.size();int calls=0;
            ep.received=[&](const Capture&c,QTcpSocket*s){
                safe(c,test.owner);
                require(++calls<=test.plans&&c.context.value("project").toObject().value("clips").toArray().size()==1&&
                    c.context.value("project").toObject().value("clips").toArray().first().toObject().value("id")==blueRow&&
                    c.context.value("analysis").toArray().size()==1,"actual certified visual target only");
                if(calls==2)require(c.context.value("planFeedback").toString().contains("模型未返回可执行的时间线剪辑指令"),
                    "bound empty plan must drive limited real correction");
                QJsonObject answer{{"reply",test.reply},{"commands",QJsonArray{}}};
                if(!test.disposition.isEmpty())answer["readOnlyDisposition"]=test.disposition;
                Loopback::answer(s,answer);
            };
            const auto done=await(test.owner);
            require(calls==test.plans&&ep.posts.size()==posts+test.plans&&
                done.value("status")==QString(test.question?"awaiting_input":"failed")&&
                !done.value("outcomeVerified").toBool()&&!done.value("outcomePartial").toBool()&&
                !db.hasRoundEdits(pid,done.value("id").toString()),"bound empty/false-completion no write");
            if(test.question)require(done.value("needsInputQuestion")==test.reply,"retain genuine question");
            else require(done.value("lastValidatedPlanError").toString().contains("模型未返回可执行的时间线剪辑指令")&&
                !done.value("reply").toString().contains(test.reply)&&!done.value("needsInputQuestion").isString(),"exhausted bound empty plan is not completed");
            unchanged();
        }
        return;
    }
    if(styleSafeOnly){
        // The original --selected-style oracle (kept verbatim below) was
        // observed to save an interior gap and leak protected voice in
        // generic expert review on 3b5024e. This independent successor
        // retains that exact unsafe candidate as a required zero-write
        // correction control, and separately proves a safe, shorter export.
        studio.saveStyle({{"id","synthetic-style"},{"name","Synthetic pace"},{"pace","Short clear picture cuts"},
            {"writing","PRIVACY_UNUSED_STYLE_SCRIPT"}});
        studio.setActiveStyleId("synthetic-style");
        const QString owner="按照选择的风格剪辑视频，缩短主画面";
        require(TurnExecutionContract::inspect(owner).selectedStyleShorten,"actual selected-style scope");
        const auto scopedWire=[&](const Capture&c,const QString&prompt){
            safe(c,prompt);const auto context=c.context,project=context.value("project").toObject();
            const auto clips=project.value("clips").toArray(),assets=project.value("assets").toArray();
            require(clips.size()==2&&assets.size()==2&&context.value("analysis").toArray().size()==2&&
                context.value("style").toObject().value("id")=="synthetic-style"&&!c.rawBody.contains("PRIVACY_UNUSED_STYLE_SCRIPT")&&
                !c.rawBody.contains("selectedStyleProof")&&!c.rawBody.contains(voiceRow.toUtf8())&&!c.rawBody.contains(voice.toUtf8())&&
                !c.rawBody.contains(captionRow.toUtf8())&&!c.rawBody.contains("PRIVACY_CAPTION_SCRIPT")&&
                !context.contains("timeline")&&!context.contains("technicalReview"),"actual authorized picture-only plan/verify; no whole expert wire");
            for(auto v:context.value("analysis").toArray())require(!v.toObject().value("analysis").toObject().value("audio").isObject(),"no unnecessary speech");
        };
        const auto aliasFor=[&](const Capture&c,const QString&id){
            for(auto v:c.context.value("project").toObject().value("clips").toArray())
                if(v.toObject().value("id")==id)return v.toObject().value("editRef").toString(id);
            return QString();
        };
        auto planTrim=[&](const Capture&c,QTcpSocket*s,const QString&target,qint64 in,qint64 length){
            const auto alias=aliasFor(c,target);require(!alias.isEmpty(),"actual scope alias");
            Loopback::answer(s,{{"reply","候选"},{"commands",QJsonArray{
                QJsonObject{{"type","trim"},{"clipId",alias},{"inMs",in},{"durationMs",length}}}}});
        };
        int plans=0,verifies=0;const auto posts=ep.posts.size();
        ep.received=[&](const Capture&c,QTcpSocket*s){
            scopedWire(c,owner);
            if(c.context.value("executionMode")=="plan"){
                require(++plans<=2,"limited safe correction");
                saveRaw("safe-style-plan-"+QString::number(plans)+".json",c);
                require(ScopeEvidence::snapshotHash(db.get("documents",pid))==baseHash,
                    "unsafe original interior candidate wrote before correction");
                if(plans==1)planTrim(c,s,redRow,300,1800);
                else{
                    require(c.context.value("planFeedback").toString().contains("画面间隙"),"explicit bounded quality correction");
                    planTrim(c,s,blueRow,1200,1500);
                }
            }else if(c.context.value("executionMode")=="verify"){
                require(++verifies==1&&c.context.value("verifiedSteps").toArray().size()==1,"independent actual completion verify");
                saveRaw("safe-style-verify.json",c);
                Loopback::answer(s,{{"completionCheck",QJsonObject{{"status","passed"},{"summary","实际主画面缩短"}}},{"commands",QJsonArray{}}});
            }else require(false,"unexpected generic expert review");
        };
        const auto done=await(owner),after=db.get("documents",pid);
        require(done.value("status")=="completed"&&plans==2&&verifies==1&&ep.posts.size()==posts+3&&
            done.value("editReview").toObject().value("selectedStyle").toBool()&&
            done.value("editReview").toObject().value("done").toBool()&&
            done.value("expertReview").toObject().value("status")=="local"&&
            !done.value("expertReview").toObject().value("visual").toBool()&&
            after.value("assets")==baseline.value("assets")&&after.value("revision").toInteger()==baseline.value("revision").toInteger()+1&&
            ScopeEvidence::referenceRow(after,blueRow).value("inMs")==1200&&
            ScopeEvidence::referenceRow(after,blueRow).value("durationMs")==1500&&
            ScopeEvidence::referenceRow(after,blueRow).value("startMs")==3000&&
            ScopeEvidence::referenceRow(after,redRow)==ScopeEvidence::referenceRow(baseline,redRow)&&
            ScopeEvidence::referenceRow(after,voiceRow)==ScopeEvidence::referenceRow(baseline,voiceRow)&&
            ScopeEvidence::referenceRow(after,captionRow)==ScopeEvidence::referenceRow(baseline,captionRow)&&
            Edit::videoGaps(after).isEmpty()&&Edit::filmEnd(after)==4500&&
            db.hasRoundEdits(pid,done.value("id").toString()),"actual authorized safe tail shorten, protected voice/caption, one native receipt");
        const auto mp4=tmp.filePath("selected-style-safe.mp4");
        studio.exportTo(QUrl::fromLocalFile(mp4));
        waitFor([&]{return QFileInfo(mp4).size()>0&&!media.exporting();},"actual safe style render");
        QProcess probe;probe.start("ffprobe",{"-v","error","-show_entries","format=duration","-of","default=noprint_wrappers=1:nokey=1",mp4});
        require(probe.waitForFinished(15000)&&probe.exitCode()==0,"actual safe style duration");
        bool ok=false;const auto duration=QString::fromUtf8(probe.readAllStandardOutput()).trimmed().toDouble(&ok);
        require(ok&&duration>=4.4&&duration<=4.6,"actual shortened output duration");
        const auto checkFrame=[&](QString time,bool blue){
            QProcess decoder;decoder.start("ffmpeg",{"-nostdin","-v","error","-ss",time,"-i",mp4,"-frames:v","1",
                "-f","image2pipe","-vcodec","png","-threads","1","-"});
            require(decoder.waitForFinished(15000)&&decoder.exitCode()==0,"actual safe style frame decode");
            require(colorFraction(QImage::fromData(decoder.readAllStandardOutput()),blue)>.75,"actual safe style red/blue scene continuity");
        };
        checkFrame("0.5",false);checkFrame("2.5",false);checkFrame("3.2",true);checkFrame("4.45",true);
        const auto rms=[&](QString at){
            QProcess decoder;decoder.start("ffmpeg",{"-nostdin","-v","error","-ss",at,"-i",mp4,"-t","0.4","-vn",
                "-ar","16000","-ac","1","-f","s16le","-"});
            require(decoder.waitForFinished(15000)&&decoder.exitCode()==0,"actual protected audio decode");
            const auto bytes=decoder.readAllStandardOutput();
            require(bytes.size()%2==0,"actual protected audio sample alignment");
            if(bytes.isEmpty())return 0.; // absent trailing audio packets are silence
            require(bytes.size()>=10000,"actual protected audio samples");
            double energy=0;for(qsizetype n=0;n<bytes.size();n+=2){
                const unsigned raw=uchar(bytes[n])|(unsigned(uchar(bytes[n+1]))<<8);
                const double value=(raw>=32768?double(raw)-65536:double(raw))/32768.;
                energy+=value*value;
            }
            return std::sqrt(energy/(bytes.size()/2));
        };
        require(rms("0.5")>.01&&rms("3.2")<.005,"actual protected tone playback and silent peer source");
        const auto capture=qEnvironmentVariable("ANTCUT_TURN_EXECUTION_CAPTURE");
        if(!capture.isEmpty())require(QFile::copy(mp4,QDir(capture).filePath("selected-style-safe.mp4")),"retain actual safe style output");
        studio.undo();require(db.get("documents",pid).value("clips")==baseline.value("clips")&&
            db.get("documents",pid).value("assets")==baseline.value("assets"),"native style exact undo");
        struct Denied{QString owner;QString target;qint64 in,length;};
        const QList<Denied> denied{
            {"按所选风格剪辑当前视频，剪短主画面",redRow,300,1800},
            {"使用选定的风格剪辑视频，缩短主画面",blueRow,1000,500},
            {"依照已选的风格编辑当前视频，剪短主画面",voiceRow,0,1000}
        };
        for(const auto &bad:denied){
            require(TurnExecutionContract::inspect(bad.owner).selectedStyleShorten,"independently recognized denied style prompt");
            const auto protectedBefore=db.get("documents",pid);const auto beforeBad=ep.posts.size();int calls=0;
            ep.received=[&](const Capture&c,QTcpSocket*s){
                scopedWire(c,bad.owner);require(c.context.value("executionMode")=="plan"&&++calls<=2,"bounded denied style correction");
                saveRaw("denied-style-"+QString::number(beforeBad)+"-"+QString::number(calls)+".json",c);
                require(db.get("documents",pid)==protectedBefore,"unsafe style candidate wrote before rejection");
                if(bad.target==voiceRow)Loopback::answer(s,{{"reply","wrong"},{"commands",QJsonArray{
                    QJsonObject{{"type","volume"},{"clipId",voiceRow},{"volume",0}}}}});
                else planTrim(c,s,bad.target,bad.in,bad.length);
            };
            const auto rejected=await(bad.owner);
            require(rejected.value("status")=="failed"&&calls==2&&ep.posts.size()==beforeBad+2&&
                db.get("documents",pid)==protectedBefore&&!db.hasRoundEdits(pid,rejected.value("id").toString()),
                "unsafe interior gap/protected caption-tail crop/voice edit all fail zero write");
        }
        studio.setActiveStyleId("none");const auto noStylePosts=ep.posts.size();
        const auto protectedBefore=db.get("documents",pid);
        const QString missing="根据所选风格剪辑视频，缩短主画面";
        ep.received=[&](const Capture&,QTcpSocket*s){ep.error="missing selected style reached provider";Loopback::answer(s,{{"reply","unexpected"},{"commands",QJsonArray{}}});};
        const auto absent=await(missing);
        require(absent.value("status")=="awaiting_input"&&ep.posts.size()==noStylePosts&&db.get("documents",pid)==protectedBefore,
            "missing actual style, local question only");
        // An interrupted old generic review stage is not permission to
        // send either a whole project or a partial selected-style payload
        // when its owner/snapshot certificate cannot be reconstructed.
        for(const bool staleWording:{false,true}){
            const auto recoveryOwner=staleWording?QString("检查当前剪辑风格和成片"):QString("使用已选风格剪辑视频，缩短主画面");
            const auto messageId=newId(),jobId=newId();
            const auto beforeRecovery=db.get("documents",pid);
            const auto cert=TurnExecutionContract::freeze(recoveryOwner,beforeRecovery,messageId);
            auto ownerRow=QJsonObject{{"id",messageId},{"role","user"},{"status","running"},{"text",recoveryOwner},
                {"createdAt",nowISO()},{"turnExecutionContract",cert}};
            QJsonObject job{{"id",jobId},{"projectId",pid},{"scope",pid},{"messageId",messageId},{"prompt",recoveryOwner},
                {"status","queued"},{"stage","expertReview"},{"phase","恢复待核对"},{"index",0},
                {"connectionId","turn-provider"},{"requestedModel","mimo-turn-fixture"},{"createdAt",nowISO()},
                {"turnExecutionContract",cert},{"selectedStyleProof",QJsonObject{}},
                {"editReview",QJsonObject{{"expert",true},{"continuous",true}}}};
            db.transaction([&]{db.put("chat/"+pid,messageId,ownerRow);db.put("jobs",jobId,job);
                db.put("jobHeads",jobId,QJsonObject{{"id",jobId},{"projectId",pid},{"scope",pid},{"messageId",messageId},
                    {"status","queued"},{"phase","恢复待核对"},{"stage","expertReview"},{"createdAt",nowISO()}});});
            const auto before=ep.posts.size();
            ep.received=[&](const Capture&,QTcpSocket*){throw std::runtime_error("old selected-style expert recovery cannot reach provider");};
            studio.resumeQueue();waitFor([&]{return terminal(db.get("jobs",jobId));},"actual persisted selected-style expert recovery");
            const auto stopped=db.get("jobs",jobId);
            require((stopped.value("status")=="failed"||stopped.value("status")=="awaiting_input")&&
                ep.posts.size()==before&&db.get("documents",pid)==beforeRecovery&&!db.hasRoundEdits(pid,jobId),
                "old or stale-marker expert stage has zero provider exposure and no write");
        }
        sourceIntact();require(ScopeEvidence::snapshotHash(db.get("documents",peer))==peerHash,"peer intact");
        std::cerr<<"SELECTED_STYLE_SAFE actual native corrected unsafe candidate + bounded verify + decoded output + exact undo + zero-write negatives\n";
        return;
    }
    if(styleOnly){
        studio.saveStyle({{"id","synthetic-style"},{"name","Synthetic pace"},{"pace","Short clear picture cuts"},
            {"writing","PRIVACY_UNUSED_STYLE_SCRIPT"}});
        studio.setActiveStyleId("synthetic-style");
        const QString owner="按照选择的风格剪辑视频，缩短主画面";
        require(TurnExecutionContract::inspect(owner).selectedStyleShorten,"actual selected-style scope");
        int plans=0,verifies=0;const auto posts=ep.posts.size();
        ep.received=[&](const Capture&c,QTcpSocket*s){
            safe(c,owner);const auto context=c.context,project=context.value("project").toObject();
            const auto clips=project.value("clips").toArray(),assets=project.value("assets").toArray();
            require(clips.size()==2&&assets.size()==2&&context.value("analysis").toArray().size()==2&&
                context.value("style").toObject().value("id")=="synthetic-style"&&!c.rawBody.contains("PRIVACY_UNUSED_STYLE_SCRIPT")&&
                !c.rawBody.contains("selectedStyleProof")&&!c.rawBody.contains(voiceRow.toUtf8()),"only authorized primary rows and selected visual style");
            for(auto v:context.value("analysis").toArray())require(!v.toObject().value("analysis").toObject().value("audio").isObject(),"no unnecessary speech");
            if(context.value("executionMode")=="plan"){
                require(++plans==1,"one actual style plan");QString alias;
                for(auto v:clips)if(v.toObject().value("id")==redRow)alias=v.toObject().value("editRef").toString(redRow);
                require(!alias.isEmpty(),"actual trim alias");
                Loopback::answer(s,{{"reply","候选"},{"commands",QJsonArray{QJsonObject{{"type","trim"},{"clipId",alias},{"inMs",300},{"durationMs",1800}}}}});
            }else if(context.value("executionMode")=="verify"){
                require(++verifies==1&&context.value("verifiedSteps").toArray().size()==1,"independent native style verify");
                Loopback::answer(s,{{"completionCheck",QJsonObject{{"status","passed"},{"summary","实际主画面缩短"}}},{"commands",QJsonArray{}}});
            }else require(false,"unexpected style mode");
        };
        const auto done=await(owner);const auto after=db.get("documents",pid);
        require(done.value("status")=="completed"&&plans==1&&verifies==1&&ep.posts.size()==posts+2&&
            after.value("assets")==baseline.value("assets")&&after.value("revision").toInteger()==baseline.value("revision").toInteger()+1&&
            ScopeEvidence::referenceRow(after,redRow).value("inMs")==300&&ScopeEvidence::referenceRow(after,redRow).value("durationMs")==1800&&
            ScopeEvidence::referenceRow(after,blueRow)==ScopeEvidence::referenceRow(baseline,blueRow)&&
            ScopeEvidence::referenceRow(after,voiceRow)==ScopeEvidence::referenceRow(baseline,voiceRow)&&
            db.hasRoundEdits(pid,done.value("id").toString()),"actual style trim and native saved round");
        studio.undo();require(db.get("documents",pid).value("clips")==baseline.value("clips"),"style undo exact rows");
        const auto protectedBefore=db.get("documents",pid);const auto beforeBad=ep.posts.size();
        const QString badOwner="按所选风格剪辑当前视频，剪短主画面";
        int badPlans=0;
        ep.received=[&](const Capture&c,QTcpSocket*s){
            safe(c,badOwner);require(c.context.value("executionMode")=="plan"&&++badPlans<=2,"bounded style rejection");
            if(badPlans==1)Loopback::answer(s,{{"reply","wrong"},{"commands",QJsonArray{QJsonObject{{"type","volume"},{"clipId",voiceRow},{"volume",0}}}}});
            else Loopback::answer(s,{{"reply","没有计划"},{"commands",QJsonArray{}}});
        };
        const auto rejected=await(badOwner);
        require(rejected.value("status")=="failed"&&db.get("documents",pid)==protectedBefore&&ep.posts.size()==beforeBad+2&&
            !db.hasRoundEdits(pid,rejected.value("id").toString()),"actual aligned style cannot modify voice");
        studio.setActiveStyleId("none");const auto noStylePosts=ep.posts.size();
        const QString missing="使用选定的风格剪辑视频，缩短主画面";
        ep.received=[&](const Capture&,QTcpSocket*s){ep.error="missing selected style reached provider";Loopback::answer(s,{{"reply","unexpected"},{"commands",QJsonArray{}}});};
        const auto absent=await(missing);
        require(absent.value("status")=="awaiting_input"&&ep.posts.size()==noStylePosts&&db.get("documents",pid)==protectedBefore,
            "missing actual style, local question only");
        sourceIntact();require(ScopeEvidence::snapshotHash(db.get("documents",peer))==peerHash,"peer intact");
        return;
    }
    if(commandlessOnly){
        // Isolate the actual generic plan terminal path; retain all older
        // raw-denial, read and exact-edit oracles unchanged.
        struct Case { QString owner,reply,disposition; int plans; bool question; };
        for(const auto &test:QList<Case>{
            {"请缩短主画面","没有计划","",2,false},
            {"请剪短主画面","已修改成片","clarify",2,false},
            {"请剪短视频","已完成剪辑，请确认还有哪一段？","clarify",2,false},
            {"请调整视频长度","Finished editing. Please confirm which clip?","clarify",2,false},
            {"请缩短视频","请确认需要缩短哪一个视频？","",1,true}
        }){
            require(TurnExecutionContract::inspect(test.owner).kind==TurnExecutionContract::Kind::Edit,
                "fixture must use an independently certified present edit");
            int calls=0;
            const auto before=ep.posts.size();
            ep.received=[&](const Capture&c,QTcpSocket*s){
                require(c.context.value("prompt")==test.owner&&++calls<=test.plans,
                    "actual bounded edit retry count");
                if(calls==2)require(c.context.value("planFeedback").toString().contains("模型未返回可执行的时间线剪辑指令"),
                    "empty plan must drive real corrective planning");
                require(ScopeEvidence::snapshotHash(db.get("documents",pid))==baseHash,
                    "empty plan wrote before terminal");
                QJsonObject answer{{"reply",test.reply},{"commands",QJsonArray{}}};
                if(!test.disposition.isEmpty())answer["readOnlyDisposition"]=test.disposition;
                Loopback::answer(s,answer);
            };
            const auto done=await(test.owner);
            const auto id=done.value("id").toString();
            require(!id.isEmpty()&&calls==test.plans&&ep.posts.size()==before+test.plans,
                "actual expected bounded plan calls");
            require(done.value("status")==QString(test.question?"awaiting_input":"failed")&&
                !done.value("outcomeVerified").toBool()&&!done.value("outcomePartial").toBool()&&
                done.value("commands").toArray().isEmpty()&&!db.hasRoundEdits(pid,id),
                "commandless owner edit must not save or falsely complete");
            if(test.question)require(done.value("needsInputQuestion")==test.reply,"retain genuine target question");
            else require(done.value("lastValidatedPlanError").toString().contains("模型未返回可执行的时间线剪辑指令")&&
                !done.value("reply").toString().contains(test.reply)&&!done.value("needsInputQuestion").isString(),
                "persist exhausted empty plan validation without echoing false completion");
            unchanged();
            std::cerr<<"TURN_ACTUAL empty-plan "<<(test.question?"question":"failed")<<" calls="<<calls<<" zero-delta\n";
        }
        return;
    }
    if(speechOnly){
        const QString owner="素材库里的「B11」从0秒到4秒实际说了什么？";int posts=0;
        ep.received=[&](const Capture&c,QTcpSocket*s){
            safe(c,owner);++posts;saveRaw("spoken.json",c);
            const auto e=c.context.value("readEvidence").toObject(),mode=e.value("modes").toObject();
            require(mode.value("speech").toBool()&&!mode.value("visual").toBool()&&!c.context.contains("analysis"),"actual speech-only scope");
            QJsonArray select;for(auto z:e.value("observations").toArray()){
                const auto o=z.toObject();const auto modality=o.value("modality").toString();
                require(modality.startsWith("speech")&&o.value("startMs").toInteger()>=0&&o.value("endMs").toInteger()<=4000,
                    "actual bounded speech rows");
                if(select.isEmpty())select.append(ProviderRequest::fields(o,{"id","modality","startMs","endMs","literal"}));
            }
            require(!select.isEmpty(),"actual local ASR must supply a real cue; no mocked transcript");
            Loopback::answer(s,{{"reply","请核对选择的实际转录"},{"commands",QJsonArray{}},{"readOnlyDisposition","answer"},{"readEvidenceSelections",select}});
        };
        const auto j=await(owner,180000);const auto records=j.value("analysis").toArray();
        require(posts==1&&records.size()==1&&records.first().toObject().value("assetId")==recording&&
            records.first().toObject().value("activityFrames")==0&&j.value("readEvidenceHostAnswer").toBool(),
            "actual audio-only local stage, no video");
        const auto stored=db.get(SourceAnalysis::dataSpace,records.first().toObject().value("ref").toString());
        require(stored.value("readSpeechOnly").toBool()&&stored.value("segments").toArray().isEmpty()&&
            !stored.value("audio").toObject().value("speech").toArray().isEmpty(),"actual native speech record");
        unchanged();std::cerr<<"TURN_ACTUAL speech-only records=1 frames=0 raw-post=1\n";return;
    }
    const auto metadata=[&](const QString&owner,QJsonObject answer,bool expectAnswer,const QString&label){
        const auto before=ep.posts.size();
        ep.received=[&](const Capture&c,QTcpSocket*s){
            safe(c,owner);saveRaw(label+".json",c);
            require(c.context.value("dialogueContract")==TurnExecutionContract::schema()&&
                c.context.value("requiresTimelineEdit")==false&&!c.context.contains("analysis")&&!c.context.contains("library"),
                "actual read-only schema without source study");
            const auto d=c.context.value("project").toObject();
            const auto outbound=QString::fromUtf8(QJsonDocument(c.context).toJson(QJsonDocument::Compact));
            for(const auto&nativeId:QStringList{pid,peer,red,blue,voice,redRow,blueRow,voiceRow})
                require(!outbound.contains(nativeId),"dialogue raw outbound excludes all native identities");
            require(!d.contains("id"),"dialogue has no native project identity");
            if(label=="voice"){
                const auto clips=d.value("clips").toArray();require(clips.size()==1&&clips.first().toObject().value("id")=="clip-ref-1"&&
                    clips.first().toObject().value("durationMs")==2400&&!d.contains("assets"),"only actual requested voice timing");
            }
            if(label=="help"||label=="quoted-help")
                require(!d.contains("clips")&&!d.contains("assets")&&d.size()==1,"operational capability has no current project rows/text");
            if(label=="hypothetical"){
                const auto clips=d.value("clips").toArray();require(clips.size()==1&&clips.first().toObject().value("id")=="clip-ref-1"&&
                    clips.first().toObject().value("durationMs")==2000,"actual requested geometry only");
            }
            Loopback::answer(s,answer);
        };
        const auto j=await(owner);
        require(ep.posts.size()==before+1&&j.value("analysis").toArray().isEmpty()&&j.value("commands").toArray().isEmpty()&&
            !j.value("savedTimelineEdit").toBool()&&j.value("status")==QString(expectAnswer?"completed":"awaiting_input")&&
            j.value("stage")==QString(expectAnswer?"dialogue_answer":"awaiting_input"),"actual dialogue terminal kind");
        unchanged();std::cerr<<"TURN_ACTUAL "<<label.toStdString()<<" zero-source/delta\n";
    };
    metadata("现有旁白最长一条多少毫秒？只问现状。",{{"reply","最长2400毫秒。"},{"commands",QJsonArray{}}},true,"voice");
    metadata("如果不开音色参考，能否把写好的文案朗读出来？只解释步骤。",
        {{"reply","可以用朗读功能，选择内置音色。"},{"commands",QJsonArray{}},{"readOnlyDisposition","answer"}},true,"help");
    metadata("只解释如何把文字“克隆素材原声”用作旁白。",
        {{"reply","可把这几个字作为旁白文字。"},{"commands",QJsonArray{}},{"readOnlyDisposition","answer"}},true,"quoted-help");
    metadata("假设把第二个视频的长度改为1.5秒，尾部会不会有空隙？",
        {{"reply","若不移动后续片段，长度缩短500毫秒。"},{"commands",QJsonArray{}}},true,"hypothetical");
    metadata("请问现有旁白的时长是多少？",{{"reply","请指定哪条旁白"},{"commands",QJsonArray{}},{"readOnlyDisposition","clarify"}},false,"explicit-clarification");
    metadata("请问现在视频画幅是多少？",{{"reply","已删除"},{"commands",QJsonArray{QJsonObject{{"type","remove"},{"clipId",redRow}}}}},false,"raw-write-rejected");
    metadata("查看当前工程的帧率是多少？",{{"reply","需要其它工程记录"},{"commands",QJsonArray{}},
        {"managerLookups",QJsonArray{QJsonObject{{"kind","messages"},{"projectId",peer}}}}},false,"raw-lookup-rejected");
    {
        const auto owner=QStringLiteral("只解释如何把文字“")+pid+QStringLiteral("”用作旁白。");
        require(TurnExecutionContract::dialogue(TurnExecutionContract::freeze(owner,baseline,"synthetic-read-owner")),
            "known-ID literal remains independently classified dialogue");
        const auto before=ep.posts.size();
        ep.received=[&](const Capture&,QTcpSocket*s){
            ep.error="known current project ID reached remote provider";
            Loopback::answer(s,{{"reply","unexpected"},{"commands",QJsonArray{}}});
        };
        const auto blocked=await(owner);
        require(ep.posts.size()==before&&blocked.value("status")=="awaiting_input"&&
            blocked.value("analysis").toArray().isEmpty()&&blocked.value("commands").toArray().isEmpty(),
            "known raw ID query blocked without source decode or edit");
        unchanged();
    }
    for(const bool forgedWrite:{false,true}){
        const auto owner=forgedWrite?QString("当前工程的画幅是多少？"):QString("现有项目的帧率是多少？");
        const auto messageId=newId(),jobId=newId();
        auto ownerRow=QJsonObject{{"id",messageId},{"role","user"},{"status","running"},{"text",owner},{"createdAt",nowISO()}};
        auto job=QJsonObject{{"id",jobId},{"projectId",pid},{"scope",pid},{"messageId",messageId},{"prompt",owner},
            {"status","queued"},{"stage",forgedWrite?"execute":"analyze"},{"phase","恢复待核对"},{"index",0},
            {"connectionId","turn-provider"},{"requestedModel","mimo-turn-fixture"},{"createdAt",nowISO()}};
        if(forgedWrite){
            const auto cert=TurnExecutionContract::freeze(owner,db.get("documents",pid),messageId);
            ownerRow["turnExecutionContract"]=cert;job["turnExecutionContract"]=cert;
            job["commands"]=QJsonArray{QJsonObject{{"type","remove"},{"clipId",redRow},{"stepId",newId()}}};
        }
        db.transaction([&]{db.put("chat/"+pid,messageId,ownerRow);db.put("jobs",jobId,job);
            db.put("jobHeads",jobId,QJsonObject{{"id",jobId},{"projectId",pid},{"scope",pid},{"messageId",messageId},
                {"status","queued"},{"phase","恢复待核对"},{"stage",job["stage"]},{"createdAt",nowISO()}});});
        const auto before=ep.posts.size();ep.received=[&](const Capture&,QTcpSocket*){throw std::runtime_error("old read recovery cannot reach provider");};
        studio.resumeQueue();waitFor([&]{return terminal(db.get("jobs",jobId));},"actual persisted read recovery guard");
        const auto done=db.get("jobs",jobId);
        require(done["status"]==QString(forgedWrite?"failed":"awaiting_input")&&done["analysis"].toArray().isEmpty()&&
            !db.hasRoundEdits(pid,jobId)&&ep.posts.size()==before,"actual recovered/corrupted read zero mutation and POST");
        unchanged();
    }
    // The actual named source read must select only the retained current
    // A11 (not A1) clip's local visual window and no remote images.
    const QString visualOwner="视频名为“A11”的画面是什么颜色？";int visualPosts=0;
    ep.received=[&](const Capture&c,QTcpSocket*s){
        safe(c,visualOwner);++visualPosts;saveRaw("visual.json",c);
        const auto e=c.context.value("readEvidence").toObject(),mode=e.value("modes").toObject();
        require(!mode.value("speech").toBool()&&mode.value("visualScene").toBool()&&!c.context.contains("analysis")&&
            !c.context.value("project").toObject().contains("assets"),"only actual visual observations");
        QJsonArray select;
        for(auto z:e.value("observations").toArray()){
            const auto o=z.toObject();
            require(o.value("modality")=="visual_scene"&&o.value("startMs").toInteger()>=1000&&o.value("endMs").toInteger()<3000,
                "authorized named A11 clip range only");
            if(select.isEmpty())select.append(ProviderRequest::fields(o,{"id","modality","startMs","endMs","literal"}));
        }
        require(!select.isEmpty(),"actual native visual observation missing");
        Loopback::answer(s,{{"reply","选择实际本机观察"},{"commands",QJsonArray{}},{"readOnlyDisposition","answer"},{"readEvidenceSelections",select}});
    };
    auto j=await(visualOwner);
    require(visualPosts==1&&j.value("analysis").toArray().size()==1&&j.value("analysis").toArray().first().toObject().value("assetId")==blue&&
        j.value("readEvidenceHostAnswer").toBool()&&j.value("status")=="awaiting_input","actual visual uncertain remains honest");
    unchanged();
    const auto postCount=ep.posts.size();ep.received=[&](const Capture&,QTcpSocket*){throw std::runtime_error("ambiguous or unknown source must not POST");};
    for(auto owner:QStringList{"视频名为“A111”的画面是什么颜色？","画面出现了什么？"}){
        const auto no=await(owner);
        require(no.value("status")=="awaiting_input"&&no.value("analysis").toArray().isEmpty()&&ep.posts.size()==postCount,"unbound read no source/post");unchanged();
    }
    const QString missing="视频名为“A11”的画面招牌写着什么？";
    ep.received=[&](const Capture&c,QTcpSocket*s){safe(c,missing);saveRaw("missing-ocr.json",c);
        const auto e=c.context.value("readEvidence").toObject();require(e.value("modes").toObject().value("visualText").toBool(),"actual visual literal goal");
        Loopback::answer(s,{{"reply","没有识别到文字"},{"commands",QJsonArray{}},{"readOnlyDisposition","clarify"},{"readEvidenceSelections",QJsonArray{}}});
    };
    j=await(missing);require(j.value("status")=="awaiting_input"&&j.value("readEvidenceHostAnswer").toBool(),"missing OCR not promoted to fact");unchanged();

    const QString split="在第二个视频的原片1.5秒处切开，原有旁白保持原样。";int splitPosts=0;
    const auto exact=LegacyScoped::compile(baseline,split);
    require(exact.value("command").toObject().value("atMs")==3500,"actual independently compiled source-time split");
    ep.received=[&](const Capture&c,QTcpSocket*s){safe(c,split);saveRaw("exact-split.json",c);++splitPosts;
        require(c.context.value("analysis").toArray().isEmpty()&&!c.context.contains("sourceVoiceReference")&&
            !c.context.value("sourceStudy").toBool(),"finite edit no picture/narration dependency");
        auto candidate=exact.value("command").toObject();
        if(qEnvironmentVariableIntValue("ANTCUT_TURN_OPAQUE_COMPANION")==1){
            const auto projected=c.context.value("project").toObject();
            const auto rows=projected.value("clips").toArray();
            const auto alias=rows.size()==1?rows.first().toObject().value("id").toString():QString{};
            const auto raw=QString::fromUtf8(QJsonDocument(c.context).toJson(QJsonDocument::Compact));
            require(alias.startsWith("C")&&alias!=blueRow&&alias!=redRow&&
                    !raw.contains(pid)&&!raw.contains(blueRow)&&!raw.contains(redRow)&&!raw.contains(voiceRow),
                    "actual opaque scope, current captured alias only; independent exact split parameters preserved");
            candidate["clipId"]=alias;
        }
        // Without the companion flag the original stable native ID remains
        // the preserved historical/raw protocol diagnostic, now rejected.
        Loopback::answer(s,{{"reply","执行指定切分"},{"commands",QJsonArray{candidate}}});
    };
    j=await(split);
    const auto after=db.get("documents",pid);const auto scoped=j.value("scopeBoundSteps").toArray();
    require(splitPosts==1&&j.value("status")=="completed"&&j.value("outcomeVerified").toBool()&&scoped.size()==1&&
        !j.value("outcomePartial").toBool()&&j.value("analysis").toArray().isEmpty(),"actual exact completion receipt");
    const auto sid=scoped.first().toObject().value("stepId").toString();const auto receipt=db.get("scopedWriteReceipts",j.value("id").toString()+"/"+sid);
    require(receipt.value("afterHash")==ScopeEvidence::snapshotHash(after)&&receipt.value("exactResultRows").toArray().size()==2&&
        ScopeEvidence::referenceRow(after,voiceRow)==ScopeEvidence::referenceRow(baseline,voiceRow)&&after.value("assets")==baseline.value("assets"),
        "actual protected voice and asset rows unchanged, durable exact receipt");
    const auto mp4=tmp.filePath("actual-split.mp4");studio.exportTo(QUrl::fromLocalFile(mp4));
    waitFor([&]{return QFileInfo(mp4).size()>0&&!media.exporting();},"actual export");
    QProcess probe;probe.start("ffprobe",{"-v","error","-show_entries","format=duration","-of","default=noprint_wrappers=1:nokey=1",mp4});
    require(probe.waitForFinished(15000)&&probe.exitCode()==0,"actual exported MP4 probe");bool durationOk=false;
    const auto duration=QString::fromUtf8(probe.readAllStandardOutput()).trimmed().toDouble(&durationOk);
    require(durationOk&&duration>4.8&&duration<5.3,"actual rendered length around 5 seconds");
    const auto captures=qEnvironmentVariable("ANTCUT_TURN_EXECUTION_CAPTURE");if(!captures.isEmpty())QFile::copy(mp4,QDir(captures).filePath("actual-split.mp4"));
    studio.undo();const auto restored=db.get("documents",pid);
    require(restored.value("clips")==baseline.value("clips")&&restored.value("assets")==baseline.value("assets")&&
        ScopeEvidence::snapshotHash(db.get("documents",peer))==peerHash,"whole exact round undo preserves other project");
    std::cerr<<"TURN_ACTUAL visual/negative/raw/actual-exact-split+mp4+undo PASS\n";
    const QString edit="把第二个视频缩短到1.5秒，原有旁白保持原样。";
    ep.received=[&](const Capture&c,QTcpSocket*s){safe(c,edit);Loopback::answer(s,{{"reply","已改"},{"commands",QJsonArray{}}});};
    j=await(edit);require(j.value("status")!="completed"&&db.get("documents",pid).value("clips")==restored.value("clips"),"fake edit answer cannot complete");
    sourceIntact();
    const auto selectionReply=[](const Capture&c){
        QJsonArray select;for(auto z:c.context.value("readEvidence").toObject().value("observations").toArray()){
            const auto o=z.toObject();if(select.isEmpty())select.append(ProviderRequest::fields(o,{"id","modality","startMs","endMs","literal"}));
        }
        return QJsonObject{{"reply","选择实际观察"},{"commands",QJsonArray{}},{"readOnlyDisposition","answer"},{"readEvidenceSelections",select}};
    };
    for(const auto mode:QStringList{"cancel","source-drift"}){
        const auto currentHash=ScopeEvidence::snapshotHash(db.get("documents",pid));
        const QString owner=mode=="cancel"?"视频名为“A11”的开头1秒画面是什么颜色？":
            "视频名为“A11”的后1秒画面是什么颜色？";
        QPointer<QTcpSocket> held;Capture observation;int calls=0;
        ep.received=[&](const Capture&c,QTcpSocket*s){safe(c,owner);++calls;observation=c;held=s;};
        require(studio.send(owner),studio.error());
        waitFor([&]{return !ep.error.isEmpty()||held||terminal(jobFor(db,pid,owner));},"actual pending scoped observation");
        require(held&&ep.error.isEmpty()&&calls==1,"actual observation pending");
        saveRaw(mode+".json",observation);
        QByteArray original;QDateTime mtime;
        if(mode=="cancel")studio.cancelJob(jobFor(db,pid,owner).value("id").toString());
        else{
            QFile file(b);require(file.open(QIODevice::ReadWrite),"private source drift control");
            original=file.readAll();mtime=QFileInfo(b).lastModified();auto modified=original;require(modified.size()>100,"synthetic MP4 bytes");
            modified[modified.size()-5]=char(uchar(modified.at(modified.size()-5))^1);
            require(file.seek(0)&&file.write(modified)==modified.size()&&file.flush()&&file.setFileTime(mtime,QFileDevice::FileModificationTime),
                "same-size restored-mtime synthetic source replacement");
            file.close();require(sha(b)!=hashes.value(b),"actual byte drift");
        }
        if(held)Loopback::answer(held,selectionReply(observation));
        waitFor([&]{return terminal(jobFor(db,pid,owner));},"actual late result discarded");
        const auto stopped=jobFor(db,pid,owner);
        require(stopped.value("status")!="completed"&&!stopped.value("readEvidenceHostAnswer").toBool()&&calls==1&&
            ScopeEvidence::snapshotHash(db.get("documents",pid))==currentHash,"late result cannot publish or modify current project");
        if(!original.isEmpty()){
            QFile file(b);require(file.open(QIODevice::WriteOnly|QIODevice::Truncate)&&file.write(original)==original.size()&&file.flush()&&
                file.setFileTime(mtime,QFileDevice::FileModificationTime),"restore independent synthetic bytes");
            file.close();
        }
        sourceIntact();require(ScopeEvidence::snapshotHash(db.get("documents",peer))==peerHash,"peer intact");
        std::cerr<<"TURN_ACTUAL "<<mode.toStdString()<<" no late publication\n";
    }
}
}
int main(int argc,char**argv){
    QGuiApplication app(argc,argv);app.setQuitOnLastWindowClosed(false);
    for(auto k:{"ANTCUT_TYPED_INTENT_ENABLE","ANTCUT_STRUCTURED_INTENT_ENABLE","ANTCUT_CREATIVE_DRAFT_ENABLE",
        "ANTCUT_OWNER_ROUTE_ENABLE","ANTCUT_CLAUSE_AUTHORITY_ENABLE","ANTCUT_READ_EVIDENCE_SELECTION_ENABLE","ANTCUT_OBSERVATION_NECESSITY_ENABLE"})
        qputenv(k,"0");
    try{runTurns(app.arguments().contains("--speech"),app.arguments().contains("--commandless"),
        app.arguments().contains("--ambiguity-local"),app.arguments().contains("--bound-commandless"),app.arguments().contains("--selected-style"),app.arguments().contains("--selected-style-safe"));return 0;}catch(const std::exception&e){std::cerr<<"turn execution actual: "<<e.what()<<"\n";return 1;}
}
