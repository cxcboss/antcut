// Current-project history is an explicitly local user view, never provider
// memory. Original home_workflow remains unchanged as historical evidence.
#define main old_rebuild_fixture_main
#include "provider_rebuild_actual.cpp"
#undef main
#include "localconversationhistory.h"
#include "legacyscoped.h"
#include <QPointer>
#include <QCryptographicHash>

namespace {
QJsonObject historyTurn(Studio&s,Store&db,const QString&pid,const QString&prompt){
    require(s.send(prompt),s.error());
    waitFor([&]{return terminal(jobFor(db,pid,prompt));},QStringLiteral("history terminal: ")+prompt);
    return jobFor(db,pid,prompt);
}
void zeroRead(Store&db,const QString&pid,const QJsonObject&before,const QJsonObject&job,bool answer){
    const auto id=job.value("id").toString(),mid=job.value("messageId").toString();
    require(!id.isEmpty()&&job.value("scope")==pid&&job.value("projectId")==pid&&
        job.value("status")== (answer?"completed":"awaiting_input")&&job.value("commands").toArray().isEmpty()&&
        !job.value("outcomePartial").toBool()&&!db.hasRoundEdits(pid,id)&&
        ScopeEvidence::snapshotHash(db.get("documents",pid))==ScopeEvidence::snapshotHash(before),
        "real no-write current history terminal");
    const auto chat=db.get("chat/"+pid,"dialogue/"+id);
    require(db.applied("dialogue-terminal/"+id)&&chat.value("replyTo")==mid&&chat.value("jobId")==id&&
        chat.value("terminalKind")== (answer?"answer":"question")&&chat.value("text")==job.value("reply"),
        "stable local owner-linked terminal");
}
QString historySoundVideo(const QTemporaryDir&tmp,const QString&name,const QString&color,int hz){
    const auto path=tmp.filePath(name);
#ifdef Q_OS_WIN
    constexpr auto encoder="libopenh264";
#else
    constexpr auto encoder="libx264";
#endif
    require(QProcess::execute("ffmpeg",{"-nostdin","-v","error","-y","-f","lavfi","-i",
        "color="+color+":s=160x90:r=25:d=3","-f","lavfi","-i",
        QString("sine=frequency=%1:sample_rate=48000:duration=3").arg(hz),"-t","3","-threads","1",
        "-c:v",encoder,"-pix_fmt","yuv420p","-c:a","aac",path})==0,"actual sound-bearing history video");
    return path;
}
void actual(){
    using K=LocalConversationHistory::Kind;
    for(auto p:QStringList{"查看本项目历史","请回顾当前工程的剪辑记录","帮我看看这个草稿的会话历史？"})
        require(LocalConversationHistory::parse(p).kind==K::Summary,"exact local current-workspace history AST");
    require(LocalConversationHistory::parse("查询本项目历史，查找「合成标记」").kind==K::Search&&
        LocalConversationHistory::parse("继续本项目会话").kind==K::Continue&&
        LocalConversationHistory::parse("看看本项目历史，未明确内容").kind==K::Ambiguous&&
        LocalConversationHistory::parse("查看本项目历史，然后剪掉第一段").kind==K::Ambiguous&&
        LocalConversationHistory::parse("如果查看本项目历史").kind==K::None&&
        LocalConversationHistory::parse("查看另一个项目的历史").kind==K::None&&
        LocalConversationHistory::category("PRIVACY_UNKNOWN_LABEL")==QStringLiteral("其他编辑"),"exact bounded types and no user text mapping");
    QTemporaryDir tmp;require(tmp.isValid(),"synthetic local history fixture");
    const auto red=historySoundVideo(tmp,"red-local.mp4","red",320),blue=historySoundVideo(tmp,"blue-local.mp4","blue",460),
        green=video(tmp,"PRIVACY_FOREIGN.mp4","green"),root=tmp.filePath("store");
    auto digest=[](const QString&path){QFile f(path);require(f.open(QIODevice::ReadOnly),"actual source");return QCryptographicHash::hash(f.readAll(),QCryptographicHash::Sha256);};
    const QMap<QString,QByteArray> hashes{{red,digest(red)},{blue,digest(blue)},{green,digest(green)}};
    Loopback ep;QString pid,peer,target,first;QJsonObject peerBefore;
    const auto assertNoPosts=[&]{require(ep.posts.isEmpty()&&ep.error.isEmpty(),"no external history request");};
    ep.received=[](const Capture&,QTcpSocket*){require(false,"unexpected remote history request");};
    {
        MediaEngine media;Studio s(root,&media);Store db(root);
        require(s.saveConnection({{"id","history-api"},{"name","synthetic"},{"kind","api"},{"model","mimo-fixture"},
            {"vision",false},{"visionAuto",false},{"endpoint",ep.url()}}),s.error());
        s.newProject("PRIVACY_FOREIGN_PROJECT");peer=s.projectId();s.importUrls({QUrl::fromLocalFile(green)});
        waitFor([&]{return s.timelineClips().size()==1&&!s.busy();},"peer import");
        auto peerClip=db.get("documents",peer).value("clips").toArray().first().toObject().value("id").toString();
        s.perform("volume",{{"clipId",peerClip},{"volume",.44}});peerBefore=db.get("documents",peer);
        db.put("chat/"+peer,"peer-note",{{"id","peer-note"},{"role","user"},{"status","done"},{"text","PRIVACY_FOREIGN_CANARY"}});
        s.newProject("Current synthetic");pid=s.projectId();s.importUrls({QUrl::fromLocalFile(red),QUrl::fromLocalFile(blue)});
        waitFor([&]{return s.timelineClips().size()==2&&!s.busy();},"current import");
        auto doc=db.get("documents",pid);
        first=doc.value("clips").toArray().at(0).toObject().value("id").toString();
        target=doc.value("clips").toArray().at(1).toObject().value("id").toString();
        s.perform("volume",{{"clipId",first},{"volume",.63}});
        s.undo(); // native actual undone row
        db.put("chat/"+pid,"current-note",{{"id","current-note"},{"role","user"},{"status","done"},{"text","PRIVACY_OWNER_CANARY"}});
        db.put("chat/"+pid,"legacy-credential",{{"id","legacy-credential"},{"role","user"},{"status","done"},
            {"text","PRIVACY_CREDENTIAL_CANARY"},{"credentialSetup",true}});
        db.put("chat/"+pid,"assistant-note",{{"id","assistant-note"},{"role","assistant"},{"status","done"},{"text","PRIVACY_ASSISTANT_CANARY"}});
        s.setActiveConnectionId("history-api");
        const auto before=db.get("documents",pid);
        auto j=historyTurn(s,db,pid,"请回顾当前工程的剪辑记录");zeroRead(db,pid,before,j,true);
        const auto summary=j.value("reply").toString();
        require(summary.contains("调整音量（已撤销）")&&!summary.contains("PRIVACY_")&&!summary.contains(red)&&!summary.contains(first),
            "actual durable native history category/undo only");
        j=historyTurn(s,db,pid,"查看本项目历史，查找「PRIVACY_OWNER_CANARY」");zeroRead(db,pid,before,j,true);
        require(j.value("reply").toString().contains("有1条")&&!j.value("reply").toString().contains("PRIVACY_"),"scoped literal search count only");
        j=historyTurn(s,db,pid,"查询本项目历史，查找「PRIVACY_FOREIGN_CANARY」");zeroRead(db,pid,before,j,true);
        require(j.value("reply").toString().contains("有0条"),"foreign chat never searched");
        j=historyTurn(s,db,pid,"看看本项目历史，查找「PRIVACY_CREDENTIAL_CANARY」");zeroRead(db,pid,before,j,true);
        require(j.value("reply").toString().contains("有0条"),"legacy credential setup excluded");
        j=historyTurn(s,db,pid,"继续本项目会话");zeroRead(db,pid,before,j,false);
        j=historyTurn(s,db,pid,"看看本项目历史，未明确尾句");zeroRead(db,pid,before,j,false);
        j=historyTurn(s,db,pid,"查看本项目历史，然后剪掉第一段");zeroRead(db,pid,before,j,false);
        j=historyTurn(s,db,pid,"查看另一个项目的历史");
        require(j.value("status")=="awaiting_input"&&ScopeEvidence::snapshotHash(db.get("documents",pid))==ScopeEvidence::snapshotHash(before)&&
            ScopeEvidence::snapshotHash(db.get("documents",peer))==ScopeEvidence::snapshotHash(peerBefore),"unresolved foreign history cannot switch or read");
        s.attachProject(peer);
        const auto attachments=s.attachments();require(!attachments.isEmpty(),"real attached project");
        j=historyTurn(s,db,pid,"列出本项目历史");zeroRead(db,pid,before,j,false);
        require(s.attachments()==attachments,"attachment not implicitly consumed");
        for(auto v:attachments)s.removeAttachment(v.toMap().value("id").toString());
        assertNoPosts();
        // Actual independent finite edit produces the historical receipt.
        s.setActiveConnectionId("local");
        j=historyTurn(s,db,pid,"第二段视频剪掉末尾0.5秒");
        const auto trimmed=db.get("documents",pid);
        require(j.value("status")=="completed"&&db.hasRoundEdits(pid,j.value("id").toString())&&
            ScopeEvidence::referenceRow(trimmed,target).value("durationMs")==2500&&
            ScopeEvidence::referenceRow(trimmed,first)==ScopeEvidence::referenceRow(before,first),"actual prior native trim");
        s.setActiveConnectionId("history-api");
        j=historyTurn(s,db,pid,"查看本项目会话历史");zeroRead(db,pid,trimmed,j,true);
        require(j.value("reply").toString().contains("修剪片段（已记录）"),"latest actual saved native edit appears");
        assertNoPosts();
    }
    {
        MediaEngine media;Studio s(root,&media);Store db(root);s.openProject(pid);s.resumeAfterOpen();
        s.setActiveConnectionId("local");s.setSelectedClipId({});
        const auto before=db.get("documents",pid);
        auto j=historyTurn(s,db,pid,"上次修整缩短过的第二段视频音量设为45%");
        const auto after=db.get("documents",pid),binding=j.value("scopeAtSend").toObject();
        const auto steps=j.value("scopeBoundSteps").toArray();
        require(j.value("status")=="completed"&&steps.size()==1&&binding.value("referenceKind")=="verified_prior"&&
            binding.value("referenceTarget")==target&&binding.value("referencePriorAction")=="trim"&&
            ScopeEvidence::referenceRow(after,target).value("volume")==.45&&ScopeEvidence::referenceRow(after,first)==ScopeEvidence::referenceRow(before,first),
            "cold explicit past predicate crosses only proved target-free local summary");
        const auto id=j.value("id").toString(),sid=steps.first().toObject().value("stepId").toString();
        const auto receipt=db.get("scopedWriteReceipts",id+"/"+sid);
        require(receipt.value("beforeHash")==ScopeEvidence::snapshotHash(before)&&receipt.value("afterHash")==ScopeEvidence::snapshotHash(after)&&
            db.applied("delta/"+pid+"/"+id+"/"+sid)&&db.hasRoundEdits(pid,id),"actual fresh followup v2 receipt");
        s.undo();require(db.get("documents",pid).value("clips")==before.value("clips"),"actual followup undo");
        s.redo();require(db.get("documents",pid).value("clips")==after.value("clips"),"actual followup redo");
        s.setActiveConnectionId("history-api");
        j=historyTurn(s,db,pid,"汇总本项目对话历史");zeroRead(db,pid,db.get("documents",pid),j,true);
        s.setActiveConnectionId("local");s.setSelectedClipId({});
        const auto noWrite=db.get("documents",pid);
        j=historyTurn(s,db,pid,"把它的音量设为42%");
        require(j.value("status")!="completed"&&!db.hasRoundEdits(pid,j.value("id").toString())&&
            ScopeEvidence::snapshotHash(db.get("documents",pid))==ScopeEvidence::snapshotHash(noWrite),"generic pronoun may not cross local history");
        s.openProject(peer);s.setActiveConnectionId("history-api");
        const auto actualPeer=db.get("documents",peer);
        j=historyTurn(s,db,peer,"查看本项目历史，查找「PRIVACY_OWNER_CANARY」");zeroRead(db,peer,actualPeer,j,true);
        require(j.value("reply").toString().contains("有0条"),"cold other project never gets current project chat");
        require(ScopeEvidence::referenceRow(actualPeer,peerBefore.value("clips").toArray().first().toObject().value("id").toString())==
                peerBefore.value("clips").toArray().first().toObject(),"other project original native row preserved");
        assertNoPosts();
        // Hold a real independent current-project finite request. A local
        // history turn cannot cancel/steer it, fetch memory, or consume its
        // authority. The endpoint must see neither prior history nor its
        // local terminal reply, only this exact new owner action.
        s.openProject(pid);s.setActiveConnectionId("history-api");
        const QString action="把第一段视频的原声音量调到55%";
        const auto initial=db.get("documents",pid);QPointer<QTcpSocket> held;QString alias;
        ep.received=[&](const Capture&c,QTcpSocket*sock){
            require(c.context.value("prompt")==action&&c.images.isEmpty()&&!containsPrivate(c.context)&&
                !c.rawBody.contains("PRIVACY_")&&!c.rawBody.contains("localConversationHistory")&&!c.rawBody.contains("dialogue-terminal")&&
                !c.rawBody.contains(peer.toUtf8())&&!c.rawBody.contains(target.toUtf8()),"new independent finite POST carries no raw local or foreign history");
            const auto clips=c.context.value("project").toObject().value("clips").toArray();
            require(clips.size()==1&&!c.rawBody.contains(first.toUtf8())&&
                    clips.first().toObject().value("id")==clips.first().toObject().value("editRef")&&
                    clips.first().toObject().value("startMs")==ScopeEvidence::referenceRow(initial,first).value("startMs"),
                    "actual finite scope");
            alias=clips.first().toObject().value("editRef").toString();require(!alias.isEmpty(),"finite alias");held=sock;
        };
        require(s.send(action),s.error());
        waitFor([&]{return held||!ep.error.isEmpty()||terminal(jobFor(db,pid,action));},"held independent action");
        require(held&&ep.error.isEmpty()&&ep.posts.size()==1,"one finite provider request");
        j=historyTurn(s,db,pid,"回顾本项目历史");zeroRead(db,pid,initial,j,false);
        require(held&&ep.posts.size()==1,"active task receives no remote history or new authority");
        Loopback::answer(held,{{"reply","candidate"},{"commands",QJsonArray{QJsonObject{{"type","volume"},{"clipId",alias},{"volume",.55}}}}});
        waitFor([&]{return terminal(jobFor(db,pid,action));},"independent finite completion");
        const auto independent=jobFor(db,pid,action),next=db.get("documents",pid);
        require(independent.value("status")=="completed"&&db.hasRoundEdits(pid,independent.value("id").toString())&&
            ScopeEvidence::referenceRow(next,first).value("volume")==.55&&
            ScopeEvidence::referenceRow(next,target)==ScopeEvidence::referenceRow(initial,target)&&
            ep.posts.size()==1&&ep.error.isEmpty(),"existing scoped action not displaced by local history question");
        auto project=db.get("projects",pid);auto stale=project;stale["trashedAt"]=nowISO();db.put("projects",pid,stale);
        j=historyTurn(s,db,pid,"统计本项目历史");zeroRead(db,pid,next,j,false);
        db.put("projects",pid,project);
        require(ep.posts.size()==1,"stale project does not trigger remote history");
    }
    // Preserve the original silent fixture as a separate real negative.
    // The historical locator is valid, but it cannot authorize a volume
    // edit on an actual source that contains no audio stream.
    {
        QString spid,starget;const auto silentPosts=ep.posts.size();
        const auto silent=video(tmp,"silent-history.mp4","blue");const auto silentHash=digest(silent);
        const auto silentRoot=tmp.filePath("silent-store");
        {
            MediaEngine media;Studio s(silentRoot,&media);Store db(silentRoot);
            require(s.saveConnection({{"id","silent-history-api"},{"name","synthetic silent"},{"kind","api"},{"model","mimo-fixture"},
                {"vision",false},{"visionAuto",false},{"endpoint",ep.url()}}),s.error());
            s.newProject("Silent history negative");spid=s.projectId();s.setActiveConnectionId("local");
            s.importUrls({QUrl::fromLocalFile(silent)});
            waitFor([&]{return s.timelineClips().size()==1&&!s.busy();},"silent original import");
            const auto doc=db.get("documents",spid);
            starget=doc.value("clips").toArray().first().toObject().value("id").toString();
            require(doc.value("assets").toArray().size()==1&&doc.value("assets").toArray().first().toObject().value("hasAudio")==false,
                "silent negative actual source has no audio");
            auto prior=historyTurn(s,db,spid,"第一段视频剪掉末尾0.5秒");
            require(prior.value("status")=="completed"&&db.hasRoundEdits(spid,prior.value("id").toString())&&
                ScopeEvidence::referenceRow(db.get("documents",spid),starget).value("durationMs")==2500,"silent negative genuine native trim");
            const auto before=db.get("documents",spid);
            zeroRead(db,spid,before,historyTurn(s,db,spid,"查看本项目会话历史"),true);
        }
        {
            MediaEngine media;Studio s(silentRoot,&media);Store db(silentRoot);
            s.openProject(spid);s.resumeAfterOpen();s.setActiveConnectionId("local");s.setSelectedClipId({});
            const auto before=db.get("documents",spid);
            const auto j=historyTurn(s,db,spid,"上次修整缩短过的第一段视频音量设为45%");
            const auto b=j.value("scopeAtSend").toObject();
            require(b.value("referenceKind")=="verified_prior"&&b.value("referenceTarget")==starget&&b.value("referencePriorAction")=="trim"&&
                j.value("status")!="completed"&&j.value("scopeBoundSteps").toArray().isEmpty()&&
                !db.hasRoundEdits(spid,j.value("id").toString())&&
                ScopeEvidence::snapshotHash(db.get("documents",spid))==ScopeEvidence::snapshotHash(before),
                "silent source fails closed despite real historical locator");
        }
        require(digest(silent)==silentHash&&ep.posts.size()==silentPosts&&ep.error.isEmpty(),"silent source bytes unchanged; zero new POST");
    }
    for(auto it=hashes.constBegin();it!=hashes.constEnd();++it)require(digest(it.key())==it.value(),"original source bytes unchanged");
    std::cout<<"LOCAL_CONVERSATION_HISTORY_ACTUAL zero remote posts, actual local history, cold verified fresh edit and undo/redo\n";
}
}
int main(int argc,char**argv){
    QGuiApplication app(argc,argv);app.setQuitOnLastWindowClosed(false);
    for(auto flag:{"ANTCUT_TYPED_INTENT_ENABLE","ANTCUT_STRUCTURED_INTENT_ENABLE","ANTCUT_OWNER_ROUTE_ENABLE","ANTCUT_CLAUSE_AUTHORITY_ENABLE","ANTCUT_CREATIVE_DRAFT_ENABLE","ANTCUT_TARGET_ENABLE","ANTCUT_TYPED_SESSION_ENABLE"})qputenv(flag,"0");
    try{actual();return 0;}catch(const std::exception&e){std::cerr<<"local_conversation_history_actual: "<<e.what()<<std::endl;return 1;}
}
