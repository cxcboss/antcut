// Independent existing fixed-placement timeline removal. Synthetic media
// and local loopback only; old product suites unchanged.
#define main old_rebuild_fixture_main
#include "provider_rebuild_actual.cpp"
#undef main
#include "legacyscoped.h"
#include <QPointer>
#include <QCryptographicHash>

namespace {
QJsonObject removeTurn(Studio&s,Store&db,const QString&pid,const QString&prompt){
    require(s.send(prompt),s.error());waitFor([&]{return terminal(jobFor(db,pid,prompt));},"remove terminal: "+prompt);
    return jobFor(db,pid,prompt);
}
QJsonObject proof(Store&db,const QJsonObject&j,const QJsonObject&before,const QJsonObject&after,const QString&target){
    const auto pid=before.value("id").toString(),id=j.value("id").toString();const auto steps=j.value("scopeBoundSteps").toArray();
    require(j.value("status")=="completed"&&j.value("outcomeVerified").toBool()&&steps.size()==1&&!j.contains("typedIntentKey")&&
        !j.value("scopeReferenceAnchor").isObject()&&after.value("revision").toInteger()==before.value("revision").toInteger()+1,
        "exact committed deletion never grants historical anchor");
    const auto entry=steps.first().toObject();const auto sid=entry.value("stepId").toString();const auto receipt=db.get("scopedWriteReceipts",id+"/"+sid);
    const QJsonObject cmd{{"type","remove"},{"clipId",target}};
    require(entry.value("command")==cmd&&receipt.value("beforeHash")==ScopeEvidence::snapshotHash(before)&&
        receipt.value("afterHash")==ScopeEvidence::snapshotHash(after)&&receipt.value("exactResultRows").isArray()&&
        receipt.value("exactResultRows").toArray().isEmpty()&&receipt.value("exactRemovedRow").toObject().value("id")==target&&
        LegacyScoped::removalResultCurrent(j.value("scopeAtSend").toObject(),entry,receipt,after)&&
        db.applied(id+"/"+sid)&&db.applied("delta/"+pid+"/"+id+"/"+sid)&&db.hasRoundEdits(pid,id),"actual no-target removal receipt");
    auto expected=before.value("clips").toArray();const auto at=indexOfId(expected,target);require(at>=0,"before row");
    expected.removeAt(at);require(after.value("clips")==expected&&after.value("assets")==before.value("assets"),"full peer order, timing and asset rows preserved");
    auto forged=receipt;auto stamp=receipt.value("exactRemovedRow").toObject();stamp["index"]=stamp.value("index").toInteger()+1;
    forged["exactRemovedRow"]=stamp;require(!LegacyScoped::removalResultCurrent(j.value("scopeAtSend").toObject(),entry,forged,after),"forged removal stamp refused");
    auto changed=after;auto rows=changed.value("clips").toArray();require(!rows.isEmpty(),"unchanged peer required");
    auto r=rows.at(0).toObject();r["volume"]=.123;rows.replace(0,r);changed["clips"]=rows;
    require(!LegacyScoped::removalResultCurrent(j.value("scopeAtSend").toObject(),entry,receipt,changed),"forged peer change refused");
    return receipt;
}
void zero(Store&db,const QJsonObject&before,const QJsonObject&j){
    const auto pid=before.value("id").toString();
    require(j.value("status")!="completed"&&!db.hasRoundEdits(pid,j.value("id").toString())&&
        ScopeEvidence::snapshotHash(db.get("documents",pid))==ScopeEvidence::snapshotHash(before),"ambiguous/cancelled/stale deletion zero write");
}
QByteArray removeDecode(const QString&path,const QStringList&args){
    QStringList a{"-nostdin","-v","error","-i",path};a.append(args);QProcess p;p.start("ffmpeg",a);
    require(p.waitForFinished(30000)&&p.exitCode()==0,"actual decoded removal output");return p.readAllStandardOutput();
}
double darkTop(const QImage&i){
    require(!i.isNull(),"decoded actual image");int dark=0,total=0;
    for(int y=0;y<i.height()/3;y+=3)for(int x=0;x<i.width();x+=3){const auto c=i.pixelColor(x,y);
        dark+=qMax(c.red(),qMax(c.green(),c.blue()))<24;++total;}
    return double(dark)/qMax(1,total);
}
double rms(const QByteArray&pcm,int from,int n){
    require(pcm.size()>=(from+n)*2,"complete actual audio samples");double e=0;
    for(int i=from;i<from+n;++i){const unsigned v=uchar(pcm[2*i])|(unsigned(uchar(pcm[2*i+1]))<<8);
        const auto x=(v>=32768?double(v)-65536.:double(v))/32768.;e+=x*x;}return std::sqrt(e/n);
}
void runRemove(){
    const auto a=LegacyGrammar::parse("从时间线上删除第二段视频，其他片段保持原位，原文件不删除");
    require(a.valid&&a.operation==LegacyGrammar::Operation::Remove&&a.target.ordinal==2,"whole existing fixed deletion AST");
    require(LegacyGrammar::parse("把第一条字幕删掉，画面不变").operation==LegacyGrammar::Operation::Remove,"caption only AST");
    for(auto p:QStringList{"删除所有视频","删除第二段视频并删除原文件","删除第二段视频，然后第一段静音","如果确认删除第二段视频",
        "删除第二段视频和第三段视频","删除第二段视频后自动收拢","删除第二段原文件","第二段视频剪掉前1秒"})
        require(!LegacyGrammar::removalParse(p).valid,"not a single whole-row removal: "+p);
    QTemporaryDir tmp;require(tmp.isValid(),"isolated removal workspace");
    const auto red=video(tmp,"red.mp4","red"),blue=video(tmp,"blue.mp4","blue"),green=video(tmp,"green.mp4","green");
    const auto bed=tmp.filePath("bed.wav");
    require(QProcess::execute("ffmpeg",{"-nostdin","-v","error","-y","-f","lavfi","-i","sine=frequency=683:sample_rate=48000:duration=9","-c:a","pcm_s16le",bed})==0,"actual independent sound");
    auto bytes=[](const QString&path){QFile f(path);require(f.open(QIODevice::ReadOnly),"actual source bytes");return f.readAll();};
    const QMap<QString,QByteArray> original{{red,bytes(red)},{blue,bytes(blue)},{green,bytes(green)},{bed,bytes(bed)}};
    const auto root=tmp.filePath("state");QString pid,first,middle,last,audio,caption;
    QJsonObject finalDoc;
    {
        MediaEngine media;Studio s(root,&media);Store db(root);s.newProject("Synthetic fixed placement");pid=s.projectId();
        s.importUrls({QUrl::fromLocalFile(red),QUrl::fromLocalFile(blue),QUrl::fromLocalFile(green)});
        waitFor([&]{return s.timelineClips().size()==3&&!s.busy();},"actual three pictures");
        s.importBinUrls({QUrl::fromLocalFile(bed)});waitFor([&]{return s.assets().size()==4&&!s.busy();},"actual independent audio import");
        auto d=db.get("documents",pid);QString aid;for(auto v:d.value("assets").toArray())if(v.toObject().value("kind")=="audio")aid=v.toObject().value("id").toString();
        require(!aid.isEmpty(),"actual audio asset");s.dropTimelineAsset(aid,0,{{"track","audio"}});
        s.perform("subtitle",{{"text","PRIVATE_CAPTION_TEXT"},{"startMs",4000},{"durationMs",600}});
        s.perform("addMarker",{{"atMs",4500},{"name","PRIVATE_MARKER"}});
        const auto baseline=db.get("documents",pid);const auto rows=baseline.value("clips").toArray();
        for(auto v:rows){const auto row=v.toObject();const auto t=row.value("track");
            if(t=="video"){if(first.isEmpty())first=row.value("id").toString();else if(middle.isEmpty())middle=row.value("id").toString();else last=row.value("id").toString();}
            else if(t=="audio")audio=row.value("id").toString();else if(t=="subtitle")caption=row.value("id").toString();}
        require(!first.isEmpty()&&!middle.isEmpty()&&!last.isEmpty()&&!audio.isEmpty()&&!caption.isEmpty(),"actual row roles");
        const auto exportPath=[&](const QString&name){const auto p=tmp.filePath(name);s.exportTo(QUrl::fromLocalFile(p));
            waitFor([&]{return QFileInfo(p).size()>0&&!media.exporting();},"actual fixed removal render");return p;};
        const auto beforeFile=exportPath("before.mp4");
        s.setActiveConnectionId("local");
        auto j=removeTurn(s,db,pid,"从时间线上删除第二段视频，其他片段保持原位，原文件不删除");
        const auto removed=db.get("documents",pid);proof(db,j,baseline,removed,middle);
        require(!j.value("scopeReferenceAnchor").isObject()&&ScopeEvidence::referenceRow(removed,last).value("startMs")==6000&&
            ScopeEvidence::referenceRow(removed,audio)==ScopeEvidence::referenceRow(baseline,audio)&&
            ScopeEvidence::referenceRow(removed,caption)==ScopeEvidence::referenceRow(baseline,caption)&&removed.value("markers")==baseline.value("markers"),
            "real fixed gap no caption/audio/marker shift");
        const auto afterFile=exportPath("after.mp4");
        const auto frame=[&](const QString&path,QString t){return QImage::fromData(removeDecode(path,{"-ss",t,"-frames:v","1","-f","image2pipe","-vcodec","png","-threads","1","-"}));};
        require(colorFraction(frame(beforeFile,"4.1"),true)>.6&&darkTop(frame(afterFile,"4.1"))>.9&&
            colorFraction(frame(afterFile,"1.0"),false)>.8&&!frame(afterFile,"7.0").isNull(),"actual intentional gap and preserved surrounding picture");
        const auto p0=removeDecode(beforeFile,{"-vn","-ar","16000","-ac","1","-f","s16le","-"}),
            p1=removeDecode(afterFile,{"-vn","-ar","16000","-ac","1","-f","s16le","-"});
        for(int x:{16000,64000,112000})require(rms(p0,x,640)>.01&&std::abs(rms(p0,x,640)-rms(p1,x,640))<.0015,"actual independent sound retained inside/outside gap");
        s.undo();require(db.get("documents",pid).value("clips")==baseline.value("clips"),"actual removed full row undo");s.redo();
        require(db.get("documents",pid).value("clips")==removed.value("clips"),"actual fixed removal redo");
        for(auto p:QStringList{"删除第二段视频，第二段视频保持原样","删除第一条字幕，字幕保持原样","删除第一段视频和第二段视频","删除第九段视频"}){
            const auto b=db.get("documents",pid);zero(db,b,removeTurn(s,db,pid,p));}
        // Restore the removed row before independent remote tests.
        s.undo();require(db.get("documents",pid).value("clips")==baseline.value("clips"),"restore actual row");
        // Existing visible name and explicit selected binding are
        // independent locators, not guesses about current array position.
        const auto namedBefore=db.get("documents",pid);
        auto named=removeTurn(s,db,pid,"把名为「green.mp4」的视频删除，其他片段保持原位");
        proof(db,named,namedBefore,db.get("documents",pid),last);
        s.undo();require(db.get("documents",pid).value("clips")==namedBefore.value("clips"),"visible name undo");
        s.setSelectedClipId(first);const auto selectedBefore=db.get("documents",pid);
        auto selected=removeTurn(s,db,pid,"删除所选视频");
        proof(db,selected,selectedBefore,db.get("documents",pid),first);
        s.undo();require(db.get("documents",pid).value("clips")==selectedBefore.value("clips"),"selection undo");
        Loopback ep;require(s.saveConnection({{"id","remove-api"},{"name","synthetic"},{"kind","api"},{"model","mimo-fixture"},
            {"vision",false},{"visionAuto",false},{"endpoint",ep.url()}}),s.error());s.setActiveConnectionId("remove-api");
        const auto current=db.get("documents",pid);
        const QString remoteOwner="把第一条字幕移除，其他内容保持原样";
        ep.received=[&](const Capture&c,QTcpSocket*sock){
            const auto proj=c.context.value("project").toObject();const auto rows=proj.value("clips").toArray();
            const auto row=rows.first().toObject();
            const auto alias=row.value("editRef").toString();
            require(alias.size()==33&&alias.startsWith("C")&&row.value("id")==alias&&
                row.value("track")=="subtitle"&&!c.rawBody.contains(caption.toUtf8()),"opaque caption alias only");
            require(c.context.value("prompt")==remoteOwner&&c.images.isEmpty()&&rows.size()==1&&
                proj.value("assets").toArray().isEmpty()&&!containsPrivate(c.context)&&!c.rawBody.contains("PRIVATE_CAPTION_TEXT")&&
                !c.rawBody.contains("PRIVATE_MARKER")&&!c.rawBody.contains(middle.toUtf8())&&!c.rawBody.contains("removalBeforeRow"),"minimal actual remote removal scope");
            Loopback::answer(sock,{{"reply","candidate"},{"commands",QJsonArray{QJsonObject{{"type","remove"},{"clipId",alias}}}}});
        };
        j=removeTurn(s,db,pid,remoteOwner);const auto noCaption=db.get("documents",pid);proof(db,j,current,noCaption,caption);
        require(ep.posts.size()==1&&ep.error.isEmpty(),"actual remote caption single POST");
        const QString badOwner="删除第一段视频";
        ep.received=[&](const Capture&,QTcpSocket*sock){Loopback::answer(sock,{{"reply","wrong"},
            {"commands",QJsonArray{QJsonObject{{"type","remove"},{"clipId",middle},{"ripple",true}}}}});};
        zero(db,noCaption,removeTurn(s,db,pid,badOwner));
        // Hold a fresh candidate, then cancel. A late accepted HTTP result
        // cannot grant a deletion or recreate a historical target.
        const QString cancelled="从时间线上移除第三段视频";QPointer<QTcpSocket> held;QString alias;
        ep.received=[&](const Capture&c,QTcpSocket*sock){held=sock;alias=c.context.value("project").toObject().value("clips").toArray().first().toObject().value("editRef").toString(last);};
        require(s.send(cancelled),s.error());waitFor([&]{return held||terminal(jobFor(db,pid,cancelled));},"held deletion");
        require(held,"actual held remote request");s.cancelJob(jobFor(db,pid,cancelled).value("id").toString());
        if(held)Loopback::answer(held,{{"reply","late"},{"commands",QJsonArray{QJsonObject{{"type","remove"},{"clipId",alias}}}}});
        waitFor([&]{return terminal(jobFor(db,pid,cancelled));},"cancelled deletion");zero(db,noCaption,jobFor(db,pid,cancelled));
        finalDoc=db.get("documents",pid);
    }
    {
        MediaEngine media;Studio s(root,&media);Store db(root);s.openProject(pid);s.resumeAfterOpen();s.setActiveConnectionId("local");
        require(db.get("documents",pid).value("clips")==finalDoc.value("clips"),"actual cold removed row not replayed");
        s.undo();require(!ScopeEvidence::referenceRow(db.get("documents",pid),caption).isEmpty(),"actual cold removed-caption undo");
        s.redo();require(db.get("documents",pid).value("clips")==finalDoc.value("clips"),"actual cold redo");
        // Independent explicitly located ordinary audio removal is a
        // timeline operation, not deletion of the imported wave file.
        const auto audioBefore=db.get("documents",pid);auto j=removeTurn(s,db,pid,"移除第一条音频，画面保持不变");
        const auto audioAfter=db.get("documents",pid);proof(db,j,audioBefore,audioAfter,audio);
        s.undo();require(db.get("documents",pid).value("clips")==audioBefore.value("clips"),"independent audio undo");
        // Real source metadata drift, not a fabricated receipt. Keep source
        // fixture bytes restored at teardown; no real user source involved.
        const auto beforeDrift=db.get("documents",pid);QFile file(red);require(file.open(QIODevice::Append)&&file.write("drift",5)==5,"actual source drift");file.close();
        zero(db,beforeDrift,removeTurn(s,db,pid,"把第一段视频删掉"));
        require(file.open(QIODevice::WriteOnly|QIODevice::Truncate)&&file.write(original.value(red))==original.value(red).size(),"restore synthetic source");file.close();
    }
    for(auto it=original.constBegin();it!=original.constEnd();++it)require(bytes(it.key())==it.value(),"all source bytes unchanged");
    std::cout<<"LEGACY_EXACT_REMOVE_ACTUAL actual fixed gap, independent audio/caption, receipt, cold and protected source passed\n";
}
}
int main(int argc,char**argv){
    QGuiApplication app(argc,argv);app.setQuitOnLastWindowClosed(false);
    for(auto f:{"ANTCUT_TYPED_INTENT_ENABLE","ANTCUT_STRUCTURED_INTENT_ENABLE","ANTCUT_OWNER_ROUTE_ENABLE","ANTCUT_CLAUSE_AUTHORITY_ENABLE","ANTCUT_CREATIVE_DRAFT_ENABLE","ANTCUT_TARGET_ENABLE","ANTCUT_TYPED_SESSION_ENABLE"})qputenv(f,"0");
    try{runRemove();return 0;}catch(const std::exception&e){std::cerr<<"legacy_exact_remove_actual: "<<e.what()<<std::endl;return 1;}
}
