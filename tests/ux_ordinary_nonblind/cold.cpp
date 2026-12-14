// Explicit second process: verify only a completed isolated nonblind
// operator run. Never open a user library or reconstruct a lost permit.
#define main ordinary_nonblind_cold_existing_main
#include "../source_understanding_host_actual.cpp"
#undef main
#include "bridge.h"
#include "sourceunderstandingplanproof.h"
#include <QSettings>
namespace N=NonblindOrdinary;
namespace S=SourceUnderstandingPlanProof;
namespace {
QJsonObject read(const QString&path,qint64 cap){
    QFileInfo info(path);if(!info.isFile()||info.isSymLink()||info.canonicalFilePath()!=path||info.size()>cap)return {};
    QFile f(path);return f.open(QIODevice::ReadOnly)?N::object(f.read(cap+1)):QJsonObject{};
}
}
int main(int argc,char**argv){
    qunsetenv("ANTCUT_SOURCE_UNDERSTANDING_CAPTURE");
    QGuiApplication app(argc,argv);app.setQuitOnLastWindowClosed(false);
    const auto root=N::safeRoot(false);
    if(root.isEmpty())return 1;
    QJsonObject evidence{{"marker","antcut-ordinary-nonblind-cold-v1"}};
    bool ok=false;
    try{
        const auto fixture=read(root+"/operator/fixture.json",16*1024*1024);
        const auto final=read(root+"/operator/final.json",64*1024*1024);
        require(fixture.value("marker")=="antcut-ordinary-nonblind-v1"&&final.value("marker")=="antcut-ordinary-nonblind-final-v1"&&
            final.value("integrity")==true,"actual isolated recorded journey is required");
        const auto pid=fixture.value("projectId").toString(),lib=root+"/operator/library";
        const auto expected=final.value("finalDocument").toObject(),head=final.value("finalHead").toObject();
        require(!pid.isEmpty()&&expected.value("id")==pid&&QFileInfo(lib).canonicalFilePath()==lib&&
            !QFileInfo(lib).isSymLink()&&QFileInfo(lib+"/library.sqlite3").isFile()&&!QFileInfo(lib+"/library.sqlite3").isSymLink(),"isolated known project/library");
        QStringList paths,hashes;
        const auto sources=fixture.value("sources").toArray();
        require(sources.size()==3&&expected.value("assets").toArray().size()==3,"exact generated three sources");
        for(qsizetype i=0;i<sources.size();++i){
            const auto row=sources.at(i).toObject();const auto name=QString("source-%1.mp4").arg(i+1,2,10,QChar('0'));
            const auto path=root+"/operator/media/"+name,digest=row.value("sha256").toString();
            require(row.value("file")==name&&QFileInfo(path).canonicalFilePath()==path&&!QFileInfo(path).isSymLink()&&
                SourceUnderstandingCatalog::fingerprint(digest)&&sha(path)==digest,"exact original synthetic source");
            paths.append(path);hashes.append(digest);
        }
        for(auto v:expected.value("assets").toArray()){
            const auto a=v.toObject();const auto path=a.value("path").toString();
            require(paths.contains(path)&&a.value("contentId")==hashes.at(paths.indexOf(path)),"no arbitrary source in fixture");
        }
        if(final.value("nativeSaved")==true){
            const auto exportPath=root+"/operator/media/native-output.mp4";
            require(QFileInfo(exportPath).canonicalFilePath()==exportPath&&!QFileInfo(exportPath).isSymLink()&&
                sha(exportPath)==final.value("explicitExport").toObject().value("sha256").toString(),"actual explicit diagnostic output protected");
        }
        {
            // Check the isolated fixture before opening any Studio in the
            // second process. Reject unexpected projects, source routes,
            // active work or credentials rather than touching arbitrary data.
            Store check(lib,Store::Access::ReadOnly);
            require(check.list("documents").size()==1&&check.list("projects").size()==1&&
                check.get("documents",pid)==expected&&check.get("projects",pid)==head,"exact isolated single project");
            for(auto v:check.list("jobs")){
                const auto j=v.toObject();
                require(j.value("projectId")==pid&&terminal(j),"no active or foreign jobs in cold fixture");
            }
            for(auto v:check.list("connections")){
                const auto c=v.toObject();const auto id=c.value("id").toString();
                if(id=="local"||id=="codex-official"){require(c.value("builtIn")==true,"only stock local connections");continue;}
                const QUrl endpoint(c.value("endpoint").toString());
                require(QStringList{"nonblind-vision","nonblind-planner"}.contains(id)&&c.value("kind")=="api"&&
                    !c.value("hasKey").toBool()&&c.value("authMode")!="official"&&endpoint.scheme()=="http"&&
                    endpoint.host()=="127.0.0.1"&&endpoint.userInfo().isEmpty()&&!endpoint.hasQuery()&&!endpoint.hasFragment(),
                    "only isolated loopback connection configurations");
            }
        }
        // Identical explicit qualification dependency profile, never a
        // production setting, and no provider listener/candidate process.
        for(auto key:{"ANTCUT_RECOGNIZED_CREATIVE_DELEGATION_ENABLE","ANTCUT_PROMPT_CREATIVE_INTERPRETATION_ENABLE",
            "ANTCUT_SOURCE_UNDERSTANDING_RECOGNIZE_COMPOSE_ENABLE"})qunsetenv(key);
        for(auto key:{"ANTCUT_ORDINARY_WHOLE_SUBMIT_ENABLE","ANTCUT_ORDINARY_WHOLE_ADMISSION_ENABLE",
            "ANTCUT_SOURCE_UNDERSTANDING_ENABLE","ANTCUT_SOURCE_AUDIO_CACHE_ENABLE","ANTCUT_SOURCE_UNDERSTANDING_PLAN_ENABLE",
            "ANTCUT_RECOGNIZED_WHOLE_VISUAL_ROUTE_ENABLE","ANTCUT_RECOGNIZED_CREATIVE_TRANSPORT_ENABLE",
            "ANTCUT_RECOGNIZED_CREATIVE_NATIVE_QUALIFICATION_ENABLE"})qputenv(key,"1");
        QCoreApplication::setOrganizationName("AntCutOrdinaryNonblindFixture");QCoreApplication::setApplicationName("ordinary-nonblind-cold");
        QSettings::setDefaultFormat(QSettings::IniFormat);QSettings::setPath(QSettings::IniFormat,QSettings::UserScope,root+"/operator/settings");
        MediaEngine media;Studio studio(lib,&media);Store db(lib);
        require(db.get("documents",pid)==expected&&db.get("projects",pid)==head&&
            db.history(pid)==final.value("finalHistory").toArray()&&db.list("jobs")==final.value("finalJobs").toArray()&&
            db.list("chat/"+pid)==final.value("finalChat").toArray()&&db.list(S::ordinarySubmitSpace)==final.value("finalOrdinaryLatches").toArray(),
            "cold construction must preserve exact final native evidence");
        const auto prior=expected.value("openedAt").toString();
        QElapsedTimer clock;clock.start();while(nowISO()==prior&&clock.elapsed()<1000)QThread::msleep(1);
        require(nowISO()!=prior&&!prior.isEmpty(),"bounded fixture timestamp advance");
        studio.openProject(pid);
        const auto actual=db.get("documents",pid),actualHead=db.get("projects",pid);
        auto docExpected=expected,headExpected=head;
        docExpected["openedAt"]=actual.value("openedAt");headExpected["openedAt"]=actual.value("openedAt");
        require(actual==docExpected&&actualHead==headExpected&&actual.value("openedAt")!=prior&&
            !actual.value("openedAt").toString().isEmpty(),"only actual openedAt bookkeeping may change");
        studio.resumeAfterOpen();
        QElapsedTimer settle;settle.start();while(settle.elapsed()<700){QCoreApplication::processEvents(QEventLoop::AllEvents,20);QThread::msleep(4);}
        require(db.get("documents",pid)==actual&&db.get("projects",pid)==actualHead&&db.history(pid)==final.value("finalHistory").toArray()&&
            db.list("jobs")==final.value("finalJobs").toArray()&&db.list("chat/"+pid)==final.value("finalChat").toArray()&&
            db.list(S::ordinarySubmitSpace)==final.value("finalOrdinaryLatches").toArray()&&!studio.busy(),
            "cold terminal state cannot write/replay/recreate a permit");
        for(qsizetype i=0;i<paths.size();++i)require(sha(paths.at(i))==hashes.at(i),"cold source bytes unchanged");
        evidence["document"]=db.get("documents",pid);evidence["openedAtBefore"]=prior;evidence["openedAtAfter"]=actual.value("openedAt");
        evidence["history"]=db.history(pid);evidence["jobs"]=db.list("jobs");evidence["noReplayStateChange"]=true;
        // No listener was started in this process; state equality is the
        // verified cold claim, not measurement of external wire traffic.
        ok=true;
    }catch(const std::exception&e){evidence["failure"]=QString::fromUtf8(e.what());}
    evidence["integrity"]=ok;
    try{N::saveJson(root+"/operator/cold.json",evidence);}catch(...){return 1;}
    return ok?0:1;
}
