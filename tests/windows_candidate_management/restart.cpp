// A parent launches two fresh processes per case, using only a new temporary library.
#include "media/mediaengine.h"
#include "studio.h"
#include <QElapsedTimer>
#include <QGuiApplication>
#include <QProcess>
#include <QTemporaryDir>
#include <QThread>
#include <cstdio>
#include <cstdlib>
#include <stdexcept>

namespace {
void check(bool ok,const char *why) { if (!ok) throw std::runtime_error(why); }
void waitFor(std::function<bool()> ready) {
    QElapsedTimer t;t.start();
    while (!ready()) {
        check(t.elapsed()<14000,"timed out waiting for durable boundary");
        QCoreApplication::processEvents(QEventLoop::AllEvents,2);
        QThread::msleep(1);
    }
}
int child(const QString &op,const QString &mode,const QString &directory) {
    MediaEngine media;Studio studio(directory,&media);Store observed(directory);
    if (op=="seed") {
        studio.newProject("冷启动验证");const auto pid=studio.projectId();
        check(!pid.isEmpty()&&studio.addCaption("保留原始字幕",0),"fixture creation failed");
        const auto original=observed.get("documents",pid);
        observed.put("qa","fixture",{{"projectId",pid},{"revision",original["revision"]},{"clips",original["clips"]}});
        check(studio.send("把当前项目移至最近删除"),"send failed");
        waitFor([&] {
            for (const auto &r:observed.list("jobs")) {
                auto job=r.toObject();const auto commands=job.value("commands").toArray();
                if (job.value("projectId")!=pid || job.value("status")!="running" ||
                    job.value("stage")!="execute" || commands.size()!=1) continue;
                const auto id=job.value("id").toString(),step=id+"/"+commands.first().toObject().value("stepId").toString();
                if (mode=="oldAck" && job.value("index").toInt()==0 && !observed.applied(step))
                    observed.markApplied(step); // historical acknowledgement without a mutation receipt
                else if ((mode=="legacyAck" || mode=="legacyNoAck") && job.value("index").toInt()==0 && !observed.applied(step)) {
                    for (const auto *field:{"localProjectCommand","localProjectRevision","localProjectAtSend","targetSnapshotRevision","targetPilotEligible",
                                           "singleTargetRevision","singleTargetOutcome","editGuardVersion"}) job.remove(field);
                    observed.put("jobs",id,job); // pre-host-authorization stored job; no synthetic scope marker
                    if (mode=="legacyAck") observed.markApplied(step);
                } else if (mode=="committed" && job.value("index").toInt()==1 && observed.applied("delta/"+pid+"/"+step)) {
                    job["index"]=0;observed.put("jobs",id,job); // crash before the index advance reached disk
                } else continue;
                std::_Exit(74); // intentional interruption, no C++/Qt teardown or DB close
            }
            return false;
        });
    } else if (op=="reopen") {
        const auto fixture=observed.get("qa","fixture");const auto pid=fixture["projectId"].toString();
        check(!pid.isEmpty(),"missing isolated fixture");studio.resumeAfterOpen();
        waitFor([&] {
            const auto list=observed.list("jobs");if (list.size()!=1) return false;
            const auto job=list.first().toObject();
            if (job["status"]!="completed" && job["status"]!="failed") return false;
            const auto saved=observed.get("documents",pid);const bool expectedWrite=mode=="committed";
            check((job["status"]=="completed")==expectedWrite,"incorrect recovered job status");
            check(expectedWrite || job["error"].toString().contains("无法核验"),"unproven legacy action not explicitly refused");
            if (mode.startsWith("legacy")) check(job["legacyUnconfirmedStep"].toBool(),"legacy retry was not blocked");
            check((!saved["trashedAt"].toString().isEmpty())==expectedWrite,"unexpected trash state");
            check(saved["revision"].toInteger()==fixture["revision"].toInteger()+int(expectedWrite),"duplicate or missing write");
            check(saved["clips"]==fixture["clips"] && saved["name"]=="冷启动验证" && job["outputPath"].toString().isEmpty(),"unexpected content/name/output");
            return true;
        });
        return 0;
    }
    return 6;
}
}
int main(int argc,char **argv) {
    QGuiApplication app(argc,argv);
    try {
        const auto args=app.arguments();
        if (args.size()==4) return child(args[1],args[2],args[3]);
        check(args.size()==1,"unexpected args");
        for (const auto *mode:{"oldAck","committed","legacyAck","legacyNoAck"}) {
            QTemporaryDir isolated;check(isolated.isValid(),"temporary library unavailable");
            for (const auto *phase:{"seed","reopen"}) {
                QProcess p;p.setProgram(app.applicationFilePath());p.setArguments({phase,mode,isolated.path()});
                p.start();check(p.waitForStarted(5000)&&p.waitForFinished(24000),"child launch/timeout");
                if (p.exitStatus()!=QProcess::NormalExit || p.exitCode()!=(QString::fromLatin1(phase)=="seed"?74:0)) {
                    std::fputs(p.readAllStandardError().constData(),stderr);throw std::runtime_error("child boundary failed");
                }
            }
            std::printf("COLD_PROJECT_RECEIPT %s\n",mode);
        }
        return 0;
    } catch (const std::exception &e) {std::fprintf(stderr,"%s\n",e.what());return 2;}
}
