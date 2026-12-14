// Reuse the real loopback/MP4/synthetic image fixture primitives, not a
// fake host. These independent ordinary creation turns have no rebuild
// target, no prior confirmation and no external provider.
#define main provider_rebuild_fixture_main
#include "provider_rebuild_actual.cpp"
#undef main
#include <QPointer>

namespace {
bool probe(const Capture&c,QTcpSocket*s){
    if(c.system!="Answer in plain English.")return false;
    require(c.images.size()==1&&c.images.first().size()==QSize(120,60),"actual synthetic provider probe shape");
    QStringList colors;const auto image=c.images.first();
    for(int n=0;n<3;++n){
        const auto x=image.pixelColor(20+n*40,30);
        if(x.red()>150&&x.green()>150&&x.blue()<70)colors<<"yellow";
        else if(x.red()>x.green()+40&&x.red()>x.blue()+40)colors<<"red";
        else if(x.green()>x.red()+40&&x.green()>x.blue()+40)colors<<"green";
        else if(x.blue()>x.red()+40&&x.blue()>x.green()+40)colors<<"blue";
        else require(false,"actual randomized provider probe color");
    }
    require(QSet<QString>(colors.begin(),colors.end()).size()==3,"probe colors must differ");
    Loopback::replyObject(s,{{"choices",QJsonArray{QJsonObject{{"message",QJsonObject{{"content",colors.join(", ")}}}}}}});
    return true;
}
QString actualColor(const QImage&image){
    require(!image.isNull(),"source pixels missing");
    int counts[3]={0,0,0},total=0;
    for(int y=0;y<image.height();y+=qMax(1,image.height()/48))for(int x=0;x<image.width();x+=qMax(1,image.width()/48)){
        const auto c=image.pixelColor(x,y);++total;
        if(c.red()>c.green()+45&&c.red()>c.blue()+45)++counts[0];
        else if(c.green()>c.red()+45&&c.green()>c.blue()+45)++counts[1];
        else if(c.blue()>c.red()+45&&c.blue()>c.green()+45)++counts[2];
    }
    int best=0;for(int k=1;k<3;++k)if(counts[k]>counts[best])best=k;
    require(counts[best]*5>=total&&counts[best]>4*(counts[(best+1)%3]+counts[(best+2)%3]),
        "actual source is not one observed synthetic primary color");
    return QStringList{"OBSERVED_RED","OBSERVED_GREEN","OBSERVED_BLUE"}[best];
}
QString sha(const QString&path){QFile file(path);require(file.open(QIODevice::ReadOnly),"actual fixture hash");
    QCryptographicHash h(QCryptographicHash::Sha256);require(h.addData(&file),"actual fixture SHA");return QString::fromLatin1(h.result().toHex());}
void runWhole(const QString&scenario,bool negatives){
    QTemporaryDir tmp;require(tmp.isValid(),"isolated whole fixture");
    const auto red=video(tmp,"PRIVACY_RED_SOURCE.mp4","red"),blue=video(tmp,"PRIVACY_BLUE_SOURCE.mp4","blue"),
        green=video(tmp,"PRIVACY_GREEN_SOURCE.mp4","green"),peer=video(tmp,"PRIVACY_PEER_SOURCE.mp4","yellow");
    MediaEngine media;Studio studio(tmp.filePath("store"),&media);Store db(tmp.filePath("store"));Loopback ep;
    require(studio.saveConnection({{"id","whole-provider"},{"name","fixture"},{"kind","api"},{"model","mimo-fixture"},
        {"vision",true},{"visionModel","mimo-fixture"},{"endpoint",ep.url()}}),studio.error());
    studio.newProject("PRIVACY_OTHER_PROJECT");const auto peerId=studio.projectId();
    studio.importUrls({QUrl::fromLocalFile(peer)});waitFor([&]{return studio.timelineClips().size()==1;},"peer import");
    studio.newProject("Ordinary current synthetic composition");const auto pid=studio.projectId();studio.setActiveConnectionId("whole-provider");
    studio.importUrls({QUrl::fromLocalFile(red),QUrl::fromLocalFile(blue),QUrl::fromLocalFile(green)});
    waitFor([&]{return studio.timelineClips().size()==3&&!studio.busy();},"actual original imports");
    auto initial=db.get("documents",pid);QJsonObject actualFiles;QString redId,blueId,greenId;
    auto assets=initial.value("assets").toArray();
    for(auto v:assets){const auto a=v.toObject();const auto path=QFileInfo(a.value("path").toString()).canonicalFilePath();
        if(path==QFileInfo(red).canonicalFilePath())redId=a.value("id").toString();
        else if(path==QFileInfo(blue).canonicalFilePath())blueId=a.value("id").toString();
        else if(path==QFileInfo(green).canonicalFilePath())greenId=a.value("id").toString();
        actualFiles[a.value("id").toString()]=path;
    }
    require(!redId.isEmpty()&&!blueId.isEmpty()&&!greenId.isEmpty(),"real current source identities missing");
    const auto audioId=newId();
    const auto WAV=tmp.filePath("PRIVACY_UNUSED_SOUND.wav");
    require(QProcess::execute("ffmpeg",{"-nostdin","-v","error","-f","lavfi","-i","sine=frequency=880:duration=1",
        "-c:a","pcm_s16le",WAV})==0,"actual unrelated imported WAV");
    assets.append(QJsonObject{{"id",audioId},{"kind","audio"},{"name","PRIVACY_UNUSED_SOUND"},{"path",WAV},{"durationMs",1000},{"imported",true}});
    initial["assets"]=assets;
    const bool partial=scenario=="timeline",empty=scenario=="empty";
    QJsonArray clips;for(auto v:initial.value("clips").toArray()){
        auto row=v.toObject();const auto aid=row.value("assetId").toString();
        if(empty||aid==greenId||(!partial&&aid==blueId))continue;
        if(partial){row["inMs"]=500;row["durationMs"]=1500;row["sourceDurationMs"]=1500;row["startMs"]=clips.size()*1500;}
        clips.append(row);
    }
    // Ordinary assembly may not delete existing markers; the source
    // projection unit separately carries a private marker canary.
    initial["clips"]=clips;initial["markers"]=QJsonArray{};
    db.saveDocument(initial);
    db.put("chat/"+pid,"old-peer",QJsonObject{{"id","old-peer"},{"role","user"},{"text","PRIVACY_OLD_CHAT"},{"status","done"}});
    studio.goHome();studio.openProject(pid);studio.setActiveConnectionId("whole-provider");
    initial=db.get("documents",pid);
    const QString owner=partial?"剪一条1.4秒的活动纪念，整体节奏轻快。不要导出。":
        empty?"把这些素材剪成一条1.4秒的活动纪念。不要导出。":
              "从本项目素材库筛选合适开场的画面，剪成一条1.4秒的活动纪念。不要导出。";
    require(ProviderWholeScope::purpose(owner).valid(),"test must be a current structural whole creation");
    int plans=0,verifies=0,reviews=0,sourcePosts=0;QSet<QString> colors;QString selected;
    ep.received=[&](const Capture&c,QTcpSocket*s){
        if(probe(c,s))return;
        require(!containsPrivate(c.context)&&!encoded(c.context).contains("providerWholeScopeAtSend")&&
            !encoded(c.context).contains("semanticHash"),"actual provider received unrelated path/name/history or private scope");
        if(c.context.value("prompt").isString()){
            require(c.context.value("prompt")==owner,"actual only current owner");
            const auto proj=c.context.value("project").toObject();
            require(proj.value("id")==pid&&proj.value("id")!=peerId&&!c.context.value("timelineRebuild").toBool(),"must be an ordinary current project plan");
            if(c.context.value("executionMode")=="verify"){
                ++verifies;const auto out=proj.value("clips").toArray();
                require(out.size()==1&&out.first().toObject().value("assetId")==selected,"actual own native saved proof missing");
                Loopback::answer(s,{{"reply","已核对实际画面"},{"commands",QJsonArray{}},{"completionCheck",QJsonObject{{"status","passed"},{"summary","实际选择通过"}}}});return;
            }
            ++plans;const auto refs=c.context.value("analysis").toArray(),rows=proj.value("assets").toArray();
            const int expected=partial?2:3;
            require(refs.size()==expected&&rows.size()==expected,"whole scope missing or widened current native source set");
            for(auto v:rows){const auto a=v.toObject();require(a.value("id")!=audioId&&!a.contains("name")&&
                (!partial||a.value("id")!=greenId),"unplaced audio/video or unrelated display name exposed");}
            for(auto v:refs){const auto ref=v.toObject();
                const auto range=QJsonArray{QJsonObject{{"startMs",partial?500:0},{"endMs",partial?2000:3000}}};
                require(ref.value("sourceRanges")==range&&ref.value("assetId")!=audioId,"actual scoped source interval widened");
                for(auto f:ref.value("analysis").toObject().value("segments").toArray())
                    if(f.toObject().value("description").toString().contains("OBSERVED_BLUE"))selected=ref.value("assetId").toString();
            }
            require(selected==blueId&&colors.contains("OBSERVED_RED")&&colors.contains("OBSERVED_BLUE")&&
                (partial?!colors.contains("OBSERVED_GREEN"):colors.contains("OBSERVED_GREEN")),"source selection lacks actual scoped pixels");
            Loopback::answer(s,{{"reply","按实际蓝色画面剪辑"},{"commands",QJsonArray{QJsonObject{{"type","assembleVideo"},{"segments",QJsonArray{
                QJsonObject{{"assetId",selected},{"inMs",500},{"durationMs",1400}}}}}}}});return;
        }
        if(c.context.value("timeline").isObject()&&c.context.value("technicalReview").isObject()){
            ++reviews;require(c.context.value("intent")==owner&&!c.images.isEmpty(),"actual whole review missing");
            bool blueSeen=false;for(const auto&image:c.images)blueSeen|=colorFraction(image,true)>.3;
            require(blueSeen,"review must contain actual selected current image");
            Loopback::answer(s,{{"approved",true},{"summary","实际成片通过"},{"fix",""}});return;
        }
        require(!c.images.isEmpty(),"unexpected source request without actual frames");++sourcePosts;
        QJsonArray descriptions;for(const auto &img:c.images){const auto label=actualColor(img);colors.insert(label);descriptions.append(label);}
        Loopback::answer(s,{{"descriptions",descriptions}});
    };
    require(studio.send(owner),studio.error());
    waitFor([&]{return !ep.error.isEmpty()||terminal(jobFor(db,pid,owner));},"ordinary whole terminal",120000);
    require(ep.error.isEmpty(),ep.error);
    const auto job=jobFor(db,pid,owner),after=db.get("documents",pid);
    require(job.value("status")=="completed",QStringLiteral("ordinary whole failed: ")+job.value("error").toString());
    require(job.value("providerWholeScopeAtSend").isObject()&&!job.value("timelineRebuildTarget").isString()&&
        plans==1&&verifies>=1&&reviews>=1&&db.hasRoundEdits(pid,job.value("id").toString()),
        "native ordinary current plan/verify/review did not complete");
    for(auto v:job.value("analysis").toArray()){const auto r=v.toObject();const auto aid=r.value("assetId").toString();
        require(actualFiles.contains(aid)&&r.value("contentId")==sha(actualFiles.value(aid).toString()),"actual source record SHA must equal native input bytes");}
    const auto finalClips=after.value("clips").toArray();
    require(finalClips.size()==1&&finalClips.first().toObject().value("assetId")==blueId&&
        finalClips.first().toObject().value("inMs")==500&&finalClips.first().toObject().value("durationMs")==1400,"actual native selection/range differs");
    const auto mp4=tmp.filePath("whole.mp4");studio.exportTo(QUrl::fromLocalFile(mp4));
    waitFor([&]{return QFileInfo(mp4).size()>0&&!media.exporting();},"actual native MP4");
    checkImageExport(mp4);studio.undo();
    require(db.get("documents",pid).value("clips")==initial.value("clips"),"one native undo did not restore original");
    std::cerr<<"WHOLE_ACTUAL "<<scenario.toStdString()<<" sources="<<colors.size()<<" source_posts="<<sourcePosts<<" plan="<<plans<<" verify="<<verifies<<" review="<<reviews<<" actual_sha=1 undo=1\n";
    if(!negatives)return;
    int negativeIndex=0;
    for(const auto&prompt:QStringList{
        "明天把这些素材剪成一条活动纪念。","字幕写成“把这些素材剪成一条活动纪念”。",
        "先别动时间线，只看看。","把其他项目素材剪成一条活动纪念。","你觉得接下来怎么弄比较好？"}){
        ++negativeIndex;const auto before=ScopeEvidence::snapshotHash(db.get("documents",pid));const auto beforePosts=ep.posts.size();
        ep.received=[&](const Capture&c,QTcpSocket*s){
            if(probe(c,s))return;
            const auto capture=qEnvironmentVariable("ANTCUT_WHOLE_CAPTURE");
            if(!capture.isEmpty()){
                QFile f(QDir(capture).filePath(QString("negative-%1-post-%2.json").arg(negativeIndex).arg(ep.posts.size())));
                require(f.open(QIODevice::WriteOnly)&&f.write(c.rawBody)==c.rawBody.size(),"synthetic exact outbound capture failed");
            }
            require(c.images.isEmpty()&&!containsPrivate(c.context)&&c.context.value("analysis").toArray().isEmpty(),
                QString("negative exposure: %1 images=%2 context=%3").arg(prompt).arg(c.images.size()).arg(encoded(c.context).left(1800)));
            Loopback::answer(s,{{"reply","请明确当前操作"},{"commands",QJsonArray{}}});
        };
        if(studio.send(prompt))waitFor([&]{return !ep.error.isEmpty()||terminal(jobFor(db,pid,prompt));},"negative terminal");
        else studio.clearError();
        require(ep.error.isEmpty(),ep.error);
        const auto rejected=jobFor(db,pid,prompt);
        require(!rejected.value("providerWholeScopeAtSend").isObject()&&
            ScopeEvidence::snapshotHash(db.get("documents",pid))==before,"negative whole grant or write");
        if(negativeIndex==4){
            require(ep.posts.size()==beforePosts&&rejected.value("status")=="awaiting_input"&&
                rejected.value("reply").toString().contains("目标项目"),"foreign project must clarify before any outbound request");
            const auto capture=qEnvironmentVariable("ANTCUT_WHOLE_CAPTURE");
            if(!capture.isEmpty()){
                QFile f(QDir(capture).filePath("negative-4-no-post.json"));
                const auto evidence=QJsonDocument(QJsonObject{{"owner",prompt},{"postsBefore",beforePosts},{"postsAfter",ep.posts.size()},
                    {"status",rejected.value("status")},{"reply",rejected.value("reply")},{"projectUnchanged",true}}).toJson(QJsonDocument::Indented);
                require(f.open(QIODevice::WriteOnly)&&f.write(evidence)==evidence.size(),"negative local denial evidence capture");
            }
            std::cerr<<"WHOLE_ACTUAL foreign_scope provider_posts=0 local_target_clarification=1 public_unchanged=1\n";
        }
    }
    std::cerr<<"WHOLE_ACTUAL five negatives no source/no write\n";
    for(bool cancel:{false,true}){
        const QString stale=cancel?"把这些素材剪成一条旅行纪念。":"把这些素材剪成一条运动日常。";
        // Force a fresh real decode rather than an already successful
        // same-content source cache; all files remain synthetic.
        video(tmp,QFileInfo(red).fileName(),cancel?"green":"red");
        video(tmp,QFileInfo(blue).fileName(),cancel?"blue":"green");
        QPointer<QTcpSocket> held;Capture heldCapture;
        ep.received=[&](const Capture&c,QTcpSocket*s){
            if(probe(c,s))return;
            require(!c.images.isEmpty()&&!c.context.value("prompt").isString(),"late-result test must hold an actual native source observation");
            held=s;heldCapture=c;
        };
        const auto before=ScopeEvidence::snapshotHash(db.get("documents",pid));
        require(studio.send(stale),studio.error());
        waitFor([&]{return !ep.error.isEmpty()||!held.isNull()||terminal(jobFor(db,pid,stale));},"hold actual source");
        require(ep.error.isEmpty()&&!held.isNull(),"actual source POST missing");
        const auto posts=ep.posts.size();const auto running=jobFor(db,pid,stale);
        if(cancel)studio.cancelJob(running.value("id").toString());
        else{
            // Same path/size and restored mtime. Native ctime changes;
            // source identity still originated in the independent SHA worker.
            const QFileInfo initialInfo(red);const auto oldSize=initialInfo.size();const auto oldTime=initialInfo.lastModified();
            const auto signature=analysisFileSignature(red),beforeHash=sha(red);QThread::msleep(20);
            QFile f(red);require(f.open(QIODevice::ReadWrite)&&f.seek(oldSize-1),"same-size source edit");
            auto b=f.read(1);require(b.size()==1&&f.seek(oldSize-1),"source byte");
            b[0]=char(uchar(b[0])^1);require(f.write(b)==1&&f.flush()&&f.setFileTime(oldTime,QFileDevice::FileModificationTime),"restore mtime");f.close();
            const QFileInfo changed(red);
            require(changed.size()==oldSize&&changed.lastModified()==oldTime&&sha(red)!=beforeHash&&
                analysisFileSignature(red)!=signature,"explicit same-size/mtime source drift control");
        }
        if(!held.isNull()&&held->state()==QAbstractSocket::ConnectedState){
            QJsonArray descriptions;for(int i=0;i<heldCapture.images.size();++i)descriptions.append("old observation");
            Loopback::answer(held,{{"descriptions",descriptions}});
        }
        waitFor([&]{return !ep.error.isEmpty()||terminal(jobFor(db,pid,stale));},"late-result terminal");
        require(ep.error.isEmpty(),ep.error);
        const auto result=jobFor(db,pid,stale);
        require(result.value("status")==QString(cancel?"cancelled":"failed")&&ep.posts.size()==posts&&
            ScopeEvidence::snapshotHash(db.get("documents",pid))==before,"late source result changed project or sent another payload");
        std::cerr<<"WHOLE_ACTUAL "<<(cancel?"cancelled":"same-size-restored-mtime-drift")<<" additional_posts=0 public_unchanged=1\n";
    }
}
}
int main(int argc,char**argv){
    QGuiApplication app(argc,argv);app.setQuitOnLastWindowClosed(false);
    for(auto k:{"ANTCUT_TYPED_INTENT_ENABLE","ANTCUT_STRUCTURED_INTENT_ENABLE","ANTCUT_CREATIVE_DRAFT_ENABLE",
        "ANTCUT_OWNER_ROUTE_ENABLE","ANTCUT_CLAUSE_AUTHORITY_ENABLE","ANTCUT_READ_EVIDENCE_SELECTION_ENABLE","ANTCUT_OBSERVATION_NECESSITY_ENABLE"})
        qputenv(k,"0");
    try{runWhole("timeline",true);runWhole("empty",false);runWhole("explicit-bin",false);return 0;}
    catch(const std::exception&e){std::cerr<<"provider whole actual: "<<e.what()<<"\n";return 1;}
}
