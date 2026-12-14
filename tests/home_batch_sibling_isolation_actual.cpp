// Separate independent native gate; the original Home fixture and its expected
// five successful planning requests are unchanged. Reuse its real synthetic
// endpoint, not a new mocked host or a fake planner-result receipt.
#define main home_batch_style_fixture_main
#include "home_batch_style_actual.cpp"
#undef main

namespace {
QJsonArray children(const Store&db,const QString&owner){
    QJsonArray out;
    for(auto v:db.list("jobs")){
        const auto j=v.toObject();
        if(!j.value("manager").toBool()&&j.value("scope")=="home"&&j.value("prompt")==owner)out.append(j);
    }
    return out;
}
bool terminalChild(const QJsonObject&j){return QStringList{"completed","failed","cancelled","awaiting_input"}.contains(j.value("status").toString());}
QString actualParent(const Store&db,const QJsonArray&rows){
    const auto first=rows.first().toObject(),parent=db.get("jobs",first.value("homeManagerId").toString());
    require(!parent.isEmpty()&&parent.value("manager").toBool()&&parent.value("status")=="completed","actual committed Home manager dispatch");
    QSet<QString> projects,paths;
    for(auto v:rows){
        const auto j=v.toObject();const auto pid=j.value("projectId").toString(),path=j.value("sourcePaths").toArray().first().toString();
        require(j.value("homeManagerId")==parent.value("id")&&j.value("messageId")==parent.value("messageId")&&
            j.value("homeParentDispatchStep")==first.value("homeParentDispatchStep")&&j.value("batchId")==first.value("batchId")&&
            j.value("requestedModel")=="fixture-editor"&&!j.value("wantsExport").toBool()&&j.value("sourcePaths").toArray().size()==1&&
            !projects.contains(pid)&&!paths.contains(path),"each actual child is independently scoped and uses chosen editor model");
        projects.insert(pid);paths.insert(path);
    }
    return parent.value("messageId").toString();
}
void assertResult(const Store&db,const QString&owner,int goodCount,int badCount,const QString&sourceHash,bool summary=true){
    const auto rows=children(db,owner);
    require(rows.size()==goodCount+badCount,"distinct actual child count");
    const auto mid=actualParent(db,rows);
    const auto user=db.get("chat/home",mid);
    require(user.value("status")=="error","partially failed group must not report done");
    int good=0,bad=0;
    QSet<QString> assetIds;
    for(auto v:rows){
        const auto j=v.toObject();const auto pid=j.value("projectId").toString(),jid=j.value("id").toString();
        const auto doc=db.get("documents",pid);const auto clips=doc.value("clips").toArray(),assets=doc.value("assets").toArray();
        require(assets.size()==1&&!clips.isEmpty()&&clips.first().toObject().value("track")=="video"&&
            clips.first().toObject().value("durationMs").toInteger()==2000,"every child imported its own actual 2s original");
        const auto asset=assets.first().toObject();const auto aid=asset.value("id").toString();
        require(!assetIds.contains(aid)&&asset.value("contentId")==sourceHash&&hashFile(asset.value("path").toString())==sourceHash&&
            QFileInfo(asset.value("path").toString()).canonicalFilePath()==QFileInfo(j.value("sourcePaths").toArray().first().toString()).canonicalFilePath(),"distinct native asset / unchanged actual source SHA");
        assetIds.insert(aid);
        const auto cmds=j.value("commands").toArray();
        if(j.value("status")=="completed"){
            ++good;
            require(j.value("model")=="fixture-editor"&&clips.size()==2&&cmds.size()==1&&clips.last().toObject().value("track")=="subtitle"&&
                clips.last().toObject().value("text")=="浅色方块"&&clips.last().toObject().value("startMs").toInteger()==0&&
                clips.last().toObject().value("durationMs").toInteger()==1500,"actual grounded native caption saved");
            const auto sid=jid+"/"+cmds.first().toObject().value("stepId").toString();
            require(db.applied(sid)&&db.applied("delta/"+pid+"/"+sid)&&db.hasRoundEdits(pid,jid),"actual native caption receipt");
        }else{
            ++bad;
            require(j.value("status")=="failed"&&j.value("error").toString().contains("字幕证据")&&clips.size()==1&&cmds.isEmpty(),
                "unsupported caption failed alone; no unapproved writing");
            const auto h=db.history(pid,10,false);
            require(h.size()==1&&h.first().toObject().value("roundId")==jid,"rejected child's only native write is initial authorized import");
        }
    }
    require(good==goodCount&&bad==badCount,"exact actual complete/failed child counts");
    if(summary){
        const auto wanted=QStringLiteral("已保存 %1 项草稿，%2 项未完成。").arg(goodCount).arg(badCount);
        int actual=0;
        for(auto v:db.list("chat/home")){
            const auto m=v.toObject();
            if(m.value("role")=="assistant"&&m.value("replyTo")==mid&&m.value("text")==wanted)++actual;
        }
        require(actual==1,"truthful unique aggregate native saved-and-failed count");
    }
}
}

