#include "common.h"
#include "studio.h"
#include "core/store.h"
#include "core/edits.h"
#include "scopeevidence.h"
#include "providerrequest.h"
#include "media/mediaengine.h"
#include <QGuiApplication>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QTemporaryDir>
#include <QProcess>
#include <QFile>
#include <QCryptographicHash>
#include <QThread>
#include <QTimer>
#include <QImage>
#include <QUuid>
#include <functional>
#include <cstdio>
#include <cstdlib>
#include <cmath>
namespace {
constexpr auto gate="ANTCUT_FINITE_ARTIFACT_ENABLE";
void waitFor(const std::function<bool()>&ready,const QString&label,int ms=15000){
    QElapsedTimer t;t.start();while(!ready()&&t.elapsed()<ms){QCoreApplication::processEvents(QEventLoop::AllEvents,10);QThread::msleep(2);}
    require(ready(),"timeout "+label);
}
QString sha(const QString&p){QFile f(p);require(f.open(QIODevice::ReadOnly),"source exists");QCryptographicHash h(QCryptographicHash::Sha256);require(h.addData(&f),"actual source SHA");return QString::fromLatin1(h.result().toHex());}
void record(const QString&p,const QJsonObject&o){QFile f(p);require(f.open(QIODevice::WriteOnly|QIODevice::Truncate),"capture");const auto b=QJsonDocument(o).toJson(QJsonDocument::Indented);require(f.write(b)==b.size(),"capture bytes");}
bool terminal(const QJsonObject&j){return QStringList{"completed","failed","cancelled","awaiting_input","paused"}.contains(j.value("status").toString());}
QSet<QString> jobIds(const Store&db){QSet<QString> ids;for(auto v:db.list("jobs"))ids.insert(v.toObject().value("id").toString());return ids;}
QJsonObject jobFor(const Store&db,const QString&pid,const QString&owner,const QSet<QString>&old){
    QJsonObject found;for(auto v:db.list("jobs")){const auto j=v.toObject();if(j.value("projectId")==pid&&j.value("prompt")==owner&&!old.contains(j.value("id").toString())){require(found.isEmpty(),"multiple owner jobs");found=j;}}return found;
}
QString makeVideo(const QString&root,const QString&name,const QString&color,int frequency){
    const auto p=root+"/"+name;
#ifdef Q_OS_WIN
    constexpr auto encoder="libopenh264";
#else
    constexpr auto encoder="libx264";
#endif
    require(QProcess::execute("ffmpeg",{"-nostdin","-v","error","-y","-f","lavfi","-i","color="+color+":s=320x180:r=25:d=3",
        "-f","lavfi","-i",QString("sine=frequency=%1:sample_rate=48000:duration=3").arg(frequency),
        "-t","3","-threads","1","-c:v",encoder,"-pix_fmt","yuv420p","-c:a","aac",p})==0,"actual AV fixture");return p;
}
QByteArray decode(const QString&p,const QStringList&args){QProcess x;QStringList c{"-nostdin","-v","error","-i",p};c.append(args);x.start("ffmpeg",c);require(x.waitForFinished(30000)&&x.exitCode()==0,"actual decode "+QString::fromUtf8(x.readAllStandardError()));return x.readAllStandardOutput();}
QJsonObject plain(QJsonObject o){for(auto k:{"revision","updatedAt","openedAt"})o.remove(k);return o;}
QJsonObject beforeFixture(Studio&s,Store&db,const QString&a,const QString&b,const QString&title){
    s.newProject(title);const auto pid=s.projectId();s.selectChatConnection("local",false);s.setActiveStyleId("none");
    s.importUrls({QUrl::fromLocalFile(a),QUrl::fromLocalFile(b)});
    waitFor([&]{return db.get("documents",pid).value("clips").toArray().size()==2&&!s.busy();},"native two video import");
    s.perform("subtitle",{{"text","原有字幕 42"},{"startMs",300},{"durationMs",900}});
    const auto before=db.get("documents",pid);require(before.value("clips").toArray().size()==3,"native old caption");
    return before;
}
void settle(int ms=180){QElapsedTimer t;t.start();while(t.elapsed()<ms){QCoreApplication::processEvents(QEventLoop::AllEvents,10);QThread::msleep(2);}}
QJsonObject readRecord(const QString&p){QFile f(p);require(f.open(QIODevice::ReadOnly),"read capture");const auto d=QJsonDocument::fromJson(f.readAll());require(d.isObject(),"capture object");return d.object();}
const QString coldPrompt="在当前时间线第2秒到第3秒新增一条文字标签「冷启动不可重放」。";
void flags(){
    for(auto f:{"ANTCUT_TYPED_INTENT_ENABLE","ANTCUT_STRUCTURED_INTENT_ENABLE","ANTCUT_OWNER_ROUTE_ENABLE","ANTCUT_CLAUSE_AUTHORITY_ENABLE","ANTCUT_CREATIVE_DRAFT_ENABLE","ANTCUT_TARGET_ENABLE","ANTCUT_TYPED_SESSION_ENABLE"})qputenv(f,"0");
    qputenv("QT_QPA_PLATFORM","offscreen");qputenv("QT_QUICK_BACKEND","software");
}
QJsonObject checkAdded(const QJsonObject&before,const QJsonObject&after,const QString&title,qint64 start,qint64 duration){
    auto rows=after.value("clips").toArray();const auto old=before.value("clips").toArray();
    require(rows.size()==old.size()+1,"exactly one new native row");
    const auto added=rows.takeAt(rows.size()-1).toObject();
    require(rows==old,"all old rows exact order and fields");
    const auto id=added.value("id").toString();require(!id.isEmpty(),"actual native ID");
    for(auto row:old)require(row.toObject().value("id")!=id,"new ID unique");
    const QJsonObject expected{{"id",id},{"assetId",""},{"track","sticker"},{"startMs",start},{"inMs",0},{"durationMs",duration},{"volume",1.0},
        {"stickerId","generated"},{"graphic",QJsonObject{{"kind","label"},{"title",title},{"detail",""}}},{"stickerY",0.73}};
    require(added==expected,"only canonical generated label fields");
    auto n=after;n["clips"]=rows;require(plain(n)==plain(before),"all peer assets/project fields exact");
    return added;
}
QJsonObject receipt(const Store&db,const QJsonObject&j,const QJsonObject&before,const QJsonObject&after,const QJsonObject&added){
    const auto pid=before.value("id").toString(),jid=j.value("id").toString();const auto commands=j.value("commands").toArray();
    require(commands.size()==1&&j.value("outcomeVerified")==true,"one actual native command/verified terminal");
    const auto cmd=commands.first().toObject();const auto sid=cmd.value("stepId").toString(),key=jid+"/"+sid;
    const auto r=db.get("finiteArtifactReceipts",key);const auto history=db.history(pid,1,false),entries=db.undoEntries(pid,false,false);
    require(!sid.isEmpty()&&cmd.value("type")=="createGraphic"&&db.applied(key)&&db.applied("delta/"+pid+"/"+key)&&
        db.hasSingleActiveAIRoundEdit(pid,jid)&&history.size()==1&&entries.size()==1,"real one AI edit/applied/native patch");
    const auto patch=entries.first().toObject().value("patch").toArray();
    require(r.value("version")==1&&r.value("projectId")==pid&&r.value("jobId")==jid&&r.value("stepId")==sid&&
        r.value("rowId")==added.value("id")&&r.value("rowHash")==ScopeEvidence::snapshotHash(added)&&
        r.value("beforeRevision")==before.value("revision")&&r.value("afterRevision")==after.value("revision")&&
        r.value("beforeHash")==ScopeEvidence::snapshotHash(before)&&r.value("afterHash")==ScopeEvidence::snapshotHash(after)&&
        r.value("seq")==history.first().toObject().value("seq")&&r.value("seq")==entries.first().toObject().value("seq")&&
        r.value("patchHash")==ScopeEvidence::snapshotHash(QJsonObject{{"patch",patch}})&&patch==Edit::diff(before,after),
        "actual atomic receipt/seq/patch exact");
    ProviderRequest::Context context;context.job=j;context.document=after;context.ownerProjectVerified=true;
    const auto outbound=ProviderRequest::project({{"prompt",j.value("prompt")},{"project",after}},context);
    require(!outbound&&!outbound.error.isEmpty()&&outbound.envelope.isEmpty(),"local certificate cannot enter any provider request");
    return r;
}
void runChild(const QStringList&args){
    QProcess p;p.setProcessChannelMode(QProcess::MergedChannels);p.start(QCoreApplication::applicationFilePath(),args);
    require(p.waitForStarted(5000)&&p.waitForFinished(45000)&&p.exitStatus()==QProcess::NormalExit&&p.exitCode()==0,
        "actual child "+args.join(' ')+" "+QString::fromUtf8(p.readAll()));
}
void coldSeed(const QString&root,const QString&a,const QString&b){
    qputenv(gate,"1");require(!QFileInfo::exists(root)&&QDir().mkpath(root),"fresh cold fixture");
    MediaEngine m;Studio s(root+"/library",&m);Store db(root+"/library");
    const auto before=beforeFixture(s,db,a,b,"cold interrupted before native write");const auto pid=s.projectId();const auto old=jobIds(db);
    const auto history=db.history(pid,80,true),receipts=db.list("finiteArtifactReceipts");
    QObject::connect(&s,&Studio::jobsChanged,&s,[&]{
        const auto j=jobFor(db,pid,coldPrompt,old);
        if(j.value("stage")!="finite_artifact_execute"||j.value("status")!="running")return;
        require(j.value("commands").toArray().size()==1&&j.value("finiteArtifactAtSend").toObject().value("state")=="bound",
            "durable bound native step before crash");
        require(db.get("documents",pid)==before&&db.history(pid,80,true)==history&&db.list("finiteArtifactReceipts")==receipts,
            "cold seed no native write");
        record(root+"/cold-seed.json",{{"before",before},{"job",j},{"history",history},{"receipts",receipts},{"sourceA",sha(a)},{"sourceB",sha(b)}});
        std::_Exit(0); // Actual whole process exits before the one-shot native edit.
    });
    require(s.send(coldPrompt),"cold send");settle(12000);require(false,"never reached real pre-write crash point");
}
void coldCheck(const QString&root,const QString&a,const QString&b){
    qputenv(gate,"1");const auto seed=readRecord(root+"/cold-seed.json"),before=seed.value("before").toObject(),job=seed.value("job").toObject();
    const auto pid=before.value("id").toString(),jid=job.value("id").toString();
    MediaEngine m;Studio s(root+"/library",&m);Store db(root+"/library");s.openProject(pid);s.resumeAfterOpen();
    waitFor([&]{return terminal(db.get("jobs",jid));},"actual cold interrupted terminal");
    auto afterJob=db.get("jobs",jid);
    require(afterJob.value("status")!="completed","cold permit cannot be restored");
    s.retryJob(jid);settle(250);afterJob=db.get("jobs",jid);
    const auto after=db.get("documents",pid);
    require(terminal(afterJob)&&afterJob.value("status")!="completed"&&!afterJob.value("outcomeVerified").toBool()&&
        ScopeEvidence::snapshotHash(after)==ScopeEvidence::snapshotHash(before)&&
        db.history(pid,80,true)==seed.value("history")&&db.list("finiteArtifactReceipts")==seed.value("receipts")&&
        !db.hasRoundEdits(pid,jid)&&sha(a)==seed.value("sourceA")&&sha(b)==seed.value("sourceB"),"cold/retry no write");
    record(root+"/cold-check.json",{{"before",seed},{"job",afterJob},{"after",after}});
}
}
int main(int argc,char**argv){
    flags();QGuiApplication app(argc,argv);app.setQuitOnLastWindowClosed(false);
    try{
        if(app.arguments().size()==5&&app.arguments().at(1)=="--cold-seed"){coldSeed(app.arguments().at(2),app.arguments().at(3),app.arguments().at(4));return 0;}
        if(app.arguments().size()==5&&app.arguments().at(1)=="--cold-check"){coldCheck(app.arguments().at(2),app.arguments().at(3),app.arguments().at(4));return 0;}
        require(app.arguments().size()<=3,"usage: finite_artifact_actual [new synthetic directory] [--baseline]");
        const auto root=app.arguments().size()>1?QDir::cleanPath(app.arguments().at(1)):QDir::temp().filePath("antcut-artifact-"+QUuid::createUuid().toString(QUuid::WithoutBraces));
        require(QDir::isAbsolutePath(root)&&!QFileInfo::exists(root)&&QDir().mkpath(root),"new isolated fixture");
        const bool baseline=app.arguments().contains("--baseline");
        qputenv(gate,"1"); // old actual baseline does not implement this gate
        const auto a=makeVideo(root,"source-orange.mp4","orange",360),b=makeVideo(root,"source-blue.mp4","blue",730);
        const auto ha=sha(a),hb=sha(b),lib=root+"/library";QString pid;QJsonObject saved;
        {MediaEngine m;Studio s(lib,&m);Store db(lib);
        auto before=beforeFixture(s,db,a,b,"independent artifact native");pid=before.value("id").toString();
        const QString owner="请在当前时间线末尾一秒半添加一个文字标签「演示已完成」，保留原画面、字幕和音轨，不导出。";
        // Exact new fixture intentionally expects legitimate owner success on
        // the old frozen actual core: preserve the original red before repair.
        const auto old=jobIds(db);require(s.send(owner),s.error());
        waitFor([&]{return terminal(jobFor(db,pid,owner,old));},"exact literal owner terminal");
        auto j=jobFor(db,pid,owner,old),after=db.get("documents",pid);
        record(root+"/initial-native.json",{{"owner",owner},{"before",before},{"after",after},{"job",j},{"sourceA",ha},{"sourceB",hb}});
        require(j.value("status")=="completed"&&after.value("revision").toInteger()==before.value("revision").toInteger()+1,
            "authorized native artifact did not actually complete: "+j.value("status").toString()+" "+j.value("error").toString());
        auto added=checkAdded(before,after,"演示已完成",4500,1500);
        auto r=receipt(db,j,before,after,added);
        record(root+"/initial-native.json",{{"owner",owner},{"before",before},{"after",after},{"job",j},{"receipt",r},{"sourceA",ha},{"sourceB",hb}});
        require(sha(a)==ha&&sha(b)==hb,"original source bytes exact");
        s.undoRound();require(db.get("documents",pid).value("clips")==before.value("clips"),"actual round undo");

        // Remaining pre-committed acceptance controls. They are not used
        // to alter the initial old baseline outcome.
        if(baseline)return 0;
        auto run=[&](const QString&name,const QString&prompt,bool positive,QString title={},qint64 start=0,qint64 dur=0,const std::function<void()>&intervene={}){
            const auto pre=db.get("documents",pid);const auto oldJobs=jobIds(db);const auto oldHistory=db.history(pid,80,true),oldReceipts=db.list("finiteArtifactReceipts");
            require(s.send(prompt),"native send "+name+" "+s.error());if(intervene)intervene();
            waitFor([&]{return terminal(jobFor(db,pid,prompt,oldJobs));},"terminal "+name);
            auto job=jobFor(db,pid,prompt,oldJobs),post=db.get("documents",pid);
            QJsonObject out{{"name",name},{"prompt",prompt},{"before",pre},{"after",post},{"job",job}};record(root+"/"+name+".json",out);
            if(positive){
                require(job.value("status")=="completed"&&post.value("revision").toInteger()==pre.value("revision").toInteger()+1,"positive "+name);
                const auto row=checkAdded(pre,post,title,start,dur);out["receipt"]=receipt(db,job,pre,post,row);
                require(job.value("sourceStudy")==false&&job.value("wantsExport")==false&&job.value("analysis").toArray().isEmpty(),"no source/provider/export");
                s.undoRound();require(db.get("documents",pid).value("clips")==pre.value("clips"),"actual undo "+name);
                s.redo();require(db.get("documents",pid).value("clips")==post.value("clips"),"actual redo "+name);
                s.undoRound();require(db.get("documents",pid).value("clips")==pre.value("clips"),"actual restore "+name);
            }else{
                require(job.value("status")!="completed"&&!db.hasRoundEdits(pid,job.value("id").toString())&&db.history(pid,80,true)==oldHistory&&
                    db.list("finiteArtifactReceipts")==oldReceipts,"negative actual zero write "+name);
                if(!intervene)require(ScopeEvidence::snapshotHash(pre)==ScopeEvidence::snapshotHash(post),"negative unchanged doc "+name);
            }
            record(root+"/"+name+".json",out);
            std::printf("%s %s\n",qPrintable(name),qPrintable(job.value("status").toString()));std::fflush(stdout);
        };
        qputenv(gate,"0");
        run("default-off-original-boundary","在当前时间线末尾一秒半添加文字标签「默认旧路径」。",false);
        const auto offJob=jobFor(db,pid,"在当前时间线末尾一秒半添加文字标签「默认旧路径」。",{});
        require(!offJob.contains("finiteArtifactAtSend"),"default OFF old native route unchanged");qputenv(gate,"1");
        run("absolute-literal","在当前时间轴第2秒至第3秒新增一条文本标签「样品 A，已确认」，原声和字幕保持不变。",true,"样品 A，已确认",2000,1000);
        run("other-clause-range","添加一个文字标签「观察结束」，显示在当前时间线3.5秒到4.5秒，其他片段不动。",true,"观察结束",3500,1000);
        run("overlap-existing-caption","在当前时间线第0.5秒到1秒添加一条文字标签「重叠禁止」。",false);
        run("wrong-extra-action","在当前时间线2秒至3秒添加文字标签「不应写入」，再把第一段静音。",false);
        run("wrong-add-duplicate","在当前时间线2秒至3秒添加文字标签「甲」，同时新增文字标签「乙」。",false);
        run("wrong-export","在当前时间线2秒至3秒添加文字标签「不导出范围」，然后导出。",false);
        run("wrong-range","在当前时间线第5秒到第7秒添加文字标签「越过片尾」。",false);
        run("renderer-overflow","在当前时间线2秒至3秒添加文字标签「"+QString(30,QChar(0x6587))+"」。",false);
        run("oversized-direct","在当前时间线2秒至3秒添加文字标签「"+QString(600,QChar(0x6587))+"」。",false);
        run("wrong-layout","在当前时间线2秒至3秒添加文字标签「需要指定样式」并设为红色。",false);
        run("wrong-no-interval","请添加一条文字标签「缺确切时段」。",false);
        run("wrong-global-hold","在当前时间线2秒至3秒添加文字标签「矛盾」，不要修改草稿。",false);

        const auto pre=db.get("documents",pid);
        run("same-revision-cas","在当前时间线2秒至3秒添加文字标签「旧草稿不能写」。",false,{},0,0,[&]{
            const auto fresh=jobFor(db,pid,"在当前时间线2秒至3秒添加文字标签「旧草稿不能写」。",{});
            require(fresh.value("finiteArtifactAtSend").toObject().value("state")=="bound","CAS real bound stale permit");
            auto changed=pre;auto rows=changed.value("clips").toArray();auto peer=rows.first().toObject();peer["volume"]=0.53;rows[0]=peer;changed["clips"]=rows;db.saveDocument(changed);
        });
        require(db.get("documents",pid).value("clips").toArray().first().toObject().value("volume")==0.53,"external same rev edit not overwritten");
        s.openProject(pid);s.resumeAfterOpen();
        auto lifecycle=[&](const QString&name,const QString&prompt,const std::function<void(const QString&)>&act){
            const auto before=db.get("documents",pid);const auto old=jobIds(db);const auto history=db.history(pid,80,true),receipts=db.list("finiteArtifactReceipts");
            bool intercepted=false;QString interceptedId;
            const auto conn=QObject::connect(&s,&Studio::jobsChanged,&s,[&]{
                if(intercepted)return;const auto j=jobFor(db,pid,prompt,old);
                if(j.value("stage")!="finite_artifact_execute"||j.value("status")!="running")return;
                require(j.value("commands").toArray().size()==1&&j.value("finiteArtifactAtSend").toObject().value("state")=="bound",
                    "actual bound step at lifecycle intervention");
                intercepted=true;interceptedId=j.value("id").toString();
                QTimer::singleShot(0,&s,[&]{act(interceptedId);});
            });
            require(s.send(prompt),"lifecycle send "+name);
            waitFor([&]{return intercepted&&terminal(db.get("jobs",interceptedId));},"lifecycle terminal "+name);
            QObject::disconnect(conn);settle(200);s.retryJob(interceptedId);settle(150);
            const auto j=db.get("jobs",interceptedId),after=db.get("documents",pid);
            require(j.value("status")!="completed"&&!j.value("outcomeVerified").toBool()&&terminal(j)&&
                ScopeEvidence::snapshotHash(before)==ScopeEvidence::snapshotHash(after)&&
                db.history(pid,80,true)==history&&db.list("finiteArtifactReceipts")==receipts&&!db.hasRoundEdits(pid,interceptedId),
                "actual cancellation/reopen no late native write "+name);
            record(root+"/"+name+".json",{{"before",before},{"after",after},{"job",j},{"intercepted",intercepted}});
            std::printf("%s %s\n",qPrintable(name),qPrintable(j.value("status").toString()));
        };
        lifecycle("cancel-prewrite","在当前时间线第2秒到第3秒新增文字标签「取消不能保存」。",[&](const QString&jid){s.cancelJob(jid);});
        s.newProject("independent project must stay unchanged");const auto second=s.projectId();const auto secondBefore=db.get("documents",second);
        s.openProject(pid);s.resumeAfterOpen();
        lifecycle("project-switch-prewrite","在当前时间线第2秒到第3秒新增文字标签「不能跨工程」。",[&](const QString&){s.openProject(second);s.openProject(pid);});
        require(ScopeEvidence::snapshotHash(db.get("documents",second))==ScopeEvidence::snapshotHash(secondBefore),"foreign project unchanged");

        // Rendering is done from the exact actual independently created
        // native draft: baseline before/after exported separately, no
        // requested AI export on the label turn itself.
        s.openProject(pid);s.resumeAfterOpen();
        const auto exportPath=[&](const QString&name){const auto p=root+"/"+name;s.exportTo(QUrl::fromLocalFile(p));waitFor([&]{return QFileInfo(p).size()>0&&!m.exporting();},"actual export "+name,30000);return p;};
        const auto baseRender=exportPath("before-render.mp4");
        before=db.get("documents",pid);
        const QString finalOwner="在当前时间线最后2秒添加文字标签「最终完成」，保留原画面、字幕和音轨，不导出。";
        auto ids=jobIds(db);require(s.send(finalOwner),"final render owner");waitFor([&]{return terminal(jobFor(db,pid,finalOwner,ids));},"render edit");
        j=jobFor(db,pid,finalOwner,ids);after=db.get("documents",pid);require(j.value("status")=="completed","final real edit");
        added=checkAdded(before,after,"最终完成",4000,2000);r=receipt(db,j,before,after,added);
        const auto afterRender=exportPath("after-render.mp4");
        const auto pcmA=decode(baseRender,{"-map","0:a:0","-ac","1","-ar","16000","-f","s16le","-"}),pcmB=decode(afterRender,{"-map","0:a:0","-ac","1","-ar","16000","-f","s16le","-"});
        require(!pcmA.isEmpty()&&pcmA==pcmB,"actual decoded PCM exactly equal");
        const auto rgbA=decode(baseRender,{"-map","0:v:0","-pix_fmt","rgb24","-f","rawvideo","-"}),rgbB=decode(afterRender,{"-map","0:v:0","-pix_fmt","rgb24","-f","rawvideo","-"});
        constexpr int width=320,height=180,frameBytes=width*height*3;
        require(rgbA.size()==rgbB.size()&&rgbA.size()==150*frameBytes,"actual 6s render frame count");
        double inside=0,outside=0;int positiveFrames=0;
        for(int frame=0;frame<150;++frame){double mae=0.;for(int n=0;n<frameBytes;++n)mae+=std::abs(int(uchar(rgbA.at(frame*frameBytes+n)))-int(uchar(rgbB.at(frame*frameBytes+n))));mae/=frameBytes;
            if(frame>=100){inside=std::max(inside,mae);positiveFrames+=mae>0.1;}else outside=std::max(outside,mae);}
        require(positiveFrames==50&&inside>0.5&&outside<1.0,"actual label only authorized 4–6s frames");
        record(root+"/render-proof.json",{{"job",j},{"before",before},{"after",after},{"receipt",r},{"PCMbytes",pcmA.size()},{"PCMEqual",true},{"targetFrames",positiveFrames},{"maxTargetMAE",inside},{"maxOutsideMAE",outside}});
        require(sha(a)==ha&&sha(b)==hb,"original bytes after all native cases");
        s.undoRound();require(db.get("documents",pid).value("clips")==before.value("clips"),"final undo");
        s.redo();require(db.get("documents",pid).value("clips")==after.value("clips"),"final redo");saved=db.get("documents",pid);
        }
        {MediaEngine reopened;Studio s(lib,&reopened);Store db(lib);s.openProject(pid);s.resumeAfterOpen();settle(100);
            require(ScopeEvidence::snapshotHash(db.get("documents",pid))==ScopeEvidence::snapshotHash(saved),"cold reopened committed doc exactly");
            auto rows=saved.value("clips").toArray();require(!rows.isEmpty(),"saved rows");rows.removeLast();
            s.undoRound();require(db.get("documents",pid).value("clips")==rows,"cold actual undo from durable history");
            s.redo();require(db.get("documents",pid).value("clips")==saved.value("clips"),"cold actual redo");
        }
        require(sha(a)==ha&&sha(b)==hb,"all original source bytes after cold reopen");
        runChild({"--cold-seed",root+"/cold-pending",a,b});
        runChild({"--cold-check",root+"/cold-pending",a,b});
        record(root+"/summary.json",{{"sourceA",ha},{"sourceB",hb},{"renderProof",root+"/render-proof.json"},{"final",saved},{"coldPending","no replay"},{"coldCommitted","durable undo/redo"}});
        std::puts("finite artifact native proof complete");
        return 0;
    }catch(const std::exception&e){std::fprintf(stderr,"finite artifact actual: %s\n",e.what());return 1;}
}
