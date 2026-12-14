// A current owner references a previous edit in a fresh project that has no
// earlier AI edit receipt. This independently tests the actual no-egress,
// no-write result. Keep the older request_intent provider-loop oracle intact.
#define main old_chat_routing_main
#include "chat_routing.cpp"
#undef main
#include <QCryptographicHash>
#include <QFile>
#include <iostream>
namespace {
QString sourceHash(const QString&p){QFile f(p);QCryptographicHash h(QCryptographicHash::Sha256);require(f.open(QIODevice::ReadOnly)&&h.addData(&f),"actual source SHA");return QString::fromLatin1(h.result().toHex());}
QJsonObject jobFor(Store&db,const QString&pid,const QString&prompt){for(auto v:db.list("jobs")){const auto j=v.toObject();if(j.value("projectId")==pid&&j.value("prompt")==prompt)return j;}return {};}
}
int main(int argc,char**argv){QGuiApplication app(argc,argv);app.setQuitOnLastWindowClosed(false);
    try{
        QTemporaryDir scratch;require(scratch.isValid(),"isolated media/store");
#ifdef Q_OS_WIN
        const auto encoder="libopenh264";
#else
        const auto encoder="libx264";
#endif
        const auto source=scratch.filePath("source.mp4");
        require(QProcess::execute("ffmpeg",{"-nostdin","-v","error","-f","lavfi","-i","color=blue:s=160x90:r=25:d=2","-c:v",encoder,"-threads","1","-pix_fmt","yuv420p",source})==0,"actual synthetic media");
        const auto sha=sourceHash(source);QVariantList urls;QStringList paths;
        for(int i=0;i<4;++i){const auto path=scratch.filePath(QString("shot-%1.mp4").arg(i));require(QFile::copy(source,path),"synthetic clip copy");urls.append(QUrl::fromLocalFile(path));paths.append(path);}
        const auto dir=scratch.filePath("store");MediaEngine media;Studio studio(dir,&media);Store db(dir);Endpoint endpoint;
        studio.newProject("Fresh synthetic historical locator");
        // Disable background capability discovery in this independent test.
        // The original automatic setup probe is tested and archived separately;
        // a probe must not be mistaken for the owner's actual plan request.
        require(studio.saveConnection({{"id","historical-scope"},{"name","loopback only"},{"kind","api"},{"model","fixture-local"},
            {"endpoint",endpoint.url()},{"vision",true},{"visionAuto",false},{"visionModel","fixture-local"}}),studio.error());
        studio.setActiveConnectionId("historical-scope");studio.importUrls(urls);
        awaitCondition(studio,[&]{return studio.timelineClips().size()==4&&!studio.busy();});
        QElapsedTimer settle;settle.start();while(settle.elapsed()<500){QCoreApplication::processEvents(QEventLoop::AllEvents,20);QThread::msleep(3);}
        require(endpoint.models.isEmpty()&&!endpoint.pending,"no setup probe or provider plan in deterministic independent case");
        const auto pid=studio.projectId();const auto before=db.get("documents",pid);const auto rows=before.value("clips").toArray();
        studio.setSelectedClipId(rows.first().toObject().value("id").toString());
        require(db.list("chat/"+pid).isEmpty(),"fresh project has no prior owner edit or assistant turn");
        const QString owner="就刚才那段，剪得再快一些";require(studio.send(owner),studio.error());
        awaitCondition(studio,[&]{const auto j=jobFor(db,pid,owner);return !j.isEmpty()&&QStringList{"completed","failed","cancelled","awaiting_input"}.contains(j.value("status").toString());});
        const auto job=jobFor(db,pid,owner);const auto jid=job.value("id").toString();const auto question=job.value("needsInputQuestion").toString();
        settle.restart();while(settle.elapsed()<500){QCoreApplication::processEvents(QEventLoop::AllEvents,20);QThread::msleep(3);}
        require(job.value("status")=="awaiting_input"&&job.value("stage")=="awaiting_input"&&job.value("phase")=="待补充"&&
            question==QStringLiteral("请确认上轮目标片段。")&&job.value("reply")==question&&job.value("error").toString().isEmpty()&&!studio.busy(),"actual one specific clarification");
        int replies=0;for(auto v:db.list("chat/"+pid)){const auto m=v.toObject();if(m.value("jobId")==jid&&m.value("role")=="assistant"){
            require(m.value("replyTo")==job.value("messageId")&&m.value("terminalKind")=="question"&&m.value("text")==question,"exact linked local question");++replies;}}
        require(replies==1&&db.applied("dialogue-terminal/"+jid)&&endpoint.models.isEmpty()&&!endpoint.pending&&
            !job.value("providerPlanProjected").toBool()&&job.value("analysis").toArray().isEmpty()&&job.value("commands").toArray().isEmpty()&&
            job.value("outputPath").toString().isEmpty()&&!job.value("savedTimelineEdit").toBool()&&!db.hasRoundEdits(pid,jid)&&db.get("documents",pid)==before,
            "unproven prior target never reaches provider or writes current project");
        for(const auto&p:paths)require(sourceHash(p)==sha,"original source bytes unchanged");
        std::cerr<<"REQUEST_HISTORICAL_SCOPE actual one clarification; no provider, edits, analysis, receipt or export\n";return 0;
    }catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}}
