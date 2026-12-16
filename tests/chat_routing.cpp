#include "core/sourceanalysis.h"
#include "common.h"
#include "core/analysisinput.h"
#include "providerrequest.h"
#include "core/diagnostics.h"
#include "media/mediaengine.h"
#include "studio.h"
#include <QElapsedTimer>
#include <QGuiApplication>
#include <QImage>
#include <QProcess>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QThread>
#include <QTimer>
#include <csignal>
#include <source_location>

// Hold a real HTTP response across a model switch. Each endpoint has its own
// loopback port so a changed label alone cannot satisfy this test.
class Endpoint {
  public:
    QTcpServer server;
    QStringList models;
    QString lastTarget;
    QString lastInstruction;
    QJsonObject lastPlan,lastReview;
    QByteArray lastRaw;
    int imageCount = 0;
    bool captureImages = false;QList<QImage> lastImages;
    int expertReviews = 0;
    QString expertRevision;
    QSize sampledSize;
    QTcpSocket *pending = nullptr;
    bool advertisesVision = false;

    Endpoint() {
        require(server.listen(QHostAddress::LocalHost), server.errorString());
        QObject::connect(&server, &QTcpServer::newConnection, &server, [this] {
            auto socket = server.nextPendingConnection();
            QObject::connect(socket, &QTcpSocket::readyRead, socket, [this, socket, buffer = QByteArray()]() mutable {
                buffer += socket->readAll();
                const auto end = buffer.indexOf("\r\n\r\n");
                if (end < 0) return;
                const auto headers = buffer.left(end).split('\n');
                int length = 0;
                for (const auto &header : headers)
                    if (header.toLower().startsWith("content-length:"))
                        length = header.mid(15).trimmed().toInt();
                if (buffer.size() < end + 4 + length) return;
                lastTarget = QString::fromUtf8(headers.front().split(' ').value(1));
                if (headers.front().startsWith("GET ")) {
                    const QJsonObject textOnly{{"input", QJsonArray{"text"}}};
                    QJsonArray catalog{
                        QJsonObject{{"id","model-beta"}, {"modalities", textOnly}},
                        QJsonObject{{"id","model-beta-2"}, {"modalities", textOnly}},
                        QJsonObject{{"id","model-alpha"}, {"modalities", textOnly}},
                        QJsonObject{{"id","manual-first"}, {"modalities", textOnly}}};
                    if (advertisesVision) {
                        const QJsonObject acceptsImages{{"input", QJsonArray{"text","image"}}, {"output", QJsonArray{"text"}}};
                        for (const auto *name : {"image-model", "image-model-z"})
                            catalog.append(QJsonObject{{"id",name}, {"modalities", acceptsImages}});
                    }
                    write(socket, {{"data", catalog}});
                    return;
                }
                lastRaw=buffer.mid(end + 4,length);
                const auto payload = QJsonDocument::fromJson(buffer.mid(end + 4, length)).object();
                models << payload["model"].toString();
                const auto messages = payload["messages"].toArray();
                if (!messages.isEmpty()) {
                    lastInstruction = messages.first().toObject()["content"].toString();
                    const auto content = messages.last().toObject().value("content");
                    imageCount = 0;lastImages.clear();
                    for (const auto &part : content.toArray()) {
                        if (part.toObject()["type"] != "image_url") continue;
                        const auto uri = part.toObject()["image_url"].toObject()["url"].toString().toLatin1();
                        const auto image=QImage::fromData(QByteArray::fromBase64(uri.mid(uri.indexOf(',') + 1)), "JPEG");
                        sampledSize=image.size();if(captureImages)lastImages.append(image);
                        ++imageCount;
                    }
                    lastPlan = QJsonDocument::fromJson(content.toString().toUtf8()).object();
                    if (lastPlan.isEmpty())
                        for (const auto &part : content.toArray()) {
                            const auto piece = part.toObject();
                            if (piece["type"] == "text")
                                lastPlan = QJsonDocument::fromJson(piece["text"].toString().toUtf8()).object();
                        }
                }
                pending = socket;
                if (lastPlan["rows"].isArray() && lastPlan["allowed"].isArray() && lastPlan.contains("pictureEndMs")) {
                    QJsonArray repairs;
                    if(!lastPlan["gaps"].toArray().isEmpty() && lastPlan["allowed"].toArray().contains("closeGaps"))
                        repairs.append("closeGaps");
                    if(lastPlan["allowed"].toArray().contains("trimTail")) repairs.append("trimTail");
                    answer(6,0,QString::fromUtf8(QJsonDocument(QJsonObject{{"repairs",repairs},{"summary","已核对时间线"}}).toJson()));
                    return;
                }
                if (lastPlan["timeline"].isObject() && lastPlan["technicalReview"].isObject()) {
                    ++expertReviews;
                    lastReview=lastPlan;
                    if (!expertRevision.isEmpty()) {
                        const auto fix = expertRevision;
                        expertRevision.clear();
                        answer(9, 0, QString::fromUtf8(QJsonDocument(QJsonObject{{"approved", false},
                            {"summary", "需要返修"}, {"fix", fix}}).toJson(QJsonDocument::Compact)));
                    } else {
                        answer(9, 0, R"({"approved":true,"summary":"连续性和字幕均符合要求","fix":""})");
                    }
                }
            });
        });
    }
    QString url() const {
        return QString("http://127.0.0.1:%1/v1/chat/completions?revision=2").arg(server.serverPort());
    }
    static void write(QTcpSocket *socket, const QJsonObject &value) {
        const auto data = QJsonDocument(value).toJson(QJsonDocument::Compact);
        writeBytes(socket, "application/json", data);
    }
    static void writeBytes(QTcpSocket *socket, const QByteArray &type, const QByteArray &data) {
        socket->write("HTTP/1.1 200 OK\r\nContent-Type: " + type + "\r\nConnection: close\r\nContent-Length: "
                      + QByteArray::number(data.size()) + "\r\n\r\n" + data);
        socket->disconnectFromHost();
    }
    // The finite planner receives exactly one target, under a fresh
    // alias. Only mock commands aimed at that target can use the alias.
    QJsonArray scopedReply(QJsonArray commands, const QString &intended) const {
        const auto rows=lastPlan.value("project").toObject().value("clips").toArray();
        require(rows.size()==1,"限定操作只应发送一个片段");
        const auto row=rows.first().toObject();
        const auto alias=row.value("editRef").toString();
        require(!alias.isEmpty() && row.value("id")==alias,"只允许使用本次请求的临时编号");
        for(qsizetype i=0;i<commands.size();++i){
            auto cmd=commands.at(i).toObject();
            if(cmd.value("clipId")!=intended)continue;
            cmd["clipId"]=alias;
            commands.replace(i,cmd);
        }
        return commands;
    }
    void answer(int input, int cached, QString content = R"({"reply":"已收到","commands":[]})") {
        require(pending, "没有待处理请求");
        const QJsonObject message{{"content",content}};
        write(pending, {{"choices", QJsonArray{QJsonObject{{"message",message}}}},
                        {"usage", QJsonObject{{"prompt_tokens",input},{"completion_tokens",3},
                                              {"prompt_cache_hit_tokens",cached}}}});
        pending = nullptr;
    }
};
void awaitCondition(Studio &studio, const std::function<bool()> &ready,
                    const std::source_location &caller = std::source_location::current()) {
    QElapsedTimer timer;
    timer.start();
    while (!ready()) {
        require(studio.error().isEmpty(), studio.error());
        require(timer.elapsed() < 18000, QStringLiteral("等待超时 · 第 %1 行 · %2").arg(caller.line()).arg(studio.status()));
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
        QThread::msleep(3);
    }
}

