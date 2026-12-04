#include "common.h"
#include "core/connectionkeys.h"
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
    int recordLookups = 0;
    QString inspectedProject;
    QString freshProject, freshAsset;
    int delegatedAnalyses = 0, projectConsultations = 0, isolatedConversations = 0;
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
                    const auto prompt = payload["prompt"].toString();
                    if (client.toString().contains(testKey))
                        violations << "管理上下文包含凭据";
                    if (prompt == "看看这个项目的视频画面") {
                        const auto results = payload["lookupResults"].toArray();
                        if (results.isEmpty()) {
                            answer(socket, {{"lookups", QJsonArray{QJsonObject{{"kind", "videoAnalysis"},
                                {"projectId", freshProject}, {"assetId", freshAsset}}}}});
                        } else if (payload["analysisOutcomes"].toArray().isEmpty()) {
                            if (!results.first().toObject()["records"].toArray().isEmpty())
                                violations << "新素材在未委派之前返回了分析";
                            answer(socket, {{"lookups", QJsonArray{QJsonObject{{"kind", "analyzeVideo"},
                                {"projectId", freshProject}, {"assetId", freshAsset}}}}});
                        } else {
                            const auto evidence = QString::fromUtf8(QJsonDocument(results).toJson());
                            const auto outcome = payload["analysisOutcomes"].toArray().first().toObject();
                            if (!evidence.contains("浅色方块") || outcome["status"] != "completed")
                                violations << "主管理没有收到项目助手新分析的结果";
                            ++delegatedAnalyses;
                            answer(socket, {{"reply", "项目助手已分析画面并找到方块"}, {"commands", QJsonArray{}}});
                        }
                        return;
                    }
                    if (prompt == "请把语音处理设为极速模式") {
                        answer(socket, {{"reply", "已应用语音设置"}, {"commands", QJsonArray{
                            QJsonObject{{"type", "setSpeechMode"}, {"value", "fast"}}
                        }}});
                        return;
                    }
                    if (prompt == "这些") {
                        const auto recent = QJsonDocument(payload["conversation"].toArray()).toJson();
                        if (!QString::fromUtf8(recent).contains("把项目重新命名"))
                            violations << "没有收到上一轮的命名请求";
                        answer(socket, {{"reply", "已选中三个项目。"}, {"commands", QJsonArray{}}});
                        return;
                    }
                    if (prompt == "重命名") {
                        if (payload["focusProjects"].toArray().size() != 3)
                            violations << "没有沿用刚拖入的三个项目";
                        answer(socket, {{"reply", "按视频内容命名这三个项目吗？"}, {"commands", QJsonArray{}}});
                        return;
                    }
                    if (prompt == "查一下以前的剪辑和画面") {
                        if (!client.toString().contains("字幕每行最多七个字") || client.toString().contains("字幕每行最多九个字"))
                            violations << "重启后未收到长期偏好";
                        if (payload["lookupResults"].toArray().isEmpty()) {
                            answer(socket, {{"reply", ""}, {"commands", QJsonArray{}}, {"lookups", QJsonArray{
                                QJsonObject{{"kind", "jobs"}, {"projectId", inspectedProject}},
                                QJsonObject{{"kind", "videoAnalysis"}, {"projectId", inspectedProject}},
                                QJsonObject{{"kind", "edits"}, {"projectId", inspectedProject}}
                            }}});
                        } else {
                            const auto records = QString::fromUtf8(QJsonDocument(payload["lookupResults"].toArray()).toJson());
                            if (!records.contains("已添加字幕") || !records.contains("浅色方块") || !records.contains("roundId"))
                                violations << "没有获得实际剪辑日志和视频分析";
                            if (!records.contains("旧对话核验标记：青色纸船")) {
                                answer(socket, {{"reply", ""}, {"commands", QJsonArray{}}, {"lookups", QJsonArray{
                                    QJsonObject{{"kind", "messages"}, {"query", "青色纸船"}}
                                }}});
                                return;
                            }
                            ++recordLookups;
                            answer(socket, {{"reply", "已从记录读取剪辑与画面"}, {"commands", QJsonArray{}}});
                        }
                        return;
                    }
                    if (prompt == "查看这个项目的剪辑记录") {
                        answer(socket, {{"reply", ""}, {"commands", QJsonArray{
                            QJsonObject{{"type", "renameProject"}, {"projectId", inspectedProject}, {"name", "不应修改"}}
                        }}});
                        return;
                    }
                    if (prompt.contains("成品联调标记")) {
                        answer(socket, {{"reply", "安排剪辑及成品导出"}, {"commands", QJsonArray{
                            QJsonObject{{"type", "delegateEdits"}, {"exportOptions", QJsonObject{{"name", "成品联调标记"}}}}
                        }}});
                        return;
                    }
                    if (payload["prompt"].toString().contains("命名")) {
                        answer(socket, {{"reply", "需要改成什么名称？"}, {"commands", QJsonArray{}}});
                        return;
                    }
                    if (payload["videos"].toArray().isEmpty() || client.toString().contains(testKey))
                        violations << "管理助手的素材或凭据处理异常";
                    answer(socket, {{"reply", "已安排剪辑"}, {"planSummary", "每条视频分别剪辑"},
                        {"commands", QJsonArray{QJsonObject{{"type", "delegateEdits"}, {"styleId", "kids-craft"}}}}});
                } else {
                    const auto payload = json(client.toString().toUtf8());
                    const auto prompt = payload["prompt"].toString();
                    const auto context = QString::fromUtf8(QJsonDocument(payload["conversation"].toArray()).toJson());
                    if (prompt.contains("成品联调标记")) {
                        answer(socket, {{"reply", "已生成成品字幕"}, {"commands", QJsonArray{
                            QJsonObject{{"type", "subtitle"}, {"text", "成品旁字幕"}, {"startMs", 0}, {"durationMs", 500}}
                        }}});
                        return;
                    }
                    if (prompt == "看看本项目历史，甲项目会话标记") {
                        if (model != "fixture-editor-study" || !payload["conversation"].toArray().isEmpty())
                            violations << "初始项目会话或该项目模型错了";
                        answer(socket, {{"reply", "已经记录本项目的会话标记"}, {"commands", QJsonArray{}}});
                        return;
                    }
                    if (prompt == "继续本项目会话") {
                        if (!context.contains("甲项目会话标记") || model != "fixture-editor-study")
                            violations << "剪辑助手丢失本项目的上下文或模型";
                        if (payload["managerResults"].toArray().isEmpty())
                            answer(socket, {{"managerLookups", QJsonArray{QJsonObject{{"kind", "memories"}}}}});
                        else {
                            if (!QString::fromUtf8(QJsonDocument(payload["managerResults"].toArray()).toJson())
                                    .contains("字幕每行最多七个字"))
                                violations << "剪辑助手没有读到主管理的长期记忆";
                            ++projectConsultations;
                            answer(socket, {{"reply", "已从项目助手取回长期偏好"}, {"commands", QJsonArray{}}});
                        }
                        return;
                    }
                    if (prompt == "核对另一个独立项目") {
                        if (model != "fixture-editor" || context.contains("甲项目会话标记"))
                            violations << "项目之间共享了各自的模型或历史";
                        ++isolatedConversations;
                        answer(socket, {{"reply", "这是独立的项目会话"}, {"commands", QJsonArray{}}});
                        return;
                    }
                    edits << model;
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
        studio.send("把项目重新命名");
        waitFor([&] { return studio.homePlans().isEmpty(); }, "首轮请求");
        for (const auto &id : unnamed)
            studio.attachProject(id);
        studio.attachProject(empty);
        studio.send("这些");
        waitFor([&] { return studio.homePlans().isEmpty(); }, "确认拖入的项目");
        studio.send("重命名");
        waitFor([&] { return studio.homePlans().isEmpty(); }, "无附件的续问");
        studio.send("全部");
        waitFor([&] { return studio.homePlans().isEmpty(); }, "确认全部项目");
        require(endpoint.contentTitles == 2 && endpoint.violations.isEmpty(),
                QStringLiteral("多轮命名请求没有延续：") + endpoint.violations.join("、"));
        for (const auto &id : unnamed) {
            studio.openProject(id);
            studio.perform("rename", {{"name", "未命名项目"}});
        }
        studio.goHome();
        for (const auto &id : unnamed) studio.attachProject(id);
        studio.send("第二个按视频内容命名");
        waitFor([&] { return studio.homePlans().isEmpty(); }, "按顺序命名指定项目");
        {
            const Store selected(area.filePath("library"), Store::Access::ReadOnly);
            require(endpoint.contentTitles == 3 && selected.get("projects", unnamed.first())["name"] == "未命名项目" &&
                selected.get("projects", unnamed.last())["name"].toString().startsWith("蓝色背景与浅色方块"),
                "序号确认越过了用户指定的项目范围");
        }
        studio.send("先不要按视频内容重命名");
        waitFor([&] { return studio.homePlans().isEmpty(); }, "取消后续改名");
        require(endpoint.contentTitles == 3, "取消后仍执行了改名");
        studio.openProject(unnamed.last());
        studio.perform("rename", {{"name", "未命名项目"}});
        studio.goHome();
        endpoint.contentTitles = 0;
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
        studio.send("请记住：字幕每行最多九个字");
        waitFor([&] { return studio.homePlans().isEmpty(); }, "保存长期偏好");
        studio.send("我平时习惯字幕每行最多七个字");
        waitFor([&] { return studio.homePlans().isEmpty(); }, "主动更新长期偏好");
        require(studio.memories().size() == 1 && studio.memories().first().toMap()["text"].toString().contains("七个字"),
                "偏好变更没有主动合并到长期记忆");
        studio.send("请把语音处理设为极速模式");
        waitFor([&] { return studio.homePlans().isEmpty(); }, "主管理调整 App 设置");
        require(studio.speechMode() == "fast", "主管理未调用原有设置入口");

        studio.newProject("新导入待分析项目");
        endpoint.freshProject = studio.project()["id"].toString();
        studio.importBinUrls({QUrl::fromLocalFile(source)});
        waitFor([&] { return studio.assets().size() == 1; }, "新视频放进素材库");
        endpoint.freshAsset = studio.assets().first().toMap()["id"].toString();
        const auto beforeAnalysis = studio.project();
        studio.goHome();
        studio.attachProject(endpoint.freshProject);
        studio.send("看看这个项目的视频画面");
        waitFor([&] { return studio.homePlans().isEmpty(); }, "主管理委派视频分析并回读");
        require(endpoint.delegatedAnalyses == 1 && endpoint.violations.isEmpty(),
                QStringLiteral("按需分析没有闭环：") + endpoint.violations.join("、"));
        {
            const Store current(area.filePath("library"), Store::Access::ReadOnly);
            const auto after = current.get("documents", endpoint.freshProject).toVariantMap();
            require(after["clips"] == beforeAnalysis["clips"] && after["revision"] == beforeAnalysis["revision"],
                    "只分析画面时修改了草稿");
        }

        studio.openProject(unnamed.first());
        require(studio.selectChatModel("fixture", "fixture-editor-study", false), studio.error());
        const auto previousMessages = studio.messages().size();
        studio.send("看看本项目历史，甲项目会话标记");
        waitFor([&] { return studio.messages().size() >= previousMessages + 2 && !studio.busy(); }, "记录项目自己的对话");
        studio.send("继续本项目会话");
        waitFor([&] { return endpoint.projectConsultations == 1 && !studio.busy(); }, "剪辑助手向主管理查询记忆");
        studio.openProject(unnamed.last());
        studio.send("核对另一个独立项目");
        waitFor([&] { return endpoint.isolatedConversations == 1 && !studio.busy(); }, "隔离不同项目的上下文");
        require(endpoint.violations.isEmpty(), endpoint.violations.join("、"));
        studio.goHome();
        {
            Store history(area.filePath("library"));
            history.put("chat/home", "archived-home-excerpt", {{"id", "archived-home-excerpt"}, {"role", "user"},
                {"text", "旧对话核验标记：青色纸船"}, {"status", "done"}});
            for (int i = 0; i < 30; ++i) {
                const auto id = QString("test-older-turn-%1").arg(i);
                history.put("chat/home", id, {{"id", id}, {"role", "user"}, {"text", "合成占位消息"}, {"status", "done"}});
            }
            history.put("chat/home", "legacy-test-credential", {{"id", "legacy-test-credential"}, {"role", "user"},
                {"text", Endpoint::testKey}, {"credentialSetup", true}, {"status", "done"}});
        }
        {
            MediaEngine reopenedMedia;
            Studio reopened(area.filePath("library"), &reopenedMedia);
            endpoint.inspectedProject = unnamed.first();
            reopened.send("查一下以前的剪辑和画面");
            waitFor([&] { return reopened.homePlans().isEmpty(); }, "重启后检索剪辑与视频分析");
            require(endpoint.recordLookups == 1 && endpoint.violations.isEmpty(), endpoint.violations.join("、"));
            reopened.attachProject(endpoint.inspectedProject);
            reopened.send("查看这个项目的剪辑记录");
            waitFor([&] { return reopened.homePlans().isEmpty(); }, "读取请求结束");
            const Store latest(area.filePath("library"), Store::Access::ReadOnly);
            require(latest.get("projects", endpoint.inspectedProject)["name"] != "不应修改",
                    "读取历史记录时执行了修改命令");
        }
        Store(area.filePath("library")).erase("chat/home", "legacy-test-credential");
        const auto paste = QString("请检测并接入\n%1\nAPI Key: %2\n模型 ID: fixture-link").arg(endpoint.url(), Endpoint::testKey);
        studio.setDraft(paste);
        require(studio.draft().isEmpty(), "API Key 被保存进未发消息");
        studio.send(paste);
        waitFor([&] { return studio.homePlans().isEmpty(); }, "验证并添加 API");
        const auto added = studio.managerConnectionId();
        require(endpoint.verifiedCredentials == 1 && added != "fixture" && studio.activeConnectionId() == "fixture",
                "API 配置未验证、未新增连接，或意外切换了剪辑助手");
        require(!QJsonDocument::fromVariant(studio.messages()).toJson().contains(Endpoint::testKey),
                "API Key 出现在聊天记录中");
        {
            const auto library = area.filePath("library");
            Store saved(library);
            require(ConnectionKeys::read(library, added) == Endpoint::testKey &&
                    !saved.get("connections", added).contains("apiKey"), "密钥未独立保存");
            saved.put("connections", "older-credential", {{"id", "older-credential"}, {"kind", "api"},
                      {"name", "旧连接"}, {"endpoint", endpoint.url()}, {"model", "fixture-link"}, {"hasKey", true}});
            MediaEngine mediaAfterRestart;
            Studio reopened(library, &mediaAfterRestart);
            reopened.testConnection(added);
            waitFor([&] { return endpoint.verifiedCredentials == 2; }, "重启后直接使用应用内密钥");
            reopened.testConnection("older-credential");
            require(reopened.error().contains("补填一次 API Key"), "旧连接没有一次性重新填写提示");
        }
        studio.deleteConnection(added);
        require(ConnectionKeys::read(area.filePath("library"), added).isEmpty(), "删除连接后仍保留凭据");
        require(studio.selectChatModel("fixture", "fixture-manager", true), studio.error());
        studio.attachProject(unnamed.last());
        const auto delivery = area.filePath("临时成品目录");
        studio.send(QString("剪辑这个项目并导出到「%1」，文件名为「成品联调标记」").arg(delivery));
        const auto firstDelivery = QDir(delivery).filePath("成品联调标记.mp4");
        waitFor([&] { return studio.homePlans().isEmpty() && QFileInfo(firstDelivery).isFile(); }, "剪辑后按主管理的指令导出");
        studio.selectChatConnection("local", true);
        const auto movedDirectory = area.filePath("整理成品目录");
        studio.send(QString("把刚导出的成品移到「%1」，改名为「成品改名验收」").arg(movedDirectory));
        const auto finalDelivery = QDir(movedDirectory).filePath("成品改名验收.mp4");
        waitFor([&] { return studio.homePlans().isEmpty() && QFileInfo(finalDelivery).isFile(); }, "主管理移动并改名已导出的成品");
        require(!QFileInfo::exists(firstDelivery), "原成品没有移动");
        studio.send(QString("以后默认导出到「%1」，文件名用「习惯_{项目名}」").arg(delivery));
        waitFor([&] { return studio.homePlans().isEmpty() && studio.outputDirectory() == delivery; }, "保存长期导出偏好");
        const auto selected = unnamed.last();
        const Store savedLibrary(area.filePath("library"), Store::Access::ReadOnly);
        const auto projectName = savedLibrary.get("projects", selected)["name"].toString();
        studio.attachProject(selected);
        studio.send("导出这个项目");
        const auto preferredFile = QDir(delivery).filePath(cleanFilename("习惯_" + projectName) + ".mp4");
        waitFor([&] { return studio.homePlans().isEmpty() && QFileInfo(preferredFile).isFile(); }, "按保存的导出习惯交付成品");
        qInfo("Home manager routes, two overlapping batches, frame-first editing, task plan visibility and credential setup verified.");
    } catch (const std::exception &error) {
        qCritical("%s", error.what());
        return 1;
    }
    return 0;
}
