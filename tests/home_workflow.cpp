#include "common.h"
#include "media/mediaengine.h"
#include "studio.h"
#include <QElapsedTimer>
#include <QFile>
#include <QGuiApplication>
#include <QPointer>
#include <QTcpServer>
#include <QTcpSocket>
#include <QThread>
#include <algorithm>
#include <functional>

namespace {
void waitFor(const std::function<bool()> &ready, const QString &label) {
    QElapsedTimer clock;
    clock.start();
    while (!ready() && clock.elapsed() < 28000) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
        QThread::msleep(4);
    }
    require(ready(), "等待超时 · " + label);
}

QJsonObject json(const QByteArray &bytes) {
    return QJsonDocument::fromJson(bytes).object();
}

class Endpoint {
  public:
    QTcpServer server;
    QList<QPointer<QTcpSocket>> pendingEdits;
    QStringList managers, edits, inputs, violations;
    int receivedImages = 0, verifiedCredentials = 0, contentTitles = 0;
    bool holdEdits = true;
    static constexpr auto testKey = "synthetic-fixture-apikey-local-only";

    Endpoint() {
        require(server.listen(QHostAddress::LocalHost), server.errorString());
        QObject::connect(&server, &QTcpServer::newConnection, &server, [this] {
            auto *socket = server.nextPendingConnection();
            QObject::connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
            QObject::connect(socket, &QTcpSocket::readyRead, socket, [this, socket, buffer = QByteArray(), answered = false]() mutable {
                buffer += socket->readAll();
                if (answered) return;
                const auto end = buffer.indexOf("\r\n\r\n");
                if (end < 0) return;
                const auto headers = buffer.left(end);
                int length = 0;
                for (const auto &line : headers.split('\n'))
                    if (line.toLower().startsWith("content-length:")) length = line.mid(15).trimmed().toInt();
                if (buffer.size() < end + 4 + length) return;
                answered = true;
                if (headers.startsWith("GET ")) {
                    respond(socket, {{"data", QJsonArray{QJsonObject{{"id", "fixture-link"}, {"architecture",
                        QJsonObject{{"input_modalities", QJsonArray{"text"}}}}}}}});
                    return;
                }
                const auto request = json(buffer.mid(end + 4, length));
                const auto messages = request["messages"].toArray();
                const auto system = messages.first().toObject()["content"].toString();
                const QJsonValue client = messages.last().toObject()["content"];
                const auto model = request["model"].toString();
                if (model == "fixture-link") {
                    if (headers.contains(QByteArray("Bearer ") + testKey)) ++verifiedCredentials;
                    answer(socket, {{"ok", true}});
                } else if (client.isArray()) {
                    const auto images = client.toArray().size() - 1;
                    receivedImages += int(images);
                    if (model != "fixture-editor" || images < 1 || images > 4)
                        violations << "抽帧走错模型或数量不符";
                    QJsonArray descriptions, segments;
                    for (qsizetype index = 0; index < images; ++index) {
                        descriptions.append("画面中有浅色方块和蓝色背景");
                        segments.append(QJsonObject{{"description", "画面中有浅色方块和蓝色背景"}, {"ocr", QJsonArray{}}});
                    }
                    answer(socket, {{"descriptions", descriptions}, {"segments", segments}});
                } else if (system.contains("给项目起一个短标题")) {
                    const auto payload = json(client.toString().toUtf8());
                    if (model != "fixture-manager" ||
                        !payload["videos"].isArray() || !client.toString().contains("浅色方块"))
                        violations << "命名模型没有收到项目视频的画面证据";
                    ++contentTitles;
                    answer(socket, {{"reply", ""}, {"commands", QJsonArray{
                        QJsonObject{{"type", "renameProject"}, {"name", "蓝色背景与浅色方块"}}
                    }}});
                } else if (system.contains("首页的项目助手")) {
                    managers << model;
                    const auto payload = json(client.toString().toUtf8());
                    if (payload["prompt"].toString().contains("命名")) {
                        answer(socket, {{"reply", "需要改成什么名称？"}, {"commands", QJsonArray{}}});
                        return;
                    }
                    if (payload["videos"].toArray().isEmpty() || client.toString().contains(testKey))
                        violations << "管理助手的素材或凭据处理异常";
                    answer(socket, {{"reply", "已安排剪辑"}, {"planSummary", "每条视频分别剪辑"},
                        {"commands", QJsonArray{QJsonObject{{"type", "delegateEdits"}, {"styleId", "kids-craft"}}}}});
                } else {
                    edits << model;
                    const auto payload = json(client.toString().toUtf8());
                    inputs << payload["prompt"].toString();
                    if (!payload["conversation"].toArray().isEmpty() || payload["analysis"].toArray().size() != 1)
                        violations << "剪辑规划缺少画面分析或收到上轮对话";
                    if (holdEdits) pendingEdits.append(socket);
                    else editReply(socket);
                }
            });
        });
    }

