// Independent exact-W15a diagnosis: existing broad selected visual style
// with protected current peer rows. Only synthetic media/localhost.
#define main old_rebuild_fixture_main
#include "provider_rebuild_actual.cpp"
#undef main
#include <QCryptographicHash>
#include <cmath>

namespace {
void runAudit(bool adversarial,bool mixed=false,int audioMode=0){
    QTemporaryDir tmp;require(tmp.isValid(),"isolated diagnosis");
    const auto red=video(tmp,"red.mp4","red"),blue=video(tmp,"blue.mp4","blue"),unused=video(tmp,"PRIVACY_UNPLACED.mp4","green");
    // New independent audio-protection scenarios; the original test's
    // fixture is untouched when audioMode==0.
    if(audioMode>=2){
#ifdef Q_OS_WIN
        constexpr auto encoder="libopenh264";
#else
        constexpr auto encoder="libx264";
#endif
        require(QProcess::execute("ffmpeg",{"-nostdin","-v","error","-y","-f","lavfi","-i","color=blue:s=160x90:r=25:d=3",
            "-f","lavfi","-i","sine=frequency=887:sample_rate=48000:duration=3","-t","3","-threads","1","-c:v",encoder,
            "-pix_fmt","yuv420p","-c:a","aac",blue})==0,"actual attached source tone");
    }
    const auto voice=tmp.filePath("PRIVACY_VOICE.wav");
    require(QProcess::execute("ffmpeg",{"-nostdin","-v","error","-y","-f","lavfi","-i","sine=frequency=553:sample_rate=48000:duration=2","-c:a","pcm_s16le",voice})==0,"native synthetic independent audio");
    auto sha=[](const QString&p){QFile f(p);require(f.open(QIODevice::ReadOnly),"source");return QCryptographicHash::hash(f.readAll(),QCryptographicHash::Sha256);};
    QMap<QString,QByteArray> hashes;for(auto p:{red,blue,unused,voice})hashes[p]=sha(p);
    Loopback ep;MediaEngine media;Studio s(tmp.filePath("state"),&media);Store db(tmp.filePath("state"));
    require(s.saveConnection({{"id","style-audit"},{"name","local synthetic"},{"kind","api"},{"model","mimo-fixture"},
        {"vision",false},{"visionAuto",false},{"endpoint",ep.url()}}),s.error());
    s.newProject("PRIVACY_FOREIGN_PROJECT");const auto foreign=s.projectId();
    s.importUrls({QUrl::fromLocalFile(unused)});
    waitFor([&]{return s.timelineClips().size()==1&&!s.busy();},"actual foreign import");
    const auto foreignHash=ScopeEvidence::snapshotHash(db.get("documents",foreign));
    s.newProject("Current style fixture");const auto pid=s.projectId();s.setActiveConnectionId("style-audit");
    s.saveStyle({{"id","style-audit-visual"},{"name","Quiet product composition"},{"pace","Use simple visual rhythm, clear product shots"},
        {"writing","PRIVACY_UNUSED_STYLE_SCRIPT"}});s.setActiveStyleId("style-audit-visual");
    s.importUrls({QUrl::fromLocalFile(red),QUrl::fromLocalFile(blue)});
    waitFor([&]{return s.timelineClips().size()==2&&!s.busy();},"current actual images");
    s.importBinUrls({QUrl::fromLocalFile(unused),QUrl::fromLocalFile(voice)});
    waitFor([&]{return s.assets().size()==4&&!s.busy();},"actual current unplaced source and voice");
    auto d=db.get("documents",pid);const auto assets=d.value("assets").toArray();QString voiceAsset,unusedAsset;
    for(auto v:assets){const auto a=v.toObject();if(a.value("kind")=="audio")voiceAsset=a.value("id").toString();
        if(a.value("name")=="PRIVACY_UNPLACED.mp4")unusedAsset=a.value("id").toString();}
    require(!voiceAsset.isEmpty()&&!unusedAsset.isEmpty(),"actual independent asset identities");
    auto clips=d.value("clips").toArray();const auto first=clips.at(0).toObject().value("id").toString(),last=clips.at(1).toObject().value("id").toString();
    const auto vId=newId(),cId=newId();
    clips.append(QJsonObject{{"id",vId},{"assetId",voiceAsset},{"track","voice"},{"startMs",0},{"inMs",0},{"durationMs",2000},{"volume",.7},{"text","PRIVACY_CURRENT_VOICE"}});
    clips.append(QJsonObject{{"id",cId},{"assetId",""},{"track","subtitle"},{"startMs",400},{"inMs",0},{"durationMs",1000},{"text","PRIVACY_CURRENT_CAPTION"}});
    d["clips"]=clips;db.saveDocument(d);s.openProject(pid);s.setActiveConnectionId("style-audit");s.setActiveStyleId("style-audit-visual");
    s.perform("addMarker",{{"atMs",1100},{"name","PRIVACY_PRIVATE_MARKER"}});
    db.put("chat/"+pid,newId(),{{"id",newId()},{"role","user"},{"status","done"},{"text","PRIVACY_LOCAL_HISTORY"}});
    const auto baseline=db.get("documents",pid);
    const auto owner=audioMode>0?
        (audioMode==3?QStringLiteral("根据选定的风格编辑主画面，原声音量保持不变，禁止重新混音，不新增音效"):
         QStringLiteral("依照已选风格剪辑当前视频，所有声音保持原样，禁止新增或下载提示音，别统一混音")):
        (mixed?QStringLiteral("参照已选风格整理现在的画面，顺便处理好那一部分"):
         QStringLiteral("按照选择的风格剪辑视频，现有字幕保持原样，现有旁白保持原样，不要添加配乐"));
    const bool expectFailure=adversarial||audioMode==2;
    if(audioMode>0){
        const auto parsed=TurnExecutionContract::inspect(owner);
        require(parsed.selectedStyleShorten&&parsed.selectedStyleFullSound==(audioMode!=3),"independent protected visual style grammar");
        const auto row=ScopeEvidence::referenceRow(baseline,last);
        const auto asset=ReadEvidence::findAsset(baseline,row.value("assetId").toString());
        require(asset.value("hasAudio")==QJsonValue(audioMode>=2),"actual native imported audio presence");
    }
    const auto captureRoot=qEnvironmentVariable("ANTCUT_STYLE_AUDIT_CAPTURE");
    const auto captureDir=captureRoot.isEmpty()?tmp.filePath("proof"):QDir(captureRoot).filePath(audioMode>0?QString("audio-%1").arg(audioMode):(mixed?"mixed":(adversarial?"negative":"positive")));
    QDir().mkpath(captureDir);
    auto write=[&](const QString&name,const QByteArray&data){QFile f(QDir(captureDir).filePath(name));require(f.open(QIODevice::WriteOnly)&&f.write(data)==data.size(),"retain synthetic proof");};
    write("before.json",QJsonDocument(baseline).toJson());
    int plans=0,verifies=0,aux=0,experts=0,leaks=0;QStringList found;
    ep.received=[&](const Capture&c,QTcpSocket*sock){
        const auto name=QString("wire-%1.json").arg(ep.posts.size());write(name,c.rawBody);
        for(auto text:{QString("PRIVACY_UNUSED_STYLE_SCRIPT"),QString("PRIVACY_CURRENT_VOICE"),QString("PRIVACY_CURRENT_CAPTION"),
                       QString("PRIVACY_PRIVATE_MARKER"),QString("PRIVACY_LOCAL_HISTORY"),vId,cId,voiceAsset,unusedAsset,foreign}){
            if(c.rawBody.contains(text.toUtf8())){++leaks;found.append(name+":"+text);}}
        if(c.context.value("prompt")!=owner){
            if(!c.images.isEmpty()&&!c.context.value("timeline").isObject()){
                ++aux;require(aux<=4,"bounded actual source observation calls");
                QJsonArray desc,segments;
                for(const auto &im:c.images){const auto text=colorFraction(im,true)>.2?"blue product frame":"red product frame";
                    desc.append(text);segments.append(QJsonObject{{"description",text},{"ocr",QJsonArray{}}});}
                Loopback::answer(sock,{{"descriptions",desc},{"segments",segments}});return;
            }
            ++experts;
            // No broader review authority: record actual synthetic wire and
            // do not offer any modification or affirmative external verdict.
            Loopback::answer(sock,{{"approved",false},{"summary","Synthetic audit stopped unscoped review"},{"fix",""}});
            return;
        }
        if(c.context.value("executionMode")=="plan"){
            require(++plans<=2,"bounded actual style plan");const auto p=c.context.value("project").toObject();
            QString alias;for(auto v:p.value("clips").toArray()){
                const auto row=v.toObject();if(row.value("id")==last)alias=row.value("editRef").toString(last);}
            require(!alias.isEmpty(),"actual authorized second picture target");
            require(p.value("clips").toArray().size()==2&&p.value("assets").toArray().size()==2&&
                c.context.value("analysis").toArray().size()==2,"exact authorized placed visual scope");
            for(auto v:p.value("clips").toArray())require(v.toObject().value("track")=="video","no peer projection");
            require(db.get("documents",pid)==baseline,"zero pre-plan mutation");
            Loopback::answer(sock,{{"reply","safe original-tail trim candidate"},{"commands",QJsonArray{
                QJsonObject{{"type","trim"},{"clipId",adversarial?vId:alias},{"inMs",0},{"durationMs",adversarial?1000:2000}}}}});return;
        }
        if(c.context.value("executionMode")=="verify"){
            ++verifies;const auto actual=db.get("documents",pid);
            require(ScopeEvidence::referenceRow(actual,vId)==ScopeEvidence::referenceRow(baseline,vId)&&
                ScopeEvidence::referenceRow(actual,cId)==ScopeEvidence::referenceRow(baseline,cId),"real protected row parity before verify");
            require(ScopeEvidence::referenceRow(actual,last).value("durationMs")==2000&&
                ScopeEvidence::referenceRow(actual,first)==ScopeEvidence::referenceRow(baseline,first),"actual legitimate tail trim only");
            Loopback::answer(sock,{{"completionCheck",QJsonObject{{"status","passed"},{"summary","actual authorized trim observed"}}},{"commands",QJsonArray{}}});return;
        }
        throw std::runtime_error("unexpected actual style mode");
    };
    require(s.send(owner),s.error());
    waitFor([&]{return terminal(jobFor(db,pid,owner))||!ep.error.isEmpty();},"broad actual style terminal",45000);
    const auto j=jobFor(db,pid,owner),after=db.get("documents",pid);write("terminal.json",QJsonDocument(QJsonObject{{"job",j},{"after",after},{"fixtureError",ep.error}}).toJson());
    write("summary.json",QJsonDocument(QJsonObject{{"plans",plans},{"verifies",verifies},{"aux",aux},{"experts",experts},{"leaks",leaks},
        {"canaries",QJsonArray::fromStringList(found)},{"status",j.value("status")},{"saved",db.hasRoundEdits(pid,j.value("id").toString())}}).toJson());
    require(ScopeEvidence::snapshotHash(db.get("documents",foreign))==foreignHash,"foreign project exact");
    for(auto it=hashes.constBegin();it!=hashes.constEnd();++it)require(sha(it.key())==it.value(),"actual source unchanged");
    std::cerr<<"W15_BROAD_STYLE plans="<<plans<<" verifies="<<verifies<<" experts="<<experts<<" leaks="<<leaks<<" status="<<j.value("status").toString().toStdString()<<"\n";
    if(!expectFailure&&db.hasRoundEdits(pid,j.value("id").toString())){
        const auto savedClips=after.value("clips");
        require(after.value("assets")==baseline.value("assets")&&after.value("markers")==baseline.value("markers"),"protected assets/markers");
        const auto movie=tmp.filePath("style-native.mp4");
        s.exportTo(QUrl::fromLocalFile(movie));
        waitFor([&]{return QFileInfo(movie).size()>0&&!media.exporting();},"native MP4 output",45000);
        QProcess probe;probe.start("ffprobe",{"-v","error","-show_entries","format=duration:stream=codec_name,codec_type,duration,start_time","-of","json",movie});
        require(probe.waitForFinished(10000)&&probe.exitCode()==0,"actual export probe");
        const auto info=QJsonDocument::fromJson(probe.readAllStandardOutput()).object();bool video=false,sound=false;
        write("export-probe.json",QJsonDocument(info).toJson());
        if(!captureRoot.isEmpty())require(QFile::copy(movie,QDir(captureDir).filePath("style-native.mp4")),"retain synthetic native media");
        for(auto v:info.value("streams").toArray()){const auto a=v.toObject();video|=a.value("codec_name")=="h264";sound|=a.value("codec_name")=="aac";}
        require(video&&sound&&qAbs(info.value("format").toObject().value("duration").toString().toDouble()-5.)<.12,"real five-second H264/AAC");
        QProcess pixels;pixels.start("ffmpeg",{"-nostdin","-v","error","-i",movie,"-vf","scale=16:16,format=rgb24","-f","rawvideo","-threads","1","-"});
        require(pixels.waitForFinished(30000)&&pixels.exitCode()==0,"real decoded picture");
        const auto rgb=pixels.readAllStandardOutput();constexpr int frameBytes=16*16*3;
        const auto frames=rgb.size()/frameBytes;require(frames>=120&&frames<=130,"native 5s frames");
        const auto colorAt=[&](int frame,bool isBlue){int count=0;for(int k=0;k<frameBytes;k+=3){const auto r=uchar(rgb[frame*frameBytes+k]),g=uchar(rgb[frame*frameBytes+k+1]),b=uchar(rgb[frame*frameBytes+k+2]);count+=isBlue?(b>r+55&&b>g+40):(r>b+55&&r>g+40);}return count>200;};
        require(colorAt(50,false)&&colorAt(100,true),"native red then blue retained");
        QProcess audio;audio.start("ffmpeg",{"-nostdin","-v","error","-i",movie,"-map","0:a:0","-ac","1","-ar","48000","-f","s16le","-"});
        require(audio.waitForFinished(30000)&&audio.exitCode()==0,"native audio decode");
        const auto pcm=audio.readAllStandardOutput();
        const auto samples=pcm.size()/2;
        // The independent protected voice row is two seconds long. The
        // native container may end its audio stream there or pad silence
        // to the picture duration; both play the same retained sound.
        // Require the complete actual 2s tone and no added audible tail.
        require(samples>=qRound(1.9*48000)&&samples<=qRound(5.2*48000),"actual protected audio duration");
        auto rms=[&](qsizetype start,qsizetype end){double energy=0;for(auto i=start;i<end;++i){const auto x=qint16(quint16(uchar(pcm[i*2]))|(quint16(uchar(pcm[i*2+1]))<<8));energy+=double(x)*x;}return std::sqrt(energy/double(end-start));};
        const auto tone=rms(4800,48000),endTone=rms(48000, qMin<qsizetype>(samples, qRound(1.85*48000)));
        const auto tailStart=qRound(2.1*48000);
        const auto tail=samples>tailStart?rms(tailStart,samples):0.;
        write("audio-probe.json",QJsonDocument(QJsonObject{{"sampleRate",48000},{"samples",qint64(samples)},{"toneRms",tone},{"endToneRms",endTone},{"tailRms",tail}}).toJson());
        if(audioMode==3){
            require(samples>=qRound(4.8*48000)&&rms(qRound(3.2*48000),qRound(4.5*48000))>50&&
                tone>50&&endTone>50,"attached original sound retained at actual trimmed picture interval");
            require(ScopeEvidence::referenceRow(after,last).value("volume")==ScopeEvidence::referenceRow(baseline,last).value("volume"),"original attached gain unchanged");
        }else require(tone>50&&endTone>50&&tail<tone*.02,"protected native tone retained and no added audio");
        require(QFile::copy(movie,QDir(captureDir).filePath("actual-native.mp4")),"retain actual synthetic native export");
        write("export-sha256.txt",sha(movie).toHex()+"\n");
        require(ScopeEvidence::referenceRow(after,vId)==ScopeEvidence::referenceRow(baseline,vId)&&ScopeEvidence::referenceRow(after,cId)==ScopeEvidence::referenceRow(baseline,cId),"protected actual media and caption");
        s.undo();require(db.get("documents",pid).value("clips")==baseline.value("clips"),"actual native round undo");
        s.redo();require(db.get("documents",pid).value("clips")==savedClips,"actual native round redo");
        {Store cold(tmp.filePath("state"));require(cold.get("documents",pid).value("clips")==savedClips,"cold database exact saved result");}
    }
    if(audioMode>0){
        require(j.value("selectedStyleProof").toObject().value("preserveOriginalSpan").toBool()==(audioMode!=3),
            "native selected style sound-range protection frozen separately");
        if(audioMode==2)require(plans==2,"strict attached source conflict receives bounded actual correction");
    }
    if(!mixed)require(j.value("selectedStyleProof").isObject()&&!j.value("sourceScopeCertificate").isObject(),
        "selected style owns exclusive source proof, never generic finite authority");
    require(ep.error.isEmpty(),"actual fixture="+ep.error);
    require(leaks==0,"actual protected broad style wire exposed non-authorized content or identities");
    if(mixed){
        require(plans==0&&verifies==0&&experts==0&&aux==0&&!db.hasRoundEdits(pid,j.value("id").toString())&&after==baseline&&
            (j.value("status")=="failed"||j.value("status")=="awaiting_input"),"uncertified alternative wording cannot egress or write");
    }else if(expectFailure){
        require(j.value("status")=="failed"&&!db.hasRoundEdits(pid,j.value("id").toString())&&after==baseline&&verifies==0&&experts==0,
            "hidden peer target rejected with no native write");
    }else require(j.value("status")=="completed"&&plans>=1&&verifies==1&&experts==0,"real authorized style completion");
}
}
int main(int argc,char**argv){
    QGuiApplication app(argc,argv);app.setQuitOnLastWindowClosed(false);
    for(auto f:{"ANTCUT_TYPED_INTENT_ENABLE","ANTCUT_STRUCTURED_INTENT_ENABLE","ANTCUT_OWNER_ROUTE_ENABLE","ANTCUT_CLAUSE_AUTHORITY_ENABLE","ANTCUT_CREATIVE_DRAFT_ENABLE","ANTCUT_TARGET_ENABLE","ANTCUT_TYPED_SESSION_ENABLE"})qputenv(f,"0");
    try{
        if(app.arguments().contains("--audio-protection")){runAudit(false,false,1);runAudit(false,false,2);runAudit(false,false,3);}
        else{runAudit(false);runAudit(true);runAudit(true,true);}
        return 0;
    }catch(const std::exception&e){std::cerr<<"W15 broad selected style audit: "<<e.what()<<"\n";return 1;}
}
