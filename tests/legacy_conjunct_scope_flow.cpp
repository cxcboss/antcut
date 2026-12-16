// Independent synthetic W7 native gate. No held-out case, user media or API.
#define main w7_legacy_chat_fixture_main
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
QJsonObject turn(Studio&s,Store&db,const QString&pid,const QString&p,Endpoint* ep=nullptr,QJsonArray commands={}){
    need(s.send(p),"send: "+p);
    if(ep){
        need(wait([&]{return ep->pending||terminal(find(db,pid,p));}),"loopback wait: "+p);
        need(ep->pending!=nullptr,"loopback not reached: "+p+" "+find(db,pid,p)["error"].toString());
        ep->answer(3,0,QString::fromUtf8(QJsonDocument(QJsonObject{{"reply","candidate"},{"commands",ep->scopedReply(commands,"C3")}}).toJson(QJsonDocument::Compact)));
    }
    need(wait([&]{return terminal(find(db,pid,p));}),"terminal wait: "+p);
    const auto j=find(db,pid,p);std::cout<<p.toStdString()<<" => "<<j["status"].toString().toStdString()<<" "<<j["error"].toString().toStdString()<<std::endl;return j;
}
QJsonObject volume(const QString&id,double value){return {{"type","volume"},{"clipId",id},{"volume",value}};}
QJsonObject nativeProof(Store&db,const QJsonObject&job,const QJsonObject&before,const QJsonObject&after,const QJsonObject&cmd,const QString&priorAction={}){
    const auto steps=job["scopeBoundSteps"].toArray();need(job["status"]=="completed"&&steps.size()==1&&!job.contains("typedIntentKey"),"actual exact native gate expected");
    const auto entry=steps.first().toObject();const auto pid=job["projectId"].toString(),jid=job["id"].toString(),sid=entry["stepId"].toString();
    const auto r=db.get("scopedWriteReceipts",jid+"/"+sid);
    need(entry["command"]==cmd&&r["version"]==2&&r["targetId"]==cmd["clipId"]&&r["beforeHash"]==ScopeEvidence::snapshotHash(before)&&
        r["afterHash"]==ScopeEvidence::snapshotHash(after)&&r["exactResultHash"]==LegacyScoped::resultHash(before,after,cmd)&&
        db.applied(jid+"/"+sid)&&db.applied("delta/"+pid+"/"+jid+"/"+sid)&&db.hasRoundEdits(pid,jid)&&
        after["revision"].toInteger()==before["revision"].toInteger()+1,"actual native receipt/current CAS");
    need(job["analysis"].toArray().isEmpty()&&job["analysisRanges"].toObject().isEmpty(),"exact native scope required unrelated analysis");
    if(!priorAction.isEmpty()){
        const auto b=job["scopeAtSend"].toObject();
        need(b["referenceKind"]=="verified_prior"&&b["referenceTarget"]==cmd["clipId"]&&b["referencePriorAction"]==priorAction&&b["projectId"]==pid,"actual prior class and current project latch");
    }
    return r;
}
void zero(Store&db,const QJsonObject&job,const QJsonObject&before,bool allowRead=false){
    const auto pid=before["id"].toString();const auto jid=job["id"].toString();
    need((allowRead||job["status"]!="completed")&&ScopeEvidence::snapshotHash(db.get("documents",pid))==ScopeEvidence::snapshotHash(before)&&!db.hasRoundEdits(pid,jid),"invalid zero-write state");
    for(auto v:job["scopeBoundSteps"].toArray()){
        const auto sid=v.toObject()["stepId"].toString();
        need(db.get("scopedWriteReceipts",jid+"/"+sid).isEmpty()&&!db.applied(jid+"/"+sid)&&!db.applied("delta/"+pid+"/"+jid+"/"+sid),"invalid exact receipt/delta");
    }
}
QJsonObject setup(Studio&s,Store&db,const QStringList&media){
    s.newProject("W7 synthetic identity scope");QVariantList u;for(auto p:media)u.append(QUrl::fromLocalFile(p));s.importUrls(u);
    const auto pid=s.projectId();need(wait([&]{return db.get("documents",pid)["clips"].toArray().size()==media.size();}),"real import");
    return db.get("documents",pid);
}
}
int main(int argc,char **argv){
    QGuiApplication app(argc,argv);app.setQuitOnLastWindowClosed(false);
    for(auto flag:{"ANTCUT_TYPED_INTENT_ENABLE","ANTCUT_STRUCTURED_INTENT_ENABLE","ANTCUT_OWNER_ROUTE_ENABLE","ANTCUT_CLAUSE_AUTHORITY_ENABLE","ANTCUT_CREATIVE_DRAFT_ENABLE","ANTCUT_TARGET_ENABLE","ANTCUT_TYPED_SESSION_ENABLE"})qputenv(flag,"0");
    try{
        QTemporaryDir a;need(a.isValid(),"scratch");QStringList paths,orig;
#ifdef Q_OS_WIN
        const auto encoder="libopenh264";
#else
        const auto encoder="libx264";
#endif
        for(int i=0;i<3;++i){const auto p=a.filePath(QString("new-source-%1.mp4").arg(i));
            need(QProcess::execute("ffmpeg",{"-nostdin","-v","error","-f","lavfi","-i",QString("color=%1:s=160x90:r=25:d=4").arg(QStringList{"green","blue","red"}.at(i)),
                "-f","lavfi","-i",QString("sine=frequency=%1:sample_rate=48000:duration=4").arg(310+220*i),"-c:v",encoder,"-pix_fmt","yuv420p","-c:a","aac","-t","4",p})==0,"source generation");
            paths.append(p);orig.append(digest(p));}
        const auto root=a.filePath("state");QDir().mkpath(root);QString pid,first,second,third;
        {
            MediaEngine media;Studio s(root,&media);Store db(root);auto doc=setup(s,db,paths);
            pid=doc["id"].toString();first=row(doc,0)["id"].toString();second=row(doc,1)["id"].toString();third=row(doc,2)["id"].toString();
            s.perform("volume",{{"clipId",third},{"volume",.7}});auto before=db.get("documents",pid);
            const auto j=turn(s,db,pid,"第三段视频剪掉开头1秒");const auto after=db.get("documents",pid);
            nativeProof(db,j,before,after,{{"type","trim"},{"clipId",third},{"inMs",1000},{"durationMs",3000}});
        }
        {
            MediaEngine media;Studio s(root,&media);Store db(root);s.openProject(pid);s.resumeAfterOpen();
            s.setSelectedClipId({});need(s.selectedClipId().isEmpty(),"cold no active selection");
            s.perform("volume",{{"clipId",first},{"volume",.55}});
            s.setSelectedClipId({});need(s.selectedClipId().isEmpty(),"cold no active selection before send");
            auto before=db.get("documents",pid);
            auto j=turn(s,db,pid,"现在仍在原先的工程里，把上回修剪过的第三段视频音量调低10%，其余轨道保持不动");auto after=db.get("documents",pid);
            nativeProof(db,j,before,after,volume(third,.63),"trim");
            before=after;s.setSelectedClipId(second); // explicitly named conjunction does not use incidental selection
            j=turn(s,db,pid,"本次仍是同一个项目，第三段视频（上回调整过音量的那段视频）的音量设为52%");after=db.get("documents",pid);
            nativeProof(db,j,before,after,volume(third,.52),"volume");
            before=after;
            j=turn(s,db,pid,"当前还是这个工程，把上轮处理过的那段视频（第三段视频）的音量提高10个百分点");after=db.get("documents",pid);
            nativeProof(db,j,before,after,volume(third,.62),"volume");
            s.undo();need(db.get("documents",pid)["clips"]==before["clips"],"conjunct undo");s.redo();need(db.get("documents",pid)["clips"]==after["clips"],"conjunct redo");
            before=db.get("documents",pid); // undo/redo updates actual revision even with same row content
            j=turn(s,db,pid,"在当前草稿里，第三段视频，刚才处理过的那段视频音量设置为48%");after=db.get("documents",pid);
            nativeProof(db,j,before,after,volume(third,.48),"volume"); // separated exact ordinal/history apposition
            before=after;
            j=turn(s,db,pid,"上回调整过音量的那段视频音量设为46%");after=db.get("documents",pid);
            nativeProof(db,j,before,after,volume(third,.46),"volume"); // standalone specific actually asserted class
            int seedNo=0;QJsonObject lastSeed;
            auto seed=[&](){const auto v=40+seedNo++;const auto b=db.get("documents",pid);
                const auto x=turn(s,db,pid,QString("第三段视频音量设为%1%").arg(v));const auto y=db.get("documents",pid);
                nativeProof(db,x,b,y,volume(third,v/100.));lastSeed=x;return y;};
            // Compatibility fixture: actual committed native v2 transaction
            // persisted in the old v1 schema, same honest doc/row/delta. The
            // real old locator proof remains valid, but supplies no class.
            auto oldSchema=[&](const QJsonObject&doc){
                const auto jid=lastSeed["id"].toString(),sid=lastSeed["scopeBoundSteps"].toArray().first().toObject()["stepId"].toString();
                const auto key=jid+"/"+sid;auto receipt=db.get("scopedWriteReceipts",key);
                receipt["version"]=1;for(auto k:{"ownerTurn","ownerPromptHash","targetId","targetRowHash","targetSourceIdentity"})receipt.remove(k);
                auto job=lastSeed,anchor=job["scopeReferenceAnchor"].toObject();anchor.remove("version");anchor.remove("sourceIdentity");job["scopeReferenceAnchor"]=anchor;
                const auto owner=db.get("chat/"+pid,job["messageId"].toString());
                need(LegacyScoped::verifyPrior(job,owner,receipt,doc,db.applied("delta/"+pid+"/"+key))==third,"v1 compatibility identity must remain provable");
                db.transaction([&]{db.put("scopedWriteReceipts",key,receipt);db.put("jobs",jid,job);});
                std::cout<<"actual SQLite v1 compatibility fixture: identity proved, class unavailable"<<std::endl;
            };
            // The actual immediately previous receipt is valid before EACH
            // negative, not a prior failure accidentally doing the blocking.
            before=seed();zero(db,turn(s,db,pid,"在当前项目里，把上回处理过的第一段视频音量设为35%"),before);
            before=seed();zero(db,turn(s,db,pid,"本次仍是这个项目，第三段视频（上次处理过的那条配音）音量调到35%"),before);
            before=seed();zero(db,turn(s,db,pid,"目前仍是原来的工程，刚才修剪过的第三段视频音量设为35%"),before); // actual prior volume, not trim
            before=seed();zero(db,turn(s,db,pid,"刚才修剪过的那段视频音量设为35%"),before); // old specific atomic wrong class
            before=seed();zero(db,turn(s,db,pid,"上回剪短过的那段视频音量设为35%"),before); // new specific atomic wrong class
            before=seed();oldSchema(before);zero(db,turn(s,db,pid,"上回调整过音量的那段视频音量设为35%"),before); // old compatible locator cannot assert actual class
            before=seed();oldSchema(before);
            j=turn(s,db,pid,"刚才改过的那段视频音量设为34%");after=db.get("documents",pid);nativeProof(db,j,before,after,volume(third,.34)); // old generic v1 retained
            before=seed();j=turn(s,db,pid,"第一段视频音量设为32%");after=db.get("documents",pid);nativeProof(db,j,before,after,volume(first,.32));before=after;
            zero(db,turn(s,db,pid,"上次调整过音量的第三段视频音量设为35%"),before); // latest actual completed receipt is another target
            before=seed();zero(db,turn(s,db,pid,"当前在另一个项目里，把第三段视频音量设为35%"),before);
            before=seed();zero(db,turn(s,db,pid,"现在是在这个项目里，把上次处理过的第三段视频音量调到35%，然后删除第一段视频"),before);
            before=seed();zero(db,turn(s,db,pid,"本次还是这个项目，如果我确认，再把上次处理过的第三段视频音量调到35%"),before);
            before=seed();zero(db,turn(s,db,pid,QString("现在还是当前工程，上回处理过的第三段视频音量设为%1%").arg(40+seedNo-1)),before); // same value
            before=seed();s.perform("volume",{{"clipId",third},{"volume",.68}});before=db.get("documents",pid);
            zero(db,turn(s,db,pid,"当前仍在同一个工程，把上次改过的第三段视频音量调到35%"),before); // stale row
            before=seed();zero(db,turn(s,db,pid,"我们现在仍在当前项目里"),before,true); // declaration alone grants no write
            before=seed();zero(db,turn(s,db,pid,"我们仍在当前项目里，怎么把上回处理过的第三段视频音量调成35%？"),before,true);
            // Provider candidates remain constrained by both selectors and exact current value.
            before=seed();Endpoint ep;need(s.saveConnection({{"id","w7-private-loopback"},{"name","W7 private loopback"},{"kind","api"},{"model","model-alpha"},{"vision",false},{"endpoint",ep.url()}}),"loopback connection");
            s.setActiveConnectionId("w7-private-loopback");
            j=turn(s,db,pid,"本次仍在当前项目里，上次处理过的第三段视频音量调到36%",&ep,QJsonArray{QJsonObject{{"type","volume"},{"clipId","C1"},{"volume",.36}}});zero(db,j,before);
            s.setActiveConnectionId("local");before=seed();s.setActiveConnectionId("w7-private-loopback");
            j=turn(s,db,pid,"现在仍在这个工程里，上回处理过的第三段视频音量调到37%",&ep,QJsonArray{QJsonObject{{"type","volume"},{"clipId","C3"},{"volume",.38}}});zero(db,j,before);
            s.setActiveConnectionId("local");before=seed();s.setActiveConnectionId("w7-private-loopback");
            j=turn(s,db,pid,"现在仍在当前草稿里，上轮处理过的第三段视频音量调到38%",&ep,QJsonArray{QJsonObject{{"type","volume"},{"clipId","C3"},{"volume",.38}}});after=db.get("documents",pid);
            nativeProof(db,j,before,after,volume(third,.38),"volume");
            before=after;const auto posts=ep.models.size();
            j=turn(s,db,pid,"现在还是这个项目。");zero(db,j,before,true);
            need(j["status"]=="awaiting_input"&&j["scopeAtSend"].toObject()["neutralContextOnly"].toBool()&&
                j["analysis"].toArray().isEmpty()&&j["analysisRanges"].toObject().isEmpty()&&ep.models.size()==posts&&ep.pending==nullptr,
                "remote neutral declaration must use only native zero-write dialogue");
            std::cout<<"actual remote neutral context: POST=0, native dialogue, no analysis or writes"<<std::endl;
            s.setActiveConnectionId("local");before=after;
            j=turn(s,db,pid,"第三段视频剪掉末尾0.5秒");after=db.get("documents",pid);
            nativeProof(db,j,before,after,{{"type","trim"},{"clipId",third},{"inMs",1000},{"durationMs",2500}});before=after;
            j=turn(s,db,pid,"刚才修剪过的那段视频音量设为45%");after=db.get("documents",pid);
            nativeProof(db,j,before,after,volume(third,.45),"trim");before=after;
            QFile changed(paths.last());need(changed.open(QIODevice::ReadWrite)&&changed.setFileTime(QFileInfo(paths.last()).lastModified().addSecs(8),QFileDevice::FileModificationTime),"actual source stamp drift fixture");changed.close();
            zero(db,turn(s,db,pid,"上次调整过音量的第三段视频音量调到35%"),before);
            const auto next=setup(s,db,paths);const auto other=next["id"].toString();
            zero(db,turn(s,db,other,"当前还在同一个工程，上次处理过的第三段视频音量调到45%"),next);
            s.setActiveConnectionId("w7-private-loopback");const auto secondPosts=ep.models.size();
            j=turn(s,db,other,"我们仍在原来的工程里。");zero(db,j,next,true);
            need(j["status"]=="awaiting_input"&&j["scopeAtSend"].toObject()["neutralContextOnly"].toBool()&&
                 j["analysis"].toArray().isEmpty()&&ep.models.size()==secondPosts&&ep.pending==nullptr,
                 "neutral previous project declaration may not guess prior identity or POST");
            need(ScopeEvidence::snapshotHash(db.get("documents",pid))==ScopeEvidence::snapshotHash(before),"cross-project actual other row moved");
            std::cout<<"actual other project neutral context: POST=0, both documents unchanged"<<std::endl;
        }
        for(qsizetype i=0;i<paths.size();++i)need(digest(paths[i])==orig[i],"original source bytes changed");
        std::cout<<"W7 actual conjunct/project/assertion scope gate passed"<<std::endl;return 0;
    }catch(const std::exception&e){std::cerr<<"legacy_conjunct_scope_flow: "<<e.what()<<std::endl;return 1;}
}