    QString url() const {
        return QString("http://127.0.0.1:%1/v1").arg(server.serverPort());
    }
    void releaseOne() {
        const auto socket = pendingEdits.takeFirst();
        if (socket) editReply(socket);
    }
    void releaseAll() {
        holdEdits = false;
        while (!pendingEdits.isEmpty()) releaseOne();
    }

  private:
    static void respond(QTcpSocket *socket, const QJsonObject &value) {
        const auto bytes = QJsonDocument(value).toJson(QJsonDocument::Compact);
        socket->write("HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nConnection: close\r\nContent-Length: " +
                      QByteArray::number(bytes.size()) + "\r\n\r\n" + bytes);
        socket->disconnectFromHost();
    }
    static void answer(QTcpSocket *socket, const QJsonObject &value) {
        respond(socket, {{"choices", QJsonArray{QJsonObject{{"message", QJsonObject{
            {"content", QString::fromUtf8(QJsonDocument(value).toJson(QJsonDocument::Compact))}}}}}},
            {"usage", QJsonObject{{"prompt_tokens", 25}, {"completion_tokens", 11}}}});
    }
    static void editReply(QTcpSocket *socket) {
        answer(socket, {{"reply", "已添加字幕"}, {"commands", QJsonArray{QJsonObject{
            {"type", "subtitle"}, {"text", "这是测试片段"}, {"startMs", 0}, {"durationMs", 1500}}}}});
    }
};
}

