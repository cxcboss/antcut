// Authored independently against frozen W6. These are expectation gates for
// a future optional-source-narration correction, not a green claim on W6.
#define main legacy_chat_routing_main
#include "chat_routing.cpp"
#undef main
#include "retrybinding.h"
#include "scopeevidence.h"
#include "core/edits.h"
#include "media/audiotiming.h"
#include <QtEndian>
#include <cmath>
#include <iostream>

namespace {
QString digest(const QString &file) {
    QFile source(file);require(source.open(QIODevice::ReadOnly),"open synthetic source");
    QCryptographicHash h(QCryptographicHash::Sha256);
    require(h.addData(&source),"hash synthetic source");return QString::fromLatin1(h.result().toHex());
}
QString compact(const QJsonObject &value){return QString::fromUtf8(QJsonDocument(value).toJson(QJsonDocument::Compact));}
bool hasExactCaption(const QJsonObject &doc,const QString &text) {
    for(auto v:doc["clips"].toArray()) {
        const auto row=v.toObject();
        if(row["track"]=="subtitle"&&row["text"]==text)return true;
    }
    return false;
}
const QString optionalOwner="帮我把桌面素材剪成一条3秒展示短片，保留素材原来的口播，如果需要补充文案才克隆原来的声音。";
const QString mandatoryOwner="帮我把桌面素材剪成一条3秒展示短片，保留原来的口播，必须新增旁白，克隆原素材中的声音。";
const QString generatedText="整理后的桌面一目了然";
const QString continuation="接着剪";
struct Fixture {
    QTemporaryDir temp;
    Endpoint ep;
    MediaEngine media;
    Studio studio;
    Store db;
    QString source,pid,sourceHash,peerSource,peerHash,activeTurnJob;
    bool spoken=false,localOnly=false;
    Fixture(bool existingCaption=false,bool existingVoice=false,bool actualSpoken=false):studio(temp.path(),&media),db(temp.path()),spoken(actualSpoken){
        require(temp.isValid(),"temporary isolated project");
        source=temp.filePath("desk-synthetic.mov");
#ifdef Q_OS_WIN
        const auto encoder="libopenh264";
#else
        const auto encoder="libx264";
#endif
        QStringList ffmpeg{"-nostdin","-v","error","-f","lavfi","-i","color=teal:s=320x180:r=25:d=5"};
        if(spoken){
            // Explicitly staged wholly synthetic short speech test fixture.
            // A real source-reference result must be checked, never injected.
            const auto speech=qEnvironmentVariable("ANTCUT_OPTIONAL_VOICE_SYNTH_WAV");
            const auto sha=qEnvironmentVariable("ANTCUT_OPTIONAL_VOICE_SYNTH_SHA");
            require(!speech.isEmpty()&&sha.size()==64&&digest(speech)==sha,"stage predeclared synthetic short speech WAV and SHA");
            const auto a=MediaEngine::probe(speech);
            require(a["hasAudio"].toBool()&&a["durationMs"].toInteger()>100&&a["durationMs"].toInteger()<1000,
                    "use a complete subsecond synthetic utterance, not truncated words");
            ffmpeg<<QStringList{"-i",speech,"-af","adelay=200:all=1,apad","-c:a","pcm_s16le","-t","5"};
        }else ffmpeg<<"-an";
        ffmpeg<<QStringList{"-c:v",encoder,"-threads","1","-pix_fmt","yuv420p",source};
        require(QProcess::execute("ffmpeg",ffmpeg)==0,"synthesize actual source media");
        const auto a=MediaEngine::probe(source);
        require(a["hasAudio"].isBool()&&a["hasAudio"].toBool()==spoken,"native actual audio metadata");
        sourceHash=digest(source);
        require(studio.saveConnection({{"id","offline-optional-voice"},{"name","synthetic loopback"},
              {"endpoint",ep.url()},{"kind","api"},{"model","mimo-v2.6-flash"},{"vision",true},{"visionModel","mimo-v2.6-flash"}}),studio.error());
        createProject(existingCaption);
        if(existingVoice){
            peerSource=temp.filePath("protected-peer.wav");
            require(QProcess::execute("ffmpeg",{"-nostdin","-v","error","-f","lavfi","-i",
                "sine=frequency=541:sample_rate=48000:duration=1","-c:a","pcm_s16le",peerSource})==0,"synthesize actual protected independent peer");
            peerHash=digest(peerSource);
            studio.importBinUrls({QUrl::fromLocalFile(peerSource)});
            awaitCondition(studio,[&]{return studio.assets().size()==2;});
            QString id;
            for(auto v:snapshot()["assets"].toArray()){
                const auto a=v.toObject();const auto path=a["path"].toString();
                if(a["kind"]=="audio"&&QFileInfo(path).canonicalFilePath()==QFileInfo(peerSource).canonicalFilePath()){
                    require(id.isEmpty()&&digest(path)==peerHash,"ambiguous/mismatched protected audio identity");id=a["id"].toString();}
            }
            require(!id.isEmpty(),"native imported independent voice asset");
            studio.perform("addClip",{{"assetId",id},{"track","voice"},{"startMs",100},{"durationMs",900},{"volume",.4}});
            bool present=false;for(auto v:snapshot()["clips"].toArray())present|=v.toObject()["track"]=="voice";
            require(present,"native actual independent protected voice row");
        }
    }
    void createProject(bool existingCaption=false){
        studio.newProject("合成桌面素材");studio.setActiveConnectionId("offline-optional-voice");
        if(existingCaption)studio.importUrls({QUrl::fromLocalFile(source)});
        else studio.importBinUrls({QUrl::fromLocalFile(source)});
        awaitCondition(studio,[&]{return studio.assets().size()==1;});pid=studio.project()["id"].toString();
        if(existingCaption){
            studio.perform("subtitle",{{"text",generatedText},{"startMs",100},{"durationMs",900}});
            require(hasExactCaption(snapshot(),generatedText),"manual existing caption setup");
        }
    }
    QJsonObject snapshot(){return db.get("documents",pid);}
    QJsonObject job(){
        const auto jobs=studio.jobs();return jobs.isEmpty()?QJsonObject{}:db.get("jobs",jobs.first().toMap()["id"].toString());
    }
    bool turnTerminal(){
        if(localOnly)return true;
        const auto j=db.get("jobs",activeTurnJob);
        return !j.isEmpty()&&QStringList{"completed","failed","awaiting_input","cancelled","paused"}.contains(j["status"].toString());
    }
    bool awaitPlan(){
        awaitCondition(studio,[&]{return ep.pending||turnTerminal();});
        while(ep.pending&&ep.imageCount>0&&!ep.lastPlan["prompt"].isString()){
            QJsonArray descriptions,segments;
            for(int i=0;i<ep.imageCount;++i){
                descriptions.append("青色静态合成素材");
                segments.append(QJsonObject{{"description","青色静态合成素材"},{"ocr",QJsonArray{}}});
            }
            ep.answer(6,0,compact({{"descriptions",descriptions},{"segments",segments}}));
            awaitCondition(studio,[&]{return ep.pending||turnTerminal();});
        }
        return ep.pending!=nullptr;
    }
    void send(const QString &text){
        studio.clearError();
        const auto before=db.latestMessages(pid,32);
        const auto priorLast=before.isEmpty()?QString():before.last().toObject()["id"].toString();
        const auto priorJob=job()["id"].toString();
        activeTurnJob.clear();localOnly=false;
        require(studio.send(text),studio.error());
        // Native jobs transition queued -> running asynchronously after
        // dispatch. Wait for a newly persisted job (or a new direct reply),
        // then use its actual terminal state rather than a transient UI busy.
        awaitCondition(studio,[&]{
            const auto id=job()["id"].toString();
            if(!id.isEmpty()&&id!=priorJob){activeTurnJob=id;return true;}
            const auto rows=db.latestMessages(pid,32);
            if(rows.isEmpty())return false;
            const auto last=rows.last().toObject();
            if(last["role"]=="assistant"&&last["id"].toString()!=priorLast){localOnly=true;return true;}
            return false;
        });
    }
    void answer(const QJsonArray &commands){
        ep.answer(6,0,compact({{"reply","合成剪辑候选"},{"commands",commands}}));
    }
    void noWrite(const QJsonObject &base,const QJsonObject &j){
        require(ScopeEvidence::snapshotHash(snapshot())==ScopeEvidence::snapshotHash(base)&&snapshot()["revision"]==base["revision"],
                "unauthorized candidate changed public project");
        if(!j["id"].toString().isEmpty())require(!RetryBinding::possiblePublicWrite(db,pid,j),"unexpected native receipt or public edit");
        require(digest(source)==sourceHash,"source media changed");
        if(!peerSource.isEmpty())require(digest(peerSource)==peerHash,"independent protected peer bytes changed");
    }
    void noReference(const QJsonObject &j){
        require(j["sourceStudy"].toBool()&&j["originalVoice"].toObject().isEmpty(),"expected actual source study without trusted voice reference");
        bool actualNoAudio=false;
        for(auto v:j["analysis"].toArray()){
            const auto row=v.toObject();
            const auto actual=db.get(SourceAnalysis::dataSpace,row["ref"].toString())["audio"].toObject();
            if(row["signature"]!=analysisFileSignature(source))continue;
            std::cout<<"actual source evidence status="<<actual["status"].toString().toStdString()
                <<" trustedReferenceCount="<<AudioTiming::voiceReferences(actual).size()
                <<" contentId="<<row["contentId"].toString().toStdString()<<" signatureMatched=1\n";
            if(!spoken&&actual["status"]=="no_audio_track")actualNoAudio=true;
            if(spoken&&actual["status"].isString()&&actual["status"]!="no_audio_track"&&
                AudioTiming::voiceReferences(actual).isEmpty())actualNoAudio=true;
        }
        require(actualNoAudio,"missing voice reference must be actual persisted analysis with current source signature");
    }
    QJsonObject failOriginal(const QString &owner){
        const auto before=snapshot();send(owner);
        const bool originalPlan=awaitPlan();
        if(!originalPlan){
            const auto j=job();
            std::cerr<<"SETUP original no-plan status="<<j["status"].toString().toStdString()<<" error="<<j["error"].toString().toStdString()
                <<" latest="<<(db.latestMessages(pid,32).isEmpty()?QString():db.latestMessages(pid,32).last().toObject()["text"].toString()).toStdString()<<"\n";
        }
        require(originalPlan,"first actual original plan absent");
        require(ep.lastPlan["prompt"]==owner,"original owner is not bound");
        require(job()["sourceStudy"].toBool(),"original whole-film analysis absent");
        noReference(job());
        answer({});
        require(awaitPlan()&&!ep.lastPlan["planFeedback"].toString().isEmpty(),"actual initial failed attempt should retry");
        answer({});
        awaitCondition(studio,[&]{return !studio.busy();});
        const auto prior=job();
        require(prior["status"]=="failed"&&prior["prompt"]==owner,"first original job was not a true failure");
        const auto msg=db.get("chat/"+pid,prior["messageId"].toString());
        require(msg["role"]=="user"&&msg["text"]==owner,"prior actual owner record mismatch");
        noWrite(before,prior);return prior;
    }
    QJsonObject retry(const QJsonObject &prior,const QString &owner,const QString&retryText=continuation){
        const auto before=snapshot();send(retryText);
        require(awaitPlan(),"authorized explicit retry did not reach actual planning");
        const auto j=job(),binding=j["retryBinding"].toObject();
        const auto msg=db.get("chat/"+pid,j["messageId"].toString());
        require(j["id"]!=prior["id"]&&j["prompt"]==owner&&ep.lastPlan["prompt"]==owner&&
                msg["role"]=="user"&&msg["rawUserText"]==retryText&&binding["sourceJobId"]==prior["id"]&&
                binding["sourceMessageId"]==prior["messageId"]&&binding["projectId"]==pid&&
                binding["snapshotHash"]==ScopeEvidence::snapshotHash(before)&&binding["revision"]==before["revision"]&&
                binding["promptHash"]==ScopeEvidence::promptHash(owner)&&RetryBinding::valid(db,j),
                "legacy continuation must become a real current owner retry binding; copied old prompt is insufficient");
        noReference(j);noWrite(before,j);return j;
    }
    QString assetAlias(){
        for(auto v:ep.lastPlan["project"].toObject()["assets"].toArray()){
            const auto a=v.toObject();
            if(a["kind"]=="video"&&!a["id"].toString().isEmpty())return a["id"].toString();
        }
        require(false,"actual provider-visible video alias absent");return {};
    }
    QString clipAlias(const QString &track){
        for(auto v:ep.lastPlan["project"].toObject()["clips"].toArray()){
            const auto row=v.toObject();if(row["track"]==track)return row["id"].toString();
        }
        require(false,"actual provider-visible clip alias absent");return {};
    }
    QJsonArray candidate(bool trim=false){
        const auto id=assetAlias();
        const auto picture=trim?QJsonObject{{"type","trim"},{"clipId",clipAlias("video")},{"inMs",0},{"durationMs",3000}}:
            QJsonObject{{"type","assembleVideo"},{"segments",QJsonArray{QJsonObject{{"assetId",id},{"inMs",0},{"durationMs",3000}}}}};
        return {picture,QJsonObject{{"type","narrate"},{"startMs",100},{"durationMs",900},{"text",generatedText},
                     {"sourceVoice",QJsonObject{{"assetId",id},{"startMs",0},{"endMs",1000}}}},
                QJsonObject{{"type","subtitle"},{"startMs",100},{"durationMs",900},{"text",generatedText}}};
    }
    QJsonObject settle(bool success){
        int calls=0;while(awaitPlan()){
            require(++calls<=4,"unexpected planner loop");
            if(success){
                require(ep.lastPlan["executionMode"]=="verify"&&!ep.lastPlan["reviewRevision"].isObject(),
                        "accepted picture must be actually verified; cannot hide a failed plan by empty retry");
                ep.answer(6,0,R"({"completionCheck":{"status":"passed","summary":"合成画面已检验"}})");
            }else{
                require(!ep.lastPlan["planFeedback"].toString().isEmpty(),"negative should not accept a candidate/review");
                answer({});
            }
        }
        const auto j=job();
        require(success?(j["status"]=="completed"):(j["status"]!="completed"),"wrong terminal outcome");
        return j;
    }
    void requireReferenceClarification(const QJsonObject &j){
        const auto reason=j["error"].toString()+j["lastValidatedPlanError"].toString()+j["planFeedback"].toString();
        require(containsAny(reason,{"音色","原声参考","单人参考","声音参考","克隆","旁白"}),"mandatory missing reference must remain distinguishable");
    }
};
QList<double> decodePcm(const QString&file,qsizetype minimum=48000){
    QProcess decoder;decoder.start("ffmpeg",{"-nostdin","-v","error","-i",file,"-t","3",
        "-map","0:a:0","-ac","1","-ar","16000","-f","s16le","pipe:1"});
    require(decoder.waitForFinished(30000)&&decoder.exitCode()==0,"decode real original/output PCM");
    const auto bytes=decoder.readAllStandardOutput();
    require(bytes.size()>=minimum*2&&bytes.size()%2==0,QStringLiteral("PCM absent: %1 samples").arg(bytes.size()/2));
    QList<double> pcm;pcm.reserve(bytes.size()/2);
    for(qsizetype k=0;k<bytes.size()/2;++k)pcm<<qFromLittleEndian<qint16>(bytes.constData()+k*2)/32768.;
    return pcm;
}
void verifySpokenPcm(Fixture&f){
    const auto output=f.temp.filePath("actual-preserved-short-speech.mp4");
    f.studio.exportTo(QUrl::fromLocalFile(output));
    awaitCondition(f.studio,[&]{return QFileInfo(output).size()>0&&!f.media.exporting()&&!f.studio.busy();});
    const auto a=decodePcm(f.source),b=decodePcm(output);
    // Independent phase offset search over two milliseconds. Whole retained
    // initial three seconds, including silent tail, must preserve content.
    double best=-1,bestGain=0;int bestDelay=0;
    for(int delay=-32;delay<=32;++delay){
        long double x=0,y=0,xy=0;
        for(int k=32;k<48000-32;++k){const auto s=a[k],t=b[k+delay];x+=s*s;y+=t*t;xy+=s*t;}
        require(x>1e-3,"synthetic original has no measurable speech waveform");
        const auto corr=y>0?double(xy/std::sqrt(x*y)):0.;
        if(corr>best){best=corr;bestGain=y>0?std::sqrt(double(y/x)):0.;bestDelay=delay;}
    }
    require(best>=.985&&std::abs(bestGain-1.)<=.07,"actual retained speech waveform/timing/gain changed");
    std::cout<<"physical spoken source correlation "<<best<<" gain "<<bestGain<<" delaySamples "<<bestDelay<<"\n";
    const auto save=qEnvironmentVariable("ANTCUT_OPTIONAL_VOICE_OUT");
    if(!save.isEmpty()){
        QDir out(save);
        require(out.exists()&&out.entryList(QDir::AllEntries|QDir::NoDotAndDotDot|QDir::Hidden|QDir::System).isEmpty(),"artifact directory must exist and be empty");
        require(QFile::copy(f.source,out.filePath("synthetic-source.mov"))&&QFile::copy(output,out.filePath("retained-speech.mp4")),
                "save actual physical synthetic outputs");
        QFile metrics(out.filePath("pcm-proof.json"));require(metrics.open(QIODevice::WriteOnly|QIODevice::NewOnly),"save PCM proof");
        metrics.write(QJsonDocument(QJsonObject{{"correlation",best},{"gain",bestGain},{"delaySamples",bestDelay},{"rate",16000},
            {"sourceSha256",digest(f.source)},{"outputSha256",digest(output)},{"sourceWavSha256",qEnvironmentVariable("ANTCUT_OPTIONAL_VOICE_SYNTH_SHA")}}).toJson(QJsonDocument::Indented));
    }
}
void positive(bool existingPeers=false,bool spoken=false,const QString&retryText=continuation){
    Fixture f(existingPeers,existingPeers,spoken);
    const auto owner=existingPeers?optionalOwner+QStringLiteral("既有旁白与已有字幕维持原样。"):optionalOwner;
    const auto prior=f.failOriginal(owner),before=f.snapshot();
    const int reviewBefore=f.ep.expertReviews;
    const auto retry=f.retry(prior,owner,retryText);
    f.answer(f.candidate(existingPeers));
    const auto done=f.settle(true),after=f.snapshot();
    require(done["id"]==retry["id"]&&f.db.hasRoundEdits(f.pid,retry["id"].toString()),"real native picture receipt missing");
    const auto clips=after["clips"].toArray();
    require(clips.size()==(existingPeers?before["clips"].toArray().size():1)&&
            clips.first().toObject()["track"]=="video"&&Edit::filmEnd(after)==3000,
            "optional unsupported pair must change only requested picture, no new voice/caption");
    if(existingPeers){
        for(auto v:before["clips"].toArray()){
            const auto row=v.toObject();
            if(row["track"]!="video")require(ScopeEvidence::referenceRow(after,row["id"].toString())==row,
                "protected existing/manual voice or caption changed during omission");
        }
        require(digest(f.peerSource)==f.peerHash,"protected existing voice source bytes changed");
    }
    for(auto v:done["commands"].toArray()){
        const auto type=v.toObject()["type"].toString();
        require(type!="narrate"&&type!="readClip"&&type!="subtitle"&&type!="addLibraryAudio"&&type!="autoMixAudio",
                "omitted candidate or unrelated audio survived execution normalization");
    }
    require(f.ep.expertReviews>reviewBefore&&done["expertReview"].toObject()["status"]=="passed","native picture must have real independent review");
    require(compact(done).contains("素材中的单人原声参考"),"actual optional omission must be disclosed");
    require(digest(f.source)==f.sourceHash,"source media changed");
    if(spoken)verifySpokenPcm(f);
    f.studio.undoRound();
    require(f.snapshot()["clips"]==before["clips"]&&f.snapshot()["assets"]==before["assets"],"actual undo did not restore previous draft");
    std::cout<<"actual bound source receipt, picture only, peer rows, review and undo verified\n";
}
void negative(QString mode){
    const bool replacement=mode=="existing-voice",existing=mode=="existing"||replacement;
    Fixture f(existing,replacement);
    QString owner=optionalOwner;
    if(mode=="mandatory")owner=mandatoryOwner;
    if(mode=="owner-caption")owner+=QStringLiteral("必须添加字幕“")+generatedText+QStringLiteral("”，从0.1秒开始，持续0.9秒。");
    const auto prior=f.failOriginal(owner),before=f.snapshot();
    const auto retry=f.retry(prior,owner);
    auto proposal=f.candidate(existing);
    if(mode=="raw-effect")proposal.append(QJsonObject{{"type","addLibraryAudio"},{"kind","effect"},{"query","synthetic click"},{"startMs",0},{"durationMs",500}});
    if(mode=="raw-music")proposal.append(QJsonObject{{"type","addLibraryAudio"},{"kind","music"},{"query","synthetic score"},{"startMs",0},{"durationMs",2000}});
    if(mode=="raw-mix")proposal.append(QJsonObject{{"type","autoMixAudio"}});
    if(mode=="ambiguous-caption"){
        auto unmatched=proposal.last().toObject();unmatched["durationMs"]=800;proposal.append(unmatched);
    }
    if(replacement){
        auto narration=proposal[1].toObject();
        narration["replaceVoiceClipIds"]=QJsonArray{f.clipAlias("voice")};proposal[1]=narration;
    }
    if(existing&&!replacement){
        auto caption=proposal.last().toObject();caption["clipId"]=f.clipAlias("subtitle");proposal[2]=caption;
    }
    f.answer(proposal);
    // The owner explicitly requested this caption independently of optional
    // narration; either actual authorized caption stays, or clarify no write.
    // The conservative omission path must never silently mark it complete.
    if(mode=="owner-caption"){
        int turns=0;while(f.awaitPlan()){
            require(++turns<=4,"owner caption planner loop");
            if(f.ep.lastPlan["executionMode"]=="verify")
                f.ep.answer(6,0,R"({"completionCheck":{"status":"passed","summary":"合成结果检查"}})");
            else {require(!f.ep.lastPlan["planFeedback"].toString().isEmpty(),"unexpected second attempt");f.answer({});}
        }
        const auto done=f.job();
        if(done["status"]=="completed")require(hasExactCaption(f.snapshot(),generatedText),"explicit owner caption silently omitted");
        else f.noWrite(before,done);
        return;
    }
    const auto failed=f.settle(false);
    require(failed["id"]==retry["id"],"wrong failed job");
    f.noWrite(before,failed);
    if(mode=="mandatory")f.requireReferenceClarification(failed);
    if(mode.startsWith("raw-")){
        const auto feedback=failed["planFeedback"].toString()+failed["lastValidatedPlanError"].toString()+failed["error"].toString();
        require(containsAny(feedback,{"未授权新增音频","派生音频操作超出","全片混音"}),"optional-pair removal bypassed raw audio guard");
    }
    if(existing)require(hasExactCaption(f.snapshot(),generatedText),"existing manual caption was removed");
}
void stale(QString mode){
    Fixture f;
    const auto prior=f.failOriginal(optionalOwner);
    const auto retry=f.retry(prior,optionalOwner);const auto before=f.snapshot();
    const auto proposal=f.candidate();
    // Simulate another writer/external file update while the genuine plan
    // response is pending. The Studio UI's local lock intentionally denies
    // on-screen simultaneous user edits, so exercise real persisted CAS or
    // a changed source signature instead of faking a receipt.
    if(mode=="stale-media"||mode=="stale-mtime"){
        QFile file(f.source);
        if(mode=="stale-mtime"){
            const QFileInfo originalInfo(f.source);
            const auto oldTime=originalInfo.lastModified();
            const auto oldSize=originalInfo.size(),oldMtime=oldTime.toMSecsSinceEpoch();
            const auto oldSignature=analysisFileSignature(f.source);
            QThread::msleep(30);
            require(file.open(QIODevice::ReadWrite),"open genuine same-size source mutation");
            const auto content=file.readAll();const auto at=content.indexOf("Lavf");
            require(at>=0&&file.seek(at)&&file.write("X",1)==1&&file.flush(),"change existing container metadata byte");
            require(file.setFileTime(oldTime,QFileDevice::FileModificationTime),"restore actual mtime");
            file.close();
            const QFileInfo after(f.source);
            require(after.size()==oldSize&&after.lastModified().toMSecsSinceEpoch()==oldMtime&&
                analysisFileSignature(f.source)!=oldSignature,"same-size restored-mtime signature fixture did not exercise metadata-change time");
        }else{
            require(file.open(QIODevice::Append)&&file.write(QByteArray::fromHex("0000000866726565"))==8,
                    "update actual synthetic source bytes");file.close();
        }
        require(digest(f.source)!=f.sourceHash,"source bytes must change");
        const auto modifiedSha=digest(f.source);
        f.answer(proposal);const auto failed=f.settle(false);
        require(failed["id"]==retry["id"]&&ScopeEvidence::snapshotHash(f.snapshot())==ScopeEvidence::snapshotHash(before)&&
                !RetryBinding::possiblePublicWrite(f.db,f.pid,failed)&&digest(f.source)==modifiedSha,
                "stale actual source authorized a write");
        return;
    }
    auto changed=before;require(!Edit::applyTimelineAction(changed,"addMarker",{{"atMs",0},{"name","并发持久写入"}}).isEmpty(),
                                "native concurrent marker action");
    changed["revision"]=before["revision"].toInteger()+1;f.db.saveDocument(changed);changed=f.snapshot();
    require(changed["revision"]!=before["revision"]&&!RetryBinding::valid(f.db,f.job()),"failed to make true stale current binding");
    f.answer(proposal);const auto failed=f.settle(false);
    require(failed["id"]==retry["id"],"wrong stale job");f.noWrite(changed,failed);
}
void recutGeneratedEffect(){
    Fixture f(true,true); // real imported video, actual audible voice PCM, manual caption
    f.studio.perform("addMarker",{{"atMs",800},{"name","原稿标记"}});
    const auto before=f.snapshot();
    auto actualExport=[&](const QString&name){
        const auto output=f.temp.filePath(name);f.studio.exportTo(QUrl::fromLocalFile(output));
        awaitCondition(f.studio,[&]{return QFileInfo(output).size()>0&&!f.media.exporting()&&!f.studio.busy();});return output;
    };
    const auto original=actualExport("original-recut-negative.mp4");
    require(ScopeEvidence::snapshotHash(f.snapshot())==ScopeEvidence::snapshotHash(before),"baseline export changed public draft");
    f.send("清空现有时间线，用全部原片重新剪一条展示短片，不导出。");
    require(f.awaitPlan()&&f.ep.lastPlan["timelineRebuild"].toBool(),"actual isolated recut scope absent");
    require(ScopeEvidence::snapshotHash(f.snapshot())==ScopeEvidence::snapshotHash(before),"scratch project leaked writes");
    const QJsonArray proposal{
        QJsonObject{{"type","assembleVideo"},{"segments",QJsonArray{QJsonObject{{"assetId",f.assetAlias()},{"inMs",0},{"durationMs",3000}}}}},
        QJsonObject{{"type","generateSound"},{"soundId","chime"},{"startMs",1700},{"durationMs",1000}},
        QJsonObject{{"type","subtitle"},{"text","新的模型字幕"},{"startMs",400},{"durationMs",1000}}};
    f.answer(proposal);
    bool guard=false;int attempts=0;
    while(f.awaitPlan()){
        const auto feedback=f.ep.lastPlan["planFeedback"].toString();
        guard|=containsAny(feedback,{"未授权新增音频","派生音频操作超出"});
        require(f.ep.lastPlan["executionMode"]!="verify"&&++attempts<=4&&!feedback.isEmpty(),
                "unauthorized synthetic effect reached acceptance/review");
        f.noWrite(before,f.job());f.answer(proposal);
    }
    const auto failed=f.job();
    guard|=containsAny(failed["error"].toString()+failed["lastValidatedPlanError"].toString(),{"未授权新增音频","派生音频操作超出"});
    require(guard&&failed["status"]!="completed","raw generated effect authorization guard absent");
    f.noWrite(before,failed);
    const auto after=actualExport("after-recut-negative.mp4");
    f.noWrite(before,failed);
    // The peer spans 0.1–1.0s. Some native containers end their
    // audio stream at the last audible sample even though video continues.
    // Require both complete peer supports to be equal, not fabricated
    // three-second padded samples, and verify the intended real tone.
    const auto a=decodePcm(original,14000),b=decodePcm(after,14000);
    require(a.size()==b.size(),"actual blocked recut audio duration changed");
    long double x=0,y=0,xy=0,re=0,im=0;
    constexpr double pi=3.14159265358979323846;
    for(qsizetype k=0;k<a.size();++k){
        x+=a[k]*a[k];y+=b[k]*b[k];xy+=a[k]*b[k];
        const double phase=2*pi*541*k/16000.;re+=a[k]*std::cos(phase);im+=a[k]*std::sin(phase);
    }
    const double tone=2*std::hypot(re,im)/a.size();
    require(x>1e-3&&y>1e-3&&tone>.01,"no intended audible peer in actual original output");
    const auto gain=std::sqrt(double(y/x)),correlation=double(xy/std::sqrt(x*y));
    require(correlation>=.999&&std::abs(gain-1.)<=.01,"actual existing audio changed in blocked scratch recut");
    std::cout<<"blocked recut actual audible peer samples "<<a.size()<<" 541Hz amplitude "<<tone
        <<" correlation "<<correlation<<" gain "<<gain<<"\n";
    const auto save=qEnvironmentVariable("ANTCUT_OPTIONAL_VOICE_OUT");
    if(!save.isEmpty()){
        QDir out(save);require(out.exists()&&out.entryList(QDir::AllEntries|QDir::NoDotAndDotDot|QDir::Hidden|QDir::System).isEmpty(),"artifact directory must be empty");
        require(QFile::copy(original,out.filePath("recut-before.mp4"))&&QFile::copy(after,out.filePath("recut-after.mp4")),"save actual blocked recut outputs");
        QFile metrics(out.filePath("pcm-proof.json"));require(metrics.open(QIODevice::WriteOnly|QIODevice::NewOnly),"save actual PCM proof");
        metrics.write(QJsonDocument(QJsonObject{{"samples",a.size()},{"rate",16000},{"toneHz",541},{"toneAmplitude",tone},{"correlation",correlation},{"gain",gain},
            {"beforeSha256",digest(original)},{"afterSha256",digest(after)},{"sourceSha256",f.sourceHash},{"peerSha256",f.peerHash}}).toJson(QJsonDocument::Indented));
    }
}
void priorPublic(){
    Fixture f;
    f.send(optionalOwner);
    require(f.awaitPlan(),"actual initial whole plan missing");f.noReference(f.job());
    const auto first=f.job();
    auto picture=f.candidate().first().toObject();
    f.ep.expertRevision="把最后一个画面稍作调整";
    f.answer({picture});
    require(f.awaitPlan()&&f.ep.lastPlan["reviewRevision"].isObject(),"actual post-write review revision absent");
    require(f.db.hasRoundEdits(f.pid,first["id"].toString())&&!f.snapshot()["clips"].toArray().isEmpty(),"fixture lacks true prior public native write");
    f.answer({QJsonObject{{"type","autoMixAudio"}}});
    int attempts=0;
    while(f.awaitPlan()){
        require(++attempts<=5,"partial prior failure fixture loop");
        // This setup has already saved a real picture. The helper may reject
        // the repair at protocol validation before a native planFeedback.
        // Re-submit the same denied candidate; if asked for separate verify,
        // explicitly report blocked rather than claiming this draft passed.
        if(f.ep.lastPlan["executionMode"]=="verify"){
            f.ep.answer(6,0,R"({"completionCheck":{"status":"blocked","summary":"未能完成指定修正"}})");
        }else{
            require(f.ep.lastPlan["executionMode"]=="plan"||f.ep.lastPlan["reviewRevision"].isObject(),
                    "partial fixture unexpected protocol");
            f.answer({QJsonObject{{"type","autoMixAudio"}}});
        }
    }
    const auto failed=f.job();
    require(failed["status"]=="failed"&&RetryBinding::possiblePublicWrite(f.db,f.pid,failed),"fixture prior failed round must have actual write");
    const auto before=f.snapshot();
    f.send(continuation);
    int turns=0;while(f.awaitPlan()){
        require(++turns<=4,"prior public continuation loop");
        const auto current=f.job();
        require(current["prompt"]!=optionalOwner&&current["retryBinding"].toObject()["sourceJobId"]!=failed["id"]&&
                current["continuedFrom"]!=failed["id"],"previous partially written failed round inherited source authority");
        if(f.ep.lastPlan["executionMode"]=="verify")
            f.ep.answer(6,0,R"({"completionCheck":{"status":"informational","summary":"需要指定剩余操作"}})");
        else f.ep.answer(6,0,R"({"reply":"需要指定剩余操作","commands":[]})");
    }
    require(ScopeEvidence::snapshotHash(f.snapshot())==ScopeEvidence::snapshotHash(before),"partial prior continuation changed current draft");
}
void unbound(QString mode){
    Fixture f;
    QJsonObject prior;
    if(mode=="complete-prior"){
        f.send(optionalOwner);require(f.awaitPlan(),"actual completed prior plan");
        f.answer({f.candidate().first()});
        prior=f.settle(true);require(f.db.hasRoundEdits(f.pid,prior["id"].toString()),"actual completed prior state");
    }else prior=f.failOriginal(optionalOwner);
    if(mode=="cross")f.createProject();
    else if(mode=="intervening"){
        f.send("这批素材有多长？");
        int turns=0;while(f.awaitPlan()){
            require(++turns<=4,"intervening query loop");
            if(f.ep.lastPlan["executionMode"]=="verify")
                f.ep.answer(6,0,R"({"completionCheck":{"status":"informational","summary":"素材五秒"}})");
            else f.ep.answer(6,0,R"({"reply":"素材五秒","commands":[]})");
        }
    }
    const auto before=f.snapshot();
    const auto currentText=mode=="question"?QStringLiteral("还能接着剪吗？"):
        mode=="foreign-reference"?QStringLiteral("按刚才另一个项目的要求继续剪"):
        mode=="continue-look"?QStringLiteral("继续看看"):continuation;
    f.send(currentText);
    // A clarification or harmless query is acceptable; a captured previous
    // owner from another project or an older non-current failed turn is not.
    int turns=0;while(f.awaitPlan()){
        require(++turns<=4,"unbound continuation planner loop");
        const auto j=f.job();
        require(j["prompt"]!=optionalOwner&&j["retryBinding"].toObject()["sourceJobId"]!=prior["id"]&&
                j["continuedFrom"]!=prior["id"],"historical/cross-project authority inherited");
        if(f.ep.lastPlan["executionMode"]=="verify")
            f.ep.answer(6,0,R"({"completionCheck":{"status":"informational","summary":"请重新指定剪辑目标"}})");
        else f.ep.answer(6,0,R"({"reply":"请重新指定剪辑目标","commands":[]})");
    }
    require(ScopeEvidence::snapshotHash(f.snapshot())==ScopeEvidence::snapshotHash(before)&&digest(f.source)==f.sourceHash,
            "unbound continuation changed public draft");
}
}
int main(int argc,char**argv){
    QGuiApplication app(argc,argv);
    try{
        qunsetenv("ANTCUT_TYPED_INTENT_ENABLE");qunsetenv("ANTCUT_OWNER_ROUTE_ENABLE");qunsetenv("ANTCUT_CREATIVE_DRAFT_ENABLE");
        const QString mode=app.arguments().value(1,"--positive").mid(2);
        if(mode=="positive"||mode=="positive-peers"||mode=="positive-spoken"||mode=="bare-retry"||mode=="explicit-previous")
            positive(mode=="positive-peers",mode=="positive-spoken",
                mode=="bare-retry"?QStringLiteral("重试"):mode=="explicit-previous"?QStringLiteral("按刚才要求继续剪"):continuation);
        else if(mode=="stale"||mode=="stale-media"||mode=="stale-mtime")stale(mode);
        else if(mode=="prior-public")priorPublic();
        else if(mode=="recut-generated-effect")recutGeneratedEffect();
        else if(mode=="cross"||mode=="intervening"||mode=="question"||mode=="complete-prior"||mode=="foreign-reference"||mode=="continue-look")unbound(mode);
        else {require(QStringList{"mandatory","owner-caption","raw-effect","raw-music","raw-mix","ambiguous-caption","existing","existing-voice"}.contains(mode),"unknown independent test mode");negative(mode);}
        std::cout<<"PASS optional-source-voice independent "<<mode.toStdString()<<"\n";return 0;
    }catch(const std::exception&e){std::cerr<<e.what()<<"\n";return 1;}
}
