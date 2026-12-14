// Synthetic AV only. Real Studio::send, local vision/recognition, loopback-only
// candidate, actual SQLite publication/undo/redo and MediaEngine export.
// Set ANTCUT_SPEECH_SYNTH_OUT to an empty temporary directory.
#define main original_suite_entry
#include "chat_routing.cpp"
#undef main
#include "creativeauthority.h"
#include "scopeevidence.h"
#include <QCryptographicHash>
#include <QDir>
#include <QFileInfo>
#include <QTemporaryDir>
#include <iostream>
namespace {
void until(const std::function<bool()>&f,int maximum=180000,std::source_location where=std::source_location::current()){
    QElapsedTimer t;t.start();while(!f()){require(t.elapsed()<maximum,QString("timeout line %1").arg(where.line()));QCoreApplication::processEvents(QEventLoop::AllEvents,20);QThread::msleep(5);}
}
bool terminalSpeech(const QJsonObject&j){return QStringList{"completed","failed","cancelled","paused","awaiting_input"}.contains(j["status"].toString());}
QString hashSpeech(const QString&p){QFile f(p);require(f.open(QIODevice::ReadOnly),"source open");QCryptographicHash h(QCryptographicHash::Sha256);require(h.addData(&f),"sha");return QString::fromLatin1(h.result().toHex());}
}
int main(int argc,char**argv){
    QGuiApplication app(argc,argv);app.setQuitOnLastWindowClosed(false);
    if(!QFileInfo(qEnvironmentVariable("ANT_WHISPER_CLI")).isExecutable()||
       !QFileInfo(qEnvironmentVariable("ANT_SOURCE_WHISPER_MODEL")).isFile()||
       !QFileInfo(qEnvironmentVariable("ANT_WHISPER_MODEL")).isFile()){
        std::cerr<<"actual pinned ASR runtime required; no substitution\n";return 77;
    }
#ifdef Q_OS_WIN
    if(qEnvironmentVariable("ANTCUT_SPEECH_SYNTH_INPUT_DIR").isEmpty())return 77;
#endif
    QTemporaryDir standaloneOut;
    try{
        const QString out=qEnvironmentVariable("ANTCUT_SPEECH_SYNTH_OUT",standaloneOut.path());require(!out.isEmpty()&&QDir(out).exists()&&QDir(out).entryList(QDir::AllEntries|QDir::NoDotAndDotDot).isEmpty(),"use new empty synthetic directory");
        require(qEnvironmentVariable("ANTCUT_CREATIVE_SPEECH_COVERAGE_ENABLE")=="1"&&CreativeAuthority::enabled(),"enable both pilot gates");
        const QStringList words{"红色纸船，售价八元。","蓝色风车，十一元。"},colors{"0x9b4844","0x395b81"};
        QStringList paths,hashes;
        const auto inputs=qEnvironmentVariable("ANTCUT_SPEECH_SYNTH_INPUT_DIR");
        const QStringList knownWav{"d07f8dda52109a84fc2ced6f2019e266adaf41335c0dea942e5df0d8040ffd27",
            "69d09b293e0cc7ff196bef2fef73c7ac9b5f6acaf20afdfbc322bd4405844739"};
#ifdef Q_OS_WIN
        require(!inputs.isEmpty(),"Windows requires the sealed synthetic WAV fixture directory");
        const QString encoder="libopenh264";
#else
        const QString encoder="libx264";
#endif
        for(int i=0;i<words.size();++i){
            const auto path=QDir(out).filePath(QString("take-%1.mov").arg(i));auto track=QDir(out).filePath(QString("local-%1.aiff").arg(i));
            if(!inputs.isEmpty()){
                track=QDir(inputs).filePath(QString("spoken-%1.wav").arg(i));
                require(hashSpeech(track)==knownWav[i],"sealed synthetic WAV sha256 mismatch");
            }else{
#ifdef Q_OS_MACOS
                require(QProcess::execute("/usr/bin/say",{"-v","Tingting","-r","225","-o",track,words.at(i)})==0,"local system voice unavailable");
#else
                throw std::runtime_error("supply the sealed synthetic WAV directory");
#endif
            }
            require(QProcess::execute("ffmpeg",{"-nostdin","-v","error","-threads","1","-f","lavfi","-i",
                QString("color=c=%1:s=320x180:r=25:d=8,drawbox=x=24:y=35:w=130:h=80:color=white@0.7:t=5").arg(colors[i]),
                "-i",track,"-af","aresample=48000,adelay=240,apad=whole_dur=8","-t","8","-c:v",encoder,"-threads","1","-pix_fmt","yuv420p","-c:a","pcm_s16le",path})==0,"synthetic media");
            paths<<path;hashes<<hashSpeech(path);
        }
        QTemporaryDir privateStore;require(privateStore.isValid(),"store");
        MediaEngine media;Studio studio(privateStore.path(),&media);Store db(privateStore.path());Endpoint ep;
        require(studio.saveConnection({{"id","speech-loopback"},{"name","isolated"},{"kind","api"},{"model","model-alpha"},{"vision",false},{"endpoint",ep.url()}}),studio.error());
        studio.newProject("临时原声验证");QVariantList urls;for(const auto&p:paths)urls<<QUrl::fromLocalFile(p);
        studio.importUrls(urls);until([&]{return studio.timelineClips().size()==2;});
        auto seed=db.get("documents",studio.project()["id"].toString());seed["width"]=320;seed["height"]=180;seed["fps"]=25;seed["fpsAutomatic"]=false;seed["formatManual"]=true;
        seed["clips"]=QJsonArray{};
        const QStringList requests{
            "将素材剪成一条8秒短片，保留完整原话，原声音量和音色保持不变，不加配乐，不要导出",
            "将素材剪成一条8秒短片，保留完整发言，原声音量不变，不加配乐，不要导出",
            "将素材剪成一条8秒短片，整段原片的声音全量不剪，不加配乐，不要导出"};
        for(int i=0;i<requests.size();++i){
            auto start=seed;start["id"]=newId();start["revision"]=0;db.saveDocument(start);const auto pid=start["id"].toString();
            studio.openProject(pid);studio.setActiveConnectionId("speech-loopback");const auto prompt=requests[i];require(studio.send(prompt),studio.error());
            QString jid;until([&]{for(auto v:db.list("jobs")){const auto j=v.toObject();if(j["scope"]==pid&&j["prompt"]==prompt){jid=j["id"].toString();break;}}return !jid.isEmpty();});
            const auto job=[&]{return db.get("jobs",jid);};until([&]{return ep.pending||terminalSpeech(job());});
            const auto base=db.get("creativeIntentBases",jid);std::cerr<<"case "<<i<<" prepared "<<job()["stage"].toString().toStdString()<<" "<<job()["error"].toString().toStdString()<<"\n";
            require(ep.pending&&ep.lastPlan["creativeAuthority"].toBool()&&ep.lastPlan["sourceStudy"].toBool(),"local plan route");
            if(i==0){
                const auto a=job()["analysis"].toArray();require(a.size()==2,"two real decoded assets");QJsonArray report;
                for(auto v:a){
                    const auto r=v.toObject();const auto d=db.get(SourceAnalysis::dataSpace,r["ref"].toString()),audio=d["audio"].toObject();
                    require(d["segments"].toArray().size()>0&&audio["status"]=="transcribed"&&audio["longComparisonWindows"].toInt()>0,"real visual/source ASR and comparison needed");
                    bool compared=false;for(auto c:audio["speech"].toArray())compared|=c.toObject()["origin"]=="local_asr"&&
                        QStringList{"models_agree_not_verified","needs_review"}.contains(c.toObject()["verificationStatus"].toString());
                    require(compared,"comparison output missing");
                    report.append(QJsonObject{{"assetId",r["assetId"]},{"inputSha256",r["contentId"]},{"sourceRanges",r["sourceRanges"]},
                        {"frames",d["segments"].toArray().size()},{"speech",audio["speech"]},{"reviewCandidates",audio["reviewCandidates"]},{"comparisons",audio["longComparisonWindows"]}});
                }
                QFile f(QDir(out).filePath("native-synthetic-study.json"));require(f.open(QIODevice::WriteOnly),"save proof");f.write(QJsonDocument(report).toJson());
            }
            const auto first=i==1?1250:4000,second=8000-first;
            const QJsonArray parts{QJsonObject{{"assetId","A1"},{"inMs",0},{"durationMs",first}},
                QJsonObject{{"assetId","A2"},{"inMs",0},{"durationMs",second}}};
            const auto reply=[&](QJsonObject obj){ep.answer(5,0,QString::fromUtf8(QJsonDocument(obj).toJson(QJsonDocument::Compact)));};
            reply({{"reply","按原话编排"},{"commands",QJsonArray{QJsonObject{{"type","assembleVideo"},{"segments",parts}}}}});
            int turns=0;until([&]{if(terminalSpeech(job()))return true;if(ep.pending){require(++turns<7,"planner loop");
                reply({{"reply","检查原声"},{"commands",QJsonArray{}},{"completionCheck",QJsonObject{{"status","passed"},{"summary","已核对"}}}});}return false;});
            const auto before=ScopeEvidence::snapshotHash(start);const auto result=db.get("documents",pid),j=job(),receipt=db.get("creativePublicationReceipts",jid);
            std::cerr<<"case "<<i<<" status="<<j["status"].toString().toStdString()<<" reason="<<j["error"].toString().toStdString()<<"\n";
            if(i==0){
                require(j["status"]=="completed"&&result["revision"].toInteger()==start["revision"].toInteger()+1&&Edit::filmEnd(result)==8000&&
                    receipt["beforeHash"]==before&&receipt["speechContractHash"].toString().size()==64&&receipt["sourceProof"].toObject().size()==2&&db.applied("creative/publish/"+jid),"positive native atomic publication failed");
                const auto clips=result["clips"].toArray();require(clips.size()==2&&clips[0].toObject()["durationMs"]==4000&&clips[1].toObject()["durationMs"]==4000,"source geometry changed");
                studio.undoRound();require(db.get("documents",pid)["clips"]==start["clips"],"undo round");
                studio.redo();require(db.get("documents",pid)["clips"]==result["clips"],"native redo");
                const auto path=QDir(out).filePath("actual-native.mp4");studio.exportTo(QUrl::fromLocalFile(path));
                until([&]{for(auto e:db.list("exports"))if(e.toObject()["path"]==path&&e.toObject()["status"]=="completed")return QFileInfo(path).size()>0;return false;});
            }else{
                require((j["status"]=="failed"||j["status"]=="awaiting_input")&&ScopeEvidence::snapshotHash(result)==before&&
                    !db.applied("creative/publish/"+jid)&&receipt.isEmpty(),"failed protection changed visible draft");
            }
        }
        for(int i=0;i<paths.size();++i)require(hashSpeech(paths[i])==hashes[i],"native workflow modified raw source");
        std::cout<<"PASS native 8s multi-source and two atomic negative controls, actual local dual ASR/visual, undo/redo. Independently run waveform check.\n";return 0;
    }catch(const std::exception &e){std::cerr<<e.what()<<"\n";return 1;}
}
