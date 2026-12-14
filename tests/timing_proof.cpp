#include "core/timingproof.h"
#include "core/edits.h"
#include "core/store.h"
#include "media/mediaengine.h"
#include "studio.h"
#include "common.h"
#include <QCryptographicHash>
#include <QElapsedTimer>
#include <QFile>
#include <QGuiApplication>
#include <QProcess>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QThread>
#include <QtEndian>
#include <cmath>
#include <iostream>
#include <stdexcept>

namespace {
constexpr int W=160,H=90,Fps=25,Rate=48000;
void check(bool b,const QString &msg){if(!b)throw std::runtime_error(msg.toStdString());}
QJsonObject clip(const QString &id,const QString &asset,qint64 start,qint64 in,qint64 len,double volume=1){return {{"id",id},{"assetId",asset},{"track","video"},{"startMs",start},{"inMs",in},{"durationMs",len},{"volume",volume}};}
QJsonObject row(const QJsonObject &d,const QString &id){for(const auto &v:d.value("clips").toArray())if(v.toObject().value("id")==id)return v.toObject();return {};}
QJsonObject replace(QJsonObject d,const QJsonObject &r){auto a=d.value("clips").toArray();const auto i=indexOfId(a,r.value("id").toString());check(i>=0,"missing fixture clip");a[i]=r;d["clips"]=a;return d;}
QJsonObject stable(QJsonObject d){for(const auto *k:{"revision","openedAt","updatedAt"})d.remove(k);return d;}
QJsonObject doc(){auto d=Edit::newDocument("synthetic exact timing");d["id"]="p";d["revision"]=3;d["fps"]=Fps;d["width"]=W;d["height"]=H;d["fpsAutomatic"]=false;d["formatManual"]=true;d["trashedAt"]=QJsonValue::Null;
    auto a=clip("a","source",0,500,3000,.6);a["fadeInMs"]=100;a["audit"]=QJsonObject{{"unknown",QJsonValue::Null}};
    auto b=clip("b","peer",7000,0,1000,.7);
    d["clips"]=QJsonArray{a,b,QJsonObject{{"id","caption"},{"track","subtitle"},{"startMs",6900},{"durationMs",200},{"text","protected"}}};
    d["assets"]=QJsonArray{QJsonObject{{"id","source"},{"kind","video"},{"durationMs",4000}},QJsonObject{{"id","peer"},{"kind","video"},{"durationMs",2000}}};return d;}
QJsonObject speed(qint64 ppm){return {{"kind","speed"},{"clipId","a"},{"sourceInMs",500},{"sourceSpanMs",3000},{"oldRatePpm",1000000},{"ratePpm",ppm}};}
QJsonObject transition(qint64 at=2000,qint64 dur=400){return {{"kind","transition"},{"leftClipId","a"},{"rightClipId","b"},{"atMs",at},{"durationMs",dur},{"preset","dissolve"}};}
QJsonObject checked(const QJsonObject &d,const QJsonObject &op){const auto a=TimingProof::prepare(d,op);check(!a.isEmpty()&&TimingProof::verify(d,op,a),"C++ and independent Rust exact shadow disagree");return a;}
void refused(const QJsonObject &d,const QJsonObject &op){const auto before=d;check(TimingProof::prepare(d,op).isEmpty()&&!TimingProof::verify(d,op,d)&&before==d,"unexpected timing request accepted");}
void rejectTampered(const QJsonObject &d,const QJsonObject &op,QJsonObject a){a["openedAt"]="tampered";check(!TimingProof::verify(d,op,a),"unrelated root accepted");}
void unit(){
    const auto d=doc();for(qint64 rate:{500000,2000000,1333333,2500000}){const auto op=speed(rate),a=checked(d,op);auto expected=row(d,"a");expected["speed"]=double(rate)/1e6;expected["sourceDurationMs"]=3000;expected["durationMs"]=qRound64(3000/(double(rate)/1e6));check(a==replace(d,expected),"speed exact rows/source/fades/volume");rejectTampered(d,op,a);auto tampered=row(a,"b");tampered["startMs"]=6500;check(!TimingProof::verify(d,op,replace(a,tampered)),"foreign placement accepted");}
    auto old=checked(d,speed(2000000));auto second=speed(500000);second["oldRatePpm"]=2000000;check(row(checked(old,second),"a").value("durationMs")==6000,"existing explicit source span/rate");
    auto standalone=d;auto sound=row(standalone,"a");sound["track"]="audio";auto aa=standalone.value("assets").toArray();auto soundAsset=aa.at(0).toObject();soundAsset["kind"]="audio";aa[0]=soundAsset;standalone["assets"]=aa;standalone=replace(standalone,sound);check(row(checked(standalone,speed(2000000)),"a").value("durationMs")==1500,"standalone audio gain/source preserved");
    auto a=row(d,"a");auto o=speed(500000);o["clipId"]="missing";refused(d,o);o=speed(500000);o["sourceInMs"]=0;refused(d,o);o=speed(500000);o["sourceSpanMs"]=2000;refused(d,o);o=speed(500000);o["oldRatePpm"]=2000000;refused(d,o);o=speed(500000);o["ripple"]=true;refused(d,o);refused(d,speed(1000000));refused(d,speed(99999));
    auto b=row(d,"b");b["startMs"]=5500;refused(replace(d,b),speed(500000));b["startMs"]=2700;refused(replace(d,b),speed(2000000));
    for(const auto &field:{QString("sourceDurationMs"),QString("audioDetached"),QString("separatedFrom"),QString("mixEnvelope"),QString("transition")}){a=row(d,"a");a[field]=QJsonValue::Null;refused(replace(d,a),speed(2000000));}
    auto linked=row(d,"caption");linked["sourceClipId"]="a";refused(replace(d,linked),speed(2000000));
    a=row(d,"a");a["fadeOutMs"]=2000;refused(replace(d,a),speed(2000000));a=row(d,"a");a["sourceDurationMs"]=4000;refused(replace(d,a),speed(500000));
    auto before=d;a=row(before,"a");a["durationMs"]=2000;a["inMs"]=0;b=row(before,"b");b["startMs"]=2000;b["durationMs"]=2000;before=replace(replace(before,a),b);
    const auto op=transition();const auto result=checked(before,op);auto expected=b;expected["transition"]=QJsonObject{{"id","dissolve"},{"fromClipId","a"},{"durationMs",400}};check(result==replace(before,expected),"native transition exact only-right field");
    auto wrong=op;wrong["leftClipId"]="caption";refused(before,wrong);wrong=op;wrong["preset"]="black-dip";refused(before,wrong);refused(before,transition(2001));refused(before,transition(2000,79));refused(before,transition(2000,1001));refused(result,op);
    auto disabled=b;disabled["disabled"]=true;refused(replace(before,disabled),op);auto overlay=b;overlay["videoLane"]="other";refused(replace(before,overlay),op);auto gap=b;gap["startMs"]=2010;refused(replace(before,gap),op);auto overlap=b;overlap["startMs"]=1990;refused(replace(before,overlap),op);
    // Old manual behaviors independently observable, not silently changed by
    // the isolated capability: shortening ripples adjacent following video;
    // transition duration is clamped and left ID is not a legacy selector.
    auto legacy=before;Edit::apply(legacy,"setSpeed",{{"clipId","a"},{"speed",2}});check(row(legacy,"b").value("startMs")==1000,"legacy manual ripple changed");
    legacy=before;Edit::apply(legacy,"setTransition",{{"rightClipId","b"},{"durationMs",1499},{"transitionId","dissolve"}});check(row(legacy,"b").value("transition").toObject().value("durationMs")==1000,"legacy manual clamp changed");
    // Differential actual qRound64, including exact halves, varying ms and
    // fractional ppm. On a numerical disagreement the internal route must
    // decline rather than produce a different duration than native manual.
    int accepted=0,rejected=0;for(qint64 n:QList<qint64>{1,2,3,7,17,33,99,251,999,2345,9999,19999,1999999999LL})for(qint64 rate:{100000,125000,500000,750000,1000001,1333333,1500000,2000000,2500000,3999999,10000000}){
        auto q=d;auto x=row(q,"a");x["startMs"]=0;x["inMs"]=0;x["durationMs"]=n;x.remove("fadeInMs");auto z=q.value("assets").toArray();auto m=z.at(0).toObject();m["durationMs"]=2147483647;z[0]=m;q["assets"]=z;q["clips"]=QJsonArray{x};
        QJsonObject r{{"kind","speed"},{"clipId","a"},{"sourceInMs",0},{"sourceSpanMs",n},{"oldRatePpm",1000000},{"ratePpm",rate}};
        const auto mathematical=qMax<qint64>(1,(n*1000000+rate/2)/rate);const auto native=qMax<qint64>(1,qRound64(n/(double(rate)/1000000)));
        if(mathematical!=native||native>2147483647||native==n){refused(q,r);++rejected;}else{const auto s=checked(q,r);check(row(s,"a").value("durationMs").toInteger()==native,"duration qRound64 differential");++accepted;}}
    std::cout<<"PASS strict unit/differential accepted="<<accepted<<" declined="<<rejected<<" native manual ripple/clamp unchanged\n";
}
QByteArray ff(QStringList args){args.prepend("error");args.prepend("-v");args.prepend("-nostdin");QProcess p;p.start("ffmpeg",args);check(p.waitForStarted()&&p.waitForFinished(45000)&&p.exitStatus()==QProcess::NormalExit&&p.exitCode()==0,"ffmpeg "+QString::fromUtf8(p.readAllStandardError()));return p.readAllStandardOutput();}
QString sha(const QString &p){QFile f(p);check(f.open(QIODevice::ReadOnly),"source sha");QCryptographicHash h(QCryptographicHash::Sha256);check(h.addData(&f),"source sha read");return QString::fromLatin1(h.result().toHex());}
QJsonObject asset(const QString &id,const QString &path){auto a=MediaEngine::probe(path);check(!a.contains("error")&&a.value("durationMs").toInteger()>0,"probe source");a["id"]=id;a["path"]=QFileInfo(path).canonicalFilePath();a["name"]=id;a["imported"]=true;return a;}
#ifdef Q_OS_WIN
constexpr auto Encoder="libopenh264";
#else
constexpr auto Encoder="libx264";
#endif
void makeColor(const QString &path,const QString &color,int hz,int sec){ff({"-y","-f","lavfi","-i",QString("color=c=%1:s=160x90:r=25:d=%2").arg(color).arg(sec),"-f","lavfi","-i",QString("sine=frequency=%1:sample_rate=48000:duration=%2").arg(hz).arg(sec),"-c:v",Encoder,"-pix_fmt","yuv420p","-c:a","aac","-shortest",path});}
void makeVaried(const QString &path){QStringList args{"-y"},join;const QStringList colors{"red","lime","blue","yellow"};const QList<int> hz{220,440,690,880};for(int i=0;i<4;++i){args<<"-f"<<"lavfi"<<"-i"<<QString("color=c=%1:s=160x90:r=25:d=1").arg(colors[i])<<"-f"<<"lavfi"<<"-i"<<QString("sine=frequency=%1:sample_rate=48000:duration=1").arg(hz[i]);join<<QString("[%1:v][%2:a]").arg(2*i).arg(2*i+1);}
    args<<"-filter_complex"<<(join.join("")+"concat=n=4:v=1:a=1[v][a]")<<"-map"<<"[v]"<<"-map"<<"[a]"<<"-c:v"<<Encoder<<"-pix_fmt"<<"yuv420p"<<"-c:a"<<"aac"<<path;ff(args);}
struct Output{QByteArray rgb,pcm;};
Output render(const QJsonObject &d,const QString &path,qint64 duration){MediaEngine m;bool done=false;QString error;QObject::connect(&m,&MediaEngine::exportFinished,&m,[&](const QString&,const QString &e){error=e;done=true;});m.exportProject(d,path);QElapsedTimer t;t.start();while(!done&&t.elapsed()<90000){QCoreApplication::processEvents(QEventLoop::AllEvents,10);QThread::msleep(2);}check(done&&error.isEmpty(),"actual export failed "+error);
    Output o{ff({"-i",path,"-map","0:v:0","-pix_fmt","rgb24","-f","rawvideo","-"}),ff({"-i",path,"-map","0:a:0","-ar","48000","-ac","1","-f","s16le","-"})};check(o.rgb.size()==qint64(W)*H*3*Fps*duration/1000&&!o.pcm.isEmpty(),"actual output frame/audio count");return o;}
struct RGB{double r,g,b;};
RGB pixel(const Output &o,double time){const auto frame=qsizetype(time*Fps),off=frame*W*H*3;check(off+W*H*3<=o.rgb.size(),"sample out of video");double r=0,g=0,b=0;int n=0;for(int y=15;y<45;++y)for(int x=25;x<135;++x){auto k=off+(y*W+x)*3;r+=uchar(o.rgb[k]);g+=uchar(o.rgb[k+1]);b+=uchar(o.rgb[k+2]);++n;}return {r/n,g/n,b/n};}
void color(const Output &o,double time,int kind){const auto c=pixel(o,time);const double a[3]{c.r,c.g,c.b};if(kind==3)check(c.r>175&&c.g>175&&c.b<70,"yellow sample");else{check(a[kind]>170&&a[(kind+1)%3]<85&&a[(kind+2)%3]<85,"source-coded color mismatch");}}
double tone(const Output &o,double at,double window,int hz){const auto start=qsizetype((at-window/2)*Rate),n=qsizetype(window*Rate);check(start>=0&&2*(start+n)<=o.pcm.size(),"audio sample outside stream");double a=0,b=0;for(qsizetype i=0;i<n;++i){const double v=qFromLittleEndian<qint16>(reinterpret_cast<const uchar*>(o.pcm.constData()+(start+i)*2))/32768.;const double ph=2*3.14159265358979323846*hz*i/Rate;a+=v*cos(ph);b+=v*sin(ph);}return hypot(a,b)/n;}
void audio(const Output&o,double at,double window,int expected){const QList<int> hz{220,440,690,880,1120};const auto wanted=tone(o,at,window,expected);check(wanted>.0015,"expected source audio absent");for(int h:hz)if(h!=expected)check(wanted>tone(o,at,window,h)*2.5,"source audio cue misaligned or replaced");}
QJsonObject persist(const QJsonObject &before,const QJsonObject &op,const QString &root){const auto pid=before.value("id").toString();auto after=checked(before,op);auto final=after;auto peer=Edit::newDocument("untouched project");peer["id"]="untouched-peer";peer["revision"]=7;final["revision"]=before.value("revision").toInteger()+1;
    {Store db(root);db.transaction([&]{db.saveDocument(before);db.saveDocument(peer);});auto wrong=op;if(op.value("kind")=="speed")wrong["sourceInMs"]=999;else wrong["atMs"]=2001;check(TimingProof::prepare(before,wrong).isEmpty()&&db.get("documents",pid)==before&&!db.hasRoundEdits(pid,"timing-fixture"),"invalid timing operation modified Store");const auto patch=Edit::diff(before,after);check(!patch.isEmpty(),"native timing history patch absent");
        // This is a test-only store publication, not a production owner
        // receipt. Future AI host must add owner/source/epoch/durable receipts.
        db.transaction([&]{check(db.get("documents",pid)==before,"before CAS");db.saveDocument(final);db.record(pid,"AI","internal timing fixture only","timing-fixture",patch);});check(db.hasSingleActiveAIRoundEdit(pid,"timing-fixture"),"native history not recorded");}
    {MediaEngine m;Studio s(root,&m);s.openProject(pid);s.undoRound();Store db(root);check(stable(db.get("documents",pid))==stable(before)&&db.get("documents","untouched-peer")==peer,"real Studio undo exact/peer");}
    {MediaEngine m;Studio s(root,&m);s.openProject(pid);s.redo();Store db(root);check(stable(db.get("documents",pid))==stable(after)&&db.get("documents","untouched-peer")==peer,"cold real native redo exact/peer");}
    {Store db(root,Store::Access::ReadOnly);const auto saved=db.get("documents",pid);check(stable(saved)==stable(after)&&db.get("documents","untouched-peer")==peer,"cold actual persisted after exact/peer");return saved;}
}
void media(){QTemporaryDir t(QDir::tempPath()+"/antcut-timing-core-XXXXXX");check(t.isValid(),"isolated synthetic sources");if(!qEnvironmentVariable("ANTCUT_TIMING_EVIDENCE_DIR").isEmpty()){t.setAutoRemove(false);std::cerr<<"SYNTHETIC_FIXTURE_ROOT "<<t.path().toStdString()<<std::endl;}const auto varied=t.filePath("varied.mp4"),peer=t.filePath("peer.mp4"),red=t.filePath("red.mp4"),blue=t.filePath("blue.mp4");makeVaried(varied);makeColor(peer,"white",1120,2);makeColor(red,"red",220,3);makeColor(blue,"blue",880,3);const QStringList paths{varied,peer,red,blue};QStringList hashes;for(const auto&p:paths)hashes<<sha(p);
    auto d=doc();d["assets"]=QJsonArray{asset("source",varied),asset("peer",peer)};
    const auto slow=persist(d,speed(500000),t.filePath("slow-store")),fast=persist(d,speed(2000000),t.filePath("fast-store"));
    const auto a=render(slow,t.filePath("slow.mp4"),8000),b=render(fast,t.filePath("fast.mp4"),8000);
    const QList<double> sTimes{.35,1.5,3.5,5.5},fTimes{.12,.4,1.0,1.4};const QList<int> hz{220,440,690,880};for(int i=0;i<4;++i){color(a,sTimes[i],i);color(b,fTimes[i],i);audio(a,sTimes[i],.2,hz[i]);audio(b,fTimes[i],.1,hz[i]);}
    audio(a,7.5,.2,1120);audio(b,7.5,.2,1120);const auto pa=tone(a,7.5,.2,1120),pb=tone(b,7.5,.2,1120);check(std::abs(pa/pb-1)<.03,"unrelated peer gain drift");
    const auto x=pixel(a,6.5),y=pixel(b,2.4);check(x.r<25&&x.g<25&&x.b<25&&y.r<25&&y.g<25&&y.b<25,"fixed placement gap disappeared");
    auto c=doc();c["assets"]=QJsonArray{asset("source",red),asset("peer",blue)};c["clips"]=QJsonArray{clip("a","source",0,0,2000,.7),clip("b","peer",2000,0,2000,.8)};
    const auto changed=persist(c,transition(),t.filePath("transition-store"));const auto cut=render(c,t.filePath("cut.mp4"),4000),blend=render(changed,t.filePath("blend.mp4"),4000);
    color(cut,1.8,0);color(cut,2.2,2);color(blend,1.8,0);color(blend,2.6,2);const auto middle=pixel(blend,2.2);check(middle.r>40&&middle.b>40&&middle.g<60,"genuine red/blue dissolve (not fade to black)");check(cut.pcm==blend.pcm,"dissolve changed original audio PCM");
    for(int i=0;i<paths.size();++i)check(sha(paths.at(i))==hashes.at(i),"original source bytes changed");
    const auto evidence=qEnvironmentVariable("ANTCUT_TIMING_EVIDENCE_DIR");if(!evidence.isEmpty()){check(QDir().mkpath(evidence),"evidence dir");for(const auto&n:QStringList{"varied.mp4","peer.mp4","red.mp4","blue.mp4","slow.mp4","fast.mp4","cut.mp4","blend.mp4"})check(QFile::copy(t.filePath(n),QDir(evidence).filePath(n)),"copy synthetic proof");}
    std::cout<<"PASS real native .5/2x source-coded color and original audio cues, 200f each, fixed gap/peer; genuine dissolve RGB="<<middle.r<<','<<middle.g<<','<<middle.b<<" PCM="<<cut.pcm.size()<<" bytes exact; true native history undo/redo/cold, sources unchanged\n";
}
}
int main(int argc,char**argv){QGuiApplication app(argc,argv);try{unit();if(app.arguments().contains("--unit"))return 0;if(QStandardPaths::findExecutable("ffmpeg").isEmpty())return 77;media();return 0;}catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}}
