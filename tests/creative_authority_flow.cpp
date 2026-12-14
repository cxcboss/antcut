// Real Studio::send + actual source study + loopback. The plans in this test
// are deterministic contract fixtures, NOT a real external model score.
#define main prior_chat_routing_main
#include "chat_routing.cpp"
#undef main
#include "creativeauthority.h"
#include "editplan.h"
#include "typedintent.h"
#include "scopeevidence.h"
#include "core/edits.h"
#include "core/store.h"
#include <QCryptographicHash>
#include <QFile>
#include <QDir>
#include <iostream>

namespace {
QString json(const QJsonObject&o){return QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Compact));}
QString digest(const QString&path){QFile f(path);require(f.open(QIODevice::ReadOnly),"source not readable");QCryptographicHash h(QCryptographicHash::Sha256);require(h.addData(&f),"source digest failed");return QString::fromLatin1(h.result().toHex());}
bool terminal(const QJsonObject&j){return QStringList{"completed","failed","cancelled","paused","awaiting_input"}.contains(j["status"].toString());}
void spin(const std::function<bool()>&ready,int ms=90000,std::source_location caller=std::source_location::current()){
    QElapsedTimer elapsed;elapsed.start();
    while(!ready()){require(elapsed.elapsed()<ms,QString("timeout at line %1").arg(caller.line()));QCoreApplication::processEvents(QEventLoop::AllEvents,20);QThread::msleep(4);}
}
void capture(const QString&name,const QJsonObject&value){
    const auto out=qEnvironmentVariable("ANTCUT_CREATIVE_CAPTURE_DIR");if(out.isEmpty())return;
    QDir().mkpath(out);QFile f(QDir(out).filePath(name+".json"));require(f.open(QIODevice::WriteOnly),"capture write");f.write(QJsonDocument(value).toJson(QJsonDocument::Indented));
}
QSet<QString> jobIds(Store&db){QSet<QString> out;for(auto v:db.list("jobs"))out.insert(v.toObject()["id"].toString());return out;}
QString findJob(Store&db,const QString&pid,const QString&prompt,const QSet<QString>&before){
    for(auto v:db.list("jobs")){
        const auto j=v.toObject();
        if(j["scope"]==pid&&j["prompt"]==prompt&&!before.contains(j["id"].toString()))return j["id"].toString();
    }return {};
}
QJsonObject visual(const QJsonObject&doc,int i){return doc["clips"].toArray().at(i).toObject();}
bool hasForbiddenKeys(const QJsonValue&v){
    if(v.isArray()){for(auto x:v.toArray())if(hasForbiddenKeys(x))return true;return false;}
    if(!v.isObject())return false;
    const auto o=v.toObject();for(auto it=o.constBegin();it!=o.constEnd();++it)
        if(QStringList{"path","sourcePath","filePath","proxyPath","sourceDescriptors","sourceProof","apiKey","history","conversation","memories","manualEdits","typedIntentContract"}.contains(it.key())||hasForbiddenKeys(it.value()))return true;
    return false;
}
}

