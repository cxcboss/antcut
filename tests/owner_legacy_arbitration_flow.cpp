// New integration only: the independently proven exact native route is not
// displaced by the optional owner-route classifier. Actual synthetic files.
#define main previous_owner_legacy_chat_main
#include "chat_routing.cpp"
#undef main
#include "legacyscoped.h"
#include "typedintent.h"
#include <QStandardPaths>
#include <QCryptographicHash>
#include <iostream>
namespace {
void checkOwner(bool v,const char*s){if(!v)throw std::runtime_error(s);}
bool waitOwner(std::function<bool()> f,int ms=25000){QElapsedTimer t;t.start();while(!f()&&t.elapsed()<ms){QCoreApplication::processEvents(QEventLoop::AllEvents,10);QThread::msleep(2);}return f();}
bool terminalOwner(const QJsonObject&j){return QStringList{"completed","failed","cancelled","paused","awaiting_input","awaiting_confirmation"}.contains(j["status"].toString());}
QJsonObject jobOwner(Store&db,const QString&pid,const QString&p){for(auto v:db.list("jobs")){auto j=v.toObject();if(j["projectId"]==pid&&j["prompt"]==p)return j;}return {};}
QJsonObject turnOwner(Studio&s,Store&db,QString pid,QString p,Endpoint*ep=nullptr,QJsonArray cmd={}){
 checkOwner(s.send(p),"send owner arbitration");
 if(ep){checkOwner(waitOwner([&]{return ep->pending||terminalOwner(jobOwner(db,pid,p));}),"actual API request/terminal absent");
  checkOwner(ep->pending,"expected actual API request for exact native operation");
  const auto payload=QString::fromUtf8(QJsonDocument(ep->lastPlan).toJson(QJsonDocument::Compact));
  checkOwner(!payload.contains("\"path\":")&&!payload.contains("\"history\":")&&!payload.contains("\"conversation\":")&&!payload.contains("\"guard\":"),"private fields in actual outbound");
  ep->answer(2,0,QString::fromUtf8(QJsonDocument(QJsonObject{{"reply","fixture candidate"},{"commands",cmd}}).toJson(QJsonDocument::Compact)));
 }
 checkOwner(waitOwner([&]{return terminalOwner(jobOwner(db,pid,p));}),"actual native terminal missing");
 const auto j=jobOwner(db,pid,p);
 std::cout<<p.toStdString()<<" => "<<j["status"].toString().toStdString()<<" "<<j["error"].toString().toStdString()<<" typed="<<j.contains("typedIntentKey")<<" exact="<<j["scopeAtSend"].toObject()["exactLegacyRequired"].toBool()<<std::endl;
 return j;
}
QJsonObject rowOwner(const QJsonObject&d,int n){return d["clips"].toArray().at(n).toObject();}
QByteArray fileSHA(QString p){QFile f(p);checkOwner(f.open(QIODevice::ReadOnly),"source file");QCryptographicHash h(QCryptographicHash::Sha256);checkOwner(h.addData(&f),"source digest");return h.result();}
void flagOwner(bool enabled){
 for(auto k:{"ANTCUT_TYPED_INTENT_ENABLE","ANTCUT_STRUCTURED_INTENT_ENABLE","ANTCUT_CLAUSE_AUTHORITY_ENABLE","ANTCUT_OWNER_ROUTE_ENABLE"})qputenv(k,enabled?"1":"0");
 qputenv("ANTCUT_CREATIVE_DRAFT_ENABLE","0");qputenv("ANTCUT_TYPED_SESSION_ENABLE","0");
}
}
int main(int argc,char**argv){
 QGuiApplication app(argc,argv);app.setQuitOnLastWindowClosed(false);
 try{
  flagOwner(false);QTemporaryDir temp;checkOwner(temp.isValid(),"isolated library");QStringList sources;QHash<QString,QByteArray> hashes;
  const auto ff=QStandardPaths::findExecutable("ffmpeg");checkOwner(!ff.isEmpty(),"ffmpeg");
  for(int i=0;i<3;++i){const auto path=temp.filePath(QString("proof-%1.mp4").arg(i));const auto color=QStringList{"red","green","blue"}[i];
#ifdef Q_OS_WIN
   const auto enc=QStringLiteral("libopenh264");
#else
   const auto enc=QStringLiteral("libx264");
#endif
   checkOwner(QProcess::execute(ff,{"-v","error","-y","-f","lavfi","-i",QString("color=c=%1:s=160x90:r=24:d=6").arg(color),"-f","lavfi","-i",QString("sine=frequency=%1:sample_rate=48000:duration=6").arg(320+i*140),"-c:v",enc,"-pix_fmt","yuv420p","-c:a","aac","-shortest",path})==0,"real MP4 generate");
   sources<<path;hashes[path]=fileSHA(path);
  }
  const auto root=temp.filePath("library");QString pid,first;QJsonObject prior,priorProof;
  {
   MediaEngine media;Studio s(root,&media);Store db(root);s.newProject("independent owner arbitration");pid=s.projectId();s.setActiveConnectionId("local");QVariantList urls;for(auto p:sources)urls.append(QUrl::fromLocalFile(p));s.importUrls(urls);
   checkOwner(waitOwner([&]{return db.get("documents",pid)["clips"].toArray().size()==3;}),"native imported three rows");
   const auto b=db.get("documents",pid);first=rowOwner(b,0)["id"].toString();
   prior=turnOwner(s,db,pid,"第一段视频保留最后4秒，其余片段保持不变");
   const auto a=db.get("documents",pid);
   checkOwner(prior["status"]=="completed"&&a["revision"].toInteger()==b["revision"].toInteger()+1&&rowOwner(a,0)["inMs"].toInteger()==2000&&rowOwner(a,0)["durationMs"].toInteger()==4000&&rowOwner(a,1)==rowOwner(b,1),"exact legacy default OFF");
   auto steps=prior["scopeBoundSteps"].toArray();checkOwner(steps.size()==1,"durable legacy step");const auto sid=steps.first().toObject()["stepId"].toString(),jid=prior["id"].toString();priorProof=db.get("scopedWriteReceipts",jid+"/"+sid);
   checkOwner(priorProof["version"]==2,"strong v2 receipt");
   const auto owner=db.get("chat/"+pid,prior["messageId"].toString());
   auto forged=priorProof;forged["targetSourceIdentity"]=QString(64,'0');
   checkOwner(LegacyScoped::verifyPrior(prior,owner,forged,a,true).isEmpty(),"forged v2 source accepted");
   s.setSelectedClipId(rowOwner(a,2)["id"].toString());s.perform("volume",{{"clipId",rowOwner(a,2)["id"].toString()},{"volume",.6}});
  }
  flagOwner(true);
  {
   MediaEngine media;Studio s(root,&media);Store db(root);s.openProject(pid);s.resumeAfterOpen();s.setActiveConnectionId("local");
   auto b=db.get("documents",pid);
   auto j=turnOwner(s,db,pid,"刚才改过的那段保留最后3秒，其他片段不动");auto a=db.get("documents",pid);
   checkOwner(j["status"]=="completed"&&rowOwner(a,0)["id"]==first&&rowOwner(a,0)["inMs"].toInteger()==3000&&rowOwner(a,0)["durationMs"].toInteger()==3000&&rowOwner(a,2)==rowOwner(b,2),"cold legacy v2 to optional owner route");
   // Fixed source 1x: source-relative split is not a typed v1 operation.
   b=a;const auto second=rowOwner(b,1)["id"].toString();const auto t=rowOwner(b,1)["startMs"].toInteger();
   j=turnOwner(s,db,pid,"将第二段视频在原素材第2秒处分割，其余片段保持不变");a=db.get("documents",pid);
   checkOwner(j["status"]=="completed"&&!j.contains("typedIntentKey")&&j["scopeAtSend"].toObject()["exactLegacyPlan"].isObject(),"owner route displaced exact native split");
   checkOwner(a["clips"].toArray().size()==4&&rowOwner(a,1)["id"]==second&&rowOwner(a,1)["durationMs"].toInteger()==2000&&rowOwner(a,2)["startMs"].toInteger()==t+2000&&rowOwner(a,2)["inMs"].toInteger()==2000&&rowOwner(a,3)==rowOwner(b,2),"split real child identity/placement");
   s.undoRound();checkOwner(db.get("documents",pid)["clips"]==b["clips"],"native undo split");s.redo();checkOwner(db.get("documents",pid)["clips"]==a["clips"],"native redo split");
   b=db.get("documents",pid);
   j=turnOwner(s,db,pid,"如果以后分割第一段视频，现在不要修改草稿。");checkOwner(db.get("documents",pid)==b,"future/hold write");
   j=turnOwner(s,db,pid,"第一段视频在原素材第4秒处分割，但第一段视频不动");checkOwner(db.get("documents",pid)==b,"same target protection write");
   // Exact positive API proposal should be validated against host proof,
   // and the wrong target candidate should not be accepted.
   Endpoint ep;checkOwner(s.saveConnection({{"id","owner-loopback"},{"name","offline fixture"},{"kind","api"},{"model","model-alpha"},{"vision",false},{"endpoint",ep.url()}}),"isolated API");s.setActiveConnectionId("owner-loopback");
   j=turnOwner(s,db,pid,"第一段视频在原素材第4秒处分割，其余片段保持不变",&ep,QJsonArray{QJsonObject{{"type","split"},{"clipId",second},{"atMs",rowOwner(b,1)["startMs"].toInteger()+500}}});
   checkOwner(db.get("documents",pid)==b&&j["status"]!="completed","wrong API exact target wrote");
  }
  for(auto i=hashes.begin();i!=hashes.end();++i)checkOwner(fileSHA(i.key())==i.value(),"source bytes changed");
  std::cout<<"OWNER_LEGACY_ARBITRATION_ACTUAL PASS"<<std::endl;return 0;
 }catch(const std::exception&e){std::cerr<<e.what()<<"\n";return 1;}
}
