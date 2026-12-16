#define main legacy_exact_original_chat_main
#include "chat_routing.cpp"
#undef main
#include "legacyscoped.h"
#include "core/edits.h"
#include <iostream>

namespace {
void need(bool ok,const QString &why){if(!ok)throw std::runtime_error(why.toStdString());}
bool waitUntil(std::function<bool()> pred,int ms=18000){QElapsedTimer t;t.start();while(!pred()&&t.elapsed()<ms){
    QCoreApplication::processEvents(QEventLoop::AllEvents,5);QThread::msleep(1);}return pred();}
bool terminal(const QJsonObject &j){return QStringList{"completed","failed","cancelled","paused"}.contains(j["status"].toString());}
QJsonObject find(Store &db,const QString &pid,const QString &prompt){
    for(auto v:db.list("jobs")){const auto j=v.toObject();if(j["projectId"]==pid&&j["prompt"]==prompt)return j;}return {};
}
QJsonObject rowAt(const QJsonObject &d,int n){return d["clips"].toArray().at(n).toObject();}
QJsonObject turn(Studio &s,Store &db,const QString &pid,const QString &prompt,Endpoint *ep=nullptr,QJsonArray command={}){
    need(s.send(prompt),"send failed: "+prompt);
    if(ep){need(waitUntil([&]{return ep->pending!=nullptr||terminal(find(db,pid,prompt));}),"API plan missing");
        if(ep->pending)ep->answer(8,0,QString::fromUtf8(QJsonDocument(QJsonObject{{"reply","fixture"},{"commands",ep->scopedReply(command,"C4")}}).toJson(QJsonDocument::Compact)));}
    need(waitUntil([&]{return terminal(find(db,pid,prompt));}),"job timeout: "+prompt);
    const auto j=find(db,pid,prompt);
    std::cout<<prompt.toStdString()<<" => "<<j["status"].toString().toStdString()<<" "<<j["error"].toString().toStdString()<<std::endl;
    return j;
}
QJsonObject receipt(Store &db,const QJsonObject &j,const QJsonObject &before,const QJsonObject &after){
    const auto jid=j["id"].toString(),pid=j["projectId"].toString();
    const auto steps=j["scopeBoundSteps"].toArray();need(steps.size()==1,"one actual step");
    const auto entry=steps.first().toObject();
    const auto sid=entry["stepId"].toString(),key=jid+"/"+sid;
    const auto proof=db.get("scopedWriteReceipts",key);
    need(j["status"]=="completed"&&j["savedTimelineEdit"].toBool()&&db.applied("delta/"+pid+"/"+key)&&db.applied(key)&&
        db.hasRoundEdits(pid,jid)&&proof["beforeHash"]==ScopeEvidence::snapshotHash(before)&&
        proof["afterHash"]==ScopeEvidence::snapshotHash(after)&&proof["exactResultHash"]==entry["exactResultHash"]&&
        after["revision"].toInteger()==before["revision"].toInteger()+1,"durable native receipt missing");
    need(LegacyScoped::resultHash(before,after,entry["command"].toObject())==entry["exactResultHash"],"actual exact parity mismatch");
    const auto exactRows=proof["exactResultRows"].toArray();
    need(exactRows.size()==(entry["command"].toObject()["type"]=="split"?2:1),"actual child IDs missing");
    for(auto v:exactRows){const auto saved=v.toObject();const auto row=ScopeEvidence::referenceRow(after,saved["id"].toString());
        need(!row.isEmpty()&&saved["rowHash"]==ScopeEvidence::snapshotHash(row),"actual child row hash mismatch");}
    return proof;
}
QJsonObject makeDoc(Studio &s,Store &db,const QStringList &sources){
    s.newProject("legacy exact isolated fixture");QVariantList urls;
    for(auto p:sources)urls.append(QUrl::fromLocalFile(p));s.importUrls(urls);
    const auto pid=s.projectId();need(waitUntil([&]{return db.get("documents",pid)["clips"].toArray().size()==sources.size();}),"actual source import missing");
    return db.get("documents",pid);
}
void noWrite(Store &db,const QJsonObject &j,const QJsonObject &before){
    need(j["status"]!="completed"&&!db.hasRoundEdits(before["id"].toString(),j["id"].toString())&&
        j["scopeBoundSteps"].toArray().isEmpty()&&
        ScopeEvidence::snapshotHash(db.get("documents",before["id"].toString()))==ScopeEvidence::snapshotHash(before),"unexpected write");
}
QString digest(QString path){QFile f(path);need(f.open(QIODevice::ReadOnly),"fixture open");return QString::fromLatin1(QCryptographicHash::hash(f.readAll(),QCryptographicHash::Sha256).toHex());}
}
int main(int argc,char **argv){
    QGuiApplication app(argc,argv);app.setQuitOnLastWindowClosed(false);
    for(auto flag:{"ANTCUT_TYPED_INTENT_ENABLE","ANTCUT_STRUCTURED_INTENT_ENABLE","ANTCUT_TARGET_ENABLE","ANTCUT_CLAUSE_AUTHORITY_ENABLE","ANTCUT_CREATIVE_DRAFT_ENABLE"})
        qputenv(flag,"0");
    try{
        QTemporaryDir area;need(area.isValid(),"temporary fixture");QStringList sources,hashes;
        for(int i=0;i<3;++i){
            const auto p=QDir(area.path()).filePath(QString("source-%1.mp4").arg(i));
#ifdef Q_OS_WIN
            const auto encoder="libopenh264";
#else
            const auto encoder="libx264";
#endif
            need(QProcess::execute("ffmpeg",{"-nostdin","-v","error","-f","lavfi","-i",QString("color=%1:s=160x90:r=25:d=7").arg(QStringList{"orange","purple","white"}.at(i)), "-f","lavfi","-i",QString("sine=frequency=%1:sample_rate=48000:duration=7").arg(440+i*110),"-c:v",encoder,"-pix_fmt","yuv420p","-c:a","aac","-t","7",p})==0,"actual MP4 generation");
            sources.append(p);hashes.append(digest(p));
        }
        const auto root=QDir(area.path()).filePath("project-state");QDir().mkpath(root);
        QString pid,firstId;QJsonObject afterFirst;
        {
            MediaEngine media;Studio s(root,&media);Store db(root);
            auto before=makeDoc(s,db,sources);pid=before["id"].toString();firstId=rowAt(before,0)["id"].toString();
            s.setSelectedClipId(rowAt(before,2)["id"].toString());
            auto j=turn(s,db,pid,"把第一段视频片头剪掉1.25秒，第二段视频不动");
            afterFirst=db.get("documents",pid);auto proof=receipt(db,j,before,afterFirst);
            need(rowAt(afterFirst,0)["inMs"].toInteger()==1250&&rowAt(afterFirst,0)["durationMs"].toInteger()==5750&&
                rowAt(afterFirst,0)["startMs"]==rowAt(before,0)["startMs"]&&rowAt(afterFirst,1)==rowAt(before,1)&&
                proof["version"]==2&&j["scopeReferenceAnchor"].toObject()["version"]==2,"head edge or durable prior anchor");
            s.undo();need(db.get("documents",pid)["clips"]==before["clips"],"native undo lost source interval");
            s.redo();need(db.get("documents",pid)["clips"]==afterFirst["clips"],"native redo failed");
        }
        {
            MediaEngine media;Studio s(root,&media);Store db(root);s.openProject(pid);s.resumeAfterOpen();
            // A real manual edit to a different row is intentionally independent
            // of the previous target identity; cold owner reference must survive.
            const auto beforeManual=db.get("documents",pid);
            s.setSelectedClipId(rowAt(beforeManual,2)["id"].toString());
            s.perform("volume",QVariantMap{{"clipId",rowAt(beforeManual,2)["id"].toString()},{"volume",0.4}});
            auto before=db.get("documents",pid);
            need(rowAt(before,2)["volume"].toDouble()==0.4&&rowAt(before,0)==rowAt(beforeManual,0),"actual unrelated manual edit");
            auto j=turn(s,db,pid,"刚才改过的那段保留最后2.5秒，其他片段不动");
            auto after=db.get("documents",pid);receipt(db,j,before,after);
            need(rowAt(after,0)["id"]==firstId&&rowAt(after,0)["inMs"].toInteger()==4500&&rowAt(after,0)["durationMs"].toInteger()==2500&&
                rowAt(after,2)==rowAt(before,2),"cold target proof");
            before=after;
            j=turn(s,db,pid,"第二段视频剪掉开头1秒，其他片段不动");
            after=db.get("documents",pid);receipt(db,j,before,after);
            need(rowAt(after,1)["inMs"].toInteger()==1000&&rowAt(after,1)["durationMs"].toInteger()==6000,"nonzero source in");
            before=after;
            noWrite(db,turn(s,db,pid,"第二段视频在2秒处分割"),before); // relative vs original source time diverge
            j=turn(s,db,pid,"第二段视频在原素材第3秒处分割，其他片段保持原位置");
            after=db.get("documents",pid);receipt(db,j,before,after);
            need(after["clips"].toArray().size()==4&&rowAt(after,1)["id"]==rowAt(before,1)["id"]&&
                rowAt(after,1)["durationMs"].toInteger()==2000&&rowAt(after,2)["startMs"].toInteger()==rowAt(before,1)["startMs"].toInteger()+2000&&
                rowAt(after,2)["inMs"].toInteger()==3000&&rowAt(after,2)["durationMs"].toInteger()==4000&&
                rowAt(after,3)==rowAt(before,2)&&j["scopeReferenceAnchor"].toObject().isEmpty(),"native split children/ambiguous anchor");
            s.undo();need(db.get("documents",pid)["clips"]==before["clips"],"split undo");
            s.redo();need(db.get("documents",pid)["clips"]==after["clips"],"split redo changed child IDs");
            before=db.get("documents",pid);
            for(auto prompt:QStringList{"刚才那段保留前1秒","第一段视频保留前1秒，第一段视频不动","第一段视频保留前1秒，第四段视频删掉","如果第一段视频保留前1秒"})noWrite(db,turn(s,db,pid,prompt),before);
            // Real native associated rows/transitions. Cues are synthetic, not
            // obtained by ASR; the native transcription insertion is real.
            const auto linkedId=rowAt(before,1)["id"].toString();
            const auto source=Edit::transcriptionSource(before,linkedId);
            s.perform("transcribeCaptions",QJsonObject{{"clipId",linkedId},{"source",source},
                {"cues",QJsonArray{QJsonObject{{"fromMs",0},{"toMs",800},{"text","synthetic fixture cue"}}}}}.toVariantMap());
            auto protectedDoc=db.get("documents",pid);
            need(protectedDoc["clips"].toArray().last().toObject()["transcribedFrom"]==linkedId,"real caption relationship missing");
            noWrite(db,turn(s,db,pid,"第二段视频保留前1秒"),protectedDoc);
            s.undo();need(db.get("documents",pid)["clips"]==before["clips"],"linked caption undo");
            const auto tailId=rowAt(before,2)["id"].toString();
            s.perform("setTransition",{{"rightClipId",tailId},{"transitionId","dissolve"},{"durationMs",200}});
            protectedDoc=db.get("documents",pid);
            need(rowAt(protectedDoc,2)["transition"].toObject()["fromClipId"]==linkedId,"native outgoing transition missing");
            noWrite(db,turn(s,db,pid,"第二段视频保留最后1秒"),protectedDoc);
            s.undo();need(db.get("documents",pid)["clips"]==before["clips"],"transition undo");
            const auto lastId=rowAt(before,3)["id"].toString();
            s.perform("detachAudio",{{"clipId",lastId}});protectedDoc=db.get("documents",pid);
            need(rowAt(protectedDoc,3)["audioDetached"].toBool()&&protectedDoc["clips"].toArray().last().toObject()["separatedFrom"]==lastId,"native detached audio missing");
            noWrite(db,turn(s,db,pid,"第四段视频剪掉末尾0.5秒"),protectedDoc);
            s.undo();need(db.get("documents",pid)["clips"]==before["clips"],"detach undo");
            s.perform("setSpeed",{{"clipId",lastId},{"speed",2.0}});protectedDoc=db.get("documents",pid);
            need(rowAt(protectedDoc,3)["speed"].toDouble()==2.0,"native speed missing");
            noWrite(db,turn(s,db,pid,"第四段视频保留前1秒"),protectedDoc);
            s.undo();need(db.get("documents",pid)["clips"]==before["clips"],"speed undo");
            before=db.get("documents",pid);
            Endpoint ep;need(s.saveConnection({{"id","exact-fixture"},{"name","Private local loopback"},{"kind","api"},{"model","model-alpha"},{"vision",false},{"endpoint",ep.url()}}),"fixture API");
            s.setActiveConnectionId("exact-fixture");
            j=turn(s,db,pid,"第四段视频只留前2秒",&ep,QJsonArray{QJsonObject{{"type","trim"},{"clipId","C4"},{"inMs",5000},{"durationMs",2000}}});
            noWrite(db,j,before);
            j=turn(s,db,pid,"第四段视频只留最后2秒",&ep,QJsonArray{QJsonObject{{"type","trim"},{"clipId","C4"},{"inMs",5000},{"durationMs",2000}},QJsonObject{{"type","volume"},{"clipId","C1"},{"volume",0}}});
            noWrite(db,j,before);
            j=turn(s,db,pid,"第四段视频保留前1.5秒",&ep,QJsonArray{QJsonObject{{"type","trim"},{"clipId","C2"},{"inMs",1000},{"durationMs",1500}}});
            noWrite(db,j,before);
            j=turn(s,db,pid,"第四段视频保留最后3秒",&ep,QJsonArray{QJsonObject{{"type","trim"},{"clipId","C4"},{"inMs",4000},{"durationMs",3000}}});
            after=db.get("documents",pid);receipt(db,j,before,after);
            need(rowAt(after,3)["inMs"].toInteger()==4000&&rowAt(after,3)["durationMs"].toInteger()==3000,"API exact native candidate");
            const auto output=qEnvironmentVariable("ANTCUT_LEGACY_EXACT_EXPORT");
            if(!output.isEmpty()){
                s.exportTo(QUrl::fromLocalFile(output));
                need(waitUntil([&]{return QFileInfo(output).size()>1000&&!s.busy();},30000),"real export missing");
                need(QProcess::execute("ffmpeg",{"-nostdin","-v","error","-xerror","-i",output,"-f","null","-"})==0,"actual MP4 decode");
            }
            s.setActiveConnectionId("local");
            // Real native staged acceptance, then same-revision external DB
            // drift. The old document CAS must refuse a late exact write.
            auto late=[&](const QString &prompt, std::function<void()> drift,const QJsonObject &expectedBefore){
                need(s.send(prompt),"staged send");
                need(waitUntil([&]{return !find(db,pid,prompt)["scopeBoundSteps"].toArray().isEmpty()||terminal(find(db,pid,prompt));}),"staged exact job missing");
                auto job=find(db,pid,prompt);
                need(job["stage"]=="execute"&&job["index"].toInt()==0&&!terminal(job),"did not freeze before write");
                const auto snapHash=ScopeEvidence::snapshotHash(expectedBefore);
                need(job["scopeAtSend"].toObject()["snapshotHash"]==snapHash,"send-time CAS mismatch");
                drift();
                const auto changed=ScopeEvidence::snapshotHash(db.get("documents",pid));
                need(waitUntil([&]{return terminal(find(db,pid,prompt));}),"late job timeout");
                job=find(db,pid,prompt);const auto jid=job["id"].toString();
                const auto sid=job["scopeBoundSteps"].toArray().first().toObject()["stepId"].toString();
                need(job["status"]=="failed"&&!db.applied(jid+"/"+sid)&&!db.applied("delta/"+pid+"/"+jid+"/"+sid)&&
                    db.get("scopedWriteReceipts",jid+"/"+sid).isEmpty()&&!db.hasRoundEdits(pid,jid)&&
                    ScopeEvidence::snapshotHash(db.get("documents",pid))==changed,"late stale candidate wrote");
                std::cout<<prompt.toStdString()<<" => actual staged drift zero-write"<<std::endl;
            };
            before=db.get("documents",pid);
            late("第一段视频只留最后1.2秒",[&]{auto current=db.get("documents",pid);auto rows=current["clips"].toArray();
                auto other=rows.at(3).toObject();other["volume"]=0.71;rows.replace(3,other);current["clips"]=rows;
                db.saveDocument(current);},before);
            before=db.get("documents",pid);
            late("第四段视频保留前2.1秒",[&]{QFile f(sources.last());need(f.open(QIODevice::ReadWrite),"change synthetic source metadata");
                need(f.setFileTime(QFileInfo(f.fileName()).lastModified().addSecs(9),QFileDevice::FileModificationTime),"source stamp change");
                f.close();},before);
            auto other=makeDoc(s,db,sources);const auto otherPid=other["id"].toString();
            noWrite(db,turn(s,db,otherPid,"刚才改过的那段保留开头1秒"),other);
        }
        for(qsizetype i=0;i<sources.size();++i)need(digest(sources[i])==hashes[i],"source bytes changed");
        std::cout<<"legacy_exact_scope_flow passed"<<std::endl;return 0;
    }catch(const std::exception &e){std::cerr<<"legacy_exact_scope_flow: "<<e.what()<<std::endl;return 1;}
}
