#include "studio.h"
#include "media/mediaengine.h"
#include "core/edits.h"
#include <QGuiApplication>
#include <QTemporaryDir>
#include <QFile>
#include <QFileInfo>
#include <QDir>
#include <QJsonDocument>
#include <QJsonArray>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QTimer>
#include <QSet>
#include <QThread>
#include <QCryptographicHash>
#include <QProcess>
#include <iostream>
#include <functional>
#include <cmath>

static void need(bool b,const char *m){if(!b)throw std::runtime_error(m);}
static void tick(){QEventLoop e;QTimer::singleShot(10,&e,&QEventLoop::quit);e.exec();}
static bool waitUntil(std::function<bool()> f,int limit=18000){QElapsedTimer t;t.start();while(!f()&&t.elapsed()<limit)tick();return f();}
static QByteArray digest(const QString &p){QFile f(p);need(f.open(QIODevice::ReadOnly),"source unavailable");return QCryptographicHash::hash(f.readAll(),QCryptographicHash::Sha256);}
static QJsonObject clip(const QJsonObject &d,const QString &id){for(auto v:d["clips"].toArray())if(v.toObject()["id"]==id)return v.toObject();return {};}
static bool equal(const QJsonValue&a,const QJsonValue&b){return a.isDouble()&&b.isDouble()?std::abs(a.toDouble()-b.toDouble())<1e-7:a==b;}
static bool terminal(const QString &s){return s=="completed"||s=="failed"||s=="cancelled"||s=="paused";}
static QJsonArray protectedIds(const QJsonObject&d,const QJsonObject&fields,const QJsonArray&absent){QJsonArray a;for(auto v:d["clips"].toArray()){const auto id=v.toObject()["id"].toString();if(!fields.contains(id)&&!absent.contains(id))a.append(id);}return a;}
static QJsonObject compareScope(const QJsonObject&before,const QJsonObject&after,const QJsonObject&fields,const QJsonArray&absent,const QJsonArray&protect){
    QJsonArray failures;
    for(auto i=fields.begin();i!=fields.end();++i){const auto c=clip(after,i.key()), old=clip(before,i.key());if(c.isEmpty()){failures.append(i.key()+" missing");continue;}
        const auto expected=i.value().toObject();for(auto f=expected.begin();f!=expected.end();++f)if(!equal(c[f.key()],f.value()))failures.append(i.key()+"/"+f.key());
        if(!expected.contains("startMs")&&c["startMs"]!=old["startMs"])failures.append(i.key()+"/unexpected movement");
    }
    for(auto x:absent)if(!clip(after,x.toString()).isEmpty())failures.append(x.toString()+"/not removed");
    for(auto x:protect)if(clip(before,x.toString())!=clip(after,x.toString()))failures.append(x.toString()+"/protected changed");
    if(before["assets"]!=after["assets"])failures.append("asset collection changed");
    for(const auto *key:{"width","height","fps","workRange","markers","exportSegments","name"})if(before[key]!=after[key])failures.append(QString(key)+"/project property changed");
    if(after["clips"].toArray().size()!=before["clips"].toArray().size()-absent.size())failures.append("unexpected clip count");
    return QJsonObject{{"exact",failures.isEmpty()},{"differences",failures}};
}
int main(int argc,char **argv){
 QGuiApplication app(argc,argv);app.setQuitOnLastWindowClosed(false);
 try{
  // CTest mode generates all media in a fresh scratch directory; external
  // evidence mode accepts independently generated synthetic fixtures.
  const auto arg=app.arguments();QTemporaryDir generated;need(generated.isValid(),"synthetic fixture scratch unavailable");
  QString fixtureRoot,casesPath,reportPath;
  if(argc==2){
    fixtureRoot=generated.path();casesPath=arg[1];reportPath=generated.filePath("result.json");
#ifdef Q_OS_WIN
    const QString encoder="libopenh264";
#else
    const QString encoder="libx264";
#endif
    const QStringList colors{"red","blue","green"};
    for(int i=0;i<3;++i){
      const auto media=generated.filePath(QString("shot-%1.mp4").arg(QChar(ushort('a'+i))));
      need(QProcess::execute("ffmpeg",{"-nostdin","-v","error","-f","lavfi","-i",QString("color=%1:s=320x180:r=30:d=7").arg(colors[i]),
        "-f","lavfi","-i",QString("sine=frequency=%1:sample_rate=48000:duration=7").arg(330+110*i),
        "-c:v",encoder,"-pix_fmt","yuv420p","-c:a","aac","-t","7",media})==0,"synthetic footage generation");
    }
    need(QProcess::execute("ffmpeg",{"-nostdin","-v","error","-f","lavfi","-i","sine=frequency=950:sample_rate=48000:duration=9","-c:a","pcm_s16le",generated.filePath("voice-a.wav")})==0,"synthetic audio generation");
  }else{
    need(argc==4,"expected cases JSON (generate), or synthetic fixture root, cases JSON, report path");
    fixtureRoot=arg[1];casesPath=arg[2];reportPath=arg[3];
  }
  QDir mediaRoot(fixtureRoot);QFile pf(casesPath);need(pf.open(QIODevice::ReadOnly),"read corpus");const auto spec=QJsonDocument::fromJson(pf.readAll()).object();
  QTemporaryDir temporary;need(temporary.isValid(),"isolated store unavailable");MediaEngine media;Studio studio(temporary.path(),&media);Store db(temporary.path());
  studio.newProject("独立素材原本");studio.setActiveConnectionId("local");QVariantList paths;QHash<QString,QByteArray> originals;
  for(const auto *name:{"shot-a.mp4","shot-b.mp4","shot-c.mp4","voice-a.wav"}){QString p=mediaRoot.filePath(name);paths.append(QUrl::fromLocalFile(p));originals[p]=digest(p);}
  studio.importUrls(paths);
  const auto originalId=studio.projectId();
  need(waitUntil([&]{return db.get("documents",originalId)["assets"].toArray().size()==4;}),"actual import did not produce four assets");
  need(studio.addCaption("旧价 39 元",3100),"actual caption creation failed");
  need(studio.addCaption("周五下午两点",7500),"actual caption creation failed");
  const auto imported=db.get("documents",originalId);
  auto assetFor=[&](const QString&id){for(auto v:imported["assets"].toArray())if(v.toObject()["id"]==id)return v.toObject();return QJsonObject{};};
  auto byName=[&](const QString&name){for(auto v:imported["clips"].toArray()){auto c=v.toObject();auto asset=assetFor(c["assetId"].toString());if(QFileInfo(asset["path"].toString()).completeBaseName()==name)return c;}return QJsonObject{};};
  auto captionFor=[&](const QString &value){for(auto v:imported["clips"].toArray()){auto c=v.toObject();if(c["text"]==value)return c;}return QJsonObject{};};
  auto base=imported;QJsonArray canonical;const auto templateRows=spec["document"].toObject()["clips"].toArray();
  for(auto v:templateRows){auto wanted=v.toObject();const auto id=wanted["id"].toString();const bool subtitle=wanted["track"]=="caption";auto c=subtitle?captionFor(wanted["text"].toString()):byName(id);need(!c.isEmpty(),"native imported clip fixture missing");
    for(auto k:wanted.keys()){if(k=="track" && subtitle)c[k]="subtitle";else c[k]=wanted.value(k);}
    if(!subtitle){c["speed"]=1.0;c["sourceDurationMs"]=c["durationMs"];}
    canonical.append(c);
  }
  base["clips"]=canonical;base["width"]=320;base["height"]=180;base["fps"]=30;base["fpsAutomatic"]=false;base["formatManual"]=true;
  const auto originalHash=QCryptographicHash::hash(QJsonDocument(imported).toJson(QJsonDocument::Compact),QCryptographicHash::Sha256);
  auto fresh=[&](QString name){auto d=base;d["id"]=newId();d["name"]=name;d["revision"]=0;db.saveDocument(d);studio.openProject(d["id"].toString());studio.setActiveConnectionId("local");studio.setSelectedClipId("shot-a");return db.get("documents",d["id"].toString());};
  auto send=[&](const QString&prompt,const QString&pid){
    QSet<QString> old;for(auto v:db.list("jobs"))old.insert(v.toObject()["id"].toString());
    QElapsedTimer t;t.start();const bool ok=studio.send(prompt);QJsonObject j;
    if(ok)waitUntil([&]{for(auto v:db.list("jobs")){auto n=v.toObject();if(!old.contains(n["id"].toString())&&n["projectId"]==pid&&terminal(n["status"].toString())){j=n;return true;}}return false;},18000);
    if(ok&&j.isEmpty()&&studio.busy())studio.stopTask();
    QJsonObject result{{"accepted",ok},{"jobStatus",j["status"]},{"reason",j["error"]},{"reply",j["reply"]},{"typed",j.contains("typedIntentKey")},{"elapsedMs",t.elapsed()}};
    if(!ok)result["reason"]=studio.error();if(ok&&j.isEmpty())result["noJobOrTimedOut"]=true;
    return result;
  };
  const auto outputRoot=qEnvironmentVariable("ANTCUT_SEMANTIC_EXPORT_DIR");
  auto exportActual=[&](QString name){
    if(outputRoot.isEmpty())return;
    QDir out(outputRoot);need(out.exists(),"export evidence directory");
    const auto path=out.filePath(name+".mp4");need(!QFileInfo::exists(path),"existing export");
    studio.exportTo(QUrl::fromLocalFile(path));
    need(waitUntil([&]{return QFileInfo(path).size()>0&&!media.exporting();},30000),"actual semantic export not complete");
    bool committed=false;for(auto v:db.list("exports")){const auto x=v.toObject();if(x["path"]==path&&x["status"]=="completed")committed=true;}
    need(committed,"actual semantic export lacks db completion");
  };
  if(!outputRoot.isEmpty()){fresh("baseline export");exportActual("baseline");}
  QJsonArray results;
  QFile report(reportPath);need(report.open(QIODevice::WriteOnly|QIODevice::NewOnly),"report file exists");
  auto record=[&](QJsonObject r){results.append(r);report.resize(0);report.seek(0);report.write(QJsonDocument(results).toJson(QJsonDocument::Indented));report.flush();std::cout<<QJsonDocument(r).toJson(QJsonDocument::Compact).constData()<<"\n"<<std::flush;};
  for(auto v:spec["ordinary"].toArray()){
    const auto item=v.toObject();const auto before=fresh(item["id"].toString());const auto pid=before["id"].toString();
    const auto observed=send(item["utterance"].toString(),pid);const auto after=db.get("documents",pid);
    const auto fields=item["required_clip_fields"].toObject();const auto absent=item["required_absent"].toArray();const auto scope=compareScope(before,after,fields,absent,item["protected_unmentioned_ids"].toArray());
    const bool same=before==after;const bool expectsEdit=item["expected_outcome"]=="edit";
    const bool applied=observed["jobStatus"]=="completed"&&!same;
    const bool pass=scope["exact"].toBool()&&(expectsEdit?applied:same);
    QJsonObject result{{"id",item["id"]},{"utterance",item["utterance"]},{"expected",item["expected_outcome"]},{"observed",observed},{"sameDocument",same},{"scope",scope},{"semanticPass",pass}};
    record(result);
    if(pass&&QStringList{"H01","H03","H08","H10"}.contains(item["id"].toString()))exportActual(item["id"].toString());
  }
  // Paired independent real local prompts; no hidden gold passed to the assistant.
  for(auto v:spec["multiturn"].toArray()){
    const auto item=v.toObject();const auto id=item["id"].toString();if(id!="M01"&&id!="M02"&&id!="M03")continue;
    auto before=fresh(id);const auto pid=before["id"].toString();const auto turns=item["turns"].toArray();
    QJsonArray observations;bool overall=true;
    for(auto tv:turns){const auto turn=tv.toObject();if(turn.contains("active_project_changed")){before=fresh(id+"-other");continue;}
      if(turn.contains("manual_change")){
        const auto changes=turn["manual_change"].toObject();
        for(auto it=changes.begin();it!=changes.end();++it){auto fields=it.value().toObject();
          studio.perform("subtitle",{{"clipId",it.key()},{"text",fields["text"].toString()}});
          need(studio.error().isEmpty(),"manual caption edit failed");
        }
        before=db.get("documents",before["id"].toString());
        continue;
      }
      const auto active=before["id"].toString();const auto observed=send(turn["utterance"].toString(),active);const auto after=db.get("documents",active);
      const auto fields=turn["required_clip_fields"].toObject();const bool noWrite=turn["expected_outcome"]=="clarify";
      const auto test=compareScope(before,after,fields,{},protectedIds(before,fields,{}));
      const bool ok=test["exact"].toBool()&&(noWrite ? before==after : observed["jobStatus"]=="completed"&&before!=after);
      overall&=ok;observations.append(QJsonObject{{"utterance",turn["utterance"]},{"observed",observed},{"scope",test},{"sameDocument",before==after},{"semanticPass",ok}});
      before=after;
    }
    record(QJsonObject{{"id",id},{"observations",observations},{"semanticPass",overall}});
    if(overall&&id=="M02")exportActual("M02");
    Q_UNUSED(pid)
  }
  const auto currentOriginal=db.get("documents",originalId);need(QCryptographicHash::hash(QJsonDocument(currentOriginal).toJson(QJsonDocument::Compact),QCryptographicHash::Sha256)==originalHash,"independent original project changed");
  for(auto i=originals.begin();i!=originals.end();++i)need(digest(i.key())==i.value(),"original source file changed");
  int passed=0;
  for(auto v:results)if(v.toObject()["semanticPass"].toBool())++passed;
  std::cout<<"known semantic regression: "<<passed<<"/"<<results.size()<<" passed\n";
  return passed==results.size()?0:1;
 }catch(const std::exception &e){std::cerr<<e.what()<<"\n";return 2;}
}
