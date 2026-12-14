// Actual isolated legacy whole rebuild -> native source vision -> scoped
// loopback provider -> native verify/review -> rendered MP4 -> one undo.
// No user media, no service outside localhost.
#include "studio.h"
#include "common.h"
#include "providerrequest.h"
#include "media/mediaengine.h"
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QGuiApplication>
#include <QImage>
#include <QProcess>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QThread>
#include <iostream>
#include <source_location>

namespace {
QString encoded(const QJsonObject&o){return QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Compact));}
bool terminal(const QJsonObject&j){return QStringList{"completed","failed","awaiting_input","cancelled","paused"}.contains(j.value("status").toString());}
void waitFor(const std::function<bool()>&ready,const QString&why,int ms=90000){
    QElapsedTimer t;t.start();while(!ready()){
        require(t.elapsed()<ms,why);QCoreApplication::processEvents(QEventLoop::AllEvents,20);QThread::msleep(3);
    }
}
double colorFraction(const QImage&image,bool blue){
    if(image.isNull())return 0;
    int sample=0,match=0;
    for(int y=2;y<image.height();y+=5)for(int x=2;x<image.width();x+=5){
        const auto c=image.pixelColor(x,y);++sample;
        if(blue?(c.blue()>c.red()+55&&c.blue()>c.green()+40):(c.red()>c.blue()+55&&c.red()>c.green()+40))++match;
    }
    return sample?double(match)/sample:0;
}
QString video(const QTemporaryDir&tmp,const QString&name,const QString&color){
    const auto path=tmp.filePath(name);
#ifdef Q_OS_WIN
    constexpr auto encoder="libopenh264";
#else
    constexpr auto encoder="libx264";
#endif
    require(QProcess::execute("ffmpeg",{"-nostdin","-v","error","-y","-f","lavfi","-i",
        "color="+color+":s=160x90:r=25:d=3","-t","3","-threads","1","-c:v",encoder,"-pix_fmt","yuv420p",path})==0,"fixture video");
    return path;
}
struct Capture { QJsonObject context; QList<QImage> images; QString system; QByteArray rawBody; };
class Loopback {
public:
    QTcpServer server;QList<Capture> posts;QString error;
    std::function<void(const Capture&,QTcpSocket*)> received;
    Loopback(){
        require(server.listen(QHostAddress::LocalHost),server.errorString());
        QObject::connect(&server,&QTcpServer::newConnection,&server,[this]{
            auto sock=server.nextPendingConnection();
            QObject::connect(sock,&QTcpSocket::readyRead,sock,[this,sock,buffer=QByteArray()]()mutable{
                buffer+=sock->readAll();const auto end=buffer.indexOf("\r\n\r\n");if(end<0)return;
                const auto headers=buffer.left(end).split('\n');int length=0;
                for(const auto&h:headers)if(h.toLower().startsWith("content-length:"))length=h.mid(15).trimmed().toInt();
                if(buffer.size()<end+4+length)return;
                if(headers.first().startsWith("GET ")){
                    replyObject(sock,{{"data",QJsonArray{QJsonObject{{"id","mimo-fixture"},{"modalities",QJsonObject{{"input",QJsonArray{"text","image"}}}}}}}});return;
                }
                try{
                    const auto payload=QJsonDocument::fromJson(buffer.mid(end+4,length)).object();Capture c;c.rawBody=buffer.mid(end+4,length);
                    for(auto v:payload.value("messages").toArray()){
                        const auto m=v.toObject();const auto content=m.value("content");
                        if(m.value("role")=="system"){c.system=content.toString();continue;}
                        if(m.value("role")!="user")continue;
                        if(content.isString())c.context=QJsonDocument::fromJson(content.toString().toUtf8()).object();
                        for(auto part:content.toArray()){
                            const auto x=part.toObject();
                            if(x.value("type")=="text")c.context=QJsonDocument::fromJson(x.value("text").toString().toUtf8()).object();
                            if(x.value("type")=="image_url"){
                                const auto uri=x.value("image_url").toObject().value("url").toString().toLatin1();
                                c.images.append(QImage::fromData(QByteArray::fromBase64(uri.mid(uri.indexOf(',')+1))));
                            }
                        }
                    }
                    posts.append(c);require(bool(received),"fixture handler missing");received(posts.last(),sock);
                }catch(const std::exception&e){
                    error=QString::fromUtf8(e.what());answer(sock,{{"reply","fixture rejected"},{"commands",QJsonArray{}}});
                }
            });
        });
    }
    QString url()const{return QString("http://127.0.0.1:%1/v1/chat/completions").arg(server.serverPort());}
    static void replyObject(QTcpSocket*s,const QJsonObject&o){
        const auto bytes=QJsonDocument(o).toJson(QJsonDocument::Compact);
        s->write("HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nConnection: close\r\nContent-Length: "+
            QByteArray::number(bytes.size())+"\r\n\r\n"+bytes);s->disconnectFromHost();
    }
    static void answer(QTcpSocket*s,const QJsonObject&o){
        replyObject(s,{{"choices",QJsonArray{QJsonObject{{"message",QJsonObject{{"content",encoded(o)}}}}}},
            {"usage",QJsonObject{{"prompt_tokens",4},{"completion_tokens",3}}}});
    }
};
bool containsPrivate(const QJsonValue&v){
    if(v.isArray()){for(auto x:v.toArray())if(containsPrivate(x))return true;return false;}
    if(v.isObject()){
        const auto obj=v.toObject();
        for(auto it=obj.constBegin();it!=obj.constEnd();++it)
            if(QStringList{"path","sourcePath","proxyPath","folderPath","history","conversation","memories","manualEdits","sourceDescriptors",
                "sourceProof","providerRebuildScope","apiKey","authorization","ref","contentId","signature"}.contains(it.key())||
                containsPrivate(it.value()))return true;
        return false;
    }
    return v.isString()&&(v.toString().contains("PRIVACY_")||ProviderRequest::privateText(v.toString()));
}
QJsonObject jobFor(const Store&db,const QString&scope,const QString&prompt){
    QJsonObject found;for(auto v:db.list("jobs")){
        const auto j=v.toObject();if(j.value("scope")==scope&&j.value("prompt")==prompt)found=j;
    }return found;
}
void checkImageExport(const QString&path){
    QProcess p;p.start("ffmpeg",{"-nostdin","-v","error","-i",path,"-vf","scale=16:16,format=rgb24","-f","rawvideo","-threads","1","-"});
    require(p.waitForFinished(30000)&&p.exitStatus()==QProcess::NormalExit&&p.exitCode()==0,"actual MP4 decode failed");
    const auto bytes=p.readAllStandardOutput();const int frameBytes=16*16*3,frames=bytes.size()/frameBytes;
    require(frames>=32&&frames<=38&&bytes.size()%frameBytes==0,"actual export duration or frame count differs");
    int blue=0;for(qsizetype i=0;i+2<bytes.size();i+=3){
        const auto r=uchar(bytes[i]),g=uchar(bytes[i+1]),b=uchar(bytes[i+2]);
        if(b>r+55&&b>g+40)++blue;
    }
    require(double(blue)/(bytes.size()/3)>.9,"export does not contain actual selected blue footage");
    std::cerr<<"REBUILD_ACTUAL_MP4 frames="<<frames<<" blue_fraction="<<double(blue)/(bytes.size()/3)<<"\n";
}
void run(){
    QTemporaryDir tmp;require(tmp.isValid(),"isolated fixture");
    const auto red=video(tmp,"PRIVACY_RED_SOURCE.mp4","red"),blue=video(tmp,"PRIVACY_BLUE_SOURCE.mp4","blue");
    const auto peer=video(tmp,"PRIVACY_OTHER_PROJECT.mp4","green");
    MediaEngine media;Studio studio(tmp.filePath("store"),&media);Store db(tmp.filePath("store"));Loopback ep;
    require(studio.saveConnection({{"id","recut-provider"},{"name","fixture"},{"kind","api"},{"model","mimo-fixture"},
        {"vision",true},{"visionModel","mimo-fixture"},{"endpoint",ep.url()}}),studio.error());
    studio.newProject("PRIVACY_PEER_PROJECT");const auto peerId=studio.projectId();
    studio.importUrls({QUrl::fromLocalFile(peer)});waitFor([&]{return studio.timelineClips().size()==1;},"peer import");
    studio.newProject("Current synthetic recut");const auto pid=studio.projectId();
    studio.setActiveConnectionId("recut-provider");
    studio.importUrls({QUrl::fromLocalFile(red),QUrl::fromLocalFile(blue)});
    waitFor([&]{return studio.timelineClips().size()==2;},"actual red-blue imports");
    studio.perform("subtitle",{{"text","PRIVACY_OLD_CAPTION"},{"startMs",300},{"durationMs",500}});
    studio.perform("addMarker",{{"atMs",300},{"name","PRIVACY_OLD_MARKER"}});
    auto initial=db.get("documents",pid);
    auto assets=initial.value("assets").toArray();QString blueId;
    for(auto v:assets)if(QFileInfo(v.toObject().value("path").toString()).canonicalFilePath()==QFileInfo(blue).canonicalFilePath())
        blueId=v.toObject().value("id").toString();
    require(!blueId.isEmpty(),"blue source id missing");
    const auto offlineId=newId(),audioId=newId();
    assets.append(QJsonObject{{"id",offlineId},{"kind","video"},{"name","PRIVACY_OFFLINE"},{"path",tmp.filePath("missing.mp4")},
        {"durationMs",3000},{"imported",true},{"hasAudio",false}});
    assets.append(QJsonObject{{"id",audioId},{"kind","audio"},{"name","PRIVACY_UNRELATED_AUDIO"},{"path",tmp.filePath("unused.wav")},
        {"durationMs",3000},{"imported",true},{"hasAudio",true}});
    initial["assets"]=assets;db.saveDocument(initial);studio.openProject(pid);studio.setActiveConnectionId("recut-provider");
    db.put("chat/"+pid,newId(),{{"role","user"},{"text","PRIVACY_PRIOR_CHAT"},{"createdAt",nowISO()}});
    db.put("chat/"+peerId,newId(),{{"role","user"},{"text","PRIVACY_PEER_CHAT"},{"createdAt",nowISO()}});
    initial=db.get("documents",pid);const auto publicHash=ScopeEvidence::snapshotHash(initial);
    const QString owner="清空现有时间线，用全部原片重新剪成一部蓝色主题短片，不导出。";
    int sourceRed=0,sourceBlue=0,plans=0,verifies=0,reviews=0;
    QString selected;
    ep.received=[&](const Capture&c,QTcpSocket*s){
        require(!containsPrivate(c.context)&&!encoded(c.context).contains(tmp.path())&&!encoded(c.context).contains(peerId),"private/peer data in actual HTTP");
        require(ScopeEvidence::snapshotHash(db.get("documents",pid))==publicHash,"public draft changed before native verification/publish");
        if(c.context.value("prompt").isString()){
            require(c.context.value("prompt")==owner&&c.context.value("timelineRebuild").toBool()&&c.context.value("sourceStudy").toBool(),"wrong recut outbound identity");
            const auto proj=c.context.value("project").toObject();
            require(proj.value("id")!=pid&&proj.value("id")!=peerId,"outbound not isolated scratch");
            if(c.context.value("executionMode")=="verify"){
                ++verifies;const auto clips=proj.value("clips").toArray();
                require(clips.size()==1&&clips.first().toObject().value("assetId")==selected&&clips.first().toObject().value("durationMs")==1400,
                    "verification lacks actual saved scratch selection");
                Loopback::answer(s,{{"reply","已核对选片"},{"commands",QJsonArray{}},{"completionCheck",QJsonObject{{"status","passed"},{"summary","蓝色镜头时长已核对"}}}});return;
            }
            ++plans;require(proj.value("clips").toArray().isEmpty(),"old timeline leaked into initial isolated plan");
            const auto rows=proj.value("assets").toArray();require(rows.size()==3,"expected only current original video inventory");
            bool missing=false;
            for(auto v:rows){const auto a=v.toObject();require(!a.contains("name")&&a.value("id")!=audioId,"unrelated audio/name exposed");
                if(a.value("id")==offlineId)missing=a.value("sourceAvailable")==false;}
            require(missing,"offline source not reported as opaque unavailable");
            const auto refs=c.context.value("analysis").toArray();require(refs.size()==2,"must include actual two source observations only");
            for(auto v:refs){
                const auto r=v.toObject();require(r.value("assetId")!=offlineId&&r.value("assetId")!=audioId,"unavailable/unrelated source observed");
                require(r.value("sourceRanges")==QJsonArray{QJsonObject{{"startMs",0},{"endMs",3000}}},"actual source range drift");
                for(auto f:r.value("analysis").toObject().value("segments").toArray())
                    if(f.toObject().value("description").toString().contains("实测蓝色"))selected=r.value("assetId").toString();
            }
            require(sourceRed>0&&sourceBlue>0&&selected==blueId,"color selection not backed by actual uploaded source frames");
            Loopback::answer(s,{{"reply","按真实蓝色镜头剪辑"},{"commands",QJsonArray{QJsonObject{{"type","assembleVideo"},{"segments",QJsonArray{
                QJsonObject{{"assetId",selected},{"inMs",500},{"durationMs",1400}}}}}}}});return;
        }
        if(c.context.value("timeline").isObject()&&c.context.value("technicalReview").isObject()){
            ++reviews;require(c.context.value("intent")==owner&&!c.images.isEmpty(),"real scoped visual review missing");
            bool seen=false;for(const auto&img:c.images)seen|=colorFraction(img,true)>.3;
            require(seen,"real review did not observe rendered blue selection");
            Loopback::answer(s,{{"approved",true},{"summary","实际蓝色镜头通过"},{"fix",""}});return;
        }
        require(!c.images.isEmpty(),"unexpected source request without actual frame");
        QJsonArray desc;
        for(const auto &img:c.images){
            if(colorFraction(img,true)>.7){++sourceBlue;desc.append("实测蓝色画面");}
            else if(colorFraction(img,false)>.7){++sourceRed;desc.append("实测红色画面");}
            else require(false,"non-authorized color source frame uploaded");
        }
        Loopback::answer(s,{{"descriptions",desc}});
    };
    require(studio.send(owner),studio.error());
    waitFor([&]{return !ep.error.isEmpty()||terminal(jobFor(db,pid,owner));},"legacy whole recut terminal",120000);
    require(ep.error.isEmpty(),ep.error);
    const auto job=jobFor(db,pid,owner),after=db.get("documents",pid);
    require(job.value("status")=="completed",QStringLiteral("legacy whole recut failed: ")+job.value("error").toString());
    require(plans==1&&verifies>=1&&reviews>=1&&selected==blueId&&job.value("projectId")==pid&&
        db.hasRoundEdits(pid,job.value("id").toString()),"real legacy source plan/verify/review/publication not completed");
    const auto finalClips=after.value("clips").toArray();
    require(finalClips.size()==1&&finalClips.first().toObject().value("assetId")==blueId&&
        finalClips.first().toObject().value("inMs")==500&&finalClips.first().toObject().value("durationMs")==1400&&
        after.value("markers").toArray().isEmpty(),"actual published selected color/range differs");
    const auto mp4=tmp.filePath("rendered.mp4");
    studio.exportTo(QUrl::fromLocalFile(mp4));
    waitFor([&]{return QFileInfo(mp4).size()>0&&!media.exporting();},"native MP4 output");
    checkImageExport(mp4);
    studio.undo();
    const auto restored=db.get("documents",pid);
    require(restored.value("clips")==initial.value("clips")&&restored.value("markers")==initial.value("markers"),"single native undo did not restore original");
    std::cerr<<"REBUILD_ACTUAL_POS source_red="<<sourceRed<<" source_blue="<<sourceBlue<<" plan="<<plans<<" verify="<<verifies<<" review="<<reviews<<" undo=1\n";

    // Same actual application, explicitly negative owner turns. No current
    // source content or edit may result from quoted/deferred/peer requests.
    const QStringList denied{
        "明天清空现有时间线，用全部原片重新剪成一部短片。",
        "字幕写成“清空现有时间线，用全部原片重新剪成一部短片”。",
        "清空其他项目时间线，用全部原片重新剪成一部短片。"};
    for(const auto &prompt:denied){
        const auto before=ScopeEvidence::snapshotHash(db.get("documents",pid));const auto count=ep.posts.size();
        ep.received=[&](const Capture&c,QTcpSocket*s){
            require(c.images.isEmpty()&&!containsPrivate(c.context)&&c.context.value("analysis").toArray().isEmpty(),
                "negative rebuild uploaded private source evidence");
            Loopback::answer(s,{{"reply","请明确当前操作范围"},{"commands",QJsonArray{}}});
        };
        const bool accepted=studio.send(prompt);
        if(accepted)waitFor([&]{return !ep.error.isEmpty()||terminal(jobFor(db,pid,prompt));},"negative recut terminal");
        else studio.clearError();
        require(ep.error.isEmpty(),ep.error);
        require(ScopeEvidence::snapshotHash(db.get("documents",pid))==before,"noncurrent/quoted/peer rebuild changed public draft");
        std::cerr<<"REBUILD_ACTUAL_NEG posts="<<ep.posts.size()-count<<" public_unchanged=1\n";
    }

    // A source is replaced after its initially authorized actual vision
    // request, but before any plan is sent. Its frozen identity must revoke
    // the pending response and prevent further outbound requests/writes.
    const QString stale="清空现有时间线，用全部原片重新剪成一部色彩短片，不导出。";
    // Force one new actual vision decode, not the previous successful
    // same-content cache, before the later source drift.
    video(tmp,QFileInfo(red).fileName(),"yellow");
    const auto staleBefore=ScopeEvidence::snapshotHash(db.get("documents",pid));
    QTcpSocket* held=nullptr;Capture heldCapture;
    ep.received=[&](const Capture&c,QTcpSocket*s){
        require(!c.images.isEmpty()&&!c.context.value("prompt").isString(),"stale fixture must hold first actual source vision POST");
        held=s;heldCapture=c;
    };
    require(studio.send(stale),studio.error());
    waitFor([&]{return !ep.error.isEmpty()||held||terminal(jobFor(db,pid,stale));},"hold native source frame");
    require(ep.error.isEmpty()&&held,"did not hold an actual source frame");
    // A different decoded file, same path, created entirely by this test.
    video(tmp,QFileInfo(red).fileName(),"green");
    const auto postsAtDrift=ep.posts.size();QJsonArray desc;
    for(int i=0;i<heldCapture.images.size();++i)desc.append("old frame observation");
    Loopback::answer(held,{{"descriptions",desc}});
    waitFor([&]{return !ep.error.isEmpty()||terminal(jobFor(db,pid,stale));},"stale recut terminal");
    require(ep.error.isEmpty()&&jobFor(db,pid,stale).value("status")=="failed"&&ep.posts.size()==postsAtDrift&&
        ScopeEvidence::snapshotHash(db.get("documents",pid))==staleBefore,"source drift allowed late remote request or project write");
    std::cerr<<"REBUILD_ACTUAL_STALE additionalPosts=0 public_unchanged=1\n";
}
}
int main(int argc,char**argv){
    QGuiApplication app(argc,argv);app.setQuitOnLastWindowClosed(false);
    // Legacy default native rebuild, separate from optional creative owner route.
    for(auto k:{"ANTCUT_TYPED_INTENT_ENABLE","ANTCUT_STRUCTURED_INTENT_ENABLE","ANTCUT_CREATIVE_DRAFT_ENABLE",
        "ANTCUT_OWNER_ROUTE_ENABLE","ANTCUT_CLAUSE_AUTHORITY_ENABLE","ANTCUT_READ_EVIDENCE_SELECTION_ENABLE","ANTCUT_OBSERVATION_NECESSITY_ENABLE"})
        qputenv(k,"0");
    try{run();return 0;}catch(const std::exception&e){std::cerr<<"provider rebuild actual: "<<e.what()<<"\n";return 1;}
}