int main(int argc,char**argv){
    QGuiApplication app(argc,argv);app.setQuitOnLastWindowClosed(false);
    try{
        require(CreativeAuthority::enabled()&&TypedIntent::structuredEnabled(),"enable developer gates");
        QTemporaryDir tmp;require(tmp.isValid(),"fixture unavailable");
        if(qEnvironmentVariableIsSet("ANTCUT_CREATIVE_KEEP_FIXTURE")){tmp.setAutoRemove(false);std::cerr<<"isolated fixture "<<tmp.path().toStdString()<<"\n";}
        const auto folder=tmp.filePath("media");QDir().mkpath(folder);
        const QStringList colors{"red","blue","green","yellow"};QStringList paths,hashes;
#ifdef Q_OS_WIN
        const QString encoder="libopenh264";
#else
        const QString encoder="libx264";
#endif
        for(int i=0;i<colors.size();++i){
            auto path=QDir(folder).filePath(QString("observed-%1.mp4").arg(colors[i]));
            require(QProcess::execute("ffmpeg",{"-nostdin","-v","error","-f","lavfi","-i",QString("color=%1:s=320x180:r=30:d=4").arg(colors[i]),
                "-f","lavfi","-i",QString("sine=frequency=%1:sample_rate=48000:duration=4").arg(320+140*i),
                "-c:v",encoder,"-pix_fmt","yuv420p","-c:a","aac","-t","4",path})==0,"fixture generation failed");
            paths.append(path);hashes.append(digest(path));
        }
        const auto root=tmp.filePath("studio");MediaEngine media;Studio studio(root,&media);Store db(root);Endpoint ep;
        require(studio.saveConnection({{"id","creative-loopback"},{"name","creative fixture"},{"kind","api"},{"model","model-alpha"},{"vision",false},{"endpoint",ep.url()}}),studio.error());
        studio.newProject("原创素材");QVariantList urls;for(const auto&p:paths)urls.append(QUrl::fromLocalFile(p));
        studio.importUrls(urls);spin([&]{return studio.timelineClips().size()==4;});
        const auto seed=db.get("documents",studio.project()["id"].toString());
        auto fixture=seed;fixture["width"]=320;fixture["height"]=180;fixture["fps"]=30;fixture["fpsAutomatic"]=false;fixture["formatManual"]=true;
        QJsonArray normalized;
        for(int i=0;i<4;++i){auto c=visual(fixture,i);c["startMs"]=i*4000;c["durationMs"]=4000;c["inMs"]=0;normalized.append(c);}
        fixture["clips"]=normalized;
        auto fresh=[&](QString name,bool empty=true){
            auto doc=fixture;doc["id"]=newId();doc["revision"]=0;doc["name"]=name;
            if(empty)doc["clips"]=QJsonArray{};
            db.saveDocument(doc);studio.openProject(doc["id"].toString());studio.setActiveConnectionId("creative-loopback");
            return db.get("documents",doc["id"].toString());
        };
        auto current=[&](const QString&pid){return db.get("documents",pid);};
        auto freshJob=[&](const QJsonObject&before,const QString&p){
            const auto pid=before["id"].toString();const auto previous=jobIds(db);require(studio.send(p),studio.error());
            QString id;spin([&]{id=findJob(db,pid,p,previous);return !id.isEmpty();});
            return id;
        };
        auto answer=[&](QJsonObject o){ep.answer(5,0,json(o));};
        if(argc==2&&QString::fromUtf8(argv[1])=="--read-only"){
            const auto initial=fresh("read-only state and content evidence",false);
            const auto pid=initial["id"].toString();
            auto replies=[&](const QString&id){
                QJsonArray out;for(auto v:db.list("chat/"+pid)){const auto m=v.toObject();
                    if(m["role"]=="assistant"&&m["jobId"]==id)out.append(m);}
                return out;
            };
            const QList<QPair<QString,QString>> metadata{
                {"现在时间线上有几段？","目前有4段视频。"},
                {"这几个素材是什么编码？","当前工程记录没有编码字段，无法确认。"},
                {"各素材叫什么名字？","observed-red.mp4、observed-blue.mp4、observed-green.mp4、observed-yellow.mp4。"},
                {"请确认一下工程的视频分辨率","320×180。"},
                {"第四段的入点与时长分别是多少？","入点0ms，4秒。"},
                {"如何关闭第二段的原音？","在片段音量中设为0。"},
                {"当前工程叫什么名字？","read-only state and content evidence。"},
                {"我晚点打算给这段加速，先告诉我目前总时长","现在总时长16秒。"},
                {"之后是否剪短我再决定，目前一共有几段视频？","目前4段。"},
                {"先告诉我现在的时长，等我确定秒数后再裁剪","现在16秒。"},
                {"以后会重新剪这条片子，现在只核对素材的入点","四段当前源入点均为0。"},
                {"将来我们会重新调整播放速度，目前只查一下第四个视频的入点","第四段0ms。"},
                {"打算稍后处理片段，当下仅核查第一段从哪里开始","第一段从源0ms开始。"},
                {"我下次会设置不同音量，这次只想确认一下第二段当前音量","当前线性音量1。"},
                {"关于以后如何剪辑由我决定，本次查看三段视频的当前时长","4秒。"}
            };
            for(const auto&item:metadata){
                const auto base=current(pid);const auto posts=ep.models.size();
                require(TypedIntent::readOnlyRequest(item.first)&&!TypedIntent::readNeedsContent(item.first),
                    "metadata speech act misclassified: "+item.first);
                const auto id=freshJob(base,item.first);spin([&]{return ep.pending||terminal(db.get("jobs",id));});
                auto minimal=ep.lastPlan;const auto contract=minimal.take("typedIntentContract").toObject();
                require(ep.pending&&ep.lastPlan["executionMode"]=="propose"&&!ep.lastPlan["sourceStudy"].toBool()&&
                    ep.lastPlan["analysis"].toArray().isEmpty()&&!hasForbiddenKeys(minimal)&&!hasForbiddenKeys(contract)&&
                    contract["mode"]=="propose"&&!contract.contains("nativeCommands")&&!contract.contains("intentSpec"),
                    "metadata needlessly requested source analysis/private data: "+item.first);
                const auto binding=contract.value("binding");
                const auto projected=ep.lastPlan["project"].toObject();const auto facts=projected["assets"].toArray();
                capture(QString("metadata-preassert-%1").arg(posts),ep.lastPlan);
                const bool projectOnly=item.first.contains("当前工程")||item.first.contains("工程的视频分辨率");
                const bool help=item.first.startsWith("如何");
                if(projectOnly)
                    require(facts.isEmpty()&&!projected.contains("clips"),"project-only metadata unnecessarily exposed source rows");
                else if(!help)require(facts.size()==4,"actual requested metadata asset count missing: "+item.first+" "+json(projected));
                // A pure operator tutorial is answerable without inspecting
                // source contents; if a target is needed, only public metadata
                // may be supplied. Never require unrelated private context.
                else for(auto v:facts)require(!v.toObject().contains("name"),"unrequested help source name leaked");
                if(item.first.contains("编码"))for(auto v:facts){
                    const auto row=v.toObject();require(!row.contains("videoCodec")&&row["unknownMetadataFields"].toArray().contains("videoCodec"),
                        "unrecorded codec must be explicitly unknown");
                }
                if(item.first.contains("各素材"))require(facts.at(0).toObject()["name"]=="observed-red.mp4"&&
                    facts.at(3).toObject()["name"]=="observed-yellow.mp4","actual asset display names missing");
                if(item.first.contains("当前工程"))require(projected["name"]==initial["name"],"actual current project name missing");
                if(!item.first.contains("名字"))require((facts.isEmpty()||!facts.at(0).toObject().contains("name"))&&!projected.contains("name"),"unrequested private names leaked");
                capture(QString("metadata-request-%1").arg(posts),ep.lastPlan);
                answer({{"reply",item.second},{"commands",QJsonArray{}},{"intentEvidence",QJsonArray{}},
                    {"intentSpec",QJsonObject{{"schema_version",1},{"binding",binding},{"kind","query"},{"objective",item.first},
                        {"target_ids",QJsonArray{}},{"commands",QJsonArray{}},{"postconditions",QJsonArray{}},
                        {"export_ticket_id",QJsonValue::Null},{"clarification",QJsonValue::Null}}}});
                spin([&]{return terminal(db.get("jobs",id));});const auto done=db.get("jobs",id);
                require(done["status"]=="completed"&&done["phase"]=="已答复"&&done["reply"].toString().startsWith(item.second)&&
                    replies(id).size()==1&&replies(id).at(0).toObject()["terminalKind"]=="answer"&&
                    ScopeEvidence::snapshotHash(current(pid))==ScopeEvidence::snapshotHash(base)&&ep.models.size()==posts+1,
                    "metadata reply not exact/no-write: "+item.first+" "+done["error"].toString());
            }
            for(const auto&prompt:QStringList{"先把第二个视频裁短1秒，再说说它现在多长","先告诉我总时长，然后直接把第二个视频裁短1秒","现在把第二个视频静音，然后说说原声状态","先把第二个视频裁短1秒，然后只检查它当前的时长","第二段原声静音，然后只核对当前音量"}){
                const auto base=current(pid);
                require(!TypedIntent::readOnlyRequest(prompt),"same-turn positive edit reduced to read only");
                const auto id=freshJob(base,prompt);spin([&]{return ep.pending||terminal(db.get("jobs",id));});
                require(ep.pending,"same-turn edit has no safe proposal route");
                if(ep.lastPlan["executionMode"]=="propose"){
                    answer({{"reply","现在时长16秒。"},{"commands",QJsonArray{}},{"intentEvidence",QJsonArray{}},
                        {"intentSpec",QJsonObject{{"schema_version",1},{"binding",ep.lastPlan["typedIntentContract"].toObject().value("binding")},
                            {"kind","query"},{"objective",prompt},{"target_ids",QJsonArray{}},{"commands",QJsonArray{}},{"postconditions",QJsonArray{}},
                            {"export_ticket_id",QJsonValue::Null},{"clarification",QJsonValue::Null}}}});
                }else answer({{"reply","现在时长16秒。"},{"commands",QJsonArray{}},{"readOnlyDisposition","answer"}});
                spin([&]{return terminal(db.get("jobs",id));});
                require(db.get("jobs",id)["status"]!="completed"&&ScopeEvidence::snapshotHash(current(pid))==ScopeEvidence::snapshotHash(base),
                    "same-turn required edit falsely completed by a numerical answer");
            }
            // A true perceptual/semantic question gets actual source
            // observations, unlike a document-state/operation-how-to query.
            const QList<QPair<QString,QString>> perceptual{
                {"第二个视频的画面里出现了什么颜色？","第二段为蓝色画面。"},
                {"这些视频的原声里能听到什么？","这些素材包含音调不同的持续声音。"}
            };
            auto contentTurn=[&](const QString&prompt,const QJsonObject&response,const QString&expected){
                const auto base=current(pid);const auto posts=ep.models.size();
                require(TypedIntent::readOnlyRequest(prompt)&&TypedIntent::readNeedsContent(prompt),"content question lost: "+prompt);
                const auto id=freshJob(base,prompt);spin([&]{return ep.pending||terminal(db.get("jobs",id));});
                require(ep.pending&&ep.lastPlan["sourceStudy"].toBool()&&ep.lastPlan["creativeStudyOnly"].toBool()&&
                    !ep.lastPlan["analysis"].toArray().isEmpty()&&!hasForbiddenKeys(ep.lastPlan),"actual content evidence missing");
                capture(QString("content-request-%1").arg(posts),ep.lastPlan);
                answer(response);spin([&]{return terminal(db.get("jobs",id));});const auto done=db.get("jobs",id);
                require(done["status"]==expected&&ScopeEvidence::snapshotHash(current(pid))==ScopeEvidence::snapshotHash(base)&&
                    !done.contains("typedPendingProposalId")&&ep.models.size()==posts+1,"content answer/clarification scope failed: "+done["error"].toString());
                if(expected=="completed"||expected=="awaiting_input")require(done["reply"]==response["reply"]&&replies(id).size()==1&&
                    replies(id).at(0).toObject()["terminalKind"]==(expected=="completed"?"answer":"question"),"invented or duplicate content reply");
                return done;
            };
            for(const auto&item:perceptual)contentTurn(item.first,{{"reply",item.second},{"commands",QJsonArray{}},{"readOnlyDisposition","answer"}},"completed");
            contentTurn("哪一个视频里出现了什么物体？",{{"reply","你想问哪一类物体？"},{"commands",QJsonArray{}},{"readOnlyDisposition","clarify"}},"awaiting_input");
            // Old response envelope can still answer legitimately; it cannot
            // silently hide a command from the host's raw proof.
            contentTurn("请说明素材实际出现的颜色",{{"reply","有红、蓝、绿、黄色。"},{"commands",QJsonArray{}}},"completed");
            contentTurn("比较一下素材画面质量，哪个镜头更清晰？",{{"reply","四段画面的可辨识度接近，可优先考虑蓝色段。"},{"commands",QJsonArray{}},{"readOnlyDisposition","proposal"}},"completed");
            contentTurn("原片的画面里出现什么？",{{"reply","已经修改。"},{"commands",QJsonArray{QJsonObject{{"type","trim"},{"clipId","C2"},{"inMs",0},{"durationMs",3000}}}},{"readOnlyDisposition","answer"}},"failed");
            const auto base=current(pid);const auto id=freshJob(base,"让整体节奏更有劲");
            spin([&]{return ep.pending||terminal(db.get("jobs",id));});require(ep.pending&&ep.lastPlan["creativeStudyOnly"].toBool(),"vague edit read-only entry lost");
            answer({{"reply","可以增加动作镜头切换。"},{"commands",QJsonArray{}},{"readOnlyDisposition","answer"}});
            spin([&]{return terminal(db.get("jobs",id));});
            require(db.get("jobs",id)["status"]=="awaiting_input"&&ScopeEvidence::snapshotHash(current(pid))==ScopeEvidence::snapshotHash(base),
                "unknown edit falsely completed from answer");
            std::cerr<<"PASS 15 metadata/how-to/deferred/exclusive-current queries no media decoding + explicit unknown fields and display name facts; 5 same-turn current-edit false-completion negatives; true source answers/clarify, malicious command rejected, unknown edit not completed\n";
            return 0;
        }
        if(argc==2&&QString::fromUtf8(argv[1])=="--source-sound"){
            const auto base=fresh("audio preservation native baseline",false);
            auto before=base;auto rows=before["clips"].toArray();auto first=rows.at(0).toObject();first["volume"]=.65;rows[0]=first;before["clips"]=rows;
            auto kept=first;kept["startMs"]=0;kept["inMs"]=500;kept["durationMs"]=3000;
            auto second=rows.at(1).toObject();second["startMs"]=3000;
            auto edited=before;edited["clips"]=QJsonArray{kept,second};
            auto must=[&](const QString&request,const QJsonObject&source,const QJsonObject&result,bool expected){
                bool accepted=true;try{CreativeAuthority::verifyProtected(CreativeAuthority::protection(request,source),source,result);}
                catch(const std::exception&){accepted=false;}
                require(accepted==expected,"sound contract mismatch: "+request);
            };
            const auto with=[&](QJsonObject doc,int index,QString key,QJsonValue value){
                auto r=doc["clips"].toArray();auto c=r.at(index).toObject();c[key]=value;r[index]=c;doc["clips"]=r;return doc;
            };
            const QString audible="剪成短片，保留原声",gain="剪成短片，原声音量保持不变",
                full="剪成短片，原声完整保留",signal="剪成短片，原音语速和音色不改",position="剪成短片，原声时间轴位置不变";
            must(audible,before,with(edited,0,"volume",.2),true);
            must(audible,before,with(edited,0,"volume",0),false);
            must(gain,before,edited,true);
            must(gain,before,with(edited,0,"volume",.5),false);
            must(gain,before,with(edited,0,"mixDb",-3),false);
            must(gain,before,with(edited,0,"audioFadeInMs",100),false);
            must(gain,before,with(edited,0,"mixEnvelope",QJsonArray{QJsonObject{{"atMs",0},{"db",-3}}}),false);
            auto detached=with(edited,0,"audioDetached",true);auto rr=detached["clips"].toArray();
            auto sound=kept;sound["id"]="detached-original";sound["track"]="audio";sound["separatedFrom"]=kept["id"];rr.append(sound);detached["clips"]=rr;
            must(audible,before,detached,true);must(gain,before,detached,true);
            must(gain,before,with(detached,2,"volume",.6),false);
            auto duplicate=detached;rr.append(QJsonObject(sound));auto dup=rr.last().toObject();dup["id"]="duplicate";rr[rr.size()-1]=dup;duplicate["clips"]=rr;
            must(gain,before,duplicate,false);
            must(full,before,edited,false);
            auto fullRetained=before;auto moved=rows.at(1).toObject();moved["startMs"]=0;fullRetained["clips"]=QJsonArray{moved};
            must(full,before,fullRetained,true); // dropping a different source is allowed
            must(signal,before,edited,true);must(signal,before,with(edited,0,"audioTimbre","deep"),false);
            auto speedChanged=with(edited,0,"speed",.5);must(signal,before,speedChanged,false);
            must(position,before,fullRetained,false);
            auto quiet=with(before,0,"volume",0);auto quietRetained=quiet;quietRetained["clips"]=QJsonArray{quiet["clips"].toArray().at(0)};
            must(gain,quiet,quietRetained,true);must(audible,quiet,quietRetained,false);
            const auto conflict=CreativeAuthority::protection("剪成短片，保留原声，但不要保留原声",before);
            require(conflict["sourceSoundConflict"].toBool(),"contradictory source intent not detected");
            for(const auto&prompt:QStringList{"剪成短片，保留原声，不过我不保留原声","剪成短片，保留原声，同时原声静音"})
                require(CreativeAuthority::protection(prompt,before)["sourceSoundConflict"].toBool(),"contradictory source phrase lost");
            require(!CreativeAuthority::protection("剪成短片，原声音量保持在70%",before)["sourceGainUnchanged"].toBool(),
                "requested new numeric gain treated as immutable");
            auto accelerated=fullRetained;accelerated=with(accelerated,0,"speed",2.);
            accelerated=with(accelerated,0,"durationMs",2000);
            must("剪成短片，原声音色不变，语速加快",before,accelerated,true);
            must("剪成短片，原声完整保留，语速加快",before,accelerated,true);
            must("剪成短片，原声时长保持不变",before,accelerated,false);
            must("剪成短片，原声语速不变",before,accelerated,false);
            // Both exports use the actual same native backend. The manual
            // baseline preserves two original 4s clips and their default
            // volume, with no other tracks or render-side processing.
            const auto out=qEnvironmentVariable("ANTCUT_CREATIVE_CAPTURE_DIR");
            const auto referencePath=out.isEmpty()?tmp.filePath("manual-gain-reference.mp4"):QDir(out).filePath("manual-gain-reference.mp4");
            const auto actualPath=out.isEmpty()?tmp.filePath("verified-gain.mp4"):QDir(out).filePath("verified-gain.mp4");
            const auto repeatedPath=out.isEmpty()?tmp.filePath("manual-gain-repeat.mp4"):QDir(out).filePath("manual-gain-repeat.mp4");
            auto reference=fresh("manual same-source volume reference",false);
            reference["clips"]=QJsonArray{reference["clips"].toArray().at(0),reference["clips"].toArray().at(1)};
            db.saveDocument(reference);studio.openProject(reference["id"].toString());
            auto nativeExport=[&](const QString&path){
                studio.exportTo(QUrl::fromLocalFile(path));require(studio.error().isEmpty(),studio.error());
                spin([&]{
                    if(media.exporting()||studio.busy()||QFileInfo(path).size()<=0)return false;
                    for(auto v:db.list("exports")){
                        const auto e=v.toObject();if(e["path"]==path&&e["status"]=="completed")return true;
                    }
                    return false;
                },180000);
            };
            nativeExport(referencePath);nativeExport(repeatedPath);
            // Explicit contradictory sound instructions request a decision
            // and do not send a paid/mock plan, mutate or publish.
            auto contradictory=fresh("contradictory sound authority");
            const auto postCount=ep.models.size();
            const auto conflictId=freshJob(contradictory,"将素材剪成一条8秒短片，保留原声，但不要保留原声，不要导出");
            spin([&]{return ep.pending||terminal(db.get("jobs",conflictId));});
            require(!ep.pending&&ep.models.size()==postCount&&db.get("jobs",conflictId)["status"]=="awaiting_input"&&
                ScopeEvidence::snapshotHash(current(contradictory["id"].toString()))==ScopeEvidence::snapshotHash(contradictory),
                "contradictory native sound authority did not ask before planning");
            // Now exercise real native sourceStudy/provider/scratch/publish.
            // Empty timeline means the original file's default gain is 1.
            for(const bool valid:{false,true}){
                const auto start=fresh(valid?"actual fixed gain accepted":"actual altered gain rejected");
                const auto target=start["id"].toString();
                const QString request="将素材剪成一条8秒短片，原声音量保持不变，不加配乐，不要导出";
                const auto job=freshJob(start,request);spin([&]{return ep.pending||terminal(db.get("jobs",job));});
                require(ep.pending&&ep.lastPlan["sourceStudy"].toBool()&&ep.lastPlan["creativeAuthority"].toBool()&&!ep.lastPlan["creativeStudyOnly"].toBool(),
                    "explicit gain whole-film route lost: "+db.get("jobs",job)["error"].toString());
                const QJsonArray pieces{QJsonObject{{"assetId","A1"},{"inMs",0},{"durationMs",4000},{"volume",valid?1.:.65}},
                    QJsonObject{{"assetId","A2"},{"inMs",0},{"durationMs",4000}}};
                capture(valid?"actual-gain-positive-provider":"actual-gain-negative-provider",ep.lastPlan);
                answer({{"reply","编排原片"},{"commands",QJsonArray{QJsonObject{{"type","assembleVideo"},{"segments",pieces}}}}});
                spin([&]{
                    const auto j=db.get("jobs",job);if(terminal(j))return true;
                    if(ep.pending)answer({{"reply","核对整片"},{"commands",QJsonArray{}},{"completionCheck",QJsonObject{{"status","passed"},{"summary","已核对"}}}});
                    return false;
                });
                const auto done=db.get("jobs",job),result=current(target);
                require(done["status"]==(valid?"completed":"failed"),"actual gain result mismatch: "+done["status"].toString()+" "+done["error"].toString());
                if(valid){
                    require(result["revision"].toInteger()==start["revision"].toInteger()+1&&Edit::filmEnd(result)==8000&&visual(result,0)["volume"].toDouble(1)==1.&&
                        db.get("creativePublicationReceipts",job)["sourceProof"].toObject().size()==4,"native gain proof missing");
                    nativeExport(actualPath);
                    studio.undoRound();require(current(target)["clips"]==start["clips"],"native fixed gain undo");
                }else require(ScopeEvidence::snapshotHash(result)==ScopeEvidence::snapshotHash(start)&&db.get("creativePublicationReceipts",job).isEmpty(),
                    "native forbidden gain change wrote");
            }
            for(int i=0;i<paths.size();++i)require(digest(paths.at(i))==hashes.at(i),"gain verification changed original source bytes");
            std::cerr<<"PASS 23 explicit signal/gain/timing controls + conflict/value guards incl exact detach/duplicate/silent, actual conflict preflight/no POST, sourceStudy gain rejection + accepted atomic draft + native matched-input export reference\n";
            return 0;
        }
        if(argc==2&&QString::fromUtf8(argv[1])=="--generated-media"){
            require(!qEnvironmentVariableIsEmpty("ANT_MOTION_RUNTIME"),"qualified offline motion runtime is required");
            auto base=fresh("actual generated creative layers");const auto pid=base["id"].toString();
            const QString request="把素材剪成一条8秒短片，保留原声，添加字幕『实际售价23元』，使用系统语音生成旁白『二十三元』，添加提示音，叠加动画信息卡『实际售价23元』，不要配乐，不要导出";
            const auto jid=freshJob(base,request);spin([&]{return ep.pending||terminal(db.get("jobs",jid));});
            require(ep.pending&&ep.lastPlan["sourceStudy"].toBool()&&ep.lastPlan["creativeAuthority"].toBool()&&!ep.lastPlan["creativeStudyOnly"].toBool(),
                "whole-film generated media route not authorized");
            const QJsonArray segments{QJsonObject{{"assetId","A2"},{"inMs",0},{"durationMs",4000}},
                QJsonObject{{"assetId","A3"},{"inMs",0},{"durationMs",4000}}};
            const QJsonArray native{QJsonObject{{"type","assembleVideo"},{"segments",segments}},
                QJsonObject{{"type","subtitle"},{"text","实际售价23元"},{"startMs",300},{"durationMs",2300}},
                QJsonObject{{"type","narrate"},{"text","二十三元"},{"startMs",1100},{"durationMs",2300},{"caption",false},{"voicePreset","system"}},
                QJsonObject{{"type","generateSound"},{"soundId","chime"},{"startMs",4300},{"durationMs",400},{"volumeDb",-16}},
                QJsonObject{{"type","createMotionGraphic"},{"atMs",5000},{"durationMs",1800},
                    {"motion",QJsonObject{{"kind","metric"},{"mode","overlay"},{"title","实际售价"},{"value",23},{"unit","元"},{"theme","minimal"}}}}};
            capture("actual-generated-provider",ep.lastPlan);answer({{"reply","设计真实生成轨道"},{"commands",native}});
            spin([&]{
                auto j=db.get("jobs",jid);if(terminal(j))return true;
                const auto currentHash=ScopeEvidence::snapshotHash(current(pid)),baseHash=ScopeEvidence::snapshotHash(base);
                const auto committed=db.get("creativePublicationReceipts",jid);
                require(currentHash==baseHash||(j["stage"]=="creative_published"&&committed["beforeHash"]==baseHash&&
                    committed["afterHash"]==currentHash&&committed["projectId"]==pid&&committed["jobId"]==jid),
                    "generated scratch wrote original before atomic publication proof");
                if(ep.pending){
                    if(ep.lastPlan["executionMode"]=="verify"){answer({{"reply","核对生成素材"},{"commands",QJsonArray{}},{"completionCheck",QJsonObject{{"status","passed"},{"summary","已核对独立成片"}}}});}
                    else throw std::runtime_error(("unexpected generated media replan: "+json(ep.lastPlan).left(500)).toStdString());
                }return false;
            },180000);
            const auto j=db.get("jobs",jid),after=current(pid),receipt=db.get("creativePublicationReceipts",jid);
            require(j["status"]=="completed"&&receipt["sourceProof"].toObject().size()>=7&&
                after["revision"].toInteger()==base["revision"].toInteger()+1&&Edit::filmEnd(after)==8000,
                "generated media publication failed: "+j["error"].toString());
            bool voice=false,caption=false,motion=false,effect=false;int generated=0;
            for(auto v:after["clips"].toArray()){
                const auto c=v.toObject();
                caption|=c["track"]=="subtitle"&&c["text"]=="实际售价23元";
                voice|=c["track"]=="voice"&&c["text"]=="二十三元"&&!c["assetId"].toString().isEmpty();
                effect|=c["track"]=="audio"&&c["libraryAudioKind"]=="effect";
                motion|=c["track"]=="video"&&!c["videoLane"].toString().isEmpty();
            }
            for(auto v:after["assets"].toArray()){
                const auto a=v.toObject();if(Edit::isImportedAsset(a))continue;
                ++generated;const auto proof=receipt["sourceProof"].toObject().value(a["id"].toString()).toObject();
                require(QFileInfo(a["path"].toString()).isFile()&&digest(a["path"].toString())==proof["sha256"].toString(),
                    "generated real file not sealed");
            }
            require(voice&&caption&&motion&&effect&&generated>=3,"actual generated media layers missing");
            const auto out=qEnvironmentVariable("ANTCUT_CREATIVE_CAPTURE_DIR");const auto mp4=out.isEmpty()?tmp.filePath("generated.mp4"):QDir(out).filePath("generated.mp4");
            studio.exportTo(QUrl::fromLocalFile(mp4));spin([&]{return QFileInfo(mp4).size()>0&&!studio.busy();},180000);
            capture("actual-generated-result",QJsonObject{{"receipt",receipt},{"counts",QJsonObject{{"actualGeneratedSources",generated},{"caption",caption},{"voice",voice},{"motion",motion},{"effect",effect}}}});
            studio.undoRound();require(current(pid)["clips"]==base["clips"],"generated whole round undo");
            for(int i=0;i<paths.size();++i)require(digest(paths.at(i))==hashes.at(i),"generated edit changed original source bytes");
            std::cerr<<"PASS actual native voice/subtitle/effect/motion file seal, export, one undo\n";return 0;
        }
        const QString prompt="将已有素材剪成一条8秒短片，保留原声，不加配乐，不要导出";
        auto target=fresh("full movie draft");
        const auto pid=target["id"].toString();
        require(CreativeAuthority::qualifies(prompt,target,true,false),"full film must be routed to source study");
        const auto initialHash=ScopeEvidence::snapshotHash(target);
        const auto id=freshJob(target,prompt);
        spin([&]{return ep.pending||terminal(db.get("jobs",id));});
        auto j=db.get("jobs",id);
        require(ep.pending,"no actual provider request: "+j["status"].toString()+" "+j["error"].toString());
        require(j["creativeIntentKey"].isString()&&j["projectId"]==id&&j["sourceStudy"].toBool()&&
            j["timelineRebuildTarget"]==pid&&!j["timelineRebuild"].toBool(),"lost creative scratch route");
        require(initialHash==ScopeEvidence::snapshotHash(current(pid))&&current(id)["internalTimelineDraft"].toBool(),"original changed during local source study");
        require(ep.lastPlan["sourceStudy"].toBool()&&ep.lastPlan["creativeAuthority"].toBool()&&ep.lastPlan["analysis"].toArray().size()==4&&
            !hasForbiddenKeys(ep.lastPlan),"actual no-answer source study missing or private keys leaked");
        for(auto v:ep.lastPlan["analysis"].toArray())require(!v.toObject()["analysis"].toObject()["segments"].toArray().isEmpty(),"missing actual source observations");
        capture("actual-provider-initial",ep.lastPlan);
        const auto basis=db.get("creativeIntentBases",j["creativeIntentKey"].toString());
        require(basis["sourceProof"].toObject().size()==4&&basis["snapshotHash"]==initialHash,"missing initial full-byte source proof");
        QJsonArray segments{QJsonObject{{"assetId","A2"},{"inMs",0},{"durationMs",4000}},
                            QJsonObject{{"assetId","A3"},{"inMs",0},{"durationMs",4000}}};
        const QJsonArray plan{QJsonObject{{"type","assembleVideo"},{"segments",segments}}};
        answer({{"reply","两个连续镜头保留原音"},{"commands",plan}});
        int checks=0;
        spin([&]{
            const auto job=db.get("jobs",id);
            if(terminal(job))return true;
            if(ep.pending){
                require(initialHash==ScopeEvidence::snapshotHash(current(pid)),"original changed before verification");
                require(ep.lastPlan["creativeAuthority"].toBool()&&!hasForbiddenKeys(ep.lastPlan),"private context leaked in followup");
                capture(QString("actual-provider-followup-%1").arg(++checks),ep.lastPlan);
                require(ep.lastPlan["executionMode"]=="verify","unexpected replan: "+json(ep.lastPlan).left(320));
                answer({{"reply","核对剪辑"},{"commands",QJsonArray{}},{"completionCheck",QJsonObject{{"status","passed"},{"summary","镜头连续，声音保留"}}}});
            }return false;
        });
        j=db.get("jobs",id);require(j["status"]=="completed","positive failed: "+j["error"].toString()+" "+j["stage"].toString());
        const auto after=current(pid),receipt=db.get("creativePublicationReceipts",id);
        require(db.applied("creative/publish/"+id)&&receipt["beforeHash"]==initialHash&&receipt["afterHash"]==ScopeEvidence::snapshotHash(after)&&
            after["revision"].toInt()==target["revision"].toInt()+1&&receipt["sourceProof"].toObject().size()==4,
            "actual atomic publication receipt bad");
        require(current(id).isEmpty()&&after["assets"]==target["assets"]&&after["clips"].toArray().size()==2&&Edit::filmEnd(after)==8000,
            "unexpected published draft");
        require(visual(after,0)["assetId"]==target["assets"].toArray().at(1).toObject()["id"]&&
            visual(after,1)["assetId"]==target["assets"].toArray().at(2).toObject()["id"],"actual wrong source order");
        capture("actual-completed",QJsonObject{{"receipt",receipt},{"job",QJsonObject{{"status",j["status"]},{"reply",j["reply"]},{"analysisCount",j["analysis"].toArray().size()},{"review",j["editReview"]}}}});
        std::cerr<<"PASS actual source study + isolated full-byte proof + one verified publication\n";
        studio.goHome();studio.openProject(pid);require(current(pid)["clips"]==after["clips"],"reopen changed published draft");
        const auto out=qEnvironmentVariable("ANTCUT_CREATIVE_CAPTURE_DIR");const auto mp4=out.isEmpty()?tmp.filePath("creative.mp4"):QDir(out).filePath("creative.mp4");
        studio.exportTo(QUrl::fromLocalFile(mp4));spin([&]{return QFileInfo(mp4).size()>0&&!studio.busy();});
        studio.undoRound();require(current(pid)["clips"]==target["clips"]&&current(pid)["assets"]==target["assets"],"whole round undo failed");
        std::cerr<<"PASS real export, reopen, one undo\n";

        // Native editable existing timeline: preserve a materialized manual
        // subtitle exactly while using the already imported original sources.
        auto existing=fresh("manual caption then whole-film continuation",false);
        const auto existingId=existing["id"].toString();
        studio.perform("subtitle",{{"text","手工核实：实际售价23元"},{"startMs",1500},{"durationMs",1500}});
        existing=current(existingId);const auto existingHash=ScopeEvidence::snapshotHash(existing);
        const auto oldClips=existing["clips"].toArray();
        require(oldClips.size()==5,"manual subtitle fixture missing");
        QJsonObject manualCaption;
        for(auto v:oldClips)if(v.toObject()["track"]=="subtitle")manualCaption=v.toObject();
        // Novel format, already auto-placed clips, Chinese duration. This is
        // not a legacy genre keyword or an empty-timeline shortcut.
        const QString continuation="剪个十二秒的城市记忆制作教程，原字幕保持不变，保留原声，不加配乐，不要导出";
        require(!EditPlan::montage(continuation)&&CreativeAuthority::durationGoal(continuation)==qMakePair<qint64,qint64>(11750,12250)&&
            CreativeAuthority::qualifies(continuation,existing,false,false),"whole-film copy with protected manual caption not admitted");
        const auto continued=freshJob(existing,continuation);
        spin([&]{return ep.pending||terminal(db.get("jobs",continued));});
        require(ep.pending&&db.get("jobs",continued)["creativeIntentKey"].isString()&&
            ep.lastPlan["sourceStudy"].toBool()&&!hasForbiddenKeys(ep.lastPlan),"continued real source-study missing");
        const auto working=ep.lastPlan["project"].toObject()["clips"].toArray();
        require(working.size()==5&&ScopeEvidence::snapshotHash(current(existingId))==existingHash,"existing timeline was cleared or altered");
        QString lastVideo;for(auto v:working){const auto c=v.toObject();if(c["track"]=="video")lastVideo=c["editRef"].toString();}
        require(!lastVideo.isEmpty(),"video ref missing");
        answer({{"reply","保留原有字幕及前三段镜头"},{"commands",QJsonArray{QJsonObject{{"type","remove"},{"clipId",lastVideo},{"ripple",false}}}}});
        spin([&]{if(terminal(db.get("jobs",continued)))return true;
            if(ep.pending){require(ep.lastPlan["executionMode"]=="verify","continuation plan unexpected "+json(ep.lastPlan).left(240));
                answer({{"reply","核对原字幕与画面"},{"commands",QJsonArray{}},{"completionCheck",QJsonObject{{"status","passed"},{"summary","保留手工文字"}}}});}
            return false;});
        auto cj=db.get("jobs",continued);require(cj["status"]=="completed","continued draft failed: "+cj["error"].toString());
        const auto cd=current(existingId);
        bool exactCaption=false;for(auto v:cd["clips"].toArray())if(v.toObject()==manualCaption)exactCaption=true;
        require(exactCaption&&Edit::filmEnd(cd)==12000&&cd["revision"].toInt()==existing["revision"].toInt()+1&&cd["assets"]==existing["assets"],
            "manual caption changed or continuation incorrect");
        studio.undoRound();require(current(existingId)["clips"]==existing["clips"],"manual/AI round undo incorrect");
        std::cerr<<"PASS existing multi-track/manual+whole edit with exact protected caption\n";

        // A source-study read request and a write authorization are distinct.
        // Unbound broad improvements may receive actual multimaterial evidence,
        // while the model's native command proposal is never silently written.
        auto broad=fresh("read-only creative source proposal",false);const auto broadId=broad["id"].toString();
        const QString broadPrompt="这些素材看着有点散，帮我剪得更有情绪";
        require(!CreativeAuthority::potentialWholeFilm(broadPrompt)&&CreativeAuthority::studyOnlyEligible(broadPrompt,broad,true),
            "broad ambiguous whole-film request classification");
        auto broadJob=freshJob(broad,broadPrompt);
        spin([&]{return ep.pending||terminal(db.get("jobs",broadJob));});
        require(ep.pending&&ep.lastPlan["sourceStudy"].toBool()&&ep.lastPlan["creativeStudyOnly"].toBool()&&
            ep.lastPlan["analysis"].toArray().size()==4&&!hasForbiddenKeys(ep.lastPlan),"unbound read-only source study did not happen");
        capture("actual-read-only-creative",ep.lastPlan);
        answer({{"reply","建议先选最具情绪的两段，保持声画连续"},{"commands",plan}});
        spin([&]{return terminal(db.get("jobs",broadJob));});
        const auto bq=db.get("jobs",broadJob);
        require(bq["status"]=="awaiting_input"&&bq["creativeStudyProposal"].isObject()&&
            ScopeEvidence::snapshotHash(current(broadId))==ScopeEvidence::snapshotHash(broad)&&!db.applied("creative/publish/"+broadJob),
            "unbound source study illegally wrote original");
        std::cerr<<"PASS broad unbound request actual source evidence, proposal only, zero write\n";
        for(const auto&negative:QStringList{"把第二个视频剪成3秒","怎么用这些素材剪一条8秒作品？","给视频生成一条8秒旁白",
                 "用素材做一份素材清单","先不要实际修改，做一条8秒的视频","把现有字幕改为23元"}){
            require(!CreativeAuthority::qualifies(negative,broad,false,false),"unrelated/precise/readonly got whole-film authority: "+negative);
        }
        const QStringList structural{"用这些素材制作一段15秒的回忆标本","将素材剪成一条八秒的纸上旅程",
            "用已有视频做一个约10秒的色彩地图","把视频剪辑为6秒的城市节奏","已导入素材，给我剪个8秒的记忆片","剪个约8秒的微旅行","做个七八秒的颜色小传"};
        for(const auto &positive:structural)require(CreativeAuthority::potentialWholeFilm(positive)&&
            CreativeAuthority::qualifies(positive,broad,false,false),"independent structural whole film not recognized: "+positive);
        require(CreativeAuthority::durationGoal(structural.at(1))==qMakePair<qint64,qint64>(7750,8250),"Chinese duration parsing");
        require(CreativeAuthority::durationGoal("用素材剪一条七八秒的视觉日志")==qMakePair<qint64,qint64>(7000,8000),"colloquial range");
        require(CreativeAuthority::durationGoal("用素材制作一段二十来秒的纪念影像")==qMakePair<qint64,qint64>(18000,22000),"approximate Chinese duration");
        require(CreativeAuthority::durationGoal("用素材剪一个不超过15秒的作品")==qMakePair<qint64,qint64>(1000,15000),"duration limit");
        require(CreativeAuthority::freeze("用素材剪一条八七秒的作品",broad,"ambiguous-duration",false)["state"]=="needs_input",
            "ambiguous duration granted automatic write");
        require(CreativeAuthority::durationGoal("用素材剪一条8秒视频，字幕持续2秒")==qMakePair<qint64,qint64>(7750,8250),
            "component duration wrongly applied to whole film");
        require(CreativeAuthority::durationGoal("剪个二十三四秒的作品")==qMakePair<qint64,qint64>(23000,24000),"shared tens prefix");
        require(CreativeAuthority::durationGoal("剪个三十一二秒的作品")==qMakePair<qint64,qint64>(31000,32000),"shared tens prefix with lower pair");
        require(CreativeAuthority::durationGoal("剪个一百二十三四秒的作品")==qMakePair<qint64,qint64>(123000,124000),"shared hundreds prefix");
        require(CreativeAuthority::durationGoal("做个三四十秒的作品")==qMakePair<qint64,qint64>(30000,40000),"shared tens suffix");
        require(CreativeAuthority::freeze("剪个2十秒的作品",broad,"mixed-number",false)["state"]=="needs_input",
            "mixed ambiguous numeric units silently misparsed");
        for(const auto &p:QStringList{"剪个十七八秒的手工教程，保留原声，不要导出",
              "帮我做一条介绍怎么收纳物品的视频教程，保留原声，不导出",
              "剪一条展示操作步骤的作品，不需要配乐"}){
            require(!TypedIntent::readOnlyRequest(p)&&CreativeAuthority::qualifies(p,broad,false,false),
                "output noun or localized restriction incorrectly treated as consultation: "+p);
        }
        for(const auto &p:QStringList{"怎么用这些素材剪一条教程？","给我解释一下剪辑的操作步骤",
              "剪辑教程怎么做？","先不要真正修改，做一个八秒的教程","我不想改草稿，做一个教程"}){
            require(TypedIntent::readOnlyRequest(p)&&!CreativeAuthority::qualifies(p,broad,false,false),
                "actual question/global stop granted whole-film edit: "+p);
        }


        std::cerr<<"PASS structural film vs precise/component/consultation route matrix\n";

        // The same real read-only study can offer a bounded actual pending
        // scratch, while an unbounded assembly remains awaiting input.
        auto offerBase=fresh("read-only study to existing pending draft",false);const auto offerPid=offerBase["id"].toString();
        const QString offerPrompt="剪得更舒服一点";
        const auto offerJob=freshJob(offerBase,offerPrompt);
        spin([&]{return ep.pending||terminal(db.get("jobs",offerJob));});
        require(ep.pending&&ep.lastPlan["creativeStudyOnly"].toBool()&&ep.lastPlan["analysis"].toArray().size()==4,
            "default selection or missing media noun bypassed real study");
        answer({{"reply","建议适当收短第二个镜头"},{"commands",QJsonArray{QJsonObject{{"type","trim"},{"clipId","C2"},{"inMs",500},{"durationMs",3500}}}}});
        spin([&]{auto j=db.get("jobs",offerJob);return j["status"]=="awaiting_confirmation"||terminal(j);});
        const auto offer=db.get("jobs",offerJob);
        require(offer["status"]=="awaiting_confirmation"&&offer["creativeEvidenceRead"].toBool()&&
            ScopeEvidence::snapshotHash(current(offerPid))==ScopeEvidence::snapshotHash(offerBase),
            "bounded native proposal could not use genuine pending preview: "+offer["error"].toString());
        const auto proposalId=offer["typedPendingProposalId"].toString();
        require(!proposalId.isEmpty()&&studio.applyPendingProposal(proposalId),"explicit pending confirmation not accepted");
        spin([&]{return terminal(db.get("jobs",offerJob));});
        const auto offeredResult=current(offerPid);
        require(db.get("jobs",offerJob)["status"]=="completed"&&visual(offeredResult,1)["durationMs"]==3500&&
            offeredResult["revision"].toInt()==offerBase["revision"].toInt()+1&&visual(offeredResult,0)==visual(offerBase,0),
            "actual confirmed pending creative draft mismatch");
        studio.undo();require(current(offerPid)["clips"]==offerBase["clips"],"confirmed pending undo");
        std::cerr<<"PASS actual broad source evidence to bounded pending preview, explicit apply/undo\n";

        // Legitimate current-state query gets an actual answer. An owner edit
        // answered only with words has a no-write *failed* terminal status.
        auto queryFixture=fresh("real current-state read only",false);const auto queryId=queryFixture["id"].toString();
        auto typedQuery=[&](QString prompt,QString response,QString expectedStatus){
            const auto base=current(queryId);const auto qid=freshJob(base,prompt);
            spin([&]{return ep.pending||terminal(db.get("jobs",qid));});
            require(ep.pending&&ep.lastPlan["executionMode"]=="propose","read-only proposal was not requested");
            const auto contract=ep.lastPlan["typedIntentContract"].toObject();
            const auto binding=contract.value("binding");
            answer({{"reply",response},{"commands",QJsonArray{}},{"intentEvidence",QJsonArray{}},
                {"intentSpec",QJsonObject{{"schema_version",1},{"binding",binding},{"kind","query"},{"objective",prompt},
                    {"target_ids",QJsonArray{}},{"commands",QJsonArray{}},{"postconditions",QJsonArray{}},
                    {"export_ticket_id",QJsonValue::Null},{"clarification",QJsonValue::Null}}}});
            spin([&]{return terminal(db.get("jobs",qid));});
            const auto q=db.get("jobs",qid);
            require(q["status"]==expectedStatus&&ScopeEvidence::snapshotHash(current(queryId))==ScopeEvidence::snapshotHash(base),
                "query/explicit edit truth mismatch: "+q["status"].toString()+" "+q["error"].toString());
            if(expectedStatus=="completed")require(q["phase"]=="已答复"&&q["typedReadOnlyAnswer"].toBool()&&db.applied("dialogue-terminal/"+qid),"actual query terminal proof missing");
            return qid;
        };
        const auto queryJob=typedQuery("当前项目的帧率是多少？","30帧每秒。","completed");
        typedQuery("说说第二段的持续时间","4秒。","completed");
        typedQuery("第二段声音当前是什么状态，保持原样","原声已开启。","completed");
        typedQuery("怎么用这些素材剪一条教程？","先挑选能够表现每一步的素材。","completed");
        typedQuery("把第二个视频裁短1秒","暂时没有修改这个片段。","failed");
        std::cerr<<"PASS real read-only property answer and no fake completed owner edit\n";
        const auto beforeQuestion=current(queryId);
        studio.setSelectedClipId(QString());
        const QString questionRequest="把当前片段编排得更紧凑";
        const auto questionJob=freshJob(beforeQuestion,questionRequest);
        spin([&]{return ep.pending||terminal(db.get("jobs",questionJob));});
        require(ep.pending&&ep.lastPlan["executionMode"]=="propose","actual clarification proposal missing");
        const auto qcontract=ep.lastPlan["typedIntentContract"].toObject();
        answer({{"reply","请指定要调整的镜头"},{"commands",QJsonArray{}},{"intentEvidence",QJsonArray{}},
            {"intentSpec",QJsonObject{{"schema_version",1},{"binding",qcontract["binding"]},{"kind","clarify"},{"objective",questionRequest},
                {"target_ids",QJsonArray{}},{"commands",QJsonArray{}},{"postconditions",QJsonArray{}},
                {"export_ticket_id",QJsonValue::Null},{"clarification","要调整第几个镜头？"}}}});
        spin([&]{return terminal(db.get("jobs",questionJob));});
        const auto qj=db.get("jobs",questionJob);
        require(qj["status"]=="awaiting_input"&&qj["phase"]=="待补充"&&qj["reply"]=="要调整第几个镜头？"&&
            qj["needsInputQuestion"]==qj["reply"]&&!qj.contains("error")&&!studio.busy()&&
            db.applied("dialogue-terminal/"+questionJob)&&ScopeEvidence::snapshotHash(current(queryId))==ScopeEvidence::snapshotHash(beforeQuestion),
            "actual natural question terminal failed");
        const auto countAnswers=[&]{
            int count=0;for(auto v:db.list("chat/"+queryId)){auto msg=v.toObject();
                if(msg["jobId"]==questionJob&&msg["role"]=="assistant"){
                    require(msg["terminalKind"]=="question"&&msg["replyTo"]==qj["messageId"]&&!msg.contains("execution"),
                        "question bubble falsely displayed edits");++count;
                }
            }return count;
        };
        require(countAnswers()==1&&db.get("chat/"+queryId,qj["messageId"].toString())["status"]=="done",
            "question not atomically and singularly delivered");
        studio.retryJob(questionJob);require(db.get("jobs",questionJob)["status"]=="awaiting_input","question was auto retried");studio.clearError();
        {MediaEngine reopenedMedia;Studio reopened(root,&reopenedMedia);reopened.openProject(queryId);reopened.resumeAfterOpen();
            QCoreApplication::processEvents();require(!reopened.busy()&&countAnswers()==1&&!ep.pending&&
                db.get("jobs",questionJob)["status"]=="awaiting_input","cold reopen replayed a question or old write");}
        if(argc==3&&QString::fromUtf8(argv[1])=="--dialogue-fixture"){
            const auto output=QString::fromUtf8(argv[2]);require(QFileInfo(output).isAbsolute(),"fixture path must be absolute");
            const QJsonObject marker{{"marker","antcut-dialogue-fixture-v1"},{"root",root},{"projectId",queryId},
                {"queryJobId",queryJob},{"questionJobId",questionJob},{"beforeHash",ScopeEvidence::snapshotHash(beforeQuestion)},
                {"firstClipId",visual(beforeQuestion,0)["id"]},{"secondClipId",visual(beforeQuestion,1)["id"]}};
            QFile f(output);require(f.open(QIODevice::WriteOnly),"fixture marker");f.write(QJsonDocument(marker).toJson(QJsonDocument::Indented));f.close();
            tmp.setAutoRemove(false);return 0;
        }
        studio.perform("volume",{{"clipId",visual(beforeQuestion,0)["id"].toString()},{"volume",.7}});
        const auto manual=current(queryId);studio.setActiveConnectionId("local");
        const auto follow=freshJob(manual,"把第二个视频的原声静音");
        spin([&]{return terminal(db.get("jobs",follow));});
        const auto followed=current(queryId);
        require(db.get("jobs",follow)["status"]=="completed"&&visual(followed,0)["volume"]==.7&&visual(followed,1)["volume"]==0&&
            db.get("jobs",questionJob)["status"]=="awaiting_input"&&countAnswers()==1,
            "new user turn reused old target or overwrote manual edit");
        std::cerr<<"PASS actual clarification one bubble, idle/cold/no retry and fresh manual+AI turn\n";

        auto challenge=[&](QString name,int mode){
            auto doc=fresh(name);const auto project=doc["id"].toString();const auto hash=ScopeEvidence::snapshotHash(doc);
            const auto jid=freshJob(doc,prompt);
            spin([&]{return ep.pending||terminal(db.get("jobs",jid));});
            const auto inProgress=db.get("jobs",jid);
            require(ep.pending,"challenge request missing: "+inProgress["error"].toString());
            require(inProgress["projectId"]==jid&&current(jid)["internalTimelineDraft"].toBool()&&ScopeEvidence::snapshotHash(current(project))==hash,"not isolated");
            if(mode==0){
                auto stale=current(project);stale["name"]="人工同版本修改";db.saveDocument(stale);
                answer({{"reply","迟到方案"},{"commands",plan}});spin([&]{return terminal(db.get("jobs",jid));});
                require(current(project)["name"]=="人工同版本修改"&&current(project)["clips"].toArray().isEmpty(),"late plan overwrote user edit");
            }else if(mode==1){
                studio.cancelJob(jid);ep.pending=nullptr;spin([&]{return terminal(db.get("jobs",jid));});
                require(ScopeEvidence::snapshotHash(current(project))==hash,"cancel changed original");
            }else if(mode==2){
                answer({{"reply","不应执行额外操作"},{"commands",QJsonArray{QJsonObject{{"type","newProject"},{"name","额外项目"}}}}});
                spin([&]{return terminal(db.get("jobs",jid));});require(ScopeEvidence::snapshotHash(current(project))==hash,"forbidden command changed original");
            }else{
                QFile source(paths[0]);require(source.open(QIODevice::Append)&&source.write("changed",7)==7,"change fixture");source.close();
                answer({{"reply","源已变化"},{"commands",plan}});spin([&]{return terminal(db.get("jobs",jid));});
                require(ScopeEvidence::snapshotHash(current(project))==hash,"changed source edited original");
            }
            require(db.get("jobs",jid)["status"]==(mode==1?"cancelled":"failed")&&!db.applied("creative/publish/"+jid),
                "bad negative terminal "+db.get("jobs",jid)["status"].toString());
            std::cerr<<"PASS refused "<<name.toStdString()<<"\n";
            studio.clearError();
        };
        challenge("late same-revision manual change",0);challenge("cancel before provider reply",1);
        challenge("unauthorized other project command",2);challenge("changed original file",3);
        std::cout<<"creative contract pass; external model quality not tested\n";return 0;
    }catch(const std::exception&e){std::cerr<<e.what()<<"\n";return 1;}
}
