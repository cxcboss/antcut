// Independent source-only native integration fixture. The underlying
// synthetic media/endpoint/decode helpers are existing qualified W25 native
// oracles, but the direct owner route, actual names, negative owner prompts
// and actual job/receipt checks here are new. Run only with the unique Mac
// media slot; no real network, user files, or remote credentials.
#define ANTCUT_WHOLE_MULTIROLE_FIXTURE_LIBRARY
#include "whole_multirole_host_actual.cpp"
#undef ANTCUT_WHOLE_MULTIROLE_FIXTURE_LIBRARY
#include "mixedownerintent.h"

namespace {
QString directOwner(const QString&audio,const QString&srt,bool consent=true){
    QString owner=QStringLiteral("使用全部已识别视频；将外部音频“%1”放入旁白轨；音频使用全长；音频从零秒开始；音频音量为50%；字幕素材“%2”与该音频配套；字幕从0秒开始；字幕保留原文和原时码；生成一份可编辑草稿；保留原声；不要自动导出").arg(audio,srt);
    if(consent)owner+=QStringLiteral("；授权将所选画面摘要、语音估计和字幕原文发送给当前模型");
    return owner;
}
QString directJob(Studio&studio,Store&db,const QString&pid,const QString&text,bool expectGrant){
    const auto existing=jobIds(db);
    require(studio.send(text),studio.error());
    QString id;
    wait([&]{for(auto v:db.list("jobs")){
        const auto j=v.toObject();
        const auto jid=j.value("id").toString();
        if(!existing.contains(jid)&&j.value("scope")==pid&&j.value("prompt")==text){id=jid;return true;}
    }return false;},"actual direct owner job");
    if(expectGrant)wait([&]{return db.get("jobs",id).contains("sourceUnderstandingMultiRoleGrant")||terminal(db.get("jobs",id));},"actual direct one-use owner grant");
    return id;
}
}

