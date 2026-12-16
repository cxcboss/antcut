// Actual scoped legacy job + loopback helper. Runtime typed OFF to ensure
// ordinary app compatibility and send-time proof, not the developer pilot.
#define main scoped_original_chat_tests
#include "chat_routing.cpp"
#undef main
#include "scopeevidence.h"
#include <QTemporaryDir>
#include <QFileInfo>
#include <QDir>
#include <QSet>
#include <QCryptographicHash>
#include <cstdlib>
#include <iostream>
namespace {
void need(bool ok,const char *why){if(!ok)throw std::runtime_error(why);}
bool waitFor(std::function<bool()> ready,int limit=22000){
 QElapsedTimer clock;clock.start();while(!ready()&&clock.elapsed()<limit){
   QCoreApplication::processEvents(QEventLoop::AllEvents,5);QThread::msleep(1);
 }return ready();
}
bool terminal(const QJsonObject &j){return QStringList{"completed","failed","cancelled","paused"}.contains(j["status"].toString());}
QString findJob(Store &db,const QString &pid,const QString &prompt){
 for(auto v:db.list("jobs")){const auto j=v.toObject();if(j["projectId"]==pid&&j["prompt"]==prompt)return j["id"].toString();}
 return {};
}
QJsonObject clipAt(const QJsonObject &d,int i){return d["clips"].toArray().at(i).toObject();}
void writeJson(const QString &p,QJsonObject value){QFile f(p);need(f.open(QIODevice::WriteOnly|QIODevice::NewOnly),"evidence exists");f.write(QJsonDocument(value).toJson(QJsonDocument::Compact));}
QJsonObject loadJson(const QString &p){QFile f(p);need(f.open(QIODevice::ReadOnly),"evidence missing");return QJsonDocument::fromJson(f.readAll()).object();}
constexpr auto request="把第2个视频静音";
struct Fixture {
    Endpoint ep;MediaEngine media;Studio studio;Store db;QString pid;QJsonObject before;
    Fixture(const QString &root,const QStringList &sources):studio(root,&media),db(root){
        need(studio.saveConnection({{"id","scope-fixture"},{"name","Local scope test"},{"kind","api"},{"model","model-alpha"},{"vision",false},{"endpoint",ep.url()}}),"setup API");
        studio.newProject("隔离真实片段");studio.setActiveConnectionId("scope-fixture");
        QVariantList urls;for(auto path:sources)urls.append(QUrl::fromLocalFile(path));
        studio.importUrls(urls);pid=studio.projectId();
        need(waitFor([&]{return db.get("documents",pid)["clips"].toArray().size()==3;}),"native sources unavailable");
        before=db.get("documents",pid);studio.setSelectedClipId(clipAt(before,0)["id"].toString());
    }
    QString start(QString prompt=request){
        studio.setActiveConnectionId("scope-fixture");
        need(studio.send(prompt),"send failed");
        QString id;need(waitFor([&]{id=findJob(db,pid,prompt);return !id.isEmpty();}),"job missing");return id;
    }
    void waitPlan(){
        const bool observed=waitFor([&]{return ep.pending!=nullptr;});
        if(!observed)for(const auto &v:db.list("jobs")){
            const auto j=v.toObject();
            std::cerr<<"SCOPE_DIAG "<<j["prompt"].toString().toStdString()<<" status="<<j["status"].toString().toStdString()
                <<" phase="<<j["phase"].toString().toStdString()<<" error="<<j["error"].toString().toStdString()<<"\n";
        }
        need(observed,"no loopback plan");
    }
    void answer(){ep.answer(0,0,R"({"reply":"模型未提交实际写入","commands":[{"type":"volume","clipId":"C2","volume":0}]})");}
    QJsonObject done(QString jid){
        need(waitFor([&]{return terminal(db.get("jobs",jid));}),"scoped job timeout");
        return db.get("jobs",jid);
    }
    void exact(const QJsonObject &after){
        need(clipAt(after,0)==clipAt(before,0)&&clipAt(after,2)==clipAt(before,2),"unrelated target changed");
        auto expected=clipAt(before,1);expected["volume"]=0;
        const auto actual=clipAt(after,1);
        need(actual==expected,"wrong scoped gain");
    }
    QJsonObject changeOutside(bool sameRevision,bool reorder=false){
        auto d=db.get("documents",pid);
        auto rows=d["clips"].toArray();
        if(reorder){auto one=rows.at(0).toObject(),two=rows.at(1).toObject();const auto sa=one.value("startMs"),sb=two.value("startMs");one["startMs"]=sb;two["startMs"]=sa;rows.replace(0,one);rows.replace(1,two);}
        else{auto target=rows.at(1).toObject();target["volume"]=.67;rows.replace(1,target);}
        d["clips"]=rows;if(!sameRevision)d["revision"]=d["revision"].toInteger()+1;
        db.saveDocument(d);return d;
    }
};
QStringList sourcePaths(const QString &folder){return {QDir(folder).filePath("a.mp4"),QDir(folder).filePath("b.mp4"),QDir(folder).filePath("c.mp4")};}
void requireBound(Fixture &f,QString jid){
 auto job=f.db.get("jobs",jid);
 need(ScopeEvidence::matches(job["scopeAtSend"].toObject(),f.pid,job["messageId"].toString(),QString::fromUtf8(request),f.before),"send-time evidence missing");
}
QString awaitAccepted(Fixture &f,QString jid){
 need(waitFor([&]{const auto j=f.db.get("jobs",jid);return !j["scopeBoundSteps"].toArray().isEmpty()||terminal(j);}),"native command did not stage");
 auto j=f.db.get("jobs",jid);
 need(j["stage"]=="execute"&&j["index"].toInt()==0&&!j["scopeBoundSteps"].toArray().isEmpty(),"scoped command did not await actual write");
 need(j["reply"].toString().isEmpty(),"unexecuted result already claimed done");
 return j["scopeBoundSteps"].toArray().first().toObject()["stepId"].toString();
}
}
int main(int argc,char **argv){
 QGuiApplication app(argc,argv);app.setQuitOnLastWindowClosed(false);
 qputenv("ANTCUT_TYPED_INTENT_ENABLE","0");
 try{
    const auto args=app.arguments();
    if(args.size()==5&&args[1]=="seed"){
        const auto root=args[2],mediaDir=args[3],mode=args[4];
        Fixture f(root,sourcePaths(mediaDir));auto jid=f.start();f.waitPlan();requireBound(f,jid);f.answer();auto sid=awaitAccepted(f,jid);
        auto j=f.db.get("jobs",jid);const auto step=jid+"/"+sid;
        // Preserve actual accepted command and old schema/marker conditions.
        if(mode=="old-ack"){f.db.markApplied(step);}
        else if(mode=="old-schema"){j.remove("scopeAtSend");j.remove("scopeBoundSteps");f.db.markApplied(step);}
        else if(mode=="saved"||mode=="saved-drift"){
            need(waitFor([&]{return f.db.applied("delta/"+f.pid+"/"+step);}),"actual saved receipt missing");
            j=f.db.get("jobs",jid);j["index"]=0; // Simulate abrupt process exit before index persistence.
            if(mode=="saved-drift")f.changeOutside(true);
        }else need(false,"bad seed mode");
        j["status"]="running";j["stage"]="execute";
        f.db.put("jobs",jid,j);f.db.put("jobHeads",jid,j);
        writeJson(QDir(root).filePath("saved-proof.json"),{{"pid",f.pid},{"jid",jid},{"sid",sid},{"expected",f.db.get("documents",f.pid)},{"mode",mode}});
        std::cout<<"cold seed "<<mode.toStdString()<<std::endl;std::_Exit(0);
    }
    if(args.size()==3&&args[1]=="resume"){
        const auto root=args[2];auto proof=loadJson(QDir(root).filePath("saved-proof.json"));
        MediaEngine media;Studio s(root,&media);Store db(root);
        auto pid=proof["pid"].toString(),jid=proof["jid"].toString(),sid=proof["sid"].toString(),mode=proof["mode"].toString();
        s.openProject(pid);s.resumeAfterOpen();
        need(db.get("jobs",jid)["status"]=="paused"&&
             ScopeEvidence::snapshotHash(db.get("documents",pid))==ScopeEvidence::snapshotHash(proof["expected"].toObject()),
             "reopen must not play back the interrupted edit");
        s.retryJob(jid);
        need(waitFor([&]{return terminal(db.get("jobs",jid));}),"cold recovery not terminal");
        const auto j=db.get("jobs",jid);
        need(ScopeEvidence::snapshotHash(db.get("documents",pid))==ScopeEvidence::snapshotHash(proof["expected"].toObject()),"cold replay changed project");
        need(j["status"]==(mode=="saved"?"completed":"failed"),"cold marker truth inconsistent");
        const auto receipt=db.get("scopedWriteReceipts",jid+"/"+sid);
        need((!receipt.isEmpty())==(mode=="saved"||mode=="saved-drift"),"cold receipt drift");
        writeJson(QDir(root).filePath("resume-proof.json"),{{"mode",mode},{"status",j["status"]},{"error",j["error"]},{"projectUnchanged",true}});
        return 0;
    }
    QTemporaryDir area;need(area.isValid(),"isolated scratch");
    QDir dir(area.path());const auto mediaDir=dir.filePath("media");QDir().mkpath(mediaDir);
#ifdef Q_OS_WIN
    constexpr auto encoder="libopenh264";
#else
    constexpr auto encoder="libx264";
#endif
    auto paths=sourcePaths(mediaDir);
    for(int i=0;i<paths.size();++i){
        need(QProcess::execute("ffmpeg",{"-nostdin","-v","error","-f","lavfi","-i",QString("color=%1:s=160x90:r=25:d=3").arg(QStringList{"red","blue","green"}.at(i)),
          "-f","lavfi","-i",QString("sine=frequency=%1:sample_rate=48000:duration=3").arg(300+100*i),
          "-c:v",encoder,"-pix_fmt","yuv420p","-c:a","aac","-t","3",paths.at(i)})==0,"synthetic video unavailable");
    }
    QJsonArray report;
    auto startFixture=[&](QString name){const auto p=dir.filePath(name);QDir().mkpath(p);return p;};
    if(args.contains("--stale-read-queue")){
        // This independent mode tests the stricter current read certificate
        // without changing the original W7-era gate or accepting a false
        // successful answer after an actual snapshot change.
        const auto sha=[](const QString&path){
            QFile file(path);need(file.open(QIODevice::ReadOnly),"synthetic source unavailable for hash");
            QCryptographicHash h(QCryptographicHash::Sha256);need(h.addData(&file),"synthetic source hash");return h.result();
        };
        QMap<QString,QByteArray> sourceProof;
        for(const auto &path:paths)sourceProof[path]=sha(path);
        {
            Fixture f(startFixture("stale-read-queue"),paths);
            const QString query="请问这个项目有几个视频？";
            const auto first=f.start(query);f.waitPlan();
            need(f.ep.models.size()==1&&f.ep.lastPlan.value("prompt")==query&&
                f.ep.lastPlan.value("requiresTimelineEdit")==false&&f.ep.imageCount==0,
                "actual stale read must dispatch only its bounded observation");
            need(f.studio.send(QString::fromUtf8(request)),"queue scoped mutation behind actual read");
            const auto changed=f.changeOutside(false,true);
            need(changed["revision"].toInteger()==f.before["revision"].toInteger()+1&&
                ScopeEvidence::snapshotHash(changed)!=ScopeEvidence::snapshotHash(f.before),
                "fixture requires independently observed manual reorder");
            f.ep.answer(0,0,R"({"reply":"有三个视频","commands":[]})");
            const auto readTerminal=[&]{const auto j=f.db.get("jobs",first);return terminal(j)||j["status"]=="awaiting_input";};
            need(waitFor(readTerminal),"stale read certificate no terminal");
            const auto read=f.db.get("jobs",first);
            std::cerr<<"STALE_READ_QUEUE read="<<read["status"].toString().toStdString()
                <<" stage="<<read["stage"].toString().toStdString()<<" error="<<read["error"].toString().toStdString()<<std::endl;
            need(read["status"]=="awaiting_input"&&read["stage"]=="awaiting_input"&&
                read["outcomeNotVerified"].toBool()&&!read["outcomePartial"].toBool()&&
                !read["dialogueVerified"].toBool()&&!read["savedTimelineEdit"].toBool()&&
                read["commands"].toArray().isEmpty()&&!f.db.hasRoundEdits(f.pid,first)&&
                f.db.applied("dialogue-terminal/"+first),"stale read must be durable honest clarification/zero write");
            QString second;
            need(waitFor([&]{second=findJob(f.db,f.pid,QString::fromUtf8(request));return
                !second.isEmpty()&&(terminal(f.db.get("jobs",second))||f.db.get("jobs",second)["status"]=="awaiting_input");}),
                "queued stale mutation did not terminate");
            const auto stopped=f.db.get("jobs",second);
            std::cerr<<"STALE_READ_QUEUE edit="<<stopped["status"].toString().toStdString()
                <<" stage="<<stopped["stage"].toString().toStdString()<<" error="<<stopped["error"].toString().toStdString()
                <<" posts="<<f.ep.models.size()<<std::endl;
            need(stopped["status"]=="failed"&&!f.db.hasRoundEdits(f.pid,second)&&
                stopped["scopeBoundSteps"].toArray().isEmpty()&&f.ep.models.size()==1&&!f.ep.pending&&
                f.db.get("documents",f.pid)==changed,
                "stale queued mutation must fail, no new POST/receipt/write; preserve exact manual reorder");
        }
        {
            Fixture f(startFixture("positive-after-stale-read"),paths);
            auto jid=f.start();f.waitPlan();requireBound(f,jid);f.answer();auto sid=awaitAccepted(f,jid);auto result=f.done(jid);
            need(result["status"]=="completed","valid scoped control after stale read failed");
            auto after=f.db.get("documents",f.pid);f.exact(after);
            auto receipt=f.db.get("scopedWriteReceipts",jid+"/"+sid);
            need(receipt["beforeHash"]==ScopeEvidence::snapshotHash(f.before)&&receipt["afterHash"]==ScopeEvidence::snapshotHash(after)&&
                f.db.applied("delta/"+f.pid+"/"+jid+"/"+sid)&&f.db.hasRoundEdits(f.pid,jid),"valid scoped control real receipt");
            f.studio.undo();need(f.db.get("documents",f.pid)["clips"]==f.before["clips"],"positive scoped control undo");
            std::cerr<<"STALE_READ_QUEUE positive="<<result["status"].toString().toStdString()
                <<" posts="<<f.ep.models.size()<<" actual_receipt=1 undo=1"<<std::endl;
        }
        for(auto it=sourceProof.cbegin();it!=sourceProof.cend();++it)
            need(sha(it.key())==it.value(),"source bytes changed in stale-read/positive-scope controls");
        std::cout<<"STALE_READ_QUEUE verified zero stale writes and real valid scoped control; source bytes unchanged"<<std::endl;
        return 0;
    }
    {
        Fixture f(startFixture("valid"),paths);auto jid=f.start();f.waitPlan();requireBound(f,jid);f.answer();auto sid=awaitAccepted(f,jid);auto result=f.done(jid);
        need(result["status"]=="completed","valid scoped legacy command failed");auto after=f.db.get("documents",f.pid);f.exact(after);
        auto receipt=f.db.get("scopedWriteReceipts",jid+"/"+sid);
        need(receipt["beforeHash"]==ScopeEvidence::snapshotHash(f.before)&&receipt["afterHash"]==ScopeEvidence::snapshotHash(after)&&f.db.applied("delta/"+f.pid+"/"+jid+"/"+sid),"atomic native scoped receipt absent");
        f.studio.undo();need(f.db.get("documents",f.pid)["clips"]==f.before["clips"],"undo mismatch");
        report.append(QJsonObject{{"mode","valid"},{"status","completed"},{"actualReceipt",true}});
    }
    {
        Fixture f(startFixture("late"),paths);auto jid=f.start();f.waitPlan();requireBound(f,jid);const auto changed=f.changeOutside(true);f.answer();const auto result=f.done(jid);
        need(result["status"]=="failed"&&f.db.get("documents",f.pid)==changed,"provider late same-revision write");
        report.append(QJsonObject{{"mode","late_same_revision"},{"status",result["status"]},{"projectUnchanged",true}});
    }
    {
        Fixture f(startFixture("execute"),paths);auto jid=f.start();f.waitPlan();f.answer();auto sid=awaitAccepted(f,jid);const auto changed=f.changeOutside(false);const auto result=f.done(jid);
        need(result["status"]=="failed"&&f.db.get("documents",f.pid)==changed&&!f.db.applied("delta/"+f.pid+"/"+jid+"/"+sid),"precommit drift wrote");
        report.append(QJsonObject{{"mode","postaccept_revision"},{"status",result["status"]},{"projectUnchanged",true}});
    }
    {
        Fixture f(startFixture("queued"),paths);const auto first=f.start("请问这个项目有几个视频？");f.waitPlan();
        need(f.studio.send(QString::fromUtf8(request)),"queue second scope");const auto changed=f.changeOutside(false,true);
        f.ep.answer(0,0,R"({"reply":"有三个视频","commands":[]})");
        need(waitFor([&]{return f.db.get("jobs",first)["status"]=="awaiting_input";}),
             "read invalidated by reorder should ask for clarification");
        QString second;need(waitFor([&]{second=findJob(f.db,f.pid,QString::fromUtf8(request));return !second.isEmpty()&&terminal(f.db.get("jobs",second));}),"queued stale request did not stop");
        need(f.db.get("jobs",second)["status"]=="failed"&&f.db.get("documents",f.pid)==changed&&f.ep.models.size()==1,"queued stale request rebound or queried model");
        report.append(QJsonObject{{"mode","queued_reorder"},{"status","failed"},{"onlyFirstProvider",true}});
    }
    {
        Fixture f(startFixture("relative"),paths);
        auto jid=f.start("第一段太长了，节奏快一点");f.waitPlan();
        f.ep.answer(0,0,R"({"reply":"候选缩短","commands":[{"type":"trim","clipId":"C1","inMs":0,"durationMs":2000}]})");
        const auto first=f.done(jid);
        need(first["status"]=="completed"&&first["scopeReferenceAnchor"].isObject(),"directional trim did not save verified anchor");
        const auto firstDoc=f.db.get("documents",f.pid);
        const auto aid=clipAt(firstDoc,0)["id"].toString(),bid=clipAt(firstDoc,1)["id"].toString();
        need(clipAt(firstDoc,0)["durationMs"]==2000&&clipAt(firstDoc,1)==clipAt(f.before,1),"first directional range wrong");
        // A real user edits a different clip after the first AI turn,
        // then selects that other clip. Explicit historic continuation
        // must bind the verified original target, not current selection.
        f.studio.perform("volume",{{"clipId",bid},{"volume",.67}});
        f.studio.setSelectedClipId(bid);
        const auto afterManual=f.db.get("documents",f.pid);
        auto follow=f.start("再短一点，保留其他片段");f.waitPlan();
        f.ep.answer(0,0,R"({"reply":"候选继续","commands":[{"type":"trim","clipId":"C1","inMs":0,"durationMs":1500}]})");
        const auto second=f.done(follow),after=f.db.get("documents",f.pid);
        need(second["status"]=="completed"&&clipAt(after,0)["id"]==aid&&clipAt(after,0)["durationMs"]==1500&&
            clipAt(after,1)==clipAt(afterManual,1),"verified continuation changed wrong target or manual edit");
        // If the referenced clip itself was changed after the prior proof,
        // the next relative instruction may not silently rebind it.
        f.studio.perform("trim",{{"clipId",aid},{"inMs",0},{"durationMs",1300}});
        const auto changed=f.db.get("documents",f.pid);
        const auto calls=f.ep.models.size();
        auto stale=f.start("再短一些");
        need(waitFor([&]{return f.ep.pending||f.db.get("jobs",stale)["status"]=="awaiting_input";}),
             "stale anchor should ask which clip to edit");
        need(!f.ep.pending&&f.ep.models.size()==calls&&f.db.get("documents",f.pid)==changed&&
             !f.db.hasRoundEdits(f.pid,stale),"stale historical row was rebound or sent to the provider");
        report.append(QJsonObject{{"mode","directional_verified_followup"},{"status","completed_then_stale_refused"},{"manualUnrelatedPreserved",true}});
    }
    for(auto mode:QStringList{"old-schema","old-ack","saved","saved-drift"}){
        const auto root=startFixture(mode);
        QProcess seed;seed.start(app.applicationFilePath(),{"seed",root,mediaDir,mode});
        need(seed.waitForFinished(45000)&&seed.exitCode()==0,"cold seed failed");
        QProcess resume;resume.start(app.applicationFilePath(),{"resume",root});
        const bool completed=resume.waitForFinished(45000)&&resume.exitCode()==0;
        if(!completed)std::cerr<<"cold "<<mode.toStdString()<<": "<<resume.readAllStandardError().constData()<<std::endl;
        need(completed,"cold resume failed");report.append(loadJson(QDir(root).filePath("resume-proof.json")));
    }
    std::cout<<QJsonDocument(report).toJson(QJsonDocument::Indented).toStdString()<<std::flush;
    return 0;
 }catch(const std::exception &e){std::cerr<<e.what()<<std::endl;return 1;}
}