int main(int argc,char**argv){
    QGuiApplication app(argc,argv);
    try{
        const auto capture=qEnvironmentVariable("ANTCUT_HOME_BATCH_CAPTURE");
        QTemporaryDir area(capture.isEmpty()?QDir::temp().filePath("home-sibling-XXXXXX"):capture+"/fixture-XXXXXX");
        area.setAutoRemove(capture.isEmpty());qInfo()<<"fixture"<<area.path();require(area.isValid(),"private fixture");
        const auto source=area.filePath("源片.mp4");
#ifdef Q_OS_WIN
        constexpr auto encoder="libopenh264";
#else
        constexpr auto encoder="libx264";
#endif
        require(QProcess::execute("ffmpeg",{"-nostdin","-v","error","-f","lavfi","-i","color=blue:s=160x96:r=25:d=2",
            "-vf","drawbox=x=30:y=20:w=45:h=40:color=white:t=fill","-an","-threads","1","-c:v",encoder,"-pix_fmt","yuv420p",source})==0,"real native source fixture");
        const auto sha=hashFile(source);QVariantList urls;
        for(int n=0;n<4;++n){const auto path=area.filePath(QString("素材 %1.mp4").arg(n));require(QFile::copy(source,path),"separate actual source path");urls.append(QUrl::fromLocalFile(path));}
        Endpoint endpoint;MediaEngine media;const auto root=area.filePath("library");Studio studio(root,&media);
        require(studio.saveConnection({{"id","fixture"},{"name","回环模型"},{"kind","api"},{"model","fixture-editor"},
            {"visionModel","fixture-editor"},{"visionAuto",false},{"endpoint",endpoint.url()}}),studio.error());
        require(studio.selectChatModel("fixture","fixture-editor",false)&&studio.selectChatModel("fixture","fixture-manager",true),studio.error());
        const QString first="分别用儿童手工风格剪辑这四个视频，不要导出。";
        studio.attachUrls(urls);require(studio.send(first),studio.error());
        waitFor([&]{return endpoint.pendingEdits.size()==2;},"two true held child planners");
        endpoint.badCaption=true;endpoint.releaseOne();endpoint.badCaption=false;
        waitFor([&]{const Store db(root,Store::Access::ReadOnly);for(auto v:children(db,first))if(v.toObject().value("status")=="failed")return true;return false;},"first actual invalid caption rejected");
        {
            const Store db(root,Store::Access::ReadOnly);const auto rows=children(db,first);const auto mid=actualParent(db,rows);
            // This is the exact production bug: setting the shared message
            // error here revokes three independently authorized sibling jobs.
            require(rows.size()==4&&db.get("chat/home",mid).value("status")=="running","one invalid child prematurely revoked current owner authorization for independent siblings");
        }
        endpoint.releaseAll();waitFor([&]{return studio.homePlans().isEmpty()&&!studio.busy();},"other three independent children terminal");
        QHash<QString,QJsonObject> saved;QString foreign;
        {
            const Store db(root,Store::Access::ReadOnly);assertResult(db,first,3,1,sha);
            for(auto v:children(db,first)){const auto j=v.toObject();const auto pid=j.value("projectId").toString();const auto doc=db.get("documents",pid);saved.insert(pid,doc);if(j.value("status")=="completed"&&foreign.isEmpty())foreign=doc.value("clips").toArray().first().toObject().value("id").toString();}
            require(endpoint.managers==QStringList{"fixture-manager"}&&endpoint.edits==QStringList(4,"fixture-editor"),"one invalid plus three valid actual model routes");
        }
        require(!foreign.isEmpty(),"actual peer row");
        const QString last="分别用儿童解说风格剪辑这两个视频，不要导出。";
        endpoint.holdEdits=true;studio.attachUrls(urls.mid(0,2));require(studio.send(last),studio.error());
        waitFor([&]{return endpoint.pendingEdits.size()==2;},"actual held last-failure control");
        endpoint.releaseOne();waitFor([&]{const Store db(root,Store::Access::ReadOnly);for(auto v:children(db,last))if(v.toObject().value("status")=="completed")return true;return false;},"actual valid sibling saved before final failure");
        endpoint.badCaption=true;endpoint.releaseAll();endpoint.badCaption=false;
        waitFor([&]{return studio.homePlans().isEmpty()&&!studio.busy();},"last invalid isolated");
        {const Store db(root,Store::Access::ReadOnly);assertResult(db,last,1,1,sha);}
        // Explicit whole-turn cancellation is different from a child error.
        const QString cancelled="分别用儿童手作风格剪辑这两个视频，不要导出。";
        endpoint.holdEdits=true;studio.attachUrls(urls.mid(0,2));require(studio.send(cancelled),studio.error());
        waitFor([&]{return endpoint.pendingEdits.size()==2;},"actual held cancellation controls");
        QHash<QString,QJsonObject> cancelBefore;
        {const Store db(root,Store::Access::ReadOnly);for(auto v:children(db,cancelled)){const auto j=v.toObject();const auto pid=j.value("projectId").toString();cancelBefore.insert(pid,db.get("documents",pid));}}
        studio.stopTask();endpoint.releaseAll();
        QElapsedTimer pump; pump.start();while(pump.elapsed()<350){QCoreApplication::processEvents(QEventLoop::AllEvents,20);QThread::msleep(4);}
        {const Store db(root,Store::Access::ReadOnly);const auto rows=children(db,cancelled);require(rows.size()==2,"actual cancellation children");
         for(auto v:rows){const auto j=v.toObject();const auto pid=j.value("projectId").toString();require(j.value("status")=="paused"&&db.get("documents",pid)==cancelBefore.value(pid),"late callback after explicit stop cannot revive write");}
         require(db.get("chat/home",rows.first().toObject().value("messageId").toString()).value("status")=="stopped","explicit owner stop remains stopped");}
        studio.resumeQueue();waitFor([&]{return studio.homePlans().isEmpty()&&!studio.busy();},"explicit stopped jobs retired");
        // New actual current scope cannot be substituted by an old child or
        // peer project row, even now that ordinary sibling failure is isolated.
        const QString stale="第一组请用儿童解说风格剪辑这两个视频，不要导出。";
        endpoint.holdEdits=true;studio.attachUrls(urls.mid(0,2));require(studio.send(stale),studio.error());
        waitFor([&]{return endpoint.pendingEdits.size()==2;},"actual held stale marker and foreign row");
        QHash<QString,QJsonObject> staleBefore;QString removed;
        {Store db(root);for(auto v:children(db,stale)){auto j=v.toObject();const auto pid=j.value("projectId").toString();staleBefore.insert(pid,db.get("documents",pid));if(removed.isEmpty()){removed=j.value("id").toString();j.remove("homeChildBasis");db.put("jobs",removed,j);}}}
        endpoint.foreignClip=foreign;endpoint.releaseAll();
        waitFor([&]{return studio.homePlans().isEmpty()&&!studio.busy();},"old marker and foreign project denied");
        {const Store db(root,Store::Access::ReadOnly);for(auto v:children(db,stale)){const auto j=v.toObject();const auto pid=j.value("projectId").toString();require(j.value("status")=="failed"&&db.get("documents",pid)==staleBefore.value(pid),"old/foreign scope cannot acquire authorization");}
         for(auto it=saved.constBegin();it!=saved.constEnd();++it)require(db.get("documents",it.key())==it.value(),"old independent saved project never modified by other groups");}
        require(studio.exportTasks().isEmpty()&&endpoint.violations.isEmpty(),"no unauthorized side effect or wrong model");
        qInfo("HOME_BATCH_SIBLING_NATIVE actual 3/4 first-failure and 1/2 last-failure captions, durable receipts and truthful grouped partial counts, 2 stopped-late and 2 stale/foreign rejects");
    }catch(const std::exception&e){std::fprintf(stderr,"home_batch_sibling_isolation_actual: %s\n",e.what());return 1;}
    return 0;
}
