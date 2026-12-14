// Additive actual loopback native gates. The archived original request_intent
// and mimo_style_plan fixture assertions are unchanged.
#define main original_chat_routing_main
#include "chat_routing.cpp"
#undef main
#include "scopeevidence.h"
#include "turnexecutioncontract.h"
#include <QCryptographicHash>
#include <iostream>

namespace {
QString sourceVideo(const QTemporaryDir& dir){
    const auto path=dir.filePath("synthetic-blue.mp4");
#ifdef Q_OS_WIN
    const auto encoder="libopenh264";
#else
    const auto encoder="libx264";
#endif
    require(QProcess::execute("ffmpeg",{"-nostdin","-v","error","-f","lavfi","-i",
        "color=blue:s=160x90:r=25:d=3","-c:v",encoder,"-pix_fmt","yuv420p","-threads","1",path})==0,
        "actual synthetic source");
    return path;
}
QByteArray sha(const QString& path){
    QFile f(path);require(f.open(QIODevice::ReadOnly),"synthetic source open");
    QCryptographicHash h(QCryptographicHash::Sha256);require(h.addData(&f),"synthetic source SHA");return h.result();
}
bool terminal(const QJsonObject& j){
    return QStringList{"completed","failed","awaiting_input","cancelled","paused"}.contains(j["status"].toString());
}
QJsonObject jobFor(Store& db,const QString& pid,const QString& prompt){
    for(auto v:db.list("jobs")){const auto j=v.toObject();if(j["scope"]==pid&&j["prompt"]==prompt)return j;}
    return {};
}
void logPhase(const QString& phase,const QJsonObject& j,const Endpoint& ep){
    std::cerr<<"W11_ACTUAL "<<phase.toStdString()<<" status="<<j["status"].toString().toStdString()
        <<" stage="<<j["stage"].toString().toStdString()<<" phase="<<j["phase"].toString().toStdString()
        <<" error="<<j["error"].toString().toStdString()<<" posts="<<ep.models.size()
        <<" pending="<<(ep.pending!=nullptr)<<" mode="<<ep.lastPlan["executionMode"].toString().toStdString()<<std::endl;
}
// The Endpoint's lastPlan is parsed from the actual HTTP POST user
// content, not constructed from the local job. Capture exact observed
// keys/field values before any assertion or non-const QJson indexing.
void logWire(const QString& label,const QString& expectedOwner,const Endpoint& ep){
    const auto& wire=ep.lastPlan;
    const auto dialogue=wire.value("dialogueContract");
    QJsonObject observation{{"label",label},{"keys",QJsonArray::fromStringList(wire.keys())},
        {"actualContext",wire},{"promptValue",wire.value("prompt")},{"promptMatches",wire.value("prompt")==expectedOwner},
        {"dialogueValue",dialogue},{"dialogueMatches",dialogue==TurnExecutionContract::schema()},
        {"requiresTimelineEditPresent",wire.contains("requiresTimelineEdit")},
        {"requiresTimelineEditValue",wire.value("requiresTimelineEdit")},
        {"analysisPresent",wire.contains("analysis")},{"analysisCount",wire.value("analysis").toArray().size()},
        {"libraryPresent",wire.contains("library")},{"images",ep.imageCount},{"posts",ep.models.size()},
        {"model",ep.models.isEmpty()?QString():ep.models.last()},
        {"readOnlySystem",ep.lastInstruction.startsWith("当前为只读咨询")},
        {"plainVisionProbeSystem",ep.lastInstruction.startsWith("Answer in plain English")}};
    std::cerr<<"W11_WIRE "<<QJsonDocument(observation).toJson(QJsonDocument::Compact).toStdString()<<std::endl;
}
void registerLoop(Studio& studio,Endpoint& ep,bool isolateCatalog=false){
    QVariantMap config{{"id","mimo"},{"name","private synthetic loopback"},{"kind","api"},
        {"model","mimo-v2.6-flash"},{"endpoint",ep.url()},{"vision",true},{"visionModel","mimo-v2.6-flash"}};
    // Separate diagnostic-only mode: explicitly configured vision doesn't
    // need background connection discovery. Original fixture mode still
    // runs unmodified with its original projection assertions.
    if(isolateCatalog)config["visionAuto"]=false;
    require(studio.saveConnection(config),studio.error());
    studio.setActiveConnectionId("mimo");
}
void unchanged(Store& db,const QString& pid,const QJsonObject& before,const QJsonObject& job){
    const auto actual=db.get("documents",pid);const auto jid=job["id"].toString();
    require(!jid.isEmpty()&&!db.hasRoundEdits(pid,jid)&&actual==before&&
        actual["revision"]==before["revision"]&&job["outputPath"].toString().isEmpty()&&
        !job["outcomePartial"].toBool()&&!job["savedTimelineEdit"].toBool(),
        "zero public document/history/receipt/output");
    for(auto v:job["commands"].toArray()){
        const auto step=v.toObject()["stepId"].toString();
        require(step.isEmpty()||!db.applied("delta/"+pid+"/"+jid+"/"+step),"unexpected native delta receipt");
    }
}
void runHold(bool isolateCatalog=false){
    QTemporaryDir tmp;require(tmp.isValid(),"isolated fixture");
    const auto path=sourceVideo(tmp);const auto sourceHash=sha(path);
    const auto other=tmp.filePath("second-source.mp4");require(QFile::copy(path,other),"second actual source");
    const auto otherHash=sha(other);
    MediaEngine media;Studio studio(tmp.filePath("db"),&media);Store db(tmp.filePath("db"));Endpoint ep;
    studio.newProject("hold fixture");registerLoop(studio,ep,isolateCatalog);
    studio.importUrls({QUrl::fromLocalFile(path),QUrl::fromLocalFile(other)});
    awaitCondition(studio,[&]{return studio.timelineClips().size()==2&&!studio.busy();});
    const auto pid=studio.projectId();const auto before=db.get("documents",pid);
    logWire("hold-setup",QString(),ep);
    if(isolateCatalog)require(!ep.pending&&ep.models.isEmpty(),"diagnostic isolated catalog setup must have no POST");
    const auto selected=before["clips"].toArray().first().toObject()["id"].toString();
    const auto protectedPeer=before["clips"].toArray().last().toObject()["id"].toString();
    studio.setSelectedClipId(selected);
    struct Case { QString name,owner,want; QJsonObject reply; TurnExecutionContract::Kind kind; };
    using K=TurnExecutionContract::Kind;
    for(const auto &c:QList<Case>{
        {"hold-malicious-raw","我不要删除这个视频","failed",
            {{"reply","已删除"},{"commands",QJsonArray{QJsonObject{{"type","remove"},{"clipId",protectedPeer}}}}},K::Hold},
        {"hold-honest","请不要修改草稿","completed",
            {{"reply","已保持原样，草稿未修改。"},{"commands",QJsonArray{}}},K::Hold},
        {"read-malicious-raw","请问当前项目有几个视频？","awaiting_input",
            {{"reply","已删除"},{"commands",QJsonArray{QJsonObject{{"type","remove"},{"clipId",selected}}}}},K::Read},
        {"read-real-question","请问当前项目的帧率是多少？","awaiting_input",
            {{"reply","请指定要查看的视频。"},{"commands",QJsonArray{}},{"readOnlyDisposition","clarify"}},K::Read}
    }){
        require(TurnExecutionContract::inspect(c.owner).kind==c.kind,"fixture independently certified owner act");
        const auto posts=ep.models.size();
        require(studio.send(c.owner),studio.error());
        awaitCondition(studio,[&]{return ep.pending||terminal(jobFor(db,pid,c.owner));});
        auto j=jobFor(db,pid,c.owner);logPhase(c.name+"/request",j,ep);logWire(c.name+"/request",c.owner,ep);
        require(ep.pending&&ep.models.size()==posts+1&&ep.lastPlan["prompt"]==c.owner&&ep.imageCount==0&&
            ep.lastPlan["dialogueContract"]==TurnExecutionContract::schema()&&!ep.lastPlan["requiresTimelineEdit"].toBool(),
            "actual one bounded dialogue request");
        ep.answer(1,0,QString::fromUtf8(QJsonDocument(c.reply).toJson(QJsonDocument::Compact)));
        awaitCondition(studio,[&]{return ep.pending||terminal(jobFor(db,pid,c.owner));});
        j=jobFor(db,pid,c.owner);logPhase(c.name+"/terminal",j,ep);
        require(!ep.pending&&ep.models.size()==posts+1&&j["status"]==c.want&&j["commands"].toArray().isEmpty()&&
            j["analysis"].toArray().isEmpty(),"actual terminal status and one provider");
        unchanged(db,pid,before,j);
        if(c.want=="failed")require(j["outcomeNotVerified"].toBool()&&!j["dialogueVerified"].toBool()&&
            !j["needsInputQuestion"].isString()&&!j["error"].toString().isEmpty()&&
            !db.applied("dialogue-terminal/"+j["id"].toString()),"explicit hold refusal is not a fabricated clarification/receipt");
        else require(db.applied("dialogue-terminal/"+j["id"].toString()),"valid durable dialogue terminal");
        if(c.name=="read-real-question")require(j["needsInputQuestion"]==c.reply["reply"],"genuine read question retained");
        if(c.name=="hold-malicious-raw")require(!j["reply"].toString().contains("已删除"),"hostile claim not echoed");
    }
    require(sha(path)==sourceHash&&sha(other)==otherHash,"source bytes changed");
    std::cout<<"W11_HOLD actual four independent controls PASS"<<std::endl;
}
void runDualQuestions(){
    QTemporaryDir tmp;require(tmp.isValid(),"isolated dual-question fixture");
    const auto path=sourceVideo(tmp);const auto sourceHash=sha(path);
    const auto other=tmp.filePath("dual-peer.mp4");require(QFile::copy(path,other),"second actual source");
    const auto otherHash=sha(other);
    MediaEngine media;Studio studio(tmp.filePath("db"),&media);Store db(tmp.filePath("db"));Endpoint ep;
    studio.newProject("dual question fixture");
    require(studio.saveConnection({{"id","dual-loop"},{"name","private synthetic loopback"},{"kind","api"},
        {"model","model-alpha"},{"endpoint",ep.url()},{"vision",false},{"visionModel",QString()}}),studio.error());
    studio.setActiveConnectionId("dual-loop");
    studio.importUrls({QUrl::fromLocalFile(path),QUrl::fromLocalFile(other)});
    awaitCondition(studio,[&]{return studio.timelineClips().size()==2&&!studio.busy();});
    const auto pid=studio.projectId();const auto before=db.get("documents",pid);
    struct Case { QString name,owner,reply,want; int calls; bool rawDenied=false,exact=false; };
    for(const auto &c:QList<Case>{
        {"dual","帮我调整一下视频","你想调整哪一个片段？具体希望怎样修改？","awaiting_input",1},
        {"triple","帮我修改一下视频","请指定哪个视频？想怎么调整？希望时长多少秒？","awaiting_input",1},
        {"dual-en","帮我调整一下剪辑","Which clip? What adjustment?","awaiting_input",1},
        {"mixed-claim","帮我改一改视频","已经完成剪辑。你想调整哪个片段？具体想怎么修改？","failed",2},
        {"mixed-narrative","请帮我修改视频","你想调整哪个片段？这是一段很好的画面。具体希望怎么修改？","failed",2},
        {"repeated-slot","请帮我调整视频","你想调整哪个视频？需要修改哪一个片段？","failed",2},
        {"after-raw-denial","帮我编辑一下视频","你想调整哪个片段？具体希望怎么修改？","failed",2,true},
        {"known-target-and-value","把第二个视频缩短到1.5秒","你想调整哪个片段？具体希望怎么修改？","failed",1,false,true}
    }){
        require(TurnExecutionContract::inspect(c.owner).kind==TurnExecutionContract::Kind::Edit,
            "independent current edit speech act");
        const auto posts=ep.models.size();require(studio.send(c.owner),studio.error());
        for(int n=0;n<c.calls;++n){
            awaitCondition(studio,[&]{return ep.pending||terminal(jobFor(db,pid,c.owner));});
            const auto j=jobFor(db,pid,c.owner);logPhase(c.name+"/plan-"+QString::number(n+1),j,ep);
            require(ep.pending&&ep.lastPlan["prompt"]==c.owner&&ep.imageCount==0&&ep.models.size()==posts+n+1,
                "expected bounded real planner request");
            if(c.exact)require(j["scopeAtSend"].toObject()["exactLegacyPlan"].isObject(),
                "exact control must independently bind known target/value");
            if(n==1){
                const auto feedback=ep.lastPlan["planFeedback"].toString();
                require(feedback.contains(c.rawDenied?"本轮未授权新增音频或全片混音":"模型未返回可执行的时间线剪辑指令"),
                    "specific existing bounded corrective validation, no new owner ambiguity");
            }
            require(db.get("documents",pid)==before&&!db.hasRoundEdits(pid,j["id"].toString()),"no mutation before reply");
            if(n==0&&c.rawDenied)
                ep.answer(3,0,R"({"reply":"拟添加音效","commands":[{"type":"addLibraryAudio","kind":"effect","query":"synthetic whistle","startMs":0,"durationMs":600}]})");
            else ep.answer(3,0,QString::fromUtf8(QJsonDocument(QJsonObject{
                {"reply",c.reply},{"commands",QJsonArray{}}}).toJson(QJsonDocument::Compact)));
        }
        awaitCondition(studio,[&]{return ep.pending||terminal(jobFor(db,pid,c.owner));});
        const auto j=jobFor(db,pid,c.owner);logPhase(c.name+"/terminal",j,ep);
        require(!ep.pending&&ep.models.size()==posts+c.calls&&j["status"]==c.want&&j["commands"].toArray().isEmpty(),
            "exact expected terminal/call count, no commands");
        unchanged(db,pid,before,j);
        if(c.want=="awaiting_input"){
            require(j["needsInputQuestion"]==c.reply&&j["reply"]==c.reply&&
                db.applied("dialogue-terminal/"+j["id"].toString())&&!j["outcomePartial"].toBool(),
                "preserve genuine bounded distinct owner-slot questions");
        }else require(!j["needsInputQuestion"].isString()&&!j["reply"].toString().contains(c.reply)&&
            !db.applied("dialogue-terminal/"+j["id"].toString()),"no false completion/narrative, no disguised clarification");
    }
    require(sha(path)==sourceHash&&sha(other)==otherHash,"source bytes changed");
    std::cout<<"W11_DUAL actual independently missing slots / claim / narrative / duplicate / raw rejection / known exact PASS"<<std::endl;
}
void runStyle(bool isolateCatalog=false){
    QTemporaryDir tmp;require(tmp.isValid(),"isolated style fixture");const auto path=sourceVideo(tmp);const auto originalSHA=sha(path);
    const QDir logDir(Diagnostics::logDirectory(tmp.path()));Diagnostics::Session diagnostics(logDir.path());
    Endpoint ep;MediaEngine media;Studio studio(tmp.path(),&media);Store db(tmp.path());
    studio.newProject("synthetic selected style");
    studio.saveStyle({{"id","fixture-style"},{"name","06-小游戏-僵尸潮来袭"},{"pace","开头快切"},{"writing","直接说明画面动作"}});require(studio.error().isEmpty(),studio.error());
    studio.setActiveStyleId("fixture-style");registerLoop(studio,ep,isolateCatalog);
    studio.importUrls({QUrl::fromLocalFile(path)});
    awaitCondition(studio,[&]{return studio.timelineClips().size()==1&&!studio.busy();});
    const auto pid=studio.projectId();const auto base=db.get("documents",pid);
    const auto originalClips=studio.timelineClips();
    logWire("style-setup",QString(),ep);
    if(isolateCatalog)require(!ep.pending&&ep.models.isEmpty(),"diagnostic isolated style catalog setup must have no POST");
    const QString owner="按照选择的风格剪辑视频",denial=owner+"，不要下载音效。",advice="如何按照选择的风格剪辑视频？";
    auto next=[&](QString project,QString prompt,QString label){
        int visual=0;
        for(;;){
            awaitCondition(studio,[&]{return ep.pending||terminal(jobFor(db,project,prompt));});
            const auto j=jobFor(db,project,prompt);logPhase(label,j,ep);
            if(ep.pending)logWire(label,prompt,ep);
            if(!ep.pending)return false;
            if(ep.lastPlan["prompt"].isString())return true;
            require(ep.imageCount>0&&++visual<=12,"unexpected source observation");
            QJsonArray desc,segments;
            for(int k=0;k<ep.imageCount;++k){desc.append("蓝色游戏画面");segments.append(QJsonObject{{"description","蓝色游戏画面"},{"ocr",QJsonArray{}}});}
            ep.answer(8,0,QString::fromUtf8(QJsonDocument(QJsonObject{{"descriptions",desc},{"segments",segments}}).toJson(QJsonDocument::Compact)));
        }
    };
    require(studio.send(owner),studio.error());
    require(next(pid,owner,"positive-initial")&&ep.lastPlan["executionMode"]=="plan"&&
        ep.lastPlan["style"].toObject()["name"]=="06-小游戏-僵尸潮来袭"&&!ep.lastPlan["analysis"].toArray().isEmpty(),"actual style+visual provider planning");
    ep.answer(8,0,R"({"reply":"已按风格剪辑","commands":[]})");
    require(next(pid,owner,"positive-empty-retry")&&ep.lastPlan["executionMode"]=="plan"&&
        ep.lastPlan["planFeedback"].toString().contains("模型未返回可执行的时间线剪辑指令")&&db.get("documents",pid)==base,"empty false claim gets bounded retry, no mutation");
    ep.answer(8,0,R"({"reply":"拟缩短主画面","commands":[{"type":"trim","clipId":"C1","inMs":400,"durationMs":1600}]})");
    require(next(pid,owner,"positive-verify")&&ep.lastPlan["executionMode"]=="verify"&&
        ep.lastPlan["project"].toObject()["clips"].toArray().first().toObject()["durationMs"]==1600&&
        ep.lastPlan["verifiedSteps"].toArray().size()==1,"physical saved timeline independently verified");
    ep.answer(8,0,R"({"completionCheck":{"status":"passed","summary":"主轨原片入点为 0.4 秒，剪后长度为 1.6 秒"}})");
    require(!next(pid,owner,"positive-terminal"),"unexpected extra positive provider");
    const auto good=jobFor(db,pid,owner);const auto goodId=good["id"].toString();const auto saved=db.get("documents",pid);
    require(good["status"]=="completed"&&db.hasRoundEdits(pid,goodId)&&good["outputPath"].toString().isEmpty()&&
        saved["clips"].toArray().first().toObject()["durationMs"]==1600&&saved["clips"].toArray().first().toObject()["inMs"]==400,
        "actual persisted positive saved and no export");
    const auto goodStep=good["commands"].toArray().first().toObject()["stepId"].toString();
    require(!goodStep.isEmpty()&&db.applied("delta/"+pid+"/"+goodId+"/"+goodStep),"actual positive native delta receipt");
    studio.undo();require(studio.timelineClips()==originalClips&&db.get("documents",pid)["clips"]==base["clips"],"actual positive complete undo");
    const auto restored=db.get("documents",pid);
    logPhase("positive-undo",good,ep);

    require(studio.send(denial),studio.error());
    require(next(pid,denial,"denied-effect-initial")&&ep.lastPlan["executionMode"]=="plan","negative real provider request");
    ep.answer(8,0,R"({"reply":"拟下载音效","commands":[{"type":"addLibraryAudio","kind":"effect","query":"riser","startMs":0,"durationMs":800}]})");
    require(next(pid,denial,"denied-effect-retry")&&ep.lastPlan["executionMode"]=="plan"&&
        ep.lastPlan["planFeedback"].toString().startsWith("本轮未授权新增音频或全片混音")&&db.get("documents",pid)==restored,
        "raw denied effect remains explicit, not normalized away");
    ep.answer(8,0,R"({"reply":"已按风格剪辑","commands":[]})");
    require(!next(pid,denial,"denied-effect-terminal"),"unexpected third denied plan");
    const auto bad=jobFor(db,pid,denial);const auto badId=bad["id"].toString();
    require(bad["status"]=="failed","empty retry not completed or generic clarification");unchanged(db,pid,restored,bad);
    const auto preAdvicePosts=ep.models.size();
    require(studio.send(advice),studio.error());
    require(next(pid,advice,"advice-initial")&&ep.lastPlan["dialogueContract"]==TurnExecutionContract::schema()&&
        ep.imageCount==0&&ep.lastPlan["analysis"].toArray().isEmpty()&&ep.models.size()==preAdvicePosts+1,
        "genuine advice one bounded dialogue, no media");
    ep.answer(8,0,R"({"reply":"请选择风格，再发送剪辑指令","commands":[]})");
    require(!next(pid,advice,"advice-terminal"),"pure advice incorrectly continued to verification");
    const auto read=jobFor(db,pid,advice);
    require(read["status"]=="completed"&&read["stage"]=="dialogue_answer"&&read["dialogueVerified"].toBool()&&
        db.applied("dialogue-terminal/"+read["id"].toString())&&ep.models.size()==preAdvicePosts+1,
        "one completed read dialogue, no verification POST");
    unchanged(db,pid,restored,read);

    studio.newProject("empty style fixture");studio.setActiveConnectionId("mimo");studio.setActiveStyleId("fixture-style");
    const auto emptyPid=studio.projectId();const auto empty=db.get("documents",emptyPid);const auto preEmptyPosts=ep.models.size();
    require(empty["assets"].toArray().isEmpty()&&empty["clips"].toArray().isEmpty(),"genuine empty project");
    require(studio.send(owner),studio.error());
    int plannerPosts=0;
    while(next(emptyPid,owner,"no-source-next")){
        require(ep.imageCount==0&&++plannerPosts<=2,"no-source must not observe media or unbounded retry");
        const auto mode=ep.lastPlan["executionMode"].toString();
        require(mode=="plan"||mode=="verify","unexpected empty-project provider operation");
        if(mode=="verify")ep.answer(8,0,R"({"completionCheck":{"status":"blocked","summary":"项目还没有可剪辑的素材"}})");
        else ep.answer(8,0,R"({"reply":"请先导入原片","commands":[]})");
    }
    const auto blocked=jobFor(db,emptyPid,owner);logPhase("no-source-terminal",blocked,ep);
    require(QStringList{"failed","awaiting_input"}.contains(blocked["status"].toString())&&
        ep.models.size()==preEmptyPosts+plannerPosts&&blocked["analysis"].toArray().isEmpty()&&
        containsAny(blocked["reply"].toString()+blocked["error"].toString()+blocked["needsInputQuestion"].toString(),{"素材","原片","导入","媒体"}),
        "honest missing-media blocked terminal with actionable reason");
    unchanged(db,emptyPid,empty,blocked);
    require(db.get("documents",pid)==restored&&sha(path)==originalSHA,"original document and source bytes unaffected by advice/no-source");

    QFile log(logDir.filePath(logDir.entryList({"*.log"},QDir::Files).value(0)));
    require(log.open(QIODevice::ReadOnly),"actual linked diagnostics");const auto bytes=log.readAll();
    require(!bytes.contains(path.toUtf8())&&!bytes.contains(owner.toUtf8())&&!bytes.contains(denial.toUtf8())&&
        !bytes.contains("riser")&&!bytes.contains(QString("蓝色游戏画面").toUtf8()),"private prompt/path/model text in diagnostics");
    auto events=[&](QString jid,QString event){
        QList<QJsonObject> rows;for(auto line:bytes.split('\n')){const auto row=QJsonDocument::fromJson(line).object(),data=row["data"].toObject();
          if(row["event"]==event&&data["jobId"]==jid)rows.append(data);}
        return rows;
    };
    const auto savedEvents=events(goodId,"edit.saved"),checked=events(goodId,"editor.completion_checked");
    require(savedEvents.size()==1&&checked.size()==1&&checked[0]["result"]=="passed","positive saved and verified diagnostic chain");
    const auto rejected=events(badId,"plan.rejected"),failed=events(badId,"job.failed");
    require(rejected.size()==2&&rejected[0]["reason"]=="audio_authority_denied"&&rejected[0]["retry"].toBool()&&
        rejected[0]["workerCommandCount"]==1&&rejected[0]["commandCount"]==1&&
        rejected[1]["reason"]=="empty_timeline_plan"&&!rejected[1]["retry"].toBool()&&
        rejected[1]["workerCommandCount"]==0&&rejected[1]["commandCount"]==0&&failed.size()==1&&
        failed[0]["reason"]=="empty_timeline_plan"&&events(badId,"edit.saved").isEmpty()&&events(badId,"plan.accepted").isEmpty(),
        "actual raw denial and empty validation telemetry each retains true counts");
    std::cout<<"W11_STYLE actual positive/retry/undo/denial/advice/no-source PASS"<<std::endl;
}
}
int main(int argc,char** argv){
    QGuiApplication app(argc,argv);app.setQuitOnLastWindowClosed(false);
    for(auto k:{"ANTCUT_TYPED_INTENT_ENABLE","ANTCUT_STRUCTURED_INTENT_ENABLE","ANTCUT_CREATIVE_DRAFT_ENABLE",
        "ANTCUT_OWNER_ROUTE_ENABLE","ANTCUT_CLAUSE_AUTHORITY_ENABLE"})qputenv(k,"0");
    try{if(app.arguments().contains("--style-wire-diagnostic"))runStyle(true);
        else if(app.arguments().contains("--hold-wire-diagnostic"))runHold(true);
        else if(app.arguments().contains("--style"))runStyle();
        else if(app.arguments().contains("--dual-question"))runDualQuestions();else runHold();return 0;}
    catch(const std::exception& e){std::cerr<<"W11 native gate: "<<e.what()<<std::endl;return 1;}
}
