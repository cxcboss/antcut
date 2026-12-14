// Actual fresh native owner -> all imported recognition -> variable-count
// candidate-only helper -> same native V2 receipt. Synthetic loopback only;
// no online model quality, no actual Windows or broad freeform qualification.
#define main role_flex_recognition_scaffold_main
#include "source_understanding_host_actual.cpp"
#undef main
#include "rolecompositionsemanticowner.h"
#include "rolecompositioncommit.h"
#include "native_acceptance_capture.h"
#include <QtEndian>
#include <cmath>
namespace O=RoleCompositionSemanticOwner;
namespace Cmt=RoleCompositionCommit;
namespace {
void saveBytes(const QString&path,const QByteArray&bytes){
    QFile f(path);require(f.open(QIODevice::WriteOnly|QIODevice::NewOnly)&&f.write(bytes)==bytes.size()&&f.flush(),"new synthetic fixture");
}
QByteArray tone(int ms,int hz,int amplitude){
    QByteArray b;const int n=ms*16;
    auto u32=[&](quint32 x){char v[4];qToLittleEndian(x,v);b.append(v,4);};
    auto u16=[&](quint16 x){char v[2];qToLittleEndian(x,v);b.append(v,2);};
    b.append("RIFF");u32(36+n*2);b.append("WAVEfmt ");u32(16);u16(1);u16(1);u32(16000);u32(32000);u16(2);u16(16);b.append("data");u32(n*2);
    for(int i=0;i<n;++i)u16(quint16(qint16(amplitude*std::sin(2*3.141592653589793*hz*i/16000.))));
    return b;
}
QString newJob(Store&db,const QString&pid,const QSet<QString>&prior){
    QString id;wait([&]{for(auto v:db.list("jobs")){const auto j=v.toObject();const auto x=j.value("id").toString();
        if(j.value("projectId")==pid&&!prior.contains(x)){require(id.isEmpty()||id==x,"one actual job");id=x;}}return !id.isEmpty();},"fresh owner job");return id;
}
QJsonObject publicProjection(Endpoint&ep){
    const auto msgs=QJsonDocument::fromJson(ep.lastRaw).object().value("messages").toArray();
    require(msgs.size()==2&&msgs.last().toObject().value("content").isString()&&ep.imageCount==0,"candidate-only no media egress");
    return QJsonDocument::fromJson(msgs.last().toObject().value("content").toString().toUtf8()).object();
}
QJsonObject choose(const QJsonObject&p,const QStringList&scenes,const QList<int>&durations){
    QJsonArray rows;int cursor=0;
    for(qsizetype i=0;i<scenes.size();++i){
        bool found=false;for(auto v:p.value("videos").toArray()){
            const auto row=v.toObject();for(auto o:row.value("observations").toArray()){
                auto obs=o.toObject();if(obs.value("semantic").toObject().value("scene")!=scenes[i])continue;
                const qint64 at=obs.value("sampleMs").toInteger(-1),n=durations[i];
                const auto start=qMax<qint64>(0,qMin<qint64>(at-100,6000-n));
                rows.append(QJsonObject{{"slot",p.value("slots").toArray().at(i).toObject().value("slot")},{"source",row.value("source")},
                    {"observation",obs.value("observation")},{"sourceInMs",start},{"durationMs",n},{"timelineStartMs",cursor}});
                cursor+=int(n);found=true;break;
            }if(found)break;
        }require(found,"model chooses only actual observed scene alias");
    }
    return {{"version",1},{"dispatch",p.value("dispatch")},{"segments",rows}};
}
QByteArray decode(const QString&path,const QStringList&args){
    QProcess p;p.start(AudioTiming::executable("ffmpeg"),QStringList{"-nostdin","-v","error","-i",path}+args);
    require(p.waitForFinished(45000)&&p.exitCode()==0,"independent real output decode");return p.readAllStandardOutput();
}
double frequency(const QByteArray&pcm,int hz,int a,int b){
    double x=0,y=0;for(int i=a*16;i<b*16;++i){require(i*2+2<=pcm.size(),"actual PCM window");
        auto v=qFromLittleEndian<qint16>(reinterpret_cast<const uchar*>(pcm.constData()+2*i));
        x+=v*std::cos(2*3.141592653589793*hz*i/16000);y+=v*std::sin(2*3.141592653589793*hz*i/16000);}
    return std::sqrt(2*(x*x+y*y))/((b-a)*16);
}
}
int main(int argc,char**argv){
    QGuiApplication app(argc,argv);app.setQuitOnLastWindowClosed(false);
    const QString mode=argc>1?QString::fromLocal8Bit(argv[1]):QStringLiteral("one");
    for(auto flag:{"ANTCUT_SOURCE_UNDERSTANDING_ENABLE","ANTCUT_SOURCE_UNDERSTANDING_LOCAL_KINDS_ENABLE",
        "ANTCUT_SOURCE_AUDIO_CACHE_ENABLE","ANTCUT_ROLE_COMPOSITION_V2_ENABLE","ANTCUT_ROLE_COMPOSITION_UNIVERSE_ENABLE",
        "ANTCUT_ROLE_COMPOSITION_SEMANTIC_ENABLE"})qputenv(flag,"1");
    try{
        QTemporaryDir tmp;require(tmp.isValid(),"fresh isolated actual");
        const auto base=QFileInfo(tmp.path()).canonicalFilePath(),root=base+"/library";
        const auto voice=base+"/spoken-length-bounded.wav",srt=base+"/timed-text-original.srt",original=base+"/attached-audio.wav";
        saveBytes(voice,tone(5000,1000,6000));saveBytes(original,tone(6000,640,6000));
        saveBytes(srt,"1\n00:00:00,200 --> 00:00:01,000\nBIRD HOUSE\n\n2\n00:00:03,000 --> 00:00:04,200\nLATE LIGHT\n");
        const auto a=makeVideo(tmp,"native-a-v7","red"),b=makeVideo(tmp,"native-b-v7","blue",original),
            c=makeVideo(tmp,"native-c-v7","lime"),d=makeVideo(tmp,"native-d-v7","yellow");
        const QStringList files{a,b,c,d,voice,srt};QHash<QString,QString> hashes;
        for(const auto&p:files)hashes[p]=sha(p);
        const QStringList pictures{a,b,c,d},scenes{"crimson view","azure view","green view","amber view"};
        const auto cap=NativeAcceptanceCapture::folder("role-semantic-flex-"+mode);
        Endpoint ep;ep.captureImages=true;QString pid,jid;QJsonObject before,after,receipt;
        {
            MediaEngine media;Studio studio(root,&media);Store db(root);
            require(studio.saveConnection({{"id","flex-v7-test"},{"name","flex-v7-test"},{"kind","api"},{"model","image-model"},
                {"vision",true},{"visionModel","image-model"},{"visionAuto",false},{"endpoint",ep.url().section('?',0,0)}}),studio.error());
            studio.newProject("Fresh variable-count role draft");pid=studio.projectId();studio.setActiveConnectionId("flex-v7-test");
            QVariantList urls;for(auto p:files)urls.append(QUrl::fromLocalFile(p));studio.importBinUrls(urls);
            wait([&]{return db.get("documents",pid).value("assets").toArray().size()==6&&!studio.busy();},"actual imports");
            before=db.get("documents",pid);QHash<QString,QString> ids,names;
            for(auto v:before.value("assets").toArray()){
                const auto row=v.toObject();const auto path=row.value("path").toString();
                ids[path]=row.value("id").toString();names[path]=row.value("name").toString();
            }
            auto prior=jobIds(db);studio.prepareSourceRecognition("start");
            wait([&]{return studio.sourceRecognitionConsent().value("state").toString()=="ready";},"whole bin consent");
            studio.confirmSourceRecognition(studio.sourceRecognitionConsent().value("token").toString());
            const auto rid=newJob(db,pid,prior);QSet<QString> seen;
            wait([&]{
                if(ep.pending){
                    require(!ep.lastImages.isEmpty(),"real JPEG bytes");
                    const auto px=ep.lastImages.first().pixelColor(ep.lastImages.first().width()/2,ep.lastImages.first().height()/2);
                    const auto p=px.blue()>px.red()+60?b:px.red()>px.green()+60?a:px.green()>px.red()+60?c:d;
                    require(!seen.contains(p),"each native candidate recognized");seen.insert(p);
                    QJsonArray observations;for(auto f:ep.lastPlan.value("frames").toArray())
                        observations.append(QJsonObject{{"frameId",f.toObject().value("frameId")},{"scene",scenes[pictures.indexOf(p)]},
                            {"events",QJsonArray{"stationary view"}},{"visibleText",QJsonArray{}}});
                    ep.answer(3,0,QString::fromUtf8(QJsonDocument(QJsonObject{{"frames",observations}}).toJson(QJsonDocument::Compact)));
                }return terminal(db.get("jobs",rid));},"real recognition four clips");
            require(seen.size()==4&&ep.models.size()==4&&db.get("jobs",rid).value("status")=="completed"&&db.get("documents",pid)==before,"four actual source receipts");
            // Two intentionally different natural formulations, no slot count
            // or order prescribed by owner. Each names its full voice/SRT roles.
            const auto first=QStringLiteral("用当前项目已导入的所有视频剪成一个可编辑草稿。片段数量、取舍、顺序和时长由你决定。画面重点是场景变化。旁白用《%1》全长。字幕用《%2》原文和原时码。以旁白时长为准。保留原声。只保存草稿。").arg(names.value(voice),names.value(srt));
            const auto second=QStringLiteral("字幕用《%2》。字幕原文和原时间轴不动。旁白完整保留。旁白用《%1》。使用本项目导入的全部视频素材。制作一份可编辑草稿。由你挑选画面片段和顺序。画面重点是可见动作。总时长为5秒。").arg(names.value(voice),names.value(srt));
            const auto prompt=mode=="one"?second:first;
            require(!O::compile(prompt,before).isEmpty(),O::clarify(prompt,before));
            auto bad=first;bad.replace("原文和原时码","");prior=jobIds(db);require(studio.send(bad),studio.error());
            const auto badId=newJob(db,pid,prior);wait([&]{return terminal(db.get("jobs",badId));},"actual missing role protection");
            require(ep.models.size()==4&&!db.hasRoundEdits(pid,badId)&&db.get("documents",pid)==before,"no inferred caption preservation");
            prior=jobIds(db);require(studio.send(prompt),studio.error());jid=newJob(db,pid,prior);
            wait([&]{return ep.pending||terminal(db.get("jobs",jid));},"actual candidate dispatch");require(ep.pending&&ep.models.size()==5,"one candidate POST");
            const auto projection=publicProjection(ep),policy=projection.value("slotPolicy").toObject();
            require(policy.value("min")==1&&policy.value("max")==8&&policy.value("minDurationMs")==250&&
                projection.value("slots").toArray().size()==8&&projection.value("videos").toArray().size()==4&&projection.value("totalMs")==5000,
                "bounded prefix, true fixed clock, all authorized candidates");
            require(projection.value("goal")== (mode=="one"?"prioritize visible movement":"prioritize contrasting scenes"),"owner visual goal only");
            for(const auto&p:files)require(!ep.lastRaw.contains(p.toUtf8())&&!ep.lastRaw.contains(ids.value(p).toUtf8())&&!ep.lastRaw.contains(hashes.value(p).toUtf8())&&!ep.lastRaw.contains(names.value(p).toUtf8()),"no native identifiers");
            require(!ep.lastRaw.contains("BIRD HOUSE")&&!ep.lastRaw.contains("LATE LIGHT")&&!ep.lastRaw.contains(prompt.toUtf8()),"no authored cue or complete owner message");
            const QStringList selected=mode=="one"?QStringList{b}:QStringList{c,b,a};
            auto proposal=mode=="one"?choose(projection,{scenes[1]},{5000}):choose(projection,{scenes[2],scenes[1],scenes[0]},{1500,2000,1500});
            if(mode=="over_max"){
                auto segs=proposal.value("segments").toArray();while(segs.size()<9)segs.append(segs.last());proposal["segments"]=segs;
            }
            ep.answer(3,0,QString::fromUtf8(QJsonDocument(proposal).toJson(QJsonDocument::Compact)));
            wait([&]{return terminal(db.get("jobs",jid));},"actual native terminal");
            const auto job=db.get("jobs",jid);after=db.get("documents",pid);receipt=db.get(Cmt::receiptSpace,jid);
            require(ep.models.size()==5,"no helper retry");
            if(mode=="over_max"){
                require(job.value("status")!="completed"&&after==before&&receipt.isEmpty()&&!db.hasRoundEdits(pid,jid),"over-count no native write");
                NativeAcceptanceCapture::json(cap,"denied.json",{{"before",before},{"after",after},{"job",job},{"receipt",receipt},{"projection",projection},{"candidate",proposal}});
                return 0;
            }
            require(job.value("status")=="completed"&&job.value("outcomeVerified")==true&&!receipt.isEmpty()&&
                db.hasSingleActiveAIRoundEdit(pid,jid)&&db.applied(Cmt::appliedKey(jid))&&Edit::filmEnd(after)==5000&&after.value("assets")==before.value("assets"),
                "real selected native V2 receipt");
            const auto clips=after.value("clips").toArray();const int n=int(selected.size());
            require(clips.size()==n+3,"candidate chooses actual variable picture count");
            for(int i=0;i<n;++i)require(clips[i].toObject().value("assetId")==ids.value(selected[i]),"actual semantic selection order");
            require(clips[n].toObject().value("assetId")==ids.value(voice)&&clips[n].toObject().value("durationMs")==5000&&
                clips[n+1].toObject().value("text")=="BIRD HOUSE"&&clips[n+1].toObject().value("startMs")==200&&
                clips[n+2].toObject().value("text")=="LATE LIGHT"&&clips[n+2].toObject().value("startMs")==3000,"full local roles unchanged");
            require(studio.exportTasks().isEmpty(),"no automatic export");
            const auto out=base+"/flex-native.mp4";studio.exportTo(QUrl::fromLocalFile(out));
            wait([&]{return QFileInfo(out).size()>0&&!media.exporting();},"actual explicit native export");
            const auto rgb=decode(out,{"-vf","fps=4,scale=160:90","-pix_fmt","rgb24","-f","rawvideo","-"});
            require(rgb.size()>=20*160*90*3,"actual output clock");
            auto px=[&](int t,int color){return int(quint8(rgb[t*160*90*3+(20*160+80)*3+color]));};
            if(mode=="one")require(px(2,2)>px(2,0)+80&&px(17,2)>px(17,0)+80,"one actual blue full interval");
            else require(px(2,1)>px(2,0)+80&&px(9,2)>px(9,0)+80&&px(17,0)>px(17,2)+80,"three actual green blue red intervals");
            const auto pcm=decode(out,{"-map","0:a:0","-ac","1","-ar","16000","-f","s16le","-"});
            require(frequency(pcm,1000,500,1200)>1000&&frequency(pcm,1000,3800,4400)>1000,"full actual voice");
            if(mode=="one")require(frequency(pcm,640,500,1200)>1000&&frequency(pcm,640,3800,4400)>1000,"preserved source audio");
            else require(frequency(pcm,640,2000,2800)>1000&&frequency(pcm,640,3800,4400)<400,"selected source audio only");
            NativeAcceptanceCapture::json(cap,"round.json",{{"before",before},{"after",after},{"job",job},{"receipt",receipt},{"projection",projection},{"candidate",proposal}});
            NativeAcceptanceCapture::files(cap,{{a,"red.mp4"},{b,"blue.mp4"},{c,"green.mp4"},{d,"amber.mp4"},{voice,"voice.wav"},{srt,"authored.srt"},{out,"flex.mp4"}});
            studio.undoRound();require(ScopeEvidence::semanticHash(db.get("documents",pid))==ScopeEvidence::semanticHash(before),"one exact undo");
            studio.redo();require(ScopeEvidence::semanticHash(db.get("documents",pid))==ScopeEvidence::semanticHash(after),"one exact redo");
        }
        {
            MediaEngine media;Studio studio(root,&media);Store db(root);studio.openProject(pid);studio.resumeAfterOpen();
            QElapsedTimer t;t.start();while(t.elapsed()<500){QCoreApplication::processEvents(QEventLoop::AllEvents,20);QThread::msleep(4);}
            require(ep.models.size()==5&&ScopeEvidence::semanticHash(db.get("documents",pid))==ScopeEvidence::semanticHash(after)&&
                db.get(Cmt::receiptSpace,jid)==receipt,"cold no replay");
        }
        return 0;
    }catch(const std::exception&e){std::cerr<<"ROLE_SEMANTIC_FLEX_ACTUAL "<<mode.toStdString()<<": "<<e.what()<<"\n";return 1;}
}
