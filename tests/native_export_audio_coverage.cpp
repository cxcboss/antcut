// Native exporter external PCM/RGB oracle.  No synthetic metadata-only
// success and no reliance on an MP4 container duration or empty edit lists.
#include "core/edits.h"
#include "core/diagnostics.h"
#include "media/mediaengine.h"
#include <QCryptographicHash>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QImage>
#include <QJsonDocument>
#include <QProcess>
#include <QTemporaryDir>
#include <QThread>
#include <QtEndian>
#include <cmath>
#include <algorithm>
#include <iostream>
#include <stdexcept>

namespace {
constexpr int W=160,H=90,Fps=25,Rate=22050;
void check(bool valid,const QString&msg){if(!valid)throw std::runtime_error(msg.toStdString());}
QByteArray run(const QString&tool,QStringList args){
    QProcess p;p.start(tool,args);
    check(p.waitForStarted()&&p.waitForFinished(45000)&&p.exitStatus()==QProcess::NormalExit&&p.exitCode()==0,
          tool+" "+QString::fromUtf8(p.readAllStandardError()));return p.readAllStandardOutput();
}
QByteArray ff(QStringList args){args.prepend("error");args.prepend("-v");args.prepend("-nostdin");return run("ffmpeg",args);}
QByteArray sha(const QString&p){QFile f(p);check(f.open(QIODevice::ReadOnly),"source open");QCryptographicHash h(QCryptographicHash::Sha256);
    check(h.addData(&f),"source hash");return h.result();}
QJsonObject asset(const QString&id,const QString&p){auto a=MediaEngine::probe(p);check(a.value("durationMs").toInteger()>0,"source probe");a["id"]=id;a["path"]=p;a["name"]=id;a["imported"]=true;return a;}
QJsonObject clip(const QString&id,const QString&asset,qint64 start,qint64 in,qint64 duration,double gain=1,const QString&track="video"){
    return {{"id",id},{"assetId",asset},{"track",track},{"startMs",start},{"inMs",in},{"durationMs",duration},{"volume",gain}};
}
QJsonObject document(const QJsonArray&assets,const QJsonArray&clips){
    auto d=Edit::newDocument("synthetic export coverage");d["id"]="coverage-fixture";d["width"]=W;d["height"]=H;d["fps"]=Fps;
    d["fpsAutomatic"]=false;d["formatManual"]=true;d["assets"]=assets;d["clips"]=clips;return d;
}
struct Output{QByteArray rgb,pcm;QJsonObject audio,video;};
Output render(const QJsonObject&d,const QString&path){
    const auto original=d;
    const auto scratch=[&]{return QDir(QDir::tempPath()).entryList({"antcut-export-silence-*"},QDir::Dirs|QDir::NoDotAndDotDot);};
    const auto beforeScratch=scratch();
    MediaEngine engine;bool done=false;QString failure,result;
    QObject::connect(&engine,&MediaEngine::exportFinished,&engine,[&](const QString&p,const QString&e){failure=e;result=p;done=true;});
    engine.exportProject(d,path);QElapsedTimer timer;timer.start();
    while(!done&&timer.elapsed()<60000){QCoreApplication::processEvents(QEventLoop::AllEvents,20);QThread::msleep(2);}
    check(done&&failure.isEmpty()&&result==QFileInfo(path).absoluteFilePath()&&QFileInfo(path).size()>0,"actual export: "+failure);
    check(d==original,"export changed editable document");
    check(scratch()==beforeScratch,"export retained or removed another scratch directory");
    Output o;const auto report=QJsonDocument::fromJson(run("ffprobe",{"-v","error","-show_streams","-of","json",path})).object();
    for(const auto&v:report.value("streams").toArray()){
        const auto s=v.toObject();if(s.value("codec_type")=="audio"){check(o.audio.isEmpty(),"duplicate audio stream");o.audio=s;}
        else if(s.value("codec_type")=="video"){check(o.video.isEmpty(),"duplicate video stream");o.video=s;}
    }
    check(!o.video.isEmpty(),"video stream missing");
    o.rgb=ff({"-i",path,"-map","0:v:0","-pix_fmt","rgb24","-f","rawvideo","-"});
    if(!o.audio.isEmpty())o.pcm=ff({"-i",path,"-map","0:a:0","-ar",QString::number(Rate),"-ac","1","-f","s16le","-"});
    return o;
}
double secs(const QJsonObject&s,const QString&key){bool ok=false;const double v=s.value(key).toString().toDouble(&ok);check(ok&&std::isfinite(v),"no stream "+key);return v;}
void length(const Output&o,double duration,bool audio,const Output*format=nullptr){
    check(o.rgb.size()==qint64(W)*H*3*qRound64(duration*Fps)&&std::abs(secs(o.video,"duration")-duration)<.004,"actual video duration/frame count");
    if(!audio){check(o.audio.isEmpty()&&o.pcm.isEmpty(),"no-audio project acquired audio track");return;}
    check(!o.audio.isEmpty(),"expected audio stream missing");
    const auto real=secs(o.audio,"duration"),pts=secs(o.audio,"start_time");
    std::cerr<<"AUDIO_COVERAGE duration="<<real<<" pts="<<pts<<" samples="<<(o.pcm.size()/2)
        <<" rate="<<o.audio.value("sample_rate").toString().toStdString()<<" channels="<<o.audio.value("channels").toInt()<<"\n";
    // Independent stream duration AND actual decoded PCM coverage.  AAC
    // may expose one extra packet of decoder padding but not a missing tail.
    check(std::abs(real-duration)<.006&&std::abs(pts)<.006,"audio stream duration/start differs from timeline range");
    check(o.pcm.size()%2==0&&o.pcm.size()/2>=qRound64(duration*Rate)-2&&
          o.pcm.size()/2<=qRound64(duration*Rate)+1024,"actual decoded audio PCM misses range");
    if(format)check(o.audio.value("codec_name")==format->audio.value("codec_name")&&
        o.audio.value("sample_rate")==format->audio.value("sample_rate")&&o.audio.value("channels")==format->audio.value("channels")&&
        o.audio.value("channel_layout")==format->audio.value("channel_layout"),"export audio format drift");
}
void color(const Output&o,double second,int primary){
    const auto frame=qsizetype(second*Fps),off=frame*W*H*3+(H/2*W+W/2)*3;
    check(off+2<o.rgb.size(),"picture sample outside output");
    const int c[3]{uchar(o.rgb[off]),uchar(o.rgb[off+1]),uchar(o.rgb[off+2])};
    if(primary<0)check(c[0]<30&&c[1]<30&&c[2]<30,"audio-only control picture changed");
    else check(c[primary]>165&&c[(primary+1)%3]<85&&c[(primary+2)%3]<85,"picture/source placement changed");
}
double sample(const Output&o,qsizetype i){check(i>=0&&2*(i+1)<=o.pcm.size(),"sample outside actual decoded PCM");
    return qFromLittleEndian<qint16>(reinterpret_cast<const uchar*>(o.pcm.constData()+2*i))/32768.;}
double rms(const Output&o,double start,double duration){const auto a=qRound64(start*Rate),n=qRound64(duration*Rate);double power=0;
    for(qsizetype i=0;i<n;++i){const auto v=sample(o,a+i);power+=v*v;}return sqrt(power/n);}
double tone(const Output&o,double start,double duration,int hz){const auto a=qRound64(start*Rate),n=qRound64(duration*Rate);double x=0,y=0;
    for(qsizetype i=0;i<n;++i){const double v=sample(o,a+i),ph=2*3.14159265358979323846*hz*i/Rate;x+=v*cos(ph);y+=v*sin(ph);}return hypot(x,y)/n;}
double correlation(const Output&a,const Output&b,double aStart,double bStart,double duration){
    const auto aa=qRound64(aStart*Rate),bb=qRound64(bStart*Rate),n=qRound64(duration*Rate);double x=0,y=0,z=0;
    for(qsizetype i=0;i<n;++i){const auto p=sample(a,aa+i),q=sample(b,bb+i);x+=p*p;y+=q*q;z+=p*q;}return z/sqrt(x*y);
}
void quiet(const Output&o,double start,double duration){check(rms(o,start,duration)<.0015,"silent interval has nonzero encoded sound");}
void aud(const Output&o,const Output&ref,double start,double reference,double duration){
    const auto ratio=rms(o,start,duration)/rms(ref,reference,duration),corr=correlation(o,ref,start,reference,duration);
    std::cerr<<"AUDIBLE_PRESERVED corr="<<corr<<" rmsRatio="<<ratio<<"\n";
    check(corr>.96&&std::abs(ratio-1)<.06,"source audio alignment/gain changed");
}
}
int main(int argc,char**argv){
    QGuiApplication app(argc,argv);int failures=0;
    try{
        QTemporaryDir root;check(root.isValid(),"scratch");
        qputenv("ANTCUT_NATIVE_EXPORT_TRACE","1");
        Diagnostics::Session diagnostics(root.filePath("diagnostics"));
        const auto evidence=qEnvironmentVariable("ANTCUT_AUDIO_PADDING_EVIDENCE_DIR");
        if(!evidence.isEmpty()){root.setAutoRemove(false);std::cerr<<"FIXTURE_ROOT "<<root.path().toStdString()<<"\n";}
        const auto blue=root.filePath("blue-audio.mp4"),red=root.filePath("red-silent.mp4"),sound=root.filePath("standalone.wav");
#ifdef Q_OS_WIN
        const auto encoder="libopenh264";
#else
        const auto encoder="libx264";
#endif
        ff({"-f","lavfi","-i","color=blue:s=160x90:r=25:d=4","-f","lavfi","-i","sine=frequency=440:sample_rate=22050:duration=4",
            "-threads","1","-c:v",encoder,"-pix_fmt","yuv420p","-c:a","aac","-shortest",blue});
        ff({"-f","lavfi","-i","color=red:s=160x90:r=25:d=4","-threads","1","-c:v",encoder,"-pix_fmt","yuv420p","-an",red});
        ff({"-f","lavfi","-i","sine=frequency=660:sample_rate=22050:duration=3","-c:a","pcm_s16le",sound});
        const auto hb=sha(blue),hr=sha(red),hs=sha(sound);
        const QJsonArray assets{asset("blue",blue),asset("red",red),asset("audio",sound)};
        check(assets.at(0).toObject().value("hasAudio")==true&&assets.at(1).toObject().value("hasAudio")==false&&
              assets.at(2).toObject().value("kind")=="audio","actual source types");
        const auto ref=render(document(assets,{clip("b","blue",0,0,2000,.65)}),root.filePath("ref.mp4"));
        length(ref,2,true);color(ref,.6,2);
        const auto mode=[&](const QString&name,const auto&fn){
            try{fn();std::cerr<<"AUDIO_COVERAGE_PASS "<<name.toStdString()<<"\n";}
            catch(const std::exception&e){++failures;std::cerr<<"AUDIO_COVERAGE_FAIL "<<name.toStdString()<<": "<<e.what()<<"\n";}
        };
        mode("tail",[&]{auto d=document(assets,{clip("b","blue",0,0,2000,.65),clip("r","red",2000,0,2000)});
            const auto preview=MediaEngine::reviewFrames(d,{600,3000},160);
            check(preview.size()==2&&!preview[0].isNull()&&!preview[1].isNull(),"preview source frames");
            auto o=render(d,root.filePath("tail.mp4"));
            check(MediaEngine::reviewFrames(d,{600,3000},160)==preview,"export changed native preview frames");
            length(o,4,true,&ref);color(o,.6,2);color(o,3,0);aud(o,ref,.3,.3,1.2);quiet(o,2.3,1.6);});
        mode("lead",[&]{auto d=document(assets,{clip("r","red",0,0,2000),clip("b","blue",2000,0,2000,.65)});
            auto o=render(d,root.filePath("lead.mp4"));length(o,4,true,&ref);color(o,.6,0);color(o,3,2);quiet(o,.1,1.6);aud(o,ref,2.3,.3,1.2);});
        mode("interior",[&]{auto d=document(assets,{clip("b1","blue",0,0,1000,.65),clip("r","red",1000,0,2000),clip("b2","blue",3000,1000,1000,.65)});
            auto o=render(d,root.filePath("interior.mp4"));length(o,4,true,&ref);color(o,.6,2);color(o,2,0);color(o,3.5,2);
            aud(o,ref,.2,.2,.5);quiet(o,1.3,1.4);aud(o,ref,3.2,1.2,.5);});
        mode("no-audio",[&]{auto o=render(document(assets,{clip("r","red",0,0,4000)}),root.filePath("no-audio.mp4"));length(o,4,false);color(o,3,0);});
        mode("trim-spans-boundary",[&]{auto d=document(assets,{clip("b","blue",0,0,2000,.65),clip("r","red",2000,0,2000)});
            d["exportRange"]=QJsonObject{{"inMs",1000},{"outMs",3440}};auto o=render(d,root.filePath("range.mp4"));
            length(o,2.44,true,&ref);color(o,.4,2);color(o,1.5,0);aud(o,ref,.2,1.2,.5);quiet(o,1.3,1.1);});
        mode("only-silent-trim",[&]{auto d=document(assets,{clip("b","blue",0,0,2000),clip("r","red",2000,0,2000)});
            d["exportRange"]=QJsonObject{{"inMs",2000},{"outMs",4000}};auto o=render(d,root.filePath("silent-range.mp4"));
            // Baseline's pre-existing audio stream had only three AAC
            // packets (0.13932s) despite 2s of selected silent picture.
            // Keep that audio-containing project's stream, but prove real
            // full-duration encoded silence, including AAC packet padding.
            length(o,2,true,&ref);color(o,.5,0);quiet(o,0,2);
            double peak=0;for(qsizetype i=0;i<o.pcm.size()/2;++i)peak=std::max(peak,std::abs(sample(o,i)));
            check(peak<.0015,"silent-only selection leaked original audio");});
        mode("standalone-audio",[&]{auto d=document(assets,{clip("a","audio",0,0,2000,.65,"audio")});
            auto o=render(d,root.filePath("audio-only.mp4"));length(o,2,true);color(o,.5,-1);
            check(tone(o,.3,1.3,660)>.015,"standalone audio lost");});
        mode("mix-and-fades",[&]{auto a=clip("a","audio",1000,0,2000,.35,"audio");a["audioFadeInMs"]=400;a["audioFadeOutMs"]=400;
            auto d=document(assets,{clip("r","red",0,0,1000),clip("b","blue",1000,0,2000,.65),clip("r2","red",3000,1000,1000),a});
            auto o=render(d,root.filePath("mix.mp4"));length(o,4,true,&ref);color(o,.4,0);color(o,2,2);color(o,3.5,0);quiet(o,.1,.7);quiet(o,3.2,.7);
            const auto main=tone(o,1.6,.7,440),addition=tone(o,1.6,.7,660);
            check(std::abs(main/tone(ref,.6,.7,440)-1)<.07&&addition>.008&&
                  tone(o,1.02,.12,660)<.55*addition&&tone(o,2.85,.12,660)<.7*addition,"mix gain/fades or source cue changed");});
        mode("mute",[&]{auto d=document(assets,{clip("b","blue",0,0,2000,0),clip("r","red",2000,0,2000)});
            auto o=render(d,root.filePath("muted.mp4"));length(o,4,true,&ref);color(o,.6,2);color(o,3,0);quiet(o,.1,3.8);});
        check(sha(blue)==hb&&sha(red)==hr&&sha(sound)==hs,"original bytes changed");
        std::cerr<<"AUDIO_COVERAGE_END failures="<<failures<<" originals unchanged\n";
        return failures?1:0;
    }catch(const std::exception&e){std::cerr<<"AUDIO_COVERAGE_FATAL "<<e.what()<<"\n";return 1;}
}
