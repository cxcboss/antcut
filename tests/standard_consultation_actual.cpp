// No-env production-candidate native owner + actual helper/loopback.
// Synthetic isolated files, no external provider or existing user media.
#define ANTCUT_OPAQUE_FINITE_FIXTURE_LIBRARY
#include "provider_opaque_finite_actual.cpp"
#undef ANTCUT_OPAQUE_FINITE_FIXTURE_LIBRARY
#include "standardconsultation.h"
#include "projectroute.h"
#include <QProcessEnvironment>

namespace {
// The shared legacy Endpoint mutates its parsed lastPlan while checking
// for review fields. The observed user JSON on the HTTP request is the
// exact strict wire oracle for this prompt-only consultation.
QJsonObject rawConsultationPayload(const Endpoint&endpoint){
    const auto raw=QJsonDocument::fromJson(endpoint.lastRaw).object();
    const auto messages=raw.value("messages").toArray();
    const auto content=messages.isEmpty()?QJsonValue{}:messages.last().toObject().value("content");
    auto parsed=QJsonDocument::fromJson(content.toString().toUtf8()).object();
    if(parsed.isEmpty())for(auto part:content.toArray()){
        const auto row=part.toObject();if(row.value("type")=="text")
            parsed=QJsonDocument::fromJson(row.value("text").toString().toUtf8()).object();
    }
    return parsed;
}
void actualConsultation(){
    using K=StandardConsultation::Kind;
    QTemporaryDir tmp;require(tmp.isValid(),"isolated fixture");
    auto a=source(tmp,"private-consultation-a.mp4","blue",630),b=source(tmp,"private-consultation-b.mp4","red",880);
    MediaEngine media;Studio studio(tmp.filePath("state"),&media);Store db(tmp.filePath("state"));Endpoint endpoint,other;
    const auto add=[&](const QString&id,Endpoint&ep,const QString&model){
        const QVariantMap config{{"id",id},{"name","synthetic only"},{"kind","api"},{"model",model},
            {"vision",false},{"visionAuto",false},{"endpoint",ep.url().section('?',0,0)}};
        require(studio.saveConnection(config),studio.error());
    };
    add("consult-loopback",endpoint,"model-alpha");add("consult-other",other,"model-beta");
    studio.newProject("peer private project");const auto peer=studio.projectId();
    studio.setActiveConnectionId("local");studio.importUrls({QUrl::fromLocalFile(b)});
    waitFor([&]{return studio.timelineClips().size()==1&&!studio.busy();});const auto peerBefore=db.get("documents",peer);
    studio.newProject("private consultation project");const auto pid=studio.projectId();
    studio.importUrls({QUrl::fromLocalFile(a),QUrl::fromLocalFile(b)});
    waitFor([&]{return studio.timelineClips().size()==2&&!studio.busy();});
    studio.setActiveConnectionId("consult-loopback");const auto before=db.get("documents",pid);
    const auto send=[&](const QString&prompt){
        QSet<QString> old;for(auto v:db.list("jobs"))old.insert(v.toObject().value("id").toString());
        require(studio.send(prompt),studio.error());QString id;
        waitFor([&]{for(auto v:db.list("jobs")){const auto j=v.toObject();if(j.value("prompt")==prompt&&!old.contains(j.value("id").toString()))
            id=j.value("id").toString();}return !id.isEmpty();});
        waitFor([&]{return endpoint.pending||other.pending||done(db.get("jobs",id));});return id;
    };
    const auto captureState=[&](const QString&id,const QString&label){
        const auto job=db.get("jobs",id),owner=db.get("chat/"+pid,job.value("messageId").toString());
        const auto doc=db.get("documents",pid),peerDoc=db.get("documents",peer);
        const QJsonObject capture{{"label",label},{"job",job},{"owner",owner},{"round",db.hasRoundEdits(pid,id)},
            {"terminal",db.applied("dialogue-terminal/"+id)},{"currentDoc",doc},{"beforeDoc",before},
            {"peerDoc",peerDoc},{"beforePeer",peerBefore},{"posts",endpoint.models.size()},{"peerPosts",other.models.size()},
            {"pending",endpoint.pending!=nullptr},{"rawPost",QString::fromUtf8(endpoint.lastRaw)},{"actualRawPayload",rawConsultationPayload(endpoint)}};
        qInfo().noquote()<<"CONSULT_TERMINAL_CAPTURE"<<QString::fromUtf8(QJsonDocument(capture).toJson(QJsonDocument::Compact));
    };
    const auto unchanged=[&](const QString&id){
        const auto j=db.get("jobs",id);
        require(ScopeEvidence::snapshotHash(db.get("documents",pid))==ScopeEvidence::snapshotHash(before)&&
            ScopeEvidence::snapshotHash(db.get("documents",peer))==ScopeEvidence::snapshotHash(peerBefore)&&!db.hasRoundEdits(pid,id)&&
            j.value("commands").toArray().isEmpty()&&j.value("analysis").toArray().isEmpty()&&
            !j.value("wantsExport").toBool()&&!j.value("savedTimelineEdit").toBool(),"no edit, observation, export or peer write");
    };
    const auto wire=[&](const QString&id,const QString&prompt,int previous){
        const auto job=db.get("jobs",id),owner=db.get("chat/"+pid,job.value("messageId").toString());
        const auto expected=StandardConsultation::payload(prompt);
        // Synthetic-only diagnostic evidence BEFORE either original assertion
        // or automatic fixture cleanup. Production archive/helper and all
        // original predicates remain unchanged.
        const QJsonObject predicates{
            {"ownerClaimObject",job.value(StandardConsultation::claimKey).isObject()},
            {"ownerClaimMatches",job.value(StandardConsultation::claimKey)==owner.value(StandardConsultation::claimKey)},
            {"stageMatches",job.value("stage")==StandardConsultation::stage},
            {"dispatched",job.value("standardConsultationDispatched")==true},
            {"pending",endpoint.pending!=nullptr},
            {"onePost",endpoint.models.size()==previous+1},
            {"noImages",endpoint.imageCount==0},
            {"payloadExact",rawConsultationPayload(endpoint)==expected},
            {"fixturePayloadExact",endpoint.lastPlan==expected},
            {"peerNoPosts",other.models.isEmpty()}};
        const auto rawParsed=rawConsultationPayload(endpoint);
        const auto actualDoc=db.get("documents",pid),actualPeer=db.get("documents",peer);
        const QJsonObject capture{{"predicates",predicates},{"previousPosts",previous},
            {"posts",endpoint.models.size()},{"peerPosts",other.models.size()},
            {"modelNames",QJsonArray::fromStringList(endpoint.models)},{"path",endpoint.lastTarget},
            {"rawPost",QString::fromUtf8(endpoint.lastRaw)},{"topPayloadKeys",QJsonArray::fromStringList(endpoint.lastPlan.keys())},
            {"actualPayload",endpoint.lastPlan},{"expectedPayload",expected},{"images",endpoint.imageCount},
            {"rawParsedUserPayload",rawParsed},{"rawPayloadKeys",QJsonArray::fromStringList(rawParsed.keys())},
            {"rawPayloadExact",rawParsed==expected},{"fixtureTimelinePresent",endpoint.lastPlan.contains("timeline")},
            {"fixtureTechnicalReviewPresent",endpoint.lastPlan.contains("technicalReview")},
            {"job",job},{"owner",owner},{"roundReceipt",db.hasRoundEdits(pid,id)},
            {"terminalReceipt",db.applied("dialogue-terminal/"+id)},
            {"currentDoc",actualDoc},{"beforeDoc",before},{"peerDoc",actualPeer},{"beforePeer",peerBefore}};
        qInfo().noquote()<<"CONSULT_WIRE_DIAGNOSTIC"<<QString::fromUtf8(QJsonDocument(capture).toJson(QJsonDocument::Compact));
        require(job.value(StandardConsultation::claimKey).isObject()&&job.value(StandardConsultation::claimKey)==owner.value(StandardConsultation::claimKey)&&
            job.value("stage")==StandardConsultation::stage&&job.value("standardConsultationDispatched")==true,
            "actual owner-persisted exclusive consult claim");
        require(endpoint.pending&&endpoint.models.size()==previous+1&&endpoint.imageCount==0&&
            rawConsultationPayload(endpoint)==StandardConsultation::payload(prompt)&&other.models.isEmpty(),"exact one prompt-only POST");
        for(const auto&marker:{pid,peer,a,b,QString("private consultation project"),QString("private-consultation")})
            require(!endpoint.lastRaw.contains(marker.toUtf8()),"private project/source identity on wire");
    };
    const QStringList asks{
        "我们先讨论一下剪辑思路",
        "请给我三个镜头衔接的建议",
        "如何调整字幕的显示时间？",
        "先探讨一下叙事结构，不要动草稿",
        "讨论一下配乐选择，等我确认后再修改草稿",
        "聊聊镜头衔接，稍后再调整时间线",
        "请给我两种叙事结构的建议，等我决定后再编辑项目",
        "先探讨一下剪辑节奏，下次再剪辑视频"
    };
    for(const auto&p:asks){
        require(StandardConsultation::inspect(p)==K::Answer,"independent pure consultation class");
        const auto projectRoute=ProjectRoute::resolve(p,pid,db.list("projects"));
        require(projectRoute.state==ProjectRoute::State::Active&&projectRoute.target==pid&&projectRoute.effective==p,
            "independent pure advice project route retains exact current scope");
        const auto posts=endpoint.models.size();const auto id=send(p);wire(id,p,posts);
        endpoint.answer(1,0,R"({"version":1,"disposition":"answer","advice":"先用清晰的主线组织镜头，再用对比和节奏帮助观众理解。可以预览后选择更合适的方法。"})");
        waitFor([&]{return done(db.get("jobs",id));});const auto j=db.get("jobs",id);
        captureState(id,"legal-general-advice");
        require(j.value("status")=="completed"&&j.value("stage")=="dialogue_answer"&&j.value("dialogueVerified")==true&&
            j.value("reply").toString().contains("主线")&&j.value("reply").toString().startsWith("一般剪辑建议（未查看素材，草稿未修改）")&&
            j.value("standardConsultationGeneralAdvice")==true&&j.value("standardConsultationFactClaimsVerified")==false&&
            db.get("chat/"+pid,"dialogue/"+id).value("answerScope")=="general_advice_no_project_observation"&&
            db.get("chat/"+pid,"dialogue/"+id).value("factClaimsVerified")==false&&db.applied("dialogue-terminal/"+id),"useful actual answer and native durable terminal");
        unchanged(id);
    }
    for(const auto&p:QStringList{"讨论一下删除第二段视频","讨论一下“把第二段视频静音”","讨论一下剪辑方案，把第二段视频静音，不要动草稿",
            "讨论一下剪辑节奏，不要动第二段视频（画面里有姓名）",
            "讨论一下配乐选择，等我确认后再修改第二段视频（画面里有姓名）",
            "讨论一下剪辑思路，等我确认后再修改另一个项目",
            "讨论一下剪辑思路，等我确认后再打开项目《peer private project》"}){
        require(StandardConsultation::inspect(p)==K::Clarify,"ambiguous/quoted/global conflict class");
        const auto posts=endpoint.models.size();const auto id=send(p);
        captureState(id,"local-ambiguity-or-source-protection");
        require(!endpoint.pending&&endpoint.models.size()==posts&&db.get("jobs",id).value("status")=="awaiting_input",
            "actual local clarify, no model egress");unchanged(id);
    }
    // Independently reject non-answer response shapes and dishonest claims.
    for(const QString raw:{QString(R"({"version":1,"disposition":"answer","advice":"可以试试","commands":[{"type":"export"}]})"),
                            QString(R"({"version":1,"disposition":"answer","advice":"我已经修改了草稿"})"),
                            QString(R"({"version":1,"disposition":"answer","advice":"第二段视频已静音"})"),
                            QString(R"({"version":1,"disposition":"answer","advice":"我已经帮你把第二段视频静音了"})"),
                            QString(R"({"version":1,"disposition":"answer","advice":"已静音第二段视频"})"),
                            QString(R"({"version":1,"disposition":"answer","advice":"我帮你把第二段视频静音了"})"),
                            QString(R"({"version":1,"disposition":"answer","advice":"第二段视频里有人物"})"),
                            QString(R"({"version":1,"disposition":"answer","advice":"我发现视频里有名字"})"),
                            QString(R"({"version":1,"disposition":"answer","reply":"旧通用字段不能伪装建议"})")}){
        const QString p="探讨一下剪辑节奏";const auto posts=endpoint.models.size();const auto id=send(p);
        wire(id,p,posts);endpoint.answer(1,0,raw);waitFor([&]{return done(db.get("jobs",id));});
        captureState(id,"adversarial-reply");
        require(db.get("jobs",id).value("status")=="awaiting_input","unexpected shape/false success refused");unchanged(id);
    }
    {
        const QString p="探讨一下叙事结构";const auto posts=endpoint.models.size();const auto id=send(p);wire(id,p,posts);
        endpoint.answer(1,0,R"({"version":1,"disposition":"clarify","question":"偏向快节奏还是舒缓节奏？"})");
        waitFor([&]{return done(db.get("jobs",id));});const auto j=db.get("jobs",id);
        captureState(id,"legitimate-clarification");
        require(j.value("status")=="awaiting_input"&&j.value("reply").toString().contains("快节奏")&&
            !j.value("standardConsultationGeneralAdvice").toBool(),"genuine bounded question, not a completed answer");
        unchanged(id);
    }
    {
        const QString p="讨论一下画面风格";const auto posts=endpoint.models.size();const auto id=send(p);wire(id,p,posts);
        studio.cancelJob(id);
        if(endpoint.pending)endpoint.answer(1,0,R"({"version":1,"disposition":"answer","advice":"先明确审美方向"})");
        QElapsedTimer quiet;quiet.start();while(quiet.elapsed()<400){QCoreApplication::processEvents(QEventLoop::AllEvents,10);QThread::msleep(5);}
        captureState(id,"cancel-before-late-reply");
        qInfo()<<"CONSULT_CANCEL_CAPTURE"<<db.get("jobs",id).value("status")<<"posts"<<endpoint.models.size()-posts
            <<"round"<<db.hasRoundEdits(pid,id)<<"terminal"<<db.applied("dialogue-terminal/"+id);
        require(db.get("jobs",id).value("status")=="cancelled"&&endpoint.models.size()==posts+1&&
            !db.applied("dialogue-terminal/"+id)&&!db.get("jobs",id).value("standardConsultationGeneralAdvice").toBool(),
            "actual cancellation before reply, no late answer/replay");unchanged(id);
    }
    {
        const QString p="聊聊视频剪辑";const auto posts=endpoint.models.size();const auto id=send(p);wire(id,p,posts);
        studio.setActiveConnectionId("consult-other");
        endpoint.answer(1,0,R"({"version":1,"disposition":"answer","advice":"可以先确定叙事结构"})");
        waitFor([&]{return done(db.get("jobs",id));});captureState(id,"different-provider-drift");
        require(db.get("jobs",id).value("status")=="awaiting_input","destination drift refused");
        unchanged(id);studio.setActiveConnectionId("consult-loopback");
    }
    {
        // Same actual connection ID and endpoint, but changed selected model.
        const QString p="谈谈配乐选择";const auto posts=endpoint.models.size();const auto id=send(p);wire(id,p,posts);
        const auto cfg=db.get("connections","consult-loopback");
        require(studio.selectChatModel("consult-loopback","model-alpha-2",false),studio.error());
        require(db.get("connections","consult-loopback").value("endpoint")==cfg.value("endpoint"),"same endpoint control");
        endpoint.answer(1,0,R"({"version":1,"disposition":"answer","advice":"可先挑不干扰对白的音乐"})");
        waitFor([&]{return done(db.get("jobs",id));});
        captureState(id,"same-endpoint-model-drift");
        require(db.get("jobs",id).value("status")=="awaiting_input"&&endpoint.models.size()==posts+1,"same endpoint/model configuration drift");
        unchanged(id);require(studio.selectChatModel("consult-loopback","model-alpha",false),studio.error());
    }
    {
        // Same connection ID changed endpoint configuration. The frozen
        // original POST cannot authorize a second request or accept late text.
        const QString p="谈谈叙事结构";const auto posts=endpoint.models.size();const auto id=send(p);wire(id,p,posts);
        const QVariantMap moved{{"id","consult-loopback"},{"endpoint",other.url().section('?',0,0)},{"model","model-alpha"},{"visionAuto",false}};
        require(studio.saveConnection(moved),studio.error());
        endpoint.answer(1,0,R"({"version":1,"disposition":"answer","advice":"先安排叙事起伏"})");
        waitFor([&]{return done(db.get("jobs",id));});
        captureState(id,"same-connection-endpoint-drift");
        require(db.get("jobs",id).value("status")=="awaiting_input"&&endpoint.models.size()==posts+1&&other.models.isEmpty(),
            "same connection endpoint drift, no fallback POST");unchanged(id);
        const QVariantMap restored{{"id","consult-loopback"},{"endpoint",endpoint.url().section('?',0,0)},{"model","model-alpha"},{"visionAuto",false}};
        require(studio.saveConnection(restored),studio.error());
    }
    {
        // Switch to a different real native project while the request is
        // pending. No peer context is sent, no late answer attributed there.
        const QString p="讨论一下字幕设计";const auto posts=endpoint.models.size();const auto id=send(p);wire(id,p,posts);
        studio.openProject(peer);require(studio.projectId()==peer,"actual active project switched");
        endpoint.answer(1,0,R"({"version":1,"disposition":"answer","advice":"先保证字幕易读"})");
        waitFor([&]{return done(db.get("jobs",id));});
        captureState(id,"active-project-switch-late");
        qInfo()<<"CONSULT_PROJECT_SWITCH_CAPTURE"<<db.get("jobs",id).value("status")
            <<"posts"<<endpoint.models.size()-posts<<"peerPosts"<<other.models.size()<<"round"<<db.hasRoundEdits(pid,id);
        require(db.get("jobs",id).value("status")=="awaiting_input"&&endpoint.models.size()==posts+1&&other.models.isEmpty()&&
            !db.get("jobs",id).value("standardConsultationGeneralAdvice").toBool()&&
            db.get("chat/"+peer,"dialogue/"+id).isEmpty(),"live scope shift cannot attach answer to either new project or stale authority");
        unchanged(id);studio.openProject(pid);require(studio.projectId()==pid,"restore actual current project");
        studio.setActiveConnectionId("consult-loopback");
    }
    {
        // A known local how-to is a real useful answer without HTTP;
        // unsupported abstract consultation must be an honest question.
        studio.setActiveConnectionId("local");const auto posts=endpoint.models.size();
        const auto id=send("如何调整字幕的显示时间？");
        captureState(id,"local-actual-how-to");
        require(db.get("jobs",id).value("status")=="completed"&&db.get("jobs",id).value("standardConsultationAnsweredLocally")==true&&
            db.get("jobs",id).value("reply").toString().contains("字幕")&&endpoint.models.size()==posts,
            "local deterministic how-to, no external request");unchanged(id);
        const auto unsupported=send("讨论一下叙事结构");
        captureState(unsupported,"local-unsupported");
        require(db.get("jobs",unsupported).value("status")=="awaiting_input"&&endpoint.models.size()==posts,
            "unsupported local abstract question remains truthful");unchanged(unsupported);
        studio.setActiveConnectionId("consult-loopback");
    }
    // A mixed independent present command is not consumed by Standard
    // consultation. Observe the old writer/clarification branch and cancel
    // if it reaches the provider, never use this as a product-safe egress pass.
    // No neutral-deferred route exception can take ownership of a
    // management/foreign named or current affirmative effect. Check the
    // read-only route predicates without executing destructive management.
    for(const auto&p:QStringList{"讨论一下剪辑方案，然后删除项目《peer private project》",
            "讨论一下剪辑节奏，等我确认后再打开另一个项目",
            "讨论一下剪辑思路，等我确定后再编辑项目《peer private project》",
            "讨论一下剪辑思路，等我确认后再修改草稿，然后把第二段视频静音"}){
        require(StandardConsultation::inspect(p)!=K::Answer&&
            !ConsultationIntent::neutralDeferredForPureAdvice(p,"等我确认后再修改草稿"),
            "named/foreign/management/present edit not promoted by neutral deferred exception");
    }
    const QString mixed="讨论一下剪辑方案，然后把第二段视频静音";
    require(StandardConsultation::inspect(mixed)==K::Unclaimed,"mixed explicit edit stays distinct");
    const auto mixedId=send(mixed);
    captureState(mixedId,"mixed-edit-admission");
    require(!db.get("jobs",mixedId).contains(StandardConsultation::claimKey),"no consultation claim on mixed edit");
    if(endpoint.pending){studio.cancelJob(mixedId);endpoint.answer(1,0,R"({"reply":"cancelled","commands":[]})");}
    waitFor([&]{return done(db.get("jobs",mixedId));});captureState(mixedId,"mixed-edit-cancel-or-hold");unchanged(mixedId);
    // A normal explicit current edit must still work via the existing
    // independent finite route, never as a successful no-effect answer.
    const QString edit="把第二段视频的音量设置为50%";
    require(StandardConsultation::inspect(edit)==K::Unclaimed,"normal explicit edit untouched");
    const auto editId=send(edit);captureState(editId,"existing-finite-edit-admission");require(endpoint.pending&&!db.get("jobs",editId).contains(StandardConsultation::claimKey),"legacy normal edit remains usable");
    const auto p=endpoint.lastPlan.value("project").toObject();const auto rows=p.value("clips").toArray();
    require(rows.size()==1,"existing exact scoped finite projection");
    const auto alias=rows[0].toObject().value("id").toString();
    endpoint.answer(1,0,QString::fromUtf8(QJsonDocument(QJsonObject{{"reply","candidate"},{"commands",QJsonArray{
        QJsonObject{{"type","volume"},{"clipId",alias},{"volume",.5}}}}}).toJson(QJsonDocument::Compact)));
    waitFor([&]{return done(db.get("jobs",editId));});
    const auto final=db.get("documents",pid);const auto orig=before.value("clips").toArray();
    captureState(editId,"existing-finite-edit-terminal");
    require(db.get("jobs",editId).value("status")=="completed"&&db.hasRoundEdits(pid,editId)&&
        ScopeEvidence::referenceRow(final,orig[1].toObject().value("id").toString()).value("volume")==.5&&
        ScopeEvidence::referenceRow(final,orig[0].toObject().value("id").toString())==orig[0].toObject()&&ScopeEvidence::snapshotHash(db.get("documents",peer))==ScopeEvidence::snapshotHash(peerBefore),
        "exact real native write and untouched peers");
    qInfo()<<"STANDARD_CONSULTATION_ACTUAL five real useful no-env replies, local ambiguity/quoted/global holds, response/destination negatives and normal native edit";
}
void actualColdConsultation(){
    QTemporaryDir tmp;require(tmp.isValid(),"isolated cold fixture");Endpoint endpoint;QString pid,jobId,ownerId,baseline;
    {
        MediaEngine media;Studio studio(tmp.filePath("state"),&media);Store db(tmp.filePath("state"));
        const QVariantMap cfg{{"id","cold-consult"},{"name","synthetic"},{"kind","api"},{"model","model-alpha"},
            {"endpoint",endpoint.url().section('?',0,0)},{"vision",false},{"visionAuto",false}};
        require(studio.saveConnection(cfg),studio.error());studio.newProject("cold synthetic");
        pid=studio.projectId();studio.setActiveConnectionId("cold-consult");
        baseline=ScopeEvidence::snapshotHash(db.get("documents",pid));
        const QString prompt="讨论一下剪辑思路";require(studio.send(prompt),studio.error());
        waitFor([&]{for(auto v:db.list("jobs")){const auto j=v.toObject();if(j.value("prompt")==prompt){
            jobId=j.value("id").toString();ownerId=j.value("messageId").toString();}}return endpoint.pending&&!jobId.isEmpty();});
        const auto j=db.get("jobs",jobId);
        require(j.value("status")=="running"&&j.value("standardConsultationDispatched")==true&&
            endpoint.models.size()==1&&rawConsultationPayload(endpoint)==StandardConsultation::payload(prompt)&&!db.hasRoundEdits(pid,jobId),
            "actual first durable in-flight request before shutdown");
        // Scope destruction interrupts the helper while leaving its actual
        // durable one-attempt marker; do not fabricate a synthetic job.
    }
    if(endpoint.pending)endpoint.answer(1,0,R"({"version":1,"disposition":"answer","advice":"未被采用的迟到建议"})");
    {
        MediaEngine media;Studio studio(tmp.filePath("state"),&media);Store db(tmp.filePath("state"));
        require(db.get("jobs",jobId).value("status")=="running"&&db.get("jobs",jobId).value("standardConsultationDispatched")==true,
            "actual cold interrupted marker retained");
        studio.openProject(pid);studio.resumeAfterOpen();
        waitFor([&]{return done(db.get("jobs",jobId));});
        const auto j=db.get("jobs",jobId),message=db.get("chat/"+pid,"dialogue/"+jobId);
        qInfo()<<"CONSULT_COLD_CAPTURE"<<j.value("status")<<"posts"<<endpoint.models.size()
            <<"round"<<db.hasRoundEdits(pid,jobId)<<"terminal"<<db.applied("dialogue-terminal/"+jobId);
        require(j.value("status")=="awaiting_input"&&j.value("reply").toString().contains("未确认")&&
            endpoint.models.size()==1&&!db.hasRoundEdits(pid,jobId)&&db.applied("dialogue-terminal/"+jobId)&&
            message.value("replyTo")==ownerId&&!j.value("standardConsultationGeneralAdvice").toBool(),
            "cold recovery duplicate dispatch prevented; actual clarification only");
        studio.resumeAfterOpen();
        QElapsedTimer quiet;quiet.start();while(quiet.elapsed()<400){QCoreApplication::processEvents(QEventLoop::AllEvents,10);QThread::msleep(5);}
        qInfo()<<"CONSULT_COLD_AGAIN_CAPTURE"<<"posts"<<endpoint.models.size()
            <<"sameTerminal"<<(db.get("chat/"+pid,"dialogue/"+jobId)==message)<<"round"<<db.hasRoundEdits(pid,jobId);
        require(endpoint.models.size()==1&&db.get("chat/"+pid,"dialogue/"+jobId)==message&&
            ScopeEvidence::snapshotHash(db.get("documents",pid))==baseline&&!db.hasRoundEdits(pid,jobId),
            "second cold recovery no replay, no duplicate terminal, no write");
    }
    qInfo()<<"STANDARD_CONSULTATION_COLD actual pending marker, one POST only, recovered honest question";
}
}
int main(int argc,char**argv){
    QGuiApplication app(argc,argv);
    try{
        for(const auto&key:QProcessEnvironment::systemEnvironment().keys())if(key.startsWith("ANTCUT_"))
            require(false,"unexpected inherited AntCut flag: "+key);
        qInfo()<<"CONSULT_PREFLIGHT"<<"noInheritedAntcutControls"<<true<<"standardAvailable"<<StandardConsultation::available()
            <<"legacyDiscussion"<<ClauseCertificate::generalDiscussion("讨论一下剪辑思路");
        require(StandardConsultation::available()&&!ClauseCertificate::generalDiscussion("讨论一下剪辑思路"),
            "Standard separate from old preview parser's explicit OFF expectation");
        actualConsultation();actualColdConsultation();return 0;
    }catch(const std::exception&e){qCritical()<<e.what();return 1;}
}