int main(int argc, char **argv) {
    QGuiApplication app(argc, argv);
    try {
        QTemporaryDir area;
        require(area.isValid(), "无法创建临时资料库");
        const auto source = area.filePath("合成片段.mp4");
#ifdef Q_OS_WIN
        const QString encoder = "libopenh264";
#else
        const QString encoder = "libx264";
#endif
        require(QProcess::execute("ffmpeg", {"-nostdin", "-v", "error", "-f", "lavfi", "-i", "color=blue:s=160x96:r=25:d=2",
            "-vf", "drawbox=x=30:y=20:w=45:h=40:color=white:t=fill", "-an", "-c:v", encoder,
            "-pix_fmt", "yuv420p", source}) == 0, "无法生成测试视频");
        QVariantList urls;
        for (int number = 0; number < 5; ++number) {
            auto path = area.filePath(QString("素材 %1.mp4").arg(number + 1));
            require(QFile::copy(source, path), "无法复制测试视频");
            urls.append(QUrl::fromLocalFile(path));
        }
        Endpoint endpoint;
        MediaEngine media;
        Studio studio(area.filePath("library"), &media);
        require(studio.saveConnection({{"id", "fixture"}, {"name", "回环模型"}, {"kind", "api"},
            {"model", "fixture-editor"}, {"visionModel", "fixture-editor"}, {"visionAuto", false}, {"endpoint", endpoint.url()}}), studio.error());
        require(studio.selectChatModel("fixture", "fixture-editor", false) &&
                studio.selectChatModel("fixture", "fixture-manager", true), studio.error());
        require(studio.editorModelChoices().value("fixture") == "fixture-editor" &&
                studio.managerModelChoices().value("fixture") == "fixture-manager", "模型选择未分开");
        studio.attachUrls(urls.mid(0, 3));
        studio.send("第一组请用儿童解说风格剪辑这三个视频，不要导出。");
        waitFor([&] { return endpoint.pendingEdits.size() >= 2; }, "首批进入两条剪辑计划");
        studio.attachUrls(urls.mid(3));
        studio.send("第二组也照儿童解说剪辑，不要导出。");
        waitFor([&] { return endpoint.managers.size() >= 2 && studio.projects().size() == 5; },
                "第一组运行期间安排第二组");
        const auto plans = studio.homePlans();
        require(plans.size() == 2 && studio.project().isEmpty(),
                QString("首页应显示两组任务计划。计划 %1 组，项目 %2，队列任务 %3 项。")
                    .arg(plans.size()).arg(studio.project()["name"].toString()).arg(studio.jobs().size()));
        endpoint.releaseOne();
        waitFor([&] { return endpoint.inputs.join('\n').contains("第二组"); }, "第二组获得下一个剪辑名额");
        endpoint.releaseAll();
        waitFor([&] { return studio.homePlans().isEmpty(); }, "计划完成后移除");
        require(!studio.busy(), "任务计划消失后仍有忙碌状态");
        require(endpoint.managers == QStringList(2, "fixture-manager"), "项目助手使用了错误的模型");
        require(endpoint.edits == QStringList(5, "fixture-editor"), "五条剪辑规划未使用独立选定的剪辑助手模型");
        require(endpoint.receivedImages > 0 && endpoint.violations.isEmpty(),
                endpoint.violations.join("、") + " 缺少画面分析请求或证据");
        require(studio.exportTasks().isEmpty(), "不导出的任务出现在导出记录");
        for (const auto &entry : studio.projects()) {
            studio.openProject(entry.toMap()["id"].toString());
            const auto clips = studio.project()["clips"].toList();
            require(std::any_of(clips.begin(), clips.end(), [](const QVariant &clip) {
                return clip.toMap().value("text") == "这是测试片段";
            }), "委派没有修改对应草稿");
        }
        studio.goHome();
        QStringList unnamed;
        for (const auto &entry : studio.projects().mid(0, 2)) {
            const auto id = entry.toMap()["id"].toString();
            studio.openProject(id);
            studio.perform("rename", {{"name", "未命名项目"}});
            unnamed << id;
        }
        studio.newProject("未命名项目");
        const auto empty = studio.project()["id"].toString();
        studio.newProject("未命名项目");
        const auto trashed = studio.project()["id"].toString();
        studio.goHome();
        studio.perform("trashProject", {{"projectId", trashed}});
        studio.send("把未命名的项目重新命名");
        waitFor([&] { return studio.homePlans().isEmpty(); }, "等待命名澄清");
        {
            Store previous(area.filePath("library"));
            previous.put("chat/home", "previous-title-request", {{"id", "previous-title-request"}, {"role", "user"},
                {"text", "你按照视频的内容进行命名啊"}, {"status", "error"}});
        }
        studio.send("你按照视频的内容进行命名啊");
        waitFor([&] { return studio.homePlans().isEmpty(); }, "等待按内容命名");
        require(endpoint.contentTitles == 2 && endpoint.violations.isEmpty(),
                QStringLiteral("只应读取两个有效项目的画面并生成名称：") + endpoint.violations.join("、"));
        const Store catalog(area.filePath("library"), Store::Access::ReadOnly);
        for (const auto &id : unnamed)
            require(catalog.get("projects", id)["name"].toString().startsWith("蓝色背景与浅色方块"),
                    "有效项目没有按视频内容改名");
        require(catalog.get("projects", empty)["name"] == "未命名项目" &&
                    catalog.get("projects", trashed)["name"] == "未命名项目",
                "空项目或回收站项目被重命名");
        const auto paste = QString("请检测并接入\n%1\nAPI Key: %2\n模型 ID: fixture-link").arg(endpoint.url(), Endpoint::testKey);
        studio.setDraft(paste);
        require(studio.draft().isEmpty(), "API Key 被保存进未发消息");
        studio.send(paste);
        waitFor([&] { return studio.homePlans().isEmpty(); }, "验证并添加 API");
        const auto added = studio.managerConnectionId();
        if (added != "fixture")
            studio.deleteConnection(added);
        require(endpoint.verifiedCredentials == 1 && added != "fixture" && studio.activeConnectionId() == "fixture",
                "API 配置未验证、未新增连接，或意外切换了剪辑助手");
        require(!QJsonDocument::fromVariant(studio.messages()).toJson().contains(Endpoint::testKey),
                "API Key 出现在聊天记录中");
        qInfo("Home manager routes, two overlapping batches, frame-first editing, task plan visibility and credential setup verified.");
    } catch (const std::exception &error) {
        qCritical("%s", error.what());
        return 1;
    }
    return 0;
}
