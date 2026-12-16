#include <QUuid>
// Actual Studio/SQLite/local assistant job, independently synthesized 3 colored
// source videos with distinct original sounds, native exports and decode oracle.
#define main original_provider_fixture_main
#include "provider_rebuild_actual.cpp"
#undef main
#include "core/edits.h"
#include <QCryptographicHash>
#include <QtEndian>
#include <cmath>

namespace {
QByteArray commandOutput(const QStringList&args){QProcess p;p.start("ffmpeg",args);require(p.waitForStarted()&&p.waitForFinished(40000)&&p.exitStatus()==QProcess::NormalExit&&p.exitCode()==0,QString::fromUtf8(p.readAllStandardError()));return p.readAllStandardOutput();}
}
namespace {
QString makeToneMovie(const QTemporaryDir&t,const QString&name,const QString&color,int hz){
    const auto path=t.filePath(name+".mov");
#ifdef Q_OS_WIN
    const QString encoder="libopenh264";
#else
    const QString encoder="libx264";
#endif
    (void)commandOutput({"-y","-nostdin","-v","error","-f","lavfi","-i","color=c="+color+":s=160x90:r=25:d=1","-f","lavfi","-i",QString("sine=frequency=%1:sample_rate=48000:duration=1").arg(hz),"-t","1","-threads","1","-c:v",encoder,"-pix_fmt","yuv420p","-c:a","pcm_s16le",path});
    require(QFileInfo(path).size()>0,"synthetic movie");return path;
}
QByteArray sha(const QString&path){QFile f(path);require(f.open(QIODevice::ReadOnly),"source hash");QCryptographicHash h(QCryptographicHash::Sha256);require(h.addData(&f),"source hash data");return h.result();}
QJsonObject byAsset(const QJsonObject&d,const QString&id){for(auto v:d.value("clips").toArray())if(v.toObject().value("assetId")==id)return v.toObject();throw std::runtime_error("video clip missing");}
QJsonObject editing(QJsonObject d){for(auto k:{"revision","createdAt","updatedAt","openedAt"})d.remove(k);return d;}
void exact(const QJsonObject&a,const QJsonObject&b,const QString&why){require(a.value("clips")==b.value("clips")&&a.value("assets")==b.value("assets")&&editing(a)==editing(b),why);}
QImage frameAt(const QString&p,QString t){auto b=commandOutput({"-nostdin","-v","error","-ss",t,"-i",p,"-frames:v","1","-f","image2pipe","-vcodec","png","-threads","1","-"});return QImage::fromData(b);}
QByteArray decodedPCM(const QString&p){return commandOutput({"-nostdin","-v","error","-i",p,"-map","0:a:0","-ar","48000","-ac","1","-f","s16le","-"});}
double amp(const QByteArray&pcm,int from,int hz){const int n=4800;require(pcm.size()>=2*(from+n),"PCM region unavailable");double xx=0,yy=0;for(int i=0;i<n;++i){const double x=qFromLittleEndian<qint16>(reinterpret_cast<const unsigned char*>(pcm.constData()+2*(from+i)))/32768.,rad=2*std::acos(-1.)*hz*i/48000.;xx+=x*std::cos(rad);yy+=x*std::sin(rad);}return 2*std::hypot(xx,yy)/n;}
void verifyRender(const QString&movie,bool swapped,bool firstLower=false){
    auto first=frameAt(movie,"0.4"),second=frameAt(movie,"1.4");require(!first.isNull()&&!second.isNull(),"rendered image regions");
    const auto orange=[](const QImage&im){const auto c=im.pixelColor(im.width()/2,im.height()/2);return c.red()>150&&c.green()>70&&c.blue()<80;};
    const auto cyan=[](const QImage&im){const auto c=im.pixelColor(im.width()/2,im.height()/2);return c.red()<80&&c.green()>140&&c.blue()>140;};
    require(swapped?(cyan(first)&&orange(second)):(orange(first)&&cyan(second)),"actual video order differs from independent oracle");
    const auto pcm=decodedPCM(movie);const int hz1=swapped?840:330,hz2=swapped?330:840;
    const auto a=amp(pcm,16000,hz1),b=amp(pcm,64000,hz2);
    require(a>(firstLower&&!swapped?.015:.04)&&b>(firstLower&&swapped?.015:.04)&&amp(pcm,16000,hz2)<a*.1&&amp(pcm,64000,hz1)<b*.1&&amp(pcm,16000,570)<a*.1&&amp(pcm,64000,570)<b*.1,"actual audible source order + disabled original remains silent");
    std::cout<<(swapped?"CYAN/ORANGE":"ORANGE/CYAN")<<" original tones "<<hz1<<":"<<a<<", "<<hz2<<":"<<b<<"\n";
}
void actual(){
    QTemporaryDir tmp;require(tmp.isValid(),"isolated native fixture");const auto orange=makeToneMovie(tmp,"orange","orange",330),violet=makeToneMovie(tmp,"violet","magenta",570),cyan=makeToneMovie(tmp,"cyan","cyan",840);
    const auto h1=sha(orange),h2=sha(violet),h3=sha(cyan);const auto root=tmp.filePath("store");QString pid,a,b,c;QJsonObject before,after;QByteArray basePCM;
    {
        MediaEngine media;Studio s(root,&media);Store db(root);s.newProject("W22 retained disabled timeline");pid=s.projectId();s.setActiveConnectionId("local");
        s.importUrls({QUrl::fromLocalFile(orange),QUrl::fromLocalFile(violet),QUrl::fromLocalFile(cyan)});
        waitFor([&]{return s.timelineClips().size()==3&&!s.busy();},"native import 3 source movies");
        auto doc=db.get("documents",pid);for(auto v:doc.value("assets").toArray()){auto item=v.toObject();const auto name=QFileInfo(item.value("path").toString()).fileName(),id=item.value("id").toString();if(name=="orange.mov")a=id;else if(name=="violet.mov")b=id;else if(name=="cyan.mov")c=id;}
        require(!a.isEmpty()&&!b.isEmpty()&&!c.isEmpty()&&byAsset(doc,a).value("startMs")==0&&byAsset(doc,b).value("startMs")==1000&&byAsset(doc,c).value("startMs")==2000,"native initial ranges in requested import order");
        s.perform("setClipEnabled",{{"clipId",byAsset(doc,b).value("id").toString()},{"enabled",false}});
        const auto segment=[](const QString&id){return QVariantMap{{"assetId",id},{"inMs",0},{"durationMs",1000}};};
        s.perform("assembleVideo",{{"segments",QVariantList{segment(a),segment(c)}}});
        before=db.get("documents",pid);require(s.error().isEmpty()&&byAsset(before,a).value("startMs")==0&&byAsset(before,b).value("startMs")==1000&&byAsset(before,b).value("disabled")==true&&byAsset(before,c).value("startMs")==1000,"actual retained disabled overlay by ordinary native assembly");
        s.perform("addMarker",{{"atMs",400},{"name","synthetic keep"}});before=db.get("documents",pid);
        const auto output=[&](const QString&name){const auto path=tmp.filePath(name+".mp4");s.exportTo(QUrl::fromLocalFile(path));waitFor([&]{return QFileInfo(path).size()>0&&!media.exporting();},"real native export "+name);return path;};
        const auto beforePath=output("before");verifyRender(beforePath,false);basePCM=decodedPCM(beforePath);
        const auto target=byAsset(before,a).value("id").toString();s.setClipSelection({target},target);
        const QString prompt="把选中的视频移到1.25秒";require(s.send(prompt),s.error());waitFor([&]{return terminal(jobFor(db,pid,prompt));},"actual native assistant move terminal");
        const auto job=jobFor(db,pid,prompt);
        require(job.value("status")=="failed"&&job.value("error").toString().contains("影响其他内容")&&
                !db.hasRoundEdits(pid,job.value("id").toString())&&db.get("documents",pid)==before,
                "single-selection move may not ripple adjacent and disabled clips");
        // Separately replay an existing whole-round edit. The fixture uses
        // the native move and Store transaction, as in w22_undo_consistency.
        s.goHome();
        const auto round=QUuid::createUuid().toString(QUuid::WithoutBraces);
        after=before;
        const auto label=Edit::apply(after,"move",{{"clipId",target},{"direction","right"}});
        after["revision"]=before.value("revision").toInt()+1;
        db.transaction([&]{db.saveDocument(after);db.record(pid,"AI",label,round,Edit::diff(before,after));});
        s.openProject(pid);after=db.get("documents",pid);
        require(db.hasSingleActiveAIRoundEdit(pid,round)&&after.value("revision").toInt()==before.value("revision").toInt()+1&&
                after.value("markers")==before.value("markers")&&after.value("assets")==before.value("assets"),
                "whole-round history receipt and protected markers/assets");
        require(byAsset(after,c).value("startMs")==0&&byAsset(after,a).value("startMs")==1000&&byAsset(after,b).value("startMs")==2000,"actual move swaps enabled originals and packs disabled row");
        const auto history=db.undoEntries(pid,false,false).first().toObject();require(history==db.undoEntries(pid,false,true).first().toObject()&&history.value("patch").isArray(),"actual ordinary and round undo use same durable AI row");
        const auto afterPath=output("after");verifyRender(afterPath,true);
        s.undo();const auto undone=db.get("documents",pid);const auto undoPath=output("ordinary-undo");
        std::cout<<"ordinary undo revision "<<undone.value("revision").toInt()<<", clip starts "<<byAsset(undone,a).value("startMs").toInt()<<","<<byAsset(undone,b).value("startMs").toInt()<<","<<byAsset(undone,c).value("startMs").toInt()<<std::endl;
        verifyRender(undoPath,false);exact(undone,before,"ordinary native undo exact document");require(undone.value("revision").toInt()==after.value("revision").toInt()+1,"ordinary undo one revision");
        s.redo();exact(db.get("documents",pid),after,"ordinary native redo");verifyRender(output("ordinary-redo"),true);
        s.undoRound();exact(db.get("documents",pid),before,"round undo exact document");verifyRender(output("round-undo"),false);
        s.redo();exact(db.get("documents",pid),after,"round redo exact document");
        s.perform("volume",{{"clipId",target},{"volume",0.4}});auto expected=before;Edit::apply(expected,"volume",{{"clipId",target},{"volume",0.4}});
        s.undoRound();exact(db.get("documents",pid),expected,"later manual gain survived actual AI round undo");verifyRender(output("manual-round-undo"),false,true);
        s.redo();Edit::apply(after,"volume",{{"clipId",target},{"volume",0.4}});exact(db.get("documents",pid),after,"manual post-AI gain survived redo");
    }
    {
        MediaEngine media;Studio s(root,&media);Store db(root);s.openProject(pid);s.resumeAfterOpen();exact(db.get("documents",pid),after,"cold actual final editing document");
        const auto path=tmp.filePath("cold.mp4");s.exportTo(QUrl::fromLocalFile(path));waitFor([&]{return QFileInfo(path).size()>0&&!media.exporting();},"cold actual export");verifyRender(path,true,true);
    }
    require(sha(orange)==h1&&sha(violet)==h2&&sha(cyan)==h3,"original bytes preserved");
}
}
int main(int argc,char**argv){QGuiApplication app(argc,argv);try{actual();return 0;}catch(const std::exception&e){std::cerr<<e.what()<<std::endl;return 1;}}
