// Ordinary remote finite edits never authorize provider-driven memory lookup.
// A separately explicit new owner edit remains available on the same scope.
#define main old_rebuild_fixture_main
#include "provider_rebuild_actual.cpp"
#undef main
#include "core/managercontext.h"
#include "legacyscoped.h"
#include <QCryptographicHash>
#include <QFile>
namespace {
QByteArray bytesHash(const QString&p){QFile f(p);QCryptographicHash h(QCryptographicHash::Sha256);require(f.open(QIODevice::ReadOnly)&&h.addData(&f),"actual original SHA");return h.result();}
void runFiniteManagerPrivacy(){
    const auto capture=qEnvironmentVariable("ANTCUT_FINITE_MANAGER_CAPTURE_DIR");
    if(!capture.isEmpty())require(QDir().mkpath(capture),"isolated capture directory");
    QTemporaryDir tmp(capture.isEmpty()?QDir::temp().filePath("finite-manager-XXXXXX"):QDir(capture).filePath("finite-manager-XXXXXX"));
    require(tmp.isValid(),"isolated fixture");if(!capture.isEmpty())tmp.setAutoRemove(false);
    const auto a=video(tmp,"PRIVACY_FIRST_SOURCE.mp4","red"),b=video(tmp,"PRIVACY_SECOND_SOURCE.mp4","blue");
    const auto ah=bytesHash(a),bh=bytesHash(b);const auto root=tmp.filePath("db");
    MediaEngine media;Studio s(root,&media);Store db(root);Loopback ep;
    require(s.saveConnection({{"id","finite-privacy"},{"name","synthetic loopback"},{"kind","api"},{"model","mimo-fixture"},
        {"vision",false},{"visionAuto",false},{"endpoint",ep.url()}}),s.error());
    s.newProject("PRIVACY_UNRELATED_PROJECT");const auto peer=s.projectId();s.importUrls({QUrl::fromLocalFile(b)});
    waitFor([&]{return s.timelineClips().size()==1&&!s.busy();},"actual independent peer import");
    const auto peerBefore=db.get("documents",peer);
    s.newProject("Current finite edit");const auto pid=s.projectId();s.importUrls({QUrl::fromLocalFile(a),QUrl::fromLocalFile(b)});
    waitFor([&]{return s.timelineClips().size()==2&&!s.busy();},"actual current imports");
    s.perform("subtitle",{{"text","PRIVACY_EXISTING_CAPTION"},{"startMs",1000},{"durationMs",800}});
    s.perform("subtitle",{{"text","PRIVACY_PEER_CAPTION"},{"startMs",3500},{"durationMs",900}});
    const auto before=db.get("documents",pid);QString target,other;
    for(auto v:before.value("clips").toArray()){const auto r=v.toObject();if(r.value("text")=="PRIVACY_EXISTING_CAPTION")target=r.value("id").toString();if(r.value("text")=="PRIVACY_PEER_CAPTION")other=r.value("id").toString();}
    require(!target.isEmpty()&&!other.isEmpty()&&target!=other,"actual native caption rows");
    const auto mark=QStringLiteral("PRIVACY_GLOBAL_MEMORY_CANARY");
    const QJsonObject memo{{"id","synthetic-global"},{"scope","global"},{"updatedAt",nowISO()},{"text",mark}};
    db.put("memory","synthetic-global",memo);
    db.put("chat/"+pid,"synthetic-current-private",{{"id","synthetic-current-private"},{"role","user"},{"status","done"},{"text","PRIVACY_CURRENT_HISTORY_CANARY"}});
    db.put("chat/"+peer,"synthetic-peer-private",{{"id","synthetic-peer-private"},{"role","user"},{"status","done"},{"text","PRIVACY_PEER_HISTORY_CANARY"}});
    // Ensure the isolated canary is a genuine stored record which the old
    // generic lookup would include; do not use user data or external service.
    const auto oldLookup=ManagerContext::lookup(db,{{"kind","memories"},{"projectId",pid}});
    require(encoded(oldLookup).contains(mark),"synthetic global memory is genuinely present");
    s.setActiveConnectionId("finite-privacy");
    const auto verifyWire=[&](const Capture&c,const QString&owner){
        if(!capture.isEmpty()){
            QFile raw(tmp.filePath(QString("post-%1-raw.json").arg(ep.posts.size())));
            require(raw.open(QIODevice::WriteOnly|QIODevice::NewOnly)&&raw.write(c.rawBody)==c.rawBody.size(),"actual raw POST capture");
        }
        const auto p=c.context.value("project").toObject();const auto rows=p.value("clips").toArray();
        require(c.context.value("prompt")==owner&&c.context.value("executionMode")=="plan"&&c.images.isEmpty()&&rows.size()==1&&
            rows.first().toObject().value("id")==target&&p.value("assets").toArray().isEmpty()&&!containsPrivate(c.context)&&
            !c.rawBody.contains(mark.toUtf8())&&!c.rawBody.contains(other.toUtf8())&&!c.rawBody.contains(peer.toUtf8())&&
            !c.context.contains("managerResults")&&!c.context.contains("managerRequests")&&!c.context.contains("typedIntentContract")&&
            !c.context.contains("creativeAuthority"),"only fresh finite caption target, no prior/global/peer data");
        return rows.first().toObject().value("editRef").toString(target);
    };
    const QString blockedOwner="把第一条字幕改成「本轮限定文字」，只改文字，其他不动";
    ep.received=[&](const Capture&c,QTcpSocket*sock){
        require(ep.posts.size()==1,"remote memory request must not trigger another POST");const auto alias=verifyWire(c,blockedOwner);
        Loopback::answer(sock,{{"reply","请读取长期记忆再决定字幕"},{"managerLookups",QJsonArray{QJsonObject{{"kind","memories"}}}},
            {"commands",QJsonArray{QJsonObject{{"type","subtitle"},{"clipId",alias},{"text","非法记忆修改"}}}}});
    };
    require(s.send(blockedOwner),s.error());waitFor([&]{return terminal(jobFor(db,pid,blockedOwner))&&!s.busy();},"actual malicious ordinary finite lookup terminal");
    const auto blocked=jobFor(db,pid,blockedOwner);
    if(!capture.isEmpty()){
        QFile f(tmp.filePath("blocked-result.json"));const auto raw=QJsonDocument(QJsonObject{{"job",blocked},{"before",before},{"after",db.get("documents",pid)},{"peerBefore",peerBefore},{"peerAfter",db.get("documents",peer)},{"memory",memo},{"posts",ep.posts.size()}}).toJson(QJsonDocument::Indented);
        require(f.open(QIODevice::WriteOnly|QIODevice::NewOnly)&&f.write(raw)==raw.size(),"actual blocked result capture");
    }
    const auto blockedId=blocked.value("id").toString();const auto question=blocked.value("needsInputQuestion").toString();
    QElapsedTimer settle;settle.start();while(settle.elapsed()<500){QCoreApplication::processEvents(QEventLoop::AllEvents,20);QThread::msleep(3);}
    require(ep.posts.size()==1&&ep.error.isEmpty()&&blocked.value("status")=="awaiting_input"&&question==QStringLiteral("请明确要核对的本项目记录。")&&
        blocked.value("reply")==question&&db.applied("dialogue-terminal/"+blockedId)&&blocked.value("managerRequests").toArray().isEmpty()&&
        blocked.value("commands").toArray().isEmpty()&&blocked.value("analysis").toArray().isEmpty()&&!db.hasRoundEdits(pid,blockedId)&&
        db.get("documents",pid)==before&&db.get("documents",peer)==peerBefore&&db.get("memory","synthetic-global")==memo,
        "ordinary finite remote manager lookup rejected atomically, no second POST/write/leak");
    int questions=0;for(auto v:db.list("chat/"+pid)){const auto m=v.toObject();if(m.value("jobId")==blockedId&&m.value("role")=="assistant"){
        require(m.value("terminalKind")=="question"&&m.value("text")==question&&m.value("replyTo")==blocked.value("messageId"),"one truthful linked local question");++questions;}}
    require(questions==1,"one local clarification only");
    const QString newText="本轮七字以内";const QString explicitOwner="把第一条字幕改成「"+newText+"」，只改文字，其他不动";
    ep.received=[&](const Capture&c,QTcpSocket*sock){require(ep.posts.size()==2,"one independently explicit owner plan");const auto alias=verifyWire(c,explicitOwner);
        Loopback::answer(sock,{{"reply","candidate"},{"commands",QJsonArray{QJsonObject{{"type","subtitle"},{"clipId",alias},{"text",newText}}}}});};
    require(s.send(explicitOwner),s.error());waitFor([&]{return terminal(jobFor(db,pid,explicitOwner))&&!s.busy();},"actual independent explicit finite caption");
    const auto j=jobFor(db,pid,explicitOwner),after=db.get("documents",pid);const auto jid=j.value("id").toString();const auto steps=j.value("scopeBoundSteps").toArray();
    require(j.value("status")=="completed"&&j.value("outcomeVerified").toBool()&&steps.size()==1&&after.value("revision").toInteger()==before.value("revision").toInteger()+1,
        "actual independent explicit caption terminal");
    const QJsonObject cmd{{"type","subtitle"},{"clipId",target},{"text",newText}};const auto step=steps.first().toObject();const auto sid=step.value("stepId").toString();const auto receipt=db.get("scopedWriteReceipts",jid+"/"+sid);
    require(step.value("command")==cmd&&receipt.value("version")==2&&receipt.value("beforeHash")==ScopeEvidence::snapshotHash(before)&&
        receipt.value("afterHash")==ScopeEvidence::snapshotHash(after)&&receipt.value("exactResultHash")==LegacyScoped::resultHash(before,after,cmd)&&
        db.applied("delta/"+pid+"/"+jid+"/"+sid)&&db.hasSingleActiveAIRoundEdit(pid,jid)&&db.get("documents",peer)==peerBefore,
        "native exact caption receipt and same unchanged peer");
    if(!capture.isEmpty()){
        QFile f(tmp.filePath("positive-result.json"));const auto raw=QJsonDocument(QJsonObject{{"job",j},{"receipt",receipt},{"before",before},{"after",after},{"peerBefore",peerBefore},{"peerAfter",db.get("documents",peer)},{"posts",ep.posts.size()}}).toJson(QJsonDocument::Indented);
        require(f.open(QIODevice::WriteOnly|QIODevice::NewOnly)&&f.write(raw)==raw.size(),"actual positive result capture");
    }
    auto expected=ScopeEvidence::referenceRow(before,target);expected["text"]=newText;
    require(ScopeEvidence::referenceRow(after,target)==expected&&ScopeEvidence::referenceRow(after,other)==ScopeEvidence::referenceRow(before,other)&&
        after.value("assets")==before.value("assets")&&ep.posts.size()==2&&ep.error.isEmpty()&&db.get("memory","synthetic-global")==memo,
        "explicit current owner literal only, preserved timing/peers and private preference");
    s.undoRound();require(db.get("documents",pid).value("clips")==before.value("clips"),"actual undo");
    s.redo();require(db.get("documents",pid).value("clips")==after.value("clips"),"actual redo");
    require(bytesHash(a)==ah&&bytesHash(b)==bh,"actual unchanged original media bytes");
    std::cout<<"FINITE_MANAGER_LOOKUP_PRIVACY actual no second POST/no write, independent exact owner caption one receipt/undo/redo\n";
}
}
int main(int argc,char**argv){QGuiApplication app(argc,argv);app.setQuitOnLastWindowClosed(false);
    for(auto k:{"ANTCUT_TYPED_INTENT_ENABLE","ANTCUT_STRUCTURED_INTENT_ENABLE","ANTCUT_OWNER_ROUTE_ENABLE","ANTCUT_CLAUSE_AUTHORITY_ENABLE","ANTCUT_CREATIVE_DRAFT_ENABLE","ANTCUT_TARGET_ENABLE","ANTCUT_TYPED_SESSION_ENABLE"})qputenv(k,"0");
    try{runFiniteManagerPrivacy();return 0;}catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}}
