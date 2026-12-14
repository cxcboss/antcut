// Synthetic reproduction of native host plan/transition/retry behavior.
// Provider responses are local deterministic replays, never real user data/API.
#define main old_chat_routing_main
#include "chat_routing.cpp"
#undef main
#include "scopeevidence.h"
#include "editplan.h"
#include "core/store.h"
#include "core/edits.h"
#include "core/transitions.h"
#include "creativeauthority.h"
#include "retrybinding.h"
#include <memory>
#include <QCryptographicHash>
#include <iostream>

namespace {
QString json(const QJsonObject&v){return QString::fromUtf8(QJsonDocument(v).toJson(QJsonDocument::Compact));}
void waitFor(const std::function<bool()>&f,std::source_location at=std::source_location::current()){
    QElapsedTimer t;t.start();while(!f()){require(t.elapsed()<120000,QString("timeout at %1").arg(at.line()));QCoreApplication::processEvents(QEventLoop::AllEvents,20);QThread::msleep(5);}
}
bool final(const QJsonObject&j){return QStringList{"completed","failed","cancelled","paused","awaiting_input","awaiting_confirmation"}.contains(j["status"].toString());}
QSet<QString> ids(Store&db){QSet<QString> r;for(auto v:db.list("jobs"))r.insert(v.toObject()["id"].toString());return r;}
QString nextId(Store&db,const QString&scope,const QSet<QString>&prior){
    for(auto v:db.list("jobs")){auto j=v.toObject();if(j["scope"]==scope&&!prior.contains(j["id"].toString()))return j["id"].toString();}return {};
}
void saveCapture(QString name,const QJsonObject&x){
    auto out=qEnvironmentVariable("ANTCUT_REPAIR_CAPTURE_DIR");if(out.isEmpty())return;
    QDir().mkpath(out);QFile f(QDir(out).filePath(name+".json"));require(f.open(QIODevice::WriteOnly),"capture failed");f.write(QJsonDocument(x).toJson(QJsonDocument::Indented));
}
}
int main(int argc,char**argv){
    QGuiApplication app(argc,argv);app.setQuitOnLastWindowClosed(false);
    const QString mode=argc==2?QString::fromUtf8(argv[1]):QString();
    const bool creativeMode=mode=="--constraints";
    const bool constraintsMode=creativeMode||mode=="--constraints-legacy";
    qputenv("ANTCUT_TYPED_INTENT_ENABLE",creativeMode?"1":"0");qputenv("ANTCUT_STRUCTURED_INTENT_ENABLE",creativeMode?"1":"0");
    qputenv("ANTCUT_CREATIVE_DRAFT_ENABLE",creativeMode?"1":"0");
    try{
        const bool baseline=mode=="--baseline";
        QTemporaryDir scratch;require(scratch.isValid(),"scratch unavailable");
        if(qEnvironmentVariableIsSet("ANTCUT_REPAIR_KEEP_FIXTURE")){scratch.setAutoRemove(false);std::cerr<<"isolated fixture "<<scratch.path().toStdString()<<"\n";}
        const auto input=scratch.filePath("synthetic-28514.mp4");
#ifdef Q_OS_WIN
        const QString codec="libopenh264";
#else
        const QString codec="libx264";
#endif
        require(QProcess::execute("ffmpeg",{"-nostdin","-v","error","-f","lavfi","-i","testsrc2=size=320x180:rate=30:duration=28.514",
            "-f","lavfi","-i","sine=frequency=460:sample_rate=48000:duration=28.514","-c:v",codec,"-pix_fmt","yuv420p","-c:a","aac","-t","28.514",input})==0,"fixture media unavailable");
        const auto root=scratch.filePath("studio");auto media=std::make_unique<MediaEngine>();auto studio=std::make_unique<Studio>(root,media.get());Store db(root);Endpoint ep;
        require(studio->saveConnection({{"id","fixture-mimo"},{"name","fixture"},{"kind","api"},{"model","mimo-v2.6-flash"},{"endpoint",ep.url()},{"vision",false}}),studio->error());
        studio->newProject("synthetic transition feedback");studio->setActiveConnectionId("fixture-mimo");
        studio->saveStyle({{"id","repair-style"},{"name","节奏剪辑"},{"pace","三段清楚连贯"},{"writing","真实画面概况"}});require(studio->error().isEmpty(),studio->error());
        studio->setActiveStyleId("repair-style");studio->importUrls({QUrl::fromLocalFile(input)});
        waitFor([&]{return studio->timelineClips().size()==1;});
        auto pid=studio->project()["id"].toString();
        const auto ownerPrompt=QStringLiteral("按当前风格把已有素材剪成一条12秒短片，合理添加转场，保留原声，不要导出");
        const auto before=db.get("documents",pid);
        auto submit=[&](QString text){
            const auto old=ids(db);require(studio->send(text),studio->error());QString id;
            waitFor([&]{id=nextId(db,pid,old);return !id.isEmpty();});return id;
        };
        auto current=[&]{return db.get("documents",pid);};
        auto job=[&](const QString&id){return db.get("jobs",id);};
        auto waitPlan=[&](const QString&id){
            waitFor([&]{return ep.pending||final(job(id));});
            // A fixture may use a genuine remote visual observation first.
            while(ep.pending&&!ep.lastPlan["prompt"].isString()&&ep.imageCount>0){
                QJsonArray descriptions,segments;for(int i=0;i<ep.imageCount;++i){descriptions.append("合成测试纹理");segments.append(QJsonObject{{"description","合成测试纹理"},{"ocr",QJsonArray{}}});}
                ep.answer(8,0,json({{"descriptions",descriptions},{"segments",segments}}));
                waitFor([&]{return ep.pending||final(job(id));});
            }
        };
        auto reply=[&](const QJsonObject&v){ep.answer(8,0,json(v));};
        auto assemble=QJsonObject{{"type","assembleVideo"},{"segments",QJsonArray{QJsonObject{{"assetId","A1"},{"inMs",0},{"durationMs",4000}},
            QJsonObject{{"assetId","A1"},{"inMs",8000},{"durationMs",4000}},QJsonObject{{"assetId","A1"},{"inMs",16000},{"durationMs",4000}}}}};
        auto plan=[&](qint64 cut){return QJsonObject{{"reply","三段真实剪辑"},{"commands",QJsonArray{assemble,
            QJsonObject{{"type","setTransition"},{"transitionId","dissolve"},{"atMs",cut},{"durationMs",280}}}}};};
        auto fresh=[&](QString title){
            auto d=before;d["id"]=newId();d["name"]=title;d["revision"]=0;db.saveDocument(d);
            pid=d["id"].toString();studio->openProject(pid);studio->setActiveConnectionId("fixture-mimo");studio->setActiveStyleId("repair-style");
            return current();
        };
        auto verifyReply=[&]{reply({{"completionCheck",QJsonObject{{"status","passed"},{"summary","实际剪辑已核对"}}},{"commands",QJsonArray{}}});};
        auto drainFailure=[&](const QString&id,const QJsonObject&bad){
            int count=0;while(ep.pending&&count++<6){reply(bad);waitPlan(id);}
            require(!ep.pending&&job(id)["status"]=="failed","expected bounded failed plan: "+job(id)["error"].toString());
            return count;
        };
        if(mode=="--transition-cuts"){
            auto makeRow=[&](QString id,qint64 at){
                auto c=before["clips"].toArray().at(0).toObject();
                c["id"]=id;c["startMs"]=at;c["durationMs"]=4000;c["inMs"]=at;
                c["sourceDurationMs"]=4000;c.remove("transition");return c;
            };
            auto a=makeRow("fixture-A",0),b=makeRow("fixture-B",4000),c=makeRow("fixture-C",8000);
            auto d=before;d["clips"]=QJsonArray{a,b,c};
            const QJsonObject good{{"type","setTransition"},{"rightClipId","fixture-B"},{"atMs",4000},{"transitionId","dissolve"},{"durationMs",280}};
            const auto check=[&](QJsonObject original,QJsonObject command,bool valid,QString expected){
                const auto hash=ScopeEvidence::snapshotHash(original);
                bool accepted=false;QString failure;
                try{
                    const auto prepared=EditPlan::prepare(original,QJsonArray{command},"只加转场，其他位置不变",true,0,false,false);
                    accepted=true;
                    if(valid){require(prepared.size()==1,"unexpected additional native command");const auto q=prepared.at(0).toObject();
                        require(q["atMs"]==4000,"wrong transition time");auto applied=original;Transition::apply(applied,q);
                        const auto row=applied["clips"].toArray().at(1).toObject();
                        require(row["transition"].toObject()["fromClipId"]=="fixture-A","wrong native clip pair");}
                }catch(const std::exception&e){failure=QString::fromUtf8(e.what());}
                require(accepted==valid&&(valid||failure.contains(expected)),QString("cut expectation mismatch: %1 %2").arg(json(command),failure));
                require(ScopeEvidence::snapshotHash(original)==hash,"preflight mutated source document");
            };
            check(d,good,true,{});
            auto timed=good;timed.remove("rightClipId");timed["atMs"]=4007;check(d,timed,true,{});
            auto named=good;named.remove("atMs");check(d,named,true,{});
            auto wrong=good;wrong["atMs"]=8000;check(d,wrong,false,"有效切点");
            auto atZero=good;atZero["atMs"]=0;check(d,atZero,false,"4000");
            auto gap=b;gap["startMs"]=4500;auto g=d;g["clips"]=QJsonArray{a,gap,c};check(g,good,false,"没有可用切点");
            auto disabled=b;disabled["disabled"]=true;auto x=d;x["clips"]=QJsonArray{a,disabled,c};check(x,good,false,"没有可用切点");
            auto overlay=b;overlay["videoLane"]="overlay";x["clips"]=QJsonArray{a,overlay,c};check(x,good,false,"没有可用切点");
            auto hidden=b;hidden["opacity"]=0.;x["clips"]=QJsonArray{a,hidden,c};check(x,good,false,"没有可用切点");
            x["clips"]=QJsonArray{a};check(x,good,false,"没有可用切点");
            bool missingRejected=false;
            try{EditPlan::prepare(x,QJsonArray{},"只加转场",true,0,false,false);}
            catch(const std::exception&e){missingRejected=QString::fromUtf8(e.what()).contains("没有可用切点");}
            require(missingRejected,"omitted impossible transition silently accepted");
            for(const auto&type:QStringList{"cleanSpeech","alignMusicBeats","autoMixAudio","separateVocals"}){
                const auto request=type=="cleanSpeech"?QString("原声时长不变，去掉停顿"):
                    type=="alignMusicBeats"?QString("原声语速不变，音乐卡点"):QString("原声音量不变");
                const auto guard=CreativeAuthority::protection(request,d);
                bool rejected=false;try{EditPlan::prepare(d,QJsonArray{QJsonObject{{"type",type}}},request,true,0,false,false,{},QJsonObject{},guard);}
                catch(const std::exception&e){rejected=QString::fromUtf8(e.what()).contains("原声");}
                require(rejected,"unsimulated dynamic operation bypassed frozen original audio: "+type);
            }
            const auto clean=EditPlan::prepare(d,QJsonArray{},QString("剪掉停顿"),false,0,false,false);
            require(clean.size()==1&&clean.at(0).toObject()["type"]=="cleanSpeech","ordinary speech cleanup disabled");
            const auto beat=EditPlan::prepare(d,QJsonArray{QJsonObject{{"type","alignMusicBeats"}}},QString("音乐卡点"),false,0,false,false);
            require(beat.size()==1&&beat.at(0).toObject()["type"]=="alignMusicBeats","ordinary beat alignment disabled");
            std::cerr<<"PASS 3 eligible cut locators, 7 illegal contradictory/disabled/gap/overlay/hidden/single/zero targets, missing transition no-cut rejection, no preflight writes\n";return 0;
        }
        if(constraintsMode){
            // Legacy default-OFF still classifies broad "做一条" as
            // consultation when local negative clauses are present. That
            // independently reproduced limitation is not silently treated
            // as edit success. Exercise its existing explicit edit route,
            // the same "把素材剪成" speech act as the reported failure.
            const QString request=(creativeMode?QString("按当前风格做一条12秒短片"):
                QString("按当前风格把已有素材剪成一条12秒短片"))+
                "，保留原声，原声音量不变，无需添加背景音乐，无需添加转场，无需添加字幕，无需新增旁白，不要导出";
            const auto frozen=CreativeAuthority::protection(request,before);
            const auto localProtection=CreativeAuthority::protection("不要改变字幕颜色但加音乐，不要音乐盖过原声",before);
            require(!localProtection["forbidNewMusic"].toBool()&&!localProtection["forbidNewCaption"].toBool(),"unrelated restrictions forbade positive additions");
            const auto multiProtection=CreativeAuthority::protection("不用字幕和配音，不加bgm",before);
            require(multiProtection["forbidNewMusic"].toBool()&&multiProtection["forbidNewCaption"].toBool()&&multiProtection["forbidNewVoice"].toBool(),"explicit object-list prohibitions not recognized");
            require(frozen["forbidNewMusic"].toBool()&&frozen["forbidNewCaption"].toBool()&&frozen["forbidNewVoice"].toBool()&&
                frozen["forbidNewTransition"].toBool()&&frozen["sourceGainUnchanged"].toBool(),"test actual frozen no-add constraints missing");
            auto projected=before;auto a=assemble;a=EditPlan::resolveReferences(QJsonObject{{"assets",QJsonArray{QJsonObject{{"id",before["assets"].toArray().at(0).toObject()["id"]},{"editRef","A1"}}}}},QJsonArray{a}).at(0).toObject();
            const auto p=EditPlan::prepare(projected,QJsonArray{a},request,true,0,true,false,{},QJsonObject{},frozen);
            for(auto v:p){auto c=v.toObject();require(!QStringList{"addLibraryAudio","autoMixAudio","setTransition","subtitle","narrate"}.contains(c["type"].toString()),"host derived a forbidden command");}
            const auto id=submit(request);waitPlan(id);
            saveCapture("constraint-native-route",QJsonObject{{"provider",ep.lastPlan},{"job",QJsonObject{{"requiresTimelineEdit",job(id)["requiresTimelineEdit"]},{"adviceOnly",job(id)["adviceOnly"]},{"sourceStudy",job(id)["sourceStudy"]}}}});
            require(ep.pending&&ep.lastPlan["creativeAuthority"].toBool()==creativeMode&&job(id)["requiresTimelineEdit"].toBool(),"constrained actual edit route missing");
            saveCapture("constraint-raw-provider",ep.lastPlan);
            reply({{"reply","三段原片"},{"commands",QJsonArray{assemble}}});
            int checks=0;
            waitFor([&]{
                if(final(job(id)))return true;
                if(ep.pending){
                    require(++checks<=4&&ep.lastPlan["executionMode"]=="verify","unexpected additional raw creative plan: "+json(ep.lastPlan).left(300));
                    if(creativeMode)require(ScopeEvidence::snapshotHash(current())==ScopeEvidence::snapshotHash(before),"creative wrote before verify");
                    saveCapture(QString("constraint-verification-%1").arg(checks),ep.lastPlan);verifyReply();
                }return false;
            });
            require(!ep.pending&&job(id)["status"]=="completed","actual legal raw creative plan blocked: "+job(id)["status"].toString()+" "+job(id)["error"].toString());
            const auto result=current();require(Edit::filmEnd(result)==12000&&result["clips"].toArray().size()==3,"actual constrained film missing");
            for(auto v:result["clips"].toArray()){const auto c=v.toObject();require(c["track"]=="video"&&c["transition"].toObject().isEmpty()&&c["volume"].toDouble(1)==1.,"unexpected audio/caption/transition or gain");}
            saveCapture("constraint-actual-job",QJsonObject{{"commands",job(id)["commands"]},{"receipt",db.get("creativePublicationReceipts",id)}});
            const auto out=qEnvironmentVariable("ANTCUT_REPAIR_CAPTURE_DIR");const auto mp4=out.isEmpty()?scratch.filePath("constraint.mp4"):QDir(out).filePath("constraint.mp4");
            studio->exportTo(QUrl::fromLocalFile(mp4));require(studio->error().isEmpty(),studio->error());
            waitFor([&]{return QFileInfo(mp4).size()>0&&!media->exporting()&&!studio->busy();});
            studio->undoRound();require(current()["clips"]==before["clips"],"constrained actual undo");
            const auto negative=fresh("creative forbidden raw");
            auto forbidden=submit(request);waitPlan(forbidden);
            const auto bad=QJsonObject{{"reply","错误地附加音乐"},{"commands",QJsonArray{assemble,QJsonObject{{"type","addLibraryAudio"},{"kind","music"},{"query","instrumental"},{"startMs",0}}}}};
            require(drainFailure(forbidden,bad)<=4,"forbidden raw command retry unbounded");
            require(ScopeEvidence::snapshotHash(current())==ScopeEvidence::snapshotHash(negative)&&db.get("creativePublicationReceipts",forbidden).isEmpty()&&
                !db.hasRoundEdits(pid,forbidden),"forbidden raw command wrote");
            const auto gainBase=fresh("forbidden source gain");
            auto gain=submit(request);waitPlan(gain);
            auto quiet=assemble;auto q=quiet["segments"].toArray();auto first=q.at(0).toObject();first["volume"]=.4;q[0]=first;quiet["segments"]=q;
            require(drainFailure(gain,{{"reply","错误地调整原声"},{"commands",QJsonArray{quiet}}})<=4,"forbidden gain repair unbounded");
            require(ScopeEvidence::snapshotHash(current())==ScopeEvidence::snapshotHash(gainBase)&&!db.hasRoundEdits(pid,gain)&&
                db.get("creativePublicationReceipts",gain).isEmpty(),"forbidden source gain wrote");
            std::cerr<<"PASS native "<<(creativeMode?"isolated creative":"default legacy")<<" noMusic/noCaption/noVoice/noTransition/gain protection; valid raw/export/undo, forbidden raw music/gain bounded no-write\n";return 0;
        }
        if(mode=="--retry-negatives"){
            auto initialFailure=[&]{const auto id=submit(ownerPrompt);waitPlan(id);require(drainFailure(id,plan(1000))<=3,"invalid transition repeated unbounded");return id;};
            const auto lateBase=fresh("late manual state");initialFailure();auto late=submit("重试");waitPlan(late);
            require(ep.pending&&ep.lastPlan["prompt"]==ownerPrompt,"late retry not rebound");
            auto external=current();auto r=external["clips"].toArray();auto c=r.at(0).toObject();c["volume"]=.71;r[0]=c;external["clips"]=r;db.saveDocument(external);
            reply(plan(4000));waitPlan(late);require(job(late)["status"]=="failed"&&ScopeEvidence::snapshotHash(current())==ScopeEvidence::snapshotHash(external)&&!db.hasRoundEdits(pid,late),"same-revision late edit overwrote manual state");
            const auto cancelBase=fresh("cancel retry");initialFailure();auto cancelled=submit("重试");waitPlan(cancelled);require(ep.pending,"retry provider missing before cancel");
            studio->cancelJob(cancelled);if(ep.pending)reply(plan(4000));waitFor([&]{return final(job(cancelled));});
            require(job(cancelled)["status"]=="cancelled"&&ScopeEvidence::snapshotHash(current())==ScopeEvidence::snapshotHash(cancelBase)&&!db.hasRoundEdits(pid,cancelled),"cancelled retry wrote");
            const auto partialBase=fresh("partial proof");const auto partial=submit(ownerPrompt);waitPlan(partial);reply(plan(4000));waitPlan(partial);
            require(ep.pending&&ep.lastPlan["executionMode"]=="verify"&&db.hasRoundEdits(pid,partial),"partial native round not saved");
            const auto after=current();const auto malformed=QJsonObject{{"completionCheck",QJsonObject{{"status","needsChanges"},{"summary","核对未完成"}}},{"commands",QJsonArray{}}};
            require(drainFailure(partial,malformed)<=4,"malformed verification repeatedly called");
            require(ScopeEvidence::snapshotHash(current())==ScopeEvidence::snapshotHash(after)&&db.hasRoundEdits(pid,partial),"actual saved partial lost");
            require(job(partial)["error"].toString().contains("模型验收不完整")&&!job(partial)["error"].toString().contains("completionCheck")&&
                job(partial)["lastValidatedPlanError"].toString().contains("completionCheck"),"primary error exposed schema or diagnostic feedback lost");
            const auto previousJobs=ids(db);const auto posts=ep.models.size();require(studio->send("重试"),studio->error());QCoreApplication::processEvents();
            require(ids(db)==previousJobs&&ep.models.size()==posts&&!ep.pending&&ScopeEvidence::snapshotHash(current())==ScopeEvidence::snapshotHash(after),"bare partial replay triggered");
            studio->retryJob(partial);require(!studio->error().isEmpty()&&ScopeEvidence::snapshotHash(current())==ScopeEvidence::snapshotHash(after),"button partial replay triggered");studio->clearError();
            const auto savedProject=pid;const auto savedHash=ScopeEvidence::snapshotHash(after);
            const auto other=fresh("cross-project no prior retry");const auto otherJobs=ids(db);const auto otherPosts=ep.models.size();
            require(studio->send("重试"),studio->error());QCoreApplication::processEvents();
            require(ids(db)==otherJobs&&ep.models.size()==otherPosts&&!ep.pending&&ScopeEvidence::snapshotHash(current())==ScopeEvidence::snapshotHash(other)&&
                ScopeEvidence::snapshotHash(db.get("documents",savedProject))==savedHash,"cross-project retry source leaked");
            const auto clarifyBase=fresh("retry genuine clarification");
            initialFailure();const auto clarify=submit("重试");waitPlan(clarify);
            require(ep.pending&&ep.lastPlan["prompt"]==ownerPrompt&&job(clarify)["requiresTimelineEdit"].toBool(),"clarification retry intent missing");
            const auto beforeQuestionPosts=ep.models.size();
            reply({{"reply","希望这条素材突出哪个画面主题？"},{"commands",QJsonArray{}}});
            waitPlan(clarify);require(!ep.pending&&ep.models.size()==beforeQuestionPosts&&job(clarify)["status"]=="awaiting_input"&&
                ScopeEvidence::snapshotHash(current())==ScopeEvidence::snapshotHash(clarifyBase)&&!db.hasRoundEdits(pid,clarify),
                "commandless retry clarification entered execution/verification or falsely completed");
            const auto latestBase=fresh("newer successful owner goal");
            const auto priorFailed=initialFailure();
            const auto success=submit(ownerPrompt);waitPlan(success);reply(plan(4000));waitPlan(success);
            require(ep.pending&&ep.lastPlan["executionMode"]=="verify","newer goal not executed");verifyReply();waitFor([&]{return final(job(success));});
            require(job(success)["status"]=="completed","newer actual goal not completed");
            const auto newer=current();const auto newerJobs=ids(db);const auto newerPosts=ep.models.size();
            studio->retryJob(priorFailed);require(!studio->error().isEmpty()&&ids(db)==newerJobs&&ep.models.size()==newerPosts,"stale UI retry bypassed newer owner goal");studio->clearError();
            require(studio->send("重试"),studio->error());QCoreApplication::processEvents();
            require(ids(db)==newerJobs&&ep.models.size()==newerPosts&&!ep.pending&&ScopeEvidence::snapshotHash(current())==ScopeEvidence::snapshotHash(newer),
                "bare retry resurrected older failed goal after a newer successful task");
            std::cerr<<"PASS native late same-revision/manual, cancelled retry, repeated malformed verifier preserved actual partial, bare/button partial denied, cross-project no retry, genuine retry clarification no verify, intervening success blocks stale retry\n";return 0;
        }
        const auto id=submit(ownerPrompt);waitPlan(id);
        saveCapture("initial-provider",ep.lastPlan);
        require(ep.pending&&job(id)["requiresTimelineEdit"].toBool()&&ep.lastPlan["style"].toObject()["name"]=="节奏剪辑","actual original style/edit request missing");
        reply({{"reply","准备草稿"},{"commands",QJsonArray{assemble,QJsonObject{{"type","setWorkRange"},{"inMs",9000},{"outMs",1000}}}}});
        waitPlan(id);require(ep.pending&&!ep.lastPlan["planFeedback"].toString().isEmpty(),"first invalid plan did not replan");
        require(ScopeEvidence::snapshotHash(current())==ScopeEvidence::snapshotHash(before),"first invalid plan wrote");
        saveCapture("first-correction",ep.lastPlan);reply(plan(1000));waitPlan(id);
        if(baseline){
            require(!ep.pending&&job(id)["status"]=="failed"&&job(id)["error"].toString().contains("转场"),"baseline did not reproduce failure: "+job(id)["error"].toString());
            require(ScopeEvidence::snapshotHash(current())==ScopeEvidence::snapshotHash(before),"baseline invalid plan wrote");
            auto next=submit("重试");waitPlan(next);
            require(ep.pending&&ep.lastPlan["prompt"]=="重试","baseline did not lose original retry intent");
            saveCapture("baseline-retry-lost-intent",ep.lastPlan);
            reply({{"reply","你希望重新剪哪里？"},{"commands",QJsonArray{}}});
            waitPlan(next);
            if(ep.pending)reply({{"completionCheck",QJsonObject{{"status","informational"},{"summary","等待用户明确目标"}}},{"commands",QJsonArray{}}});
            waitFor([&]{return final(job(next));});
            require(ScopeEvidence::snapshotHash(current())==ScopeEvidence::snapshotHash(before),"baseline retry changed original");
            std::cerr<<"BASELINE reproduced validation budget then lost bare retry intent, original draft unchanged\n";return 0;
        }
        require(ep.pending&&ep.lastPlan["planFeedback"].toString().contains("4000"),"second distinct transition error lacked valid post-edit cuts");
        saveCapture("transition-correction",ep.lastPlan);
        // First job deliberately fails one more time; retry chat is a fresh
        // user-authorized replan, not execution of any rejected old command.
        reply(plan(2000));waitPlan(id);
        require(!ep.pending&&job(id)["status"]=="failed","repeated invalid plan not bounded");
        require(ScopeEvidence::snapshotHash(current())==ScopeEvidence::snapshotHash(before),"repeated invalid plan wrote");
        // Cold reopen the actual persisted database, then make one real
        // manual edit before retry. Retry rebinds the current revision and
        // uses prior owner style, not a newly selected unrelated style.
        studio.reset();media.reset();media=std::make_unique<MediaEngine>();studio=std::make_unique<Studio>(root,media.get());
        studio->openProject(pid);studio->setActiveConnectionId("fixture-mimo");
        const auto clip=current()["clips"].toArray().at(0).toObject()["id"].toString();
        studio->perform("volume",{{"clipId",clip},{"volume",.82}});require(studio->error().isEmpty(),studio->error());
        const auto retryBase=current();require(retryBase["revision"].toInteger()>before["revision"].toInteger(),"actual manual edit missing");
        studio->saveStyle({{"id","repair-style"},{"name","同风格ID后来已修改"},{"pace","全新节奏"}});
        studio->saveStyle({{"id","other-style"},{"name","不同风格"},{"pace","另一个风格"}});studio->setActiveStyleId("other-style");
        auto next=submit("重试");waitPlan(next);
        require(job(next)["retryBinding"].toObject()["snapshotHash"]==ScopeEvidence::snapshotHash(retryBase),"retry did not freeze new manual snapshot");
        bool rawVisible=false;for(const auto&v:studio->messages())rawVisible|=v.toMap()["role"]=="user"&&v.toMap()["text"]=="重试";
        require(rawVisible,"retry raw owner message not visible");
        require(ep.pending&&ep.lastPlan["prompt"]==ownerPrompt&&job(next)["requiresTimelineEdit"].toBool()&&
            ep.lastPlan["style"].toObject()["name"]=="节奏剪辑"&&!ep.lastPlan["planFeedback"].toString().isEmpty(),"retry lost original purpose/style/validated feedback");
        saveCapture("fixed-retry",ep.lastPlan);reply(plan(4000));waitPlan(next);
        require(ep.pending&&ep.lastPlan["executionMode"]=="verify","corrected plan not executed into real verification");
        const auto applied=current();const auto cuts=Transition::cuts(applied);
        require(Edit::filmEnd(applied)==12000&&cuts.size()==2&&cuts.first().at==4000&&cuts.first().kind==Transition::Kind::Dissolve,"corrected native cut not saved");
        reply({{"completionCheck",QJsonObject{{"status","needsChanges"},{"summary","请检查转场"}}},{"commands",QJsonArray{}}});
        waitPlan(next);
        require(ep.pending&&ep.lastPlan["executionMode"]=="verify","malformed verifier did not get bounded correction");
        require(ScopeEvidence::snapshotHash(current())==ScopeEvidence::snapshotHash(applied),"invalid verifier changed saved draft");
        saveCapture("verification-correction",ep.lastPlan);
        reply({{"completionCheck",QJsonObject{{"status","passed"},{"summary","剪后切点4秒，原声保留"}}},{"commands",QJsonArray{}}});
        waitFor([&]{return final(job(next));});
        require(job(next)["status"]=="completed",job(next)["error"].toString());
        const auto out=qEnvironmentVariable("ANTCUT_REPAIR_CAPTURE_DIR");auto mp4=out.isEmpty()?scratch.filePath("native.mp4"):QDir(out).filePath("native.mp4");
        studio->exportTo(QUrl::fromLocalFile(mp4));require(studio->error().isEmpty(),studio->error());
        waitFor([&]{return QFileInfo(mp4).size()>0&&!media->exporting()&&!studio->busy();});
        studio->undoRound();require(current()["clips"]==retryBase["clips"],"actual retry round undo lost prior manual edit");
        std::cerr<<"PASS actual transition plan/repair, no writes before validation, retry intent preserved, verifier correction, export and undo\n";return 0;
    }catch(const std::exception&e){std::cerr<<e.what()<<"\n";return 1;}
}
