// Native historical locator authority is invalid once the proven AI round is
// undone/retired, even when manual editing reconstructs the same target row.
// Only synthetic sources and a local provider; no broad history projection.
#define main old_rebuild_fixture_main
#include "provider_rebuild_actual.cpp"
#undef main
#include "legacyscoped.h"
#include "common.h"
#include "localconversationhistory.h"
#include <QPointer>
#include <memory>
namespace{
QString toneVideo(const QTemporaryDir&tmp,const QString&name,const QString&color,int hz){
    const auto path=tmp.filePath(name);
#ifdef Q_OS_WIN
    constexpr auto encoder="libopenh264";
#else
    constexpr auto encoder="libx264";
#endif
    require(QProcess::execute("ffmpeg",{"-nostdin","-v","error","-y","-f","lavfi","-i",
        "color="+color+":s=160x90:r=25:d=3","-f","lavfi","-i",QStringLiteral("sine=frequency=%1:sample_rate=48000:duration=3").arg(hz),
        "-t","3","-threads","1","-c:v",encoder,"-pix_fmt","yuv420p","-c:a","aac",path})==0,"actual audio-bearing fixture video");
    return path;
}
void retain(const QString&dir,const QString&name,const QJsonObject&o){
    QFile f(QDir(dir).filePath(name));const auto bytes=QJsonDocument(o).toJson(QJsonDocument::Indented);
    require(f.open(QIODevice::WriteOnly|QIODevice::NewOnly)&&f.write(bytes)==bytes.size(),"retain synthetic actual evidence");
}
void one(const QString&root,const QString&mode){
    QTemporaryDir tmp(QDir(root).filePath("active-"+mode+"-XXXXXX"));require(tmp.isValid(),"isolated source");tmp.setAutoRemove(false);
    const auto a=toneVideo(tmp,"PRIVACY_PRIOR_PEER.mp4","red",440),b=toneVideo(tmp,"PRIVACY_PRIOR_TARGET.mp4","blue",660);
    auto hash=[](const QString&p){QFile f(p);QCryptographicHash h(QCryptographicHash::Sha256);
        require(f.open(QIODevice::ReadOnly)&&h.addData(&f),"original source SHA");return h.result();};
    const auto ah=hash(a),bh=hash(b);const auto dir=tmp.filePath("store");Store db(dir);Loopback ep;
    auto engine=std::make_unique<MediaEngine>();auto s=std::make_unique<Studio>(dir,engine.get());
    require(s->saveConnection({{"id","prior-active"},{"name","synthetic"},{"kind","api"},{"model","mimo-fixture"},
        {"vision",false},{"visionAuto",false},{"endpoint",ep.url()}}),s->error());
    s->newProject("Current synthetic");const auto pid=s->projectId();s->setActiveConnectionId("local");
    s->importUrls({QUrl::fromLocalFile(a),QUrl::fromLocalFile(b)});
    waitFor([&]{return s->timelineClips().size()==2&&!s->busy();},"actual imports");
    const auto rows=db.get("documents",pid).value("clips").toArray();
    const auto peer=rows.at(0).toObject().value("id").toString(),target=rows.at(1).toObject().value("id").toString();
    const QString first="第二段视频剪掉末尾0.5秒";
    require(s->send(first),s->error());waitFor([&]{return terminal(jobFor(db,pid,first))&&!s->busy();},"prior actual trim");
    const auto prior=jobFor(db,pid,first);const auto pid0=prior.value("id").toString(),sid=prior.value("scopeBoundSteps").toArray().first().toObject().value("stepId").toString();
    const auto key=pid0+"/"+sid;const auto receipt=db.get("scopedWriteReceipts",key);
    const auto trimmed=db.get("documents",pid);
    require(prior.value("status")=="completed"&&receipt.value("version")==2&&db.hasSingleActiveAIRoundEdit(pid,pid0)&&db.applied(key)&&
        receipt.value("afterHash")==ScopeEvidence::snapshotHash(trimmed)&&ScopeEvidence::referenceRow(trimmed,target).value("durationMs")==2500,
        "actual active receipt and native trim");
    retain(tmp.path(),"initial-receipt.json",receipt);
    if(mode=="retired"||mode=="redo-active"){
        s->undo();require(!db.hasSingleActiveAIRoundEdit(pid,pid0),"actual old round undo");
        if(mode=="retired")s->perform("trim",{{"clipId",target},{"inMs",0},{"durationMs",2500}});
        else s->redo();
        require(ScopeEvidence::snapshotHash(ScopeEvidence::referenceRow(db.get("documents",pid),target))==receipt.value("targetRowHash")&&
            db.hasSingleActiveAIRoundEdit(pid,pid0)==(mode=="redo-active"),"row bytes equal but active history differs");
    }
    if(mode=="bad-prior"){auto bad=receipt;bad["ownerPromptHash"]=QString(64,'0');db.put("scopedWriteReceipts",key,bad);}
    // An unrelated manual change does not lose an active verified locator.
    s->perform("volume",{{"clipId",peer},{"volume",.72}});
    s->setActiveConnectionId("prior-active");
    const QString summary="查看本项目会话历史";const auto summaryBefore=db.get("documents",pid);
    require(s->send(summary),s->error());waitFor([&]{return terminal(jobFor(db,pid,summary));},"local summary actual");
    auto sum=jobFor(db,pid,summary);
    require(LocalConversationHistory::targetFreeSummary(db,pid,db.get("chat/"+pid,sum.value("messageId").toString()),sum)&&
        db.get("documents",pid)==summaryBefore&&ep.posts.isEmpty(),"target-free actual zero remote history");
    if(mode=="cold"||mode=="retired"){
        s.reset();engine.reset();engine=std::make_unique<MediaEngine>();s=std::make_unique<Studio>(dir,engine.get());s->openProject(pid);s->resumeAfterOpen();
        waitFor([&]{return s->projectId()==pid&&!s->busy();},"actual cold reopen");
    }
    s->setActiveConnectionId("prior-active");s->setSelectedClipId(peer);
    const QString owner="上次修整缩短过的第二段视频音量设为45%";
    auto before=db.get("documents",pid);QPointer<QTcpSocket> held;QString alias;
    const bool noPost=mode=="retired"||mode=="bad-prior";
    ep.received=[&](const Capture&c,QTcpSocket*sock){
        require(!noPost&&!held&&ep.posts.size()==1,"invalid history cannot egress");
        const auto project=c.context.value("project").toObject();const auto clips=project.value("clips").toArray();
        require(c.context.value("prompt")==owner&&clips.size()==1&&clips.first().toObject().value("id")==clips.first().toObject().value("editRef")&&
            clips.first().toObject().value("durationMs")==2500&&clips.first().toObject().value("startMs")==3000&&
            !c.rawBody.contains(target.toUtf8())&&c.images.isEmpty()&&
            !containsPrivate(c.context)&&!c.rawBody.contains(peer.toUtf8())&&!c.rawBody.contains(first.toUtf8())&&
            !c.rawBody.contains("referencePriorProof")&&!c.rawBody.contains("localConversationHistory"),"actual prior minimal outbound metadata");
        alias=clips.first().toObject().value("editRef").toString();require(!alias.isEmpty(),"missing one-use alias");held=sock;
        QFile f(tmp.filePath("actual-wire.json"));require(f.open(QIODevice::WriteOnly|QIODevice::NewOnly)&&f.write(c.rawBody)==c.rawBody.size(),"actual synthetic body");
    };
    require(s->send(owner),s->error());waitFor([&]{return held||!ep.error.isEmpty()||terminal(jobFor(db,pid,owner));},"current historical edit admission");
    require(ep.error.isEmpty(),ep.error);
    if(!noPost){
        require(held&&LegacyScoped::priorScopedCurrent(db,jobFor(db,pid,owner),before),"real current frozen active prior");
        if(mode=="old-unstamped-cold"){
            // Start a real bound remote edit, then reconstruct the persisted
            // old-format queued record with no historical proof stamp. The
            // original request was real; a cold resume must not emit it again.
            auto suspended=jobFor(db,pid,owner);const auto jid=suspended.value("id").toString(),mid=suspended.value("messageId").toString();
            auto binding=suspended.value("scopeAtSend").toObject(),message=db.get("chat/"+pid,mid);
            require(binding.value("referenceKind")=="verified_prior"&&binding.value("referencePriorProof").isObject(),"actual source bound prior before old format fault");
            binding.remove("referencePriorProof");binding.remove("referencePriorAction");suspended["scopeAtSend"]=binding;
            suspended["status"]="queued";message["scopeAtSend"]=binding;message["status"]="running";
            s.reset();engine.reset();held.clear();
            db.transaction([&]{db.put("jobs",jid,suspended);db.put("jobHeads",jid,jobSummary(suspended));db.put("chat/"+pid,mid,message);});
            ep.received=[&](const Capture&,QTcpSocket*){require(false,"unstamped historical cold resumed provider");};
            engine=std::make_unique<MediaEngine>();s=std::make_unique<Studio>(dir,engine.get());s->openProject(pid);
            before=db.get("documents",pid);s->resumeAfterOpen();
            waitFor([&]{return terminal(jobFor(db,pid,owner))&&!s->busy();},"unstamped old queued cold fail closed");
        }else{
            if(mode=="late-receipt"){auto bad=receipt;bad["targetRowHash"]=QString(64,'7');db.put("scopedWriteReceipts",key,bad);}
            Loopback::answer(held,{{"reply","candidate"},{"commands",QJsonArray{QJsonObject{{"type","volume"},{"clipId",mode=="wrong-target"?peer:alias},{"volume",.45}}}}});
            waitFor([&]{return terminal(jobFor(db,pid,owner))&&!s->busy();},"current actual terminal");
        }
    }
    const auto job=jobFor(db,pid,owner),after=db.get("documents",pid);retain(tmp.path(),"terminal.json",{{"before",before},{"after",after},{"job",job}});
    if(noPost||mode=="late-receipt"||mode=="wrong-target"||mode=="old-unstamped-cold"){
        require(job.value("status")!="completed"&&after==before&&!db.hasRoundEdits(pid,job.value("id").toString())&&ep.posts.size()==(noPost?0:1),"invalid/stale historical authority never writes");
    }else{
        auto expected=ScopeEvidence::referenceRow(before,target);expected["volume"]=.45;
        // Preserve the prior routing representation (including absence);
        // every other target field and row must also match exactly.
        require(job.value("status")=="completed"&&after.value("revision").toInteger()==before.value("revision").toInteger()+1&&
            ScopeEvidence::referenceRow(after,target)==expected&&ScopeEvidence::referenceRow(after,peer)==ScopeEvidence::referenceRow(before,peer)&&
            after.value("assets")==before.value("assets")&&db.hasSingleActiveAIRoundEdit(pid,job.value("id").toString()),"actual active historical gain exactly target");
        const auto step=job.value("scopeBoundSteps").toArray().first().toObject().value("stepId").toString();
        const auto saved=db.get("scopedWriteReceipts",job.value("id").toString()+"/"+step);
        require(saved.value("beforeHash")==ScopeEvidence::snapshotHash(before)&&saved.value("afterHash")==ScopeEvidence::snapshotHash(after),"fresh actual scoped receipt");
        s->undo();require(db.get("documents",pid).value("clips")==before.value("clips"),"actual undo");
        s->redo();require(db.get("documents",pid).value("clips")==after.value("clips"),"actual redo");
    }
    require(hash(a)==ah&&hash(b)==bh&&ep.error.isEmpty(),"original source SHA intact");
    std::cerr<<"LEGACY_PRIOR_ACTIVE "<<mode.toStdString()<<" PASS\n";
}
}
int main(int argc,char**argv){
    QGuiApplication app(argc,argv);app.setQuitOnLastWindowClosed(false);
    for(auto k:{"ANTCUT_TYPED_INTENT_ENABLE","ANTCUT_STRUCTURED_INTENT_ENABLE","ANTCUT_CREATIVE_DRAFT_ENABLE","ANTCUT_CLAUSE_AUTHORITY_ENABLE","ANTCUT_OWNER_ROUTE_ENABLE"})qputenv(k,"0");
    QTemporaryDir base;const auto root=qEnvironmentVariable("ANTCUT_LEGACY_PRIOR_CAPTURE_DIR",base.path());
    try{require(QDir().mkpath(root),"capture dir");for(const auto&mode:QStringList{"positive","cold","retired","redo-active","bad-prior","late-receipt","wrong-target","old-unstamped-cold"})one(root,mode);return 0;}
    catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}
}