int main(int argc,char**argv){
    QGuiApplication app(argc,argv);app.setQuitOnLastWindowClosed(false);
    for(auto key:{"ANTCUT_SOURCE_UNDERSTANDING_ENABLE","ANTCUT_SOURCE_UNDERSTANDING_LOCAL_KINDS_ENABLE",
                 "ANTCUT_SOURCE_UNDERSTANDING_MULTIROLE_ENABLE","ANTCUT_SOURCE_UNDERSTANDING_MULTIROLE_DIRECT_ENABLE",
                 "ANTCUT_SOURCE_UNDERSTANDING_PLAN_ENABLE","ANTCUT_SOURCE_AUDIO_CACHE_ENABLE"})qputenv(key,"1");
    try{
        const bool audio48=wav48Mode(app);
        QTemporaryDir tmp;require(tmp.isValid(),"isolated direct mixed fixture");
        const auto portableCapture=NativeAcceptanceCapture::folder(audio48?"direct-mixed-native48-owned-synthetic":"direct-mixed-native16-owned-synthetic");
        if(!qEnvironmentVariable("ANTCUT_SOURCE_UNDERSTANDING_CAPTURE").isEmpty()){
            tmp.setAutoRemove(false);std::cerr<<"OWNED_DIRECT_MIXED_FIXTURE_ROOT "<<tmp.path().toStdString()<<"\n";
        }
        const auto root=tmp.filePath("library"),base=QFileInfo(tmp.path()).canonicalFilePath();
        const auto origin=base+"/take-origin.wav",external=base+"/field-voice.wav",srt=base+"/field-titles.srt",
            omitted=base+"/field-unused.srt";
        putBytes(origin,toneWav(6000,640,8000,{{200,1800}}));
        putBytes(external,toneWav(4000,1000,12000,{{300,1600},{2250,3600}},audio48?48000:16000));
        putBytes(srt,"1\n00:00:00,600 --> 00:00:01,300\nFIRST TITLE\n\n2\n00:00:02,600 --> 00:00:03,400\nSECOND TITLE\n");
        putBytes(omitted,"1\n00:00:00,100 --> 00:00:01,000\nOMITTED-LITERAL-CANARY\n");
        const auto blue=makeVideo(tmp,"DIRECT-blue","blue",origin),red=makeVideo(tmp,"DIRECT-red","red"),
            peer=makeVideo(tmp,"DIRECT-PEER","yellow");
        QHash<QString,QString> hashes;
        for(const auto&file:{blue,red,peer,origin,external,srt,omitted}){
            const auto h=sha(file);require(C::fingerprint(h),"source hash unavailable");hashes[file]=h;
        }
        Endpoint ep;ep.captureImages=true;QString pid,peerPid,mixedJob;
        QJsonObject initial,after,peerBefore,receipt;
        const auto prompt=directOwner(QFileInfo(external).fileName(),QFileInfo(srt).fileName());
        require(MixedOwnerIntent::parse(prompt).state==MixedOwnerIntent::State::Ready,"test owner complete syntax");
        {
            MediaEngine media;Studio studio(root,&media);Store db(root);
            for(const auto&entry:{qMakePair(QString("direct-vision-fixture"),QString("image-model")),qMakePair(QString("direct-plan-fixture"),QString("edit-model"))})
                require(studio.saveConnection({{"id",entry.first},{"name",entry.first},{"kind","api"},{"model",entry.second},
                    {"vision",entry.second=="image-model"},{"visionModel",entry.second},{"visionAuto",false},{"endpoint",ep.url().section('?',0,0)}}),studio.error());
            studio.newProject("DIRECT-PEER-PROJECT");peerPid=studio.projectId();studio.importBinUrls({QUrl::fromLocalFile(peer)});
            wait([&]{return db.get("documents",peerPid).value("assets").toArray().size()==1&&!studio.busy();},"peer native import");
            peerBefore=db.get("documents",peerPid);
            studio.newProject("DIRECT-MIXED-PROJECT");pid=studio.projectId();studio.setActiveConnectionId("direct-vision-fixture");
            studio.importBinUrls({QUrl::fromLocalFile(blue),QUrl::fromLocalFile(red),QUrl::fromLocalFile(external),QUrl::fromLocalFile(srt),QUrl::fromLocalFile(omitted)});
            wait([&]{return db.get("documents",pid).value("assets").toArray().size()==5&&!studio.busy();},"direct fixture actual native import");
            initial=db.get("documents",pid);
            QHash<QString,QString> ids;QStringList markers{pid,peerPid,"DIRECT-PEER-PROJECT","DIRECT-MIXED-PROJECT",prompt};
            for(const auto&file:hashes.keys())markers<<file<<hashes.value(file)<<QFileInfo(file).fileName();
            for(auto v:initial.value("assets").toArray()){auto row=v.toObject();ids[row.value("path").toString()]=row.value("id").toString();markers<<row.value("id").toString();}
            for(auto v:peerBefore.value("assets").toArray())markers<<v.toObject().value("id").toString();
            auto before=jobIds(db);studio.prepareSourceRecognition("start");
            wait([&]{return studio.sourceRecognitionConsent().value("state")=="ready";},"recognition consent");
            studio.confirmSourceRecognition(studio.sourceRecognitionConsent().value("token").toString());
            const auto qjob=created(db,before,pid,true),queue=db.get("jobs",qjob).value("sourceUnderstandingQueue").toString();
            wait([&]{
                if(ep.pending){
                    require(ep.models.last()=="image-model"&&!ep.lastImages.isEmpty()&&!ep.lastRaw.contains("OMITTED-LITERAL-CANARY"),"scope visual post differs");
                    const auto im=ep.lastImages.first();const auto c=im.pixelColor(im.width()/2,im.height()/2);
                    if(c.blue()>c.red()+65)answerVisual(ep,"blue",hashes.value(blue),blue);
                    else answerVisual(ep,"red",hashes.value(red),red);
                }
                return terminal(db.get("jobs",qjob));
            },"direct fixture real recognition");
            require(db.get("jobs",qjob).value("status")=="completed"&&db.get("documents",pid)==initial&&ep.models.size()==2,"recognition did not finish exactly");
            studio.setActiveConnectionId("direct-plan-fixture");
            if(audio48)requireActual48(db,pid,queue,ids.value(external));
            markers<<qjob<<queue;
            for(const auto&id:ids){
                const auto row=C::item(C::state(db,queue),id);
                markers<<row.value("localReceiptId").toString()<<row.value("localCatalogKey").toString()<<row.value("catalogKey").toString();
                for(const auto&v:row.value("chunks").toArray())markers<<v.toObject().value("receiptId").toString();
            }
            // Each owner problem is decided before a provider request or edit.
            auto wrongName=directOwner("nonexistent-voice.wav",QFileInfo(srt).fileName());
            auto conflict=prompt+QStringLiteral("；不要生成草稿");
            auto deferred=prompt+QStringLiteral("；等我确认后再执行");
            auto otherClock=prompt;otherClock.replace("音频从零秒开始","音频从2秒开始");
            for(const auto&invalid:QStringList{directOwner(QFileInfo(external).fileName(),QFileInfo(srt).fileName(),false),
                wrongName,conflict,deferred,otherClock,prompt+QStringLiteral("；同时导出")}){
                const int count=ep.models.size();const auto j=directJob(studio,db,pid,invalid,false);
                require(db.get("jobs",j).value("status")=="awaiting_input"&&db.get("jobs",j).value("needsInputQuestion").isString()&&
                    !db.get("jobs",j).contains("sourceUnderstandingMultiRoleGrant"),"invalid direct owner was not honest local question");
                quiet(ep,count);noWrite(db,pid,j,initial);
            }
            // An independently correct direct owner request must send exactly
            // one projection to its actual current planner; cancellation
            // must not permit that raw candidate to mutate the draft.
            {
                const int count=ep.models.size();const auto j=directJob(studio,db,pid,prompt,true);
                wait([&]{return ep.pending||terminal(db.get("jobs",j));},"actual direct planner before cancellation");
                auto privateIds=markers;privateIds<<j<<db.get("jobs",j).value("messageId").toString();
                auto candidate=makeCandidate(actualProjection(ep,privateIds));
                studio.cancelJob(j);respond(ep,candidate);
                wait([&]{return terminal(db.get("jobs",j));},"actual direct cancel");
                noWrite(db,pid,j,initial);quiet(ep,count+1);
            }
            const int count=ep.models.size();mixedJob=directJob(studio,db,pid,prompt,true);
            wait([&]{return ep.pending||terminal(db.get("jobs",mixedJob));},"actual direct planner");
            const auto jobBefore=db.get("jobs",mixedJob);const auto ownerId=jobBefore.value("messageId").toString();
            const auto owner=db.get("chat/"+pid,ownerId);
            require(!ownerId.isEmpty()&&owner.value("text")==prompt&&jobBefore.value("prompt")==prompt&&
                owner.value("directMixedOwnerProof")==jobBefore.value("directMixedOwnerProof")&&
                owner.value("directMixedOwnerProof").toObject().value("ownerHash")==ScopeEvidence::promptHash(prompt),"actual user turn lost or rebound");
            auto privateIds=markers;privateIds<<mixedJob<<ownerId;
            respond(ep,makeCandidate(actualProjection(ep,privateIds)));
            wait([&]{return terminal(db.get("jobs",mixedJob));},"actual direct owner native publication");
            const auto job=db.get("jobs",mixedJob);receipt=db.get(N::receiptSpace,mixedJob);after=db.get("documents",pid);
            require(job.value("status")=="completed"&&job.value("outcomeVerified")==true&&db.hasSingleActiveAIRoundEdit(pid,mixedJob)&&db.applied(N::appliedKey(mixedJob))&&
                after.value("revision").toInteger()==initial.value("revision").toInteger()+1&&after.value("assets")==initial.value("assets")&&
                receipt.value("beforeHash")==ScopeEvidence::snapshotHash(initial)&&receipt.value("afterHash")==ScopeEvidence::snapshotHash(after)&&
                receipt.value("authoredAssociations").toObject().size()==2,"direct mixed native receipt not proven");
            const auto rows=after.value("clips").toArray();require(rows.size()==5,"actual role rows missing");
            require(rows.at(0).toObject().value("assetId")==ids.value(blue)&&rows.at(1).toObject().value("assetId")==ids.value(red)&&
                rows.at(2).toObject().value("assetId")==ids.value(external)&&rows.at(2).toObject().value("track")=="voice"&&
                rows.at(2).toObject().value("volume")==.5&&rows.at(3).toObject().value("text")=="FIRST TITLE"&&
                rows.at(4).toObject().value("text")=="SECOND TITLE","direct native identities/roles");
            require(studio.exportTasks().isEmpty(),"direct draft auto-exported");quiet(ep,count+1);
            // Existing nonempty draft cannot acquire a second whole role
            // composition. It must not be touched or contact the planner.
            const auto j=directJob(studio,db,pid,prompt,false);
            require(db.get("jobs",j).value("status")=="awaiting_input","nonempty draft accepted direct composition");
            noWrite(db,pid,j,after);quiet(ep,count+1);
            const auto out=tmp.filePath("direct-mixed-export.mp4");studio.exportTo(QUrl::fromLocalFile(out));
            wait([&]{return QFileInfo(out).size()>0&&!media.exporting();},"actual separately requested direct output");
            renderOracle(out,blue,external);
            NativeAcceptanceCapture::files(portableCapture,{{blue,"blue-original.mp4"},{red,"red-original.mp4"},{peer,"peer-original.mp4"},{origin,"video-original.wav"},{external,"external-original.wav"},{srt,"authored-original.srt"},{out,"draft-export.mp4"}});
            NativeAcceptanceCapture::json(portableCapture,"native-round.json",{{"before",initial},{"after",after},{"job",job},{"receipt",receipt},{"audioProducer",audio48?requireActual48(db,pid,queue,ids.value(external)):QJsonObject{}}});
            require(db.get("documents",peerPid)==peerBefore,"peer draft mutated");
            for(const auto&file:hashes.keys())require(sha(file)==hashes.value(file),"source mutated");
            studio.undoRound();require(ScopeEvidence::semanticHash(db.get("documents",pid))==ScopeEvidence::semanticHash(initial),"direct undo did not restore empty");
            studio.redo();require(ScopeEvidence::semanticHash(db.get("documents",pid))==ScopeEvidence::semanticHash(after),"direct redo not exact");
            quiet(ep,count+1);
        }
        {
            const int count=ep.models.size();MediaEngine media;Studio studio(root,&media);Store db(root);
            studio.openProject(pid);studio.resumeAfterOpen();quiet(ep,count);
            require(db.get("jobs",mixedJob).value("status")=="completed"&&db.get(N::receiptSpace,mixedJob)==receipt&&
                db.hasSingleActiveAIRoundEdit(pid,mixedJob)&&ScopeEvidence::semanticHash(db.get("documents",pid))==ScopeEvidence::semanticHash(after),
                "cold direct draft/receipt repeated or drifted");
            require(db.get("documents",peerPid)==peerBefore,"cold peer drift");
            NativeAcceptanceCapture::json(portableCapture,"cold.json",{{"document",db.get("documents",pid)},{"job",db.get("jobs",mixedJob)}});
            for(const auto&file:hashes.keys())require(sha(file)==hashes.value(file),"cold source drift");
        }
        std::cerr<<"DIRECT_MIXED_ACTUAL owner=1 local_negative=6 cancel=1 project_nonempty=1 opaque_one_post=1 native_receipt=1 render_pixels_pcm=1 undo_redo_cold=1\n";
        return 0;
    }catch(const std::exception&e){std::cerr<<e.what()<<"\n";return 1;}
}
