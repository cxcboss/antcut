#include "core/bingeometry.h"
#include "core/edits.h"
#include "core/store.h"
#include "media/mediaengine.h"
#include "typedintent.h"
#include <QGuiApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QCryptographicHash>
#include <QImage>
#include <QJsonDocument>
#include <QPainter>
#include <QProcess>
#include <QTemporaryDir>
#include <QThread>
#include <QtEndian>
#include <cmath>
#include <iostream>

namespace {
void require(bool v,const char *msg){if(!v)throw std::runtime_error(msg);}
QByteArray run(const QString &tool,QStringList args){
    QProcess p; p.start(tool,args);
    require(p.waitForStarted()&&p.waitForFinished(45000)&&p.exitStatus()==QProcess::NormalExit&&p.exitCode()==0,
            qPrintable(QString::fromUtf8(p.readAllStandardError())));
    return p.readAllStandardOutput();
}
QByteArray hash(const QString &p){QFile f(p);require(f.open(QIODevice::ReadOnly),"source open");QCryptographicHash h(QCryptographicHash::Sha256);require(h.addData(&f),"hash");return h.result();}
QJsonObject source(const QString &p,const QString &id){auto a=MediaEngine::probe(p);require(!a.contains("error"),"probe");a["id"]=id;a["path"]=p;a["imported"]=true;return a;}
QJsonObject editable(QJsonObject a){for(auto k:{"revision","openedAt","updatedAt"})a.remove(k);return a;}
void exportActual(const QJsonObject &d,const QString &path){
    MediaEngine engine;bool done=false;QString error;
    QObject::connect(&engine,&MediaEngine::exportFinished,&engine,[&](const QString &,const QString &e){error=e;done=true;});
    engine.exportProject(d,path);QElapsedTimer t;t.start();
    while(!done&&t.elapsed()<60000){QCoreApplication::processEvents(QEventLoop::AllEvents,10);QThread::msleep(3);}
    require(done&&error.isEmpty()&&QFileInfo(path).size()>0,qPrintable("native export "+error));
}
}
int main(int argc,char**argv){
    QGuiApplication app(argc,argv);
    try{
        QTemporaryDir tmp;require(tmp.isValid(),"temp");
        const auto video=tmp.filePath("source.mov"), still=tmp.filePath("source.png");
        QImage pic(320,180,QImage::Format_RGB32);pic.fill(QColor("#eeeeee"));QPainter p(&pic);
        p.fillRect(0,0,45,180,QColor("#ed1820"));p.fillRect(275,0,45,180,QColor("#1235ee"));p.end();require(pic.save(still),"image");
#ifdef Q_OS_WIN
        QString encoder="libopenh264";
#else
        QString encoder="libx264";
#endif
        run("ffmpeg",{"-nostdin","-v","error","-threads","1","-loop","1","-framerate","25","-i",still,"-f","lavfi","-i","sine=frequency=440:sample_rate=48000:duration=2","-t","2","-c:v",encoder,"-threads","1","-pix_fmt","yuv420p","-c:a","pcm_s16le",video});
        const auto h1=hash(video),h2=hash(still);
        auto before=Edit::newDocument("synthetic geometry");before["id"]="geometry-test";before["width"]=320;before["height"]=180;before["fps"]=25;before["formatManual"]=true;before["fpsAutomatic"]=false;
        before["assets"]=QJsonArray{source(video,"A1"),source(still,"A2")};
        const QJsonArray segments{QJsonObject{{"assetId","A1"},{"inMs",0},{"durationMs",1600}},QJsonObject{{"assetId","A2"},{"inMs",0},{"durationMs",1600}}};
        const QJsonObject geometry{{"width",180},{"height",320},{"fps",20},{"fit",true}};
        const auto accepted=Edit::prepareBinGeometry(before,segments,geometry);
        require(accepted.value("width")==180&&accepted.value("height")==320&&accepted.value("fps")==20&&accepted.value("fpsAutomatic")==false,"geometry fields");
        require(accepted.value("assets")==before.value("assets"),"assets");
        require(accepted.value("clips").toArray().size()==2&&Edit::filmEnd(accepted)==3200,"timeline");
        const QJsonArray repeated{QJsonObject{{"assetId","A1"},{"inMs",100},{"durationMs",600}},QJsonObject{{"assetId","A1"},{"inMs",1000},{"durationMs",700}}};
        const auto repeats=Edit::prepareBinGeometry(before,repeated,geometry).value("clips").toArray();
        require(repeats.size()==2&&repeats.at(0).toObject().value("id")!=repeats.at(1).toObject().value("id")&&repeats.at(1).toObject().value("startMs")==600,"distinct generated IDs for repeated source intervals");
        auto oldManual=before;Edit::apply(oldManual,"resize",{{"width",640},{"height",480},{"fps",30}});
        require(oldManual.value("width")==640&&oldManual.value("height")==480&&oldManual.value("fps")==30&&oldManual.value("clips")==before.value("clips"),"old manual resize unchanged");
        auto assertReject=[&](QJsonObject b,QJsonArray s,QJsonObject g){
            bool rejected=false;try{(void)Edit::prepareBinGeometry(b,s,g);}catch(const std::exception &){rejected=true;}require(rejected,"unexpected geometry acceptance");
        };
        auto bad=geometry;bad["width"]=181;assertReject(before,segments,bad);
        bad=geometry;bad["fps"]=20.5;assertReject(before,segments,bad);
        bad=geometry;bad["fps"]=QJsonValue::Null;assertReject(before,segments,bad);
        bad=geometry;bad["height"]=8194;assertReject(before,segments,bad);
        bad=geometry;bad["fit"]=false;assertReject(before,segments,bad);
        bad=geometry;bad["ratio"]="16:9";assertReject(before,segments,bad);
        auto bads=segments;auto row=bads[0].toObject();row["durationMs"]=2100;bads[0]=row;assertReject(before,bads,geometry);
        row=segments[0].toObject();row["volume"]=0;bads[0]=row;assertReject(before,bads,geometry);
        row=segments[0].toObject();row["assetId"]="unknown";bads[0]=row;assertReject(before,bads,geometry);
        assertReject(accepted,segments,geometry);
        auto b=before;b["markers"]=QJsonArray{QJsonObject{{"startMs",0}}};assertReject(b,segments,geometry);
        b=before;auto aa=b.value("assets").toArray();auto a=aa.at(0).toObject();a["imported"]=false;aa[0]=a;b["assets"]=aa;assertReject(b,segments,geometry);
        a["imported"]=true;a["path"]=tmp.filePath("missing.mp4");aa[0]=a;b["assets"]=aa;assertReject(b,segments,geometry);
        a=before.value("assets").toArray().at(0).toObject();aa[0]=a;aa[1]=a;b["assets"]=aa;assertReject(b,segments,geometry);
        b=before; b["fpsAutomatic"]=QJsonValue::Null;b["formatManual"]=QJsonValue::Null;
        bad=geometry;bad.remove("fps");const auto autoFps=Edit::prepareBinGeometry(b,segments,bad);
        require(autoFps.value("fpsAutomatic")==true&&autoFps.value("fps")==25,"legacy null automatic flags and absent explicit fps");
        std::cout<<"Strict zero-mutation negative controls + explicit/default automatic geometry"<<std::endl;
        auto legacy=before;bool rawRejected=false;try{Edit::apply(legacy,"prepareBinGeometry",{{"segments",segments},{"geometry",geometry}});}catch(...){rawRejected=true;}require(rawRejected&&legacy==before,"generic raw authority bypass");
        Store db(tmp.filePath("store"));db.saveDocument(before);const auto pid=before.value("id").toString();
        auto unrelated=before;unrelated["id"]="other-project";unrelated["name"]="留原稿";db.saveDocument(unrelated);
        auto after=accepted;after["revision"]=1;const auto delta=Edit::diff(before,after);require(!delta.isEmpty(),"delta");
        db.transaction([&]{require(db.get("documents",pid)==before,"CAS");db.saveDocument(after);db.record(pid,"AI","prepared geometry","geometry-round",delta);db.put("geometryTestReceipts","geometry-round",{{"beforeHash",TypedIntent::fingerprint(before)},{"afterHash",TypedIntent::fingerprint(after)}});db.markApplied("geometry/test");});
        require(db.get("documents",pid)==after&&db.hasSingleActiveAIRoundEdit(pid,"geometry-round")&&db.applied("geometry/test"),"single transaction");
        require(db.get("geometryTestReceipts","geometry-round").value("afterHash")==TypedIntent::fingerprint(after),"durable after hash");
        bool stale=false;try{db.transaction([&]{if(db.get("documents",pid)!=before)throw std::runtime_error("stale");db.saveDocument(before);});}catch(...){stale=true;}
        require(stale&&db.get("documents",pid)==after,"stale CAS remains unchanged");
        bool rollback=false;try{db.transaction([&]{db.saveDocument(before);db.record(pid,"AI","uncommitted","rollback-test",delta);db.markApplied("geometry/rollback");throw std::runtime_error("rollback");});}catch(...){rollback=true;}
        require(rollback&&db.get("documents",pid)==after&&!db.applied("geometry/rollback")&&!db.hasRoundEdits(pid,"rollback-test")&&db.get("documents","other-project")==unrelated,"atomic rollback/cross project");
        auto replay=[&](bool redo){auto actual=db.get("documents",pid);auto rows=db.undoEntries(pid,redo,true);require(rows.size()==1,"undo count");auto r=rows.at(0).toObject();require(Edit::replay(actual,r["patch"].toArray(),!redo)==0,"replay conflict");actual["revision"]=actual.value("revision").toInt()+1;db.transaction([&]{db.saveDocument(actual);db.markUndo(r["seq"].toInteger(),!redo);});return actual;};
        auto undo=replay(false);require(editable(undo)==editable(before),"undo geometry exact");
        auto redo=replay(true);require(editable(redo)==editable(after),"redo geometry exact");
        {Store cold(tmp.filePath("store"));require(cold.get("documents",pid)==redo,"cold reopen");}
        const auto actualDir=qEnvironmentVariable("ANTCUT_GEOMETRY_SYNTH_OUT",tmp.path());
        require(QDir(actualDir).exists()&&!QFileInfo(QDir(actualDir).filePath("actual.mp4")).exists(),"use unused proof output");
        const auto out=QDir(actualDir).filePath("actual.mp4");exportActual(redo,out);
        auto prob=run("ffprobe",{"-v","error","-select_streams","v:0","-show_entries","stream=width,height,r_frame_rate,nb_frames","-of","json",out});
        std::cout<<prob.constData()<<std::endl;
        const auto stream=QJsonDocument::fromJson(prob).object().value("streams").toArray().at(0).toObject();
        require(stream.value("width")==180&&stream.value("height")==320&&stream.value("r_frame_rate")=="20/1","real dimensions and fps");
        auto frames=run("ffmpeg",{"-nostdin","-v","error","-i",out,"-map","0:v:0","-pix_fmt","rgb24","-f","rawvideo","-"});
        require(frames.size()==180*320*3*64,"64 real frames");
        auto px=[&](int f,int x,int y,int chan){return uchar(frames.at(((f*320+y)*180+x)*3+chan));};
        for(int f=0;f<64;++f){require(px(f,5,160,0)>150&&px(f,5,160,2)<100&&px(f,174,160,2)>150&&px(f,174,160,0)<100,"both source edges visible");require(px(f,90,30,0)<30&&px(f,90,290,0)<30,"letterbox expected");}
        auto pcm=run("ffmpeg",{"-nostdin","-v","error","-i",out,"-map","0:a:0","-ar","48000","-ac","1","-af","apad=whole_dur=3.2","-f","s16le","-"});
        const auto rms=[&](int start,int end){double sum=0;require(pcm.size()>=2*end,"pcm range");for(int i=start;i<end;++i){double v=qFromLittleEndian<qint16>(pcm.constData()+2*i)/32768.;sum+=v*v;}return std::sqrt(sum/(end-start));};
        require(rms(4800,65000)>.06&&rms(82000,120000)<.003,"original audio and silent still");
        const auto originalPcm=run("ffmpeg",{"-nostdin","-v","error","-i",video,"-map","0:a:0","-ar","48000","-ac","1","-f","s16le","-"});
        double xx=0,yy=0,xy=0;
        for(int i=4800;i<65000;++i){double x=qFromLittleEndian<qint16>(originalPcm.constData()+2*i),y=qFromLittleEndian<qint16>(pcm.constData()+2*i);xx+=x*x;yy+=y*y;xy+=x*y;}
        std::cout<<"actual original PCM correlation="<<xy/std::sqrt(xx*yy)<<" gain="<<std::sqrt(yy/xx)<<" still RMS="<<rms(82000,120000)<<std::endl;
        require(xy/std::sqrt(xx*yy)>.99&&std::abs(std::sqrt(yy/xx)-1)<.03,"original waveform alignment and amplitude");
        require(hash(video)==h1&&hash(still)==h2,"source files unchanged");
        if(actualDir!=tmp.path()){
            require(QFile::copy(video,QDir(actualDir).filePath("synthetic-source.mov"))&&QFile::copy(still,QDir(actualDir).filePath("synthetic-source.png")),"retain synthetic source bytes");
            QFile proof(QDir(actualDir).filePath("actual-proof.json"));require(proof.open(QIODevice::WriteOnly),"retain proof");
            const QJsonObject record{{"before",before},{"after",after},{"undo",undo},{"redo",redo},{"receipt",db.get("geometryTestReceipts","geometry-round")},
                {"decodedFrames",64},{"sourceVideoSha",QString::fromLatin1(h1.toHex())},{"sourceImageSha",QString::fromLatin1(h2.toHex())},
                {"videoPcmCorrelation",xy/std::sqrt(xx*yy)},{"gainRatio",std::sqrt(yy/xx)},{"stillRms",rms(82000,120000)}};
            require(proof.write(QJsonDocument(record).toJson())>0,"proof write");
        }
        std::cout<<"PASS native geometry transaction, source edge+audio, undo/redo and cold\n";return 0;
    }catch(const std::exception &e){std::cerr<<e.what()<<"\n";return 1;}
}
