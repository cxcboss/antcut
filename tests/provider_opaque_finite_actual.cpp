// Independent synthetic capture through the actual Studio + helper + loopback
// transport. No external service, user files or held-out answer fixtures.
#define main chat_routing_original_main
#include "chat_routing.cpp"
#undef main
#include <iostream>
#include "core/edits.h"

namespace {
void waitFor(const std::function<bool()>&ready){
    QElapsedTimer t;t.start();while(!ready()){
        require(t.elapsed()<90000,"opaque finite actual timeout");
        QCoreApplication::processEvents(QEventLoop::AllEvents,10);QThread::msleep(5);
    }
}
bool done(const QJsonObject&j){return QStringList{"completed","awaiting_input","failed","cancelled","paused"}.contains(j.value("status").toString());}
QString source(const QTemporaryDir&dir,const QString&name,const QString&color,int hz){
    const auto path=dir.filePath(name);
#ifdef Q_OS_WIN
    const QString encoder="libopenh264";
#else
    const QString encoder="libx264";
#endif
    require(QProcess::execute("ffmpeg",{"-nostdin","-v","error","-y","-f","lavfi","-i",
        "color="+color+":s=160x90:r=25:d=3","-f","lavfi","-i",
        QString("sine=frequency=%1:sample_rate=48000:duration=3").arg(hz),
        "-c:v",encoder,"-pix_fmt","yuv420p","-c:a","aac","-t","3",path})==0,"synthetic media");
    return path;
}
void actual(){
    QTemporaryDir tmp;require(tmp.isValid(),"temporary fixture");
    const auto targetPath=source(tmp,"finite-target.mp4","blue",700),peerPath=source(tmp,"PEER_PRIVATE.mp4","green",1100);
    MediaEngine media;Studio studio(tmp.filePath("state"),&media);Store db(tmp.filePath("state"));Endpoint endpoint;
    require(studio.saveConnection({{"id","finite-loopback"},{"name","finite projection capture"},{"kind","api"},{"model","model-alpha"},
        {"vision",false},{"endpoint",endpoint.url()}}),studio.error());
    studio.newProject("synthetic active");const auto pid=studio.projectId();
    studio.setActiveConnectionId("local");studio.importUrls({QUrl::fromLocalFile(targetPath),QUrl::fromLocalFile(peerPath)});
    waitFor([&]{return studio.timelineClips().size()==2&&!studio.busy();});
    studio.setActiveConnectionId("finite-loopback");
    const auto initial=db.get("documents",pid);const auto rows=initial.value("clips").toArray();const auto target=rows[0].toObject(),peer=rows[1].toObject();
    require(target.value("startMs")==0&&target.value("volume")==1&&target.value("durationMs")==3000,"initial actual target");
    const auto cid=target.value("id").toString(),peerId=peer.value("id").toString();
    const auto send=[&](const QString&p){
        QSet<QString> old;for(auto v:db.list("jobs"))old.insert(v.toObject().value("id").toString());
        require(studio.send(p),studio.error());QString jid;
        waitFor([&]{for(auto v:db.list("jobs")){auto j=v.toObject();if(j.value("prompt")==p&&!old.contains(j.value("id").toString()))jid=j.value("id").toString();}return !jid.isEmpty();});
        waitFor([&]{return endpoint.pending||done(db.get("jobs",jid));});
        require(endpoint.pending,"actual finite operation did not reach loopback: "+QString::fromUtf8(QJsonDocument(db.get("jobs",jid)).toJson(QJsonDocument::Compact)));
        require(endpoint.lastPlan.value("prompt")==p&&endpoint.imageCount==0,"actual owner literal, no media upload");
        const auto payload=endpoint.lastPlan;
        const auto bytes=QString::fromUtf8(QJsonDocument(payload).toJson(QJsonDocument::Compact));
        for(const auto &id:{pid,cid,peerId,target.value("assetId").toString(),peer.value("assetId").toString(),targetPath,peerPath,QString("PEER_PRIVATE")})
            require(!bytes.contains(id),"raw identity or private peer on actual wire");
        const auto project=payload.value("project").toObject();const auto clips=project.value("clips").toArray(),assets=project.value("assets").toArray();
        require(project.value("id").toString().startsWith("P")&&clips.size()==1&&assets.size()==1,"actual one row and related asset only");
        const auto alias=clips.first().toObject().value("id").toString();
        require(alias.startsWith("C")&&clips.first().toObject().value("assetId")==assets.first().toObject().value("id")&&assets.first().toObject().value("id").toString().startsWith("A"),"actual namespace linkage");
        return qMakePair(jid,alias);
    };
    const auto answer=[&](const QString&jid,const QJsonArray&commands){
        endpoint.answer(4,0,QString::fromUtf8(QJsonDocument(QJsonObject{{"reply","synthetic response"},{"commands",commands}}).toJson(QJsonDocument::Compact)));
        waitFor([&]{return done(db.get("jobs",jid));});
        return db.get("jobs",jid);
    };
    auto current=db.get("documents",pid);
    const auto [gainJob,gainAlias]=send("把第1段视频的音量设置为50%");
    auto j=answer(gainJob,QJsonArray{QJsonObject{{"type","volume"},{"clipId",gainAlias},{"volume",.5}}});
    current=db.get("documents",pid);
    require(j.value("status")=="completed"&&ScopeEvidence::referenceRow(current,cid).value("volume")==.5&&ScopeEvidence::referenceRow(current,peerId)==peer&&db.hasRoundEdits(pid,gainJob),"actual lawful gain and receipt");
    const auto [trimJob,trimAlias]=send("把第1段视频开头剪掉1秒");
    require(trimAlias!=gainAlias,"unique per request");
    j=answer(trimJob,QJsonArray{QJsonObject{{"type","trim"},{"clipId",trimAlias},{"inMs",1000},{"durationMs",2000}}});
    current=db.get("documents",pid);
    require(j.value("status")=="completed"&&ScopeEvidence::referenceRow(current,cid).value("inMs")==1000&&ScopeEvidence::referenceRow(current,cid).value("durationMs")==2000&&ScopeEvidence::referenceRow(current,peerId)==peer&&db.hasRoundEdits(pid,trimJob),"actual lawful trim and receipt");
    studio.perform("subtitle",{{"text","手工保留"},{"startMs",100},{"durationMs",700}});
    const auto manual=db.get("documents",pid);
    const auto [tailJob,tailAlias]=send("保留我手动加的字幕不动，把最后一段视频的结尾再剪短一秒。");
    j=answer(tailJob,QJsonArray{QJsonObject{{"type","trim"},{"clipId",tailAlias},{"inMs",0},{"durationMs",2000}}});
    auto expected=manual;
    Edit::apply(expected,"trim",{{"clipId",peerId},{"inMs",0},{"durationMs",2000}});
    require(j.value("status")=="completed"&&db.get("documents",pid)["clips"]==expected["clips"],
            "manual subtitle or previous shot changed during continuation: "+j.value("status").toString()+j.value("error").toString());
    studio.undo();
    require(db.get("documents",pid)["clips"]==manual["clips"],"handoff undo");
    // Actual fresh HTTP negative turns, using distinct legitimate owner
    // requests. Never approve raw/previous/foreign opaque references or
    // extra nested identity-bearing fields, even when intent would otherwise
    // authorize a single gain change.
    const auto rejected=[&](const QString&prompt,const std::function<QJsonObject(const QString&)>&make){
        const auto before=db.get("documents",pid);
        const auto [jobId,newAlias]=send(prompt);
        require(newAlias!=gainAlias&&newAlias!=trimAlias,"fresh random alias after prior completed turns");
        const auto bad=answer(jobId,QJsonArray{make(newAlias)});
        require(bad.value("status")=="failed"&&!db.hasRoundEdits(pid,jobId)&&db.get("documents",pid)==before,
            "actual unsafe candidate rejected with zero prior draft/round change");
    };
    rejected("把第1段视频的音量设置为32%",[&](const QString&){return QJsonObject{{"type","volume"},{"clipId",cid},{"volume",.32}};});
    rejected("把第1段视频的音量设置为33%",[&](const QString&){return QJsonObject{{"type","volume"},{"clipId",gainAlias},{"volume",.33}};});
    rejected("把第1段视频的音量设置为34%",[&](const QString&a){return QJsonObject{{"type","volume"},{"clipId",a},{"volume",.34},{"assetId",peer.value("assetId")}};});
    rejected("把第1段视频的音量设置为35%",[&](const QString&a){return QJsonObject{{"type","volume"},{"clipId",a},{"volume",.64}};});

}
}
#ifndef ANTCUT_OPAQUE_FINITE_FIXTURE_LIBRARY
int main(int argc,char**argv){
    for(auto k:{"ANTCUT_TYPED_INTENT_ENABLE","ANTCUT_STRUCTURED_INTENT_ENABLE","ANTCUT_CREATIVE_DRAFT_ENABLE","ANTCUT_TARGET_ENABLE","ANTCUT_TYPED_SESSION_ENABLE","ANTCUT_FINITE_SOURCE_FRESH_ENABLE"})qputenv(k,"0");
    QGuiApplication app(argc,argv);
    try{actual();std::cout<<"opaque finite actual capture and native gain/trim passed\n";return 0;}
    catch(const std::exception&e){std::cerr<<e.what()<<"\n";return 1;}
}

#endif
