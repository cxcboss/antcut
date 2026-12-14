// Actual Studio -> native helper -> HTTP loopback privacy boundary. All
// media and history are invented here. No model API, user files, or blind cases.
#define main prior_chat_main
#include "chat_routing.cpp"
#undef main
#include <iostream>

namespace {
bool terminal(const QJsonObject&j){return QStringList{"completed","awaiting_input","failed","cancelled","paused"}.contains(j["status"].toString());}
void spin(const std::function<bool()>&ready,int timeout=90000,std::source_location caller=std::source_location::current()){
    QElapsedTimer timer;timer.start();while(!ready()){
        require(timer.elapsed()<timeout,QString("actual privacy timeout at %1").arg(caller.line()));
        QCoreApplication::processEvents(QEventLoop::AllEvents,10);QThread::msleep(5);}
}
QString render(const QTemporaryDir&tmp,const QString&name,const QString&color){
    const auto path=tmp.filePath(name);
#ifdef Q_OS_WIN
    const QString encoder="libopenh264";
#else
    const QString encoder="libx264";
#endif
    require(QProcess::execute("ffmpeg",{"-nostdin","-v","error","-y","-f","lavfi","-i",
        "color="+color+":s=160x90:r=25:d=2","-t","2","-threads","1","-c:v",encoder,"-pix_fmt","yuv420p",path})==0,"synthetic source render failed");
    return path;
}
QString json(const QJsonObject&o){return QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Compact));}
void actual(){
    QTemporaryDir tmp;require(tmp.isValid(),"isolated privacy fixture");
    const auto selected=render(tmp,"current-chosen.mp4","blue");
    const auto ignored=render(tmp,"PRIVACY_SENTINEL_unselected.mp4","green");
    MediaEngine media;const auto root=tmp.filePath("studio");Studio studio(root,&media);Store db(root);Endpoint endpoint;
    require(studio.saveConnection({{"id","privacy-loopback"},{"name","isolated HTTP capture"},{"kind","api"},{"model","model-alpha"},
        {"vision",true},{"visionModel","model-alpha"},{"endpoint",endpoint.url()}}),studio.error());
    studio.newProject("PRIVACY_SENTINEL_other_project");const auto other=studio.projectId();
    studio.newProject("Synthetic active project");const auto pid=studio.projectId();
    studio.importUrls({QUrl::fromLocalFile(selected),QUrl::fromLocalFile(ignored)});
    spin([&]{return db.get("documents",pid)["assets"].toArray().size()==2&&studio.timelineClips().size()==2;});
    auto d=db.get("documents",pid);QJsonArray assets,clips;
    QString target,aid;
    for(auto v:d["assets"].toArray()){
        auto a=v.toObject();
        if(a["name"]=="current-chosen.mp4"){
            aid=a["id"].toString();
            a["arbitraryNested"]=QJsonObject{{"text","PRIVACY_SENTINEL_unknown_nested"},{"folder","/tmp/PRIVACY_SENTINEL_nested"}};
        }else a["sourcePath"]="relative/PRIVACY_SENTINEL_relative.mp4";
        assets.append(a);
    }
    require(!aid.isEmpty(),"synthetic selected asset was not imported");
    for(auto v:d["clips"].toArray()){
        auto c=v.toObject();
        if(c["assetId"]==aid){target=c["id"].toString();c["startMs"]=0;c["nestedPrivate"]=QJsonObject{{"text","PRIVACY_SENTINEL_clip_nested"}};clips.append(c);}
    }
    clips.append(QJsonObject{{"id",newId()},{"track","subtitle"},{"text","PRIVACY_SENTINEL_unrelated_caption"},{"startMs",500},{"durationMs",1000}});
    d["assets"]=assets;d["clips"]=clips;d["privateFolder"]="relative/PRIVACY_SENTINEL_current_folder";
    db.saveDocument(d);studio.openProject(pid);studio.setActiveConnectionId("privacy-loopback");
    db.put("memory",newId(),{{"scope","global"},{"text","PRIVACY_SENTINEL_memory"}});
    db.put("sources",newId(),{{"name","PRIVACY_SENTINEL_source"},{"path","/tmp/PRIVACY_SENTINEL_source"}});
    db.put("folders",newId(),{{"name","PRIVACY_SENTINEL_folder"},{"path","/tmp/PRIVACY_SENTINEL_folder"}});
    db.put("chat/"+pid,newId(),{{"role","assistant"},{"text","PRIVACY_SENTINEL_chat"},{"createdAt",nowISO()}});
    db.put("chat/"+pid,newId(),{{"role","user"},{"text","PRIVACY_SENTINEL_prior_user"},{"createdAt",nowISO()}});
    db.put("chat/"+other,newId(),{{"role","user"},{"text","PRIVACY_SENTINEL_other_chat"},{"createdAt",nowISO()}});
    const auto before=ScopeEvidence::snapshotHash(db.get("documents",pid));
    const auto enqueue=[&](const QString&p){
        QSet<QString> old;for(auto v:db.list("jobs"))old.insert(v.toObject()["id"].toString());
        require(studio.send(p),studio.error());QString id;
        spin([&]{for(auto v:db.list("jobs")){const auto j=v.toObject();if(j["prompt"]==p&&!old.contains(j["id"].toString()))id=j["id"].toString();}return !id.isEmpty();});
        return id;
    };
    const auto send=[&](const QString&p){
        const auto id=enqueue(p);
        while(true){
            spin([&]{return endpoint.pending||terminal(db.get("jobs",id));});
            require(endpoint.pending,"actual normal remote planner not reached: "+json(db.get("jobs",id)));
            if(endpoint.lastPlan["prompt"]==p)return id;
            require(endpoint.imageCount>0,"unexpected non-planner HTTP request");
            QJsonArray descriptions;for(int i=0;i<endpoint.imageCount;++i)descriptions.append("蓝色合成画面");
            endpoint.answer(3,0,json(QJsonObject{{"descriptions",descriptions}}));
        }
    };
    const auto privateCheck=[&](const QString&label){
        const auto plan=endpoint.lastPlan;
        const auto bytes=json(plan);
        require(!bytes.contains("PRIVACY_SENTINEL")&&!bytes.contains(tmp.path())&&!bytes.contains(other)&&
            !bytes.contains("\"path\"")&&!bytes.contains("\"sourcePath\"")&&!bytes.contains("\"folderPath\"")&&
            !plan.contains("conversation")&&!plan.contains("history")&&!plan.contains("memories")&&!plan.contains("manualEdits")&&
            !plan.contains("managerResults")&&!plan.contains("managerBrief"),"actual provider privacy leak: "+label+" "+bytes);
        const auto library=plan.value("library").toObject();
        for(auto k:{"folders","projects","trashedProjects","connections","sources"})require(!library.contains(k),"actual provider library leak");
        std::cerr<<"PRIVACY_ACTUAL "<<label.toStdString()<<" "<<bytes.toStdString()<<"\n";
    };
    const auto beforeUnknown=endpoint.models.size();
    auto id=send("你觉得接下来怎么处理比较好？");
    privateCheck("unknown");
    require(endpoint.models.size()==beforeUnknown+1&&endpoint.imageCount==0,"uncertain request uploaded frames despite configured vision");
    require(endpoint.lastPlan.value("analysis").toArray().isEmpty()&&!endpoint.lastPlan.value("project").toObject().contains("assets"),
        "unsupported request carried unrelated media topology or evidence");
    endpoint.answer(3,0,R"({"reply":"请说具体需求","commands":[]})");
    spin([&]{return terminal(db.get("jobs",id));});
    require(ScopeEvidence::snapshotHash(db.get("documents",pid))==before,"unknown reply changed draft");
    // Actual scoped edit uses real current opaque ID and numeric metadata,
    // while previous context and the unselected source remain private.
    const auto beforeScoped=endpoint.models.size();
    id=send("把第一个视频静音。");
    privateCheck("scoped");
    require(endpoint.models.size()==beforeScoped+1&&endpoint.imageCount==0,"finite metadata-only edit uploaded source images");
    const auto plan=endpoint.lastPlan.value("project").toObject();
    require(plan.value("assets").toArray().size()==1&&plan.value("clips").toArray().size()==2,
        "current scoped metadata must retain relevant source and timeline topology");
    endpoint.answer(4,0,R"({"reply":"完成静音","commands":[{"type":"volume","clipId":"C1","volume":0}]})");
    spin([&]{return terminal(db.get("jobs",id));});
    const auto changed=db.get("documents",pid);
    require(ScopeEvidence::referenceRow(changed,target)["volume"]==0&&db.get("jobs",id)["status"]=="completed","legitimate scoped edit lost functionality");
    // Provider's own request for other-project records is not owner consent.
    const auto posts=endpoint.models.size();
    id=send("可以给我一个建议吗？");privateCheck("lookup");
    endpoint.answer(3,0,json(QJsonObject{{"reply","需要更多记录"},{"commands",QJsonArray{}},{"managerLookups",QJsonArray{
        QJsonObject{{"kind","messages"},{"projectId",other}}}}}));
    spin([&]{return terminal(db.get("jobs",id));});
    require(endpoint.models.size()==posts+1&&db.get("jobs",id)["status"]=="awaiting_input"&&
        ScopeEvidence::snapshotHash(db.get("documents",pid))==ScopeEvidence::snapshotHash(changed),
        "provider-triggered cross-project lookup caused extra remote post or write");
    const auto beforeDenied=endpoint.models.size();
    id=enqueue("把第一行字幕改成“/tmp/private-fixture”。");
    spin([&]{return endpoint.pending||terminal(db.get("jobs",id));});
    require(!endpoint.pending&&endpoint.models.size()==beforeDenied&&
        ScopeEvidence::snapshotHash(db.get("documents",pid))==ScopeEvidence::snapshotHash(changed),
        "owner literal local path went remote or changed current doc");
    // Current whole-film review is authorized; neither source file name
    // nor previous chat is required. The captured review is the real helper
    // HTTP request with synthetic storyboard images, not a mock review.
    require(studio.saveConnection({{"id","privacy-loopback"},{"name","isolated HTTP capture"},{"kind","api"},{"model","model-alpha"},
        {"vision",true},{"visionModel","model-alpha"},{"endpoint",endpoint.url()}}),studio.error());
    const auto reviewedBefore=endpoint.expertReviews;
    id=send("帮我剪一个探店版本，时长在1秒左右。");
    const auto posted=endpoint.lastPlan;
    require(!json(posted).contains("PRIVACY_SENTINEL_prior_user")&&!json(posted).contains("PRIVACY_SENTINEL_other_chat"),"current authorized creative plan included prior chat");
    endpoint.answer(4,0,json(QJsonObject{{"reply","剪成一秒"},{"commands",QJsonArray{
        QJsonObject{{"type","trim"},{"clipId",target},{"inMs",0},{"durationMs",1000}}}}}));
    spin([&]{return endpoint.expertReviews>reviewedBefore||terminal(db.get("jobs",id));},120000);
    require(endpoint.expertReviews>reviewedBefore,"actual independent review did not run: "+json(db.get("jobs",id)));
    const auto reviewed=endpoint.lastReview;const auto rb=json(reviewed);
    require(!reviewed.contains("earlierUserInstructions")&&!rb.contains("PRIVACY_SENTINEL_prior_user")&&
        !rb.contains("PRIVACY_SENTINEL_other_chat")&&!rb.contains("PRIVACY_SENTINEL_unselected.mp4")&&!rb.contains(tmp.path())&&
        !rb.contains(other)&&!rb.contains("current-chosen.mp4")&&
        reviewed.value("intent")=="帮我剪一个探店版本，时长在1秒左右。"&&reviewed.value("timeline").isObject(),
        "actual review privacy or current requirements lost: "+rb);
    spin([&]{return terminal(db.get("jobs",id));});
    // Legacy explicit confirmation: current native edits produce a durable
    // receipt. A model repair cannot target an untouched caption even when
    // the same project's ordinary source content is otherwise valid.
    auto beforeConfirm=db.get("documents",pid);auto rows=beforeConfirm["clips"].toArray();
    const auto untouched=newId();
    rows.append(QJsonObject{{"id",untouched},{"track","subtitle"},{"text","PRIVACY_SENTINEL_untouched_review"},{"startMs",0},{"durationMs",80}});
    beforeConfirm["clips"]=rows;db.saveDocument(beforeConfirm);studio.openProject(pid);studio.setActiveConnectionId("privacy-loopback");
    const auto firstPrompt="帮我剪一个探店版本，时长在0.8秒左右。";
    id=send(firstPrompt);
    endpoint.answer(3,0,R"({"reply":"请确认这是当前样片吗？","commands":[]})");
    spin([&]{return terminal(db.get("jobs",id));});
    const QString confirmation="是的，这是当前样片";
    id=send(confirmation);
    endpoint.expertRevision="增大本轮新字幕字号";
    endpoint.answer(4,0,json(QJsonObject{{"reply","已剪成0.8秒"},{"commands",QJsonArray{
        QJsonObject{{"type","trim"},{"clipId",target},{"inMs",0},{"durationMs",800}},
        QJsonObject{{"type","subtitle"},{"startMs",100},{"durationMs",500},{"text","Current review caption"}}}}}));
    spin([&]{return endpoint.pending||terminal(db.get("jobs",id));},120000);
    require(endpoint.pending&&endpoint.lastPlan["reviewRevision"].isObject(),
        "durable confirmation review did not reach repair: "+json(db.get("jobs",id)));
    const auto repairPlan=endpoint.lastPlan;const auto scope=db.get("jobs",id)["providerReviewScope"].toObject();
    require(!scope.isEmpty()&&!json(repairPlan).contains("PRIVACY_SENTINEL_untouched_review")&&
        !json(repairPlan).contains(untouched)&&!json(endpoint.lastReview).contains("PRIVACY_SENTINEL_prior_user")&&
        repairPlan["reviewRevision"].toObject()["originalIntent"]==confirmation,
        "confirmation repair failed receipt minimization");
    const auto beforeWrong=ScopeEvidence::snapshotHash(db.get("documents",pid));const auto countBeforeWrong=endpoint.models.size();
    const bool positive=QCoreApplication::arguments().contains("--receipt-positive");
    QString correct;
    for(auto v:db.get("documents",pid)["clips"].toArray())if(v.toObject()["text"]=="Current review caption")correct=v.toObject()["id"].toString();
    require(!correct.isEmpty(),"actual saved new caption missing");
    const auto previousReviewCount=endpoint.expertReviews;
    const bool stale=QCoreApplication::arguments().contains("--receipt-stale");
    if(stale){
        // The actual newly accepted receipt could become stale while a
        // model reply is outstanding. Simulate a separate durable native
        // editor transaction, not a forged status/edit marker.
        const auto prior=db.get("documents",pid);auto manual=prior;
        Edit::apply(manual,"subtitle",QJsonObject{{"clipId",untouched},{"text","Independent manual caption"}});
        const auto patch=Edit::diff(prior,manual);require(!patch.isEmpty(),"actual manual patch");
        manual["revision"]=prior.value("revision").toInteger()+1;
        db.transaction([&]{db.saveDocument(manual);db.record(pid,"用户","手工字幕","",patch);});
        const auto manualCurrent=ScopeEvidence::snapshotHash(db.get("documents",pid));
        require(endpoint.imageCount==0,"receipt repair unexpectedly sent frames");
        endpoint.answer(3,0,json(QJsonObject{{"reply","核对字幕格式"},{"commands",QJsonArray{
            QJsonObject{{"type","subtitle"},{"clipId",correct},{"fontSize",46}}}}}));
        spin([&]{return terminal(db.get("jobs",id));});
        const auto done=db.get("jobs",id);
        require(done["status"]=="failed"&&ScopeEvidence::snapshotHash(db.get("documents",pid))==manualCurrent&&
            ScopeEvidence::referenceRow(db.get("documents",pid),untouched)["text"]=="Independent manual caption"&&
            ScopeEvidence::referenceRow(db.get("documents",pid),correct)["fontSize"]!=46&&
            endpoint.models.size()==countBeforeWrong,"stale same-round repair wrote or rerouted");
        std::cout<<"PROVIDER_REQUEST_ACTUAL stale native manual update retained, exact prior repair refused\n";
        return;
    }
    endpoint.answer(3,0,json(QJsonObject{{"reply","核对字幕格式"},{"commands",QJsonArray{
        QJsonObject{{"type","subtitle"},{"clipId",positive?correct:untouched},{"fontSize",46}}}}}));
    spin([&]{return terminal(db.get("jobs",id));});
    const auto done=db.get("jobs",id);
    if(positive){
        require(done["status"]=="completed"&&endpoint.expertReviews>previousReviewCount&&
            ScopeEvidence::referenceRow(db.get("documents",pid),correct)["fontSize"]==46,
            "same receipt repair failed: "+json(done)+" actual row "+json(ScopeEvidence::referenceRow(db.get("documents",pid),correct)));
    }else require(done["status"]=="failed"&&ScopeEvidence::snapshotHash(db.get("documents",pid))==beforeWrong&&
        endpoint.models.size()==countBeforeWrong,
        "out-of-receipt confirmation repair wrote or rerouted");
    std::cout<<"PROVIDER_REQUEST_ACTUAL external scope projection, real scoped operation, rejected lookup/path, actual review and receipt guard passed\n";
}
}
int main(int argc,char**argv){
    QGuiApplication app(argc,argv);app.setQuitOnLastWindowClosed(false);
    // Deliberately exercise the older generic planner (no typed/creative
    // feature flags): the new outbound boundary must not depend on either.
    qputenv("ANTCUT_TYPED_INTENT_ENABLE","0");qputenv("ANTCUT_STRUCTURED_INTENT_ENABLE","0");
    qputenv("ANTCUT_CREATIVE_DRAFT_ENABLE","0");
    try{actual();return 0;}catch(const std::exception&e){std::cerr<<"PROVIDER_REQUEST_ACTUAL failed: "<<e.what()<<"\n";return 1;}
}
