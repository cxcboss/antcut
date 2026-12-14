// Actual native measurements, independent of speech, and old-cache rejection.
// Reuse previously registered synthetic loopback/import/export utilities.
#define main previous_rebuild_fixture_main
#include "provider_rebuild_actual.cpp"
#undef main
#include "core/nativevisualevidence.h"
#include "core/sourceanalysis.h"

namespace {
bool capabilityProbe(const Capture&c,QTcpSocket*s){
    if(c.system!="Answer in plain English.")return false;
    require(c.images.size()==1&&c.images.first().size()==QSize(120,60),"actual helper capability probe");
    QStringList colors;auto image=c.images.first();
    for(int k=0;k<3;++k){const auto x=image.pixelColor(20+k*40,30);
        if(x.red()>150&&x.green()>150&&x.blue()<70)colors<<"yellow";
        else if(x.red()>x.green()+40&&x.red()>x.blue()+40)colors<<"red";
        else if(x.green()>x.red()+40&&x.green()>x.blue()+40)colors<<"green";
        else if(x.blue()>x.red()+40&&x.blue()>x.green()+40)colors<<"blue";
        else require(false,"actual probe pixel");}
    require(QSet<QString>(colors.begin(),colors.end()).size()==3,"actual probe bands differ");
    Loopback::replyObject(s,{{"choices",QJsonArray{QJsonObject{{"message",QJsonObject{{"content",colors.join(", ")}}}}}}});return true;
}
void saveCapture(const QString&name,const QByteArray&bytes){
    const auto root=qEnvironmentVariable("ANTCUT_WHOLE_AST_CAPTURE");if(root.isEmpty())return;
    QDir().mkpath(root);QFile f(QDir(root).filePath(name));require(f.open(QIODevice::WriteOnly)&&f.write(bytes)==bytes.size(),"synthetic capture");
}
QString fileSha(const QString&p){QFile f(p);require(f.open(QIODevice::ReadOnly),"actual source bytes");
    QCryptographicHash h(QCryptographicHash::Sha256);require(h.addData(&f),"actual source SHA");return QString::fromLatin1(h.result().toHex());}
void checkOrderedMp4(const QString&path,bool redFirst,int minPixels=220){
    QProcess p;p.start("ffmpeg",{"-nostdin","-v","error","-i",path,"-vf","scale=16:16,format=rgb24","-f","rawvideo","-threads","1","-"});
    require(p.waitForFinished(30000)&&p.exitCode()==0,"native ordered MP4 decode");
    const auto data=p.readAllStandardOutput();constexpr int bytes=16*16*3;
    const int frames=int(data.size()/bytes);require(frames>=73&&frames<=77&&data.size()%bytes==0,"actual 3s video length");
    for(int k:{10,55}){
        int red=0,blue=0;const auto begin=k*bytes;
        for(int i=begin;i<begin+bytes;i+=3){const auto r=uchar(data[i]),g=uchar(data[i+1]),b=uchar(data[i+2]);
            if(r>g+35&&r>b+45)++red;if(b>g+35&&b>r+45)++blue;}
        require((k==10?redFirst:!redFirst)?red>minPixels:blue>minPixels,"actual rendered source order differs");
    }
    std::cerr<<"WHOLE_AST_MP4 frames="<<frames<<" actual_expected_order=1\n";
}
QString slotColor(const QImage&img){
    require(!img.isNull(),"actual slot image");
    if(colorFraction(img,true)>.6)return "蓝";
    if(colorFraction(img,false)>.6)return "红";
    int green=0,total=0;
    for(int y=3;y<img.height();y+=6)for(int x=3;x<img.width();x+=6){const auto c=img.pixelColor(x,y);++total;if(c.green()>c.red()+35&&c.green()>c.blue()+35)++green;}
    require(total>0&&double(green)/total>.6,"actual slot source color not observed");return "绿";
}
QString soundingVideo(const QTemporaryDir&tmp,const QString&name,const QString&color){
    const auto path=tmp.filePath(name);
#ifdef Q_OS_WIN
    constexpr auto encoder="libopenh264";
#else
    constexpr auto encoder="libx264";
#endif
    require(QProcess::execute("ffmpeg",{"-nostdin","-v","error","-y","-f","lavfi","-i",
        "color="+color+":s=160x90:r=25:d=3","-f","lavfi","-i","sine=frequency=420:sample_rate=48000:duration=3",
        "-t","3","-threads","1","-c:v",encoder,"-pix_fmt","yuv420p","-c:a","aac",path})==0,"actual sounding color video");
    return path;
}
QJsonObject actualOldWorker(const QString&helper,const QJsonObject&request){
    QProcess process;process.start(helper,QStringList{});
    require(process.waitForStarted(10000),"exact helper start");
    process.write(QJsonDocument(request).toJson(QJsonDocument::Compact));process.closeWriteChannel();
    waitFor([&]{return process.state()==QProcess::NotRunning;},"direct native legacy observation",90000);
    const auto bytes=process.readAllStandardOutput();
    require(process.exitStatus()==QProcess::NormalExit&&process.exitCode()==0,"direct helper observation failed");
    const auto response=QJsonDocument::fromJson(bytes).object();
    require(response.value("analysis").isObject(),"direct actual legacy analysis unavailable");
    return response.value("analysis").toObject();
}
void observations(){
    QTemporaryDir tmp;require(tmp.isValid(),"private native visual fixture");
    const auto red=soundingVideo(tmp,"PRIVACY_NATIVE_RED.mp4","red"),blue=soundingVideo(tmp,"PRIVACY_NATIVE_BLUE.mp4","blue"),
        green=soundingVideo(tmp,"PRIVACY_NATIVE_GREEN.mp4","green"),peer=video(tmp,"PRIVACY_NATIVE_PEER.mp4","yellow");
    const auto audio=tmp.filePath("PRIVACY_UNUSED_AUDIO.wav");
    require(QProcess::execute("ffmpeg",{"-nostdin","-v","error","-y","-f","lavfi","-i","sine=frequency=920:duration=3",audio})==0,
        "actual unrelated audio");
    auto counted=qEnvironmentVariable("ANTCUT_TEST_WHISPER_CALLS");
#ifndef Q_OS_WIN
    if(counted.isEmpty()){
        counted=tmp.filePath("unexpected-asr.txt");const auto script=tmp.filePath("unexpected-whisper");
        QFile f(script);require(f.open(QIODevice::WriteOnly),"ASR negative sentinel");
        f.write("#!/bin/sh\nprintf 'unexpected ASR\\n' >> \"$ANTCUT_TEST_WHISPER_CALLS\"\nexit 99\n");f.close();
        require(QFile::setPermissions(script,QFileDevice::ReadOwner|QFileDevice::WriteOwner|QFileDevice::ExeOwner),"ASR sentinel executable");
        qputenv("ANT_WHISPER_CLI",script.toUtf8());qputenv("ANTCUT_TEST_WHISPER_CALLS",counted.toUtf8());
    }
#endif
    const auto asrBefore=QFileInfo(counted).size();
    MediaEngine media;const auto store=tmp.filePath("store");Studio studio(store,&media);Store db(store);Loopback endpoint;
    require(studio.saveConnection({{"id","native-visual"},{"name","isolated native evidence"},{"kind","api"},{"model","mimo-fixture"},
        {"vision",true},{"visionAuto",false},{"visionModel","mimo-fixture"},{"endpoint",endpoint.url()}}),studio.error());
    studio.newProject("PRIVACY_NATIVE_PEER_PROJECT");const auto peerPid=studio.projectId();studio.importUrls({QUrl::fromLocalFile(peer)});
    waitFor([&]{return studio.timelineClips().size()==1&&!studio.busy();},"actual peer");
    const auto peerDoc=db.get("documents",peerPid);const auto peerAsset=peerDoc.value("assets").toArray().first().toObject().value("id").toString();
    studio.newProject("Native visual only");const auto pid=studio.projectId();studio.setActiveConnectionId("native-visual");
    studio.importBinUrls({QUrl::fromLocalFile(red),QUrl::fromLocalFile(blue),QUrl::fromLocalFile(green),QUrl::fromLocalFile(audio)});
    waitFor([&]{return studio.assets().size()==4&&!studio.busy();},"actual source/irrelevant audio import");
    const auto baseline=db.get("documents",pid);
    require(baseline.value("clips").toArray().isEmpty(),"empty current timeline fixture");
    QMap<QString,QString> ids;QMap<QString,QJsonObject> assets;QMap<QString,QString> sha;QString unused;
    for(auto v:baseline.value("assets").toArray()){
        const auto a=v.toObject();const auto id=a.value("id").toString(),path=a.value("path").toString();
        sha[id]=fileSha(path);
        if(a.value("kind")=="audio"){unused=id;continue;}
        require(a.value("hasAudio").toBool()&&a.value("durationMs").toInteger()>=3000&&a.value("durationMs").toInteger()<3040,
            "three actual source videos must contain original sound");
        const auto name=QFileInfo(path).baseName();
        const QString color=name.contains("RED")?"红":name.contains("BLUE")?"蓝":"绿";
        ids[color]=id;assets[id]=a;
    }
    require(ids.size()==3&&!unused.isEmpty(),"actual unique imported source IDs");
    const auto intact=[&]{
        require(ScopeEvidence::snapshotHash(db.get("documents",peerPid))==ScopeEvidence::snapshotHash(peerDoc),"peer unchanged");
        for(auto v:baseline.value("assets").toArray()){
            const auto a=v.toObject();require(fileSha(a.value("path").toString())==sha.value(a.value("id").toString()),"actual source bytes unchanged");
        }
        if(!counted.isEmpty())require(QFileInfo(counted).size()==asrBefore,"visual-only route launched ASR");
    };
    int seedFrames=0;bool seeding=true;
    auto sendDescriptions=[&](const Capture&c,QTcpSocket*s,int&count){
        require(!c.images.isEmpty(),"source request lacks actual frames");
        QJsonArray descriptions,segments;
        for(const auto&img:c.images){
            const auto observed=slotColor(img);count++;
            // Deliberately false model color; neither native measurement
            // nor preflight may use this model claim as pixel evidence.
            const QString falseColor=observed=="红"?"蓝色":observed=="蓝"?"绿色":"红色";
            descriptions.append(falseColor);
            segments.append(QJsonObject{{"description",falseColor},{"ocr",QJsonArray{"FORGED_REMOTE_OCR"}},{"tone","浅色"}});
        }
        Loopback::answer(s,{{"descriptions",descriptions},{"segments",segments}});
    };
    endpoint.received=[&](const Capture&c,QTcpSocket*s){
        if(capabilityProbe(c,s))return;
        require(seeding,"unexpected old-worker route");sendDescriptions(c,s,seedFrames);
    };
    auto helper=qEnvironmentVariable("ANT_ASSISTANT_PATH");
    if(helper.isEmpty()){
#ifdef Q_OS_WIN
        helper=QCoreApplication::applicationDirPath()+"/AntAssistant.exe";
#else
        helper=QCoreApplication::applicationDirPath()+"/AntAssistant";
#endif
    }
    require(QFileInfo(helper).isFile(),"pinned actual helper file");
    const auto connection=db.get("connections","native-visual");
    // Actual old-source worker measurement without the new flag. Save its
    // authentic current-byte/range ref into the existing native cache.
    for(auto it=assets.cbegin();it!=assets.cend();++it){
        const auto a=it.value();const auto path=a.value("path").toString(),sig=analysisFileSignature(path);
        const QJsonArray ranges{QJsonObject{{"startMs",0},{"endMs",a.value("durationMs")}}};
        const auto digest=SourceAnalysis::fileDigest(path,sig);
        require(digest==sha.value(it.key()),"actual SHA for old cache");
        auto actual=actualOldWorker(helper,{{"op","analyze"},{"path",path},{"assetKind","video"},{"sourceRanges",ranges},
            {"sourceStudy",false},{"durationMs",a.value("durationMs")},{"sourceKey",digest},{"sampling",analysisSampling(ranges,160,8,0,true)},
            {"cacheDir",tmp.filePath("old-native-cache")},{"connection",connection}});
        require(!actual.contains("nativeVisualEvidenceVersion")&&!NativeVisualEvidence::current(actual,ranges),
            "legacy helper output must not fabricate a native proof");
        const auto ref=SourceAnalysis::save(db,digest,ranges,actual,path+"|actual-legacy-observation",sig,true,false);
        require(!ref.isEmpty()&&!SourceAnalysis::lookup(db,digest,ranges).isEmpty(),"actual old source cache stored");
        saveCapture("legacy-cache-"+it.key()+".json",QJsonDocument(actual).toJson(QJsonDocument::Indented));
    }
    require(seedFrames>=3&&endpoint.error.isEmpty(),"actual legacy source observation");
    seeding=false;
    int expectedNativeFrames=0;
    for(auto a:assets)expectedNativeFrames+=int((a.value("durationMs").toInteger()+999)/1000);
    int correct=0;
    auto run=[&](const QString&title,const QString&mode,bool expectFresh){
        const QString owner="根据本项目素材的主色剪成一条"+title+"，选取红和蓝各1.5秒，蓝前红后，不加字幕、配乐和转场，完成。";
        const auto before=db.get("documents",pid);
        int sourceFrames=0,plan=0,review=0,verify=0;
        endpoint.received=[&](const Capture&c,QTcpSocket*s){
            if(capabilityProbe(c,s))return;
            require(!containsPrivate(c.context)&&!encoded(c.context).contains(peerAsset)&&!encoded(c.context).contains(unused),"unrelated source/private projection");
            saveCapture(title+"-post-"+QString::number(endpoint.posts.size())+".json",c.rawBody);
            if(c.context.value("prompt").isString()){
                require(c.context.value("prompt")==owner,"actual current owner route");
                if(c.context.value("executionMode")=="verify"){
                    ++verify;Loopback::answer(s,{{"reply","已核对实际成片"},{"commands",QJsonArray{}},
                        {"completionCheck",QJsonObject{{"status","passed"},{"summary","当前实际画面"}}}});return;
                }
                ++plan;
                const auto records=c.context.value("analysis").toArray();require(records.size()==3,"actual current visual sources only");
                QSet<QString> seen;
                for(auto v:records){
                    const auto rec=v.toObject(),data=rec.value("analysis").toObject();const auto aid=rec.value("assetId").toString();
                    require(assets.contains(aid)&&!seen.contains(aid)&&!data.value("audio").isObject()&&
                        data.value("nativeVisualEvidenceVersion")==1,"actual native measured visual no speech projection");
                    seen.insert(aid);
                    const auto expected=ids.key(aid);const auto frames=data.value("segments").toArray();require(frames.size()>=3,"native dense visual samples");
                    for(auto f:frames){
                        const auto row=f.toObject();const auto native=row.value("tone").toString();
                        const auto wanted=expected=="红"?"暖红色":expected=="蓝"?"蓝色":"绿色";
                        require(native==wanted&&!row.value("description").toString().contains(wanted)&&
                            !row.value("ocr").toArray().contains("FORGED_REMOTE_OCR"),"model color/OCR cannot override actual native pixels");
                    }
                }
                QJsonArray segments{
                    QJsonObject{{"assetId",ids.value(mode=="green"?"绿":mode=="order"?"红":"蓝")},{"inMs",0},{"durationMs",1500}},
                    QJsonObject{{"assetId",ids.value(mode=="order"?"蓝":"红")},{"inMs",0},{"durationMs",1500}}};
                Loopback::answer(s,{{"reply","按指定镜头剪辑"},{"commands",QJsonArray{QJsonObject{{"type","assembleVideo"},{"segments",segments}}}}});return;
            }
            if(c.context.value("technicalReview").isObject()){
                ++review;require(mode=="good","wrong known color must never reach actual public review");
                const auto times=c.context.value("frameTimesMs").toArray();
                require(!times.isEmpty()&&!c.images.isEmpty(),"actual independent current rendered storyboard");
                const auto sheet=c.images.first();const auto cols=times.size()>=4?4:times.size();
                QSet<QString> selected;
                for(qsizetype k=0;k<times.size();++k){
                    const auto x=int(k%cols)*304+152,y=int(k/cols)*286+132;
                    require(x<sheet.width()&&y<sheet.height(),"actual review storyboard coordinates");
                    const auto observed=slotColor(sheet.copy(x-30,y-30,60,60));
                    require(observed==(times.at(k).toInteger()<1500?"蓝":"红"),"actual observed native output order");
                    selected.insert(observed);
                }
                require(selected.size()==2,"review sampled both actual slots");
                Loopback::answer(s,{{"approved",true},{"summary","已实际复核两项主色"},{"fix",""}});return;
            }
            sendDescriptions(c,s,sourceFrames);
        };
        require(studio.send(owner),studio.error());
        waitFor([&]{return !endpoint.error.isEmpty()||terminal(jobFor(db,pid,owner));},"native measured visual terminal",120000);
        require(endpoint.error.isEmpty(),endpoint.error);
        const auto job=jobFor(db,pid,owner),after=db.get("documents",pid);
        saveCapture(title+"-job.json",QJsonDocument(job).toJson(QJsonDocument::Indented));intact();
        require(plan>=1&&sourceFrames==(expectFresh?expectedNativeFrames:0),"actual legacy cache re-observation and exact measured warm reuse");
        const auto records=job.value("analysis").toArray();require(records.size()==3,"actual three measured stored records");
        for(auto v:records){
            const auto rec=v.toObject();const auto aid=rec.value("assetId").toString();
            const auto evidence=db.get(SourceAnalysis::dataSpace,rec.value("ref").toString());
            require(rec.value("contentId")==sha.value(aid)&&rec.value("signature")==analysisFileSignature(assets.value(aid).value("path").toString())&&
                NativeVisualEvidence::current(evidence,rec.value("sourceRanges").toArray())&&!evidence.value("audio").isObject(),
                "actual source SHA/range native proof with no audio");
            require(rec.value("cached").toBool()==!expectFresh,"actual cache hit identity");
            saveCapture(title+"-native-"+aid+".json",QJsonDocument(evidence).toJson(QJsonDocument::Indented));
        }
        if(mode!="good"){
            require(job.value("status")!="completed"&&review==0&&verify==0&&
                ScopeEvidence::snapshotHash(after)==ScopeEvidence::snapshotHash(before)&&!db.hasRoundEdits(pid,job.value("id").toString()),
                "known wrong color/order must have zero native public delta");
        }else{
            require(job.value("status")=="completed"&&review==1&&verify>=1&&db.hasRoundEdits(pid,job.value("id").toString()),
                "actual correct measured color complete");
            const auto path=tmp.filePath("native-measured.mp4");studio.exportTo(QUrl::fromLocalFile(path));
            waitFor([&]{return QFileInfo(path).size()>0&&!media.exporting();},"actual measured color MP4");
            checkOrderedMp4(path,false);const auto capture=qEnvironmentVariable("ANTCUT_WHOLE_AST_CAPTURE");
            if(!capture.isEmpty())require(QFile::copy(path,QDir(capture).filePath("native-measured.mp4")),"actual MP4 capture");
            studio.undoRound();require(ScopeEvidence::semanticHash(db.get("documents",pid))==ScopeEvidence::semanticHash(before),"actual whole round undo");intact();++correct;
        }
        std::cerr<<"NATIVE_VISUAL_ACTUAL "<<mode.toStdString()<<" sourceFrames="<<sourceFrames
            <<" plan="<<plan<<" review="<<review<<" no_asr=1 public_zero="<<(mode!="good")<<"\n";
    };
    run("次序记录","order",true);run("主色作品","good",false);run("色泽片段","green",false);
    require(correct==1,"actual required complete native measured positive");
}
}
int main(int argc,char**argv){
    QGuiApplication app(argc,argv);app.setQuitOnLastWindowClosed(false);
    for(auto k:{"ANTCUT_TYPED_INTENT_ENABLE","ANTCUT_STRUCTURED_INTENT_ENABLE","ANTCUT_CREATIVE_DRAFT_ENABLE",
        "ANTCUT_OWNER_ROUTE_ENABLE","ANTCUT_CLAUSE_AUTHORITY_ENABLE","ANTCUT_READ_EVIDENCE_SELECTION_ENABLE",
        "ANTCUT_OBSERVATION_NECESSITY_ENABLE"})qputenv(k,"0");
    try{observations();return 0;}catch(const std::exception&e){std::cerr<<"native visual evidence actual: "<<e.what()<<"\n";return 1;}
}
