// Native synthetic fixture for exact imported background music, not an
// external model score or replay of private user media.
#define main former_chat_routing_main
#include "chat_routing.cpp"
#undef main
#include "musicplacement.h"
#include "core/store.h"
#include "core/edits.h"
#include <QCryptographicHash>
#include <iostream>

namespace {
QString json(const QJsonObject&o){return QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Compact));}
QString digest(const QString&p){QFile f(p);require(f.open(QIODevice::ReadOnly),"file proof unavailable");QCryptographicHash h(QCryptographicHash::Sha256);require(h.addData(&f),"hash failed");return QString::fromLatin1(h.result().toHex());}
bool terminal(const QJsonObject&j){return QStringList{"completed","failed","cancelled","awaiting_input","awaiting_confirmation","paused"}.contains(j["status"].toString());}
void spin(const std::function<bool()>&ready,std::source_location at=std::source_location::current()){
    QElapsedTimer t;t.start();while(!ready()){require(t.elapsed()<120000,QString("timeout at %1").arg(at.line()));QCoreApplication::processEvents(QEventLoop::AllEvents,20);QThread::msleep(5);}
}
QSet<QString> allJobs(Store&db){QSet<QString> ids;for(auto v:db.list("jobs"))ids.insert(v.toObject()["id"].toString());return ids;}
void capture(QString name,const QJsonObject&v){const auto out=qEnvironmentVariable("ANTCUT_MUSIC_CAPTURE");if(out.isEmpty())return;
    QDir().mkpath(out);QFile f(QDir(out).filePath(name+".json"));require(f.open(QIODevice::WriteOnly),"capture failed");f.write(QJsonDocument(v).toJson(QJsonDocument::Indented));}
}
int main(int argc,char**argv){
    QGuiApplication app(argc,argv);app.setQuitOnLastWindowClosed(false);
    const bool legacy=argc==2&&QString::fromUtf8(argv[1])=="--legacy";
#ifdef ANTCUT_PRIVACY_OPAQUE_MUSIC_FIXTURE
    constexpr bool opaque=true;
#else
    constexpr bool opaque=false;
#endif
    qputenv("ANTCUT_TYPED_INTENT_ENABLE",legacy?"0":"1");qputenv("ANTCUT_STRUCTURED_INTENT_ENABLE",legacy?"0":"1");qputenv("ANTCUT_CREATIVE_DRAFT_ENABLE",legacy?"0":"1");
    try{
        QTemporaryDir tmp;require(tmp.isValid(),"fixture unavailable");
        if(qEnvironmentVariableIsSet("ANTCUT_MUSIC_KEEP_FIXTURE")){tmp.setAutoRemove(false);std::cerr<<"isolated fixture "<<tmp.path().toStdString()<<"\n";}
#ifdef Q_OS_WIN
        const QString codec="libopenh264";
#else
        const QString codec="libx264";
#endif
        QStringList files;int n=0;
        for(const auto &colour:QStringList{"red","green","blue"}){
            const auto path=tmp.filePath(QString("%1.mp4").arg(colour));
            const auto tone=QString("sine=frequency=%1:sample_rate=48000:duration=5").arg(310+n++*110);
            require(QProcess::execute("ffmpeg",{"-nostdin","-v","error","-f","lavfi","-i",QString("color=c=%1:size=320x180:rate=30:duration=5").arg(colour),
                "-f","lavfi","-i",tone,"-c:v",codec,"-pix_fmt","yuv420p","-c:a","aac","-t","5",path})==0,"video fixture failed");files<<path;
        }
        for(const auto&name:QStringList{"bed","old"}){
            const auto path=tmp.filePath(name+".wav");
            const auto tone=QString("sine=frequency=%1:sample_rate=48000:duration=14").arg(name=="bed"?760:930);
            require(QProcess::execute("ffmpeg",{"-nostdin","-v","error","-f","lavfi","-i",tone,"-c:a","pcm_s16le",path})==0,"audio fixture failed");files<<path;
        }
        QJsonObject hashes;for(const auto&f:files)hashes[QFileInfo(f).fileName()]=digest(f);
        capture("source-sha-before",hashes);
        const auto root=tmp.filePath("studio");MediaEngine media;Studio studio(root,&media);Store db(root);Endpoint ep;
        ep.captureImages=opaque;
        QJsonObject connection{{"id","fixture-music"},{"name","fixture"},{"kind","api"},{"model","mimo-v2.6-flash"},{"endpoint",ep.url()},{"vision",opaque}};
        if(opaque)connection["visionModel"]="mimo-v2.6-flash";
        require(studio.saveConnection(connection.toVariantMap()),studio.error());
        studio.newProject("music positive fixture");studio.setActiveConnectionId("fixture-music");
        QVariantList urls;for(auto f:files)urls.append(QUrl::fromLocalFile(f));studio.importUrls(urls);
        auto pid=studio.project()["id"].toString();
        spin([&]{return db.get("documents",pid)["assets"].toArray().size()==5&&!studio.busy();});
        auto seed=db.get("documents",pid);const auto assets=seed["assets"].toArray();
        QJsonObject oldAsset,bedAsset;QJsonArray positiveAssets,videoRows;
        for(auto v:assets){const auto a=v.toObject();if(a["name"]=="old.wav")oldAsset=a;else positiveAssets.append(a);
            if(a["name"]=="bed.wav")bedAsset=a;}
        require(!oldAsset.isEmpty()&&!bedAsset.isEmpty(),"actual audio imports not found");
        for(auto v:seed["clips"].toArray()){const auto c=v.toObject();if(c["track"]=="video")videoRows.append(c);}
        // Explicit synthetic initial project: retain imported audio in the
        // bin, but no music yet on the timeline. This is not user data.
        require(videoRows.size()==3,"actual imported pictures missing");
        seed["assets"]=positiveAssets;seed["clips"]=videoRows;db.saveDocument(seed);
        studio.goHome();studio.openProject(pid);studio.setActiveConnectionId("fixture-music");
        auto current=[&]{return db.get("documents",pid);};
        auto job=[&](QString id){return db.get("jobs",id);};
        const auto base=current();
        const QString request="把已有素材剪成一条12秒产品介绍，保留原声音量不变。把素材库里唯一已导入的音频素材用作背景配乐，0秒开始持续12秒，配乐音量25%。不要新增字幕、配音、转场，不要导出。";
        auto fresh=[&](QString name,bool second,bool existing){
            auto d=base;d["id"]=newId();d["name"]=name;d["revision"]=0;
            if(second){auto a=d["assets"].toArray();a.append(oldAsset);d["assets"]=a;}
            if(existing){auto c=d["clips"].toArray();c.append(QJsonObject{{"id","original-music-row"},{"assetId",oldAsset["id"]},{"track","audio"},
                {"startMs",0},{"inMs",0},{"durationMs",12000},{"volume",.5},{"libraryAudioKind","music"}});d["clips"]=c;}
            db.saveDocument(d);pid=d["id"].toString();studio.openProject(pid);studio.setActiveConnectionId("fixture-music");return current();
        };
        auto submit=[&](QString prompt){
            const auto prior=allJobs(db);require(studio.send(prompt),studio.error());QString id;
            spin([&]{for(auto v:db.list("jobs")){const auto j=v.toObject();if(j["scope"]==pid&&!prior.contains(j["id"].toString()))id=j["id"].toString();}return !id.isEmpty();});return id;
        };
        auto reply=[&](const QJsonObject&v){ep.answer(8,0,json(v));};
        auto wait=[&](QString id){
            spin([&]{return ep.pending||terminal(job(id));});
            // Real provider connection can route actual source images before
            // the main plan. Respond with synthetic visual facts, never
            // pretend this is an external model ability test.
            int observations=0;
            while(ep.pending&&!ep.lastPlan["prompt"].isString()&&!ep.lastPlan["project"].isObject()){
                require(++observations<=8&&ep.imageCount>0,
                    "unexpected auxiliary request "+QString::number(ep.imageCount)+" "+ep.lastInstruction.left(180));
                if(opaque&&ep.lastInstruction=="Answer in plain English."){
                    require(ep.lastImages.size()==1&&ep.lastImages.first().size()==QSize(120,60),"invalid synthetic capability probe");
                    QStringList names;const auto probe=ep.lastImages.first();
                    for(int k=0;k<3;++k){
                        const auto colour=probe.pixelColor(20+k*40,30);
                        if(colour.red()>150&&colour.green()>150&&colour.blue()<70)names<<"yellow";
                        else if(colour.red()>colour.green()+40&&colour.red()>colour.blue()+40)names<<"red";
                        else if(colour.green()>colour.red()+40&&colour.green()>colour.blue()+40)names<<"green";
                        else if(colour.blue()>colour.red()+40&&colour.blue()>colour.green()+40)names<<"blue";
                        else require(false,"invalid actual randomized probe color");
                    }
                    require(QSet<QString>(names.begin(),names.end()).size()==3,"probe must contain three different colors");
                    ep.answer(8,0,names.join(", "));
                    spin([&]{return ep.pending||terminal(job(id));});continue;
                }
                QJsonArray descriptions,rows;
                for(int i=0;i<ep.imageCount;++i){
                    QString observed="合成彩色原片";
                    if(opaque){
                        require(ep.lastImages.size()==ep.imageCount&&!ep.lastImages[i].isNull(),"actual source image unavailable");
                        const auto image=ep.lastImages[i];
                        // Legacy observation may use a tiled contact sheet, with
                        // a neutral border or timestamp at its center. Sample
                        // its actual pixels; require one dominant colored
                        // source, never infer identity from request ordering.
                        int count[3]={0,0,0},sampled=0;
                        for(int y=0;y<image.height();y+=qMax(1,image.height()/48))
                            for(int x=0;x<image.width();x+=qMax(1,image.width()/48)){
                                ++sampled;const auto colour=image.pixelColor(x,y);
                                if(colour.red()>colour.green()+40&&colour.red()>colour.blue()+40)++count[0];
                                else if(colour.green()>colour.red()+40&&colour.green()>colour.blue()+40)++count[1];
                                else if(colour.blue()>colour.red()+40&&colour.blue()>colour.green()+40)++count[2];
                            }
                        int best=0;for(int k=1;k<3;++k)if(count[k]>count[best])best=k;
                        if(count[best]*10<sampled||count[best]<=4*(count[(best+1)%3]+count[(best+2)%3])){
                            const auto path=qEnvironmentVariable("ANTCUT_MUSIC_CAPTURE");
                            if(!path.isEmpty())image.save(QDir(path).filePath("unclassified-observation.jpg"));
                            require(false,QString("actual source image color not dominant: %1x%2 [%3,%4,%5] of %6; %7")
                                .arg(image.width()).arg(image.height()).arg(count[0]).arg(count[1]).arg(count[2]).arg(sampled).arg(ep.lastInstruction.left(100)));
                        }
                        observed=QStringList{"ACTUAL_OBSERVED_RED","ACTUAL_OBSERVED_GREEN","ACTUAL_OBSERVED_BLUE"}[best];
                    }
                    descriptions.append(observed);rows.append(QJsonObject{{"description",observed},{"ocr",QJsonArray{}}});
                }
                reply({{"descriptions",descriptions},{"segments",rows}});
                spin([&]{return ep.pending||terminal(job(id));});
            }
        };
        auto ref=[&](const QJsonObject&proj,const QString&field,const QString&wanted,const QString&list){
            for(auto v:proj[list].toArray()){
                const auto x=v.toObject();if(x[field]==wanted)return x["editRef"].toString(x["id"].toString());
            }return QString();
        };
        auto proposal=[&](double gain,QString bed,bool replace=false,bool includeSound=true){
            const auto project=ep.lastPlan["project"].toObject();QJsonArray segments;
            for(auto name:QStringList{"red.mp4","green.mp4","blue.mp4"}){
                QString a;
                if(!opaque){
                    // Non-vision model receives video metadata in source order.
                    // Resolve the synthetic fixture locally, never by asking
                    // the provider to echo an unrequested filename.
                    const auto local=ref(current(),"name",name,"assets");
                    a=ref(project,"id",local,"assets");
                    for(auto v:project["assets"].toArray())if(v.toObject()["kind"]=="video")
                        require(!v.toObject().contains("name"),"unrequested source filename exposed");
                }
                else{
                    // Independent privacy fixture: select by actual source
                    // frame-derived evidence, not private display filenames.
                    const auto label=QString("ACTUAL_OBSERVED_")+name.section('.',0,0).toUpper();
                    QString id;
                    for(auto v:ep.lastPlan["analysis"].toArray()){
                        const auto source=v.toObject();
                        for(auto f:source["analysis"].toObject()["segments"].toArray())
                            if(f.toObject()["description"].toString().contains(label)){
                                require(id.isEmpty()||id==source["assetId"].toString(),"ambiguous actual color evidence");
                                id=source["assetId"].toString();
                            }
                    }
                    require(!id.isEmpty(),"actual color observation missing "+name);a=ref(project,"id",id,"assets");
                    for(auto row:project["assets"].toArray())if(row.toObject()["kind"]=="video")
                        require(!row.toObject().contains("name"),"unrequested original display name exposed");
                }
                require(!a.isEmpty(),"source alias missing "+name);
                segments.append(QJsonObject{{"assetId",a},{"inMs",0},{"durationMs",4000}});
            }
            QJsonArray ops{QJsonObject{{"type","assembleVideo"},{"segments",segments}}};
            if(replace) {
                const auto old=ref(project,"id","original-music-row","clips");
                QString oldRef=old;
                if(oldRef.isEmpty())for(auto v:project["clips"].toArray()){const auto c=v.toObject();if(c["track"]=="audio"){oldRef=c["editRef"].toString(c["id"].toString());break;}}
                require(!oldRef.isEmpty(),"old music alias missing");
                // Native full original assembly requires no pre-existing
                // audio. This is an explicitly owner-authorized replacement
                // inside the isolated draft, so remove only the old music
                // row first rather than ask native assemble to drop it.
                ops.insert(0,QJsonObject{{"type","remove"},{"clipId",oldRef},{"ripple",false}});
            }
            if(includeSound){
                QString a;
                if(!opaque){
                    const auto local=bed=="bed.wav"?bedAsset["id"].toString():oldAsset["id"].toString();
                    a=ref(project,"id",local,"assets");
                    if(a.isEmpty()) {
                        require(MusicPlacement::authority(ep.lastPlan["prompt"].toString(),current())["assetId"]!=local,
                                "authorized bed alias missing");
                        a=local; // deliberate negative candidate outside the grant
                    }
                }
                else{
                    const auto intended=bed=="bed.wav"?bedAsset["id"].toString():oldAsset["id"].toString();
                    const auto owner=ep.lastPlan["prompt"].toString();
                    const auto authority=MusicPlacement::authority(owner,current());
                    a=ref(project,"id",intended,"assets");
                    if(authority["state"]=="known"&&authority["assetId"]==intended){
                        require(!a.isEmpty(),"known actual imported audio metadata missing");
                        for(auto value:project["assets"].toArray()){
                            const auto row=value.toObject();if(row["id"]!=intended)continue;
                            require(row["kind"]=="audio"&&row["durationMs"].toInteger()>=12000&&!row.contains("path")&&
                                (!row.contains("name")||owner.contains(row["name"].toString())),"audio opaque metadata not current");
                        }
                    }else{
                        // Negative model candidate deliberately asserts a
                        // fixture ID the provider was not authorized to use.
                        a=intended;
                    }
                    if(authority["state"]=="known"){
                        for(auto value:project["assets"].toArray()){
                            const auto row=value.toObject();if(row["kind"]!="audio"||row["id"]==authority["assetId"])continue;
                            require(row["inTimeline"].toBool(),"unplaced non-selected imported audio exposed");
                        }
                    }
                    require(!json(ep.lastPlan).contains(tmp.path())&&!ep.lastPlan.contains("history")&&!ep.lastPlan.contains("conversation")&&
                        !ep.lastPlan.contains("memories"),"opaque fixture provider raw local context leaked");
                }
                ops.append(QJsonObject{{"type","addClip"},{"assetId",a},{"track","audio"},{"startMs",0},{"inMs",0},{"durationMs",12000},{"volume",gain}});}

            return QJsonObject{{"reply","按要求编排并添加明确素材"},{"commands",ops}};
        };
        auto run=[&](QString id,const QJsonObject&candidate,bool correct){
            int responses=0;while(ep.pending&&responses++<7){
                if(ep.lastPlan["executionMode"]=="verify"&&correct)reply({{"completionCheck",QJsonObject{{"status","passed"},{"summary","已核对原片和明确配乐"}}},{"commands",QJsonArray{}}});
                else reply(candidate);
                wait(id);
            }
            require(!ep.pending&&terminal(job(id)),"bounded native plan did not terminate");
            return job(id);
        };
        auto positive=[&](bool replacing){
            const auto before=current();const auto name=replacing?QString("replacement"):legacy?QString("legacy"):QString("positive");
            const auto prompt=replacing?QString("把已有素材剪成一条12秒产品介绍，保留原声音量不变。将素材库里的bed.wav用作背景配乐，替换现有配乐，0秒开始持续12秒，配乐音量25%。不要新增字幕、配音、转场，不要导出。"):request;
            const auto auth=MusicPlacement::authority(prompt,before);require(auth["state"]=="known"&&auth["volume"]==.25&&auth["durationMs"]==12000,"owner known musical scope not established: "+json(auth));
            const auto id=submit(prompt);wait(id);require(ep.pending&&job(id)["requiresTimelineEdit"].toBool(),"native explicit edit route missing");
            capture(name+"-provider",ep.lastPlan);
            const auto candidate=proposal(.25,"bed.wav",replacing);capture(name+"-candidate",candidate);
            const auto done=run(id,candidate,true);capture(name+"-job",done);
            require(done["status"]=="completed","actual legitimate imported music blocked: "+done["error"].toString()+" "+done["status"].toString());
            const auto after=current();require(Edit::filmEnd(after)==12000,"actual film duration incorrect");
            QJsonObject music;int count=0;
            for(auto v:after["clips"].toArray()){
                const auto c=v.toObject();if(MusicPlacement::standaloneAudio(c)){music=c;++count;}
                if(c["track"]=="video")require(c["volume"].toDouble(1)==1.&&!c["audioDetached"].toBool(),"original voice changed");
            }
            require(count==1&&MusicPlacement::rowMatches(music,auth),"actual exact bed/volume/interval missing");
            QJsonObject receipt;for(auto v:done["commands"].toArray()){
                const auto c=v.toObject();if(c["type"]=="addClip"&&c["track"]=="audio")
                    receipt=db.get("importedMusicReceipts",id+"/"+c["stepId"].toString());
            }
            require(!receipt.isEmpty()&&receipt["rowId"]==music["id"]&&receipt["rowHash"]==ScopeEvidence::snapshotHash(music),"native atomic row receipt missing");
            if(!legacy)require(!db.get("creativePublicationReceipts",id).isEmpty(),"creative publication receipt missing");
            capture(name+"-receipt",receipt);
            capture(name+"-actual",after);
            require(!replacing||ScopeEvidence::referenceRow(after,"original-music-row").isEmpty(),"replacement retained old music");
            const auto out=qEnvironmentVariable("ANTCUT_MUSIC_CAPTURE");const auto file=out.isEmpty()?tmp.filePath(name+".mp4"):QDir(out).filePath(name+".mp4");
            studio.exportTo(QUrl::fromLocalFile(file));require(studio.error().isEmpty(),studio.error());
            spin([&]{return QFileInfo(file).size()>0&&!media.exporting()&&!studio.busy();});
            studio.undoRound();require(current()["clips"]==before["clips"]&&current()["assets"]==before["assets"],"one undo did not restore exact original");
            if(legacy){ // direct two-step legacy history may redo each step separately
                for(int i=0;i<3&&current()["clips"]!=after["clips"];++i)studio.redo();
            }else studio.redo();
            require(current()["clips"]==after["clips"]&&current()["assets"]==after["assets"],"redo did not restore exact music");
            studio.goHome();studio.openProject(pid);require(current()["clips"]==after["clips"],"reopen changed bed");
            for(auto f:files)require(digest(f)==hashes[QFileInfo(f).fileName()],"source file changed");
            std::cerr<<"PASS "<<name.toStdString()<<" exact native bed receipt, original gain, 12s export, undo/redo/reopen\n";
        };
        positive(false);
        if(!legacy){
            const auto replaceBase=fresh("replace old music",true,true);
            const QString replaceRequest="把已有素材剪成一条12秒产品介绍，保留原声音量不变。将素材库里的bed.wav用作背景配乐，替换现有配乐，0秒开始持续12秒，配乐音量25%。不要导出。";
            auto unmarked=replaceBase;auto rr=unmarked["clips"].toArray();auto old=rr.last().toObject();old.remove("libraryAudioKind");rr[rr.size()-1]=old;unmarked["clips"]=rr;
            require(MusicPlacement::authority(replaceRequest,unmarked)["state"]=="invalid","unmarked interview/effect guessed as old music");
            auto doubled=replaceBase;auto rows=doubled["clips"].toArray();auto extra=rows.last().toObject();extra["id"]="other-old-row";rows.append(extra);doubled["clips"]=rows;
            require(MusicPlacement::authority(replaceRequest,doubled)["state"]=="invalid","two old music roles guessed");
            const auto namedOld=replaceRequest;QString explicitlyNamed=namedOld;explicitlyNamed.replace("替换现有配乐","替换原来的old.wav");
            require(MusicPlacement::authority(explicitlyNamed,unmarked)["state"]=="known","explicit named old audio not bound");
            const auto unrelatedGain=QString("将素材库里的bed.wav用作背景配乐，0秒开始持续12秒，第二段视频音量25%。");
            require(MusicPlacement::authority(unrelatedGain,replaceBase)["state"]=="invalid","unrelated video gain granted music authority");
            positive(true);
        }
        if(!legacy){
            const auto before=fresh("unmet other effect",false,false);
            const auto prompt=request+QString("画面加淡入淡出。");
            const auto id=submit(prompt);wait(id);require(ep.pending,"unmet creative effect did not plan");
            const auto granted=proposal(.25,"bed.wav");
            const auto failed=run(id,granted,true);capture("scratch-partial-not-public",failed);
            bool receipt=false;for(auto v:failed["commands"].toArray()){const auto c=v.toObject();if(c["track"]=="audio")receipt|=!db.get("importedMusicReceipts",id+"/"+c["stepId"].toString()).isEmpty();}
            require(failed["status"]=="failed"&&receipt&&failed["outcomeMissing"].toArray().contains("fade")&&
                !failed["outcomePartial"].toBool()&&!failed["error"].toString().contains("已有修改保存")&&
                ScopeEvidence::snapshotHash(current())==ScopeEvidence::snapshotHash(before)&&!db.hasRoundEdits(pid,id),
                "scratch actual music receipt was treated as public save or missing effect completed");
            std::cerr<<"PASS actual scratch audio receipt but missing other requirement: original publicly unchanged, truthful failure\n";
        }
        for(auto kind:QStringList{"wrong-gain","wrong-target","no-add","missing-audio"}){
            const bool second=kind=="wrong-target";const auto before=fresh(kind,second,false);
            const auto prompt=kind=="no-add"?QString("把已有素材剪成一条12秒产品介绍，保留原声音量不变，不要新增配乐，不要导出。"):
                second?QString("把已有素材剪成一条12秒产品介绍，保留原声音量不变。将素材库里的bed.wav用作背景配乐，0秒开始持续12秒，配乐音量25%。不要导出。"):request;
            const auto id=submit(prompt);wait(id);require(ep.pending,"negative fixture no actual planner");
            const auto bad=proposal(kind=="wrong-gain"?.5:.25,second?"old.wav":"bed.wav",false,kind!="missing-audio");
            const auto done=run(id,bad,false);capture(kind+"-terminal",done);
            require(done["status"]!="completed"&&ScopeEvidence::snapshotHash(current())==ScopeEvidence::snapshotHash(before)&&
                !db.hasRoundEdits(pid,id)&&db.get("creativePublicationReceipts",id).isEmpty()&&!done["outcomePartial"].toBool()&&
                !done["error"].toString().contains("已有修改保存"),"unauthorized/incorrect music saved or claimed complete: "+kind);
        }
        const auto ambiguous=fresh("multiple imported audio ambiguity",true,false);
        auto id=submit(request);wait(id);require(ep.pending,"ambiguity fixture no actual planner");
        const auto done=run(id,proposal(.25,"bed.wav"),false);
        require(done["status"]=="awaiting_input"&&ScopeEvidence::snapshotHash(current())==ScopeEvidence::snapshotHash(ambiguous)&&
            !db.hasRoundEdits(pid,id),"ambiguous multiple music guessed or wrote");
        std::cerr<<"PASS bounded wrong gain/target/no-add/missing audio and ambiguous multiple sources no-write/no-false-success\n";
        return 0;
    }catch(const std::exception&e){std::cerr<<e.what()<<"\n";return 1;}
}
