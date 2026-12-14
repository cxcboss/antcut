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
#include <QCryptographicHash>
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
    // A pinned portable source is the exact WAV from the independent Mac
    // run, not a different re-synthesized voice on a future Windows host.
    const auto portable=qEnvironmentVariable("ANTCUT_NAMED_SOURCE_WAV");
    if(!portable.isEmpty()){
        const auto sha=qEnvironmentVariable("ANTCUT_NAMED_SOURCE_WAV_SHA256");
        QFile input(portable);require(sha.size()==64&&input.open(QIODevice::ReadOnly),"portable pinned WAV unavailable");
        require(QString::fromLatin1(QCryptographicHash::hash(input.readAll(),QCryptographicHash::Sha256).toHex())==sha,"portable WAV SHA mismatch");
        input.close();require(QFile::copy(portable,out),"portable WAV copy failed");return out;
    }
#ifdef Q_OS_MACOS
    require(QProcess::execute("/usr/bin/say",{"-v","Samantha","-r","125","-o",raw,"The silver lantern hangs beside the wooden gate."})==0,"synthetic voice fixture failed");
#else
    require(false,"pinned portable synthetic WAV required");
#endif
    require(QProcess::execute("ffmpeg",{"-nostdin","-v","error","-y","-i",raw,"-af","apad","-t","5","-ar","16000","-ac","1",out})==0,"synthetic WAV conversion failed");
    const auto archive=qEnvironmentVariable("ANTCUT_NAMED_SOURCE_ARCHIVE");
    if(!archive.isEmpty()){
        QDir().mkpath(archive);const auto destination=QDir(archive).filePath("named-source-voice.wav");
        require(!QFileInfo::exists(destination)&&QFile::copy(out,destination),"cannot preserve exact synthetic WAV");
        QFile bytes(destination);require(bytes.open(QIODevice::ReadOnly),"cannot hash archived WAV");
        const auto contents=bytes.readAll();std::cout<<"NAMED_SOURCE_WAV bytes="<<contents.size()<<" sha256="<<QCryptographicHash::hash(contents,QCryptographicHash::Sha256).toHex().constData()<<"\n";
    }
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
    const auto video=makeVideo(temp,"river","MINT 63"),unused=makeVideo(temp,"unused","SECRET 74"),wav=makeWav(temp);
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
            c["startMs"]=0;c["text"]="独立P48";c["inMs"]=1000;c["durationMs"]=2000;c["sourceDurationMs"]=2000;placed.append(c);
        }
    }
    require(placed.size()==1,"fixture placed video missing");
    placed.append(QJsonObject{{"id",newId()},{"track","subtitle"},{"text","EDITOR TEXT ONLY"},{"startMs",0},{"durationMs",4000}});
    doc["clips"]=placed;db.saveDocument(doc);studio.openProject(pid);studio.setActiveConnectionId("obs-loopback");
    const auto send=[&](const QString&prompt,bool provider=true){
        QSet<QString> old;for(auto v:db.list("jobs"))old.insert(v.toObject()["id"].toString());
        require(studio.send(prompt),studio.error());QString id;
        spin([&]{for(auto v:db.list("jobs")){const auto j=v.toObject();if((j["projectId"]==pid||j["timelineRebuildTarget"]==pid)&&j["prompt"]==prompt&&!old.contains(j["id"].toString()))id=j["id"].toString();}return !id.isEmpty();});
        spin([&]{return ep.pending||terminal(db.get("jobs",id));});
        if(provider)require(ep.pending,QString("did not reach single loopback provider: ")+json(db.get("jobs",id)));
        return id;
    };
    const auto answer=[&](QJsonArray selections){
        ep.answer(0,0,json(QJsonObject{{"reply","invented answer ignored"},{"commands",QJsonArray{}},{"readOnlyDisposition","answer"},{"readEvidenceSelections",selections}}));
    };
    // Rename imported visible labels without changing their backing media;
    // retain only the first video on timeline but grant its whole source
    // through bin syntax. Other sources must not be read incidentally.
    auto assets=doc["assets"].toArray();
    for(qsizetype i=0;i<assets.size();++i){
        auto a=assets.at(i).toObject();
        a["name"]=a["id"]==vid?"原片48":a["id"]==aid?"素材19":"XZ813";
        assets[i]=a;
    }
    doc["assets"]=assets;db.saveDocument(doc);studio.openProject(pid);
    const auto hash=ScopeEvidence::snapshotHash(db.get("documents",pid));
    const auto read=[&](const QString&prompt,const QString&asset,bool speech){
        const auto id=send(prompt,false);const auto jobBefore=db.get("jobs",id);
        require(jobBefore["readEvidenceScope"].toObject()["ranges"].toObject().keys()==QStringList{asset},"actual scope not exact named original: "+json(jobBefore));
        if(ep.pending){
            const auto projection=ep.lastPlan["readEvidence"].toObject();
            require(!json(projection).contains("SECRET 74"),"unrelated visual source disclosed");
            QJsonArray selections;
            for(auto value:projection["observations"].toArray()){
                const auto row=value.toObject();
                if(row["modality"].toString().startsWith(speech?"speech":"visual")){
                    selections.append(select(row));break;
                }
            }
            if(speech)require(!selections.isEmpty(),"actual source speech absent");
            answer(selections);
        }
        spin([&]{return terminal(db.get("jobs",id));});
        auto job=db.get("jobs",id);
        require(ScopeEvidence::snapshotHash(db.get("documents",pid))==hash&&job["outputPath"].toString().isEmpty(),"read-only document changed");
        const auto records=job["analysis"].toArray();
        require(records.size()==1,"actual read decoded another source: "+json(job));
        const auto ref=records.first().toObject(),data=db.get(SourceAnalysis::dataSpace,ref["ref"].toString());
        require(ref["assetId"]==asset&&ref["sourceRanges"]==jobBefore["readEvidenceScope"].toObject()["ranges"].toObject()[asset],"record/source ranges mismatch");
        if(speech){
            require(data["readSpeechOnly"].toBool()&&SpeechEvidence::current(data["audio"].toObject())&&
                !data["audio"].toObject()["speech"].toArray().isEmpty()&&ref["activityFrames"].toInt()==0&&data["segments"].toArray().isEmpty(),"real WAV ASR only failed");
            require(phaseCount(id,asset,"primary")>0,"actual primary speech phase missing");
            require(job["reply"].toString().contains("silver",Qt::CaseInsensitive)||job["reply"].toString().contains("lantern",Qt::CaseInsensitive),"reply omitted real utterance");
        }else{
            require(data["readScopedLocalVisual"].toBool()&&data["audio"].toObject().isEmpty()&&
                phaseCount(id,asset,"primary")==0,"visual-only decoded sound");
            require(job["reply"].toString().contains("MINT",Qt::CaseInsensitive)||job["status"]=="awaiting_input","OCR uncertainty was not honored");
        }
        for(const auto&other:{vid,aid,uid})if(other!=asset)require(phaseCount(id,other,"primary")==0,"unrequested ASR");
    };
    read("素材19里面的说话人提到灯笼挂在哪里？只返回听到的原话，不要修改草稿。",aid,true);
    read("原片48里的开头2秒牌子上写着什么？",vid,false);
    std::cout<<"NAMED_SOURCE_SEMANTICS_ACTUAL local/source-only passed\n";
}
}
int main(int argc,char**argv){
    QGuiApplication app(argc,argv);app.setQuitOnLastWindowClosed(false);
    for(const auto*flag:{"ANTCUT_READ_EVIDENCE_SELECTION_ENABLE","ANTCUT_OBSERVATION_NECESSITY_ENABLE","ANTCUT_CREATIVE_DRAFT_ENABLE","ANTCUT_TYPED_INTENT_ENABLE","ANTCUT_STRUCTURED_INTENT_ENABLE","ANTCUT_OWNER_ROUTE_ENABLE","ANTCUT_CLAUSE_AUTHORITY_ENABLE","ANTCUT_SOURCE_AUDIO_CACHE_ENABLE"})qunsetenv(flag);
    // Diagnostics only, does not change authorization or evidence selection.
    qputenv("ANTCUT_SOURCE_AUDIO_PHASE_ENABLE","1");
    if(!QFileInfo(qEnvironmentVariable("ANT_WHISPER_CLI")).isExecutable()||
        !QFileInfo(qEnvironmentVariable("ANT_SOURCE_WHISPER_MODEL",qEnvironmentVariable("ANT_WHISPER_MODEL"))).isFile()){
        std::cerr<<"actual ASR runtime unavailable; not replaced with stubs\n";return 77;
    }
#ifndef Q_OS_MACOS
    if(!QFileInfo(qEnvironmentVariable("ANTCUT_NAMED_SOURCE_WAV")).isFile()||qEnvironmentVariable("ANTCUT_NAMED_SOURCE_WAV_SHA256").size()!=64)return 77;
#endif
    try{run();return 0;}catch(const std::exception&e){std::cerr<<"OBSERVATION_ACTUAL failure: "<<e.what()<<"\n";return 1;}
}
