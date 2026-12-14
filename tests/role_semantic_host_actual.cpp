// Actual Studio owner -> recognition -> candidate-only helper -> native
// edit journey. All media and loopback replies are synthetic; no online
// model competence claim. Separate fresh fixture per denial mode.
#define main existing_native_fixture_main
#include "source_understanding_host_actual.cpp"
#undef main
#include "rolecompositionsemanticowner.h"
#include "rolecompositioncommit.h"
#include "native_acceptance_capture.h"
#include "sourceunderstandingrecognitionview.h"
#include <QtEndian>
#include <cmath>
namespace R=RoleCompositionCommit;
namespace {
void write(const QString&p,const QByteArray&b){QFile f(p);require(f.open(QIODevice::WriteOnly|QIODevice::NewOnly)&&f.write(b)==b.size()&&f.flush(),"fixture media");}
QByteArray wav(int ms,int hz,int rate,int amp){
    const int n=ms*(rate/1000);QByteArray b;auto u32=[&](quint32 x){char v[4];qToLittleEndian(x,v);b.append(v,4);};
    auto u16=[&](quint16 x){char v[2];qToLittleEndian(x,v);b.append(v,2);};
    b.append("RIFF");u32(36+n*2);b.append("WAVEfmt ");u32(16);u16(1);u16(1);u32(rate);u32(rate*2);u16(2);u16(16);
    b.append("data");u32(n*2);const double pi=3.141592653589793;
    for(int i=0;i<n;i++)u16(quint16(qint16(amp*std::sin(2*pi*hz*i/rate))));
    return b;
}
QByteArray decode(const QString&p,const QStringList&args){
    QProcess q;q.start(AudioTiming::executable("ffmpeg"),QStringList{"-nostdin","-v","error","-i",p}+args);
    require(q.waitForFinished(45000)&&q.exitCode()==0,"actual independent decode");return q.readAllStandardOutput();
}
double frequency(const QByteArray&pcm,int hz,int a,int b){
    double x=0,y=0;for(int i=a*16;i<b*16;++i){
        require(i*2+2<=pcm.size(),"decoded PCM window");
        const auto v=qFromLittleEndian<qint16>(reinterpret_cast<const uchar*>(pcm.constData()+2*i));
        x+=v*std::cos(2*3.141592653589793*hz*i/16000);y+=v*std::sin(2*3.141592653589793*hz*i/16000);
    }return std::sqrt(2*(x*x+y*y))/((b-a)*16);
}
QString newJob(Store&db,const QString&pid,const QSet<QString>&prior){
    QString id;wait([&]{for(auto v:db.list("jobs")){auto j=v.toObject();const auto x=j.value("id").toString();
        if(j.value("projectId")==pid&&!prior.contains(x)){require(id.isEmpty()||id==x,"one actual owner job");id=x;}}
        return !id.isEmpty();},"native owner job");return id;
}
QJsonObject wire(Endpoint&ep){
    const auto root=QJsonDocument::fromJson(ep.lastRaw).object();
    const auto m=root.value("messages").toArray();
    require(m.size()==2&&m.last().toObject().value("content").isString()&&ep.imageCount==0,"candidate-only dispatch");
    return QJsonDocument::fromJson(m.last().toObject().value("content").toString().toUtf8()).object();
}
QJsonObject candidate(const QJsonObject&p){
    QJsonArray rows;const QStringList choices{"azure backdrop","crimson backdrop"};
    for(const auto&c:choices){
        bool found=false;
        for(auto v:p.value("videos").toArray()){
            auto vid=v.toObject();for(auto o:vid.value("observations").toArray()){
                auto obs=o.toObject();if(obs.value("semantic").toObject().value("scene")!=c)continue;
                const auto at=obs.value("sampleMs").toInteger(-1),start=qBound<qint64>(qint64(0),at-100,qint64(3500));
                rows.append(QJsonObject{{"slot",p.value("slots").toArray().at(rows.size()).toObject().value("slot")},
                    {"source",vid.value("source")},{"sourceInMs",start},{"durationMs",2500},{"timelineStartMs",rows.isEmpty()?0:2500},
                    {"observation",obs.value("observation")}});found=true;break;
            }if(found)break;
        }require(found,"actual observed choice");
    }
    return {{"version",1},{"dispatch",p.value("dispatch")},{"segments",rows}};
}
}
int main(int argc,char**argv){
    QGuiApplication app(argc,argv);app.setQuitOnLastWindowClosed(false);
    const QString mode=argc>1?QString::fromLocal8Bit(argv[1]):QStringLiteral("ok");
    for(auto f:{"ANTCUT_SOURCE_UNDERSTANDING_ENABLE","ANTCUT_SOURCE_UNDERSTANDING_LOCAL_KINDS_ENABLE",
                "ANTCUT_SOURCE_UNDERSTANDING_WAV48_ENABLE","ANTCUT_SOURCE_UNDERSTANDING_WAV48_MULTIROLE_ENABLE",
                "ANTCUT_SOURCE_AUDIO_CACHE_ENABLE","ANTCUT_ROLE_COMPOSITION_V2_ENABLE","ANTCUT_ROLE_COMPOSITION_UNIVERSE_ENABLE",
                "ANTCUT_ROLE_COMPOSITION_SEMANTIC_ENABLE"})qputenv(f,"1");
    try{
        QTemporaryDir tmp;require(tmp.isValid(),"isolated fixture");const auto root=tmp.filePath("native-library"),base=QFileInfo(tmp.path()).canonicalFilePath();
        const auto voice=base+"/voice-original-v6.wav",srt=base+"/caption-authored-v6.srt",sourceAudio=base+"/video-native-audio-v6.wav";
        write(voice,wav(5000,1000,16000,6000));write(sourceAudio,wav(6000,640,16000,6000));
        write(srt,"1\n00:00:00,400 --> 00:00:01,100\nPRIVATE-CAPTION-FIRST\n\n2\n00:00:03,000 --> 00:00:04,500\nPRIVATE-CAPTION-SECOND\n");
        const auto red=makeVideo(tmp,"scarlet-native-v6","red"),blue=makeVideo(tmp,"azure-native-v6","blue",sourceAudio),
            green=makeVideo(tmp,"fern-native-v6","lime"),yellow=makeVideo(tmp,"amber-native-v6","yellow");
        QStringList files{red,blue,green,yellow,voice,srt};
        if(mode=="compose_scope_denied"){
            const auto extra=base+"/unselected-native-v6.wav";
            write(extra,wav(5000,370,16000,6000));files.append(extra);
        }
        QHash<QString,QString> hashes;
        for(auto p:files)hashes[p]=sha(p);
        const auto cap=NativeAcceptanceCapture::folder("role-semantic-host-"+mode);
        Endpoint ep;ep.captureImages=true;QString pid,jid;QJsonObject initial,after,receipt;
        {
            MediaEngine media;Studio studio(root,&media);Store db(root);
            require(studio.saveConnection({{"id","fixture-role-api-v6"},{"name","fixture-role-api-v6"},{"kind","api"},{"model","image-model"},
                {"vision",true},{"visionModel","image-model"},{"visionAuto",false},{"endpoint",ep.url().section('?',0,0)}}),studio.error());
            studio.newProject("Isolated sample choice");pid=studio.projectId();studio.setActiveConnectionId("fixture-role-api-v6");
            QVariantList urls;for(auto p:files)urls.append(QUrl::fromLocalFile(p));
            studio.importBinUrls(urls);
            wait([&]{return db.get("documents",pid).value("assets").toArray().size()==files.size()&&!studio.busy();},"all imported assets");
            initial=db.get("documents",pid);QHash<QString,QString> ids,names;
            for(auto v:initial.value("assets").toArray()){
                const auto a=v.toObject();const auto path=a.value("path").toString();ids[path]=a.value("id").toString();names[path]=a.value("name").toString();
            }
            const auto prompt=QStringLiteral("请按素材内容编排草稿：使用当前全部已导入视频素材、由模型选择片段和顺序、共2段。完整使用旁白《%1》从零秒开始音量100%。保留字幕《%2》全部原文和原时码。总时长等于旁白。保持当前画布和帧率。保留原视频音频。不生成素材、不加音乐、不导出。").arg(names.value(voice),names.value(srt));
            const bool scopeDenied=mode=="compose_scope_denied";
            const bool compose=mode=="compose"||mode=="compose_cancel"||scopeDenied;
            if(compose){
                require(!RoleCompositionSemanticOwner::compile(prompt,initial).isEmpty(),"independently admitted owner roles");
                qputenv("ANTCUT_ROLE_RECOGNIZE_COMPOSE_ENABLE","1");
                qputenv("ANTCUT_SOURCE_UNDERSTANDING_RECOGNIZE_COMPOSE_ENABLE","1");
                const auto before=jobIds(db);
                require(studio.send(prompt),studio.error());jid=newJob(db,pid,before);
                if(scopeDenied){
                    require(db.get("jobs",jid).value("stage")=="awaiting_input"&&ep.models.isEmpty()&&
                        studio.sourceRecognitionConsent().value("state").toString()!="ready"&&db.get("documents",pid)==initial&&
                        !db.hasRoundEdits(pid,jid)&&db.get(R::receiptSpace,jid).isEmpty(),"no widening to unrelated imported audio");
                    for(auto f:files)require(sha(f)==hashes.value(f),"scope denial source unchanged");
                    return 0;
                }
                require(db.get("jobs",jid).value("stage")=="await_recognition"&&db.get("documents",pid)==initial&&ep.models.isEmpty()&&
                    !db.hasRoundEdits(pid,jid),"ordinary chat awaits independent recognition consent without POST/write");
            }
            const auto prior=jobIds(db);if(!compose)studio.prepareSourceRecognition("start");
            wait([&]{return studio.sourceRecognitionConsent().value("state").toString()=="ready";},"actual whole-bin recognition consent");
            const auto consentToken=studio.sourceRecognitionConsent().value("token").toString();
            if(mode=="compose_cancel"){
                studio.discardSourceRecognitionPreview();
                studio.confirmSourceRecognition(consentToken); // stale actual confirmation, not a grant
                wait([&]{return terminal(db.get("jobs",jid));},"cancelled original chat parent");
                require(db.get("jobs",jid).value("status")=="cancelled"&&ep.models.isEmpty()&&jobIds(db)==prior&&
                    db.get("documents",pid)==initial&&!db.hasRoundEdits(pid,jid)&&db.get(R::receiptSpace,jid).isEmpty(),
                    "cancelled recognition consent must not dispatch, edit or recreate the parent");
                for(auto f:files)require(sha(f)==hashes.value(f),"cancel source unchanged");
                return 0;
            }
            studio.confirmSourceRecognition(consentToken);
            const auto recognize=newJob(db,pid,prior);QSet<QString> recognized;
            wait([&]{
                if(ep.pending){
                    require(!ep.lastImages.isEmpty()&&ep.imageCount==ep.lastImages.size(),"actual pixels");
                    const auto px=ep.lastImages.first().pixelColor(ep.lastImages.first().width()/2,ep.lastImages.first().height()/2);
                    const auto source=px.blue()>px.red()+60?blue:px.red()>px.green()+60?red:px.green()>px.red()+60?green:yellow;
                    require(!recognized.contains(source),"distinct native clip");recognized.insert(source);
                    const auto scene=source==blue?"azure backdrop":source==red?"crimson backdrop":source==green?"fern backdrop":"amber backdrop";
                    QJsonArray observations;
                    for(auto f:ep.lastPlan.value("frames").toArray())observations.append(QJsonObject{{"frameId",f.toObject().value("frameId")},
                        {"scene",scene},{"events",QJsonArray{"stationary view"}},{"visibleText",QJsonArray{}}});
                    ep.answer(3,0,QString::fromUtf8(QJsonDocument(QJsonObject{{"frames",observations}}).toJson(QJsonDocument::Compact)));
                }
                return terminal(db.get("jobs",recognize));},"native recognition of all four videos");
            require(recognized.size()==4&&ep.models.size()==4&&db.get("jobs",recognize).value("status")=="completed"&&db.get("documents",pid)==initial,"recognition complete without edit");

            if(!compose){
                require(!RoleCompositionSemanticOwner::compile(prompt,initial).isEmpty(),"independently admitted owner roles");
                auto wrong=prompt;wrong.replace("不加音乐","增加音乐");const auto beforeBad=jobIds(db);
                require(studio.send(wrong),studio.error());const auto bad=newJob(db,pid,beforeBad);
                wait([&]{return terminal(db.get("jobs",bad));},"owner denial");
                require(db.get("documents",pid)==initial&&ep.models.size()==4&&!db.hasRoundEdits(pid,bad),"unsupported owner role no write/no dispatch");
                const auto before=jobIds(db);require(studio.send(prompt),studio.error());jid=newJob(db,pid,before);
            }else{
                namespace C=SourceUnderstandingCatalog;
                const auto queue=SourceRecognitionView::currentQueue(db,pid);
                const auto childSummary=db.get("jobs",recognize).value("sourceRecognitionSummary").toObject();
                require(queue.job.value("id")==recognize&&childSummary.value("complete").toInt()+childSummary.value("partial").toInt()==6,
                    "all six actual recognition rows completed or partial");
                for(auto local:QStringList{voice,srt}){
                    const auto item=C::item(queue.state,ids.value(local));
                    const auto rid=item.value("localReceiptId").toString();
                    const auto receipt=db.get(C::localReceiptSpace,rid);
                    require(C::fingerprint(rid)&&C::hash(receipt)==rid&&receipt.value("modality")==
                        (local==voice?QStringLiteral("audio_wav"):QStringLiteral("subtitle_srt"))&&
                        receipt.value("binding").toObject().value("asset")==ids.value(local),"real local role receipt before planning");
                }
                NativeAcceptanceCapture::json(cap,"recognition-complete.json",{{"manifest",queue.manifest},{"state",queue.state},{"job",queue.job}});
                require(db.get("jobs",jid).value("stage")=="role_skeleton_prepare"&&db.get("documents",pid)==initial,
                    "same ordinary chat parent resumes into bounded role planner without edit");
            }
            wait([&]{return ep.pending||terminal(db.get("jobs",jid));},"one candidate request");
            require(ep.pending&&ep.models.size()==5,"actual one-shot provider request");
            const auto projection=wire(ep);require(projection.value("videos").toArray().size()==4&&projection.value("unobservedTime")=="unknown","all four eligible actual observations");
            for(auto p:files)require(!ep.lastRaw.contains(p.toUtf8())&&!ep.lastRaw.contains(ids.value(p).toUtf8())&&
                !ep.lastRaw.contains(hashes.value(p).toUtf8())&&!ep.lastRaw.contains(names.value(p).toUtf8()),"no paths/native IDs/digests/name");
            require(!ep.lastRaw.contains("PRIVATE-CAPTION")&&!ep.lastRaw.contains(prompt.toUtf8()),"no authored literal or raw owner text");
            auto response=candidate(projection);bool mutated=false;
            auto drift=[&]{
                if(QFile::remove(green)){require(QFile::copy(yellow,green)&&sha(green)!=hashes.value(green),"actual unchosen source drift");mutated=true;}
                else require(sha(green)==hashes.value(green),"actual held replacement denied");
            };
            if(mode=="bad_candidate")response["commands"]=QJsonArray{QJsonObject{{"type","export"}}};
            if(mode=="pre_drift")drift();
            if(mode=="cancel")studio.cancelJob(jid);
            if(mode=="post_drift")QObject::connect(&studio,&Studio::projectChanged,&studio,[&]{
                if(!mutated&&db.get("jobs",jid).value("stage")=="role_composition_native_committed")drift();
            },Qt::DirectConnection);
            if(ep.pending)ep.answer(2,0,QString::fromUtf8(QJsonDocument(response).toJson(QJsonDocument::Compact)));
            wait([&]{return terminal(db.get("jobs",jid));},"candidate terminal");
            const auto j=db.get("jobs",jid);after=db.get("documents",pid);receipt=db.get(R::receiptSpace,jid);
            require(ep.models.size()==5,"one provider request only");
            if(mode=="bad_candidate"||mode=="cancel"||(mode=="pre_drift"&&mutated)){
                require(j.value("status")!="completed"&&after==initial&&receipt.isEmpty()&&!db.hasRoundEdits(pid,jid),"denial zero write");
                return 0;
            }
            if(mode=="post_drift"&&mutated){
                require(j.value("outcomeNotVerified")==true&&j.value("outcomePartial")==true&&j.value("status")!="completed"&&
                   !receipt.isEmpty()&&db.hasSingleActiveAIRoundEdit(pid,jid),"post-write drift honest partial once");
                return 0;
            }
            if(compose)NativeAcceptanceCapture::json(cap,"preassert-actual-round.json",{{"before",initial},{"after",after},{"job",j},{"receipt",receipt}});
            require(j.value("status")=="completed"&&j.value("outcomeVerified")==true&&!receipt.isEmpty()&&
                db.hasSingleActiveAIRoundEdit(pid,jid)&&db.applied(R::appliedKey(jid))&&after.value("assets")==initial.value("assets")&&
                after.value("revision").toInteger()==initial.value("revision").toInteger()+1&&Edit::filmEnd(after)==5000,"actual semantic selected native commit");
            const auto clips=after.value("clips").toArray();require(clips.size()==5&&clips[0].toObject().value("assetId")==ids.value(blue)&&
                clips[1].toObject().value("assetId")==ids.value(red)&&clips[2].toObject().value("assetId")==ids.value(voice)&&
                clips[3].toObject().value("text")=="PRIVATE-CAPTION-FIRST"&&clips[3].toObject().value("startMs")==400&&
                clips[4].toObject().value("text")=="PRIVATE-CAPTION-SECOND"&&clips[4].toObject().value("startMs")==3000,"actual native role order, literal and clocks");
            require(studio.exportTasks().isEmpty(),"no unsolicited export");
            const auto exportPath=tmp.filePath("actual-native.mp4");studio.exportTo(QUrl::fromLocalFile(exportPath));
            wait([&]{return QFileInfo(exportPath).size()>0&&!media.exporting();},"actual manual export");
            const auto rgb=decode(exportPath,{"-vf","fps=4,scale=160:90","-pix_fmt","rgb24","-f","rawvideo","-"});
            require(rgb.size()>=20*160*90*3,"actual export RGB duration");
            auto px=[&](int t,int c){return int(quint8(rgb[t*160*90*3+(20*160+80)*3+c]));};
            require(px(3,2)>px(3,0)+80&&px(15,0)>px(15,2)+80,"actual chosen clip order");
            const auto white=[&](int t){int count=0;for(int y=44;y<90;++y)for(int x=0;x<160;++x){
                const int i=t*160*90*3+(y*160+x)*3;
                if(quint8(rgb[i])>175&&quint8(rgb[i+1])>175&&quint8(rgb[i+2])>175)++count;
            }return count;};
            require(white(3)>15&&white(6)<5&&white(15)>15&&white(19)<5,"exported subtitle authored clock and gaps");
            const auto pcm=decode(exportPath,{"-map","0:a:0","-ac","1","-ar","16000","-f","s16le","-"});
            require(pcm.size()>=4.9*32000&&frequency(pcm,640,500,1200)>1000&&frequency(pcm,1000,500,1200)>1000&&
                frequency(pcm,1000,3500,4200)>1000&&frequency(pcm,640,3500,4200)<400,"actual source audio and full voice PCM");
            NativeAcceptanceCapture::json(cap,"actual-round.json",{{"before",initial},{"after",after},{"job",j},{"receipt",receipt},{"projection",projection},{"candidate",response}});
            NativeAcceptanceCapture::files(cap,{{exportPath,"native.mp4"},{voice,"voice.wav"},{srt,"authored.srt"}});
            studio.undoRound();require(ScopeEvidence::semanticHash(db.get("documents",pid))==ScopeEvidence::semanticHash(initial),"native one undo");
            studio.redo();require(ScopeEvidence::semanticHash(db.get("documents",pid))==ScopeEvidence::semanticHash(after),"native one redo");
        }
        {
            MediaEngine media;Studio studio(root,&media);Store db(root);studio.openProject(pid);studio.resumeAfterOpen();
            QElapsedTimer t;t.start();while(t.elapsed()<500){QCoreApplication::processEvents(QEventLoop::AllEvents,20);QThread::msleep(4);}
            require(ep.models.size()==5&&ScopeEvidence::semanticHash(db.get("documents",pid))==ScopeEvidence::semanticHash(after)&&
                db.get(R::receiptSpace,jid)==receipt,"cold no replay and unchanged receipt");
        }
        return 0;
    }catch(const std::exception&e){std::cerr<<"ROLE_SEMANTIC_HOST_ACTUAL "<<mode.toStdString()<<": "<<e.what()<<"\n";return 1;}
}
