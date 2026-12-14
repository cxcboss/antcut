// Independent synthetic check of typed historical root/result composition.
// Facts from an actual prior receipt identify today's target, never reuse
// its operation authority. No held-out evaluator input or user media.
#define main w8_legacy_chat_fixture_main
#include "chat_routing.cpp"
#undef main
#include "legacyscoped.h"
#include <iostream>
namespace {
void need(bool ok,const QString&why){if(!ok)throw std::runtime_error(why.toStdString());}
bool wait(std::function<bool()> f,int limit=22000){QElapsedTimer t;t.start();while(!f()&&t.elapsed()<limit){QCoreApplication::processEvents(QEventLoop::AllEvents,5);QThread::msleep(1);}return f();}
bool terminal(const QJsonObject&j){return QStringList{"completed","failed","cancelled","awaiting_input"}.contains(j["status"].toString());}
QJsonObject find(Store&db,const QString&pid,const QString&p){for(auto v:db.list("jobs")){const auto j=v.toObject();if(j["projectId"]==pid&&j["prompt"]==p)return j;}return {};}
QJsonObject row(const QJsonObject&doc,int n){return doc["clips"].toArray().at(n).toObject();}
QString digest(const QString&p){QFile f(p);need(f.open(QIODevice::ReadOnly),"source");return QString::fromLatin1(QCryptographicHash::hash(f.readAll(),QCryptographicHash::Sha256).toHex());}
QJsonObject turn(Studio&s,Store&db,const QString&pid,const QString&p){
    need(s.send(p),"send: "+p);need(wait([&]{return terminal(find(db,pid,p));}),"terminal: "+p);
    const auto j=find(db,pid,p);std::cout<<p.toStdString()<<" => "<<j["status"].toString().toStdString()<<" "<<j["error"].toString().toStdString()<<std::endl;return j;
}
void proof(Store&db,const QJsonObject&job,const QJsonObject&before,const QJsonObject&after,const QJsonObject&cmd,const QString&prior={}){
    const auto steps=job["scopeBoundSteps"].toArray();need(job["status"]=="completed"&&steps.size()==1&&!job.contains("typedIntentKey"),"actual native exact route");
    const auto e=steps.first().toObject();const auto pid=job["projectId"].toString(),jid=job["id"].toString(),sid=e["stepId"].toString();const auto r=db.get("scopedWriteReceipts",jid+"/"+sid);
    need(e["command"]==cmd&&r["version"]==2&&r["targetId"]==cmd["clipId"]&&r["beforeHash"]==ScopeEvidence::snapshotHash(before)&&
        r["afterHash"]==ScopeEvidence::snapshotHash(after)&&r["exactResultHash"]==LegacyScoped::resultHash(before,after,cmd)&&
        db.applied(jid+"/"+sid)&&db.applied("delta/"+pid+"/"+jid+"/"+sid)&&db.hasRoundEdits(pid,jid)&&
        after["revision"].toInteger()==before["revision"].toInteger()+1,"native receipt/current revision CAS");
    need(job["analysis"].toArray().isEmpty()&&job["analysisRanges"].toObject().isEmpty(),"exact scope decoded unrelated sources");
    if(!prior.isEmpty()){const auto b=job["scopeAtSend"].toObject();need(b["referenceKind"]=="verified_prior"&&b["referenceTarget"]==cmd["clipId"]&&b["referencePriorAction"]==prior,"actual verified prior class");}
}
void zero(Store&db,const QJsonObject&job,const QJsonObject&before){
    const auto pid=before["id"].toString(),jid=job["id"].toString();
    need(job["status"]!="completed"&&ScopeEvidence::snapshotHash(db.get("documents",pid))==ScopeEvidence::snapshotHash(before)&&!db.hasRoundEdits(pid,jid),"invalid zero-write state");
    for(auto v:job["scopeBoundSteps"].toArray()){const auto sid=v.toObject()["stepId"].toString();need(db.get("scopedWriteReceipts",jid+"/"+sid).isEmpty()&&!db.applied(jid+"/"+sid),"invalid scope receipt");}
}
QJsonObject volume(const QString&id,double n){return {{"type","volume"},{"clipId",id},{"volume",n}};}
}
int main(int argc,char **argv){
    QGuiApplication app(argc,argv);app.setQuitOnLastWindowClosed(false);
    for(auto flag:{"ANTCUT_TYPED_INTENT_ENABLE","ANTCUT_STRUCTURED_INTENT_ENABLE","ANTCUT_OWNER_ROUTE_ENABLE","ANTCUT_CLAUSE_AUTHORITY_ENABLE","ANTCUT_CREATIVE_DRAFT_ENABLE","ANTCUT_TARGET_ENABLE","ANTCUT_TYPED_SESSION_ENABLE"})qputenv(flag,"0");
    try{QTemporaryDir scratch;need(scratch.isValid(),"scratch");QStringList files,hashes;
#ifdef Q_OS_WIN
        const auto encoder="libopenh264";
#else
        const auto encoder="libx264";
#endif
        for(int i=0;i<2;++i){const auto path=scratch.filePath(QString("past-source-%1.mp4").arg(i));
            need(QProcess::execute("ffmpeg",{"-nostdin","-v","error","-f","lavfi","-i",QString("color=%1:s=160x90:r=25:d=4").arg(i?"cyan":"magenta"),
                "-f","lavfi","-i",QString("sine=frequency=%1:sample_rate=48000:duration=4").arg(510+120*i),"-c:v",encoder,"-pix_fmt","yuv420p","-c:a","aac","-t","4",path})==0,"source generation");files.append(path);hashes.append(digest(path));}
        const auto root=scratch.filePath("state");QDir().mkpath(root);QString pid,first,target;
        {MediaEngine media;Studio s(root,&media);Store db(root);s.newProject("Independent past predicate");QVariantList urls;for(auto p:files)urls.append(QUrl::fromLocalFile(p));s.importUrls(urls);
            pid=s.projectId();need(wait([&]{return db.get("documents",pid)["clips"].toArray().size()==2;}),"real import");
            auto d=db.get("documents",pid);first=row(d,0)["id"].toString();target=row(d,1)["id"].toString();s.perform("volume",{{"clipId",target},{"volume",.8}});auto before=db.get("documents",pid);
            auto j=turn(s,db,pid,"第二段视频剪掉末尾0.5秒");auto after=db.get("documents",pid);
            proof(db,j,before,after,{{"type","trim"},{"clipId",target},{"inMs",0},{"durationMs",3500}});
        }
        {MediaEngine media;Studio s(root,&media);Store db(root);s.openProject(pid);s.resumeAfterOpen();s.setSelectedClipId({});need(s.selectedClipId().isEmpty(),"cold no selection");
            auto before=db.get("documents",pid);
            auto j=turn(s,db,pid,"目前仍在当前项目里，把上回修整缩短过的第二段视频音量调低20%，其余片段不动");auto after=db.get("documents",pid);
            proof(db,j,before,after,volume(target,.64),"trim");before=after;
            zero(db,turn(s,db,pid,"刚才裁剪缩短的第二段视频音量设为45%"),before); // actual prior gain, not trim
            auto trimSeed=[&](int index,qint64 ms){const auto b=db.get("documents",pid),r=row(b,index);const auto id=r["id"].toString();
                const auto p=QString("第%1段视频剪掉末尾%2秒").arg(index+1).arg(QString::number(ms/1000.));
                const auto x=turn(s,db,pid,p),y=db.get("documents",pid);
                proof(db,x,b,y,{{"type","trim"},{"clipId",id},{"inMs",r["inMs"]},{"durationMs",r["durationMs"].toInteger()-ms}});return y;};
            before=trimSeed(1,100);j=turn(s,db,pid,"这次仍是当前工程，上次截取剪短了的第二段视频音量提高10个百分点");after=db.get("documents",pid);
            proof(db,j,before,after,volume(target,.74),"trim");before=after;
            zero(db,turn(s,db,pid,"刚才修剪过那段视频音量设为45%"),before); // old no-的 explicit class cannot downgrade to generic
            before=trimSeed(1,200);zero(db,turn(s,db,pid,"上回修剪缩短了0.2秒的第二段视频音量设为45%"),before); // even a plausible old numeric assertion is not current scope proof
            before=trimSeed(1,300);zero(db,turn(s,db,pid,"刚才还没裁剪缩短的第二段视频音量设为45%"),before);
            before=trimSeed(1,400);zero(db,turn(s,db,pid,"“刚才修整缩短的”第二段视频音量设为45%"),before);
            before=trimSeed(1,600);zero(db,turn(s,db,pid,"上回修整缩短的第二段视频音量设为45%，再删除第一段视频"),before);
            before=trimSeed(1,700);zero(db,turn(s,db,pid,"之前裁剪缩短的第二段视频音量设为45%，第二段视频不动"),before);
            before=trimSeed(1,120);zero(db,turn(s,db,pid,"当前在另一个工程里，刚才截取缩短的第二段视频音量设为45%"),before);
            before=trimSeed(0,300);zero(db,turn(s,db,pid,"上回编辑缩短过的第二段视频音量设为45%"),before); // actual prior other row
            before=trimSeed(1,160);j=turn(s,db,pid,"当前仍是这个项目，已经修短好的第二段视频音量设为58%");after=db.get("documents",pid);
            proof(db,j,before,after,volume(target,.58),"trim");before=after;
            j=turn(s,db,pid,"刚才改过那段视频音量设为52%");after=db.get("documents",pid);proof(db,j,before,after,volume(target,.52),"volume");
        }
        for(qsizetype i=0;i<files.size();++i)need(digest(files[i])==hashes[i],"original source bytes changed");
        std::cout<<"W8 actual shared past predicate/native scope gate passed"<<std::endl;return 0;
    }catch(const std::exception&e){std::cerr<<"legacy_past_predicate_flow: "<<e.what()<<std::endl;return 1;}
}