void verifyMiMoStyleEdit(bool emptyFirstPlan, bool starter = false) {
    QTemporaryDir directory;
    require(directory.isValid(), "临时资料库不可用");
    const auto source = directory.filePath("gameplay.mp4");
#ifdef Q_OS_WIN
    constexpr auto encoder = "libopenh264";
#else
    constexpr auto encoder = "libx264";
#endif
    require(QProcess::execute("ffmpeg", {"-nostdin", "-v", "error", "-f", "lavfi",
                                         "-i", "color=blue:s=160x90:r=25:d=3",
                                         "-c:v", encoder, "-pix_fmt", "yuv420p", source}) == 0,
            "无法生成风格剪辑视频");
    const QDir logDir(Diagnostics::logDirectory(directory.path()));
    Diagnostics::Session diagnostics(logDir.path());
    Endpoint endpoint;
    MediaEngine media;
    Studio studio(directory.path(), &media);
    studio.newProject("风格剪辑测试");
    studio.saveStyle({{"id", "gameplay"}, {"name", "06-小游戏-僵尸潮来袭"},
                      {"pace", "开头快切"}, {"writing", "直接说明画面动作"}});
    studio.setActiveStyleId("gameplay");
    require(studio.saveConnection({{"id", "mimo"}, {"name", "本地测试端点"},
        {"endpoint", endpoint.url()}, {"kind", "api"}, {"model", "mimo-v2.6-flash"},
        {"vision", true}, {"visionModel", "mimo-v2.6-flash"}}), studio.error());
    studio.setActiveConnectionId("mimo");
    if (starter) {
        studio.importBinUrls({QUrl::fromLocalFile(source)});
        awaitCondition(studio,[&]{return !studio.busy()&&studio.project().value("assets").toList().size()==1;});
    } else {
        studio.importUrls({QUrl::fromLocalFile(source)});
        awaitCondition(studio, [&] { return studio.timelineClips().size() == 1; });
    }
    const auto imported = studio.timelineClips();
    const auto awaitPlan = [&] {
        awaitCondition(studio, [&] { return endpoint.pending; });
        while (!endpoint.lastPlan.value("prompt").isString() && endpoint.imageCount > 0) {
            QJsonArray descriptions, segments;
            for (int i = 0; i < endpoint.imageCount; ++i) {
                descriptions.append("蓝色游戏画面");
                segments.append(QJsonObject{{"description", "蓝色游戏画面"}, {"ocr", QJsonArray{}}});
            }
            endpoint.answer(8, 0, QString::fromUtf8(QJsonDocument(QJsonObject{
                {"descriptions", descriptions}, {"segments", segments}}).toJson(QJsonDocument::Compact)));
            awaitCondition(studio, [&] { return endpoint.pending; });
        }
    };
    const auto request = QStringLiteral("按照选择的风格剪辑视频");
    if (starter) {
        // Simulate a metadata-only change while retaining the imported bytes.
        Store copy(directory.path());
        auto doc=copy.get("documents",studio.projectId());
        auto asset=doc.value("assets").toArray().first().toObject();
        asset["contentSignature"]=asset.value("contentSignature").toString().section('/',0,1)+"/1";
        doc["assets"]=QJsonArray{asset};
        copy.put("documents",studio.projectId(),doc);
        studio.openProject(studio.projectId());
        for (const auto &text : {request, request + "\n风格 · 06-小游戏-僵尸潮来袭"}) {
            require(studio.send(text), studio.error());
            awaitPlan();
            require(endpoint.lastPlan["style"].toObject()["pace"]=="开头快切"&&
                    endpoint.lastPlan["project"].toObject()["assets"].toArray().size()==1&&
                    endpoint.lastPlan["project"].toObject()["clips"].toArray().isEmpty()&&
                    endpoint.models.last()=="mimo-v2.6-flash","首剪缺少所选风格、模型或素材");
            endpoint.answer(8,0,R"({"reply":"拟编排主画面","commands":[{"type":"assembleVideo","segments":[{"assetId":"A1","inMs":0,"durationMs":800},{"assetId":"A1","inMs":1400,"durationMs":1000}]}]})");
            awaitCondition(studio,[&]{return endpoint.pending||!studio.busy();});
            if(endpoint.pending){
                require(endpoint.lastPlan["executionMode"]=="verify","首剪未进入验收 · "+endpoint.lastPlan["planFeedback"].toString());
                endpoint.answer(8,0,R"({"completionCheck":{"status":"passed","summary":"已核对主画面片段"}})");
                awaitCondition(studio,[&]{return !studio.busy();});
            }
            require(studio.jobs().first().toMap()["status"]=="completed"&&studio.timelineClips().size()==2&&
                studio.timelineClips().last().toMap()["inMs"]==1400,"首剪未生成两段草稿 · "+studio.status());
            studio.undo();
            require(studio.timelineClips().isEmpty(),"首剪未能一次撤销");
        }
        // A true content mismatch must stop before planning or frame upload.
        doc=copy.get("documents",studio.projectId());
        asset["contentId"]=QString(64,'0');
        doc["assets"]=QJsonArray{asset};
        copy.put("documents",studio.projectId(),doc);
        studio.openProject(studio.projectId());
        const auto count=endpoint.models.size();
        require(studio.send(request),studio.error());
        QElapsedTimer waited;waited.start();
        while(!endpoint.pending && waited.elapsed()<8000 && studio.jobs().first().toMap()["status"]!="failed"){
            QCoreApplication::processEvents(QEventLoop::AllEvents,20);
            QThread::msleep(3);
        }
        require(!endpoint.pending&&endpoint.models.size()==count&&studio.timelineClips().isEmpty()&&
                studio.jobs().first().toMap()["status"]=="failed","内容不一致的素材不应进入首剪");
        return;
    }
    require(studio.send(request), studio.error());
    awaitPlan();
    require(endpoint.lastPlan["executionMode"] == "plan" &&
            endpoint.lastPlan["style"].toObject()["name"] == "06-小游戏-僵尸潮来袭" &&
            !endpoint.lastPlan["analysis"].toArray().isEmpty(),
            QStringLiteral("按风格剪辑时未把选中风格和画面一起交给规划器（%1，%2，%3 帧组，%4 张图片）")
                .arg(endpoint.lastPlan["executionMode"].toString(), endpoint.lastPlan["style"].toObject()["name"].toString())
                .arg(endpoint.lastPlan["analysis"].toArray().size()).arg(endpoint.imageCount));
    const bool windowsPlanner = endpoint.lastPlan["requiresTimelineEdit"].isBool();
#ifdef Q_OS_WIN
    require(windowsPlanner, "Windows 规划器未收到明确剪辑意图");
#endif
    if (emptyFirstPlan) {
        endpoint.answer(8, 0, R"({"reply":"已按风格剪辑","commands":[]})");
        awaitCondition(studio, [&] { return endpoint.pending || !studio.busy(); });
        require(endpoint.pending && endpoint.lastPlan["executionMode"] == "plan" &&
                !endpoint.lastPlan["planFeedback"].toString().isEmpty() && studio.timelineClips() == imported,
                "空剪辑方案必须先按具体错误重新规划，再写入和验收");
    }
    endpoint.answer(8, 0, R"({"reply":"拟缩短主画面","commands":[
        {"type":"trim","clipId":"C1","inMs":400,"durationMs":1600}]})");
    awaitCondition(studio, [&] { return endpoint.pending || !studio.busy(); });
    require(endpoint.pending && endpoint.lastPlan["executionMode"] == "verify" &&
            endpoint.lastPlan["project"].toObject()["clips"].toArray().first().toObject()["durationMs"] == 1600 &&
            endpoint.lastPlan["verifiedSteps"].toArray().size() == 1 &&
            endpoint.lastInstruction.startsWith("你是剪辑蚁的验收助手"), "验收没有收到剪后实测时间线和独立验收要求");
    if (!emptyFirstPlan) {
        endpoint.answer(8, 0, R"({"reply":"已按原要求核对","commands":[]})");
        awaitCondition(studio, [&] { return endpoint.pending || !studio.busy(); });
        require(endpoint.pending && endpoint.lastPlan["executionMode"] == "verify" &&
                endpoint.lastPlan["validationFeedback"].toString().contains("completionCheck"),
                "缺少验收字段必须以原草稿和具体字段错误请求修正");
    }
    endpoint.answer(8, 0, R"({"completionCheck":{"status":"passed","summary":"主轨原片入点为 0.4 秒，剪后长度为 1.6 秒"}})");
    awaitCondition(studio, [&] { return !studio.busy(); });
    const auto done = studio.jobs().first().toMap();
    require(done["status"] == "completed" && done["outputPath"].toString().isEmpty(),
            QStringLiteral("核对有效后应该完成草稿且不导出 · ") + done["error"].toString());
    require(studio.timelineClips().first().toMap()["inMs"] == 400 &&
            studio.timelineClips().first().toMap()["durationMs"] == 1600, "草稿未保存已验证的原片入点和片长");
    {
        Store reopened(directory.path());
        const auto doc = reopened.get("documents", done["projectId"].toString());
        require(doc["clips"].toArray().first().toObject()["durationMs"] == 1600, "验收通过的时间线未写入资料库");
    }
    studio.undo();
    require(studio.timelineClips() == imported, "一次撤销应回到发送剪辑请求前的时间线");

    QString failedJobId, failureEvent, failureReason, protocolFailureId;
    if (emptyFirstPlan) {
        require(studio.send(request + "，不要下载音效。"), studio.error());
        awaitPlan();
        endpoint.answer(8, 0, R"({"reply":"拟下载音效","commands":[
            {"type":"addLibraryAudio","kind":"effect","query":"riser","startMs":0,"durationMs":800}]})");
        awaitCondition(studio, [&] { return endpoint.pending || !studio.busy(); });
        require(endpoint.pending && endpoint.lastPlan["executionMode"] == "plan" &&
                !endpoint.lastPlan["planFeedback"].toString().isEmpty(),
                "过滤掉违背要求的指令后，如果没有可执行操作，应重新规划");
        endpoint.answer(8, 0, R"({"reply":"已按风格剪辑","commands":[]})");
        awaitCondition(studio, [&] { return endpoint.pending || !studio.busy(); });
        const auto failed = studio.jobs().first().toMap();
        require(!endpoint.pending && failed["status"] == "failed" && studio.timelineClips() == imported,
                "重试后仍没有剪辑指令时应保留时间线，并且无需进入验收");
        failedJobId = failed["id"].toString();
        failureEvent = "plan.rejected";
        failureReason = "empty_timeline_plan";

        require(studio.send("如何按照选择的风格剪辑视频？"), studio.error());
        awaitPlan();
        endpoint.answer(8, 0, R"({"reply":"请选择风格，再发送剪辑指令","commands":[]})");
        awaitCondition(studio, [&] { return endpoint.pending || !studio.busy(); });
        const auto advice=studio.jobs().first().toMap();
        require(!endpoint.pending && advice["status"]=="completed" && advice["stage"]=="dialogue_answer" &&
                advice["reply"].toString().contains("请选择风格") && studio.timelineClips()==imported,
                "纯咨询应直接回复用户，不要求验收或写入草稿");

        studio.newProject("没有素材的风格剪辑");
        studio.setActiveConnectionId("mimo");
        require(studio.send(request), studio.error());
        awaitCondition(studio,[&]{return endpoint.pending || (!studio.jobs().isEmpty() &&
            studio.jobs().first().toMap()["projectId"]==studio.projectId() &&
            studio.jobs().first().toMap()["status"]=="awaiting_input");});
        const auto waiting=studio.jobs().first().toMap();
        require(!endpoint.pending && waiting["status"]=="awaiting_input" &&
                waiting["reply"].toString().contains("导入素材") && studio.timelineClips().isEmpty(),
                "素材不足时应在本地等待补充且保留草稿");
    } else {
        require(studio.send(request), studio.error());
        awaitPlan();
        const auto original = imported.first().toMap();
        const QJsonObject noChange{{"type", "trim"}, {"clipId", "C1"},
            {"inMs", QJsonValue::fromVariant(original["inMs"])}, {"durationMs", QJsonValue::fromVariant(original["durationMs"])}};
        endpoint.answer(8, 0, QString::fromUtf8(QJsonDocument(QJsonObject{
            {"reply", "拟剪辑"}, {"commands", QJsonArray{noChange}}}).toJson(QJsonDocument::Compact)));
        awaitPlan();
        require(endpoint.lastPlan["executionMode"]=="plan" &&
                endpoint.lastPlan["planFeedback"].toString().contains("安全缩短") &&
                studio.timelineClips()==imported,"无变化的剪辑应在落盘前退回重规划");
        endpoint.answer(8,0,QString::fromUtf8(QJsonDocument(QJsonObject{
            {"reply","仍未修改"},{"commands",QJsonArray{noChange}}}).toJson(QJsonDocument::Compact)));
        awaitCondition(studio, [&] { return endpoint.pending || !studio.busy(); });
        const auto failed = studio.jobs().first().toMap();
        require(!endpoint.pending && failed["status"] == "failed" && studio.timelineClips() == imported,
                "操作未改变草稿时不能把明确的剪辑任务验收为完成");
        failedJobId = failed["id"].toString();
        failureEvent = "plan.rejected";
        failureReason = "unsafe_main_trim";

        if (windowsPlanner) {
            require(studio.send(request), studio.error());
            awaitPlan();
            endpoint.answer(8, 0, R"({"reply":"拟缩短主画面","commands":[
                {"type":"trim","clipId":"C1","inMs":400,"durationMs":1500}]})");
            awaitPlan();
            require(endpoint.lastPlan["executionMode"] == "verify", "编辑后应进入验收");
            endpoint.answer(8, 0, R"({"completionCheck":{"status":"passed","summary":" "},"commands":[]})");
            awaitCondition(studio, [&] { return endpoint.pending || !studio.busy(); });
            require(endpoint.pending && endpoint.lastPlan["validationFeedback"].toString().contains("completionCheck.summary"),
                    "摘要缺失时应明确请求补齐该字段");
            endpoint.answer(8, 0, R"({"completionCheck":{"status":"unknown","summary":"内部模型文案"},"commands":[]})");
            awaitCondition(studio, [&] { return endpoint.pending || !studio.busy(); });
            const auto failure = studio.jobs().first().toMap();
            require(!endpoint.pending && failure["status"] == "failed" &&
                    studio.timelineClips().first().toMap()["durationMs"] == 1500,
                    "连续两次返回无效验收结果时应结束请求，并保留已写入的草稿");
            protocolFailureId = failure["id"].toString();
        }
    }

    QFile log(logDir.filePath(logDir.entryList({"*.log"}, QDir::Files).value(0)));
    require(log.open(QIODevice::ReadOnly), "无法读取风格剪辑诊断日志");
    const auto contents = log.readAll();
    require(!contents.contains(request.toUtf8()) && !contents.contains(QString("蓝色游戏画面").toUtf8()) &&
            !contents.contains(QString("主轨原片入点为").toUtf8()) && !contents.contains(source.toUtf8()) &&
            !contents.contains(QString("内部模型文案").toUtf8()),
            "风格剪辑的诊断日志包含提示词、模型文案或素材路径");
    int savedSteps = 0;
    bool initialPlan = false, acceptedEdits = false, checked = false, rejected = false;
    bool deniedAudio = false, protocolRetry = false, protocolFailed = false, workerFailed = false;
    for (const auto &line : contents.split('\n')) {
        const auto row = QJsonDocument::fromJson(line).object();
        const auto data = row["data"].toObject();
        if (data["jobId"] == done["id"].toString()) {
            initialPlan |= row["event"] == "plan.requested" && data["mode"] == "plan" &&
                data["requiresTimelineEdit"].toBool() && data["analysisCount"].toInt() == 1;
            acceptedEdits |= row["event"] == "plan.accepted" && data["workerCommandCount"] == 1 &&
                data["effectiveCommandCount"] == 1 && data["exportCommandCount"] == 0;
            if (row["event"] == "edit.saved") ++savedSteps;
            checked |= row["event"] == "editor.completion_checked" && data["result"] == "passed" &&
                data["savedTimelineEdit"].toBool();
        }
        if (data["jobId"] == failedJobId) {
            require(row["event"] != "edit.saved", "失败的空计划或空修改不应留下写入事件");
            deniedAudio |= row["event"]=="plan.rejected" && data["reason"]=="audio_authority_denied" &&
                data["retry"].toBool() && data["workerCommandCount"]==1 && data["commandCount"]==1;
            rejected |= row["event"] == failureEvent && data["reason"] == failureReason &&
                !data["retry"].toBool() && (emptyFirstPlan ? deniedAudio &&
                    data["workerCommandCount"]==0 && data["commandCount"]==0 : data["commandCount"]==1);
        }
        if (!protocolFailureId.isEmpty() && data["jobId"] == protocolFailureId) {
            protocolRetry |= row["event"] == "plan.reply_checked" && data["mode"] == "verify" && data["attempt"] == 1 &&
                data["rawCommandCount"] == 0 && data["retry"].toBool() && data["reason"] == "completion_summary_missing" &&
                data["field"] == "completionCheck.summary";
            protocolFailed |= row["event"] == "plan.reply_checked" && data["mode"] == "verify" && data["attempt"] == 2 &&
                !data["retry"].toBool() && data["reason"] == "completion_status_invalid";
            workerFailed |= row["event"] == "worker.finished" && data["operation"] == "plan" &&
                data["status"] == "failed" && data["reason"] == "completion_status_invalid";
        }
    }
    require(initialPlan && acceptedEdits && savedSteps == 1 && checked && rejected,
            "风格剪辑成功和拒绝应有可串联的安全日志");
    require(protocolFailureId.isEmpty() || (protocolRetry && protocolFailed && workerFailed),
            "验收协议重试及失败应记录具体字段、次数和原因");
}

