#include "common.h"
#include "media/mediaengine.h"
#include "studio.h"
#include <QElapsedTimer>
#include <QGuiApplication>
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
                    if (advertisesVision)
                        catalog.append(QJsonObject{{"id","image-model"},
                            {"modalities", QJsonObject{{"input", QJsonArray{"text","image"}}, {"output", QJsonArray{"text"}}}}});
                    write(socket, {{"data", catalog}});
                    return;
                }
                const auto payload = QJsonDocument::fromJson(buffer.mid(end + 4, length)).object();
                models << payload["model"].toString();
                const auto messages = payload["messages"].toArray();
                if (!messages.isEmpty())
                    lastPlan = QJsonDocument::fromJson(messages.last().toObject()["content"].toString().toUtf8()).object();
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
        QTemporaryDir directory;
        require(directory.isValid(), "临时资料库不可用");
        Endpoint first, second;
        MediaEngine media;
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
            studio.setActiveConnectionId("first");
            studio.send("第一条指令");
            awaitCondition(studio, [&] { return first.pending; });
            studio.send("排队指令");
            studio.refreshChatModels("second");
            awaitCondition(studio, [&] { return !studio.loadingModelConnections().contains("second"); });
            require(second.lastTarget == "/v1/models?revision=2","读取模型目录的路径或参数错误");
            require(studio.chooseChatModel("second","model-beta-2"),studio.error());
            first.answer(25,10);
            awaitCondition(studio, [&] { return second.pending; });
            require(first.models == QStringList{"model-alpha"} && second.models == QStringList{"model-beta-2"},
                    "发往 A、B 的请求没有使用各自所选模型");
            require(second.lastTarget == "/v1/chat/completions?revision=2","规划端点错误");
            studio.chooseChatModel("second","model-manual");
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
            studio.send("请根据当前画面生成配套字幕和旁白文案，只要字幕。");
            awaitCondition(studio, [&] { return second.pending; });
            require(second.lastPlan["manualEdits"].toArray().first().toObject()["label"] == "删除片段",
                    "规划请求缺少最近的人工删除记录");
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

            const auto usageBeforeTest = studio.usage().size();
            studio.testConnection("second");
            awaitCondition(studio, [&] { return second.pending; });
            second.answer(8,0,"不符合测试约定的回复");
            awaitCondition(studio, [&] { return studio.usage().size() == usageBeforeTest + 1; });
            require(!studio.error().isEmpty(), "测试校验失败未提示");
        }
        Studio restored(directory.path(), &media);
        require(restored.activeConnectionId() == "second", "未保留连接");
        for (const auto &item : restored.connections()) {
            const auto c = item.toMap();
            if (c["id"] != "second") continue;
            require(c["model"] == "model-manual" && c["models"].toStringList().contains("model-beta-2")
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
        awaitCondition(restored, [&] { return restored.project()["name"] == "流式改名成功" && !restored.busy(); });
        return 0;
    } catch (const std::exception &e) {
        qCritical() << e.what();
        return 1;
    }
}
