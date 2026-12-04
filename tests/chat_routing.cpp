#include "common.h"
#include "core/analysisinput.h"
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

// Hold a real HTTP response across a model switch. Each endpoint has its own
// loopback port so a changed label alone cannot satisfy this test.
class Endpoint {
  public:
    QTcpServer server;
    QStringList models;
    QString lastTarget;
    QJsonObject lastPlan;
    int imageCount = 0;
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
                const auto payload = QJsonDocument::fromJson(buffer.mid(end + 4, length)).object();
                models << payload["model"].toString();
                const auto messages = payload["messages"].toArray();
                if (!messages.isEmpty()) {
                    const auto content = messages.last().toObject().value("content");
                    imageCount = 0;
                    for (const auto &part : content.toArray()) {
                        if (part.toObject()["type"] != "image_url") continue;
                        const auto uri = part.toObject()["image_url"].toObject()["url"].toString().toLatin1();
                        sampledSize = QImage::fromData(QByteArray::fromBase64(uri.mid(uri.indexOf(',') + 1)), "JPEG").size();
                        ++imageCount;
                    }
                    lastPlan = QJsonDocument::fromJson(content.toString().toUtf8()).object();
                }
                pending = socket;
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
    void answer(int input, int cached, QString content = R"({"reply":"已收到","commands":[]})") {
        require(pending, "没有待处理请求");
        const QJsonObject message{{"content",content}};
        write(pending, {{"choices", QJsonArray{QJsonObject{{"message",message}}}},
                        {"usage", QJsonObject{{"prompt_tokens",input},{"completion_tokens",3},
                                              {"prompt_cache_hit_tokens",cached}}}});
        pending = nullptr;
    }
};
void awaitCondition(Studio &studio, const std::function<bool()> &ready) {
    QElapsedTimer timer;
    timer.start();
    while (!ready()) {
        require(studio.error().isEmpty(), studio.error());
        require(timer.elapsed() < 18000, "等待超时 · " + studio.status());
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
        QThread::msleep(3);
    }
}
int main(int argc, char **argv) {
    QGuiApplication app(argc,argv);
    try {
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
            first.answer(13,3);
            awaitCondition(studio, [&] { return second.pending; });
            require(second.models.last() == "model-manual", "引导未使用新连接");
            second.answer(17,7);
            awaitCondition(studio, [&] { return studio.usage().size() == 5 && !studio.busy(); });
            bool billedGuide = false;
            for (const auto &item : studio.usage()) {
                auto row = item.toMap();
                if (row["operation"] == "guidance")
                    billedGuide = row["connectionId"] == "second" && row["cached"] == 7;
            }
            require(billedGuide, "引导用量计入错误连接");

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
            studio.send("按照选择的风格剪辑视频");
            awaitCondition(studio, [&] { return second.pending; });
            require(second.lastPlan["manualEdits"].toArray().first().toObject()["label"] == "删除片段",
                    "规划请求缺少最近的人工删除记录");
            const auto evidence = second.lastPlan["analysis"].toArray();
            bool previousRequestInConversation = false;
            for (const auto &entry : second.lastPlan["conversation"].toArray()) {
                const auto message = entry.toObject();
                if (message["role"] != "user") continue;
                require(message["text"] != "按照选择的风格剪辑视频", "当前请求重复进入对话历史");
                if (message["text"] == "再调整一下节奏") previousRequestInConversation = true;
            }
            require(previousRequestInConversation, "同一项目没有保留前一轮对话");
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

            const auto usageBeforeTest = studio.usage().size();
            studio.testConnection("second");
            awaitCondition(studio, [&] { return second.pending; });
            second.answer(8,0,"不符合测试约定的回复");
            awaitCondition(studio, [&] { return studio.usage().size() == usageBeforeTest + 1; });
            require(!studio.error().isEmpty(), "测试校验失败未提示");
        }
        Studio restored(directory.path(), &media);
        require(restored.activeConnectionId() == "local", "项目连接覆盖了默认剪辑连接");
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
        restored.importUrls({QUrl::fromLocalFile(directory.filePath("trim-test.mp4"))});
        awaitCondition(restored, [&] { return restored.project().value("clips").toList().size() == 1; });
        restored.send("按照选择的风格剪辑视频");
        awaitCondition(restored, [&] { return visual.pending; });
        require(visual.models.last() == "image-model-z" && visual.imageCount > 0,
                "剪辑任务未先把抽帧交给对话里选择的视觉模型");
        require(visual.sampledSize == QSize(160, 90), "短视频的小尺寸画面被二次缩放");
        QJsonArray observed;
        for (int i = 0; i < visual.imageCount; ++i) observed.append("读取了第" + QString::number(i + 1) + "张画面");
        visual.answer(16, 0, QString::fromUtf8(QJsonDocument(QJsonObject{{"descriptions", observed}}).toJson()));
        awaitCondition(restored, [&] { return visual.pending; });
        const auto seen = visual.lastPlan["analysis"].toArray().first().toObject()["analysis"].toObject()["segments"].toArray();
        require(!seen.isEmpty() && seen.first().toObject()["description"] == observed.first() &&
                seen.first().toObject()["visualProvider"] == "image-model-z", "规划未收到所选模型返回的分析");
        visual.answer(8, 0);
        awaitCondition(restored, [&] { return !restored.busy(); });
        restored.send("查看项目用量");
        awaitCondition(restored, [&] { return visual.pending; });
        require(visual.imageCount == 0 && visual.lastPlan["analysis"].toArray().isEmpty(), "查询用量读取了视频内容");
        const auto markers = restored.project()["markers"];
        visual.answer(6, 0, R"({"reply":"计划调整画面","commands":[{"type":"addMarker","atMs":100}]})");
        awaitCondition(restored, [&] { return !restored.busy() || !restored.error().isEmpty(); });
        require(restored.project()["markers"] == markers && !restored.jobs().isEmpty() &&
                restored.jobs().first().toMap()["status"] == "failed", "项目信息请求执行了未分析的视频编辑");
        return 0;
    } catch (const std::exception &e) {
        qCritical() << e.what();
        return 1;
    }
}
