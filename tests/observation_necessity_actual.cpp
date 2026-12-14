// Independent real synthetic media gate. All ASR/OCR observations come
// from the local production decoder; the loopback provider can only select
// rows actually offered by Studio. Never install/download speech models.
#define main prior_chat_main
#include "chat_routing.cpp"
#undef main
#include "core/readevidence.h"
#include "media/speechevidence.h"
#include "media/audiotiming.h"
#include <QPainter>
#include <iostream>

namespace {
bool terminal(const QJsonObject&j){return QStringList{"completed","awaiting_input","failed","cancelled"}.contains(j["status"].toString());}
void spin(const std::function<bool()>&ready,int timeout=180000,std::source_location caller=std::source_location::current()){
    QElapsedTimer timer;timer.start();while(!ready()){
        require(timer.elapsed()<timeout,QString("actual timeout at %1").arg(caller.line()));
        QCoreApplication::processEvents(QEventLoop::AllEvents,10);QThread::msleep(5);}
}
QJsonObject select(const QJsonObject&r){QJsonObject s;for(auto k:{"id","modality","startMs","endMs","literal"})s[k]=r[k];return s;}
QString json(const QJsonObject&o){return QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Compact));}
QString makeWav(const QTemporaryDir&temp){
    const auto raw=temp.filePath("owner-synthetic.aiff"),out=temp.filePath("voice.wav");
#ifdef Q_OS_MACOS
    require(QProcess::execute("/usr/bin/say",{"-v","Samantha","-r","125","-o",raw,"The green bicycle costs eighty dollars."})==0,"synthetic voice fixture failed");
#else
    const auto path=qEnvironmentVariable("ANTCUT_NECESSITY_TEST_WAV");
    require(QFileInfo(path).isFile()&&QFile::copy(path,raw),"explicit synthetic speech fixture required");
#endif
    require(QProcess::execute("ffmpeg",{"-nostdin","-v","error","-y","-i",raw,"-af","apad","-t","5","-ar","16000","-ac","1",out})==0,"synthetic WAV conversion failed");
    return out;
}
QString makeVideo(const QTemporaryDir&temp,QString stem,QString text){
    const auto png=temp.filePath(stem+".png"),png2=temp.filePath(stem+"-changed.png"),out=temp.filePath(stem+".mp4");
    for(int i=0;i<2;++i){
        QImage image(640,360,QImage::Format_RGB32);image.fill(i?QColor("#725040"):QColor("#355277"));
        QPainter p(&image);p.setPen(Qt::white);p.setRenderHint(QPainter::TextAntialiasing);
        p.setFont(QFont("Arial",62,QFont::Bold));p.drawText(image.rect(),Qt::AlignCenter,text);
        // The second actual image changes coarse pixel identity, not just
        // encoder noise. If both OCR strings remain low-confidence they
        // may become only a low-confidence candidate, never confirmation.
        p.fillRect(i?QRect(10,10,180,95):QRect(510,260,110,70),i?Qt::yellow:Qt::white);p.end();
        require(image.save(i?png2:png),"fixture image could not be written");
    }
#ifdef Q_OS_WIN
    const QString encoder="libopenh264";
#else
    const QString encoder="libx264";
#endif
    // The video has an actual audible track; a visual-only inquiry must
    // still not solicit ASR, even though the WAV elsewhere is requested.
    require(QProcess::execute("ffmpeg",{"-nostdin","-v","error","-y","-loop","1","-framerate","25","-i",png,
        "-loop","1","-framerate","25","-i",png2,"-f","lavfi","-i","sine=frequency=363:sample_rate=16000:duration=4",
        "-filter_complex","[0:v]trim=duration=2,setpts=PTS-STARTPTS[v0];[1:v]trim=duration=2,setpts=PTS-STARTPTS[v1];[v0][v1]concat=n=2:v=1:a=0[v]",
        "-map","[v]","-map","2:a:0","-t","4","-threads","1","-c:v",encoder,"-pix_fmt","yuv420p","-c:a","aac",out})==0,"synthetic video failed");
    return out;
}
void run(){
    QTemporaryDir temp;require(temp.isValid(),"isolated fixture dir unavailable");
    const auto capture=qEnvironmentVariable("ANTCUT_NECESSITY_CAPTURE",temp.filePath("diagnostics"));
    Diagnostics::Session diagnostics(capture);
    const auto phaseCount=[&](const QString&job,const QString&asset,const QString&phase){
        int count=0;QDir folder(capture);
        for(const auto&name:folder.entryList({"AntCut-*.log"},QDir::Files)){
            QFile f(folder.filePath(name));if(!f.open(QIODevice::ReadOnly))continue;
            while(!f.atEnd()){
                const auto e=QJsonDocument::fromJson(f.readLine()).object(),d=e["data"].toObject();
                if(e["event"]=="source_audio.phase"&&d["jobId"]==job&&d["assetId"]==asset&&d["phase"]==phase&&d["state"]=="start")++count;
            }
        }return count;
    };
    const auto video=makeVideo(temp,"river","RIVER 24"),unused=makeVideo(temp,"unused","UNUSED 88"),wav=makeWav(temp);
    MediaEngine media;const auto root=temp.filePath("studio");
    Studio studio(root,&media);Store db(root);Endpoint ep;
    require(studio.saveConnection({{"id","obs-loopback"},{"name","independent actual read"},{"kind","api"},{"model","model-alpha"},{"vision",true},{"visionModel","model-alpha"},{"endpoint",ep.url()}}),studio.error());
    studio.newProject("independent observation fixture");studio.importUrls({QUrl::fromLocalFile(video),QUrl::fromLocalFile(wav),QUrl::fromLocalFile(unused)});
    spin([&]{return db.get("documents",studio.projectId())["assets"].toArray().size()==3&&studio.timelineClips().size()>=2;});
    const auto pid=studio.projectId();auto doc=db.get("documents",pid);
    QString vid,aid,uid;QJsonArray placed;
    for(auto v:doc["assets"].toArray()){
        const auto a=v.toObject();
        if(a["name"]=="river.mp4")vid=a["id"].toString();
        else if(a["name"]=="voice.wav")aid=a["id"].toString();
        else if(a["name"]=="unused.mp4")uid=a["id"].toString();
    }
    require(!vid.isEmpty()&&!aid.isEmpty()&&!uid.isEmpty(),"real import did not bind three sources");
    for(auto v:doc["clips"].toArray()){
        auto c=v.toObject();if(c["assetId"]==vid&&c["track"]=="video"){
            c["startMs"]=0;placed.append(c);
        }
    }
    require(placed.size()==1,"fixture placed video missing");
    placed.append(QJsonObject{{"id",newId()},{"track","subtitle"},{"text","EDITOR TEXT ONLY"},{"startMs",0},{"durationMs",4000}});
    doc["clips"]=placed;db.saveDocument(doc);studio.openProject(pid);studio.setActiveConnectionId("obs-loopback");
    const auto originalHash=ScopeEvidence::snapshotHash(db.get("documents",pid));
    const auto send=[&](const QString&prompt,bool provider=true){
        QSet<QString> old;for(auto v:db.list("jobs"))old.insert(v.toObject()["id"].toString());
        require(studio.send(prompt),studio.error());QString id;
        spin([&]{for(auto v:db.list("jobs")){const auto j=v.toObject();if((j["projectId"]==pid||j["timelineRebuildTarget"]==pid)&&j["prompt"]==prompt&&!old.contains(j["id"].toString()))id=j["id"].toString();}return !id.isEmpty();});
        spin([&]{return ep.pending||terminal(db.get("jobs",id));});
        if(provider)require(ep.pending,QString("did not reach single loopback provider: ")+json(db.get("jobs",id)));
        return id;
    };
    const auto checkReadonly=[&](const QString&id){
        spin([&]{return terminal(db.get("jobs",id));});
        require(ScopeEvidence::snapshotHash(db.get("documents",pid))==originalHash,"read-only turn altered durable draft");
        const auto j=db.get("jobs",id);
        require(j["outputPath"].toString().isEmpty(),"read-only turn exported media");
        return j;
    };
    const auto answer=[&](QJsonArray selections){
        ep.answer(0,0,json(QJsonObject{{"reply","invented answer ignored"},{"commands",QJsonArray{}},{"readOnlyDisposition","answer"},{"readEvidenceSelections",selections}}));
    };
    auto id=send("第一段视频画面写了什么，素材库里的voice.wav原话是什么，两者一致吗？");
    const auto plan=ep.lastPlan,projection=plan["readEvidence"].toObject();
    require(ep.imageCount==0&&projection["modes"].toObject()["strict"].toBool()&&
        projection["modes"].toObject()["crossSources"].toBool()&&ep.lastInstruction.contains("各自已绑定原片")&&plan["analysis"].toArray().isEmpty()&&
        !plan["project"].toObject().contains("clips"),"provider did not receive minimal read evidence projection");
    const auto payload=json(plan);
    for(auto forbidden:QStringList{"EDITOR TEXT ONLY","UNUSED 88","sourceDigest","recordHash","observedFrameSha256","timelineWindows","assetModes","sourceRanges","audioReceipt"})
        require(!payload.contains(forbidden),"private/irrelevant information in provider projection: "+forbidden);
    QJsonArray selections;
    QJsonObject visual,speech;
    for(auto v:projection["observations"].toArray()){
        const auto r=v.toObject();
        if(r["modality"].toString().startsWith("visual")&&r["literal"].toString().contains("RIVER",Qt::CaseInsensitive)&&visual.isEmpty())visual=r;
        if(r["modality"]=="speech_transcript"&&speech.isEmpty())speech=r;
    }
    if(visual.isEmpty()||speech.isEmpty()){
        std::cerr<<"PROJECTED_ACTUAL_FAILURE "<<json(projection).toStdString()<<"\n";
        const auto active=db.get("jobs",id);
        for(auto row:active["analysis"].toArray()){
            const auto ref=row.toObject();
            std::cerr<<"PERSISTED_ACTUAL_FAILURE "<<json(db.get(SourceAnalysis::dataSpace,ref["ref"].toString())).toStdString()<<"\n";
        }
    }
    require(!visual.isEmpty()&&!speech.isEmpty(),"actual local OCR and actual WAV ASR must exist; not a stub");
    selections.append(select(visual));selections.append(select(speech));answer(selections);
    auto job=checkReadonly(id);require(job["status"]=="completed"||job["status"]=="awaiting_input",json(job));
    if(visual["modality"]=="visual_low"){
        require(visual["uncertain"].toBool()&&visual["distinctFrameCount"].toInt()>=2&&job["status"]=="awaiting_input"&&
            job["reply"].toString().contains("低置信"),"Actual low-confidence candidate elevated to confirmed text");
    }
    const auto records=job["analysis"].toArray();require(records.size()==2,"unrelated source accessed");
    bool cacheable=false;
    for(auto v:records){
        const auto ref=v.toObject(),data=db.get(SourceAnalysis::dataSpace,ref["ref"].toString());
        const auto asset=ref["assetId"].toString();const auto audio=data["audio"].toObject();
        require(asset!=uid,"unplaced unrelated asset decoded");
        if(asset==vid)require(ref["activityFrames"].toInt()>0&&data["segments"].toArray().size()>0&&audio.isEmpty()&&
            data["readScopedLocalVisual"].toBool(),"video-only source actually sent to ASR");
        else if(asset==aid){
            require(ref["activityFrames"].toInt()==0&&data["segments"].toArray().isEmpty()&&
                data["readSpeechOnly"].toBool()&&SpeechEvidence::current(audio)&&!audio["speech"].toArray().isEmpty(),
                "WAV routed to frame worker or caption metadata used instead of real ASR");
            if(AudioTiming::sourceEvidenceCacheEnabled()){
                require(AudioTiming::sourceEvidenceReceiptCurrent(ref["audioReceipt"].toObject(),audio,ref["path"].toString(),
                    ref["sourceRanges"].toArray(),ref["contentId"].toString(),ref["signature"].toString()),"actual audio cache receipt missing");
                cacheable=ref["audioReceipt"].toObject()["cacheable"].toBool();
            }
        }
        else require(false,"unexpected source identity");
    }
    require(phaseCount(id,vid,"primary")==0&&phaseCount(id,uid,"primary")==0&&phaseCount(id,aid,"primary")>0,
        "actual local ASR phase performed on wrong/unrequested original");
    std::cerr<<"OBSERVATION_ACTUAL phase primary="<<phaseCount(id,aid,"primary")<<" visualPrimary="<<phaseCount(id,vid,"primary")<<" cacheable="<<cacheable<<"\n";
    require(job["reply"].toString().contains(visual["literal"].toString())&&
        job["reply"].toString().contains(speech["literal"].toString())&&!job["reply"].toString().contains("invented"),
        "actual host answer lost its source-bounded selected literals");
    std::cerr<<"OBSERVATION_ACTUAL mixed source route: "<<json(job["readEvidenceScope"].toObject()).toStdString()<<"\n";
    // Repeat the audio inquiry; while the provider holds a genuine row, mutate
    // the real WAV without changing its size. Its old row must not be published.
    id=send("素材库里的voice.wav原话是什么？");
    const auto observations=ep.lastPlan["readEvidence"].toObject()["observations"].toArray();
    require(!observations.isEmpty(),"repeat actual speech selection missing");
    if(AudioTiming::sourceEvidenceCacheEnabled()&&cacheable){
        const auto refs=db.get("jobs",id)["analysis"].toArray();
        require(refs.size()==1&&refs.first().toObject()["audioCacheHit"].toBool()&&phaseCount(id,aid,"cache_hit")==1&&phaseCount(id,aid,"primary")==0,
            "same-source/range/model repeat did not use actual proved cached audio");
    }
    std::cerr<<"OBSERVATION_ACTUAL warm primary="<<phaseCount(id,aid,"primary")<<" cacheHit="<<phaseCount(id,aid,"cache_hit")<<"\n";
    QFile original(wav);require(original.open(QIODevice::ReadWrite),"cannot mutate isolated test WAV");
    const auto size=original.size();require(size>1000&&original.seek(128),"invalid actual WAV");
    char b=0;require(original.read(&b,1)==1&&original.seek(128),"actual WAV byte read");
    b=char(b^1);require(original.write(&b,1)==1&&original.flush()&&original.size()==size,"test WAV mutation failed");original.close();
    answer({select(observations.first().toObject())});job=checkReadonly(id);
    require(job["status"]=="failed"||job["status"]=="awaiting_input","changed WAV received stale answer: "+json(job));
    require(!job["reply"].toString().contains(observations.first().toObject()["literal"].toString()),"stale evidence literal published");
    // Cancellation while a real provider answer is pending stays terminal and
    // cannot be resurrected into a result or timeline mutation.
    id=send("第一段视频画面文字内容是什么？");
    studio.cancelJob(id);ep.pending=nullptr;job=checkReadonly(id);
    require(job["status"]=="cancelled","cancelled actual read did not remain cancelled");
    std::cout<<"OBSERVATION_NECESSITY_ACTUAL mixed/local/projection/current SHA/cancellation passed\n";
}
}
int main(int argc,char**argv){
    QGuiApplication app(argc,argv);app.setQuitOnLastWindowClosed(false);
    qputenv("ANTCUT_READ_EVIDENCE_SELECTION_ENABLE","1");qputenv("ANTCUT_OBSERVATION_NECESSITY_ENABLE","1");
    qputenv("ANTCUT_CREATIVE_DRAFT_ENABLE","1");qputenv("ANTCUT_SOURCE_AUDIO_PHASE_ENABLE","1");
    if(!QFileInfo(qEnvironmentVariable("ANT_WHISPER_CLI")).isExecutable()||
        !QFileInfo(qEnvironmentVariable("ANT_SOURCE_WHISPER_MODEL",qEnvironmentVariable("ANT_WHISPER_MODEL"))).isFile()){
        std::cerr<<"actual ASR runtime unavailable; not replaced with stubs\n";return 77;
    }
#ifndef Q_OS_MACOS
    if(!QFileInfo(qEnvironmentVariable("ANTCUT_NECESSITY_TEST_WAV")).isFile())return 77;
#endif
    try{run();return 0;}catch(const std::exception&e){std::cerr<<"OBSERVATION_ACTUAL failure: "<<e.what()<<"\n";return 1;}
}
