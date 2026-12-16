#include "core/edits.h"
#include "core/store.h"
#include "media/mediaengine.h"
#include "studio.h"
#include <QCryptographicHash>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QGuiApplication>
#include <QImage>
#include <QJsonDocument>
#include <QProcess>
#include <QStandardPaths>
#include <QSet>
#include <QTemporaryDir>
#include <QThread>
#include <QtEndian>
#include <cmath>
#include <iostream>
#include <stdexcept>

namespace {
constexpr int width=160,height=90,fps=15,duration=1200;
void check(bool condition,const QString &message) {
    if(!condition)throw std::runtime_error(message.toStdString());
}
QByteArray run(QStringList args) {
    QProcess p;
    args.prepend("error");args.prepend("-v");args.prepend("-nostdin");
    p.start("ffmpeg",args);
    check(p.waitForStarted()&&p.waitForFinished(45000)&&p.exitStatus()==QProcess::NormalExit&&p.exitCode()==0,
          "independent ffmpeg fixture/decode failure: "+QString::fromUtf8(p.readAllStandardError()));
    return p.readAllStandardOutput();
}
QJsonObject source(const QString &id,const QString &path) {
    auto a=MediaEngine::probe(path);
    check(!a.contains("error")&&!a.value("kind").toString().isEmpty(),"native probe failure "+id);
    a["path"]=QFileInfo(path).canonicalFilePath();
    a["id"]=id;
    a["name"]=QFileInfo(path).fileName();
    a["imported"]=true;
    return a;
}
QJsonObject visual(const QString &id,const QString &asset,const QString &lane={}) {
    QJsonObject c{{"id",id},{"track","video"},{"assetId",asset},{"startMs",0},{"inMs",0},{"durationMs",duration},
                  {"volume",0},{"opacity",1},{"scaleX",1},{"scaleY",1}};
    if(!lane.isEmpty()){c["videoLane"]=lane;c["videoLaneOrder"]=1;}
    return c;
}
QJsonObject audio(const QString &id,const QString &asset,const QString &track) {
    return {{"id",id},{"track",track},{"assetId",asset},{"startMs",0},{"inMs",0},{"durationMs",duration},{"volume",0.35}};
}
QJsonObject caption(const QString &id,const QString &text,const QString &color) {
    return {{"id",id},{"track","subtitle"},{"startMs",0},{"durationMs",duration},{"text",text},
            {"fontFamily","Helvetica"},{"fontSize",16},{"color",color},{"verticalAlign","bottom"},
            {"horizontalAlign","center"},{"backplate",false}};
}
QJsonArray order(const QJsonArray &rows,const QStringList &ids) {
    QJsonArray out;
    for(const auto &wanted:ids) {
        bool exists=false;
        for(const auto &v:rows)if(v.toObject().value("id")==wanted){out.append(v);exists=true;break;}
        check(exists,"missing synthetic layer");
    }
    return out;
}
QJsonObject editable(QJsonObject doc) {
    for(const auto *k:{"createdAt","openedAt","updatedAt","revision"})doc.remove(k);
    return doc;
}
void exact(const QJsonObject &actual,const QJsonObject &expected,const QString &stage) {
    check(actual.value("clips")==expected.value("clips"),stage+" exact clip array mismatch");
    check(actual.value("assets")==expected.value("assets"),stage+" exact asset array mismatch");
    const auto aa=editable(actual), bb=editable(expected);
    if(aa!=bb){
        QSet<QString> keys;
        for(auto it=aa.begin();it!=aa.end();++it)keys.insert(it.key());
        for(auto it=bb.begin();it!=bb.end();++it)keys.insert(it.key());
        for(const auto &k:keys)if(aa.value(k)!=bb.value(k))
            std::cerr<<stage.toStdString()<<" root field "<<k.toStdString()<<" actual="
                     <<QJsonDocument(QJsonObject{{"v",aa.value(k)}}).toJson(QJsonDocument::Compact).constData()
                     <<" expected="<<QJsonDocument(QJsonObject{{"v",bb.value(k)}}).toJson(QJsonDocument::Compact).constData()<<"\n";
        check(false,stage+" exact document editing property mismatch");
    }
}
QJsonObject fixture(const QTemporaryDir &tmp) {
    const auto main=tmp.filePath("yellow-main.mp4"),red=tmp.filePath("red-overlay.png"),blue=tmp.filePath("blue-overlay.png");
#ifdef Q_OS_WIN
    constexpr auto encoder="libopenh264";
#else
    constexpr auto encoder="libx264";
#endif
    run({"-y","-f","lavfi","-i","color=c=yellow:s=160x90:r=15:d=1.2","-an","-c:v",encoder,"-pix_fmt","yuv420p",main});
    QImage r(width,height,QImage::Format_RGB32),b(width,height,QImage::Format_RGB32);
    r.fill(QColor("#e71820"));b.fill(QColor("#1850e7"));
    check(r.save(red)&&b.save(blue),"synthetic overlay PNG");
    const auto toneA=tmp.filePath("tone-a.wav"),toneB=tmp.filePath("tone-b.wav");
    run({"-y","-f","lavfi","-i","sine=frequency=220:sample_rate=48000:duration=1.2","-c:a","pcm_s16le",toneA});
    run({"-y","-f","lavfi","-i","sine=frequency=880:sample_rate=48000:duration=1.2","-c:a","pcm_s16le",toneB});
    auto doc=Edit::newDocument("real layer-order replay synthetic");
    // Use the native project UUID required by persisted undo receipts.
    // Studio's first open normalizes absent trashedAt to explicit null.
    // Seed an already-opened fixture state so the edit oracle can compare
    // all non-clock project properties without ignoring lifecycle fields.
    doc["trashedAt"]=QJsonValue::Null;
    doc["width"]=width;doc["height"]=height;doc["fps"]=fps;doc["formatManual"]=true;doc["fpsAutomatic"]=false;
    doc["assets"]=QJsonArray{source("base",main),source("red",red),source("blue",blue),source("toneA",toneA),source("toneB",toneB)};
    doc["clips"]=QJsonArray{caption("cap-A","ALPHA","#ffffff"),audio("music-A","toneA","audio"),
                            visual("overlay-R","red","red-lane"),visual("main","base"),
                            caption("cap-B","BETA","#ffdf53"),visual("overlay-B","blue","blue-lane"),
                            audio("voice-B","toneB","voice")};
    return doc;
}
struct Output {QByteArray frames,pcm;};
Output rendered(const QJsonObject &doc,const QString &path) {
    MediaEngine renderer;
    QString error;
    bool finished=false;
    QObject::connect(&renderer,&MediaEngine::exportFinished,&renderer,[&](const QString &,const QString &why){
        error=why;finished=true;
    });
    renderer.exportProject(doc,path);
    QElapsedTimer watch;watch.start();
    while(!finished&&watch.elapsed()<60000){
        QCoreApplication::processEvents(QEventLoop::AllEvents,10);
        QThread::msleep(3);
    }
    check(finished&&error.isEmpty()&&QFileInfo(path).size()>0,"native export "+path+" "+error);
    Output out;
    out.frames=run({"-i",path,"-map","0:v:0","-pix_fmt","rgb24","-f","rawvideo","-"});
    out.pcm=run({"-i",path,"-map","0:a:0","-ar","48000","-ac","1","-f","s16le","-"});
    check(out.frames.size()==width*height*3*fps*duration/1000,"unexpected independent frame count");
    check(out.pcm.size()>=48000,"missing independent audio");
    return out;
}
double frameMae(const QByteArray &a,const QByteArray &b) {
    check(a.size()==b.size()&&!a.isEmpty(),"independent video dimensions/count differ");
    long long sum=0;
    for(qsizetype i=0;i<a.size();++i)sum+=std::abs(int(uchar(a.at(i)))-int(uchar(b.at(i))));
    return double(sum)/a.size();
}
double toneAmplitude(const QByteArray &pcm,double hz) {
    const int n=4800,start=14400;
    check(pcm.size()>=2*(start+n),"missing test audio region");
    double squared=0,imag=0;
    for(int i=0;i<n;++i) {
        const auto sample=qFromLittleEndian<qint16>(reinterpret_cast<const uchar *>(pcm.constData()+2*(start+i)));
        const double x=double(sample)/32768.,theta=2*std::acos(-1.)*hz*i/48000.;
        squared+=x*std::cos(theta);imag+=x*std::sin(theta);
    }
    return 2*std::hypot(squared,imag)/n;
}
void mediaEquality(const Output &a,const Output &b,const QString &label) {
    const double mae=frameMae(a.frames,b.frames);
    check(mae<=0.1,label+" changed native decoded video "+QString::number(mae));
    check(a.pcm==b.pcm,label+" changed decoded PCM sample bytes");
    std::cout<<label.toStdString()<<" decoded frame MAE="<<mae
             <<" PCM exact bytes="<<a.pcm.size()<<"\n";
}
void sample(const QByteArray &frames,const QString &name) {
    const auto path=qEnvironmentVariable("ANTCUT_ORDER_EVIDENCE_DIR");
    if(path.isEmpty())return;
    check(QDir().mkpath(path),"evidence directory");
    const qsizetype offset=width*height*3*(fps/2);
    QImage image(reinterpret_cast<const uchar *>(frames.constData()+offset),
                 width,height,width*3,QImage::Format_RGB888);
    check(image.copy().save(QDir(path).filePath(name+".png")),"evidence PNG save failure");
}
} // namespace
int main(int argc,char **argv) {
    QGuiApplication app(argc,argv);
    if(QStandardPaths::findExecutable("ffmpeg").isEmpty() || QStandardPaths::findExecutable("ffprobe").isEmpty()) {
        std::cerr<<"raw media fixture requires ffmpeg and ffprobe\n";return 77;
    }
    try {
        QTemporaryDir temp(QDir::tempPath()+"/antcut-order-media-XXXXXX");
        check(temp.isValid(),"isolated synthetic native media directory");
        const auto before=fixture(temp);
        auto after=before;
        after["clips"]=order(before.value("clips").toArray(),
            {"voice-B","overlay-B","cap-B","main","overlay-R","music-A","cap-A"});
        after["assets"]=order(before.value("assets").toArray(),{"toneB","blue","base","red","toneA"});
        const auto delta=Edit::diff(before,after);
        check(!delta.isEmpty(),"native layer-only permutation not recorded");
        const auto beforeOutput=rendered(before,temp.filePath("before.mp4"));
        const auto afterOutput=rendered(after,temp.filePath("after.mp4"));
        // Equal-position overlapping overlay and caption rows have a real
        // visual consequence. This is a negative control against an oracle
        // that would pass by sorting times or ignoring native composition.
        const double control=frameMae(beforeOutput.frames,afterOutput.frames);
        check(control>20,"same-time layer ordering fixture not visually discriminating");
        for(const auto *output:{&beforeOutput,&afterOutput})
            check(toneAmplitude(output->pcm,220)>0.002&&toneAmplitude(output->pcm,880)>0.002,
                  "both concurrent audio layers must be present");
        std::cout<<"ORDER NEGATIVE CONTROL decoded video MAE="<<control<<" 220Hz="
                 <<toneAmplitude(beforeOutput.pcm,220)<<" 880Hz="<<toneAmplitude(beforeOutput.pcm,880)<<"\n";
        const auto root=temp.filePath("studio");
        const auto pid=before.value("id").toString();
        {
            Store db(root);
            db.transaction([&]{db.saveDocument(after);db.record(pid,"AI","同时间叠层重新编排","whole-round",delta);});
        }
        QJsonObject undone,redone;
        {
            MediaEngine media;
            Studio studio(root,&media);studio.openProject(pid);
            check(studio.error().isEmpty()&&!studio.busy(),"real native Studio open");
            check(QJsonArray::fromVariantList(studio.timelineClips())==after.value("clips"),"initial Studio timeline order");
            studio.undoRound();
            check(studio.error().isEmpty(),"real Studio entire-round undo: "+studio.error());
            {Store db(root);undone=db.get("documents",pid);exact(undone,before,"Studio round undo");
             check(db.undoEntries(pid,true,false).size()==1,"missing actual redo entry");}
            check(QJsonArray::fromVariantList(studio.timelineClips())==before.value("clips"),"UI timeline readback reordered");
        }
        {
            MediaEngine media;
            Studio studio(root,&media);studio.openProject(pid);
            check(studio.error().isEmpty()&&QJsonArray::fromVariantList(studio.timelineClips())==before.value("clips"),
                  "cold Studio open after exact undo");
            studio.redo();
            check(studio.error().isEmpty(),"real Studio redo: "+studio.error());
            {Store db(root);redone=db.get("documents",pid);exact(redone,after,"Studio redo");
             check(db.undoEntries(pid,true,false).isEmpty(),"duplicate redo entry");}
            check(QJsonArray::fromVariantList(studio.timelineClips())==after.value("clips"),"UI redo timeline order");
        }
        {
            MediaEngine media;Studio studio(root,&media);studio.openProject(pid);
            Store db(root);exact(db.get("documents",pid),after,"cold reopen after redo");
            check(QJsonArray::fromVariantList(studio.timelineClips())==after.value("clips"),"cold Studio redo timeline order");
        }
        const auto undoOutput=rendered(undone,temp.filePath("undo.mp4"));
        const auto redoOutput=rendered(redone,temp.filePath("redo.mp4"));
        mediaEquality(beforeOutput,undoOutput,"native original/undo");
        mediaEquality(afterOutput,redoOutput,"native changed/redo");
        sample(beforeOutput.frames,"layer-before");sample(undoOutput.frames,"layer-undo");
        sample(afterOutput.frames,"layer-after");sample(redoOutput.frames,"layer-redo");
        std::cout<<"PASS real Studio whole round, SQLite cold reopen, native overlay/caption/audio output exact parity\n";
        return 0;
    }catch(const std::exception &error){std::cerr<<error.what()<<"\n";return 1;}
}
