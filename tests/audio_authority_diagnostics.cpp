#include <exception>
// Independent diagnostic regression. The original --mimo-style-plan test
// retains its pre-audio-authority assertion unchanged.
#define main legacy_chat_routing_main
#include "chat_routing.cpp"
#undef main
#include "scopeevidence.h"
#include <iostream>

namespace {
void mapping() {
    for (const auto *reason : {"本轮未授权新增音频或全片混音",
                               "派生音频操作超出本轮授权",
                               "本轮未授权全片混音", "本轮未授权新增库音频"}) {
        require(Diagnostics::errorCode(QString::fromUtf8(reason))=="audio_authority_denied","audio fixed denial code");
        require(Diagnostics::errorCode(QStringLiteral("方案校验未通过 · ")+QString::fromUtf8(reason))=="audio_authority_denied",
                "wrapped audio denial code");
    }
    require(Diagnostics::errorCode("本轮未授权新增音频或全片混音，未继续修改")=="audio_authority_denied",
            "audio denial at execute stage");
    require(Diagnostics::errorCode("模型未返回可执行的时间线剪辑指令。")=="empty_timeline_plan","empty code not changed");
    require(Diagnostics::errorCode(Diagnostics::emptyPlanNotice())=="empty_timeline_plan" &&
            Diagnostics::errorCode(Diagnostics::emptyPlanNotice()+QStringLiteral("之外"))=="operation_failed",
            "classify only the exact public empty-plan notice");
    require(Diagnostics::errorCode("其他问题：本轮未授权新增音频或全片混音")=="operation_failed",
            "do not classify arbitrary embedded text");
    require(Diagnostics::errorCode("新增音频期间草稿或授权已变化")=="operation_failed","stale scope is not an initial authorization denial");
}
void actual() {
    QTemporaryDir temp;require(temp.isValid(),"temporary synthetic project");
    const auto source=temp.filePath("diagnostic_synthetic_card.mp4");
#ifdef Q_OS_WIN
    const auto encoder="libopenh264";
#else
    const auto encoder="libx264";
#endif
    require(QProcess::execute("ffmpeg",{"-nostdin","-v","error","-f","lavfi","-i","color=teal:s=320x180:r=25:d=3",
            "-c:v",encoder,"-pix_fmt","yuv420p","-threads","1","-an",source})==0,"create diagnostic fixture");
    const QDir logDir(Diagnostics::logDirectory(temp.path()));
    Diagnostics::Session diagnostics(logDir.path());
    Endpoint ep;MediaEngine media;Studio studio(temp.path(),&media);Store db(temp.path());
    // Capture actual failed phase before QTemporaryDir destroys the
    // independent synthetic diagnostic session. Original 18s await and
    // every established assertion remain unchanged. No raw prompt/style/
    // source path or model credentials are included in the phase summary.
    struct FailureEvidence {
        QDir logs;Studio&studio;Endpoint&ep;int exceptions=std::uncaught_exceptions();
        ~FailureEvidence(){
            if(std::uncaught_exceptions()<=exceptions)return;
            try{
                const auto output=qEnvironmentVariable("ANTCUT_AUDIO_AUTHORITY_DIAG_OUT");
                if(output.isEmpty()||!QDir().mkpath(output))return;
                for(const auto&name:logs.entryList({"*.log"},QDir::Files))
                    QFile::copy(logs.filePath(name),QDir(output).filePath("failed-native-"+name));
                QJsonArray actual;
                for(auto v:studio.jobs()){
                    const auto j=QJsonObject::fromVariantMap(v.toMap());
                    actual.append(QJsonObject{{"id",j.value("id")},{"status",j.value("status")},{"stage",j.value("stage")},
                        {"phase",j.value("phase")},{"progress",j.value("progress")}});
                }
                const auto data=QJsonDocument(QJsonObject{{"busy",studio.busy()},{"requestCount",ep.models.size()},
                    {"pending",bool(ep.pending)},{"lastImageCount",ep.imageCount},{"lastBusinessPrompt",ep.lastPlan.value("prompt").isString()},
                    {"lastExecutionMode",ep.lastPlan.value("executionMode")},{"jobs",actual}}).toJson(QJsonDocument::Indented);
                QFile f(QDir(output).filePath("failed-phase.json"));
                if(f.open(QIODevice::WriteOnly))f.write(data);
            }catch(...){}
        }
    } failureEvidence{logDir,studio,ep};
    studio.newProject("synthetic light object display");
    studio.saveStyle({{"id","display"},{"name","轻快物件展示"},{"pace","短镜头"},{"writing","保留画面与现有声音"}});
    studio.setActiveStyleId("display");
    require(studio.saveConnection({{"id","diag-loop"},{"name","local diagnostic"},{"endpoint",ep.url()},
        {"kind","api"},{"model","mimo-v2.6-flash"},{"vision",true},{"visionModel","mimo-v2.6-flash"}}),studio.error());
    studio.setActiveConnectionId("diag-loop");studio.importUrls({QUrl::fromLocalFile(source)});
    awaitCondition(studio,[&]{return studio.timelineClips().size()==1;});
    const auto pid=studio.project()["id"].toString();
    auto snapshot=[&]{return db.get("documents",pid);};
    auto awaitPlan=[&] {
        awaitCondition(studio,[&]{return ep.pending;});
        while(!ep.lastPlan.value("prompt").isString()&&ep.imageCount>0){
            QJsonArray desc,segments;
            for(int i=0;i<ep.imageCount;++i){
                desc.append("青色静态合成画面");
                segments.append(QJsonObject{{"description","青色静态合成画面"},{"ocr",QJsonArray{}}});
            }
            ep.answer(3,0,QString::fromUtf8(QJsonDocument(QJsonObject{{"descriptions",desc},{"segments",segments}}).toJson(QJsonDocument::Compact)));
            awaitCondition(studio,[&]{return ep.pending;});
        }
    };
    // Real positive trim + independent successful verify is retained as a
    // separate linked chain, including the native saved event.
    const QString positivePrompt="按照选择的风格剪辑视频，缩短主画面";
    const QString negativePrompt="按照选择的风格剪辑视频，保持声音原样，不要添加或下载音效，不要全片混音";
    require(studio.send(positivePrompt),studio.error());awaitPlan();
    require(ep.lastPlan["executionMode"]=="plan","actual positive plan");
    ep.answer(3,0,R"({"reply":"拟剪短","commands":[{"type":"trim","clipId":"C1","inMs":400,"durationMs":1800}]})");
    awaitPlan();
    require(ep.lastPlan["executionMode"]=="verify","actual positive verify");
    ep.answer(3,0,R"({"completionCheck":{"status":"passed","summary":"合成素材已裁到指定片段"}})");
    awaitCondition(studio,[&]{return !studio.busy();});
    const auto good=studio.jobs().first().toMap();
    require(good["status"]=="completed"&&snapshot()["clips"].toArray().first().toObject()["durationMs"]==1800,"positive actual save");
    const auto goodId=good["id"].toString();
    studio.undo();
    require(snapshot()["clips"].toArray().first().toObject()["durationMs"]==3000,"positive actual undo");
    QStringList deniedIds;
    for(auto command:QList<QJsonObject>{
        QJsonObject{{"type","addLibraryAudio"},{"kind","effect"},{"query","synthetic bamboo cue"},{"startMs",0},{"durationMs",800}},
        QJsonObject{{"type","autoMixAudio"}}
    }){
        const auto before=snapshot();
        require(studio.send(negativePrompt),studio.error());awaitPlan();
        require(ep.lastPlan["executionMode"]=="plan","negative actual plan");
        ep.answer(3,0,QString::fromUtf8(QJsonDocument(QJsonObject{{"reply","拟音频处理"},{"commands",QJsonArray{command}}}).toJson(QJsonDocument::Compact)));
        awaitCondition(studio,[&]{return ep.pending||!studio.busy();});
        require(ep.pending&&ep.lastPlan["executionMode"]=="plan"&&ep.lastPlan["planFeedback"].toString().startsWith("本轮未授权新增音频或全片混音"),
                "raw audio authority denial must drive the only retry");
        require(ScopeEvidence::snapshotHash(snapshot())==ScopeEvidence::snapshotHash(before),"denied plan wrote before retry");
        ep.answer(3,0,R"({"reply":"没有计划","commands":[]})");
        awaitCondition(studio,[&]{return !studio.busy();});
        const auto failed=studio.jobs().first().toMap();
        const auto jid=failed["id"].toString();
        require(!ep.pending&&failed["status"]=="failed"&&!db.hasRoundEdits(pid,jid)&&
            ScopeEvidence::snapshotHash(snapshot())==ScopeEvidence::snapshotHash(before)&&snapshot()["revision"]==before["revision"],
            "denied and empty retry must preserve all public state");
        const auto terminal = db.get("jobs",jid);
        require(terminal.value("error")==Diagnostics::emptyPlanNotice() &&
                terminal.value("lastValidatedPlanError").toString().startsWith("模型未返回可执行的时间线剪辑指令"),
                "keep the actionable validation detail only in the bounded retry record");
        bool visible = false;
        for(const auto &value: db.list("chat/"+pid)){
            const auto m=value.toObject();
            if(m.value("role")!="assistant" || m.value("jobId")!=jid)continue;
            const auto body=m.value("text").toString();
            require(!body.contains("commands") && !body.contains("按用户要求和当前素材"),
                    "protocol text must not be visible in a failed edit");
            visible |= body.contains(Diagnostics::emptyPlanNotice());
        }
        require(visible,"failed edit must have a readable terminal notice");
        deniedIds<<jid;
    }
    QFile f(logDir.filePath(logDir.entryList({"*.log"},QDir::Files).value(0)));
    require(f.open(QIODevice::ReadOnly),"read actual safety diagnostics");
    const auto raw=f.readAll();
    require(!raw.contains(positivePrompt.toUtf8())&&!raw.contains(negativePrompt.toUtf8())&&!raw.contains(source.toUtf8())&&
        !raw.contains(QString("青色静态合成画面").toUtf8())&&!raw.contains(QString("合成素材已裁到指定片段").toUtf8())&&
        !raw.contains("synthetic bamboo cue"),"diagnostics exposed private payload");
    QList<QJsonObject> records;
    for(const auto &line:raw.split('\n'))if(!line.isEmpty())records<<QJsonDocument::fromJson(line).object();
    auto events=[&](QString jid,QString name){
        QList<QJsonObject> out;
        for(const auto &record:records)if(record["event"]==name&&record["data"].toObject()["jobId"]==jid)out<<record["data"].toObject();
        return out;
    };
    const auto accepted=events(goodId,"plan.accepted"),saved=events(goodId,"edit.saved"),verified=events(goodId,"editor.completion_checked");
    require(accepted.size()==1&&accepted[0]["workerCommandCount"]==1&&accepted[0]["effectiveCommandCount"]==1&&saved.size()==1&&
        verified.size()==1&&verified[0]["result"]=="passed"&&verified[0]["savedTimelineEdit"].toBool(),"positive exact linked diagnostics");
    for(const auto &jid:deniedIds){
        const auto requested=events(jid,"plan.requested"),rejected=events(jid,"plan.rejected"),failed=events(jid,"job.failed");
        require(requested.size()==2&&requested[0]["validationAttempt"]==0&&!requested[0]["hasFeedback"].toBool()&&
            requested[1]["validationAttempt"]==1&&requested[1]["hasFeedback"].toBool(),"linked retry diagnostics");
        require(rejected.size()==2&&rejected[0]["reason"]=="audio_authority_denied"&&rejected[0]["retry"].toBool()&&
            rejected[0]["validationAttempt"]==0&&rejected[0]["workerCommandCount"]==1&&rejected[0]["commandCount"]==1,
            "first audio authorization denial must retain true candidate/worker counts");
        require(rejected[1]["reason"]=="empty_timeline_plan"&&!rejected[1]["retry"].toBool()&&rejected[1]["validationAttempt"]==1&&
            rejected[1]["workerCommandCount"]==0&&rejected[1]["commandCount"]==0&&failed.size()==1&&failed[0]["reason"]=="empty_timeline_plan",
            "empty retry must keep its independent reason and counts");
        require(events(jid,"plan.accepted").isEmpty()&&events(jid,"edit.saved").isEmpty(),"no effective plan or native save for denied job");
        for(const auto &event:events(jid,"worker.started"))
            require(event["operation"]=="analyze"||event["operation"]=="plan","denied plan started an unrelated audio worker");
    }
    const auto capture=qEnvironmentVariable("ANTCUT_AUDIO_AUTHORITY_DIAG_OUT");
    if(!capture.isEmpty()){
        QDir out(capture);require(out.exists()&&out.entryList(QDir::AllEntries|QDir::NoDotAndDotDot|QDir::Hidden|QDir::System).isEmpty(),
                                    "artifact directory must be empty");
        require(QFile::copy(f.fileName(),out.filePath("synthetic-diagnostics.log")),"save actual diagnostic artifact");
    }
    std::cout<<"PASS native positive and two exact first raw audio denial/empty retry/zero write diagnostics\n";
}
}

int main(int argc,char**argv){
    QGuiApplication app(argc,argv);
    try {
        mapping();
        if(!app.arguments().contains("--unit"))actual();
        std::cout<<"PASS fixed audio authorization diagnostic codes\n";return 0;
    } catch(const std::exception&e){std::cerr<<e.what()<<"\n";return 1;}
}
