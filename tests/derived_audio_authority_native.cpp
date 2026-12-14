#define main original_chat_flow
#include "chat_routing.cpp"
#undef main
#include "derivedaudioauthority.h"
#include "creativeauthority.h"
#include "core/edits.h"
#include <QCryptographicHash>
#include <QtEndian>
#include <cmath>
#include <array>
#include <iostream>
namespace{
QString digestFile(const QString&p){QFile f(p);require(f.open(QIODevice::ReadOnly),"source open");QCryptographicHash h(QCryptographicHash::Sha256);require(h.addData(&f),"hash source");return QString::fromLatin1(h.result().toHex());}
bool terminalAudio(const QJsonObject&j){return QStringList{"completed","failed","awaiting_input","cancelled","paused"}.contains(j["status"].toString());}
void waitFor(const std::function<bool()>&condition,int ms=75000,std::source_location where=std::source_location::current()){
 QElapsedTimer t;t.start();while(!condition()){require(t.elapsed()<ms,QString("timeout line %1").arg(where.line()));QCoreApplication::processEvents(QEventLoop::AllEvents,20);QThread::msleep(4);}
}
QString jsonAudio(const QJsonObject&o){return QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Compact));}
constexpr int pcmRate=48000;
constexpr double pi=3.14159265358979323846;
constexpr std::array<int,5> frequencies{311,541,683,821,907};
QList<double> decodeAudio(const QString&path){
    QProcess decoder;
    decoder.start("ffmpeg",{"-nostdin","-v","error","-i",path,"-map","0:a:0","-ac","1","-ar",QString::number(pcmRate),"-f","s16le","pipe:1"});
    require(decoder.waitForFinished(30000)&&decoder.exitStatus()==QProcess::NormalExit&&decoder.exitCode()==0,"protected MP4 PCM decode");
    auto pcm=decoder.readAllStandardOutput();
    require(pcm.size()%2==0&&pcm.size()>=2*pcmRate*4,"protected MP4 PCM absent");
    QList<double> samples;samples.reserve(pcm.size()/2);
    for(qsizetype k=0;k<pcm.size()/2;++k)samples<<qFromLittleEndian<qint16>(pcm.constData()+2*k)/32768.;
    return samples;
}
struct Spectrum {
    std::array<double,5> amplitude{};
    double unexplainedRms=0;
};
Spectrum measureTones(const QList<double>&samples,int startMs,int durationMs){
    // Windowed phase-independent demodulation. Integer-Hz fixtures and fixed
    // windows make leakage negligible. Exclude known tones only (not 907 Hz)
    // from residual AC energy, so added content is not silently accounted for.
    const int start=startMs*pcmRate/1000,n=durationMs*pcmRate/1000;
    require(start+n<=samples.size(),"PCM measurement exceeds export");
    std::array<double,5> re{},im{};double weights=0,dc=0;
    for(int k=0;k<n;++k){
        const double w=0.5-0.5*std::cos(2*pi*k/(n-1)),x=samples[start+k];
        weights+=w;dc+=w*x;
        for(size_t i=0;i<frequencies.size();++i){
            const double phase=2*pi*frequencies[i]*k/pcmRate;
            re[i]+=w*x*std::cos(phase);im[i]+=w*x*std::sin(phase);
        }
    }
    Spectrum result;dc/=weights;
    for(size_t i=0;i<frequencies.size();++i){
        re[i]*=2/weights;im[i]*=2/weights;result.amplitude[i]=std::hypot(re[i],im[i]);
    }
    double energy=0;
    for(int k=0;k<n;++k){
        const double w=0.5-0.5*std::cos(2*pi*k/(n-1));
        double r=samples[start+k]-dc;
        for(size_t i=0;i<4;++i){
            const double phase=2*pi*frequencies[i]*k/pcmRate;
            r-=re[i]*std::cos(phase)+im[i]*std::sin(phase);
        }
        energy+=w*r*r;
    }
    result.unexplainedRms=std::sqrt(energy/weights);
    return result;
}
void captureLocalAudio(const QString&pre,const QString&post,const QString&artifactDir,
                       const QStringList&paths,const QStringList&digests){
    const auto before=decodeAudio(pre),after=decodeAudio(post);
    bool passed=before.size()==after.size()&&std::abs(before.size()-4*pcmRate)<=1024;
    QJsonArray windows;
    struct Window { int startMs,durationMs;bool voice,effect; };
    // The main interior window has all four real sources; other windows
    // independently verify location boundaries and untouched peers where
    // the existing effect/voice do not play. The target spans the film.
    for(const auto w:std::array<Window,4>{{
        {50,250,false,false},{800,1000,true,true},
        {2500,500,true,false},{3350,500,false,false}
    }}){
        const auto b=measureTones(before,w.startMs,w.durationMs),a=measureTones(after,w.startMs,w.durationMs);
        QJsonArray tones;
        const std::array<bool,5> active{true,w.voice,w.effect,true,false};
        for(size_t i=0;i<frequencies.size();++i){
            const auto expected=i==0?.6:1.;
            // Absolute floor prevents an absent peer from passing by a ratio
            // of codec leakage; absent roles/907 Hz must remain negligible.
            const auto ratio=b.amplitude[i]>0?a.amplitude[i]/b.amplitude[i]:0.;
            const bool ok=active[i]?(b.amplitude[i]>.004&&std::abs(ratio-expected)<=(i==0?.05:.03)):
                (b.amplitude[i]<.002&&a.amplitude[i]<.002);
            tones.append(QJsonObject{{"hz",frequencies[i]},{"active",active[i]},{"before",b.amplitude[i]},
                {"after",a.amplitude[i]},{"ratio",active[i]?QJsonValue(ratio):QJsonValue(QJsonValue::Null)},{"passed",ok}});
            passed&=ok;
        }
        // Bound newly introduced off-tone content relative to the baseline
        // and absolutely. This is a finite noise-floor test, not a claim of
        // exactly bit-identical AAC samples or absolute zero unknown content.
        const bool noiseOk=a.unexplainedRms<.008&&a.unexplainedRms<=b.unexplainedRms+.0025;
        passed&=noiseOk;
        windows.append(QJsonObject{{"startMs",w.startMs},{"durationMs",w.durationMs},{"tones",tones},
            {"beforeUnexplainedRms",b.unexplainedRms},{"afterUnexplainedRms",a.unexplainedRms},{"noisePassed",noiseOk}});
    }
    QJsonArray sources;
    for(int i=0;i<paths.size();++i){
        const auto current=digestFile(paths[i]);passed&=digests[i]==current;
        sources.append(QJsonObject{{"file",QFileInfo(paths[i]).fileName()},{"beforeSha256",digests[i]},{"afterSha256",current}});
    }
    const QJsonObject metrics{{"sampleRate",pcmRate},{"samplesBefore",before.size()},{"samplesAfter",after.size()},
        {"volumeTarget",.6},{"targetTolerance",.05},{"peerTolerance",.03},{"absentToneLimit",.002},
        {"unexplainedRmsLimit",.008},{"unexplainedRmsIncreaseLimit",.0025},{"windows",windows},{"sourceBytes",sources},
        {"beforeMp4Sha256",digestFile(pre)},{"afterMp4Sha256",digestFile(post)},{"passed",passed}};
    std::cerr<<"LOCAL_PCM "<<jsonAudio(metrics).toStdString()<<"\n";
    if(!artifactDir.isEmpty()){
        QDir out(artifactDir);
        require(out.exists()&&out.entryList(QDir::AllEntries|QDir::NoDotAndDotDot|QDir::Hidden|QDir::System).isEmpty(),"local PCM artifact directory must exist and be empty");
        require(QFile::copy(pre,out.filePath("local-before.mp4"))&&QFile::copy(post,out.filePath("local-after.mp4")),"copy local audio exports");
        QFile f(out.filePath("local-pcm-metrics.json"));require(f.open(QIODevice::WriteOnly|QIODevice::NewOnly),"create PCM metrics");
        const auto data=QJsonDocument(metrics).toJson(QJsonDocument::Indented);
        require(f.write(data)==data.size()&&f.flush(),"write PCM metrics");
    }
    require(passed,"protected local-volume physical PCM gain/role/no-novel-energy/source proof");
}
}
int main(int argc,char**argv){
 QGuiApplication app(argc,argv);app.setQuitOnLastWindowClosed(false);
 try{
    QTemporaryDir temp;require(temp.isValid(),"tmp");const auto root=temp.filePath("db");QDir().mkpath(root+"/audio-library");
    const QString cacheId="a1b2c3d4-2345-4678-8123-aabbccddeeff",music=root+"/audio-library/"+cacheId+".mp3";
    const auto video=temp.filePath("original.mov"),silent=temp.filePath("silent.mov"),voice=temp.filePath("voice.wav"),effect=temp.filePath("effect.wav"),importedBed=temp.filePath("RiverImport.wav");
#ifdef Q_OS_WIN
    const QString encoder="libopenh264";
#else
    const QString encoder="libx264";
#endif
    auto run=[](const QStringList&args){require(QProcess::execute("ffmpeg",args)==0,"synthetic media creation");};
    run({"-nostdin","-v","error","-f","lavfi","-i","color=navy:s=320x180:r=25:d=4","-f","lavfi","-i","sine=frequency=311:sample_rate=48000:duration=4",
        "-c:v",encoder,"-pix_fmt","yuv420p","-threads","1","-c:a","pcm_s16le","-t","4",video});
    run({"-nostdin","-v","error","-f","lavfi","-i","color=orange:s=320x180:r=25:d=4","-an","-c:v",encoder,"-pix_fmt","yuv420p","-threads","1",silent});
    for(auto [f,hz]:QList<QPair<QString,int>>{{voice,541},{effect,683},{importedBed,907}})run({"-nostdin","-v","error","-f","lavfi","-i",QString("sine=frequency=%1:sample_rate=48000:duration=4").arg(hz),"-c:a","pcm_s16le",f});
    run({"-nostdin","-v","error","-f","lavfi","-i","sine=frequency=821:sample_rate=48000:duration=4","-c:a","libmp3lame","-b:a","128k",music});
    QStringList paths{video,silent,music,voice,effect,importedBed},digests;for(auto &f:paths)digests<<digestFile(f);
    MediaEngine media;Studio studio(root,&media);Store db(root);Endpoint ep;
    db.put("audioLibrary",cacheId,{{"id",cacheId},{"kind","music"},{"title","Synthetic River Bed"},{"durationMs",4000},{"cachedBytes",QFileInfo(music).size()},{"license","synthetic fixture"},{"requiresCredit",false}});
    require(studio.saveConnection({{"id","audio-loop"},{"name","independent audio fixture"},{"kind","api"},{"model","model-alpha"},{"vision",false},{"endpoint",ep.url()}}),studio.error());
    studio.newProject("private original audio");studio.importUrls({QUrl::fromLocalFile(video)});
    waitFor([&]{return studio.timelineClips().size()==1;});
    auto seed=db.get("documents",studio.project()["id"].toString());
    seed["width"]=320;seed["height"]=180;seed["fps"]=25;seed["fpsAutomatic"]=false;seed["formatManual"]=true;
    auto audioAsset=[&](QString f,QString name){auto a=MediaEngine::probe(f);a["name"]=name;return a;};
    auto oldMusic=audioAsset(music,"existing old score");oldMusic["audioLibrary"]=QJsonObject{{"id",cacheId},{"kind","music"}};
    Edit::apply(seed,"placeLibraryAudio",{{"asset",oldMusic},{"kind","music"},{"startMs",0},{"durationMs",4000},{"volumeDb",-21}});
    Edit::apply(seed,"placeLibraryAudio",{{"asset",audioAsset(effect,"existing effect")},{"kind","effect"},{"startMs",500},{"durationMs",1800},{"volumeDb",-12}});
    // Voice fixture uses a real independent PCM source and separate voice role.
    auto voiceAsset=audioAsset(voice,"existing narration");voiceAsset["id"]="fixture-voice";
    auto all=seed["assets"].toArray();all.append(voiceAsset);seed["assets"]=all;
    Edit::apply(seed,"addClip",{{"assetId","fixture-voice"},{"track","voice"},{"startMs",400},{"durationMs",2800},{"volume",.7}});
    auto current=[&](QString id){return db.get("documents",id);};
    auto exportActual=[&](const QString&path){
      studio.exportTo(QUrl::fromLocalFile(path));
      waitFor([&]{return QFileInfo(path).size()>0&&!media.exporting()&&!studio.busy();});
    };
    auto fresh=[&](const QJsonObject&input,QString p,QString baselineExport=QString()){
      auto d=input;d["id"]=newId();d["revision"]=0;db.saveDocument(d);const auto pid=d["id"].toString();
      studio.openProject(pid);studio.setActiveConnectionId("audio-loop");
      const auto before=current(pid);
      if(!baselineExport.isEmpty()){
        exportActual(baselineExport);
        require(ScopeEvidence::snapshotHash(current(pid))==ScopeEvidence::snapshotHash(before),"baseline export changed current project");
      }
      require(studio.send(p),studio.error());QString jid;waitFor([&]{
        for(auto v:db.list("jobs")){const auto j=v.toObject();if(j["scope"]==pid&&j["prompt"]==p){jid=j["id"].toString();break;}}return !jid.isEmpty();});
      waitFor([&]{return ep.pending||terminalAudio(db.get("jobs",jid));});
      require(ep.pending,"expected genuine loopback plan "+db.get("jobs",jid)["error"].toString());return QPair{before,jid};
    };
    auto sendPlan=[&](QJsonArray commands){
       ep.answer(5,0,jsonAudio(QJsonObject{{"reply","合成验证计划"},{"commands",commands}}));
    };
    auto settle=[&](QString jid,bool success,bool scratch,const QJsonObject&base){
      int turns=0;bool audioGuard=false;waitFor([&]{const auto j=db.get("jobs",jid);
        audioGuard|=containsAny(j["planFeedback"].toString()+j["lastValidatedPlanError"].toString(),{"未授权新增音频或全片混音","派生音频操作超出","本轮未授权"});
        if(terminalAudio(j))return true;
        if(ep.pending){if(scratch)require(ScopeEvidence::snapshotHash(current(base["id"].toString()))==ScopeEvidence::snapshotHash(base),"scratch wrote publicly before completion");
          require(++turns<8,"plan loop");ep.answer(4,0,jsonAudio(QJsonObject{{"reply","核对剪辑"},{"commands",QJsonArray{}},{"completionCheck",QJsonObject{{"status","passed"},{"summary","实际候选核对"}}}}));}
        return false;});
      const auto j=db.get("jobs",jid);std::cerr<<"case "<<(success?"positive":"negative")<<" "<<j["status"].toString().toStdString()<<" "<<j["error"].toString().toStdString()<<"\n";
      require(success?(j["status"]=="completed"):(j["status"]!="completed"),"wrong terminal state");
      if(!success){std::cerr<<"audio guard observed "<<audioGuard<<"\n";require(audioGuard,"wanted explicit native audio rejection proof");}
      return j;
    };
    const auto original=seed["clips"].toArray().first().toObject();
    const QJsonObject setVolume{{"type","volume"},{"clipId",original["id"]},{"volume",.6}};
    const QJsonObject addMusic{{"type","addLibraryAudio"},{"kind","music"},{"audioId",cacheId},{"startMs",0},{"durationMs",4000},{"volumeDb",-15}};
    const QJsonObject mix{{"type","autoMixAudio"}};
    qunsetenv("ANTCUT_TYPED_INTENT_ENABLE");qunsetenv("ANTCUT_CREATIVE_DRAFT_ENABLE");qunsetenv("ANTCUT_OWNER_ROUTE_ENABLE");
    const QString local="把视频本身的音量设成60%，已有背景音乐、配音和提示音维持原来的设置";
    if(app.arguments().contains("--qualified-role")){
      // Genuine qualified-role request must permit precisely one current
      // sound-bearing video, independently of a similar visible label.
      const auto exact=LegacyScoped::compile(seed,local);
      require(exact.value("command")==setVolume&&!OwnerLocator::inspect(local).hasLiteral&&
          exact.value("ownerLocator").toObject().value("kind")=="unique_role","exact semantic role, not guessed label");
      for(auto target:seed["clips"].toArray()){
        if(target.toObject()["track"]=="video")continue;
        auto [base,jid]=fresh(seed,local);
        const auto projection=ep.lastPlan["project"].toObject();
        const auto visible=projection["clips"].toArray();
        require(visible.size()==1&&ep.imageCount==0&&ep.lastPlan["analysis"].toArray().isEmpty(),
            "actual role plan must expose only one proven row, no raw observations");
        auto wrong=setVolume;wrong["clipId"]=target.toObject()["id"];
        sendPlan({wrong});waitFor([&]{return terminalAudio(db.get("jobs",jid));});
        const auto failed=db.get("jobs",jid);
        require(failed["status"]=="failed"&&!db.hasRoundEdits(base["id"].toString(),jid)&&
            ScopeEvidence::snapshotHash(current(base["id"].toString()))==ScopeEvidence::snapshotHash(base),
            "wrong protected role must leave zero receipt and unchanged document");
      }
      // Ambiguous same-role clips and absent video source may not POST.
      for(bool duplicate:{false,true}){
        auto input=seed;auto rows=input["clips"].toArray();
        if(duplicate){auto peer=rows.first().toObject();peer["id"]=newId();rows.append(peer);}
        else rows.removeAt(0);
        input["clips"]=rows;input["id"]=newId();input["revision"]=0;db.saveDocument(input);
        const auto pid=input["id"].toString();studio.openProject(pid);studio.setActiveConnectionId("audio-loop");
        const auto before=current(pid);const auto posts=ep.models.size();require(studio.send(local),studio.error());
        QString jid;waitFor([&]{for(auto v:db.list("jobs")){const auto j=v.toObject();
            if(j["scope"]==pid&&j["prompt"]==local){jid=j["id"].toString();break;}}return !jid.isEmpty()&&terminalAudio(db.get("jobs",jid));});
        require(!ep.pending&&ep.models.size()==posts&&db.get("jobs",jid)["status"]!="completed"&&
            !db.hasRoundEdits(pid,jid)&&ScopeEvidence::snapshotHash(current(pid))==ScopeEvidence::snapshotHash(before),
            "ambiguous/missing generic role zero provider and zero writes");
      }
      require(OwnerLocator::inspect("把「视频本身」的音量设成60%").hasLiteral,
          "explicit quoted role-like visible name stays literal");
      for(int i=0;i<paths.size();++i)require(digestFile(paths[i])==digests[i],"source bytes changed");
      std::cerr<<"qualified-role actual wrong role/ambiguous/missing zero write and limited provider PASS\n";return 0;
    }
    for(int control=0;control<3;++control){
      const auto baselineMp4=temp.filePath("local-before.mp4"),changedMp4=temp.filePath("local-after.mp4");
      auto [base,jid]=fresh(seed,local,control==0?baselineMp4:QString());QJsonArray candidate{setVolume};if(control==1)candidate.append(addMusic);if(control==2)candidate.append(mix);
      sendPlan(candidate);const auto j=settle(jid,control==0,false,base),d=current(base["id"].toString());
      if(control==0){
        const auto expected=base["clips"].toArray();auto wanted=expected;auto changed=wanted[0].toObject();changed["volume"]=.6;
        wanted[0]=changed;
        if(d["clips"]!=wanted||d["revision"].toInteger()!=base["revision"].toInteger()+1||j["commands"].toArray().size()!=1){
          std::cerr<<"LOCAL_DETAIL wanted="<<QString::fromUtf8(QJsonDocument(wanted).toJson(QJsonDocument::Compact)).toStdString()<<" AFTER="<<QString::fromUtf8(QJsonDocument(d["clips"].toArray()).toJson(QJsonDocument::Compact)).toStdString()
                   <<" commands="<<QString::fromUtf8(QJsonDocument(j["commands"].toArray()).toJson(QJsonDocument::Compact)).toStdString()<<" revisions="<<base["revision"].toInteger()<<"/"<<d["revision"].toInteger()<<"\n";
        }
        require(d["clips"]==wanted&&d["revision"].toInteger()==base["revision"].toInteger()+1&&j["commands"].toArray().size()==1,"local candidate derived extra changes");
        const auto step=j["commands"].toArray().first().toObject()["stepId"].toString();
        require(db.applied("delta/"+base["id"].toString()+"/"+jid+"/"+step),"actual native volume receipt missing");
        exportActual(changedMp4);
        require(ScopeEvidence::snapshotHash(current(base["id"].toString()))==ScopeEvidence::snapshotHash(d),"edited export changed current project");
        captureLocalAudio(baselineMp4,changedMp4,qEnvironmentVariable("ANTCUT_DERIVED_AUDIO_SYNTH_OUT"),paths,digests);
        studio.undoRound();require(current(base["id"].toString())["clips"]==base["clips"],"local undo failed");
        studio.redo();require(current(base["id"].toString())["clips"]==d["clips"],"local redo failed");
      }else require(ScopeEvidence::snapshotHash(d)==ScopeEvidence::snapshotHash(base),"unauthorized candidate caused a write");
    }
    {
      auto [base,jid]=fresh(seed,"给成片添加一首 Synthetic River Bed 背景音乐，原来的音乐和旁白保持原样");
      sendPlan({addMusic});auto j=settle(jid,true,false,base),d=current(base["id"].toString());
      const auto before=base["clips"].toArray(),after=d["clips"].toArray();
      require(after.size()==before.size()+1,"new music did not create exactly one new row");
      for(auto v:before){const auto r=v.toObject();require(ScopeEvidence::referenceRow(d,r["id"].toString())==r,"existing source or gain changed on add");}
      for(auto v:j["commands"].toArray())require(v.toObject()["type"]!="autoMixAudio","new audio implicitly mixed existing sources");
      studio.undoRound();require(current(base["id"].toString())["clips"]==base["clips"],"music undo failed");
    }
    {
      auto [base,jid]=fresh(seed,"请给成片自动混音");
      sendPlan({mix});auto j=settle(jid,true,false,base),d=current(base["id"].toString());
      require(d["clips"].toArray().size()==base["clips"].toArray().size()&&d["assets"]==base["assets"]&&d["clips"]!=base["clips"],"authorized global mix should modify audio only");
      const auto exported=temp.filePath("explicit-mix.mp4");studio.exportTo(QUrl::fromLocalFile(exported));
      waitFor([&]{return QFileInfo(exported).size()>0&&!media.exporting()&&!studio.busy();});
      require(QProcess::execute("ffmpeg",{"-nostdin","-v","error","-i",exported,"-f","null","-"})==0,"actual mixed result undecodable");
      studio.undoRound();require(current(base["id"].toString())["clips"]==base["clips"],"explicit mix undo failed");
    }
    {
      auto [base,jid]=fresh(seed,"给成片添加一首 Synthetic River Bed 背景音乐，然后整体混音");
      sendPlan({addMusic,mix});auto j=settle(jid,true,false,base),d=current(base["id"].toString());
      require(d["clips"].toArray().size()==base["clips"].toArray().size()+1&&j["commands"].toArray().size()==2,"explicit add+mix did not execute exactly authorized steps");
      studio.undoRound();require(current(base["id"].toString())["clips"]==base["clips"],"add/mix undo failed");
    }
    // Genuine private whole-film draft on a silent synthetic original: the
    // requested cached soundtrack is legitimate, not a guessed extra mix.
    auto silentDoc=Edit::newDocument("silent whole source");auto a=MediaEngine::probe(silent);a["id"]="silent-source";
    Edit::apply(silentDoc,"importAssets",{{"assets",QJsonArray{a}}});
    silentDoc["clips"]=QJsonArray{};silentDoc["width"]=320;silentDoc["height"]=180;silentDoc["fps"]=25;silentDoc["fpsAutomatic"]=false;silentDoc["formatManual"]=true;
    qputenv("ANTCUT_CREATIVE_DRAFT_ENABLE","1");
    {
      auto [base,jid]=fresh(silentDoc,"把素材剪成一条4秒短片，添加一首 Synthetic River Bed 背景音乐，不要导出");
      require(ep.lastPlan["creativeAuthority"].toBool()&&ep.lastPlan["sourceStudy"].toBool(),"isolated whole route absent");
      const QJsonObject assemble{{"type","assembleVideo"},{"segments",QJsonArray{QJsonObject{{"assetId","A1"},{"inMs",0},{"durationMs",4000}}}}};
      sendPlan({assemble,addMusic});const auto j=settle(jid,true,true,base),d=current(base["id"].toString());
      require(Edit::filmEnd(d)==4000&&d["revision"].toInteger()==base["revision"].toInteger()+1&&db.applied("creative/publish/"+jid),"whole native atomic publication missing");
      const auto receipt=db.get("creativePublicationReceipts",jid);require(receipt["beforeHash"]==ScopeEvidence::snapshotHash(base),"whole before proof");
      for(auto v:j["commands"].toArray())require(v.toObject()["type"]!="autoMixAudio","whole positive addition silently mixed");
      studio.undoRound();require(current(base["id"].toString())["clips"]==base["clips"],"whole undo failed");
    }
    qunsetenv("ANTCUT_CREATIVE_DRAFT_ENABLE");
    // Imported positive retains the existing stronger owner-bound MusicPlacement
    // exact region/role contract; the source must actually appear in the
    // provider view rather than a hidden test-only alias.
    {
      auto input=seed;auto imported=audioAsset(importedBed,"RiverImport.wav");imported["id"]="import-river";imported["imported"]=true;
      imported["contentSignature"]=analysisFileSignature(importedBed);auto as=input["assets"].toArray();as.append(imported);input["assets"]=as;
      auto [base,jid]=fresh(input,"使用素材库中已导入的 RiverImport.wav 作为背景音乐，时间线0秒开始，持续2秒，音量30%");
      QString visible;
      for(auto v:ep.lastPlan["project"].toObject()["assets"].toArray()){
        const auto a=v.toObject();if(a["name"]=="RiverImport.wav"||a["id"]=="import-river")visible=a["id"].toString();
      }
      require(!visible.isEmpty(),"source asset is absent from actual provider projection");
      QJsonObject add{{"type","addClip"},{"assetId",visible},{"track","audio"},{"startMs",0},{"inMs",0},{"durationMs",2000},{"volume",.3}};
      sendPlan({add});auto j=settle(jid,true,false,base),d=current(base["id"].toString());
      require(d["clips"].toArray().size()==base["clips"].toArray().size()+1&&j["commands"].toArray().size()==1,"exact imported music overreach");
      const auto step=j["commands"].toArray().first().toObject()["stepId"].toString();
      require(!db.get("importedMusicReceipts",jid+"/"+step).isEmpty(),"actual imported music receipt missing");
      for(auto v:base["clips"].toArray()){const auto row=v.toObject();require(ScopeEvidence::referenceRow(d,row["id"].toString())==row,"existing peer row altered");}
      const auto exported=temp.filePath("imported-positive.mp4");studio.exportTo(QUrl::fromLocalFile(exported));
      waitFor([&]{return QFileInfo(exported).size()>0&&!media.exporting()&&!studio.busy();});
      QProcess decoder;decoder.start("ffmpeg",{"-nostdin","-v","error","-ss","0.8","-i",exported,"-t","1","-map","0:a:0","-ac","1","-ar","8000","-f","s16le","pipe:1"});
      require(decoder.waitForFinished(15000)&&decoder.exitCode()==0,"imported output waveform decode");
      auto pcm=decoder.readAllStandardOutput();require(pcm.size()>=12000,"waveform absent");
      long double re=0,im=0;const auto n=pcm.size()/2;
      for(qsizetype k=0;k<n;++k){const auto sample=qFromLittleEndian<qint16>(pcm.constData()+2*k)/32768.;
         const double phase=2*3.141592653589793*907*k/8000.;re+=sample*std::cos(phase);im+=sample*std::sin(phase);}
      require(2*std::hypot(re,im)/n>0.018,"expected imported tone missing");
      studio.undoRound();require(current(base["id"].toString())["clips"]==base["clips"],"imported undo failed");
    }
    for(int i=0;i<paths.size();++i)require(digestFile(paths[i])==digests[i],"source bytes changed");
    std::cout<<"PASS independent derived audio native positive/negative, explicit scoped addition and mix, actual scratch publication, export/undo and raw SHA\n";return 0;
 }catch(const std::exception&e){std::cerr<<e.what()<<"\n";return 1;}
}
