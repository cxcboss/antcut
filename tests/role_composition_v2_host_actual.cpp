// Independent actual native user journey for additive V2 role schedule.
// No actual online model claim; genuine original-source JPEG/PCM/SRT
// recognition, controlled loopback visual reply, zero edit-provider calls.
#define main role_v2_existing_recognition_fixture_main
#include "source_understanding_host_actual.cpp"
#undef main
#include "rolecompositioncommit.h"
#include "core/sourceunderstandingcatalog.h"
#include "media/sourcemultirolew48proof.h"
#include "native_acceptance_capture.h"
#include <QtEndian>
#include <cmath>

namespace V2C=RoleCompositionCommit;
namespace Cat=SourceUnderstandingCatalog;
namespace {
void writeSource(const QString&p,const QByteArray&b){QFile f(p);require(f.open(QIODevice::WriteOnly|QIODevice::NewOnly)&&f.write(b)==b.size()&&f.flush(),"isolated source bytes");}
QByteArray tone(int ms,int hz,int amp,const QList<QPair<int,int>>&windows,int rate){
    const int perMs=rate/1000,n=ms*perMs,len=n*2;QByteArray out;
    auto u32=[&](quint32 v){char b[4];qToLittleEndian(v,b);out.append(b,4);};
    auto u16=[&](quint16 v){char b[2];qToLittleEndian(v,b);out.append(b,2);};
    out.append("RIFF");u32(36+len);out.append("WAVEfmt ");u32(16);u16(1);u16(1);u32(rate);u32(rate*2);u16(2);u16(16);
    out.append("data");u32(len);constexpr double pi=3.14159265358979323846;
    for(int i=0;i<n;++i){bool audible=false;for(const auto&w:windows)audible|=i>=w.first*perMs&&i<w.second*perMs;
        u16(quint16(audible?qint16(std::lround(amp*std::sin(2*pi*hz*i/rate))):0));}
    return out;
}
QString freshJob(Store&db,const QSet<QString>&before,const QString&pid){
    QString id;wait([&]{for(auto v:db.list("jobs")){const auto j=v.toObject();const auto jid=j.value("id").toString();
        if(j.value("projectId")==pid&&!before.contains(jid)){require(id.isEmpty()||id==jid,"unexpected second job");id=jid;}}
        return !id.isEmpty();},"actual owner job",30000);return id;
}
void idle(Endpoint&ep,int posts,int ms=350){
    QElapsedTimer t;t.start();while(t.elapsed()<ms){QCoreApplication::processEvents(QEventLoop::AllEvents,20);QThread::msleep(4);}
    require(!ep.pending&&ep.models.size()==posts,"unexpected edit-provider dispatch");
}
QByteArray decodeMedia(const QString&path,const QStringList&args){
    QProcess p;p.start(AudioTiming::executable("ffmpeg"),QStringList{"-nostdin","-v","error","-i",path}+args);
    require(p.waitForFinished(45000)&&p.exitStatus()==QProcess::NormalExit&&p.exitCode()==0,"actual independent FFmpeg decode");
    return p.readAllStandardOutput();
}
double frequency(const QByteArray&pcm,int hz,int a,int b){
    constexpr double pi=3.14159265358979323846;const int l=a*16,r=b*16,n=r-l;
    require(n>0&&pcm.size()>=2*r,"PCM time window missing");double x=0,y=0;
    for(int i=l;i<r;++i){const auto v=qFromLittleEndian<qint16>(reinterpret_cast<const uchar*>(pcm.constData()+2*i));
        x+=v*std::cos(2*pi*hz*i/16000.);y+=v*std::sin(2*pi*hz*i/16000.);}
    return std::sqrt(2*(x*x+y*y))/n;
}
void mediaOracle(const QString&out,const QString&blue,const QString&voice){
    const QStringList args{"-map","0:a:0","-ac","1","-ar","16000","-f","s16le","-"};
    const auto pcm=decodeMedia(out,args),source=decodeMedia(blue,args),external=decodeMedia(voice,args);
    require(pcm.size()>int(5.8*32000)&&pcm.size()<int(6.2*32000),"actual audio duration");
    const auto source640=frequency(source,640,1200,1600),external1000=frequency(external,1000,900,1300);
    const auto mix640=frequency(pcm,640,3200,3600),mix1000a=frequency(pcm,1000,1200,1600),
        mix1000b=frequency(pcm,1000,3300,3700),gap=frequency(pcm,1000,2300,2700),
        first640=frequency(pcm,640,1200,1600),late640=frequency(pcm,640,4800,5200);
    std::cerr<<"ROLE_V2_PCM frames="<<pcm.size()/2<<" source640="<<source640<<" external1000="<<external1000
        <<" mixed640="<<mix640<<" first1000="<<mix1000a<<" second1000="<<mix1000b<<" gap1000="<<gap
        <<" early640="<<first640<<" late640="<<late640<<"\n";
    require(source640>3000&&external1000>5000&&mix640/source640>.35&&mix640/source640<1.4&&
        mix1000a/external1000>.20&&mix1000a/external1000<.65&&mix1000b/external1000>.20&&
        mix1000b/external1000<.65&&gap<external1000*.1&&first640<source640*.1&&late640<source640*.1,
        "source/timeline independent audio clocks, actual native gain and original preservation");
    constexpr int w=160,h=90,frame=w*h*3;const auto rgb=decodeMedia(out,{"-vf","fps=4,scale=160:90","-pix_fmt","rgb24","-f","rawvideo","-"});
    const auto count=rgb.size()/frame;require(rgb.size()%frame==0&&count>=24&&count<=25,"actual six-second video duration");
    const auto pixel=[&](int t,int x,int y,int c){return int(quint8(rgb[t*frame+(y*w+x)*3+c]));};
    for(int t:{1,6,9})require(pixel(t,80,20,0)>pixel(t,80,20,2)+80,"red original source order");
    for(int t:{12,17,22})require(pixel(t,80,20,2)>pixel(t,80,20,0)+80,"blue original source order");
    const auto white=[&](int t){int n=0;for(int y=44;y<h;++y)for(int x=0;x<w;++x)
      if(pixel(t,x,y,0)>175&&pixel(t,x,y,1)>175&&pixel(t,x,y,2)>175)++n;return n;};
    require(white(4)>15&&white(8)<5&&white(16)>15&&white(21)<5,"actual authored subtitle clock and gaps");
}
}
int main(int argc,char**argv){
    QGuiApplication app(argc,argv);app.setQuitOnLastWindowClosed(false);
    qputenv("ANTCUT_SOURCE_UNDERSTANDING_ENABLE","1");qputenv("ANTCUT_SOURCE_UNDERSTANDING_LOCAL_KINDS_ENABLE","1");
    qputenv("ANTCUT_SOURCE_UNDERSTANDING_MULTIROLE_ENABLE","1");qputenv("ANTCUT_SOURCE_UNDERSTANDING_PLAN_ENABLE","1");
    qputenv("ANTCUT_SOURCE_UNDERSTANDING_WAV48_ENABLE","1");qputenv("ANTCUT_SOURCE_UNDERSTANDING_WAV48_MULTIROLE_ENABLE","1");
    qputenv("ANTCUT_SOURCE_AUDIO_CACHE_ENABLE","1");qputenv("ANTCUT_ROLE_COMPOSITION_V2_ENABLE","1");
    try{
        require(!Source48QueueProof::configuredFingerprint().isEmpty(),"actual pinned native48 runtime required");
        QTemporaryDir tmp;require(tmp.isValid(),"isolated native fixture");
        const auto cap=NativeAcceptanceCapture::folder("role-composition-v2-owned-actual");
        const auto root=tmp.filePath("library"),base=QFileInfo(tmp.path()).canonicalFilePath();
        const auto original=base+"/bridge-original.wav",voice=base+"/reading.wav",srt=base+"/original-lines.srt",
            unused=base+"/unselected-lines.srt";
        writeSource(original,tone(6000,640,8000,{{1000,2300}},16000));
        writeSource(voice,tone(5000,1000,12000,{{700,1700},{2600,3900}},48000));
        writeSource(srt,"1\n00:00:00,300 --> 00:00:01,200\nWINDOW VIEW\n\n2\n00:00:03,100 --> 00:00:04,000\nBRIDGE WALK\n");
        writeSource(unused,"1\n00:00:00,050 --> 00:00:00,150\nOUTSIDE-LITERAL\n");
        const auto red=makeVideo(tmp,"red-river","red"),blue=makeVideo(tmp,"blue-bridge","blue",original),
            peer=makeVideo(tmp,"outside-project","yellow");
        QHash<QString,QString> digests;for(const auto&p:{red,blue,peer,voice,srt,unused,original})digests[p]=sha(p);
        Endpoint ep;ep.captureImages=true;QString pid,peerPid,jid;QJsonObject initial,after,receipt,peerBefore;
        {
            MediaEngine media;Studio studio(root,&media);Store db(root);
            require(studio.saveConnection({{"id","v2-vision"},{"name","v2-vision"},{"kind","api"},{"model","image-model"},
                {"vision",true},{"visionModel","image-model"},{"visionAuto",false},{"endpoint",ep.url().section('?',0,0)}}),studio.error());
            studio.newProject("OTHER-PROJECT");peerPid=studio.projectId();studio.importBinUrls({QUrl::fromLocalFile(peer)});
            wait([&]{return db.get("documents",peerPid).value("assets").toArray().size()==1&&!studio.busy();},"peer import");
            peerBefore=db.get("documents",peerPid);studio.newProject("ROLE-V2-CURRENT");pid=studio.projectId();
            studio.setActiveConnectionId("v2-vision");
            studio.importBinUrls({QUrl::fromLocalFile(red),QUrl::fromLocalFile(blue),QUrl::fromLocalFile(voice),QUrl::fromLocalFile(srt),QUrl::fromLocalFile(unused)});
            wait([&]{return db.get("documents",pid).value("assets").toArray().size()==5&&!studio.busy();},"actual current imports");
            initial=db.get("documents",pid);require(initial.value("clips").toArray().isEmpty(),"initial editable draft blank");
            QHash<QString,QString> ids;for(auto v:initial.value("assets").toArray()){
                const auto a=v.toObject();ids[a.value("path").toString()]=a.value("id").toString();}
            require(ids.contains(red)&&ids.contains(blue)&&ids.contains(voice)&&ids.contains(srt)&&ids.contains(unused),"actual source native IDs");
            const auto jobs=jobIds(db);studio.prepareSourceRecognition("start");
            wait([&]{return studio.sourceRecognitionConsent().value("state").toString()=="ready";},"actual recognition consent");
            const auto consent=studio.sourceRecognitionConsent();
            require(consent.value("sourceCount").toInt()==5&&consent.value("videoCount").toInt()==2&&
                consent.value("audioCount").toInt()==1&&consent.value("subtitleCount").toInt()==2&&ep.models.isEmpty(),"actual recognition scope");
            studio.confirmSourceRecognition(consent.value("token").toString());
            const auto recognition=freshJob(db,jobs,pid);
            wait([&]{
                if(ep.pending){
                    require(ep.models.last()=="image-model"&&!ep.lastImages.isEmpty()&&!ep.lastRaw.contains("OUTSIDE-LITERAL")&&
                        !ep.lastRaw.contains("WINDOW VIEW"),"authored/private text sent to visual provider");
                    const auto im=ep.lastImages.first();const auto c=im.pixelColor(im.width()/2,im.height()/2);
                    if(c.blue()>c.red()+65)answerVisual(ep,"blue",digests.value(blue),blue);
                    else answerVisual(ep,"red",digests.value(red),red);
                }
                return terminal(db.get("jobs",recognition));},"real source recognition");
            const auto qjob=db.get("jobs",recognition);require(qjob.value("status")=="completed"&&db.get("documents",pid)==initial&&ep.models.size()==2,
                "recognition must persist without modifying timeline");
            const auto queue=qjob.value("sourceUnderstandingQueue").toString();
            const auto audioItem=Cat::item(Cat::state(db,queue),ids.value(voice)),audioLedger=db.get(Cat::localReceiptSpace,audioItem.value("localReceiptId").toString());
            const auto actual48=db.get(QString::fromLatin1(Source48QueueProof::space),audioLedger.value("producerReceiptId").toString());
            require(audioItem.value("state")=="partial"&&audioLedger.value("modality")=="audio_wav48"&&
                SourceMixedAudio48Proof::recorded(actual48,audioLedger,audioItem.value("localPlan").toObject(),
                    Cat::manifest(db,queue).value("consent").toObject(),Cat::assetRow(initial,ids.value(voice))),
                "actual native48 source evidence retained honestly partial");
            // Predeclared independent natural user task, not an implementation
            // token list or blind replay. Both source and timeline clocks differ.
            const QString first=QStringLiteral("请制作一个6秒可编辑草稿。先用视频「red-river.mp4」的第1秒至3.5秒，接着用视频「blue-bridge.mp4」的0.5秒至4秒。把音频「reading.wav」作为旁白，从原片0.5秒起取4.2秒，放到时间线0.8秒，音量40%。使用字幕素材「original-lines.srt」的原文和原时间码，整体向后0.5秒。画布320×180，保留原视频声音，不加音乐，不自动导出。");
            auto bad=first;bad.replace(QStringLiteral("「reading.wav」"),QStringLiteral("「unselected-lines.srt」"));
            const auto priorBad=jobIds(db);require(studio.send(bad),studio.error());const auto badId=freshJob(db,priorBad,pid);
            wait([&]{require(!ep.pending,"wrong role must not dispatch provider");return terminal(db.get("jobs",badId));},"wrong-role native terminal");
            require(db.get("documents",pid)==initial&&!db.hasRoundEdits(pid,badId)&&ep.models.size()==2&&
                db.get("jobs",badId).value("status")!= "completed","wrong-role schedule rejected without write");
            const auto prior=jobIds(db);require(studio.send(first),studio.error());jid=freshJob(db,prior,pid);
            wait([&]{require(!ep.pending,"fully exact local schedule must not dispatch planner");return terminal(db.get("jobs",jid));},"natural V2 exact native terminal");
            const auto j=db.get("jobs",jid);after=db.get("documents",pid);receipt=db.get(V2C::receiptSpace,jid);
            require(j.value("status")=="completed"&&j.value("outcomeVerified")==true&&!j.value("outcomeNotVerified").toBool()&&
                !receipt.isEmpty()&&db.hasSingleActiveAIRoundEdit(pid,jid)&&db.applied(V2C::appliedKey(jid))&&
                after.value("revision").toInteger()==initial.value("revision").toInteger()+1&&after.value("assets")==initial.value("assets")&&
                after.value("width")==320&&after.value("height")==180&&after.value("fps")==25&&Edit::filmEnd(after)==6000,
                "actual native direct owner schedule and single verified revision");
            const auto rows=after.value("clips").toArray();require(rows.size()==5,"only actual requested clips");
            const auto a=rows.at(0).toObject(),b=rows.at(1).toObject(),v=rows.at(2).toObject(),t1=rows.at(3).toObject(),t2=rows.at(4).toObject();
            require(a.value("assetId")==ids.value(red)&&a.value("inMs")==1000&&a.value("startMs")==0&&a.value("durationMs")==2500&&a.value("volume")==1&&
                b.value("assetId")==ids.value(blue)&&b.value("inMs")==500&&b.value("startMs")==2500&&b.value("durationMs")==3500&&b.value("volume")==1&&
                v.value("assetId")==ids.value(voice)&&v.value("track")=="voice"&&v.value("inMs")==500&&v.value("startMs")==800&&v.value("durationMs")==4200&&v.value("volume")==.4&&
                t1.value("text")=="WINDOW VIEW"&&t1.value("startMs")==800&&t1.value("durationMs")==900&&
                t2.value("text")=="BRIDGE WALK"&&t2.value("startMs")==3600&&t2.value("durationMs")==900,
                "all actual role rows and independent clocks exact");
            require(studio.exportTasks().isEmpty(),"no automatic export");
            idle(ep,2);const auto out=tmp.filePath("role-v2-draft.mp4");studio.exportTo(QUrl::fromLocalFile(out));
            wait([&]{return QFileInfo(out).size()>0&&!media.exporting();},"actual explicitly requested native export");
            mediaOracle(out,blue,voice);
            NativeAcceptanceCapture::files(cap,{{red,"red-original.mp4"},{blue,"blue-original.mp4"},{peer,"peer-original.mp4"},
                {voice,"external-original.wav"},{srt,"authored-original.srt"},{original,"video-audio-original.wav"},{out,"draft-export.mp4"}});
            NativeAcceptanceCapture::json(cap,"native-round.json",{{"before",initial},{"after",after},{"job",j},{"receipt",receipt},{"audioProducer",actual48}});
            require(db.get("documents",peerPid)==peerBefore,"other project unchanged");
            for(const auto&p:digests.keys())require(sha(p)==digests.value(p),"original source bytes unchanged");
            studio.undoRound();require(ScopeEvidence::semanticHash(db.get("documents",pid))==ScopeEvidence::semanticHash(initial),"one native complete undo");
            studio.redo();require(ScopeEvidence::semanticHash(db.get("documents",pid))==ScopeEvidence::semanticHash(after),"one native exact redo");
        }
        {
            MediaEngine media;Studio studio(root,&media);Store db(root);studio.openProject(pid);studio.resumeAfterOpen();idle(ep,2);
            require(ScopeEvidence::semanticHash(db.get("documents",pid))==ScopeEvidence::semanticHash(after)&&
                db.get(V2C::receiptSpace,jid)==receipt&&db.get("jobs",jid).value("status")=="completed"&&
                db.hasSingleActiveAIRoundEdit(pid,jid)&&db.get("documents",peerPid)==peerBefore,"cold exact draft/receipt/no replay");
            NativeAcceptanceCapture::json(cap,"cold.json",{{"document",db.get("documents",pid)},{"job",db.get("jobs",jid)}});
            for(const auto&p:digests.keys())require(sha(p)==digests.value(p),"cold original bytes unchanged");
        }
        std::cerr<<"ROLE_COMPOSITION_V2_HOST_ACTUAL recognition=1 native48_partial=1 local_owner=1 no_edit_provider=1 verified_round=1 PCM_RGB_caption=1 undo_redo_cold=1 wrong_role_zero_write=1\n";
        return 0;
    }catch(const std::exception&e){std::cerr<<"ROLE_COMPOSITION_V2_HOST_ACTUAL failure: "<<e.what()<<"\n";return 1;}
}
