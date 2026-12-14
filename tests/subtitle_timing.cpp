#include "core/edits.h"
#include "core/store.h"
#include "media/mediaengine.h"
#include "studio.h"
#include "typedintent.h"
#include "common.h"
#include <QElapsedTimer>
#include <QFileInfo>
#include <QGuiApplication>
#include <QImage>
#include <QJsonDocument>
#include <QProcess>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QThread>
#include <cmath>
#include <iostream>
#include <stdexcept>

namespace {
const QString text=QStringLiteral("实际售价 23 元");
const QString prompt=QStringLiteral("把第1条字幕改为「实际售价 23 元」，只改文字，其他不动");
void ck(bool ok,const QString &why){if(!ok)throw std::runtime_error(why.toStdString());}
QJsonObject row(const QJsonObject &doc,const QString &id){
    for(const auto &v:doc.value("clips").toArray())if(v.toObject().value("id")==id)return v.toObject();
    throw std::runtime_error("caption fixture row absent");
}
QJsonObject replace(QJsonObject d,const QJsonObject &replacement){
    auto clips=d.value("clips").toArray();
    for(qsizetype i=0;i<clips.size();++i)if(clips.at(i).toObject().value("id")==replacement.value("id")){
        clips[i]=replacement;d["clips"]=clips;return d;
    }
    throw std::runtime_error("cannot replace absent fixture clip");
}
QJsonObject document(int count=8,const QJsonValue &marker=QJsonValue(QJsonValue::Undefined)){
    auto d=Edit::newDocument("synthetic native timing");
    d["id"]="project";d["revision"]=20;d["width"]=320;d["height"]=180;d["fps"]=30;
    d["fpsAutomatic"]=false;d["formatManual"]=true;d["trashedAt"]=QJsonValue::Null;
    QJsonArray assets,rows;
    for(int i=0;i<4;++i){
        const auto id=QString("asset-%1").arg(i);
        assets.append(QJsonObject{{"id",id},{"kind","video"},{"path",QString("synthetic-%1.mp4").arg(i)},
            {"name",QString("clip source %1").arg(i)},{"width",320},{"height",180},{"fps",30},
            {"durationMs",2000},{"hasAudio",true},{"imported",true}});
        rows.append(QJsonObject{{"id",QString("video-%1").arg(i)},{"track","video"},{"assetId",id},
            {"startMs",2000*i},{"durationMs",2000},{"inMs",0},{"volume",1},{"nativeUnknown",QJsonValue::Null}});
    }
    for(int i=4;i<count;++i) {
        QJsonObject c{{"id",QString("caption-%1").arg(i-4)},{"track","subtitle"},{"assetId",""},
            {"startMs",8000+(i-4)*850},{"durationMs",800},{"inMs",0},{"text",QString("用户原文 %1").arg(i)},
            {"userFacts",QJsonObject{{"price",23},{"note",QJsonValue::Null}}}};
        if(i==4)c.insert("autoReadingMs",marker);else c["autoReadingMs"]=QJsonValue::Null;
        rows.append(c);
    }
    d["assets"]=assets;d["clips"]=rows;return d;
}
QJsonObject exactChange(const QJsonObject &before,bool pin=false){
    auto c=row(before,"caption-0");c["text"]=text;
    if(pin)c.remove("autoReadingMs");
    return replace(before,c);
}
QJsonObject normalized(QJsonObject d){for(const auto k:{"revision","openedAt","updatedAt"})d.remove(k);return d;}
void checkExact(const QJsonObject &actual,const QJsonObject &expected,const QString &why){
    if(normalized(actual)!=normalized(expected)){
        std::cerr<<why.toStdString()<<" native="<<QJsonDocument(row(actual,"caption-0")).toJson(QJsonDocument::Compact).constData()
                 <<" expected="<<QJsonDocument(row(expected,"caption-0")).toJson(QJsonDocument::Compact).constData()<<"\n";
        throw std::runtime_error(why.toStdString());
    }
}
void roundtrip(const QJsonObject &before,const QJsonObject &after){
    const auto patch=Edit::diff(before,after);
    ck(!patch.isEmpty(),"caption history absent");
    auto d=after;
    ck(Edit::replay(d,patch,true)==0,"caption undo conflicts");
    checkExact(d,before,"caption undo exact");
    ck(Edit::replay(d,patch,false)==0,"caption redo conflicts");
    checkExact(d,after,"caption redo exact");
}
void direct(){
    // Exact Perf native fixture shape/order and existing nested user facts.
    const auto big=document(513);
    auto actual=big;
    Edit::apply(actual,"subtitle",{{"clipId","caption-0"},{"text",text}});
    checkExact(actual,exactChange(big),"513 rows absent-marker manual text-only timing");
    roundtrip(big,actual);
    const auto patch=Edit::diff(big,actual);
    ck(patch.size()==1&&patch.at(0).toObject().value("field")=="text","manual text-only touched another field");
    for(const auto &marker:QList<QJsonValue>{QJsonValue::Null,0,1200,-5,800.5,QString("800"),false,QJsonValue(QJsonValue::Undefined)}){
        const auto before=document(8,marker);actual=before;
        Edit::apply(actual,"subtitle",{{"clipId","caption-0"},{"text",text}});
        checkExact(actual,exactChange(before),"fixed/stale/malformed marker native edit");
        roundtrip(before,actual);
        auto style=before;
        Edit::apply(style,"subtitle",{{"clipId","caption-0"},{"color","#aa0088"}});
        auto c=row(before,"caption-0");c["color"]="#aa0088";
        checkExact(style,replace(before,c),"appearance-only should retain timing marker");
    }
    const auto automatic=document(8,800);
    actual=automatic;
    Edit::apply(actual,"subtitle",{{"clipId","caption-0"},{"text",text}});
    auto c=row(automatic,"caption-0");c["text"]=text;c["durationMs"]=1785;c["autoReadingMs"]=1785;
    checkExact(actual,replace(automatic,c),"genuine automatic reading duration no longer updates");
    roundtrip(automatic,actual);
    auto identical=automatic;
    Edit::apply(identical,"subtitle",{{"clipId","caption-0"},{"text",row(automatic,"caption-0").value("text")}});
    checkExact(identical,automatic,"unchanged automatic text re-timed");
    auto shorter=replace(automatic,c);
    auto withFades=row(shorter,"caption-0");withFades["fadeInMs"]=900;withFades["fadeOutMs"]=700;
    shorter=replace(shorter,withFades);
    Edit::apply(shorter,"subtitle",{{"clipId","caption-0"},{"text","短"}});
    withFades["text"]="短";withFades["durationMs"]=1000;withFades["autoReadingMs"]=1000;withFades["fadeOutMs"]=100;
    ck(row(shorter,"caption-0")==withFades,"genuine auto shortening no longer clamps fades");
    auto pinned=automatic;
    Edit::apply(pinned,"subtitle",{{"clipId","caption-0"},{"text",text},{"durationMs",800}});
    checkExact(pinned,exactChange(automatic,true),"explicit duration must pin marker");
    auto newDoc=Edit::newDocument("automatic creation");
    Edit::apply(newDoc,"subtitle",{{"text",text},{"startMs",500}});
    auto created=newDoc.value("clips").toArray().last().toObject();
    ck(created.value("durationMs")==1785&&created.value("autoReadingMs")==1785&&created.value("startMs")==500,
       "new automatic caption creation changed");
    auto manualNew=Edit::newDocument("manual creation");
    Edit::apply(manualNew,"subtitle",{{"text",text},{"startMs",500},{"durationMs",800}});
    created=manualNew.value("clips").toArray().last().toObject();
    ck(created.value("durationMs")==800&&!created.contains("autoReadingMs"),"new timed caption changed");
    std::cout<<"PASS actual native 513 missing marker; fixed/null/stale/malformed/auto/noop/style/new/explicit-pin; exact field undo/redo\n";
}
void typed(){
    ck(TypedIntent::enabled(),"typed native fixture gate disabled");
    const QJsonObject journal{{"verified",QJsonArray{}},{"legacy_applied",QJsonArray{}},{"artifact",QJsonValue::Null}};
    for(const auto &marker:QList<QJsonValue>{QJsonValue(QJsonValue::Undefined),QJsonValue::Null,0,1200,800}){
        const auto before=document(8,marker);
        const auto basis=TypedIntent::freeze(prompt,before,newId(),{},0);
        ck(basis.value("state")=="bound","host literal caption not bound "+basis.value("reason").toString());
        const auto intent=TypedIntent::initialIntent(basis);
        const auto validated=TypedIntent::request(basis,intent,{{"kind","validate"}});
        ck(validated.value("ok").toBool(),"actual Rust validation failed: "+TypedIntent::reason(validated));
        const auto result=validated.value("result").toObject();
        const auto steps=result.value("steps").toArray();
        ck(steps.size()==1,"unexpected caption plan length");
        const auto cmd=steps.at(0).toObject().value("native_command").toObject();
        const bool pin=marker==QJsonValue(800);
        ck(cmd.value("type")=="subtitle"&&cmd.value("clipId")=="caption-0"&&cmd.value("text")==text&&
            (pin ? cmd.value("durationMs")==800 : !cmd.contains("durationMs")),"Rust marker command mismatch");
        auto actual=before;
        Edit::apply(actual,"subtitle",cmd);
        actual["revision"]=before.value("revision").toInteger()+1;
        actual["updatedAt"]=nowISO();
        checkExact(actual,exactChange(before,pin),"actual native/Rust caption row changed protected timing/metadata");
        const auto planned=result.value("planned_document").toObject();
        ck(TypedIntent::fingerprint(actual)==TypedIntent::fingerprint(planned),"exact native/Rust canonical after fingerprint");
        const auto proof=TypedIntent::request(basis,intent,{{"kind","verify_step"},{"before",before},{"after",actual},{"journal",journal},{"index",0}});
        ck(proof.value("ok").toBool(),"actual native verify step failed: "+TypedIntent::reason(proof));
        auto wrong=row(actual,"caption-0");wrong["durationMs"]=801;
        auto forged=TypedIntent::request(basis,intent,{{"kind","verify_step"},{"before",before},{"after",replace(actual,wrong)},{"journal",journal},{"index",0}});
        ck(!forged.value("ok").toBool(),"unapproved timing accepted");
        wrong=row(actual,"caption-0");
        if(wrong.contains("autoReadingMs"))wrong.remove("autoReadingMs");else wrong["autoReadingMs"]=QJsonValue::Null;
        forged=TypedIntent::request(basis,intent,{{"kind","verify_step"},{"before",before},{"after",replace(actual,wrong)},{"journal",journal},{"index",0}});
        ck(!forged.value("ok").toBool(),"absent/null marker proof weakened");
        roundtrip(before,actual);
        const auto next=TypedIntent::freeze(prompt,actual,newId(),{},0);
        const auto noop=TypedIntent::request(next,TypedIntent::initialIntent(next),{{"kind","validate"}});
        ck(noop.value("ok").toBool()&&noop.value("result").toObject().value("disposition")=="already_satisfied",
           "literal same text did not remain a proven no-op");
    }
    std::cout<<"PASS 5 actual host-bound Rust plans, native after-state fingerprints/receipts, wrong timing and marker denied, exact no-op\n";
}
constexpr int W=160,H=90,FPS=25,Dur=3000;
QByteArray ff(QStringList args){
    args.prepend("error");args.prepend("-v");args.prepend("-nostdin");
    QProcess p;p.start("ffmpeg",args);
    ck(p.waitForStarted()&&p.waitForFinished(45000)&&p.exitCode()==0,"ffmpeg: "+QString::fromUtf8(p.readAllStandardError()));
    return p.readAllStandardOutput();
}
void spin(const std::function<bool()> &ready,int timeout=30000){
    QElapsedTimer t;t.start();while(!ready()&&t.elapsed()<timeout){QCoreApplication::processEvents(QEventLoop::AllEvents,10);QThread::msleep(3);}
    ck(ready(),"native media or edit callback timeout");
}
struct Output{QByteArray rgb,pcm;};
Output render(const QJsonObject &d,const QString &path){
    MediaEngine media;bool ready=false;QString error;
    QObject::connect(&media,&MediaEngine::exportFinished,&media,[&](const QString&,const QString &why){error=why;ready=true;});
    media.exportProject(d,path);spin([&]{return ready;},60000);ck(error.isEmpty(),"native export "+error);
    Output out{ff({"-i",path,"-map","0:v:0","-pix_fmt","rgb24","-f","rawvideo","-"}),
               ff({"-i",path,"-map","0:a:0","-ar","48000","-ac","1","-f","s16le","-"})};
    const qint64 expectedBytes=qint64(W)*H*3*(FPS*Dur/1000);
    if(out.rgb.size()!=expectedBytes||out.pcm.isEmpty()){
        QProcess probe;probe.start("ffprobe",{"-v","error","-show_entries","stream=codec_type,width,height,nb_frames,duration,r_frame_rate","-of","json",path});
        probe.waitForFinished(10000);
        std::cerr<<"RAW count rgb="<<out.rgb.size()<<" expected="<<expectedBytes<<" pcm="<<out.pcm.size()<<" "
                 <<probe.readAllStandardOutput().constData()<<"\n";
        ck(false,"native export raw samples count");
    }
    return out;
}
double mae(const QByteArray &a,const QByteArray &b,int from,int end){
    ck(a.size()==b.size(),"decoded frame count mismatch");
    qint64 sum=0;const auto lo=from*W*H*3,hi=end*W*H*3;
    for(int i=lo;i<hi;++i)sum+=std::abs(int(uchar(a.at(i)))-int(uchar(b.at(i))));
    return double(sum)/(hi-lo);
}
double reviewMae(const QImage &a,const QImage &b){
    ck(!a.isNull()&&!b.isNull()&&a.size()==b.size(),"native composed review frames unavailable");
    const auto left=a.convertToFormat(QImage::Format_RGB888),right=b.convertToFormat(QImage::Format_RGB888);
    qint64 sum=0;
    for(int y=0;y<left.height();++y)for(int x=0;x<left.width()*3;++x)
        sum+=std::abs(int(left.constScanLine(y)[x])-int(right.constScanLine(y)[x]));
    return double(sum)/(left.width()*left.height()*3);
}
void sample(const QByteArray &rgb,const QString &name){
    const auto root=qEnvironmentVariable("ANTCUT_SUBTITLE_EVIDENCE_DIR");
    if(root.isEmpty())return;
    const auto offset=20*W*H*3;
    QImage im(reinterpret_cast<const uchar *>(rgb.constData()+offset),W,H,W*3,QImage::Format_RGB888);
    ck(im.copy().save(QDir(root).filePath(name+".png")),"caption frame screenshot");
}
void studioMedia(){
    QTemporaryDir t(QDir::tempPath()+"/antcut-subtitle-timing-XXXXXX");ck(t.isValid(),"isolated fixture");
#ifdef Q_OS_WIN
    constexpr auto codec="libopenh264";
#else
    constexpr auto codec="libx264";
#endif
    const auto path=t.filePath("caption-source.mp4");
    ff({"-y","-f","lavfi","-i","color=c=0x295585:s=160x90:r=25:d=3",
        "-f","lavfi","-i","sine=frequency=330:sample_rate=48000:duration=3","-c:v",codec,
        "-pix_fmt","yuv420p","-c:a","aac","-shortest",path});
    auto before=Edit::newDocument("native real caption edit");
    before["id"]="subtitle-real-project";before["revision"]=20;before["width"]=W;before["height"]=H;before["fps"]=FPS;
    before["fpsAutomatic"]=false;before["formatManual"]=true;before["trashedAt"]=QJsonValue::Null;
    auto asset=MediaEngine::probe(path);
    ck(!asset.contains("error")&&asset.value("durationMs").toInteger()>=Dur,"native synthetic source probe");
    asset["id"]="real-source";asset["path"]=QFileInfo(path).canonicalFilePath();asset["name"]="caption-source";asset["imported"]=true;
    before["assets"]=QJsonArray{asset};
    auto cap=row(document(8),"caption-0");
    cap["startMs"]=520;cap["fontSize"]=18;cap["color"]="#ffffff";cap["verticalAlign"]="bottom";
    auto other=cap;other["id"]="caption-other";other["startMs"]=1720;other["text"]="保留其他字幕";other["autoReadingMs"]=QJsonValue::Null;
    before["clips"]=QJsonArray{QJsonObject{{"id","real-video"},{"track","video"},{"assetId","real-source"},{"startMs",0},
            {"inMs",0},{"durationMs",Dur},{"volume",1}},cap,other};
    const auto root=t.filePath("studio"),pid=before.value("id").toString();
    {Store db(root);db.saveDocument(before);}
    const auto first=render(before,t.filePath("before.mp4"));
    QJsonObject after,undone,redone;
    {
        MediaEngine media;Studio studio(root,&media);studio.openProject(pid);studio.setActiveConnectionId("local");
        ck(studio.error().isEmpty()&&studio.send(prompt),"native user command");
        spin([&]{const auto jobs=studio.jobs();return !studio.busy()&&!jobs.isEmpty()&&
            QStringList{"completed","failed"}.contains(jobs.first().toMap().value("status").toString());},30000);
        Store db(root);after=db.get("documents",pid);
        checkExact(after,exactChange(before),"actual Studio typed caption committed wrong timing");
        ck(after.value("revision").toInteger()==before.value("revision").toInteger()+1,"extra native transaction");
        const auto job=studio.jobs().first().toMap();
        ck(job.value("status")=="completed"&&!job.value("typedIntentKey").toString().isEmpty(),"typed job did not complete");
        const auto commands=db.get("jobs",job.value("id").toString()).value("commands").toArray();
        ck(commands.size()==1&&!db.get("typedIntentReceipts",job.value("id").toString()+"/"+commands.at(0).toObject().value("stepId").toString()).isEmpty(),
            "real typed receipt missing");
        spin([&]{return !media.preparingTimeline()&&media.durationMs()==Dur;});
        media.seek(800);spin([&]{return media.positionMs()==800;});
        studio.undo();undone=db.get("documents",pid);
        checkExact(undone,before,"real Studio native undo");
    }
    {
        MediaEngine media;Studio studio(root,&media);studio.openProject(pid);
        ck(QJsonArray::fromVariantList(studio.timelineClips())==before.value("clips"),"cold reopen undo timeline");
        studio.redo();Store db(root);redone=db.get("documents",pid);
        checkExact(redone,after,"cold native redo");
    }
    {
        MediaEngine media;Studio studio(root,&media);studio.openProject(pid);
        ck(QJsonArray::fromVariantList(studio.timelineClips())==after.value("clips"),"cold reopened redo timeline");
    }
    const auto second=render(after,t.filePath("after.mp4")),third=render(undone,t.filePath("undo.mp4")),fourth=render(redone,t.filePath("redo.mp4"));
    const int n=FPS*Dur/1000;
    const double target=mae(first.rgb,second.rgb,13,33);
    const double outsideA=mae(first.rgb,second.rgb,0,13),outsideB=mae(first.rgb,second.rgb,33,n);
    sample(first.rgb,"subtitle-before");sample(second.rgb,"subtitle-after");
    std::cout<<"CAPTION PIXELS target="<<target<<" outside="<<outsideA<<","<<outsideB<<" per-edge=";
    for(int frame:{0,12,13,14,20,31,32,33,34,40,74})
        std::cout<<frame<<":"<<mae(first.rgb,second.rgb,frame,frame+1)<<",";
    std::cout<<"\n";
    // Export encoding can change quantization of a subsequent identical
    // subtitle's pixels. Separately check the actual native compositor
    // before codec quantization at times safely away from frame boundaries.
    const QList<qint64> times{0,400,640,800,1160,1400,2000,2600,2880};
    const auto reviewBefore=MediaEngine::reviewFrames(before,times,W);
    const auto reviewAfter=MediaEngine::reviewFrames(after,times,W);
    ck(reviewBefore.size()==times.size()&&reviewAfter.size()==times.size(),"native review frames count");
    double reviewOutside=0,reviewInside=1e6;
    for(qsizetype i=0;i<times.size();++i){
        const auto error=reviewMae(reviewBefore.at(i),reviewAfter.at(i));
        if(times.at(i)>=520&&times.at(i)<1320)reviewInside=std::min(reviewInside,error);
        else reviewOutside=std::max(reviewOutside,error);
    }
    double codecOutsideMax=0;
    for(int i=0;i<n;++i)if(i<13||i>=33)codecOutsideMax=std::max(codecOutsideMax,mae(first.rgb,second.rgb,i,i+1));
    std::cout<<"native composed review min target MAE="<<reviewInside<<" max outside MAE="<<reviewOutside
             <<" encoded non-target max frame MAE="<<codecOutsideMax<<"\n";
    ck(target>0.25&&reviewInside>0.25&&reviewOutside==0&&outsideA<=0.1&&outsideB<=0.5&&codecOutsideMax<=2.0,
       "native caption composition timing or unrelated encoded picture changed");

    ck(first.pcm==second.pcm&&first.pcm==third.pcm&&second.pcm==fourth.pcm,"literal caption changed audible PCM");
    // Same document and same renderer can produce different lossy output
    // on an independent encoding pass. Preserve the original all-frame
    // result and independently test identical-input encoding controls.
    const auto repeatBefore=render(before,t.filePath("before-repeat-control.mp4"));
    const auto repeatAfter=render(after,t.filePath("after-repeat-control.mp4"));
    ck(first.pcm==repeatBefore.pcm&&second.pcm==repeatAfter.pcm,"same-input codec control changed PCM");
    const double undoEncoded=mae(first.rgb,third.rgb,0,n),redoEncoded=mae(second.rgb,fourth.rgb,0,n);
    const double baseEncode=mae(first.rgb,repeatBefore.rgb,0,n),changedEncode=mae(second.rgb,repeatAfter.rgb,0,n);
    // All decoded frames remain checked; measure the worst frame too.
    auto worst=[&](const Output &a,const Output &b){
        double w=0;for(int i=0;i<n;++i)w=std::max(w,mae(a.rgb,b.rgb,i,i+1));return w;
    };
    const double undoMax=worst(first,third),redoMax=worst(second,fourth);
    const double baseMax=worst(first,repeatBefore),changedMax=worst(second,repeatAfter);
    std::cout<<"ENCODE same-state control mean "<<baseEncode<<","<<changedEncode<<" max "<<baseMax<<","<<changedMax
             <<"; undo/redo mean "<<undoEncoded<<","<<redoEncoded<<" max "<<undoMax<<","<<redoMax<<"\n";
    // Obtain an independent native pre-encoding compositor proof of undo
    // and redo, at every frame center on Mac. Windows uses the separate
    // native FFmpeg compositor at safe interior samples to avoid hundreds
    // of process startups; every final encoded frame remains checked.
    QList<qint64> restoreTimes;
#ifdef Q_OS_WIN
    restoreTimes=times;
#else
    for(int i=0;i<n;++i)restoreTimes.append(i*1000/FPS+1000/(2*FPS));
#endif
    const auto rawBefore=MediaEngine::reviewFrames(before,restoreTimes,W);
    const auto rawUndo=MediaEngine::reviewFrames(undone,restoreTimes,W);
    const auto rawAfter=MediaEngine::reviewFrames(after,restoreTimes,W);
    const auto rawRedo=MediaEngine::reviewFrames(redone,restoreTimes,W);
    ck(rawBefore.size()==restoreTimes.size()&&rawUndo.size()==restoreTimes.size()&&
       rawAfter.size()==restoreTimes.size()&&rawRedo.size()==restoreTimes.size(),"restore native frame proof missing");
    double rawUndoMax=0,rawRedoMax=0;
    for(qsizetype i=0;i<restoreTimes.size();++i){
        rawUndoMax=std::max(rawUndoMax,reviewMae(rawBefore.at(i),rawUndo.at(i)));
        rawRedoMax=std::max(rawRedoMax,reviewMae(rawAfter.at(i),rawRedo.at(i)));
    }
    std::cout<<"NATIVE restore pre-encoding "<<restoreTimes.size()<<" frames exact max "
             <<rawUndoMax<<","<<rawRedoMax<<"\n";
    ck(rawUndoMax==0&&rawRedoMax==0,"native pre-encoding undo/redo differs");
    // Boundary frames must show the intended first/last target change,
    // while immediately adjacent encoded frames stay within small measured
    // codec quantization noise. Exact native row timing and raw compositor
    // proof above remain mandatory; a rendered target outside the interval
    // cannot pass purely by making the encoder less deterministic.
    ck(mae(first.rgb,second.rgb,12,13)<=0.1&&mae(first.rgb,second.rgb,33,34)<=0.1&&
       mae(first.rgb,second.rgb,13,14)>3.0&&mae(first.rgb,second.rgb,32,33)>3.0,
       "encoded change crosses exact fixture frame boundary");
    // Mac AVFoundation independent same-input control demonstrated mean
    // .166379 / worst .923889 (the actual redo had the very same metrics).
    // Require bounded every-frame codec variation AND exact independent
    // native composition, durable undo/redo fields and decoded PCM. The
    // old .1 mean alone falsely rejected a bit-exact native timeline.
    constexpr double codecMeanLimit=.25,codecWorstLimit=1.2;
    ck(baseEncode<=codecMeanLimit&&changedEncode<=codecMeanLimit&&baseMax<=codecWorstLimit&&changedMax<=codecWorstLimit,
       "same-input codec control exceeds measured tolerance");
    ck(undoEncoded<=codecMeanLimit&&redoEncoded<=codecMeanLimit&&undoMax<=codecWorstLimit&&redoMax<=codecWorstLimit,
       "native undo/redo rendered wrong output");
    sample(first.rgb,"subtitle-before");sample(second.rgb,"subtitle-after");
    std::cout<<"PASS actual Studio native receipt / seek / cold undo-redo; target frame MAE="<<target
             <<" outside="<<outsideA<<","<<outsideB<<" PCM exact "<<first.pcm.size()<<" bytes; native output undo/redo exact\n";
}
}
int main(int argc,char **argv){
    QGuiApplication app(argc,argv);
    try{
        direct();
        if(app.arguments().contains("--direct-only"))return 0;
        typed();
        if(app.arguments().contains("--typed-only"))return 0;
        if(QStandardPaths::findExecutable("ffmpeg").isEmpty()||QStandardPaths::findExecutable("ffprobe").isEmpty()){
            std::cerr<<"actual media gate requires ffmpeg/ffprobe\n";return 77;
        }
        studioMedia();return 0;
    }catch(const std::exception &e){std::cerr<<e.what()<<"\n";return 1;}
}
