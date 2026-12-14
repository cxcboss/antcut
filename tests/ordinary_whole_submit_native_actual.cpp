// Independent already-recognized ordinary Create Draft native path.
// Synthetic only. Local recognition is explicitly actor-approved. The
// native submit action separately grants planner/review of current facts.
#define main ordinary_submit_source_fixture_main
#include "source_understanding_host_actual.cpp"
#undef main
#include "recognizedcreativehost.h"
#include "recognizedcreativeowner.h"
#include "projectroute.h"
#include "core/connectionkeys.h"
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
Choice chooseOrdinary(const QJsonObject&p,const QString&mode){
    const auto brief=p.value("brief").toObject(),hard=p.value("hardConstraints").toObject();
    require(brief.value("slots").toArray().isEmpty()&&brief.value("before").toArray().isEmpty()&&
        !brief.value("goal").toString().contains("在硬性要求内自行决定：")&&
        brief.value("goal").toString()==(mode=="hard-duration"?QStringLiteral("短片"):QStringLiteral("好看的短片"))&&hard.value("noExport")==true&&
        hard.value("noAdditions").toArray().size()==6,"ordinary goal only, no new native rights");
    if(mode=="hard-duration")require(hard.value("totalDuration").toObject().value("minMs")==4000&&
        hard.value("totalDuration").toObject().value("maxMs")==4000,"explicit hard duration remains exact");
    const auto projected=p.value("projection").toObject().value("sources").toArray();
    require(projected.size()==3,"real authorized collection only");
    QMap<QString,QJsonObject> options;
    const qint64 each=2000;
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
    const QStringList selected{keys.at(1),keys.at(0)};
    QJsonArray pieces;for(const auto&k:selected)pieces.append(options.value(k));
    return {{{"version",1},{"dispatch",p.value("dispatch")},{"segments",pieces}},selected,each};
}
QJsonObject reviewOrdinary(const QJsonObject&p,const Choice&choice,const QString&verdict){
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
void verifyOrdinaryExport(const QString&path,const Choice&choice,bool originalTones){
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
namespace {
QJsonObject exactOpen(Studio&studio,Store&db,const QString&pid,const QJsonObject&before){
    require(db.get("documents",pid)==before,"exact fixture pre-open document");
    const auto old=before.value("openedAt").toString();
    QElapsedTimer clock;clock.start();
    while(nowISO()==old&&clock.elapsed()<1000)QThread::msleep(1);
    require(nowISO()!=old&&!old.isEmpty(),"actual timestamp can advance");
    studio.openProject(pid);
    const auto now=db.get("documents",pid);auto expected=before;expected["openedAt"]=now.value("openedAt");
    require(now==expected&&now.value("openedAt")!=old&&!now.value("openedAt").toString().isEmpty()&&studio.projectId()==pid,
        "exact document except verified native open bookkeeping");
    return now;
}
QString submitToken(Studio&studio,const QString&endpoint){
    const auto prepared=studio.prepareOrdinaryWholeSubmission();
    require(prepared.value("state").toString()=="consent_required"&&prepared.value("sourceCount").toInt()==3&&
        prepared.value("sourcePolicy").toString()=="current_imported"&&prepared.value("endpoint").toString()==endpoint&&
        prepared.value("model").toString()=="edit-model"&&prepared.value("purpose").toString()=="recognized_facts_plan_and_review"&&
        !prepared.value("rawMedia").toBool()&&prepared.value("maxRequests").toInt()==2&&
        prepared.value("factKinds").toStringList()==QStringList{"visual_observations","speech_observations","user_goal"}&&
        !prepared.value("newRecognition").toBool()&&!prepared.value("autoExport").toBool()&&!prepared.value("newAdditions").toBool(),
        "actual explicit displayed current recognition and planner-only consent");
    const auto token=prepared.value("token").toString();require(!token.isEmpty(),"native actual submit token");
    return token;
}
void assertNoWrite(Store&db,const QString&pid,const QString&id,const QJsonObject&before,const QString&reason){
    require(!db.hasRoundEdits(pid,id)&&db.get("documents",pid)==before&&db.get("jobs",id).value("outcomeVerified")!=true,reason);
    const auto j=db.get("jobs",id);
    require(j.value("wantsExport")!=true,"no unauthorized export");
}
}
int main(int argc,char**argv){
    QGuiApplication app(argc,argv);app.setQuitOnLastWindowClosed(false);
    try{
        const auto mode=app.arguments().value(1,"positive");
        require(QStringList{"positive","hard-duration","missing-recognition","wrong-token","negative","credential-aba",
            "project-aba","model-aba","route-aba","source-aba","recognition-drift","old-draft","chat-no-consent","cancel","malicious","cold-pending","orphan"}.contains(mode),"fixture mode");
        // Isolated qualification only. Old delegation, interpretation, and
        // recognize+compose flags explicitly off; missing evidence must
        // never auto-start source recognition.
        for(auto key:{"ANTCUT_RECOGNIZED_CREATIVE_DELEGATION_ENABLE","ANTCUT_PROMPT_CREATIVE_INTERPRETATION_ENABLE",
                      "ANTCUT_SOURCE_UNDERSTANDING_RECOGNIZE_COMPOSE_ENABLE","ANTCUT_ORDINARY_WHOLE_SUBMIT_ENABLE"})
            qunsetenv(key);
        for(auto key:{"ANTCUT_ORDINARY_WHOLE_ADMISSION_ENABLE","ANTCUT_SOURCE_UNDERSTANDING_ENABLE",
            "ANTCUT_SOURCE_AUDIO_CACHE_ENABLE","ANTCUT_SOURCE_UNDERSTANDING_PLAN_ENABLE",
            "ANTCUT_RECOGNIZED_WHOLE_VISUAL_ROUTE_ENABLE","ANTCUT_RECOGNIZED_CREATIVE_TRANSPORT_ENABLE",
            "ANTCUT_RECOGNIZED_CREATIVE_NATIVE_QUALIFICATION_ENABLE"})qputenv(key,"1");
        QTemporaryDir tmp;require(tmp.isValid(),"fresh isolated native fixture");
        const auto left=shapeVideo(tmp,"ordinary-red","red",8),right=shapeVideo(tmp,"ordinary-blue","blue",104),
            middle=shapeVideo(tmp,"ordinary-green","green",56);
        const QStringList originalHashes{sha(left),sha(right),sha(middle)};
        const auto root=tmp.filePath("library");
        struct KeyCleanup{QString root;~KeyCleanup(){try{if(!root.isEmpty())ConnectionKeys::remove(root,"ordinary-planner");}catch(...){}}} keys{root};
        Endpoint ep;ep.captureImages=true;
        const auto endpoint=ep.url().section('?',0,0);
        QString pid,peer,coldJob;QJsonObject before,finalDoc,peerFinal;int finalPosts=0;
        const QString raw=mode=="hard-duration"?
            QStringLiteral("用现有视频剪个短片，成片时长4秒，不加字幕"):QStringLiteral("剪个好看的短片");
        {
            MediaEngine media;Studio studio(root,&media);Store db(root);
            require(studio.saveConnection({{"id","ordinary-vision"},{"name","ordinary-vision"},{"kind","api"},{"model","image-model"},
                {"vision",true},{"visionModel","image-model"},{"visionAuto",false},{"endpoint",endpoint}}),studio.error());
            require(studio.saveConnection({{"id","ordinary-planner"},{"name","ordinary-planner"},{"kind","api"},{"model","edit-model"},
                {"vision",false},{"visionAuto",false},{"endpoint",endpoint},{"apiKey","synthetic-A"}}),studio.error());
            studio.newProject("Ordinary peer");peer=studio.projectId();peerFinal=db.get("documents",peer);
            studio.newProject("Ordinary actual");pid=studio.projectId();
            studio.importBinUrls({QUrl::fromLocalFile(left),QUrl::fromLocalFile(right),QUrl::fromLocalFile(middle)});
            wait([&]{return db.get("documents",pid).value("assets").toArray().size()==3&&!studio.busy();},"actual imported videos");
            studio.setActiveConnectionId("ordinary-planner");
            require(studio.prepareOrdinaryWholeSubmission().value("state").toString()=="unavailable","submission default off");
            qputenv("ANTCUT_ORDINARY_WHOLE_SUBMIT_ENABLE","1");
            require(ProviderWholeScope::ordinarySubmitEnabled()&&!ProviderWholeScope::delegatedRouteEnabled(),"separate ordinary qualification");
            before=db.get("documents",pid);
            const auto beforeJobs=jobIds(db);const auto beforeMessages=db.list("chat/"+pid);
            require(studio.prepareOrdinaryWholeSubmission().value("state").toString()=="recognition_required","no new recognition auto-start");
            quiet(ep,0);
            require(jobIds(db)==beforeJobs&&db.list("chat/"+pid)==beforeMessages&&db.get("documents",pid)==before,
                "missing current completed recognition gives zero write or post");
            if(mode=="missing-recognition")return 0;

            // Explicit independent original source recognition action.
            QStringList markers{left,right,middle,pid,peer,sha(left),sha(right),sha(middle)};
            for(auto v:before.value("assets").toArray())markers.append(v.toObject().value("id").toString());
            studio.setActiveConnectionId("ordinary-vision");const auto old=jobIds(db);
            studio.reidentifyAllSource(true);const auto recognition=waitJob(db,old,pid,"sourceUnderstandingQueue");
            wait([&]{if(ep.pending)answerVisual(ep,markers);return terminal(db.get("jobs",recognition));},"actual completed recognition");
            require(db.get("jobs",recognition).value("status")=="completed"&&ep.models.size()==3,"three distinct genuine observations");
            studio.setActiveConnectionId("ordinary-planner");
            before=db.get("documents",pid);
            const auto recognizedJobs=jobIds(db);const auto recognizedMessages=db.list("chat/"+pid);
            const auto recognizedHistory=db.history(pid);
            if(mode=="wrong-token"){
                const auto preview=studio.prepareOrdinaryWholeDraft();
                require(preview.value("state").toString()=="qualification_only","non-authorizing qualification token");
                require(studio.submitOrdinaryWholeDraft(preview.value("token").toString(),raw).value("state").toString()=="stale",
                    "qualification token cannot authorize submit");
                const auto token=submitToken(studio,endpoint);
                require(studio.qualifyOrdinaryWholeDraft(token,raw).value("state").toString()=="stale"&&
                    studio.submitOrdinaryWholeDraft(token,raw).value("state").toString()=="stale","cross-action token consumed");
                quiet(ep,3);require(jobIds(db)==recognizedJobs&&db.list("chat/"+pid)==recognizedMessages&&
                    db.history(pid)==recognizedHistory&&db.get("documents",pid)==before,"no durable job from wrong token");
                return 0;
            }
            if(mode=="negative"){
                for(const auto&bad:QStringList{"怎么剪才好看？","先不要剪，给个建议","如果我说‘剪个短片’是什么意思？",
                    "剪个短片，加新背景音乐","剪个短片，直接导出","剪个含有4个镜头的短片","用另一个项目的素材剪个短片"}){
                    const auto t=submitToken(studio,endpoint);
                    require(studio.submitOrdinaryWholeDraft(t,bad).value("state").toString()=="clarify","unparsed hard/read/foreign request denied");
                    require(studio.submitOrdinaryWholeDraft(t,raw).value("state").toString()=="stale","denied token single use");
                }
                quiet(ep,3);require(jobIds(db)==recognizedJobs&&db.list("chat/"+pid)==recognizedMessages&&
                    db.history(pid)==recognizedHistory&&db.get("documents",pid)==before,"zero writes/posts for unsafe ordinary prompts");
                return 0;
            }
            if(mode=="chat-no-consent"){
                // Chat alone supplies neither visible scope action nor
                // current planner consent for a source-less ordinary root.
                require(studio.send(raw),studio.error());
                const auto noConsent=waitJob(db,recognizedJobs,pid,"");
                wait([&]{return terminal(db.get("jobs",noConsent));},"source-less Chat clarification");
                quiet(ep,3);assertNoWrite(db,pid,noConsent,before,"no implicit current-all native draft from Chat");
                require(db.get("jobs",noConsent).value("status")=="awaiting_input"&&
                    !S::ordinaryMarked(db,db.get("jobs",noConsent)),"Chat clarification lacks ordinary permit");
                require(!submitToken(studio,endpoint).isEmpty(),"explicit action remains available after local clarification");
                studio.discardOrdinaryWholeDraft();quiet(ep,3);
                return 0;
            }
            if(mode=="old-draft"){
                studio.dropTimelineAsset(before.value("assets").toArray().first().toObject().value("id").toString(),0);
                wait([&]{return db.get("documents",pid).value("clips").toArray().size()==1&&!studio.busy();},"real nonempty existing draft");
                const auto oldDraft=db.get("documents",pid);const auto oldHistory=db.history(pid);
                require(studio.prepareOrdinaryWholeSubmission().value("state").toString()=="unavailable","old native draft cannot be replaced");
                quiet(ep,3);require(db.get("documents",pid)==oldDraft&&db.history(pid)==oldHistory&&jobIds(db)==recognizedJobs,
                    "no ordinary recut or extra request");
                return 0;
            }
            const auto token=submitToken(studio,endpoint);
            const auto submitted=studio.submitOrdinaryWholeDraft(token,raw);
            require(submitted.value("state").toString()=="submitted","ordinary native submit");
            const auto jid=submitted.value("jobId").toString();require(!jid.isEmpty(),"actual durable job");
            const auto job=db.get("jobs",jid),owner=db.get("chat/"+pid,job.value("messageId").toString());
            const auto cert=job.value("recognizedCreativeOwner").toObject(),latch=S::ordinaryLatch(job,owner);
            require(job.value("status")=="queued"&&job.value("prompt")==raw&&owner.value("text")==raw&&
                cert.value("mode")=="ordinary_whole_v1"&&cert.value("state")=="native_submitted"&&cert.value("writeAuthority")==true&&
                !cert.contains("delegations")&&cert.value("ownerHash")==ScopeEvidence::promptHash(raw)&&
                S::ordinaryCurrent(db,job,owner)&&!latch.isEmpty()&&job.value("wantsExport")==false&&
                !db.hasRoundEdits(pid,jid)&&ep.models.size()==3,"actual original owner/job/consent and durable reservation before worker");
            require(studio.submitOrdinaryWholeDraft(token,raw).value("state").toString()=="stale","submission token consumed");
            if(mode=="credential-aba"){
                require(studio.saveConnection({{"id","ordinary-planner"},{"apiKey","synthetic-B"}}),studio.error());
                require(studio.saveConnection({{"id","ordinary-planner"},{"apiKey","synthetic-A"}}),studio.error());
            }
            if(mode=="model-aba"){
                require(studio.chooseChatModel("ordinary-planner","other-edit-model"),studio.error());
                require(studio.chooseChatModel("ordinary-planner","edit-model"),studio.error());
            }
            if(mode=="route-aba"){
                studio.setActiveConnectionId("ordinary-vision");studio.setActiveConnectionId("ordinary-planner");
            }
            if(mode=="source-aba"){
                // Synthetic-only exact byte/mtime restoration before pump;
                // native change stamp must invalidate the held-source proof.
                QFile f(middle);const auto mtime=QFileInfo(middle).lastModified();
                require(f.open(QIODevice::ReadWrite),"synthetic source open");
                const auto size=f.size();
                require(f.seek(size)&&f.write("x",1)==1&&f.flush()&&f.resize(size)&&
                    f.setFileTime(mtime,QFileDevice::FileModificationTime),"synthetic byte and mtime restore");
                f.close();
                require(sha(middle)==originalHashes[2],"source ABA exactly restores bytes");
            }
            if(mode=="recognition-drift"){
                // Withdraw current original recognition ownership before
                // any planner request; the completed receipt remains on
                // disk, but cannot be reused as a current valid record.
                const auto rid=db.get("jobs",recognition).value("messageId").toString();
                auto m=db.get("chat/"+pid,rid);
                require(m.value("status")=="done","actual completed recognition owner before drift");
                m["status"]="stopped";db.put("chat/"+pid,rid,m);
            }
            if(mode=="project-aba"){
                peerFinal=exactOpen(studio,db,peer,peerFinal);
                require(db.get("documents",pid)==before,"peer open does not alter current source");
                before=exactOpen(studio,db,pid,before);
            }
            if(mode=="orphan"){
                // Deliberately remove BOTH owner/job consent and planner
                // marker pairs; durable independent latch must still stop
                // any generic fallback (not even a planner POST).
                auto forgedJob=job,forgedOwner=owner;
                for(auto field:{"ordinaryWholeSubmissionConsent","recognizedCreativeOwner","providerWholeScopeAtSend","sourceUnderstandingPlanAtSend"}){
                    forgedJob.remove(field);forgedOwner.remove(field);
                }
                db.transaction([&]{db.put("jobs",jid,forgedJob);db.put("chat/"+pid,owner.value("id").toString(),forgedOwner);});
            }
            if(QStringList{"credential-aba","project-aba","model-aba","route-aba","source-aba","recognition-drift","orphan"}.contains(mode)){
                wait([&]{return terminal(db.get("jobs",jid));},"pre-pump revoked ordinary submission terminal");
                quiet(ep,3);assertNoWrite(db,pid,jid,before,"zero native write after revocation");
                require(db.get("documents",peer)==peerFinal,"peer unchanged except measured native open");
                return 0;
            }
            if(mode=="cold-pending"){
                require(ep.models.size()==3&&!db.hasRoundEdits(pid,jid),"cold pending before first dispatch");
                coldJob=jid;finalDoc=before;finalPosts=3;
            }else{
                wait([&]{return ep.pending||terminal(db.get("jobs",jid));},"actual scalar recognized ordinary planner");
                const auto payload=actualPayload(ep,markers,false);
                auto choice=chooseOrdinary(payload,mode);
                require(ep.models.size()==4,"one planner, no new recognition/interpretation");
                if(mode=="cancel")studio.cancelJob(jid);
                if(mode=="malicious")choice.plan["commands"]=QJsonArray{QJsonObject{{"type","addLibraryAudio"}}};
                if(ep.pending)answer(ep,choice.plan);
                if(mode=="cancel"||mode=="malicious"){
                    wait([&]{return terminal(db.get("jobs",jid));},"actual cancelled/malicious no write");
                    quiet(ep,4);assertNoWrite(db,pid,jid,before,"zero native write after cancellation/unsafe candidate");
                    require(db.get("documents",peer)==peerFinal,"peer unchanged");
                    return 0;
                }
                wait([&]{return ep.pending||terminal(db.get("jobs",jid));},"actual independent reviewer");
                const auto review=actualPayload(ep,markers,true);
                require(review.value("review")!=payload.value("dispatch")&&ep.models.size()==5,"independent review only");
                const auto after=db.get("documents",pid);
                require(db.hasSingleActiveAIRoundEdit(pid,jid)&&after.value("clips").toArray().size()==choice.scenes.size()&&
                    after.value("revision").toInteger()==before.value("revision").toInteger()+1,"one actual native editable draft");
                answer(ep,reviewOrdinary(review,choice,"supported"));
                wait([&]{return terminal(db.get("jobs",jid));},"ordinary native actual terminal");
                const auto finished=db.get("jobs",jid),command=finished.value("commands").toArray().first().toObject();
                const auto step=jid+"/"+command.value("stepId").toString();
                const auto receipt=db.get("wholeStyleWriteReceipts",step),binding=db.get(H::bindingSpace,step),reviewReceipt=db.get(H::reviewSpace,step);
                audit("ordinary-terminal",{{"job",finished},{"document",after},{"receipt",receipt},{"binding",binding},{"review",reviewReceipt},{"posts",ep.models.size()}});
                require(finished.value("status")=="completed"&&finished.value("outcomeVerified")==true&&
                    finished.value("creativeGoalVerified")==false&&finished.value("wantsExport")==false&&studio.exportTasks().isEmpty()&&
                    !receipt.isEmpty()&&!binding.isEmpty()&&!reviewReceipt.isEmpty()&&db.applied(step)&&db.applied("delta/"+pid+"/"+step)&&
                    db.get("documents",peer)==peerFinal&&QStringList{sha(left),sha(right),sha(middle)}==originalHashes,
                    "actual native receipt, independent review, source protection and no auto export/quality claim");
                const auto exportFile=tmp.filePath("explicit-ordinary-test-export.mp4");
                studio.exportTo(QUrl::fromLocalFile(exportFile));
                wait([&]{return QFileInfo(exportFile).size()>0&&!media.exporting();},"explicit separate synthetic AV export");
                verifyOrdinaryExport(exportFile,choice,false);
                studio.undoRound();require(ScopeEvidence::semanticHash(db.get("documents",pid))==ScopeEvidence::semanticHash(before),"native undo exact semantic content");
                studio.redo();require(ScopeEvidence::semanticHash(db.get("documents",pid))==ScopeEvidence::semanticHash(after),"native redo exact semantic content");
                finalDoc=db.get("documents",pid);finalPosts=5;quiet(ep,5);
            }
        }
        {
            MediaEngine media;Studio studio(root,&media);Store db(root);
            finalDoc=exactOpen(studio,db,pid,finalDoc);studio.resumeAfterOpen();
            if(mode=="cold-pending"){
                wait([&]{return terminal(db.get("jobs",coldJob));},"ordinary cold one-shot lease cannot replay");
                assertNoWrite(db,pid,coldJob,finalDoc,"cold reservation cannot mint process-local authority");
            }
            quiet(ep,finalPosts);
            require(db.get("documents",pid)==finalDoc&&db.get("documents",peer)==peerFinal,"cold content retained exactly without replay");
        }
        require(QStringList{sha(left),sha(right),sha(middle)}==originalHashes,"every original source unchanged");
        return 0;
    }catch(const std::exception&e){std::cerr<<e.what()<<"\n";return 1;}
}
