// Isolated actual native guidance lifecycle with held synthetic providers.
// The original chat_routing fixture is intentionally preserved unchanged.
#define main old_rebuild_fixture_main
#include "provider_rebuild_actual.cpp"
#undef main
#include "guidancelifecycle.h"
#include "editplan.h"

namespace {
void saveWire(const QString&name,const Capture&capture){
    const auto dir=qEnvironmentVariable("ANTCUT_GUIDANCE_CAPTURE");if(dir.isEmpty())return;
    QDir().mkpath(dir);QFile f(QDir(dir).filePath(name));
    require(f.open(QIODevice::WriteOnly)&&f.write(capture.rawBody)==capture.rawBody.size(),"retain actual guidance wire");
}
QString userMessage(const Studio&studio,const QString&text){
    for(const auto&v:studio.messages()){
        const auto row=v.toMap();
        if(row.value("role")=="user"&&row.value("text")==text)return row.value("id").toString();
    }
    return {};
}
void runCase(const QString&mode){
    QTemporaryDir tmp;require(tmp.isValid(),"synthetic guidance fixture");
    const auto red=video(tmp,"red-local.mp4","red"),blue=video(tmp,"blue-local.mp4","blue"),
        green=video(tmp,"PRIVACY_FOREIGN.mp4","green");
    auto digest=[](const QString&path){QFile f(path);require(f.open(QIODevice::ReadOnly),"actual source");
        QCryptographicHash h(QCryptographicHash::Sha256);require(h.addData(&f),"actual source hash");return h.result();};
    QMap<QString,QByteArray> sources{{red,digest(red)},{blue,digest(blue)},{green,digest(green)}};
    Loopback a,b;MediaEngine media;Studio studio(tmp.filePath("store"),&media);Store db(tmp.filePath("store"));
    const auto configure=[&](QString id,Loopback&ep,QString model){
        require(studio.saveConnection({{"id",id},{"name","synthetic"},{"kind","api"},{"model",model},
            {"vision",false},{"visionAuto",false},{"endpoint",ep.url()}}),studio.error());
    };
    configure("A",a,"model-a");configure("B",b,"model-b");
    studio.newProject("PRIVACY_OTHER_PROJECT");const auto peer=studio.projectId();
    studio.importUrls({QUrl::fromLocalFile(green)});
    waitFor([&]{return studio.timelineClips().size()==1&&!studio.busy();},"actual peer import");
    const auto peerHash=ScopeEvidence::snapshotHash(db.get("documents",peer));
    studio.newProject("Synthetic guidance");const auto pid=studio.projectId();studio.setActiveConnectionId("A");
    if(mode!="blank"){
        studio.importUrls({QUrl::fromLocalFile(red),QUrl::fromLocalFile(blue)});
        waitFor([&]{return studio.timelineClips().size()==2&&!studio.busy();},"actual guide source import");
    }
    if (mode=="handoff" || mode=="handoff_commands") {
        const auto clip = studio.timelineClips().first().toMap()["id"].toString();
        studio.perform("trim",{{"clipId",clip},{"durationMs",1800}});
        studio.perform("subtitle",{{"text","PRIVATE_SUBTITLE"},{"startMs",100},{"durationMs",500}});
        studio.goHome();
        studio.openProject(pid);
        const auto before = db.get("documents",pid);
        const QString prompt="我改过开头了，保留开头和字幕，后面再剪紧凑一点";
        const QString question="保留开头的1.8秒，第二段准备保留多长？";
        a.received=[&](const Capture &c,QTcpSocket *sock) {
            const auto timeline=c.context.value("project").toObject().value("manualTimeline").toArray();
            require(timeline.size()==3 && !c.rawBody.contains("PRIVATE_SUBTITLE") &&
                    !c.rawBody.contains(clip.toUtf8()) && !c.rawBody.contains(pid.toUtf8()) &&
                    !containsPrivate(c.context) && c.images.isEmpty(),"anonymous handoff");
            bool trimmed=false;
            for (auto v:timeline) {
                const auto row=v.toObject();
                require(!row.contains("id") && !row.contains("text") && !row.contains("assetId"),"timing only");
                if (row.value("durationMs")==1800 && row.value("manualFields").toArray().contains("durationMs")) trimmed=true;
            }
            require(trimmed,"current manual timing");
            QJsonArray commands;
            if(mode=="handoff_commands") commands.append(QJsonObject{{"type","closeVideoGaps"}});
            Loopback::answer(sock,{{"reply",question},{"commands",commands}});
        };
        require(studio.send(prompt),studio.error());
        waitFor([&]{return !studio.busy() && !a.posts.isEmpty();},"handoff response");
        require(a.error.isEmpty() && a.posts.size()==1 && db.get("documents",pid)==before &&
                (studio.messages().last().toMap()["text"]==question)==(mode=="handoff"),
                "handoff overview is read-only and rejects commands");
        return;
    }
    const auto baseline=db.get("documents",pid);const auto hash=ScopeEvidence::snapshotHash(baseline);
    const auto rows=baseline.value("clips").toArray();
    const auto first=rows.isEmpty()?QString():rows.at(0).toObject().value("id").toString(),
        second=rows.size()<2?QString():rows.at(1).toObject().value("id").toString();
    db.put("chat/"+pid,newId(),{{"id",newId()},{"role","user"},{"status","done"},{"text","PRIVACY_OLD_HISTORY"}});
    const QString oldOwner=mode=="blank"?"调整当前草稿":"只对第一段视频保留前2秒，其他内容保持原样",
        guideOwner=mode=="blank"?"再调整一下节奏":"只对第二段视频保留前1秒，其他内容保持原样";
    QPointer<QTcpSocket> heldA,heldB;QString oldAlias,newAlias,firstJob,guideId;
    const auto postsA=a.posts.size(),postsB=b.posts.size();
    a.received=[&](const Capture&c,QTcpSocket*s){
        require(c.context.value("prompt")==oldOwner&&!containsPrivate(c.context)&&c.images.isEmpty()&&!heldA,
            "exact initial A guidance owner");
        saveWire(mode+"-A.json",c);heldA=s;
        for(auto v:c.context.value("project").toObject().value("clips").toArray()){
            const auto row=v.toObject();
            if (!rows.isEmpty() && row.value("startMs")==rows.first().toObject().value("startMs")) {
                require(!c.rawBody.contains(first.toUtf8()) && row.value("id")==row.value("editRef"),"A uses scoped alias");
                require(row.value("manualFields").toArray().contains("created"),"manual import flag on exact target");
                oldAlias=row.value("editRef").toString();
            }
        }
    };
    b.received=[&](const Capture&c,QTcpSocket*s){
        require(mode=="positive"||mode=="late_B"||mode=="stale_B","unexpected B route after missing/stale/foreign/cancelled guide");
        const auto project=c.context.value("project").toObject();const auto target=project.value("clips").toArray();
        require(c.context.value("prompt")==guideOwner&&c.images.isEmpty()&&!containsPrivate(c.context)&&
            !c.rawBody.contains(oldOwner.toUtf8())&&!c.rawBody.contains(first.toUtf8())&&!c.rawBody.contains(peer.toUtf8())&&
            !c.rawBody.contains("detachedGuidance")&&!c.rawBody.contains("PRIVACY_OLD_HISTORY")&&
            !c.context.contains("guidance")&&target.size()==1&&
            !c.rawBody.contains(second.toUtf8())&&target.first().toObject().value("id")==target.first().toObject().value("editRef")&&
            target.first().toObject().value("startMs")==rows.at(1).toObject().value("startMs")&&
            target.first().toObject().value("durationMs")==rows.at(1).toObject().value("durationMs"),
            "B uses new independent owner, exact other intended clip only; no old scope/history/linkage");
        require(!heldB,"bounded B request");
        newAlias=target.first().toObject().value("editRef").toString(second);
        require(!newAlias.isEmpty(),"new exact guide alias");
        saveWire(mode+"-B.json",c);heldB=s;
    };
    require(studio.send(oldOwner),studio.error());
    waitFor([&]{return heldA||!a.error.isEmpty()||terminal(jobFor(db,pid,oldOwner));},"actual held A plan");
    require(heldA&&a.error.isEmpty()&&a.posts.size()==postsA+1,"A owner request before guide");
    const auto old=jobFor(db,pid,oldOwner);firstJob=old.value("id").toString();
    require(!firstJob.isEmpty()&&!db.hasRoundEdits(pid,firstJob),"unwritten initial owner");
    require(studio.send(guideOwner),studio.error());guideId=userMessage(studio,guideOwner);
    require(!guideId.isEmpty(),"actual queued guide");
    studio.steer(guideId);studio.setActiveConnectionId("B");
    const auto steered=db.get("chat/"+pid,guideId);
    require(steered.value("status")=="steering","actual user steering marker");
    if(mode!="blank")require(steered.value("scopeAtSend").toObject().value("exactLegacyRequired").toBool()&&
        steered.value("scopeAtSend").toObject().value("exactLegacyPlan").isObject(),"independent guide actual native target authority");
    if(mode=="stale"){
        // Simulate a durable concurrent application changing this exact
        // project while A is held. This is an external Store change, not
        // an AI receipt or a claim of an allowed in-app manual edit.
        auto changed=baseline;changed["revision"]=baseline.value("revision").toInteger()+1;
        auto clips=changed.value("clips").toArray();auto row=clips.at(0).toObject();row["volume"]=.45;clips.replace(0,row);changed["clips"]=clips;
        db.saveDocument(changed);
    }else if(mode=="wrong_scope"||mode=="wrong_scope_valid_A"){
        auto active=db.get("jobs",firstJob);auto guides=active.value("guides").toArray();
        auto wrong=guides.first().toObject();wrong["scope"]=peer;guides.replace(0,wrong);active["guides"]=guides;db.put("jobs",firstJob,active);
        // A separate real peer row with the same synthetic identifier is
        // never a valid owner or status target for this local guidance.
        db.put("chat/"+peer,guideId,{{"id",guideId},{"role","user"},{"status","steering"},{"text","PRIVACY_FOREIGN_STEERING"}});
    }else if(mode=="attachment"){
        auto changed=steered;changed["attachments"]=QJsonArray{
            QJsonObject{{"kind","file"},{"path",green},{"name","PRIVACY_ATTACHMENT"}}};
        db.put("chat/"+pid,guideId,changed);
    }else if(mode=="foreign"){
        studio.openProject(peer);studio.setActiveConnectionId("B");
    }else if(mode=="cancel"){
        studio.cancelJob(firstJob);
    }
    const auto beforeReturn=db.get("documents",pid);
    if(heldA){
        QJsonArray commands;
        // The new guide only supersedes an empty/unadmitted A candidate.
        // Separately retain a real valid A candidate to prove the original
        // user goal is not silently discarded by an additional steer.
        if(mode=="valid_A"||mode=="wrong_scope_valid_A"){
            require(!oldAlias.isEmpty(),"actual A target alias");
            commands.append(QJsonObject{{"type","trim"},{"clipId",oldAlias},{"inMs",0},{"durationMs",2000}});
        }
        Loopback::answer(heldA,{{"reply","A未接纳候选"},{"commands",commands}});
    }
    if(mode=="valid_A"){
        waitFor([&]{return terminal(db.get("jobs",firstJob))&&db.get("chat/"+pid,guideId).value("status")!="steering";},
            "actual valid original plan with waiting guide");
        const auto original=db.get("jobs",firstJob),after=db.get("documents",pid);
        require(original.value("status")=="completed"&&db.hasRoundEdits(pid,firstJob)&&
            after.value("revision").toInteger()==baseline.value("revision").toInteger()+1&&after.value("assets")==baseline.value("assets")&&
            ScopeEvidence::referenceRow(after,first).value("durationMs")==2000&&
            ScopeEvidence::referenceRow(after,second)==ScopeEvidence::referenceRow(baseline,second)&&
            db.get("chat/"+pid,guideId).value("status")=="stopped"&&
            db.get("chat/"+pid,"guidance-deferred/"+firstJob+"/"+guideId).value("terminalKind")=="question"&&
            b.posts.size()==postsB&&!heldB&&!original.value("detachedGuidanceReceipts").isArray(),
            "legal original A native write preserved; new guide honestly awaits new authorization; no B widening");
        const auto step=original.value("scopeBoundSteps").toArray().first().toObject();
        const auto receipt=db.get("scopedWriteReceipts",firstJob+"/"+step.value("stepId").toString());
        require(receipt.value("beforeHash")==hash&&receipt.value("afterHash")==ScopeEvidence::snapshotHash(after),"valid original A actual receipt");
        studio.undo();require(db.get("documents",pid).value("clips")==baseline.value("clips"),"valid A actual undo");
    }else if(mode=="positive"||mode=="late_B"||mode=="stale_B"){
        waitFor([&]{return heldB||!b.error.isEmpty()||terminal(jobFor(db,pid,guideOwner));},"actual B independent plan");
        const auto original=db.get("jobs",firstJob);
        require(heldB&&b.error.isEmpty()&&b.posts.size()==postsB+1&&original.value("status")=="awaiting_input"&&
            db.applied("dialogue-terminal/"+firstJob)&&!db.hasRoundEdits(pid,firstJob)&&
            ScopeEvidence::snapshotHash(db.get("documents",pid))==hash,
            "A safely terminalized before B and never wrote");
        const auto gj=jobFor(db,pid,guideOwner);
        require(gj.value("connectionId")=="B"&&gj.value("detachedGuidance").toObject().value("originJob")==firstJob,
            "actual B route and private durable handoff");
        if(mode=="stale_B"){
            auto changed=baseline;changed["revision"]=baseline.value("revision").toInteger()+1;
            auto clips=changed.value("clips").toArray();auto row=clips.at(0).toObject();row["volume"]=.52;clips.replace(0,row);changed["clips"]=clips;
            db.saveDocument(changed);
            const auto changedHash=ScopeEvidence::snapshotHash(db.get("documents",pid));
            Loopback::answer(heldB,{{"reply","旧候选"},{"commands",QJsonArray{
                QJsonObject{{"type","trim"},{"clipId",newAlias},{"inMs",0},{"durationMs",1000}}}}});
            waitFor([&]{return terminal(jobFor(db,pid,guideOwner));},"stale B terminal");
            require(jobFor(db,pid,guideOwner).value("status")!="completed"&&
                ScopeEvidence::snapshotHash(db.get("documents",pid))==changedHash&&!db.hasRoundEdits(pid,gj.value("id").toString()),
                "held independent B candidate rejected after actual durable project drift");
        }else if(mode=="late_B"){
            studio.cancelJob(gj.value("id").toString());
            if(heldB)Loopback::answer(heldB,{{"reply","迟到"},{"commands",QJsonArray{
                QJsonObject{{"type","trim"},{"clipId",newAlias},{"inMs",0},{"durationMs",1000}}}}});
            waitFor([&]{return terminal(jobFor(db,pid,guideOwner));},"cancelled B terminal");
            require(jobFor(db,pid,guideOwner).value("status")=="cancelled"&&
                ScopeEvidence::snapshotHash(db.get("documents",pid))==hash&&!db.hasRoundEdits(pid,gj.value("id").toString()),
                "late B cannot edit after cancellation");
        }else{
            Loopback::answer(heldB,{{"reply","独立候选"},{"commands",QJsonArray{
                QJsonObject{{"type","trim"},{"clipId",newAlias},{"inMs",0},{"durationMs",1000}}}}});
            waitFor([&]{return terminal(jobFor(db,pid,guideOwner))||!b.error.isEmpty();},"actual independent guide completion");
            const auto done=jobFor(db,pid,guideOwner),after=db.get("documents",pid);
            require(done.value("status")=="completed"&&db.hasRoundEdits(pid,done.value("id").toString())&&
                after.value("revision").toInteger()==baseline.value("revision").toInteger()+1&&after.value("assets")==baseline.value("assets")&&
                ScopeEvidence::referenceRow(after,first)==ScopeEvidence::referenceRow(baseline,first)&&
                ScopeEvidence::referenceRow(after,second).value("durationMs")==1000,
                "one native independent guide receipt, exact peer protection");
            const auto step=done.value("scopeBoundSteps").toArray().first().toObject();
            const auto receipt=db.get("scopedWriteReceipts",done.value("id").toString()+"/"+step.value("stepId").toString());
            require(receipt.value("beforeHash")==hash&&receipt.value("afterHash")==ScopeEvidence::snapshotHash(after),
                "actual atomic guide write receipt");
            bool billed=false;for(const auto&entry:studio.usage()){
                const auto row=entry.toMap();billed|=row.value("connectionId")=="B"&&row.value("model")=="model-b"&&row.value("operation")=="guidance";
            }
            require(billed,"actual B guidance usage belongs to B, not A");
            studio.undo();require(db.get("documents",pid).value("clips")==baseline.value("clips"),"actual independent guide undo");
        }
    }else{
        waitFor([&]{return terminal(db.get("jobs",firstJob))&&db.get("chat/"+pid,guideId).value("status")!="steering";},
            "actual guidance no-write terminal");
        const auto original=db.get("jobs",firstJob);
        require(a.posts.size()==postsA+1&&b.posts.size()==postsB&&!db.hasRoundEdits(pid,firstJob)&&
            ScopeEvidence::snapshotHash(db.get("documents",pid))==ScopeEvidence::snapshotHash(beforeReturn),
            "no repeated A/B request and no native write for unsupported/stale/foreign/cancelled guide");
        if(mode=="blank"){
            waitFor([&]{return terminal(jobFor(db,pid,guideOwner));},"blank guide independent local question");
            const auto parsed=jobFor(db,pid,guideOwner);
            require(original.value("status")=="awaiting_input"&&parsed.value("status")=="awaiting_input"&&
                parsed.value("connectionId")=="B"&&!db.hasRoundEdits(pid,parsed.value("id").toString())&&b.posts.size()==postsB,
                "blank owner and actual detached guide get honest local questions");
        }else{
            require(original.value("status")=="awaiting_input"||original.value("status")=="cancelled"||original.value("status")=="failed",
                "stale/cancelled/foreign cannot falsely complete");
            require(db.get("chat/"+pid,guideId).value("status")=="stopped","unverified guide not stranded or rerouted");
        }
    }
    if(mode=="wrong_scope"||mode=="wrong_scope_valid_A"){
        const auto foreign=db.get("chat/"+peer,guideId);
        require(foreign.value("status")=="steering"&&foreign.value("text")=="PRIVACY_FOREIGN_STEERING",
            "foreign chat status remains untouched even on malformed scope");
    }
    // Let a queued late callback be processed before checking final state.
    for(int n=0;n<8;++n){QCoreApplication::processEvents(QEventLoop::AllEvents,20);QThread::msleep(3);}
    require(a.error.isEmpty()&&b.error.isEmpty()&&a.posts.size()==postsA+1&&b.posts.size()==postsB+(mode=="positive"||mode=="late_B"||mode=="stale_B"?1:0),
        "no extra or disallowed provider work");
    require(db.get("chat/"+pid,guideId).value("status")!="steering"&&ScopeEvidence::snapshotHash(db.get("documents",peer))==peerHash,
        "no stranded guidance, other project unchanged");
    for(auto it=sources.cbegin();it!=sources.cend();++it)require(digest(it.key())==it.value(),"source bytes unchanged");
    std::cerr<<"GUIDANCE_ACTUAL "<<mode.toStdString()<<" PASS\n";
}
}
int main(int argc,char**argv){
    QGuiApplication app(argc,argv);
    for(auto flag:{"ANTCUT_TYPED_INTENT_ENABLE","ANTCUT_STRUCTURED_INTENT_ENABLE","ANTCUT_CREATIVE_DRAFT_ENABLE",
        "ANTCUT_OWNER_ROUTE_ENABLE","ANTCUT_CLAUSE_AUTHORITY_ENABLE","ANTCUT_READ_EVIDENCE_SELECTION_ENABLE","ANTCUT_OBSERVATION_NECESSITY_ENABLE"})
        qputenv(flag,"0");
    try{
        require(!EditPlan::continuous("可以，把后面这两段接起来，保留开头和字幕。") &&
                 EditPlan::continuous("把整片接起来"), "local join must not ripple earlier gaps");
        for(const auto&mode:QStringList{"handoff","handoff_commands","blank","positive","valid_A","stale","wrong_scope","wrong_scope_valid_A","attachment","foreign","cancel","stale_B","late_B"})runCase(mode);return 0;}
    catch(const std::exception&e){std::cerr<<"guidance lifecycle actual: "<<e.what()<<"\n";return 1;}
}
