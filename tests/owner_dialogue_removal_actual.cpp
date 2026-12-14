// Independent real current consultation and exact removal through native
// Studio, loopback provider and actual rendered media. No real user data.
#define main old_rebuild_fixture_main
#include "provider_rebuild_actual.cpp"
#undef main
#include "legacyscoped.h"
#include <QCryptographicHash>

namespace {
QByteArray fileBytes(const QString&path){QFile f(path);require(f.open(QIODevice::ReadOnly),"read actual synthetic source");return f.readAll();}
QJsonObject ownerTurn(Studio&s,Store&db,const QString&pid,const QString&owner){
    require(s.send(owner),s.error());waitFor([&]{return terminal(jobFor(db,pid,owner));},"owner native terminal: "+owner);return jobFor(db,pid,owner);
}
void record(const QString&name,const QJsonObject&o){const auto root=qEnvironmentVariable("ANTCUT_OWNER_DIALOGUE_REMOVAL_CAPTURE");if(root.isEmpty())return;
    QDir().mkpath(root);QFile f(QDir(root).filePath(name));require(f.open(QIODevice::WriteOnly),"capture actual evidence");f.write(QJsonDocument(o).toJson(QJsonDocument::Indented));}
void runOwnerDialogueRemoval(){
    QTemporaryDir tmp;require(tmp.isValid(),"isolated native synthetic fixture");
    const auto red=video(tmp,"first-source.mp4","red"),blue=video(tmp,"second-source.mp4","blue"),green=video(tmp,"third-source.mp4","green");
    const QMap<QString,QByteArray> source{{red,fileBytes(red)},{blue,fileBytes(blue)},{green,fileBytes(green)}};
    const auto root=tmp.filePath("library");QString pid,first,second,last;QJsonObject desired;
    {
        MediaEngine m;Studio s(root,&m);Store db(root);s.newProject("Owner scope fixture");pid=s.projectId();
        s.importUrls({QUrl::fromLocalFile(red),QUrl::fromLocalFile(blue),QUrl::fromLocalFile(green)});waitFor([&]{return s.timelineClips().size()==3&&!s.busy();},"actual three source clips");
        const auto initial=db.get("documents",pid);const auto rows=initial.value("clips").toArray();first=rows[0].toObject().value("id").toString();second=rows[1].toObject().value("id").toString();last=rows[2].toObject().value("id").toString();
        Loopback ep;require(s.saveConnection({{"id","owner-dialogue-api"},{"name","synthetic"},{"kind","api"},{"model","mimo-fixture"},{"vision",false},{"visionAuto",false},{"endpoint",ep.url()}}),s.error());s.setActiveConnectionId("owner-dialogue-api");
        const QString question="先提供三种不同的剪辑节奏建议，不调整草稿。";
        ep.received=[&](const Capture&c,QTcpSocket*sock){record("actual-advice-wire.json",{{"raw",QString::fromUtf8(c.rawBody)}});
            Loopback::answer(sock,{{"reply","可用稳定节奏、开头快后段慢、交替快慢三种思路。"},{"commands",QJsonArray{}},{"readOnlyDisposition","answer"}});};
        const auto q=ownerTurn(s,db,pid,question);const auto unchanged=db.get("documents",pid);record("actual-advice-terminal.json",{{"before",initial},{"after",unchanged},{"job",q},{"posts",ep.posts.size()}});
        require(ep.posts.size()==1&&ep.error.isEmpty()&&q.value("status")=="completed"&&q.value("dialogueVerified").toBool()&&
            q.value("reply").toString().contains("三种思路")&&ScopeEvidence::snapshotHash(initial)==ScopeEvidence::snapshotHash(unchanged)&&
            !db.hasRoundEdits(pid,q.value("id").toString())&&q.value("commands").toArray().isEmpty(),"actual consultation is a single answer terminal and no edit");
        const auto&wire=ep.posts.first();require(wire.context.value("dialogueContract")==TurnExecutionContract::schema()&&
            wire.context.value("requiresTimelineEdit")==false&&wire.images.isEmpty()&&!containsPrivate(wire.context)&&
            !wire.context.value("project").toObject().contains("assets"),"actual minimal commandless consultation wire");
        const QString evil="给我两个不同的画面编排方案，不要改动原草稿。";
        ep.received=[&](const Capture&c,QTcpSocket*sock){record("actual-advice-evil-wire.json",{{"raw",QString::fromUtf8(c.rawBody)}});Loopback::answer(sock,
            {{"reply","越权建议"},{"commands",QJsonArray{QJsonObject{{"type","remove"},{"clipId",first}}}},{"readOnlyDisposition","answer"}});};
        const auto z=ownerTurn(s,db,pid,evil);record("actual-advice-evil-terminal.json",{{"job",z},{"after",db.get("documents",pid)}});
        require(!db.hasRoundEdits(pid,z.value("id").toString())&&ScopeEvidence::snapshotHash(db.get("documents",pid))==ScopeEvidence::snapshotHash(initial),"actual malicious advice answer cannot edit");
        s.setActiveConnectionId("local");
        const QString remove="我想清楚了，移除第三个镜头，保留第一段视频原样，不额外添加任何元素。";
        const auto before=db.get("documents",pid);const auto j=ownerTurn(s,db,pid,remove);const auto after=db.get("documents",pid);const auto steps=j.value("scopeBoundSteps").toArray();
        record("actual-remove-terminal.json",{{"job",j},{"before",before},{"after",after}});
        require(j.value("status")=="completed"&&j.value("outcomeVerified").toBool()&&steps.size()==1&&after.value("revision").toInteger()==before.value("revision").toInteger()+1,"actual deliberated single removal committed");
        const auto step=steps.first().toObject();const auto receipt=db.get("scopedWriteReceipts",j.value("id").toString()+"/"+step.value("stepId").toString());
        require(step.value("command")==QJsonObject{{"type","remove"},{"clipId",last}}&&receipt.value("beforeHash")==ScopeEvidence::snapshotHash(before)&&receipt.value("afterHash")==ScopeEvidence::snapshotHash(after)&&
            db.hasRoundEdits(pid,j.value("id").toString())&&LegacyScoped::removalResultCurrent(j.value("scopeAtSend").toObject(),step,receipt,after),"actual exact owner removal receipt");
        auto expected=before.value("clips").toArray();expected.removeLast();require(after.value("clips")==expected&&after.value("assets")==before.value("assets"),"actual protected rows and source library exact");
        const auto out=tmp.filePath("after.mp4");s.exportTo(QUrl::fromLocalFile(out));waitFor([&]{return QFileInfo(out).size()>0&&!m.exporting();},"actual two peer render");
        auto sample=[&](const QString&t){QProcess p;p.start("ffmpeg",{"-nostdin","-v","error","-ss",t,"-i",out,"-frames:v","1","-f","image2pipe","-vcodec","png","-threads","1","-"});require(p.waitForFinished(30000)&&p.exitCode()==0,"decode actual peer frame");return QImage::fromData(p.readAllStandardOutput());};
        require(colorFraction(sample("1"),false)>.85&&colorFraction(sample("4"),true)>.85,"native actual retained first/second scene order");
        const auto cap=qEnvironmentVariable("ANTCUT_OWNER_DIALOGUE_REMOVAL_CAPTURE");if(!cap.isEmpty())require(QFile::copy(out,QDir(cap).filePath("after.mp4")),"seal actual render");
        s.undoRound();require(db.get("documents",pid).value("clips")==before.value("clips"),"actual one-round undo");s.redo();require(db.get("documents",pid).value("clips")==after.value("clips"),"actual redo");
        const auto badBefore=db.get("documents",pid);const auto bad=ownerTurn(s,db,pid,"我已经想好了，移除第二个镜头，第二个镜头保持原样，不新增内容。");
        require(bad.value("status")!="completed"&&!db.hasRoundEdits(pid,bad.value("id").toString())&&ScopeEvidence::snapshotHash(badBefore)==ScopeEvidence::snapshotHash(db.get("documents",pid)),"actual contradictory held target zero write");desired=db.get("documents",pid);
    }
    {MediaEngine m;Studio s(root,&m);Store db(root);s.openProject(pid);s.resumeAfterOpen();require(db.get("documents",pid).value("clips")==desired.value("clips"),"actual cold restore no replay");}
    for(auto it=source.constBegin();it!=source.constEnd();++it)require(fileBytes(it.key())==it.value(),"actual synthetic originals untouched");
    std::cout<<"OWNER_DIALOGUE_REMOVAL_ACTUAL verified consultation, no malicious edit, finite remove/receipt/source/decoded render/undo/redo/cold\n";
}
}
int main(int argc,char**argv){QGuiApplication app(argc,argv);app.setQuitOnLastWindowClosed(false);for(auto f:{"ANTCUT_TYPED_INTENT_ENABLE","ANTCUT_STRUCTURED_INTENT_ENABLE","ANTCUT_OWNER_ROUTE_ENABLE","ANTCUT_CLAUSE_AUTHORITY_ENABLE","ANTCUT_CREATIVE_DRAFT_ENABLE","ANTCUT_TARGET_ENABLE","ANTCUT_TYPED_SESSION_ENABLE"})qputenv(f,"0");try{runOwnerDialogueRemoval();return 0;}catch(const std::exception&e){std::cerr<<"owner_dialogue_removal_actual: "<<e.what()<<"\n";return 1;}}