#include "requestintent.inc"

int main(int argc, char **argv) {
    QGuiApplication app(argc,argv);
    try {
        if (app.arguments().contains("--mimo-style-starter")) { verifyMiMoStyleEdit(false,true); return 0; }
        if (app.arguments().contains("--request-intent")) { testRequestIntent(); return 0; }
        if (app.arguments().contains("--mimo-style-plan") || app.arguments().contains("--mimo-style-verify")) {
            verifyMiMoStyleEdit(app.arguments().contains("--mimo-style-plan"));
            return 0;
        }
#ifndef Q_OS_WIN
        const auto range = [](qint64 start, qint64 end) {
            return QJsonObject{{"startMs", start}, {"endMs", end}};
        };
        const auto shortVideo = analysisSampling({range(0, 6000)}, 160, 12, quint64(32) << 30);
        require(shortVideo["maxEdge"] == 160 && shortVideo["samples"].toArray().size() == 3,
                "短小素材未保留原生尺寸或采样过量");
        const QJsonArray disjoint{range(0, 1500), range(300000, 620000)};
        const auto high = analysisSampling(disjoint, 3840, 12, quint64(32) << 30);
        const auto lowCpu = analysisSampling(disjoint, 3840, 4, quint64(32) << 30);
        const auto lowRam = analysisSampling(disjoint, 3840, 12, quint64(8) << 30);
        require(lowCpu == lowRam && lowCpu["workers"] == 1 && high["workers"] == 2 &&
                lowCpu["decoderThreads"] == 1 && lowCpu["maxEdge"] == 320 && high["maxEdge"] == 384 &&
                lowCpu["samples"].toArray().size() == 12 && high["samples"].toArray().size() == 20 &&
                lowCpu["samples"].toArray().first().toObject()["sampleMs"] == 750 &&
                lowCpu["samples"].toArray().at(1).toObject()["startMs"] == 300000,
                "长视频未按设备预算抽帧，或跳过了保留区间");
        QTemporaryDir directory;
        const QDir logDir(Diagnostics::logDirectory(directory.path()));
        Diagnostics::Session diagnosticSession(logDir.path());
        require(directory.isValid(), "临时资料库不可用");
        Endpoint first, second;
        MediaEngine media;
        QString routedProject;
        {
            Studio studio(directory.path(), &media);
            auto configure = [&](QString id, QString label, Endpoint &endpoint, QString model) {
                require(studio.saveConnection({{"id",id},{"name",label},{"endpoint",endpoint.url()},
                                               {"kind","api"},{"model",model}}), studio.error());
            };
            configure("first","连接 A",first,"model-alpha");
            configure("second","连接 B",second,"model-beta");
            configure("setup-later", "待选择模型", second, "");
            require(studio.saveChatModels("setup-later", {"manual-first", "manual-second", "manual-first"}), studio.error());
            for (const auto &entry : studio.connections()) {
                const auto c = entry.toMap();
                if (c["id"] == "setup-later")
                    require(c["model"] == "manual-first" && c["savedModels"].toStringList() ==
                            QStringList{"manual-first", "manual-second"}, "空模型连接没有使用首个多选模型");
            }
            require(studio.saveChatModels("first", {"model-alpha", "first-only"}), studio.error());
            require(studio.saveChatModels("second", {"model-beta-2", "model-manual"}), studio.error());
            studio.newProject("路由测试");
            routedProject = studio.project().value("id").toString();
            studio.setActiveConnectionId("first");
            studio.send("第一条指令");
            awaitCondition(studio, [&] { return first.pending; });
            studio.refreshChatModels("second");
            awaitCondition(studio, [&] { return !studio.loadingModelConnections().contains("second"); });
            require(second.lastTarget == "/v1/models?revision=2","读取模型目录的路径或参数错误");
            require(studio.chooseChatModel("second","model-beta-2"),studio.error());
            studio.send("排队指令");
            require(studio.chooseChatModel("second","model-manual"),studio.error());
            first.answer(25,10);
            awaitCondition(studio, [&] { return second.pending; });
            require(first.models == QStringList{"model-alpha"} && second.models == QStringList{"model-beta-2"},
                    "发往 A、B 的请求没有使用各自所选模型");
            require(second.lastTarget == "/v1/chat/completions?revision=2","规划端点错误");
            second.answer(19,4);
            awaitCondition(studio, [&] { return studio.usage().size() == 2; });
            studio.send("验证手填模型");
            awaitCondition(studio, [&] { return second.pending; });
            require(second.models.last() == "model-manual","同一连接切换模型未立即生效");
            second.answer(11,0);
            awaitCondition(studio, [&] { return studio.usage().size() == 3 && !studio.busy(); });
            QHash<QString,int> cached;
            for (const auto &item : studio.usage()) {
                const auto row = item.toMap();
                require(row["operation"] == "plan" && row["remoteRequests"] == 1, "请求计数错误");
                cached[row["connectionId"].toString() + "/" + row["model"].toString()] = row["cached"].toInt();
            }
            require(cached == QHash<QString,int>{{"first/model-alpha",10},{"second/model-beta-2",4},
                                                   {"second/model-manual",0}}, "历史请求归属或缓存记录错误");

            studio.setActiveConnectionId("first");
            studio.send("调整当前草稿");
            awaitCondition(studio, [&] { return first.pending; });
            studio.send("再调整一下节奏");
            QString guide;
            for (const auto &item : studio.messages()) {
                const auto row = item.toMap();
                if (row["text"] == "再调整一下节奏") guide = row["id"].toString();
            }
            require(!guide.isEmpty(), "未排入引导");
            studio.steer(guide);
            studio.setActiveConnectionId("second");
            const auto previousRequests = second.models.size();
            first.answer(13,3);
            // Empty projects ask for media locally. The positive routing and
            // billing case with real clips lives in guidance_lifecycle_actual.
            awaitCondition(studio, [&] { return studio.usage().size() == 4 && !studio.busy(); });
            require(!second.pending && second.models.size() == previousRequests && studio.timelineClips().isEmpty(),
                    "空工程引导不应再次计费或修改时间线");
            bool localQuestion = false;
            for (const auto &item : studio.messages()) {
                const auto row = item.toMap();
                if (row["role"]=="assistant" && row["text"].toString().contains("请先导入")) localQuestion=true;
            }
            require(localQuestion, "空工程未提示导入素材");

            const QString source = directory.filePath("trim-test.mp4");
            require(QProcess::execute("ffmpeg", {"-v", "error", "-f", "lavfi", "-i", "color=blue:s=160x90:d=3",
                                                 "-f", "lavfi", "-i", "color=red:s=160x90:d=3",
                                                 "-filter_complex", "[0:v][1:v]concat=n=2:v=1:a=0",
                                                 "-c:v", "libx264", source}) == 0, "无法生成切割测试视频");
            studio.importUrls({QUrl::fromLocalFile(source)});
            awaitCondition(studio, [&] { return studio.project().value("clips").toList().size() == 1; });
            const auto clip = studio.project().value("clips").toList().first().toMap();
            studio.perform("split", {{"clipId",clip["id"]},{"atMs",2400}});
            auto currentClips = studio.project().value("clips").toList();
            require(currentClips.size() == 2, "未分割测试片段");
            for (const auto &entry : currentClips) {
                const auto tail = entry.toMap();
                if (tail["startMs"].toInt() == 2400)
                    studio.perform("remove", {{"clipId", tail["id"]}});
            }
            studio.saveStyle({{"id","clue"},{"name","线索回放"},{"pace","保留寻找线索的镜头"}});
            studio.setActiveStyleId("clue");
            const QString editingRequest = "按照选择的风格剪辑当前视频，保留寻找线索的镜头";
            require(studio.send(editingRequest),studio.error());
            awaitCondition(studio, [&] { return second.pending || (!studio.busy() &&
                studio.messages().last().toMap()["role"]=="assistant"); });
            require(!second.pending && studio.messages().last().toMap()["text"].toString().contains("范围") &&
                    studio.project()["clips"].toList().size()==1,"混合风格指令不应扩大画面授权");
            studio.setActiveStyleId("none");
            require(studio.send("按画面剪辑当前视频，保留寻找线索的镜头"),studio.error());
            awaitCondition(studio,[&]{return second.pending||(!studio.busy()&&studio.messages().last().toMap()["role"]=="assistant");});
            require(second.pending,"未进入画面规划："+studio.messages().last().toMap()["text"].toString());
            require(!second.lastPlan.contains("manualEdits")&&!second.lastPlan.contains("conversation")&&
                    !second.lastPlan.contains("history")&&!second.lastPlan.contains("memories"),
                    "规划器不得收到完整历史；当前保存的保留区间提供依据");
            const auto evidence = second.lastPlan["analysis"].toArray();
            require(evidence.size() == 1, "规划缺少保留片段的画面证据");
            const auto analyzed = evidence.first().toObject()["analysis"].toObject()["segments"].toArray();
            require(!analyzed.isEmpty(), "保留范围没有帧");
            for (const auto &entry : analyzed) {
                const auto segment = entry.toObject();
                require(segment["endMs"].toInt() <= 2400 && segment["sampleMs"].toInt() < 2400 &&
                        segment["tone"] == "蓝色", "AI 收到了已删除部分的画面");
            }
            second.answer(12, 0, R"({"reply":"已生成字幕","commands":[
                {"type":"subtitle","text":"保留段","startMs":1500,"durationMs":1800},
                {"type":"subtitle","text":"删除段","startMs":3000,"durationMs":1500}]})");
            awaitCondition(studio, [&] { return !studio.busy(); });
            currentClips = studio.project().value("clips").toList();
            require(currentClips.size() == 2, "已删除部分仍生成了字幕");
            for (const auto &entry : currentClips) {
                const auto subtitle = entry.toMap();
                if (subtitle["track"] == "subtitle")
                    require(subtitle["startMs"].toInt() == 1500 && subtitle["durationMs"].toInt() == 900,
                            "字幕跨越已删除部分");
            }

            studio.setOutputDirectory(directory.path());
            studio.perform("addExportSegment", {{"inMs",100}, {"outMs",800}});
            studio.perform("addExportSegment", {{"inMs",1040}, {"outMs",2190}});
            studio.perform("addExportSegment", {{"inMs",20}, {"outMs",160}});
            const auto segments = studio.project()["exportSegments"].toList();
            require(segments.size() == 3, "未保存时间线导出片段");
            studio.perform("removeExportSegment", {{"segmentId", segments.last().toMap()["id"]}});
            studio.exportSavedSegments();
            auto completedExports = [&] {
                QVariantList completed;
                for (const auto &entry : studio.exportTasks())
                    if (entry.toMap()["status"] == "completed") completed.append(entry);
                return completed;
            };
            awaitCondition(studio, [&] { return completedExports().size() == 2; });
            QList<qint64> durations;
            for (const auto &entry : completedExports()) {
                const auto path = entry.toMap()["path"].toString();
                require(QFileInfo(path).absolutePath() == directory.path(), "片段没有输出到设定的目录");
                durations.append(MediaEngine::probe(path)["durationMs"].toInteger());
            }
            std::sort(durations.begin(), durations.end());
            require(qAbs(durations[0] - 700) <= 90 && qAbs(durations[1] - 1150) <= 90, "导出文件没有采用各自的区间");
            studio.exportSelection({{"inMs", 1600}, {"outMs", 2300}});
            awaitCondition(studio, [&] { return completedExports().size() == 3; });
            studio.perform("clearExportSegments", {});
            require(studio.project()["exportSegments"].toList().isEmpty(), "未清理待导出列表");

            studio.send("把当前视频剪成两段并分别导出");
            awaitCondition(studio, [&] { return second.pending; });
            second.answer(14, 0, R"({"reply":"按两段导出","commands":[
                {"type":"export","startMs":0,"endMs":1100,"name":"开头成片"},
                {"type":"export","startMs":1250,"endMs":2400,"name":"结尾成片"}]})");
            awaitCondition(studio, [&] {
                for (const auto &entry : studio.jobs()) {
                    const auto job = entry.toMap();
                    if (job["prompt"] == "把当前视频剪成两段并分别导出")
                        require(job["status"] != "failed", job["error"].toString());
                }
                for (const auto &entry : studio.exportTasks()) {
                    const auto task = entry.toMap();
                    require(task["status"] != "failed", task["error"].toString());
                }
                const auto last = studio.messages().last().toMap();
                require(last["status"] != "error", last["text"].toString());
                return completedExports().size() == 5 && !studio.busy();
            });
            require(QFileInfo(directory.filePath("开头成片.mp4")).isFile() &&
                    QFileInfo(directory.filePath("结尾成片.mp4")).isFile(), "剪辑助手未分别导出并应用所提议的文件名");

            studio.send("取原片的第 3.2 至 4.4 秒接在现有视频后面");
            awaitCondition(studio, [&] { return second.pending; });
            const auto slicedClip = QJsonObject{{"type", "addClip"}, {"assetId", clip["assetId"].toString()},
                                                {"track", "video"}, {"startMs", 2400}, {"inMs", 3200}, {"durationMs", 1200}};
            second.answer(12, 0, QString::fromUtf8(QJsonDocument(QJsonObject{{"reply", "已接上第二段"},
                         {"commands", QJsonArray{slicedClip}}}).toJson(QJsonDocument::Compact)));
            awaitCondition(studio, [&] { return !studio.busy(); });
            bool sliced = false;
            for (const auto &entry : studio.project()["clips"].toList()) {
                const auto row = entry.toMap();
                if (row["track"] == "video" && row["startMs"].toInt() == 2400)
                    sliced = row["inMs"].toInt() == 3200 && row["durationMs"].toInt() == 1200;
            }
            require(sliced, "剪辑助手添加片段时丢失源入点或时长");

            studio.send("给开头加一张可编辑的便签贴纸，写线索藏在哪");
            awaitCondition(studio, [&] { return second.pending; });
            const auto catalog = second.lastPlan["library"].toObject()["stickers"].toArray();
            require(!catalog.isEmpty(), "剪辑助手没有收到贴纸目录");
            second.answer(12, 0, R"({"reply":"已加上便签","commands":[
                {"type":"addSticker","stickerId":"tag-note","stickerText":"线索藏在哪","startMs":100,"durationMs":850,"stickerX":0.2}]})");
            awaitCondition(studio, [&] { return !studio.busy(); });
            bool sticker = false;
            for (const auto &entry : studio.project()["clips"].toList()) {
                const auto row = entry.toMap();
                if (row["track"] == "sticker")
                    sticker = row["stickerId"] == "tag-note" && row["stickerText"] == "线索藏在哪" &&
                              row["durationMs"].toInt() == 850 && row["stickerX"].toDouble() == .2;
            }
            require(sticker, "剪辑助手没有保存贴纸、文字或自定义位置");

            const auto usageBeforeTest = studio.usage().size();
            studio.testConnection("second");
            awaitCondition(studio, [&] { return second.pending; });
            second.answer(8,0,"不符合测试约定的回复");
            awaitCondition(studio, [&] { return studio.usage().size() == usageBeforeTest + 1; });
            require(!studio.error().isEmpty(), "测试校验失败未提示");
        }
        Studio restored(directory.path(), &media);
        require(restored.activeConnectionId() == "second" && restored.managerConnectionId()=="local", "重启后剪辑台默认连接丢失或覆盖了项目助手");
        restored.openProject(routedProject);
        require(restored.activeConnectionId() == "second", "重新打开项目后未保留它的连接");
        for (const auto &item : restored.connections()) {
            const auto c = item.toMap();
            if (c["id"] != "second") continue;
            require(restored.editorModelChoices().value("second") == "model-manual" && c["models"].toStringList().contains("model-beta-2")
                    && c["recentModels"].toStringList().contains("model-beta")
                    && c["savedModels"].toStringList() == QStringList{"model-beta-2", "model-manual"},
                    "模型选择或目录未保存");
        }
        Endpoint visual;
        visual.advertisesVision = true;
        require(restored.saveConnection({{"id","vision-auto"},{"name","视觉自动检测"},
            {"endpoint",visual.url()},{"kind","api"},{"model","model-alpha"}}), restored.error());
        const auto visualRow = [&]() -> QVariantMap {
            for (const auto &entry : restored.connections())
                if (entry.toMap()["id"] == "vision-auto") return entry.toMap();
            return {};
        };
        awaitCondition(restored, [&] { return visualRow()["visionModel"] == "image-model"; });
        require(visualRow()["vision"].toBool() && visualRow()["visionModels"].toStringList().contains("image-model"),
                "发现视觉模型后未打标并自动配置");
        restored.newProject("流式响应测试");
        restored.setActiveConnectionId("vision-auto");
        restored.send("请将当前草稿更名");
        awaitCondition(restored, [&] { return visual.pending; });
        const auto chunk = [](const QString &text) {
            return "data: " + QJsonDocument(QJsonObject{{"choices", QJsonArray{
                QJsonObject{{"delta", QJsonObject{{"content", text}}}}}}}).toJson(QJsonDocument::Compact) + "\n\n";
        };
        Endpoint::writeBytes(visual.pending, "text/event-stream", chunk("处理计划如下：\n```json\n") +
            chunk(R"({"reply":"已改名","commands":[{"type":"rename","name":"流式改名成功"}]})") +
            chunk("\n```") + "data: [DONE]\n\n");
        visual.pending = nullptr;
        awaitCondition(restored, [&] { return restored.project()["name"] == "流式改名成功" && !restored.busy(); });
        require(restored.chooseChatModel("vision-auto", "image-model-z"), restored.error());
        const auto migrationSource = directory.filePath("升级资料库里的原片.mp4");
        require(QFile::copy(directory.filePath("trim-test.mp4"), migrationSource), "无法准备独立的升级素材");
        {
            // Distinct original bytes in a valid MP4 without changing its frames or duration.
            QFile source(migrationSource);
            const auto freeBox = QByteArray::fromHex("0000001066726565") + "upgrade2";
            require(source.open(QIODevice::Append) && source.write(freeBox) == freeBox.size(), "无法追加测试文件的 MP4 free box");
        }
        restored.importUrls({QUrl::fromLocalFile(migrationSource)});
        awaitCondition(restored, [&] { return restored.project().value("clips").toList().size() == 1; });
        {
            // Simulate a library that already analyzed this original with 0.8.7.
            Store cache(directory.path());
            const auto asset = restored.assets().first().toMap();
            const auto duration = asset["durationMs"].toLongLong();
            const QJsonArray fullRange{QJsonObject{{"startMs", 0}, {"endMs", duration}}};
            cache.put("analysisData", "old-shared", {{"segments", QJsonArray{QJsonObject{
                {"startMs", 0}, {"endMs", duration}, {"sampleMs", duration / 2}, {"description", "旧版素材识别结果"}}}}});
            cache.put("sourceAnalysis/" + asset["contentId"].toString(), "old-range",
                      {{"ref", "old-shared"}, {"ranges", fullRange}});
        }
        restored.send("按画面内容剪辑当前视频");
        awaitCondition(restored, [&] { return visual.pending; });
        require(visual.models.last() == "image-model-z" && visual.imageCount > 0,
                "升级后第一次按风格剪辑没有把旧素材重新交给视觉模型");
        require(visual.sampledSize == QSize(160, 90), "短视频的小尺寸画面被二次缩放");
        QJsonArray observed;
        for (int i = 0; i < visual.imageCount; ++i) observed.append("读取了第" + QString::number(i + 1) + "张画面");
        visual.answer(16, 0, QString::fromUtf8(QJsonDocument(QJsonObject{{"descriptions", observed}}).toJson()));
        awaitCondition(restored, [&] { return visual.pending; });
        const auto live = restored.activeAssistantMessages().first().toMap()["execution"].toMap()["steps"].toList();
        require(std::any_of(live.begin(), live.end(), [&](const QVariant &step) {
                    const auto activity = step.toMap();
                    return activity["status"] == "completed" &&
                           activity["detail"].toString().contains(observed.first().toString());
                }), "画面分析完成后，等待计划时没有显示实际观察");
        const auto seen = visual.lastPlan["analysis"].toArray().first().toObject()["analysis"].toObject()["segments"].toArray();
        const auto migratedJobId = restored.jobs().first().toMap()["id"].toString();
        require(std::any_of(seen.begin(), seen.end(), [&](const QJsonValue &frame) {
                    return frame.toObject()["description"] == observed.first() &&
                           frame.toObject()["visualProvider"] == "image-model-z";
                }), "规划未收到所选模型补识别的画面");
        const auto explicitName = restored.project()["name"].toString();
        visual.answer(8, 0, R"({"reply":"已按风格调色","commands":[{"type":"setLook","clipId":"C1","preset":"warm"}],"suggestedProjectName":"项目名：《彩纸·折船手工教程（完整版）》.mp4"})");
        awaitCondition(restored, [&] { return !restored.busy(); });
        require(restored.project()["name"].toString() == explicitName, "已有名称被直接覆盖");
        QString titleOffer;
        for (const auto &entry : restored.messages()) {
            const auto message = entry.toMap();
            if (message["titleSuggestion"].toMap()["name"] == "彩纸折船手工教程")
                titleOffer = message["id"].toString();
        }
        require(!titleOffer.isEmpty(), "有名称的项目没有在对话里给出改名建议");
        restored.resolveProjectTitle(titleOffer, true);
        require(restored.project()["name"] == "彩纸折船手工教程", "采纳后没有保存十字以内的标题");
        restored.send("查看项目用量");
        awaitCondition(restored, [&] { return visual.pending; });
        require(visual.imageCount == 0 && visual.lastPlan["analysis"].toArray().isEmpty(), "查询用量读取了视频内容");
        const auto markers = restored.project()["markers"];
        visual.answer(6, 0, R"({"reply":"计划调整画面","commands":[{"type":"addMarker","atMs":100}]})");
        awaitCondition(restored, [&] { return !restored.busy() || !restored.error().isEmpty(); });
        require(restored.project()["markers"] == markers && !restored.jobs().isEmpty() &&
                QStringList{"failed","awaiting_input"}.contains(restored.jobs().first().toMap()["status"].toString()) &&
                restored.jobs().first().toMap()["prompt"]=="查看项目用量", "项目信息请求执行了未分析的视频编辑");

        restored.clearError();
        const auto originalProject = restored.project()["id"].toString();
        // Older title scans can have fewer frames than a new editing job would sample.
        const QJsonArray sparse{seen.first()};
        {
            Store cache(directory.path());
            const auto digest = restored.assets().first().toMap()["contentId"].toString();
            const auto links = cache.list(SourceAnalysis::indexSpace(digest));
            require(!links.isEmpty(), "没有可复用的原片分析记录");
            const auto link = links.last().toObject();
            auto data = cache.get(SourceAnalysis::dataSpace, link["ref"].toString());
            data["segments"] = sparse;
            SourceAnalysis::save(cache, digest, link["ranges"].toArray(), data, "test-sparse", "test-signature", true, true);
        }
        restored.newProject("同文件跨项目复用");
        restored.setActiveConnectionId("vision-auto");
        require(restored.chooseChatModel("vision-auto", "image-model-z"), restored.error());
        const auto copyPath = directory.filePath("已经改名的副本.mp4");
        require(QFile::copy(migrationSource, copyPath), "无法准备跨项目副本");
        restored.importUrls({QUrl::fromLocalFile(copyPath)});
        awaitCondition(restored, [&] { return restored.assets().size() == 1; });
        require(restored.assets().first().toMap()["contentId"].toString().size() == 64, "导入素材缺少内容标识");
        restored.send("按画面内容剪辑当前视频");
        awaitCondition(restored, [&] { return visual.pending; });
        require(!visual.imageCount && visual.lastPlan["analysis"].toArray().first().toObject()["analysis"].toObject()
                    ["segments"].toArray() == sparse,
                "改名副本应直接使用前一个项目的画面识别");
        const auto reusedJobId = restored.jobs().first().toMap()["id"].toString();
        visual.answer(5, 0, R"({"reply":"已按风格调色","commands":[{"type":"setLook","clipId":"C1","preset":"warm"}]})");
        awaitCondition(restored, [&] { return !restored.busy(); });
        restored.reidentifyAsset(restored.assets().first().toMap()["id"].toString());
        awaitCondition(restored, [&] { return visual.pending; });
        require(visual.imageCount > 0, "手动重新识别没有向模型提交画面");
        QJsonArray updated;
        for (int n = 0; n < visual.imageCount; ++n) updated.append("重新识别的镜头");
        visual.answer(5, 0, QString::fromUtf8(QJsonDocument(QJsonObject{{"descriptions", updated}}).toJson()));
        awaitCondition(restored, [&] { return !restored.busy(); });
        restored.reidentifyAsset(restored.assets().first().toMap()["id"].toString());
        awaitCondition(restored, [&] { return visual.pending; });
        // An unsuccessful refresh must leave the previous successful result available to the original project.
        visual.answer(5, 0, R"({"descriptions":[]})");
        awaitCondition(restored, [&] { return !restored.busy(); });
        require(restored.jobs().first().toMap()["status"] == "failed", "无有效观察的重新识别应报告失败");
        const auto failedRefreshJobId = restored.jobs().first().toMap()["id"].toString();
        {
            QFile evidenceLog(logDir.filePath(logDir.entryList({QStringLiteral("*.log")}, QDir::Files).first()));
            require(evidenceLog.open(QIODevice::ReadOnly), "无法读取素材识别测试日志");
            bool migrationMiss = false, migrationSaved = false, sharedHit = false, refreshFailed = false;
            while (!evidenceLog.atEnd()) {
                const auto event = QJsonDocument::fromJson(evidenceLog.readLine()).object();
                const auto fields = event["data"].toObject();
                if (event["event"] == "analysis.cache_checked") {
                    migrationMiss |= fields["jobId"] == migratedJobId && fields["knowledgeVersion"] == 2 &&
                        fields["cacheResult"] == "miss" && fields["requestedFrames"].toInt() > 0 &&
                        fields["reusedFrames"] == 0 && !fields["sourceRanges"].toArray().isEmpty();
                    sharedHit |= fields["jobId"] == reusedJobId && fields["cacheResult"] == "hit" &&
                        fields["reusedFrames"].toInt() > 0 && fields["requestedFrames"] == 0;
                }
                migrationSaved |= event["event"] == "analysis.content_resolved" && fields["jobId"] == migratedJobId &&
                    fields["result"] == "recognized" && fields["published"].toBool();
                refreshFailed |= event["event"] == "analysis.content_failed" && fields["jobId"] == failedRefreshJobId &&
                    fields["stage"] == "recognize_frames" && fields["reason"] == "vision_observation_invalid";
            }
            require(migrationMiss && migrationSaved && sharedHit && refreshFailed,
                    QStringLiteral("素材日志未区分升级后首次识别、保存、跨项目命中及模型描述错误 (%1/%2/%3/%4)")
                        .arg(migrationMiss).arg(migrationSaved).arg(sharedHit).arg(refreshFailed));
        }
        restored.clearError();
        restored.openProject(originalProject);
        restored.send("按画面内容剪辑当前视频");
        awaitCondition(restored, [&] { return visual.pending; });
        require(!visual.imageCount && visual.lastPlan["analysis"].toArray().first().toObject()["analysis"].toObject()
                    ["segments"].toArray().first().toObject()["description"] == updated.first(),
                "重新识别的结果没有成为后续项目的共用记录");
        visual.answer(5, 0, R"({"reply":"已调整阴影","commands":[{"type":"setAdjustments","clipId":"C1","shadows":15}]})");
        awaitCondition(restored, [&] { return !restored.busy(); });

        const auto waitForConnectionTest = [&](int timeoutMs) {
            QElapsedTimer deadline;
            deadline.start();
            while (restored.testingConnections().contains("vision-auto") && deadline.elapsed() < timeoutMs) {
                QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
                QThread::msleep(3);
            }
            return !restored.testingConnections().contains("vision-auto");
        };
        restored.testConnection("vision-auto");
        awaitCondition(restored, [&] { return visual.pending; });
        {
            // The helper must be collected even when the host misses SIGCHLD.
            struct RestoreChildSignal {
                struct sigaction previous = {};
                RestoreChildSignal() {
                    struct sigaction action = {};
                    action.sa_handler = SIG_DFL;
                    sigemptyset(&action.sa_mask);
                    require(sigaction(SIGCHLD, &action, &previous) == 0, "无法模拟子进程退出信号缺失");
                }
                ~RestoreChildSignal() {
                    sigaction(SIGCHLD, &previous, nullptr);
                    raise(SIGCHLD);
                }
            } restoreChildSignal;
            visual.answer(8, 0, R"({"ok":true})");
            require(waitForConnectionTest(3000) &&
                    visualRow()["lastReply"] == "模型请求已成功。" && visualRow()["lastError"].toString().isEmpty(),
                    "助手已返回成功，但连接测试仍在等待退出通知");
        }
        restored.testConnection("vision-auto");
        awaitCondition(restored, [&] { return visual.pending; });
        visual.pending->write("HTTP/1.1 401 Unauthorized\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
        visual.pending->disconnectFromHost();
        visual.pending = nullptr;
        require(waitForConnectionTest(3000) && visualRow()["lastError"].toString().contains("HTTP 401") &&
                visualRow()["lastReply"].toString().isEmpty(), "认证失败未保留给连接编辑页");
        restored.clearError();
        restored.testConnection("vision-auto");
        awaitCondition(restored, [&] { return visual.pending; });
        require(waitForConnectionTest(28500) && visualRow()["lastError"].toString().contains("连接测试超时"),
                "服务不响应时，连接测试未退出等待并提供具体提示");
        visual.pending = nullptr;

        Endpoint slow;
        QProcess planner;
        planner.start(QCoreApplication::applicationDirPath() + "/AntAssistant", QStringList{});
        require(planner.waitForStarted(), "无法启动计划验收助手");
        QJsonObject request{{"op", "plan"}, {"prompt", "生成剪辑计划"},
            {"connection", QJsonObject{{"kind", "api"}, {"endpoint", slow.url()},
                                       {"model", "fixture"}, {"probeTimeout", 1}}}};
        ProviderRequest::Context testContext;testContext.ownerProjectVerified=true;
        const auto projected=ProviderRequest::project(request,testContext);
        require(bool(projected),projected.error);request["providerEnvelope"]=projected.envelope;
        planner.write(QJsonDocument(request).toJson(QJsonDocument::Compact));
        planner.closeWriteChannel();
        restored.clearError();
        awaitCondition(restored, [&] { return slow.pending; });
        slow.pending->write("HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nContent-Length: 1000\r\n\r\n{");
        QTimer keepAlive;
        QObject::connect(&keepAlive, &QTimer::timeout, slow.pending, [socket = slow.pending] {
            socket->write(" ");
        });
        keepAlive.start(125);
        QElapsedTimer planWait;
        planWait.start();
        while (planner.state() != QProcess::NotRunning && planWait.elapsed() < 3000) {
            QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
            QThread::msleep(3);
        }
        require(planner.state() == QProcess::NotRunning &&
                QJsonDocument::fromJson(planner.readAllStandardOutput()).object()["error"].toString().contains("生成剪辑计划超时"),
                "服务持续发送不完整的数据时，剪辑计划仍须按总时限终止");
        restored.newProject("");
        restored.setActiveConnectionId("vision-auto");
        restored.send("在开头添加字幕：一起折彩纸船。");
        awaitCondition(restored, [&] { return visual.pending; });
        visual.answer(4, 0, R"({"reply":"已添加字幕","commands":[{"type":"subtitle","text":"一起折彩纸船","startMs":0,"durationMs":1500}]})");
        awaitCondition(restored, [&] { return !restored.busy(); });
        require(restored.project()["name"] == "未命名项目" &&
                restored.project()["clips"].toList().first().toMap()["text"] == "一起折彩纸船",
                "单句字幕不足以确定整片主题，保留原名时仍须写入字幕");

        const auto source = directory.filePath("trim-test.mp4");
        restored.newProject("成片复检验收");
        restored.setActiveConnectionId("vision-auto");
        restored.importUrls({QUrl::fromLocalFile(source)});
        awaitCondition(restored, [&] { return restored.project()["clips"].toList().size() == 1; });
        const auto sourceClip = restored.project()["clips"].toList().first().toMap();
        restored.perform("addClip", {{"assetId", sourceClip["assetId"]}, {"track", "video"}, {"startMs", 6000}, {"durationMs", 3300}});
        const auto clips = restored.project()["clips"].toList();
        require(clips.size() == 2, "无法准备第二段视频");
        const auto firstClip = clips.first().toMap()["id"].toString(), secondClip = clips.last().toMap()["id"].toString();
        const auto awaitPlan = [&](const QString &prompt) {
            for (int attempt = 0; attempt < 8; ++attempt) {
                try {
                    awaitCondition(restored, [&] {
                        for (const auto &entry : restored.jobs()) {
                            const auto job = entry.toMap();
                            if (job["prompt"] == prompt && job["status"] == "failed")
                                require(false, job["error"].toString());
                        }
                        return visual.pending;
                    });
                } catch (const std::exception &error) {
                    require(false, QString("%1 · %2 · %3").arg(prompt, QString::fromUtf8(error.what()),
                        restored.messages().last().toMap()["text"].toString()));
                }
                if (visual.lastPlan["prompt"] == prompt) return;
                require(visual.imageCount > 0, "复检的剪辑请求未进入规划 "+prompt+" "+visual.lastPlan.keys().join(","));
                QJsonArray evidence;
                for (int index = 0; index < visual.imageCount; ++index) evidence.append("蓝色画面");
                visual.answer(8, 0, QString::fromUtf8(QJsonDocument(QJsonObject{{"descriptions", evidence}}).toJson()));
            }
            require(false, "复检的规划请求没有完成");
        };
        const QString requested = "帮我剪一个探店版本，时长在2秒左右";
        restored.send(requested);
        awaitPlan(requested);
        visual.answer(10, 0, R"({"reply":"请确认这是滑雪乐园吗？","commands":[]})");
        awaitCondition(restored, [&] { return !restored.busy(); });
        const QString confirmation = "是的，这个是滑雪乐园的探店";
        restored.send(confirmation);
        awaitPlan(confirmation);
        const auto trim = [](const QString &clipId, int duration) {
            return QJsonObject{{"type", "trim"}, {"clipId", clipId}, {"inMs", 0}, {"durationMs", duration}};
        };
        visual.expertRevision = "保留时长与画面，把第二段已有字幕字号调整到 46";
        visual.answer(8, 0, QString::fromUtf8(QJsonDocument(QJsonObject{{"reply", "已剪成约2秒"},
            {"commands", QJsonArray{trim(firstClip, 1400), trim(secondClip, 600), QJsonObject{{"type", "subtitle"},
                {"startMs", 1450}, {"durationMs", 500}, {"text", "第二段黑屏复检"}}}}}).toJson()));
        awaitPlan(confirmation);
        require(visual.lastPlan["reviewRevision"].isObject() && visual.expertReviews > 0, "审片意见未触发返修规划");
        QString caption;
        for (const auto &entry : restored.project()["clips"].toList()) {
            const auto c = entry.toMap();
            if (c["track"] == "subtitle" && c["text"] == "第二段黑屏复检") caption = c["id"].toString();
        }
        require(!caption.isEmpty(), "审片没有读到当前字幕");
        visual.answer(8, 0, QString::fromUtf8(QJsonDocument(QJsonObject{{"reply", "已调整字幕字号"},
            {"commands", QJsonArray{QJsonObject{{"type", "subtitle"}, {"clipId", caption}, {"fontSize", 46}}}}}).toJson()));
        awaitCondition(restored, [&] { return !restored.busy(); });
        if(visual.expertReviews<2){
            Store receiptDb(directory.path());
            for(auto v:receiptDb.list("jobs")){
                const auto j=v.toObject();if(j["prompt"]==confirmation)
                    qWarning().noquote()<<j["status"].toString()<<j["phase"].toString()<<j["error"].toString();
            }
        }
        require(visual.expertReviews >= 2, "返修后未再次审片");
        const auto reviewed = restored.project()["clips"].toList();
        bool packed = false, captionPreserved = false;
        for (const auto &entry : reviewed) {
            const auto clip = entry.toMap();
            if (clip["id"] == secondClip) packed = clip["startMs"].toInt() == 1400;
            if (clip["text"] == "第二段黑屏复检") captionPreserved = clip["startMs"].toInt() == 1450 && clip["fontSize"].toInt() == 46;
        }
        const auto result = restored.messages().last().toMap()["text"].toString();
        require(packed && captionPreserved && result.contains("已收拢 4.6 秒") && result.contains("画面连续"), result);
        restored.send("复检成片");
        awaitCondition(restored, [&] { return restored.messages().last().toMap()["text"].toString().startsWith("复检结果"); });
        require(!visual.pending && restored.project()["clips"].toList() == reviewed, "只复检不应留下待执行计划或修改时间线");

        const QString unmet = "请剪成约4秒的版本，不导出";
        restored.send(unmet);
        awaitPlan(unmet);
        const auto shortPlan = QString::fromUtf8(QJsonDocument(QJsonObject{{"reply", "已剪成4秒"},
            {"commands", QJsonArray{trim(firstClip, 1350)}}}).toJson());
        visual.answer(7, 0, shortPlan);
        awaitPlan(unmet);
        require(visual.lastPlan["planFeedback"].toString().contains("超出目标"), "时长校验未触发重新规划");
        visual.answer(7, 0, shortPlan);
        awaitCondition(restored, [&] { return !restored.busy(); });
        require(restored.jobs().first().toMap()["status"] == "failed" &&
            restored.messages().last().toMap()["text"].toString().contains("超出目标") &&
            restored.project()["clips"].toList() == reviewed, "目标时长不符的方案不应改动草稿");

        restored.clearError();
        restored.newProject("从素材库挑片验收");
        const auto binProject = restored.project()["id"].toString();
        restored.setActiveConnectionId("second");
        const auto missingFile = directory.filePath("离线素材.mp4");
        require(QFile::copy(source, missingFile), "无法创建离线素材验收文件");
        restored.importBinUrls({QUrl::fromLocalFile(source), QUrl::fromLocalFile(missingFile)});
        awaitCondition(restored, [&] { return restored.assets().size() == 2; });
        require(restored.project()["clips"].toList().isEmpty(), "导入素材库时修改了时间线");
        require(QFile::remove(missingFile), "无法模拟原片被移动");
        const QString binRequest = "从素材库找出可用视频，选一个镜头放到时间线";
        restored.send(binRequest);
        awaitCondition(restored, [&] { return second.pending; });
        const auto plannedProject = second.lastPlan["project"].toObject();
        const auto availableAssets = plannedProject["assets"].toArray();
        const auto libraryEvidence = second.lastPlan["analysis"].toArray();
        require(plannedProject["clips"].toArray().isEmpty() && availableAssets.size() == 2 &&
                    libraryEvidence.size() == 1 && availableAssets.first().toObject()["sourceAvailable"] == true &&
                    availableAssets.last().toObject()["sourceAvailable"] == false &&
                    availableAssets.first().toObject()["inTimeline"] == false &&
                    !libraryEvidence.first().toObject()["analysis"].toObject()["segments"].toArray().isEmpty(),
                QString("素材库应包含可用及离线素材，实得 %1 项，画面证据 %2 项").arg(availableAssets.size()).arg(libraryEvidence.size()));
        second.answer(8, 0, R"({"reply":"已挑出可用视频的一个镜头","commands":[
            {"type":"assembleVideo","segments":[{"assetId":"A1","inMs":1000,"durationMs":1400}]}]})");
        awaitCondition(restored, [&] { return !restored.busy(); });
        const auto binClips = restored.project()["clips"].toList();
        require(binClips.size() == 1 && binClips.first().toMap()["inMs"] == 1000 &&
                    binClips.first().toMap()["durationMs"] == 1400, "模型选择的库内区间未出现在时间线");
        restored.goHome();
        restored.openProject(binProject);
        require(restored.project()["clips"].toList() == binClips, "从素材库生成的时间线未持久化");
        restored.undoRound();
        require(restored.project()["clips"].toList().isEmpty() && restored.assets().size() == 2,
                "撤销时未恢复空时间线或错误移除了素材");

        const auto asset = availableAssets.first().toObject();
        const auto assetDuration = asset["durationMs"].toInteger();
        require(assetDuration > 100, "越界测试原片时长无效");
        const QJsonArray shots{QJsonObject{{"assetId", "A1"}, {"inMs", assetDuration - 50}, {"durationMs", 100}}};
        const QJsonArray invalidCommands{QJsonObject{{"type", "assembleVideo"}, {"segments", shots}}};
        const auto invalid = QString::fromUtf8(QJsonDocument(QJsonObject{{"reply", "private-model-output-fixture"},
            {"commands", invalidCommands}}).toJson());
        restored.send("从本工程素材库挑一个镜头放进当前时间线。");
        awaitCondition(restored, [&] { return second.pending; });
        second.answer(8, 0, invalid);
        awaitCondition(restored, [&] { return !restored.busy(); });
        const auto fixedClips = restored.project()["clips"].toList();
        require(fixedClips.size() == 1 && fixedClips.first().toMap()["inMs"].toLongLong() == assetDuration - 100 &&
                fixedClips.first().toMap()["durationMs"].toInt() == 100,
                "AI 自由选片尾端越界时，应移动入点保住镜头长度并完成剪辑");
        restored.undoRound();
        require(restored.project()["clips"].toList().isEmpty(), "修正后的剪辑没有整轮撤销");

        restored.send("请按我给的原片区间剪进去 private-user-prompt-fixture");
        awaitCondition(restored, [&] { return second.pending; });
        second.answer(8, 0, invalid);
        awaitCondition(restored, [&] { return second.pending; });
        require(second.lastPlan["planFeedback"].toString().startsWith("连续剪辑超出原片时长"), "首次越界应把错误返回给规划器");
        second.answer(8, 0, invalid);
        awaitCondition(restored, [&] { return !restored.busy(); });
        const auto failed = restored.jobs().first().toMap();
        require(failed["status"] == "failed" && failed["error"] == "方案校验未通过 · 连续剪辑超出原片时长，请核对源时间" &&
                restored.project()["clips"].toList().isEmpty(), "连续越界的方案应报错且不写入草稿");
        require(!restored.send("API key: synthetic-rejected-chat-fixture"), "项目聊天不应接收连接密钥");
        const auto files = logDir.entryList({"AntCut-*.log"}, QDir::Files);
        require(files.size() == 1, "编辑回归应写入一个诊断日志");
        QFile logs(logDir.filePath(files.first()));
        require(logs.open(QIODevice::ReadOnly), "无法读取编辑诊断日志");
        const auto contents = logs.readAll();
        require(!contents.contains("private-model-output-fixture") && !contents.contains("private-user-prompt-fixture") &&
                !contents.contains(QFile::encodeName(source)), "编辑日志泄露了素材路径、提示词或模型回复");
        require(!contents.contains("synthetic-rejected-chat-fixture") && contents.contains("chat.accepted") &&
                contents.contains("chat.rejected") && contents.contains("chat_credentials_require_home"),
                "聊天诊断应记录成功和失败的原因并保护发送内容");
        int rangeEvents = 0, planEvents = 0;
        bool jobFailed = false, sourceAdjusted = false;
        for (const auto &line : contents.split('\n')) {
            const auto row = QJsonDocument::fromJson(line).object();
            const auto data = row["data"].toObject();
            if (row["event"] == "plan.source_range_adjusted" && data["projectId"] == binProject &&
                data["assetId"] == asset["id"] && data["requestedInMs"].toInteger() == assetDuration - 50 &&
                data["inMs"].toInteger() == assetDuration - 100) sourceAdjusted = true;
            if (data["reason"] != "source_out_of_bounds" || data["projectId"] != binProject) continue;
            if (row["event"] == "edit.assemble_rejected" && data["assetId"] == asset["id"] &&
                data["inMs"].toInteger() == assetDuration - 50 && data["outMs"].toInteger() == assetDuration + 50 &&
                data["assetDurationMs"].toInteger() == assetDuration) ++rangeEvents;
            if (data["jobId"] != failed["id"].toString()) continue;
            if (row["event"] == "plan.rejected" && data["retry"].toBool() == (planEvents == 0)) ++planEvents;
            if (row["event"] == "job.failed") jobFailed = true;
        }
        require(sourceAdjusted && rangeEvents == 2 && planEvents == 2 && jobFailed,
                "越界日志应同时覆盖自由选片的自动修正和指定区间的严格拒绝");

        restored.clearError();
        restored.newProject("探店整批剪辑验收");
        restored.setActiveConnectionId("vision-auto");
        const auto studySource = directory.filePath("独立素材分析.mp4");
        require(QFile::copy(source, studySource), "无法为整片剪辑准备独立原片");
        // The first-run test below needs genuinely new content. A renamed copy now shares observations.
        {
            QFile fixture(studySource);
            require(fixture.open(QIODevice::Append) && fixture.write(QByteArray::fromHex("0000000866726565")) == 8,
                    "无法准备独立的 MP4 容器");
        }
        restored.importBinUrls({QUrl::fromLocalFile(studySource)});
        awaitCondition(restored, [&] { return restored.assets().size() == 1; });
        const QString filmRequest = "这是一些探店素材，帮我剪辑出一个探店vlog。有原口播就保留，需要追加文案才克隆原来的声音。";
        restored.send(filmRequest);
        for (const auto count : {4, 2}) {
            awaitCondition(restored, [&] { return visual.pending; });
            const auto times = visual.lastPlan["frames"].toArray();
            require(visual.imageCount == count && times.size() == count && visual.lastPlan["speech"].isArray(),
                    QStringLiteral("整片剪辑应每秒抽一张并把同一原片的转录上下文和图片一起提交 · 预期 %1 · 图片 %2 · 时间码 %3 · 字段 %4")
                        .arg(count).arg(visual.imageCount).arg(times.size()).arg(visual.lastPlan.keys().join(u',')));
            require(times.first().toObject()["startMs"].toInt(-1) == (count == 4 ? 0 : 4000),
                    "素材抽帧和转录应使用原片时钟");
            if (count == 4) {
                visual.answer(10, 0, "模型暂未输出有效格式");
                // A malformed observation cannot authorize the worker to send frames again.
                awaitCondition(restored, [&] { return visual.pending || !restored.busy(); });
                const auto failed = restored.jobs().first().toMap();
                require(!visual.pending && failed["status"] == "failed" && restored.timelineClips().isEmpty(),
                        "无效观察应停止发送并保留空草稿，等待用户重试");
                restored.clearError();
                restored.retryJob(failed["id"].toString());
                awaitCondition(restored, [&] { return visual.pending; });
                require(visual.imageCount == 4 && visual.lastPlan["frames"].toArray() == times,
                        "视觉输出不合格时应重试同一批图片和时间码");
            }
            QJsonArray descriptions;
            for (int i = 0; i < count; ++i) descriptions.append("测试镜头");
            visual.answer(10, 0, QString::fromUtf8(QJsonDocument(QJsonObject{{"descriptions", descriptions}}).toJson()));
        }
        awaitCondition(restored, [&] { return visual.pending; });
        const auto detailed = visual.lastPlan["analysis"].toArray().first().toObject()["analysis"].toObject();
        require(detailed["segments"].toArray().size() == 6 && detailed["audio"].toObject()["status"] == "no_audio_track",
                "剪辑计划应收到完整的逐秒分析及明确的音轨状态");
        visual.answer(10, 0, R"({"reply":"我先看看素材","commands":[]})");
        awaitCondition(restored, [&] { return visual.pending; });
        require(!visual.lastPlan["planFeedback"].toString().isEmpty(), "整片任务收到空计划时应自动重试");
        visual.answer(10, 0, R"({"reply":"我先看看素材","commands":[]})");
        awaitCondition(restored, [&] { return !restored.busy(); });
        require(restored.jobs().first().toMap()["status"] == "failed" && restored.project()["clips"].toList().isEmpty(),
                "重复的空计划不得被标记为剪辑成功");
        restored.clearError();
        restored.send("你倒是剪啊");
        awaitCondition(restored, [&] { return visual.pending; });
        require(visual.lastPlan["prompt"] == filmRequest && visual.lastPlan["analysis"].toArray().size() == 1 && !visual.imageCount,
                "续剪应继承原任务并复用原素材分析");
        require(visual.lastPlan["editorSkill"].toObject()["id"] == "venue", "探店 Vlog 应使用探店选材和审片规则");
        visual.answer(13, 0, R"({"reply":"已安排开头和结尾","commands":[
            {"type":"addClip","assetId":"A1","track":"video","startMs":0,"inMs":300,"durationMs":2600},
            {"type":"addClip","assetId":"A1","track":"video","startMs":2600,"inMs":300,"durationMs":2600}]})");
        awaitCondition(restored, [&] { return visual.pending || !restored.busy(); });
        require(visual.pending && restored.project()["clips"].toList().isEmpty() &&
                    visual.lastPlan["planFeedback"].toString().startsWith("主轨重复使用了同一原片区间"),
                "整片规划重复用源时间时应重新规划，并保持草稿不变");
        visual.expertRevision = "让尾镜头停留更久，充分展示结果";
        visual.answer(13, 0, R"({"reply":"已选出有内容的镜头","commands":[
            {"type":"assembleVideo","segments":[{"assetId":"A1","inMs":300,"durationMs":2600}]},
            {"type":"narrate","startMs":0,"durationMs":1800,"text":"没有原声参考的补句","sourceVoice":{"assetId":"A1","startMs":0,"endMs":1800}},
            {"type":"subtitle","startMs":0,"durationMs":1800,"text":"没有原声参考的补句"}]})");
        awaitCondition(restored, [&] { return visual.pending || !restored.busy(); });
        require(visual.pending && visual.lastPlan["reviewRevision"].isObject(),
                "可选补写缺少音色参考时应继续剪辑和复检");
        const auto studyDuration = detailed["durationMs"].toInteger();
        require(studyDuration > 2900, "返修验收需要更长的原片区间");
        visual.answer(13, 0, QString::fromUtf8(QJsonDocument(QJsonObject{{"reply", "已延长尾镜头"},
            {"commands", QJsonArray{QJsonObject{{"type", "trim"}, {"clipId", "C1"},
                {"inMs", 300}, {"durationMs", studyDuration + 200}}}}}).toJson(QJsonDocument::Compact)));
        awaitCondition(restored, [&] { return visual.pending || !restored.busy(); });
        require(!visual.pending && restored.project()["clips"].toList().first().toMap()["durationMs"] == studyDuration - 300,
                "返修延长镜头应保留原入点，并收在已分析的源片结束位置");
        awaitCondition(restored, [&] { return !restored.busy(); });
        require(restored.project()["clips"].toList().size() == 1 && restored.jobs().first().toMap()["status"] == "completed",
                "续剪应写入真实镜头，跳过条件不足的补写及其字幕，并完成复检");
        require(restored.messages().last().toMap()["text"].toString().contains("素材中的单人原声参考"),
                "跳过条件不足的补写时应说明原声保留情况");
        restored.perform("subtitle", {{"text", "已配旁白的文案"}, {"startMs", 0}, {"durationMs", 1200}});
        const auto silentDraft = restored.project()["clips"].toList();
        const auto cloneFollowup = QStringLiteral("看看原素材，有很多都是有声音的，可以去克隆声音啊");
        restored.send(cloneFollowup);
        awaitCondition(restored, [&] { return visual.pending || !restored.busy(); });
        require(!visual.pending && restored.project()["clips"].toList() == silentDraft,
                "泛泛提及克隆声音不能直接改动配音");
        restored.clearError();
        restored.send("请把当前时间线上的旁白换成原片音色，用原素材的声音重新配音。");
        awaitCondition(restored, [&] { return visual.pending; });
        while (visual.imageCount > 0 && !visual.lastPlan["prompt"].isString()) {
            QJsonArray descriptions;
            for (int i = 0; i < visual.imageCount; ++i) descriptions.append("测试镜头");
            visual.answer(8, 0, QString::fromUtf8(QJsonDocument(QJsonObject{{"descriptions", descriptions}}).toJson()));
            awaitCondition(restored, [&] { return visual.pending; });
        }
        require(visual.lastPlan["sourceVoiceRequested"] == true &&
                visual.lastPlan["sourceVoiceReference"].toObject().isEmpty(),
                "单独要求换原片音色时，应检查原声并把核对结果交给规划器");
        const auto wrongVoice = QStringLiteral(R"({"reply":"已用原片声音重新生成","commands":[
            {"type":"readClip","clipId":"C2","voicePreset":"system"}]})");
        visual.answer(8, 0, wrongVoice);
        awaitCondition(restored, [&] { return visual.pending || !restored.busy(); });
        if (visual.pending) visual.answer(8, 0, wrongVoice);
        awaitCondition(restored, [&] { return !restored.busy(); });
        require(restored.jobs().first().toMap()["status"] == "failed" && restored.project()["clips"].toList() == silentDraft,
                "没有原声参考时不得用系统音色执行或报告已克隆");

        restored.clearError();
        restored.perform("subtitle", {{"text", "准备删掉的字幕"}, {"startMs", 1400}, {"durationMs", 500}});
        restored.perform("subtitle", {{"text", "只隐藏的字幕"}, {"startMs", 2100}, {"durationMs", 500}});
        const auto beforeBatch = restored.timelineClips();
        const QStringList selected{beforeBatch.at(1).toMap()["id"].toString(),
                                   beforeBatch.at(2).toMap()["id"].toString()};
        restored.setClipSelection(selected, selected.last());
        restored.send("把选中的两条字幕删掉，再隐藏字幕轨，把导出范围设为 0.2 到 2 秒");
        awaitCondition(restored, [&] { return visual.pending; });
        require(visual.lastPlan["selectedClipIds"].toArray() == QJsonArray::fromStringList(selected),
                "规划器必须收到用户发消息时选中的所有片段");
        visual.answer(8, 0, R"({"reply":"已安排操作","commands":[{"type":"invalidEditorOperation"}]})");
        awaitCondition(restored, [&] { return visual.pending || !restored.busy(); });
        require(visual.pending && restored.timelineClips() == beforeBatch &&
                visual.lastPlan["validationFeedback"].toString().contains("未知编辑操作 invalidEditorOperation"),
                "规划出不存在的工具时应把具体错误传回模型，修改前不得写入草稿");
        visual.answer(12, 0, R"({"reply":"已调整字幕和导出选区","commands":[
            {"type":"removeClips","clipIds":["C2","C3"],"ripple":false},
            {"type":"setTrackEnabled","track":"subtitle","enabled":false},
            {"type":"setWorkRange","inMs":200,"outMs":2000}]})");
        awaitCondition(restored, [&] { return !restored.busy(); });
        const auto afterBatch = restored.timelineClips();
        const auto exportRange = restored.project()["workRange"].toMap();
        const auto batchJob = restored.jobs().first().toMap();
        require(afterBatch.size() == 2 && afterBatch.first() == beforeBatch.first() &&
                afterBatch.last().toMap()["id"] == beforeBatch.last().toMap()["id"] &&
                afterBatch.last().toMap()["disabled"].toBool() &&
                exportRange["inMs"] == 200 && exportRange["outMs"] == 2000 &&
                batchJob["status"] == "completed" && batchJob["outputPath"].toString().isEmpty(),
                "应只删选中字幕、隐藏其余字幕并标出选区，原片画面不变且不触发导出");

        require(restored.saveConnection({{"id","mimo-loop"},{"name","小米执行验收"},
            {"endpoint",visual.url()},{"kind","api"},{"model","mimo-v2.6-flash"}}), restored.error());
        restored.setActiveConnectionId("mimo-loop");
        restored.send("请先在 0.5 秒加一条「执行核对」字幕，再加一个提示音，最后设置 0.2 到 1.8 秒的导出选区。");
        awaitCondition(restored, [&] { return visual.pending; });
        visual.answer(9, 0, R"({"reply":"编辑方案","commands":[
            {"type":"addSticker","stickerId":"banner","stickerText":"执行核对","startMs":500,"durationMs":650},
            {"type":"generateSound","soundId":"chime","startMs":80000},
            {"type":"setWorkRange","inMs":200,"outMs":1800}]})");
        awaitCondition(restored, [&] { return visual.pending || !restored.busy(); });
        require(visual.pending && visual.lastPlan["executionFeedback"].toObject()["command"].toObject()["type"] == "generateSound" &&
                visual.lastPlan["verifiedSteps"].toArray().size() == 1 &&
                visual.lastPlan["remainingCommands"].toArray().size() == 2,
                "其中一步执行失败时要返回具体原因、已提交步骤和剩余操作");
        visual.answer(9, 0, R"({"reply":"已恢复","commands":[
            {"type":"subtitle","text":"执行核对","startMs":500,"durationMs":650},
            {"type":"generateSound","soundId":"chime","startMs":1100}]})");
        awaitCondition(restored, [&] { return visual.pending || !restored.busy(); });
        const auto checkedSteps = visual.lastPlan["verifiedSteps"].toArray();
        int subtitlesChecked = 0, effectsChecked = 0;
        for (const auto &entry : checkedSteps) {
            const auto command = entry.toObject()["command"].toObject();
            subtitlesChecked += command["type"] == "subtitle";
            effectsChecked += command["type"] == "generateSound";
        }
        require(visual.pending && visual.lastPlan["executionMode"] == "verify" &&
                subtitlesChecked == 1 && effectsChecked == 1,
                QString("修复后应核对已保存结果且不重复字幕（%1/%2，模式 %3，%4）")
                    .arg(subtitlesChecked).arg(effectsChecked).arg(visual.lastPlan["executionMode"].toString(),
                         restored.jobs().first().toMap()["error"].toString()));
        visual.answer(9, 0, R"({"reply":"导出选区还需设置","commands":[{"type":"setWorkRange","inMs":200,"outMs":1800}],
            "completionCheck":{"status":"needsChanges","summary":"当前出点仍为 2 秒"}})");
        awaitCondition(restored, [&] { return visual.pending || !restored.busy(); });
        require(visual.pending && visual.lastPlan["executionMode"] == "verify" &&
                visual.lastPlan["project"].toObject()["workRange"].toObject()["outMs"] == 1800,
                "最终核对未通过时需要修复并重读已保存的时间线");
        visual.answer(9, 0, R"({"reply":"字幕、音效和导出选区已核对","commands":[],
            "completionCheck":{"status":"passed","summary":"字幕和提示音已落轨，导出选区为 0.2 到 1.8 秒"}})");
        awaitCondition(restored, [&] { return !restored.busy(); });
        require(restored.jobs().first().toMap()["status"] == "completed" &&
                restored.jobs().first().toMap()["outputPath"].toString().isEmpty(), "完成检查通过才可结束，设置选区不会导出文件");
        restored.clearError();
        restored.newProject("清空后重剪验收");
        restored.setActiveConnectionId("mimo-loop");
        restored.importUrls({QUrl::fromLocalFile(source)});
        awaitCondition(restored, [&] { return restored.timelineClips().size() == 1; });
        restored.perform("subtitle", {{"text", "旧版字幕"}, {"startMs", 500}, {"durationMs", 800}});
        restored.perform("addMarker", {{"atMs", 800}, {"name", "旧标记"}});
        const auto originalTimeline = restored.timelineClips();
        const auto originalMarkers = restored.project()["markers"];
        const auto projectId = restored.project()["id"];
        restored.send("清空现有时间线，用全部原片重新剪一个探店 Vlog，不导出。");
        awaitCondition(restored, [&] { return visual.pending; });
        while (!visual.lastPlan["timelineRebuild"].toBool() && visual.imageCount > 0) {
            QJsonArray descriptions;
            for (int i = 0; i < visual.imageCount; ++i) descriptions.append("近景展示折好的彩纸船");
            visual.answer(8, 0, QString::fromUtf8(QJsonDocument(QJsonObject{{"descriptions", descriptions}}).toJson()));
            awaitCondition(restored, [&] { return visual.pending; });
        }
        require(visual.lastPlan["timelineRebuild"].toBool() && visual.lastPlan["sourceStudy"].toBool() &&
                visual.lastPlan["project"].toObject()["clips"].toArray().isEmpty() &&
                visual.lastPlan["project"].toObject()["assets"].toArray().size() == 1 &&
                restored.timelineClips() == originalTimeline && restored.project()["id"] == projectId,
                "重剪应从所有原片在空白时间线编排，真实项目在核对前应保留");
        visual.answer(8, 0, R"({"reply":"已选镜头，添加提示音和字幕","commands":[
            {"type":"assembleVideo","segments":[{"assetId":"A1","inMs":900,"durationMs":2000}]},
            {"type":"generateSound","soundId":"chime","startMs":1700,"durationMs":1600},
            {"type":"subtitle","text":"新的字幕","startMs":400,"durationMs":1200}]})");
        awaitCondition(restored, [&] { return visual.pending || !restored.busy(); });
        require(visual.pending && visual.lastPlan["planFeedback"].toString().contains("未授权新增音频") &&
                restored.timelineClips() == originalTimeline, "重剪未授权提示音，应拒绝并保留原时间线");
        visual.answer(8, 0, R"({"reply":"已只保留原片镜头","commands":[
            {"type":"assembleVideo","segments":[{"assetId":"A1","inMs":900,"durationMs":2000}]}]})");
        awaitCondition(restored, [&] { return visual.pending || !restored.busy(); });
        require(visual.pending && visual.lastPlan["executionMode"] == "verify" && restored.timelineClips() == originalTimeline,
                QString("完成核对前原时间线应仍在 · %1").arg(restored.jobs().first().toMap()["error"].toString()));
        const auto stagedClips = visual.lastPlan["project"].toObject()["clips"].toArray();
        require(stagedClips.size() == 1 && stagedClips.first().toObject()["track"] == "video",
                "审核请求应只包含重新规划的镜头，不能残留被拒绝的命令");
        for (const auto &entry : stagedClips) {
            const auto clip = entry.toObject();
            require(clip["startMs"].toInteger() + clip["durationMs"].toInteger() <= 2000, "被拒绝的尾音不能影响画面终点");
        }
        visual.answer(8, 0, R"({"reply":"已核对新时间线","commands":[],"completionCheck":{"status":"passed","summary":"画面和声音在 2 秒结束"}})");
        awaitCondition(restored, [&] { return !restored.busy(); });
        require(restored.jobs().first().toMap()["status"] == "completed" &&
                restored.jobs().first().toMap()["projectId"] == projectId &&
                restored.project()["markers"].toList().isEmpty() && restored.timelineClips() != originalTimeline,
                QString("原项目应一次性发布新时间线 · %1").arg(restored.jobs().first().toMap()["error"].toString()));
        restored.undo();
        require(restored.timelineClips() == originalTimeline && restored.project()["markers"] == originalMarkers,
                "一次撤销应恢复旧时间线和标记");

        restored.perform("subtitle", {{"text", "旧草稿的越界字幕"}, {"startMs", 9500}, {"durationMs", 1200}});
        require(restored.timelineClips().size() == originalTimeline.size() + 1, "无法在旧草稿布置越界字幕");
        require(restored.send("复检时间线"), restored.error());
        awaitCondition(restored, [&] {
            return restored.jobs().first().toMap()["prompt"] == "复检时间线" && !restored.busy();
        });
        require(restored.timelineClips().size() == originalTimeline.size() + 1,
                "只要求复检不能删除手动添加的越界字幕");
        require(restored.send("复检时间线并修复片尾越界"), restored.error());
        awaitCondition(restored, [&] {
            return restored.jobs().first().toMap()["prompt"] == "复检时间线并修复片尾越界" && !restored.busy();
        });
        const auto tailJob = restored.jobs().first().toMap();
        require(restored.timelineClips() == originalTimeline && tailJob["status"] == "completed",
                QString("审片入口应清理旧草稿的越界内容 · %1/%2 · %3 · %4 · %5")
                    .arg(restored.timelineClips().size()).arg(originalTimeline.size())
                    .arg(tailJob["status"].toString(), tailJob["phase"].toString(), tailJob["error"].toString()));
        QFile finalLogs(logDir.filePath(logDir.entryList({QStringLiteral("*.log")}, QDir::Files).first()));
        require(finalLogs.open(QIODevice::ReadOnly) && finalLogs.readAll().contains("editor_review.tail_checked"),
                "审片自动清理片尾时应留下诊断事件");
        return 0;
#else
        require(false, "请选择要运行的小米风格计划或验收测试");
#endif
    } catch (const std::exception &e) {
        std::fprintf(stderr,"chat routing: %s\n",e.what());
        return 1;
    }
}
