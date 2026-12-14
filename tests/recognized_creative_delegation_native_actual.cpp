// Independent delegated-route actual fixture, SOURCE ONLY / not registered.
// Uses actual native imports, independently captured synthetic image samples,
// completed recognition receipts, real helper transport, native save/review.
// No blind prompts, user materials or external provider.
#define main delegated_source_understanding_fixture_main
#include "source_understanding_host_actual.cpp"
#undef main
#include "recognizedcreativehost.h"
#include "recognizedcreativeowner.h"
#include "projectroute.h"
#include <cmath>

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
QString shapeVideo(const QTemporaryDir&tmp,const QString&name,const QString&color,int x,int hz=0){
    const auto out=tmp.filePath(name+".mp4");
#ifdef Q_OS_WIN
    const QString encoder="libopenh264";
#else
    const QString encoder="libx264";
#endif
    QStringList args{"-nostdin","-v","error","-f","lavfi","-i","color=black:s=160x90:r=25:d=6"};
    if(hz>0)args.append({"-f","lavfi","-i",QString("sine=frequency=%1:sample_rate=48000:duration=6").arg(hz)});
    args.append({"-vf",QString("drawbox=x=%1:y=22:w=48:h=46:color=%2:t=fill").arg(x).arg(color)});
    if(hz>0)args.append({"-c:a","aac","-b:a","128k","-shortest"});else args.append("-an");
    args.append({"-threads","1","-c:v",encoder,"-pix_fmt","yuv420p",out});
    require(QProcess::execute(AudioTiming::executable("ffmpeg"),args)==0,"actual geometric source");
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
void answer(Endpoint&ep,const QJsonObject&x){audit("model-response",{{"candidate",x},{"posts",ep.models.size()}});ep.answer(3,0,QString::fromUtf8(QJsonDocument(x).toJson(QJsonDocument::Compact)));}
void quiet(Endpoint&ep,int count){QElapsedTimer t;t.start();while(t.elapsed()<300){QCoreApplication::processEvents(QEventLoop::AllEvents,20);QThread::msleep(4);}
    require(ep.models.size()==count,"unexpected fallback or replay");}
}
namespace {
struct Choice {QJsonObject plan;QStringList scenes;qint64 each=0;};
Choice chooseDelegated(const QJsonObject&p,const QString&mode){
    const auto brief=p.value("brief").toObject(),hard=p.value("hardConstraints").toObject();
    require(brief.value("slots").toArray().isEmpty()&&brief.value("before").toArray().isEmpty()&&
        brief.value("goal").toString().contains("在硬性要求内自行决定：")&&hard.value("noExport")==true&&
        hard.value("noAdditions").toArray().size()==6,"locally delegated no new native rights");
    if(mode=="hard-duration")require(hard.value("totalDuration").toObject().value("minMs")==4000&&
        hard.value("totalDuration").toObject().value("maxMs")==4000,"explicit hard duration remains exact");
    const auto projected=p.value("projection").toObject().value("sources").toArray();
    require(projected.size()==3,"real authorized collection only");
    QMap<QString,QJsonObject> options;
    const qint64 each=mode=="open-short"?1500:2000;
    for(auto v:projected){
        const auto src=v.toObject();const auto frames=src.value("observations").toObject().value("frames").toArray();
        for(auto f:frames){
            const auto row=f.toObject();const auto scene=row.value("scene").toString();
            const auto at=row.value("sampleMs").toInteger(-1);
            if(scene.isEmpty()||at<0||at>=6000)continue;
            const auto in=qBound<qint64>(0,at-each/2,6000-each);
            if(at<in||at>=in+each)continue;
            options[scene]={{"sourceAlias",src.value("source")},{"inMs",in},{"durationMs",each},
                {"evidenceUses",QJsonArray{QJsonObject{{"kind","frame"},{"ordinal",row.value("id")}}}}};
            break;
        }
    }
    require(options.size()==3,"three distinct genuine sampled subjects");
    const auto keys=options.keys();
    QStringList selected=mode=="open-short"?QStringList{keys.at(1)}:
        mode=="wide"?QStringList{keys.at(2),keys.at(0),keys.at(1)}:QStringList{keys.at(1),keys.at(0)};
    QJsonArray pieces;for(const auto&k:selected)pieces.append(options.value(k));
    return {{{"version",1},{"dispatch",p.value("dispatch")},{"segments",pieces}},selected,each};
}
QJsonObject reviewDelegated(const QJsonObject&p,const Choice&choice,const QString&verdict){
    const auto clips=p.value("clips").toArray();
    require(p.value("coverage")=="sampled_observations_not_rendered"&&clips.size()==choice.scenes.size(),"independent actual selected projection");
    QJsonArray rows;
    for(qsizetype n=0;n<clips.size();++n){
        const auto clip=clips.at(n).toObject();const auto obs=clip.value("observations").toArray();
        require(!clip.contains("slot")&&!obs.isEmpty(),"slotless native selected evidence");
        QJsonArray refs;
        for(auto v:obs){
            const auto item=v.toObject();
            if(item.value("reference").toObject().value("kind")=="frame"&&
               item.value("observation").toObject().value("scene")==choice.scenes.at(n))
                refs.append(item.value("reference"));
        }
        require(!refs.isEmpty(),"review backed by actual known static sample");
        rows.append(QJsonObject{{"clip",clip.value("clip")},{"verdict",verdict},{"evidenceUses",refs}});
    }
    return {{"version",1},{"review",p.value("review")},{"goal",verdict},{"clips",rows}};
}
void verifyDelegatedExport(const QString&path,const Choice&choice,bool originalTones){
    QProcess proc;proc.start(AudioTiming::executable("ffmpeg"),{"-nostdin","-v","error","-i",path,
        "-vf","fps=4,scale=160:90","-pix_fmt","rgb24","-f","rawvideo","-"});
    require(proc.waitForFinished(30000)&&proc.exitCode()==0,"native actual decoded output");
    const auto bytes=proc.readAllStandardOutput();constexpr int frame=160*90*3;
    const auto per=choice.each*4/1000;
    require(bytes.size()==per*choice.scenes.size()*frame,"actual decoded chosen duration and picture count");
    for(qsizetype i=0;i<bytes.size()/frame;++i){
        const QImage im(reinterpret_cast<const uchar*>(bytes.constData()+i*frame),160,90,QImage::Format_RGB888);
        require(actualScene(im)==choice.scenes.at(i/per),"actual chosen picture sequence");
    }
    QProcess audio;audio.start(AudioTiming::executable("ffprobe"),{"-v","error","-select_streams","a","-show_entries",
        "stream=index","-of","json",path});
    require(audio.waitForFinished(30000)&&audio.exitCode()==0,"real audio inventory");
    const auto streams=QJsonDocument::fromJson(audio.readAllStandardOutput()).object().value("streams").toArray();
    if(originalTones)require(streams.size()==1,"actual retained original audio");
    if(!streams.isEmpty()){
        QProcess samples;samples.start(AudioTiming::executable("ffmpeg"),{"-nostdin","-v","error","-i",path,
            "-map","0:a:0","-ac","1","-ar","16000","-f","s16le","-"});
        require(samples.waitForFinished(30000)&&samples.exitCode()==0,"actual original silence decode");
        const auto pcm=samples.readAllStandardOutput();int peak=0;
        for(qsizetype i=0;i+1<pcm.size();i+=2)peak=qMax(peak,qAbs(int(qint16(quint16(quint8(pcm[i]))|(quint16(quint8(pcm[i+1]))<<8)))));
        require(pcm.size()>0,"actual audio samples");
        if(!originalTones)require(peak<=16,"no unrequested generated sound");
        else{
            const auto sample=[&](qint64 at){return double(qint16(quint16(quint8(pcm[2*at]))|
                (quint16(quint8(pcm[2*at+1]))<<8)));};
            for(qsizetype i=0;i<choice.scenes.size();++i){
                const qint64 start=(i*choice.each+400)*16,n=(choice.each-800)*16;
                require(n>0&&2*(start+n)<=pcm.size(),"actual selected source audio duration");
                const auto scene=choice.scenes.at(i);
                const int expected=scene.contains("左侧")?420:scene.contains("右侧")?730:960;
                double desired=0,other=0,rms=0;
                for(auto hz:{420,730,960}){
                    double x=0,y=0;
                    for(qint64 k=0;k<n;++k){
                        const double v=sample(start+k),phase=2*3.14159265358979323846*hz*k/16000.;
                        x+=v*std::cos(phase);y+=v*std::sin(phase);
                        if(hz==420)rms+=v*v;
                    }
                    const auto strength=std::hypot(x,y)/n;
                    if(hz==expected)desired=strength;else other=qMax(other,strength);
                }
                require(desired>500&&desired>10*other&&std::sqrt(rms/n)>1000,
                    "actual original per-source frequency and gain retained");
            }
        }
    }
}
}
int main(int argc,char**argv){
    QGuiApplication app(argc,argv);app.setQuitOnLastWindowClosed(false);
    try{
        require(qEnvironmentVariableIntValue("ANTCUT_RECOGNIZED_CREATIVE_NATIVE_QUALIFICATION_ENABLE")==1&&
                qEnvironmentVariableIntValue("ANTCUT_RECOGNIZED_CREATIVE_DELEGATION_ENABLE")==1,"explicit isolated qualification");
        const auto mode=app.arguments().value(1,"wide");
        require(QStringList{"wide","hard-duration","open-short","unknown","missing-recognition","cancel","stale","peer",
            "route-return","forged-pair","malicious","uncertain","audio-uncertain","old-draft",
            "credential-aba","model-aba","project-aba","post-cancel","cold-pending"}.contains(mode),"mode");
        // No second interpretation/model call flag.
        qunsetenv("ANTCUT_PROMPT_CREATIVE_INTERPRETATION_ENABLE");
        for(auto key:{"ANTCUT_EMPTY_CREATIVE_V2_ENABLE","ANTCUT_SOURCE_UNDERSTANDING_ENABLE","ANTCUT_SOURCE_AUDIO_CACHE_ENABLE",
                      "ANTCUT_SOURCE_UNDERSTANDING_PLAN_ENABLE","ANTCUT_RECOGNIZED_WHOLE_VISUAL_ROUTE_ENABLE","ANTCUT_RECOGNIZED_CREATIVE_TRANSPORT_ENABLE"})
            qputenv(key,"1");
        require(ProviderWholeScope::delegatedRouteEnabled(),"isolated native dependency");
        QTemporaryDir tmp;require(tmp.isValid(),"isolated new fixture");
        const bool originalTones=mode=="audio-uncertain";
        const auto left=shapeVideo(tmp,"delegate-red","red",8,originalTones?420:0),right=shapeVideo(tmp,"delegate-blue","blue",104,originalTones?730:0),middle=shapeVideo(tmp,"delegate-green","green",56,originalTones?960:0);
        const QStringList fileHashes{sha(left),sha(right),sha(middle)};
        const auto root=tmp.filePath("library");Endpoint ep;ep.captureImages=true;
        QString pid,coldJob;QJsonObject before,after;int finalPosts=0;
        {
            MediaEngine media;Studio studio(root,&media);Store db(root);
            for(const auto&entry:{qMakePair(QString("vision-loopback"),QString("image-model")),qMakePair(QString("planner-loopback"),QString("edit-model"))})
                require(studio.saveConnection({{"id",entry.first},{"name",entry.first},{"kind","api"},{"model",entry.second},
                    {"vision",entry.first=="vision-loopback"},{"visionModel",entry.second},{"visionAuto",false},{"endpoint",ep.url().section('?',0,0)}}),studio.error());
            studio.newProject("Independent peer");const auto peer=studio.projectId();const auto peerBefore=db.get("documents",peer);
            auto peerExpected=peerBefore;
            studio.newProject("Independent composition");pid=studio.projectId();
            studio.importBinUrls({QUrl::fromLocalFile(left),QUrl::fromLocalFile(right),QUrl::fromLocalFile(middle)});
            wait([&]{return db.get("documents",pid).value("assets").toArray().size()==3&&!studio.busy();},"actual synthetic imported assets");
            before=db.get("documents",pid);
            // Native project activation changes solely openedAt. Preserve
            // raw full before/after and then require exact post-open peer state.
            auto openAndProve=[&](const QString&project,QJsonObject&expected,const QString&label){
                const auto prior=db.get("documents",project);require(prior==expected,"exact independent document before explicit open");
                wait([&]{return nowISO()!=prior.value("openedAt").toString();},"fixture clock advances before open",1000);
                studio.openProject(project);const auto opened=db.get("documents",project);
                auto exact=prior;exact["openedAt"]=opened.value("openedAt");
                audit(label,{{"before",prior},{"after",opened}});
                require(studio.projectId()==project&&!opened.value("openedAt").toString().isEmpty()&&
                    opened.value("openedAt")!=prior.value("openedAt")&&opened==exact,"actual explicit open changes only openedAt");
                expected=opened;
            };
            QStringList markers{left,right,middle,pid,peer,sha(left),sha(right),sha(middle)};
            for(auto v:before.value("assets").toArray())markers.append(v.toObject().value("id").toString());
            const QString wide="把这些素材剪成一条旅行短片，镜头数量和顺序交给你，节奏由你安排";
            const QString text=mode=="hard-duration"?
                "把这些素材剪成一条宣传片，成片时长4秒，镜头数量和顺序交给你":
                mode=="open-short"?"把已有视频剪成一条短片，取舍和时长由你决定":
                mode=="unknown"?wide+"，把配乐也加进去":wide;
            studio.setActiveConnectionId("planner-loopback");
            if(mode=="unknown"||mode=="missing-recognition"||mode=="old-draft"){
                if(mode=="old-draft"){
                    const auto a=before.value("assets").toArray().first().toObject();
                    studio.dropTimelineAsset(a.value("id").toString(),0);
                    wait([&]{return db.get("documents",pid).value("clips").toArray().size()==1&&!studio.busy();},"actual existing picture");
                    before=db.get("documents",pid);
                }
                const auto id=sendSemantic(studio,db,pid,text,mode=="missing-recognition");
                wait([&]{return terminal(db.get("jobs",id));},"no lawful evidence/claim");
                audit("delegated-no-write",{{"job",db.get("jobs",id)},{"document",db.get("documents",pid)},{"posts",ep.models.size()}});
                require(!db.hasRoundEdits(pid,id)&&ScopeEvidence::semanticHash(db.get("documents",pid))==ScopeEvidence::semanticHash(before)&&
                    ep.models.isEmpty()&&db.get("documents",peer)==peerExpected,"no guessed source, existing draft or unsupported addition");
                return 0;
            }
            studio.setActiveConnectionId("vision-loopback");const auto old=jobIds(db);
            studio.reidentifyAllSource(true);const auto recognition=waitJob(db,old,pid,"sourceUnderstandingQueue");
            wait([&]{if(ep.pending)answerVisual(ep,markers);return terminal(db.get("jobs",recognition));},"actual native observations");
            require(db.get("jobs",recognition).value("status")=="completed"&&ep.models.size()==3,"three actual source observations");
            studio.setActiveConnectionId("planner-loopback");
            if(mode=="credential-aba")
                require(studio.saveConnection({{"id","planner-loopback"},{"apiKey","synthetic-loopback-A"}}),studio.error());
            const auto id=sendSemantic(studio,db,pid,text,true);
            const auto started=db.get("jobs",id);
            require(started.value("recognizedCreativeOwner").toObject().value("mode")=="delegated_v1","actual locally recognized delegation mode");
            if(mode=="credential-aba"||mode=="model-aba"||mode=="project-aba"){
                // Before QTimer/pump begins any full-byte worker: exact same
                // effective values after ABA must not resurrect admission.
                if(mode=="credential-aba"){
                    require(studio.saveConnection({{"id","planner-loopback"},{"apiKey","synthetic-loopback-B"}}),studio.error());
                    require(studio.saveConnection({{"id","planner-loopback"},{"apiKey","synthetic-loopback-A"}}),studio.error());
                }
                if(mode=="model-aba"){
                    require(studio.chooseChatModel("planner-loopback","other-edit-model"),studio.error());
                    require(studio.chooseChatModel("planner-loopback","edit-model"),studio.error());
                }
                if(mode=="project-aba"){
                    auto currentExpected=db.get("documents",pid);
                    require(ScopeEvidence::semanticHash(currentExpected)==ScopeEvidence::semanticHash(before),"actual current content before ABA");
                    openAndProve(peer,peerExpected,"project-aba-peer-open");openAndProve(pid,currentExpected,"project-aba-project-return");
                }
                wait([&]{return terminal(db.get("jobs",id));},"pre-pump native ABA denied");
                quiet(ep,3);
                require(!db.hasRoundEdits(pid,id)&&db.get("documents",pid).value("clips").toArray().isEmpty()&&
                        db.get("documents",peer)==peerExpected,"no revived admission, no external planner");
                return 0;
            }
            if(mode=="cold-pending"){
                require(!db.hasRoundEdits(pid,id)&&ep.models.size()==3,"cold owner queued before first worker");
                // Let destructor discard process-local admission; only
                // durable marker remains in this isolated store.
                after=db.get("documents",pid);finalPosts=3;coldJob=id;
            }else{
            if(mode=="forged-pair"){
                auto j=started,owner=db.get("chat/"+pid,j.value("messageId").toString());
                // Forge a *different, independently valid* owner utterance
                // and all paired durable admission snapshots, while no
                // actual user turn authorized this replacement.
                const QString changed="把这些素材剪成一条短片，成片时长4秒，镜头数量由你决定";
                const auto route=ProjectRoute::resolve(changed,pid,db.list("projects"));
                owner["text"]=changed;j["prompt"]=changed;
                owner["ownerProjectRoute"]=ProjectRoute::certificate(route,pid,owner.value("id").toString(),changed,before);
                j["ownerProjectRoute"]=owner.value("ownerProjectRoute");
                const auto config=db.get("connections",j.value("connectionId").toString());
                const auto dest=S::route(config,j.value("requestedModel").toString());
                const auto bad=RecognizedCreativeOwner::compileDelegated(owner,before,C::hash(dest));
                require(!bad.isEmpty()&&bad!=started.value("recognizedCreativeOwner"),"independently valid different forged owner");
                owner["recognizedCreativeOwner"]=bad;j["recognizedCreativeOwner"]=bad;
                const auto whole=ProviderWholeScope::freeze(db,pid,owner,before);
                const auto planner=S::ownerCertificate(owner,whole,config,j.value("requestedModel").toString());
                require(!whole.isEmpty()&&!planner.isEmpty(),"forged pair has valid independent private scope and plan shape");
                owner["providerWholeScopeAtSend"]=whole;j["providerWholeScopeAtSend"]=whole;
                owner["sourceUnderstandingPlanAtSend"]=planner;j["sourceUnderstandingPlanAtSend"]=planner;
                db.transaction([&]{db.put("jobs",id,j);db.put("chat/"+pid,owner.value("id").toString(),owner);});
            }
            if(mode=="forged-pair"){
                wait([&]{return terminal(db.get("jobs",id));},"forged paired marker denied");
                quiet(ep,3);require(!db.hasRoundEdits(pid,id)&&db.get("documents",pid).value("clips").toArray().isEmpty(),"no forged edit");return 0;
            }
            wait([&]{return ep.pending||terminal(db.get("jobs",id));},"actual one existing planner");
            const auto p=actualPayload(ep,markers,false);auto choice=chooseDelegated(p,mode);
            require(ep.models.size()==4,"one planner, no extra interpretation POST");
            if(mode=="stale"){QFile f(middle);require(f.open(QIODevice::Append)&&f.write("changed")==7,"actual stale original");}
            if(mode=="peer")openAndProve(peer,peerExpected,"peer-open");
            if(mode=="route-return"){
                studio.setActiveConnectionId("vision-loopback");studio.setActiveConnectionId("planner-loopback");
            }
            if(mode=="cancel")studio.cancelJob(id);
            if(mode=="malicious")choice.plan["commands"]=QJsonArray{QJsonObject{{"type","addLibraryAudio"}}};
            if(ep.pending)answer(ep,choice.plan);
            if(QStringList{"stale","peer","route-return","cancel","malicious"}.contains(mode)){
                wait([&]{return terminal(db.get("jobs",id));},"precommit zero write");
                audit("delegated-denied",{{"job",db.get("jobs",id)},{"document",db.get("documents",pid)},{"peerOriginal",peerBefore},{"peerExpected",peerExpected},{"peerActual",db.get("documents",peer)},{"posts",ep.models.size()}});
                require(!db.hasRoundEdits(pid,id)&&ScopeEvidence::semanticHash(db.get("documents",pid))==ScopeEvidence::semanticHash(before)&&
                    db.get("documents",peer)==peerExpected&&sha(left)==fileHashes[0]&&sha(right)==fileHashes[1]&&
                    (mode=="stale"?sha(middle)!=fileHashes[2]:sha(middle)==fileHashes[2]),"zero native commit on drift/cancel/malicious");
                quiet(ep,4);return 0;
            }
            wait([&]{return ep.pending||terminal(db.get("jobs",id));},"actual independent reviewer");
            const auto review=actualPayload(ep,markers,true);
            require(review.value("review")!=p.value("dispatch")&&ep.models.size()==5,"independent reviewer only");
            after=db.get("documents",pid);
            require(db.hasSingleActiveAIRoundEdit(pid,id)&&after.value("clips").toArray().size()==choice.scenes.size(),"actual single native write");
            if(mode=="post-cancel"){
                studio.cancelJob(id);
                if(ep.pending)answer(ep,reviewDelegated(review,choice,"supported"));
                wait([&]{return terminal(db.get("jobs",id));},"actual cancel after saved native round");
                const auto stopped=db.get("jobs",id);
                require(stopped.value("outcomeNotVerified")==true&&stopped.value("outcomePartial")==true&&
                    stopped.value("creativeGoalVerified")!=true&&db.hasSingleActiveAIRoundEdit(pid,id)&&
                    ScopeEvidence::semanticHash(db.get("documents",pid))==ScopeEvidence::semanticHash(after),
                    "honest retained native draft, no verified claim after cancel");
                quiet(ep,5);return 0;
            }
            answer(ep,reviewDelegated(review,choice,(mode=="uncertain"||originalTones)?"uncertain":"supported"));
            wait([&]{return terminal(db.get("jobs",id));},"actual bounded terminal");
            const auto job=db.get("jobs",id);const auto command=job.value("commands").toArray().first().toObject();
            const auto step=id+"/"+command.value("stepId").toString();const auto record=db.get(H::bindingSpace,step);
            audit("delegated-terminal",{{"job",job},{"document",after},{"receipt",db.get("wholeStyleWriteReceipts",step)},
                {"binding",record},{"review",db.get(H::reviewSpace,step)},{"posts",ep.models.size()}});
            require(!record.isEmpty()&&db.applied(step)&&db.applied("delta/"+pid+"/"+step)&&
                job.value("creativeGoalVerified")==false&&!job.value("wantsExport").toBool()&&studio.exportTasks().isEmpty()&&
                db.get("documents",peer)==peerExpected&&QStringList{sha(left),sha(right),sha(middle)}==fileHashes,
                "real receipt and no false quality/extra output/peer/source write");
            if(mode=="uncertain"||originalTones)require(job.value("outcomeNotVerified")==true&&job.value("outcomePartial")==true,"honest uncertain remains partial");
            else require(job.value("status")=="completed"&&job.value("outcomeVerified")==true,"actual static sampled model review");
            const auto file=tmp.filePath("explicit-test-export.mp4");studio.exportTo(QUrl::fromLocalFile(file));
            wait([&]{return QFileInfo(file).size()>0&&!media.exporting();},"explicit separate test export");
            verifyDelegatedExport(file,choice,originalTones);
            const auto evidence=qEnvironmentVariable("ANTCUT_RECOGNIZED_CREATIVE_NATIVE_EVIDENCE");
            if(!evidence.isEmpty()){
                const auto dir=QDir(QFileInfo(evidence).absolutePath()).filePath("actual-synthetic-media");
                require(!QFileInfo::exists(dir)&&QDir().mkpath(dir),"fresh generated media capture");
                QJsonArray kept;
                for(const auto&path:QStringList{left,right,middle,file}){
                    const auto digest=sha(path),name=QFileInfo(path).fileName(),copy=QDir(dir).filePath(name);
                    require(!QFileInfo::exists(copy)&&QFile::copy(path,copy)&&sha(copy)==digest&&sha(path)==digest,"actual generated source/export capture exact bytes");
                    kept.append(QJsonObject{{"name",name},{"sha256",digest},{"size",QFileInfo(copy).size()}});
                }
                audit("delegated-media-retained",{{"media",kept}});
            }
            studio.undoRound();
            require(ScopeEvidence::semanticHash(db.get("documents",pid))==ScopeEvidence::semanticHash(before),"native undo");
            studio.redo();require(ScopeEvidence::semanticHash(db.get("documents",pid))==ScopeEvidence::semanticHash(after),"native redo");
            finalPosts=ep.models.size();quiet(ep,5);
            }
        }
        {MediaEngine media;Studio studio(root,&media);Store db(root);studio.openProject(pid);studio.resumeAfterOpen();
            if(mode=="cold-pending"){
                wait([&]{return terminal(db.get("jobs",coldJob));},"cold delegated pending terminal");
                require(!db.hasRoundEdits(pid,coldJob)&&db.get("jobs",coldJob).value("outcomeVerified")!=true,
                        "cold durable claim cannot regain in-memory admission");
            }
            quiet(ep,finalPosts);
            require(ScopeEvidence::semanticHash(db.get("documents",pid))==ScopeEvidence::semanticHash(after),"actual cold native draft without replay");}
        return 0;
    }catch(const std::exception&e){std::cerr<<e.what()<<"\n";return 1;}
}
