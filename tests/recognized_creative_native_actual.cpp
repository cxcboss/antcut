// Prepared, NOT registered until helper actual pass + isolated opt-in approval.
// Uses actual native imports, independently captured synthetic image samples,
// completed recognition receipts, real helper transport, native save/review.
// No blind prompts, user materials or external provider.
#define main old_source_understanding_fixture_main
#include "source_understanding_host_actual.cpp"
#undef main
#include "recognizedcreativehost.h"
#include "recognizedcreativeowner.h"
#include <cmath>
#include <QDateTime>

namespace S=SourceUnderstandingPlanProof;
namespace H=RecognizedCreativeHost;
namespace C=SourceUnderstandingCatalog;
namespace {
// Record synthetic raw evidence BEFORE each qualified assertion group.
void audit(const QString&stage,const QJsonObject&raw){
    auto row=raw;row["stage"]=stage;
    const auto bytes=QJsonDocument(row).toJson(QJsonDocument::Compact)+"\n";
    std::cerr<<bytes.constData();
    const auto path=qEnvironmentVariable("ANTCUT_RECOGNIZED_CREATIVE_NATIVE_EVIDENCE");
    if(!path.isEmpty()){
        QFile f(path);require(f.open(QIODevice::WriteOnly|QIODevice::Append)&&f.write(bytes)==bytes.size(),"raw evidence append");
    }
}
QString waitJob(Store&db,const QSet<QString>&old,const QString&pid,const QString&key){
    QString id;wait([&]{for(auto v:db.list("jobs")){
        const auto j=v.toObject();const auto n=j.value("id").toString();
        if(!old.contains(n)&&j.value("projectId")==pid&&(key.isEmpty()||j.contains(key))){id=n;return true;}
    }return false;},"semantic job",30000);return id;
}
QString sendSemantic(Studio&s,Store&db,const QString&pid,const QString&text,bool marked=true){
    const auto old=jobIds(db);require(s.send(text),s.error());
    return waitJob(db,old,pid,marked?"recognizedCreativeOwner":QString{});
}
QString shapeVideo(const QTemporaryDir&tmp,const QString&name,const QString&color,int x){
    const auto out=tmp.filePath(name+".mp4");
#ifdef Q_OS_WIN
    const QString encoder="libopenh264";
#else
    const QString encoder="libx264";
#endif
    require(QProcess::execute(AudioTiming::executable("ffmpeg"),{"-nostdin","-v","error","-f","lavfi","-i",
        "color=black:s=160x90:r=25:d=6","-vf",QString("drawbox=x=%1:y=22:w=48:h=46:color=%2:t=fill").arg(x).arg(color),
        "-an","-threads","1","-c:v",encoder,"-pix_fmt","yuv420p",out})==0,"actual geometric source");
    return QFileInfo(out).canonicalFilePath();
}
QString actualScene(const QImage&im){
    require(!im.isNull(),"actual decoded observation");
    const auto left=im.pixelColor(im.width()/5,im.height()/2),right=im.pixelColor(im.width()*4/5,im.height()/2),
        middle=im.pixelColor(im.width()/2,im.height()/2);
    if(left.red()>140&&left.red()>left.blue()+70&&right.red()<60)return "左侧 暖色 矩形";
    if(right.blue()>140&&right.blue()>right.red()+70&&left.blue()<60)return "右侧 冷色 矩形";
    if(middle.green()>85&&middle.green()>middle.red()+40)return "中央 绿色 矩形";
    require(false,"unrecognized actual source image");return {};
}
void answerVisual(Endpoint&ep,const QStringList&privateMarkers){
    audit("vision-before-shape",{{"wire",QString::fromUtf8(ep.lastRaw)},{"images",ep.imageCount},{"count",ep.models.size()}});
    require(ep.pending&&ep.models.last()=="image-model"&&ep.imageCount>0&&ep.lastImages.size()==ep.imageCount,"real observation request");
    for(const auto&m:privateMarkers)require(!ep.lastRaw.contains(m.toUtf8()),"recognition leaked private identity");
    const auto rows=ep.lastPlan.value("frames").toArray();
    require(rows.size()==ep.lastImages.size(),"image/clock pair");QJsonArray results;
    for(qsizetype i=0;i<rows.size();++i){
        const auto row=rows.at(i).toObject();
        audit("vision-frame",{{"frame",row},{"actualScene",actualScene(ep.lastImages.at(i))}});
        results.append(QJsonObject{{"frameId",row.value("frameId")},{"scene",actualScene(ep.lastImages.at(i))},
            {"events",QJsonArray{}},{"visibleText",QJsonArray{}}});
    }
    ep.answer(2,0,QString::fromUtf8(QJsonDocument(QJsonObject{{"frames",results}}).toJson(QJsonDocument::Compact)));
}
QJsonObject actualPayload(Endpoint&ep,const QStringList&markers,bool review){
    const auto raw=QJsonDocument::fromJson(ep.lastRaw).object();
    const auto msg=raw.value("messages").toArray();
    QJsonArray messageShapes;
    for(const auto&v:msg){
        const auto m=v.toObject();const auto content=m.value("content");
        messageShapes.append(QJsonObject{{"role",m.value("role")},{"scalarString",content.isString()},
            {"nonempty",!content.toString().trimmed().isEmpty()}});
    }
    audit(review?"review-wire":"plan-wire",{{"wire",QString::fromUtf8(ep.lastRaw)},{"posts",ep.models.size()},
        {"messageShapes",messageShapes},{"legacyArrayTextCount",ep.textCount},{"legacyArrayImageCount",ep.imageCount}});
    require(ep.pending&&!ep.models.isEmpty()&&ep.models.last()=="edit-model"&&ep.imageCount==0,"actual opaque independent request");
    for(auto m:markers)require(!ep.lastRaw.contains(m.toUtf8()),"private marker reached editor");
    require(msg.size()==2&&raw.value("stream")==false,"one bounded nonstream request");
    const auto system=msg.first().toObject(),user=msg.last().toObject();
    require(system.size()==2&&system.value("role")=="system"&&system.value("content").isString()&&
        !system.value("content").toString().trimmed().isEmpty()&&user.size()==2&&user.value("role")=="user"&&
        user.value("content").isString()&&!user.value("content").toString().trimmed().isEmpty(),"actual opaque independent scalar messages");
    const auto p=QJsonDocument::fromJson(user.value("content").toString().toUtf8()).object();
    require(p.size()==5&&p.value("version")==1&&p.contains(review?"review":"dispatch")&&!p.contains("prompt")&&
        !p.contains("sourceUnderstandingEnvelope"),"only semantic wire");
    return p;
}
QJsonObject responsePlan(const QJsonObject&p,bool alternate){
    const auto brief=p.value("brief").toObject(),proj=p.value("projection").toObject();
    const auto slotRows=brief.value("slots").toArray(),edges=brief.value("before").toArray();
    require(slotRows.size()==2&&edges.size()==1&&proj.value("sources").toArray().size()==3,"actual full semantic universe/order");
    QHash<QString,QJsonObject> bySlot;QJsonArray ordered;
    for(auto v:slotRows){
        const auto slot=v.toObject();const auto predicate=slot.value("predicate").toString();
        QJsonObject choice;
        for(auto x:proj.value("sources").toArray()){
            const auto src=x.toObject();const auto obs=src.value("observations").toObject();
            for(auto fv:obs.value("frames").toArray()){
                const auto f=fv.toObject();const auto at=f.value("sampleMs").toInteger(-1);
                if(!f.value("scene").toString().contains(predicate)||at<0||at>=6000)continue;
                const auto in=alternate?qBound<qint64>(qint64(0),at-qint64(500),qint64(4000)):qBound<qint64>(qint64(0),at-qint64(1000),qint64(4000));
                if(at<in||at>=in+2000)continue;
                choice={{"sourceAlias",src.value("source")},{"slot",slot.value("slot")},{"inMs",in},{"durationMs",2000},
                    {"evidenceUses",QJsonArray{QJsonObject{{"kind","frame"},{"ordinal",f.value("id")}}}}};
                if(!alternate)break;
            }
            if(!choice.isEmpty())break;
        }
        require(!choice.isEmpty(),"actual observations match requested slot");bySlot.insert(slot.value("slot").toString(),choice);
    }
    const auto edge=edges.first().toObject();ordered.append(bySlot.value(edge.value("before").toString()));
    ordered.append(bySlot.value(edge.value("after").toString()));
    return {{"version",1},{"dispatch",p.value("dispatch")},{"segments",ordered}};
}
QJsonObject responseReview(const QJsonObject&p,const QString&state){
    require(p.value("coverage")=="sampled_observations_not_rendered"&&p.value("clips").toArray().size()==2,"actual selected only review");
    QJsonArray rows;
    for(auto v:p.value("clips").toArray()){
        const auto c=v.toObject();const auto observations=c.value("observations").toArray();
        require(!observations.isEmpty(),"actual selected evidence absent");
        rows.append(QJsonObject{{"clip",c.value("clip")},{"verdict",state},
            {"evidenceUses",QJsonArray{observations.first().toObject().value("reference")}}});
    }
    return {{"version",1},{"review",p.value("review")},{"goal",state},{"clips",rows}};
}
void verifyDecoded(const QString&file,bool alternate){
    QProcess probe;probe.start(AudioTiming::executable("ffprobe"),{"-v","error","-show_streams","-show_frames",
        "-show_entries","stream=index,codec_type,width,height,time_base,r_frame_rate,duration:frame=media_type,best_effort_timestamp_time,pkt_duration_time",
        "-of","json",file});
    require(probe.waitForFinished(30000)&&probe.exitCode()==0,"actual rendered PTS probe");
    const auto raw=QJsonDocument::fromJson(probe.readAllStandardOutput()).object();
    audit("render-actual-streams-pts",raw);
    int audioStreams=0;double prior=-1;int count=0;
    for(auto v:raw.value("streams").toArray())if(v.toObject().value("codec_type")=="audio")++audioStreams;
    for(auto v:raw.value("frames").toArray()){
        const auto f=v.toObject();if(f.value("media_type")!="video")continue;
        bool ok=false;const auto pts=f.value("best_effort_timestamp_time").toString().toDouble(&ok);
        require(ok&&std::isfinite(pts)&&pts>prior,"strict native video PTS");prior=pts;++count;
    }
    require(count>=95&&count<=105&&prior>=3.8&&prior<4.1,"actual native PTS coverage");
    // Synthetic source clips have no audio. If the native renderer emits
    // an audio stream, independently decode and verify silence; otherwise
    // record absent rather than claiming PCM or fabricated original sound.
    if(audioStreams){
        require(audioStreams==1,"unexpected audio streams");
        QProcess audio;audio.start(AudioTiming::executable("ffmpeg"),{"-nostdin","-v","error","-i",file,
            "-map","0:a:0","-ac","1","-ar","16000","-f","s16le","-"});
        require(audio.waitForFinished(30000)&&audio.exitCode()==0,"actual rendered silence decode");
        const auto pcm=audio.readAllStandardOutput();qint64 sum=0;int peak=0;
        for(qsizetype i=0;i+1<pcm.size();i+=2){
            const auto bits=quint16(quint8(pcm[i]))|(quint16(quint8(pcm[i+1]))<<8);
            const int n=qAbs(int(qint16(bits)));peak=qMax(peak,n);sum+=qint64(n)*n;
        }
        audit("render-silence-pcm",{{"sampleCount",pcm.size()/2},{"peak",peak},{"sumSquares",sum},
            {"sha256",QString::fromLatin1(QCryptographicHash::hash(pcm,QCryptographicHash::Sha256).toHex())}});
        require(pcm.size()>=2*int(3.8*16000)&&pcm.size()<=2*int(4.2*16000)&&peak<=16,"silent synthetic route emitted unexpected sound");
    }else audit("render-audio-absent",{{"audioStreams",0}});
    QProcess proc;proc.start(AudioTiming::executable("ffmpeg"),{"-nostdin","-v","error","-i",file,
        "-vf","fps=4,scale=160:90","-pix_fmt","rgb24","-f","rawvideo","-"});
    require(proc.waitForFinished(30000)&&proc.exitStatus()==QProcess::NormalExit&&proc.exitCode()==0,"actual decoded render");
    const auto rgb=proc.readAllStandardOutput();constexpr int frameBytes=160*90*3;
    audit("decoded-rgb",{{"bytes",rgb.size()},{"frames",rgb.size()/frameBytes},{"sha256",QString::fromLatin1(QCryptographicHash::hash(rgb,QCryptographicHash::Sha256).toHex())}});
    require(rgb.size()==16*frameBytes,"actual four-second render clock");
    for(int i=0;i<16;++i){
        const QImage image(reinterpret_cast<const uchar*>(rgb.constData()+i*frameBytes),160,90,QImage::Format_RGB888);
        const auto scene=actualScene(image);audit("decoded-frame",{{"index",i},{"scene",scene}});const bool expectedLeft=alternate?(i<8):(i>=8);
        require(scene.contains(expectedLeft?"左侧":"右侧"),"independent rendered shape order");
    }
}
void answer(Endpoint&ep,const QJsonObject&x){audit("model-response",{{"candidate",x},{"posts",ep.models.size()}});ep.answer(3,0,QString::fromUtf8(QJsonDocument(x).toJson(QJsonDocument::Compact)));}
void quiet(Endpoint&ep,int count){QElapsedTimer t;t.start();while(t.elapsed()<300){QCoreApplication::processEvents(QEventLoop::AllEvents,20);QThread::msleep(4);}
    require(ep.models.size()==count,"unexpected fallback or replay");}
}
#ifdef ANTCUT_SELECTED_ACQUISITION_NATIVE_TEST
#include "selected_review_native_acquisition_test.h"
#endif
int main(int argc,char**argv){
    QGuiApplication app(argc,argv);app.setQuitOnLastWindowClosed(false);
    try{
        // The native qualification switch is supplied only by the
        // separately authorized process/CTest environment, not set here.
        require(qEnvironmentVariableIntValue("ANTCUT_RECOGNIZED_CREATIVE_NATIVE_QUALIFICATION_ENABLE")==1,
            "explicit isolated native qualification required");
#ifdef ANTCUT_SELECTED_ACQUISITION_NATIVE_TEST
        const bool selectedAcquisition=app.arguments().value(1)=="selected-acquire";
        require(selectedAcquisition,"isolated selected acquisition fixture mode only");
        const QString mode="order";
#else
        const auto mode=app.arguments().value(1,"order");
#endif
        require(QStringList{"order","alternate","bad-order","unsupported","missing-recognition","contradicted","uncertain","pre-drift","post-drift","selected-pre-drift","selected-post-drift","route-pre","route-post","cancel","peer"}.contains(mode),"mode");
        for(auto key:{"ANTCUT_EMPTY_CREATIVE_V2_ENABLE","ANTCUT_SOURCE_UNDERSTANDING_ENABLE","ANTCUT_SOURCE_AUDIO_CACHE_ENABLE",
                      "ANTCUT_SOURCE_UNDERSTANDING_PLAN_ENABLE","ANTCUT_RECOGNIZED_WHOLE_VISUAL_ROUTE_ENABLE","ANTCUT_RECOGNIZED_CREATIVE_TRANSPORT_ENABLE"})
            qputenv(key,"1");
        require(RecognizedCreativeOwner::enabled(),"all native qualification dependencies enabled");
        QTemporaryDir tmp;require(tmp.isValid(),"isolated fixture");
        const auto left=shapeVideo(tmp,"private-left","red",8),right=shapeVideo(tmp,"private-right","blue",104),other=shapeVideo(tmp,"private-mid","green",56);
        const auto sourceHashes=QStringList{sha(left),sha(right),sha(other)};
        const auto root=tmp.filePath("library");Endpoint ep;ep.captureImages=true;
        QString pid;QJsonObject before,saved;QString completed;int coldPosts=0;
        {
            MediaEngine media;Studio studio(root,&media);Store db(root);
            for(const auto&entry:{qMakePair(QString("vision-loopback"),QString("image-model")),qMakePair(QString("planner-loopback"),QString("edit-model"))})
                require(studio.saveConnection({{"id",entry.first},{"name",entry.first},{"kind","api"},{"model",entry.second},
                    {"vision",entry.first=="vision-loopback"},{"visionModel",entry.second},{"visionAuto",false},{"endpoint",ep.url().section('?',0,0)}}),studio.error());
            studio.newProject("Semantic independent peer");const auto peer=studio.projectId();const auto peerBefore=db.get("documents",peer);
            const auto peerHeadBefore=mode=="peer"?db.get("projects",peer):QJsonObject{};
            const auto peerHistoryBefore=mode=="peer"?db.history(peer,100,true):QJsonArray{};
            studio.newProject("Semantic geometric draft");pid=studio.projectId();studio.importBinUrls({QUrl::fromLocalFile(left),QUrl::fromLocalFile(right),QUrl::fromLocalFile(other)});
            wait([&]{return db.get("documents",pid).value("assets").toArray().size()==3&&!studio.busy();},"real bin import");
            before=db.get("documents",pid);audit("initial-native",{{"document",before},{"peer",peerBefore},{"sourceDigests",QJsonArray{sha(left),sha(right),sha(other)}}});QStringList markers{left,right,other,pid,peer,sha(left),sha(right),sha(other)};
            for(auto v:before.value("assets").toArray())markers.append(v.toObject().value("id").toString());
            const QString text=mode=="alternate"?
                "把这些素材剪成一条短片，分别选择暖色、冷色各2秒的镜头，暖色在冷色之前，成片时长4秒，不添加字幕，不导出":
                "把这些素材剪成一条短片，分别选择左侧、右侧各2秒的镜头，右侧在左侧之前，成片时长4秒，不添加字幕，不导出";
            studio.setActiveConnectionId("planner-loopback");
            if(mode=="unsupported"||mode=="missing-recognition"){
                const auto job=sendSemantic(studio,db,pid,mode=="unsupported"?text+"，删除原片":text,mode!="unsupported");
                wait([&]{return terminal(db.get("jobs",job));},"unsupported terminal");
                audit("unsupported-terminal",{{"job",db.get("jobs",job)},{"document",db.get("documents",pid)},{"posts",ep.models.size()}});
                require(!db.hasRoundEdits(pid,job)&&ep.models.isEmpty(),"unsupported semantic scope egress/write");
                return 0;
            }
            studio.setActiveConnectionId("vision-loopback");const auto prior=jobIds(db);studio.reidentifyAllSource(true);
            const auto recognition=waitJob(db,prior,pid,"sourceUnderstandingQueue");
            wait([&]{if(ep.pending)answerVisual(ep,markers);return terminal(db.get("jobs",recognition));},"actual recognition");
            audit("recognition-terminal",{{"job",db.get("jobs",recognition)},{"posts",ep.models.size()}});
            require(db.get("jobs",recognition).value("status")=="completed"&&ep.models.size()==3,"all real source observations");
            const auto queue=db.get("jobs",recognition).value("sourceUnderstandingQueue").toString();
            for(auto v:before.value("assets").toArray()){
                const auto id=v.toObject().value("id").toString();const auto item=C::item(C::state(db,queue),id);
                require(item.value("state")=="complete","same episode complete");
                const auto rid=item.value("chunks").toArray().first().toObject().value("receiptId").toString();
                const auto receipt=C::verifiedReceipt(db,rid,db.get(C::catalogSpace,item.value("catalogKey").toString()));
                audit("recognition-receipt",{{"asset",id},{"receipt",receipt},{"item",item}});
                require(!receipt.isEmpty(),"actual immutable receipt");markers.append(rid);
            }
            studio.setActiveConnectionId("planner-loopback");completed=sendSemantic(studio,db,pid,text);
            wait([&]{return ep.pending||terminal(db.get("jobs",completed));},"actual semantic planner");
            const auto p=actualPayload(ep,markers,false);auto proposal=responsePlan(p,mode=="alternate");
            if(mode=="bad-order"){auto rows=proposal.value("segments").toArray();proposal["segments"]=QJsonArray{rows.at(1),rows.at(0)};}
            if(mode=="pre-drift"||mode=="selected-pre-drift"){
                QFile f(mode=="pre-drift"?other:left);require(f.open(QIODevice::Append)&&f.write("changed")==7,"actual source mutation");f.close();
            }
            if(mode=="route-pre")studio.setActiveConnectionId("vision-loopback");
            QJsonObject peerOpenCheckpoint;
            const auto peerCheckpoint=[&]{
                return QJsonObject{{"document",db.get("documents",peer)},{"head",db.get("projects",peer)},
                    {"history",db.history(peer,100,true)},{"original",db.get("documents",pid)},
                    {"originalHead",db.get("projects",pid)},{"originalHistory",db.history(pid,100,true)},
                    {"nativeReceipts",db.list("wholeStyleWriteReceipts")},{"semanticMaps",db.list(H::bindingSpace)},
                    {"semanticReviews",db.list(H::reviewSpace)},{"sourceReceipts",db.list(C::receiptSpace)},
                    {"catalogues",db.list(C::catalogSpace)},{"queue",C::state(db,queue)},
                    {"planSeal",db.get(S::sealSpace,completed)},
                    {"sourceDigests",QJsonArray{sha(left),sha(right),sha(other)}},
                    {"hasOriginalRound",db.hasRoundEdits(pid,completed)},{"hasPeerRound",db.hasRoundEdits(peer,completed)}};
            };
            if(mode=="peer"){
                const auto peerBeforeOpen=peerCheckpoint();audit("peer-immediately-before-manual-open",peerBeforeOpen);
                require(peerBeforeOpen.value("document")==peerBefore&&peerBeforeOpen.value("head")==peerHeadBefore&&
                    peerBeforeOpen.value("history")==peerHistoryBefore&&peerBeforeOpen.value("original")==before,
                    "actual peer and original unchanged before explicit manual open");
                studio.openProject(peer);
                peerOpenCheckpoint=peerCheckpoint();audit("peer-immediately-after-manual-open",peerOpenCheckpoint);
                auto expected=peerBeforeOpen,expectedDoc=peerBefore,expectedHead=peerHeadBefore;
                const auto opened=peerOpenCheckpoint.value("document").toObject().value("openedAt");
                const auto oldOpened=QDateTime::fromString(peerBefore.value("openedAt").toString(),Qt::ISODateWithMs),
                    newOpened=QDateTime::fromString(opened.toString(),Qt::ISODateWithMs);
                expectedDoc["openedAt"]=opened;expectedHead["openedAt"]=opened;
                expected["document"]=expectedDoc;expected["head"]=expectedHead;
                audit("peer-expected-manual-open-only",expected);
                require(oldOpened.isValid()&&newOpened.isValid()&&newOpened>=oldOpened&&studio.projectId()==peer&&
                    peerOpenCheckpoint==expected,"only actual monotonic manual openedAt may change, other source/history/receipt fields exact");
                if(ep.pending)answer(ep,proposal);
            }
            else if(ep.pending)answer(ep,proposal);
            if(mode=="bad-order"||mode=="pre-drift"||mode=="selected-pre-drift"||mode=="route-pre"||mode=="peer"){
                wait([&]{return terminal(db.get("jobs",completed));},"precommit deny");
                audit("precommit-terminal",{{"job",db.get("jobs",completed)},{"document",db.get("documents",pid)},{"history",db.history(pid)},{"posts",ep.models.size()}});
                if(mode=="peer")audit("peer-precommit-terminal-before-assert",peerCheckpoint());
                require(!db.hasRoundEdits(pid,completed)&&ScopeEvidence::semanticHash(db.get("documents",pid))==ScopeEvidence::semanticHash(before),"zero native write");
                require((mode=="selected-pre-drift"?sha(left)!=sourceHashes[0]:sha(left)==sourceHashes[0])&&sha(right)==sourceHashes[1]&&
                    (mode=="pre-drift"?sha(other)!=sourceHashes[2]:sha(other)==sourceHashes[2])&&
                    (mode=="peer"?db.get("documents",peer)==peerOpenCheckpoint.value("document").toObject():db.get("documents",peer)==peerBefore),"actual original and peer preservation");
                if(mode=="peer"){
                    const auto peerTerminal=peerCheckpoint();audit("peer-precommit-terminal-checkpoint",peerTerminal);
                    require(peerTerminal==peerOpenCheckpoint,"exact checkpoint unchanged after late model response");
                }
                quiet(ep,4);return 0;
            }
            wait([&]{return ep.pending||terminal(db.get("jobs",completed));},"independent review");
            const auto review=actualPayload(ep,markers,true);require(review.value("review")!=p.value("dispatch"),"fresh independent nonce");
            saved=db.get("documents",pid);audit("native-before-review",{{"document",saved},{"job",db.get("jobs",completed)},{"history",db.history(pid)}});require(saved.value("clips").toArray().size()==2&&db.hasSingleActiveAIRoundEdit(pid,completed),"real editable native round before review");
#ifdef ANTCUT_SELECTED_ACQUISITION_NATIVE_TEST
            const auto postsBeforeSelectedCapture=ep.models.size();
            SelectedNativeFixture::run(studio,db,completed,saved);
            require(ep.pending&&ep.models.size()==postsBeforeSelectedCapture,"no new selected capture egress; existing reviewer unchanged");
#endif
            if(mode=="post-drift"||mode=="selected-post-drift"){
                QFile f(mode=="post-drift"?other:left);require(f.open(QIODevice::Append)&&f.write("changed")==7,"postcommit mutation");f.close();
            }
            if(mode=="route-post")studio.setActiveConnectionId("vision-loopback");
            if(mode=="cancel"){studio.cancelJob(completed);if(ep.pending)answer(ep,responseReview(review,"supported"));}
            else if(ep.pending)answer(ep,responseReview(review,mode=="contradicted"?"contradicted":mode=="uncertain"?"uncertain":"supported"));
            wait([&]{return terminal(db.get("jobs",completed));},"actual semantic terminal");
            const auto job=db.get("jobs",completed),cmd=job.value("commands").toArray().first().toObject();
            const auto step=completed+"/"+cmd.value("stepId").toString();
            const auto map=db.get(H::bindingSpace,step),reviewReceipt=db.get(H::reviewSpace,step);
            audit("native-terminal",{{"job",job},{"document",db.get("documents",pid)},{"history",db.history(pid)},
                {"nativeReceipt",db.get("wholeStyleWriteReceipts",step)},{"map",map},{"review",reviewReceipt},
                {"peer",db.get("documents",peer)},{"sourceDigests",QJsonArray{sha(left),sha(right),sha(other)}},{"posts",ep.models.size()}});
            require((mode=="selected-post-drift"?sha(left)!=sourceHashes[0]:sha(left)==sourceHashes[0])&&sha(right)==sourceHashes[1]&&
                (mode=="post-drift"?sha(other)!=sourceHashes[2]:sha(other)==sourceHashes[2]),"exact source byte invariants");
            require(!map.isEmpty()&&db.applied(step)&&db.applied("delta/"+pid+"/"+step)&&job.value("creativeGoalVerified")==false&&
                job.value("wantsExport")==false&&studio.exportTasks().isEmpty()&&db.get("documents",peer)==peerBefore,"actual map/peer/no export");
            const auto mapped=map.value("actualBinding").toObject().value("selected").toArray(),clips=saved.value("clips").toArray();
            require(mapped.size()==clips.size()&&mapped.size()==2,"actual native slot mapping");
            for(qsizetype i=0;i<mapped.size();++i){
                const auto a=mapped.at(i).toObject(),b=clips.at(i).toObject();
                require(a.value("clipId")==b.value("id")&&a.value("assetId")==b.value("assetId")&&
                    a.value("startMs")==b.value("startMs")&&a.value("inMs")==b.value("inMs")&&a.value("durationMs")==b.value("durationMs")&&
                    a.value("slot")==proposal.value("segments").toArray().at(i).toObject().value("slot"),"exact selected evidence-to-native clip map");
            }
            const bool success=mode=="order"||mode=="alternate";
            if(success)require(job.value("outcomeVerified")==true&&job.value("status")=="completed"&&
                reviewReceipt.value("review").toObject().value("semanticReviewStatus")=="model_supported","actual bounded supported receipt");
            else require(job.value("outcomeNotVerified")==true&&job.value("outcomePartial")==true&&
                ScopeEvidence::semanticHash(db.get("documents",pid))==ScopeEvidence::semanticHash(saved),"actual partial preserved");
            quiet(ep,5);
            if(success){
                // Explicit separate test export, not the AI owner turn.
                const auto output=tmp.filePath("semantic-actual.mp4");studio.exportTo(QUrl::fromLocalFile(output));
                wait([&]{return QFileInfo(output).size()>0&&!media.exporting();},"independent render");
                verifyDecoded(output,mode=="alternate");
            }
            if(mode=="post-drift"||mode=="selected-post-drift"){coldPosts=ep.models.size();}
            else{
            studio.undoRound();audit("undo",{{"document",db.get("documents",pid)}});require(ScopeEvidence::semanticHash(db.get("documents",pid))==ScopeEvidence::semanticHash(before),"native undo");
            studio.redo();audit("redo",{{"document",db.get("documents",pid)}});require(ScopeEvidence::semanticHash(db.get("documents",pid))==ScopeEvidence::semanticHash(saved),"native redo");
            coldPosts=ep.models.size();
            }
        }
        {
            MediaEngine media;Studio studio(root,&media);Store db(root);studio.openProject(pid);studio.resumeAfterOpen();quiet(ep,coldPosts);
            audit("cold",{{"document",db.get("documents",pid)},{"posts",ep.models.size()}});
            require(ScopeEvidence::semanticHash(db.get("documents",pid))==ScopeEvidence::semanticHash(saved),"cold draft preserved without replay");
        }
        return 0;
    }catch(const std::exception&e){std::cerr<<e.what()<<"\n";return 1;}
}
