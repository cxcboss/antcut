// Self-authored synthetic actual native/API/export gate. No evaluation prompts or owner data.
#include "studio.h"
#include "media/mediaengine.h"
#include "legacyscoped.h"
#include <QGuiApplication>
#include <QTemporaryDir>
#include <QElapsedTimer>
#include <QThread>
#include <QTcpServer>
#include <QTcpSocket>
#include <QHostAddress>
#include <QFile>
#include <QDir>
#include <cmath>
#include <cstring>
#include <iostream>
namespace {
void need(bool ok,const QString&why){if(!ok)throw std::runtime_error(why.toStdString());}
bool wait(std::function<bool()>f,int limit=22000){QElapsedTimer t;t.start();while(!f()&&t.elapsed()<limit){QCoreApplication::processEvents(QEventLoop::AllEvents,5);QThread::msleep(1);}return f();}
bool terminal(const QJsonObject&j){return QStringList{"completed","failed","cancelled","awaiting_input"}.contains(j["status"].toString());}
QJsonObject find(Store&db,const QString&pid,const QString&p){for(auto v:db.list("jobs")){const auto j=v.toObject();if(j["projectId"]==pid&&j["prompt"]==p)return j;}return {};}
QString digest(const QString&p){QFile f(p);need(f.open(QIODevice::ReadOnly),"source");return QString::fromLatin1(QCryptographicHash::hash(f.readAll(),QCryptographicHash::Sha256).toHex());}
QJsonObject row(const QJsonObject&d,int n){return d["clips"].toArray().at(n).toObject();}
QJsonObject volume(const QString&id,double v){return {{"type","volume"},{"clipId",id},{"volume",v}};}
class Endpoint {
    QTcpServer server;
    void answer(QTcpSocket*s,const QJsonObject&obj){const auto body=QJsonDocument(obj).toJson(QJsonDocument::Compact);s->write("HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nContent-Length: "+QByteArray::number(body.size())+"\r\nConnection: close\r\n\r\n"+body);s->disconnectFromHost();}
public:
    int posts=0;QByteArray lastPost;QJsonArray commands;
    Endpoint(){need(server.listen(QHostAddress::LocalHost),"loopback listen");
        QObject::connect(&server,&QTcpServer::newConnection,&server,[this]{auto*s=server.nextPendingConnection();
            QObject::connect(s,&QTcpSocket::readyRead,s,[this,s,buffer=QByteArray()]()mutable{
                buffer+=s->readAll();const auto end=buffer.indexOf("\r\n\r\n");if(end<0)return;int n=0;
                for(auto h:buffer.left(end).split('\n'))if(h.toLower().startsWith("content-length:"))n=h.mid(15).trimmed().toInt();
                if(buffer.size()<end+4+n)return;
                if(buffer.startsWith("GET ")){answer(s,{{"data",QJsonArray{QJsonObject{{"id","model-alpha"},{"modalities",QJsonObject{{"input",QJsonArray{"text"}}}}}}}});return;}
                ++posts;lastPost=buffer.mid(end+4,n);
                const auto content=QString::fromUtf8(QJsonDocument(QJsonObject{{"reply","candidate"},{"commands",commands}}).toJson(QJsonDocument::Compact));
                answer(s,{{"id","private-loopback"},{"model","model-alpha"},{"choices",QJsonArray{QJsonObject{{"index",0},{"message",QJsonObject{{"role","assistant"},{"content",content}}},{"finish_reason","stop"}}}},
                    {"usage",QJsonObject{{"prompt_tokens",10},{"completion_tokens",8},{"total_tokens",18}}}});
            });QObject::connect(s,&QTcpSocket::disconnected,s,&QObject::deleteLater);});}
    QString url()const{return QString("http://127.0.0.1:%1/v1").arg(server.serverPort());}
};
QJsonObject turn(Studio&s,Store&db,const QString&pid,const QString&p){need(s.send(p),"send: "+p);need(wait([&]{return terminal(find(db,pid,p));}),"terminal: "+p);const auto j=find(db,pid,p);std::cout<<p.toStdString()<<" => "<<j["status"].toString().toStdString()<<" "<<j["error"].toString().toStdString()<<std::endl;return j;}
void proof(Store&db,const QJsonObject&j,const QJsonObject&before,const QJsonObject&after,const QJsonObject&cmd,bool named=true){
    const auto steps=j["scopeBoundSteps"].toArray();need(j["status"]=="completed"&&steps.size()==1&&!j.contains("typedIntentKey"),"actual exact native route");
    const auto e=steps.first().toObject();const auto pid=j["projectId"].toString(),jid=j["id"].toString(),sid=e["stepId"].toString();const auto r=db.get("scopedWriteReceipts",jid+"/"+sid);
    need(e["command"]==cmd&&r["beforeHash"]==ScopeEvidence::snapshotHash(before)&&r["afterHash"]==ScopeEvidence::snapshotHash(after)&&r["exactResultHash"]==LegacyScoped::resultHash(before,after,cmd)&&
        db.applied(jid+"/"+sid)&&db.applied("delta/"+pid+"/"+jid+"/"+sid)&&db.hasRoundEdits(pid,jid)&&after["revision"].toInteger()==before["revision"].toInteger()+1,"native receipt/current CAS/result");
    need(j["analysis"].toArray().isEmpty()&&j["analysisRanges"].toObject().isEmpty(),"unrelated analysis");
    if(named){const auto p=j["scopeAtSend"].toObject()["exactLegacyPlan"].toObject()["ownerLocator"].toObject();need(p["targetId"]==cmd["clipId"]&&p["labelHash"].toString().size()==64,"host visible label proof");}
}
void zero(Store&db,const QJsonObject&j,const QJsonObject&before,bool read=false){const auto pid=before["id"].toString(),jid=j["id"].toString();
    need((read||j["status"]!="completed")&&ScopeEvidence::snapshotHash(db.get("documents",pid))==ScopeEvidence::snapshotHash(before)&&!db.hasRoundEdits(pid,jid),"unexpected native write");
    for(auto v:j["scopeBoundSteps"].toArray()){const auto sid=v.toObject()["stepId"].toString();need(db.get("scopedWriteReceipts",jid+"/"+sid).isEmpty()&&!db.applied(jid+"/"+sid),"unexpected receipt");}}
void exportActual(Studio&s,const QString&p){s.exportTo(QUrl::fromLocalFile(p));need(wait([&]{return QFileInfo(p).size()>1000&&!s.busy();},30000),"actual export");need(QProcess::execute("ffmpeg",{"-nostdin","-v","error","-xerror","-i",p,"-f","null","-"})==0,"complete MP4 decode");}
QList<double> amplitudes(const QString&p,double start,const QList<int>&freq){QProcess proc;proc.start("ffmpeg",{"-nostdin","-v","error","-ss",QString::number(start),"-i",p,"-t","1.5","-map","0:a:0","-ac","1","-ar","8000","-f","f32le","-"});
    need(proc.waitForFinished(30000)&&proc.exitCode()==0,"PCM decode");const auto b=proc.readAllStandardOutput();const auto n=b.size()/4;need(n>=8000,"PCM window");QList<double>out;
    for(auto hz:freq){double re=0,im=0;for(qsizetype i=0;i<n;++i){float x;memcpy(&x,b.constData()+4*i,4);const double a=2*3.14159265358979323846*hz*i/8000.;re+=x*std::cos(a);im+=x*std::sin(a);}out.append(2*std::sqrt(re*re+im*im)/n);}return out;}
void pcm(const QString&before,const QString&after){const auto a=amplitudes(before,6.5,{700,1200}),b=amplitudes(after,6.5,{700,1200});need(a[0]>.005&&a[1]>.005&&b[0]/a[0]<.06&&std::abs(b[1]/a[1]-1)<.1,"named target mute/protected simultaneous source PCM");
    std::cout<<"named mute PCM target ratio="<<b[0]/a[0]<<" protected audio ratio="<<b[1]/a[1]<<std::endl;
    for(auto x:QList<QPair<double,int>>{{.5,300},{3.5,500},{9.5,900}}){const auto u=amplitudes(before,x.first,{x.second}).first(),v=amplitudes(after,x.first,{x.second}).first();need(u>.005&&std::abs(v/u-1)<.1,"protected peer PCM");std::cout<<"protected "<<x.second<<" ratio="<<v/u<<std::endl;}}
}
int main(int argc,char**argv){QGuiApplication app(argc,argv);app.setQuitOnLastWindowClosed(false);
    for(auto f:{"ANTCUT_TYPED_INTENT_ENABLE","ANTCUT_STRUCTURED_INTENT_ENABLE","ANTCUT_OWNER_ROUTE_ENABLE","ANTCUT_CLAUSE_AUTHORITY_ENABLE","ANTCUT_CREATIVE_DRAFT_ENABLE","ANTCUT_TARGET_ENABLE","ANTCUT_TYPED_SESSION_ENABLE"})qputenv(f,"0");
    try{QTemporaryDir a;need(a.isValid(),"synthetic scratch");QStringList videos,sources,hashes;
#ifdef Q_OS_WIN
        const auto encoder="libopenh264";
#else
        const auto encoder="libx264";
#endif
        for(int i=0;i<4;++i){const auto p=a.filePath(QString("synthetic-source-%1.mp4").arg(i));need(QProcess::execute("ffmpeg",{"-nostdin","-v","error","-f","lavfi","-i",QString("color=%1:s=160x90:r=25:d=3").arg(QStringList{"green","blue","red","yellow"}.at(i)),"-f","lavfi","-i",QString("sine=frequency=%1:sample_rate=48000:duration=3").arg(300+200*i),"-c:v",encoder,"-pix_fmt","yuv420p","-c:a","aac","-t","3",p})==0,"video fixture");videos.append(p);sources.append(p);}
        const auto audio=a.filePath("synthetic-independent.wav");need(QProcess::execute("ffmpeg",{"-nostdin","-v","error","-f","lavfi","-i","sine=frequency=1200:sample_rate=48000:duration=3","-c:a","pcm_s16le",audio})==0,"audio fixture");sources.append(audio);for(auto p:sources)hashes.append(digest(p));
        const auto root=a.filePath("state");QDir().mkpath(root);QString pid,first,second,target,ordinalName,audioId,targetAsset;
        {MediaEngine media;Studio s(root,&media);Store db(root);s.newProject("Synthetic literal identity");QVariantList u;for(auto p:videos)u.append(QUrl::fromLocalFile(p));s.importUrls(u);pid=s.projectId();need(wait([&]{return db.get("documents",pid)["clips"].toArray().size()==4;}),"actual video import");
        s.importBinUrls(QVariantList{QUrl::fromLocalFile(audio)});need(wait([&]{return db.get("documents",pid)["assets"].toArray().size()==5;}),"actual audio import");auto d=db.get("documents",pid);QString aid;for(auto v:d["assets"].toArray())if(v.toObject()["path"]==QFileInfo(audio).canonicalFilePath())aid=v.toObject()["id"].toString();need(!aid.isEmpty(),"audio asset identity");
        s.perform("addClip",{{"assetId",aid},{"track","audio"},{"startMs",6000},{"durationMs",3000},{"volume",.45}});d=db.get("documents",pid);need(d["clips"].toArray().size()==5,"actual native independent audio");
        first=row(d,0)["id"].toString();second=row(d,1)["id"].toString();target=row(d,2)["id"].toString();ordinalName=row(d,3)["id"].toString();audioId=row(d,4)["id"].toString();targetAsset=row(d,2)["assetId"].toString();
        s.perform("volume",{{"clipId",target},{"volume",.8}});
        }
        // Actual imported media/rows; synthetic persisted labels exercise the
        // UI-visible row.text/asset.name precedence without assuming a rename UI exists.
        {Store db(root);auto d=db.get("documents",pid);auto rows=d["clips"].toArray(),assets=d["assets"].toArray();
         const QStringList labels{"隐藏源名-A","中场-B","08号镜头","第2段视频","08号镜头"};
         for(int i=0;i<rows.size();++i){auto r=rows.at(i).toObject();if(i==0){r["text"]="真实开场-A";r["name"]="隐藏row名";rows.replace(i,r);}for(int k=0;k<assets.size();++k){auto x=assets.at(k).toObject();if(x["id"]==r["assetId"]){x["name"]=labels.at(i);assets.replace(k,x);}}}
         d["clips"]=rows;d["assets"]=assets;d["revision"]=d["revision"].toInteger()+1;db.put("documents",pid,d);}
        {MediaEngine media;Studio s(root,&media);Store db(root);s.openProject(pid);s.resumeAfterOpen();auto before=db.get("documents",pid);
         auto j=turn(s,db,pid,"把名为「08号镜头」的视频音量调低25%，别动名为「08号镜头」的音频");auto after=db.get("documents",pid);proof(db,j,before,after,volume(target,.6));
         before=after;j=turn(s,db,pid,"把名为「第2段视频」的镜头音量设为55%");after=db.get("documents",pid);proof(db,j,before,after,volume(ordinalName,.55));
         before=after;j=turn(s,db,pid,"第一段视频音量设为50%");after=db.get("documents",pid);proof(db,j,before,after,volume(first,.5),false);
         before=after;j=turn(s,db,pid,"第2段视频音量设为40%");after=db.get("documents",pid);proof(db,j,before,after,volume(second,.4),false);
         before=after;j=turn(s,db,pid,"把中场-B音量设为45%");after=db.get("documents",pid);proof(db,j,before,after,volume(second,.45));
         before=after;j=turn(s,db,pid,"名为「真实开场-A」的视频音量设为65%");after=db.get("documents",pid);proof(db,j,before,after,volume(first,.65));
         before=after;j=turn(s,db,pid,"把名为「08号镜头」的音频音量设为40%");after=db.get("documents",pid);proof(db,j,before,after,volume(audioId,.4));
         const auto output=qEnvironmentVariable("ANTCUT_OWNER_LOCATOR_OUTPUT");const auto base=output.isEmpty()?a.filePath("before.mp4"):QDir(output).filePath("before.mp4"),mute=output.isEmpty()?a.filePath("after.mp4"):QDir(output).filePath("after.mp4");
         exportActual(s,base);before=db.get("documents",pid);j=turn(s,db,pid,"把08号镜头静音");after=db.get("documents",pid);proof(db,j,before,after,volume(target,0));exportActual(s,mute);pcm(base,mute);
         s.undo();need(db.get("documents",pid)["clips"]==before["clips"],"named mute undo");s.redo();need(db.get("documents",pid)["clips"]==after["clips"],"named mute redo");
         before=db.get("documents",pid);j=turn(s,db,pid,"把名为「08号镜头」的视频音量设为60%");after=db.get("documents",pid);proof(db,j,before,after,volume(target,.6));
        }
        {MediaEngine media;Studio s(root,&media);Store db(root);s.openProject(pid);s.resumeAfterOpen();s.setSelectedClipId({});auto before=db.get("documents",pid);
         auto j=turn(s,db,pid,"刚才改过的那段视频音量设为70%");auto after=db.get("documents",pid);proof(db,j,before,after,volume(target,.7),false);
         Endpoint ep;need(s.saveConnection({{"id","name-loopback"},{"name","Private named loopback"},{"kind","api"},{"model","model-alpha"},{"vision",false},{"endpoint",ep.url()}}),"loopback config");s.setActiveConnectionId("name-loopback");before=after;
         for(auto p:QStringList{"把9号镜头静音","把不存在镜头静音","把不存在素材剪成2秒","把C1音量设为40%","把「08号镜头」音量设为40%","把名为「中场-B」的音频静音","把名为「隐藏源名-A」的视频静音","把名为「隐藏row名」的视频静音","把名为08号镜头音量设为40%","把第2视频静音","我想把11号镜头静音","我希望把名为「08号镜头」的视频静音"}){
             const auto count=ep.posts;j=turn(s,db,pid,p);zero(db,j,before);need(j["status"]=="awaiting_input"&&ep.posts==count&&j["analysis"].toArray().isEmpty(),"unresolved name must clarify before POST/analysis");}
         // Experiment ON must not bypass the same host refusal.
         for(auto f:{"ANTCUT_TYPED_INTENT_ENABLE","ANTCUT_STRUCTURED_INTENT_ENABLE","ANTCUT_OWNER_ROUTE_ENABLE","ANTCUT_CLAUSE_AUTHORITY_ENABLE"})qputenv(f,"1");const auto count=ep.posts;j=turn(s,db,pid,"把7号视频音量设为35%");zero(db,j,before);need(ep.posts==count&&j["status"]=="awaiting_input","experimental unknown literal no fallback");
         for(auto f:{"ANTCUT_TYPED_INTENT_ENABLE","ANTCUT_STRUCTURED_INTENT_ENABLE","ANTCUT_OWNER_ROUTE_ENABLE","ANTCUT_CLAUSE_AUTHORITY_ENABLE"})qputenv(f,"0");
         auto posts=ep.posts;j=turn(s,db,pid,"如果我确认，把名为「08号镜头」的视频静音");zero(db,j,before);need(ep.posts==posts,"future named instruction no POST");
         posts=ep.posts;ep.commands=QJsonArray{volume("C1",.4)};j=turn(s,db,pid,"把名为「08号镜头」的视频音量设为40%");zero(db,j,before);need(ep.posts>posts,"wrong alias actual provider reached");
         posts=ep.posts;ep.commands=QJsonArray{volume("C3",.45),volume("C1",0)};j=turn(s,db,pid,"把名为「08号镜头」的视频音量设为45%");zero(db,j,before);need(ep.posts>posts,"extra candidate actual provider reached");
         posts=ep.posts;ep.commands=QJsonArray{volume("C3",.55)};j=turn(s,db,pid,"把名为「08号镜头」的视频音量设为55%");after=db.get("documents",pid);proof(db,j,before,after,volume(target,.55));need(ep.posts>posts,"correct actual provider reached");
         const auto outbound=QJsonDocument::fromJson(ep.lastPost).toJson(QJsonDocument::Compact);
         need(!outbound.contains(QStringLiteral("中场-B").toUtf8())&&!outbound.contains(QStringLiteral("隐藏源名-A").toUtf8())&&!outbound.contains(sources.first().toUtf8())&&
              !outbound.contains(first.toUtf8())&&!outbound.contains(second.toUtf8())&&!outbound.contains(ordinalName.toUtf8())&&!outbound.contains(audioId.toUtf8())&&
              !outbound.contains("ownerLocator")&&!outbound.contains("labelHash"),"named exact provider leaked peer identity/path or host certificate");
         std::cout<<"actual named provider correct scoped candidate, wrong alias/extra zero, peer labels/path withheld"<<std::endl;
         s.setActiveConnectionId("local");before=after;zero(db,turn(s,db,pid,"名为「08号镜头」的视频有多长？"),before,true);
         need(!OwnerLocator::inspect("把原素材剪成一部短片").hasLiteral&&!OwnerLocator::inspect("把素材库的所有素材保留精华").hasLiteral,"whole source operand must not enter literal authority");
         j=turn(s,db,pid,"把中场-B剪成2秒");after=db.get("documents",pid);proof(db,j,before,after,{{"type","trim"},{"clipId",second},{"inMs",0},{"durationMs",2000}});before=after;
         j=turn(s,db,pid,"把名为「08号镜头」的视频剪掉开头0.5秒，其余片段不动");after=db.get("documents",pid);proof(db,j,before,after,{{"type","trim"},{"clipId",target},{"inMs",500},{"durationMs",2500}});
         before=after;zero(db,turn(s,db,pid,"把名为「08号镜头」的视频保留最后2秒，其他片段原样"),before); // unsupported shorthand remains zero-write
         j=turn(s,db,pid,"把名为「08号镜头」的视频保留最后2秒，其他片段保持原样");after=db.get("documents",pid);proof(db,j,before,after,{{"type","trim"},{"clipId",target},{"inMs",1000},{"durationMs",2000}});
         before=after;j=turn(s,db,pid,"只在名为「08号镜头」的视频原素材时间第2秒处分割，其余片段不动");after=db.get("documents",pid);proof(db,j,before,after,{{"type","split"},{"clipId",target},{"atMs",7000}});
         before=after;const auto dupCount=ep.posts;s.setActiveConnectionId("name-loopback");j=turn(s,db,pid,"把名为「08号镜头」的视频音量设为35%");zero(db,j,before);need(j["status"]=="awaiting_input"&&ep.posts==dupCount,"split children duplicate name refusal");
         s.setActiveConnectionId("local");s.undo();need(db.get("documents",pid)["clips"].toArray().size()==5,"split undo");before=db.get("documents",pid);
         // Actual persisted label change after a staged native exact plan.
         const QString late="把名为「08号镜头」的视频音量设为47%";need(s.send(late),"late exact send");need(wait([&]{return !find(db,pid,late)["scopeBoundSteps"].toArray().isEmpty()||terminal(find(db,pid,late));}),"staged exact");auto stage=find(db,pid,late);need(stage["stage"]=="execute"&&!terminal(stage),"actual pre-CAS staging");
         auto renamed=db.get("documents",pid);auto assets=renamed["assets"].toArray();for(int k=0;k<assets.size();++k){auto x=assets.at(k).toObject();if(x["id"]==targetAsset){x["name"]="已更名镜头";assets.replace(k,x);}}renamed["assets"]=assets;renamed["revision"]=renamed["revision"].toInteger()+1;db.put("documents",pid,renamed);
         need(wait([&]{return terminal(find(db,pid,late));}),"late rename outcome");zero(db,find(db,pid,late),renamed);std::cout<<"actual staged named plan, persisted label/revision changed => zero receipt"<<std::endl;
        }
        for(qsizetype i=0;i<sources.size();++i)need(digest(sources[i])==hashes[i],"original source bytes changed");
        std::cout<<"actual owner locator/native/API/export gate passed"<<std::endl;return 0;
    }catch(const std::exception&e){std::cerr<<"owner_locator_flow: "<<e.what()<<std::endl;return 1;}
}
