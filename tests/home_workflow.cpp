#include "common.h"
#include "core/analysisinput.h"
#include "core/connectionkeys.h"
#include "core/managercontext.h"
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
#include <cstdio>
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

void verifyProjectGrounding(const QString &directory) {
    Store records(directory);
    const QJsonArray projects{
        QJsonObject{{"id", "first"}, {"name", "蓝色纸船"}, {"folderId", "folder"}},
        QJsonObject{{"id", "second"}, {"name", "蓝色纸船的雨夜"}, {"folderId", "folder"}},
        QJsonObject{{"id", "third"}, {"name", "露营花絮"}}
    };
    auto put = [&](const QString &id, const QString &text, const QJsonArray &attachments = {}) {
        records.put("chat/home", id, {{"id", id}, {"text", text}, {"role", "user"}, {"attachments", attachments}});
    };
    auto focus = [&](const QString &id, const QString &text, const QJsonArray &attachments = {}) {
        put(id, text, attachments);
        return ManagerContext::dialogue(records, {{"messageId", id}, {"prompt", text}, {"attachments", attachments}},
                                        projects);
    };
    const QJsonObject second{{"kind", "project"}, {"name", "发送时旧名"}, {"projectId", "second"}};
    const QJsonObject first{{"kind", "project"}, {"name", "蓝色纸船"}, {"projectId", "first"}};
    put("original", "先看看这两个", {second, first});
    const auto ordinal = focus("ordinal", "打开后一个项目");
    require(ordinal.projects.size() == 1 && ordinal.projects.first().toObject()["id"] == "first",
            "‘后一个项目’没有按历史附件顺序找到项目");
    const auto formerName = focus("former-name", "请收藏发送时旧名");
    require(formerName.projects.size() == 1 && formerName.projects.first().toObject()["id"] == "second" &&
                formerName.projects.first().toObject()["name"] == "蓝色纸船的雨夜",
            "项目旧名没有通过历史附件找到当前项目");
    const auto named = focus("named", "蓝色纸船的雨夜剪过了吗？");
    require(named.projects.size() == 1 && named.projects.first().toObject()["id"] == "second",
            "重叠的项目名没有识别出完整标题");
    const QJsonObject folder{{"kind", "folder"}, {"name", "展示文件夹"}, {"folderId", "folder"}};
    put("folder-turn", "查看这个文件夹", {folder});
    const auto followFolder = focus("follow-folder", "把它们都导出");
    require(followFolder.projects.size() == 2 && followFolder.messages.last().toObject()["attachments"].toArray().size() == 1,
            "追问时没有承接上条消息的文件夹项目和附件");
    const QJsonObject media{{"kind", "video"}, {"name", "单独素材.mp4"}, {"path", "/Users/local/private.mov"}};
    put("file-only", "看看这段素材", {media});
    const auto newTopic = focus("new-topic", "这个项目叫什么？");
    require(newTopic.projects.isEmpty() && newTopic.messages.last().toObject()["attachments"].toArray().first().toObject()["name"] == "单独素材.mp4" &&
                !QJsonDocument(newTopic.messages).toJson().contains("private.mov"),
            "只有新素材时应保留附件信息并避免误用更早的项目");
}

class Endpoint {
  public:
    QTcpServer server;
    QList<QPointer<QTcpSocket>> pendingEdits;
    QStringList managers, edits, inputs, violations;
    int receivedImages = 0, verifiedCredentials = 0, contentTitles = 0;
    int recordLookups = 0;
    QStringList styleModels;
    QString inspectedProject;
    QString freshProject, freshAsset;
    QString secondReferenceProject;
    int visionBatches = 0;
    int groundedFollowups = 0;
    int delegatedAnalyses = 0, projectConsultations = 0, isolatedConversations = 0;
    bool holdEdits = true;
    bool returnSceneDescription = false;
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
                } else if (system.contains("识别视频抽帧里的可读烧录字幕")) {
                    if (model != "fixture-manager") violations << "字幕观察没有使用指定的学习模型";
                    answer(socket, {{"captions", QJsonArray{}}}); // The fixture contains a square and no burned-in text.
                } else if (system.contains("学习中文短视频") || system.contains("referenceText")
                           || (client.isArray() && client.toArray().first().toObject()["text"].toString().contains("referenceText"))) {
                    styleModels << model;
                    answer(socket, {{"summary", "按画面顺序观察方块"}, {"writingRules", QJsonArray{"指明主体的位置"}},
                        {"editingRules", QJsonArray{"动作完成后切换镜头"}}, {"writingExample", "蓝色背景上出现浅色方块。"},
                        {"examples", QJsonArray{QJsonObject{{"frame", 0}, {"scene", "浅色方块"}, {"reason", "建立画面主体"}}}}});
                } else if (client.isArray()) {
                    const auto images = client.toArray().size() - 1;
                    ++visionBatches;
                    receivedImages += int(images);
                    if (model != "fixture-editor" || images < 1 || images > 4)
                        violations << "抽帧走错模型或数量不符";
                    QJsonArray descriptions, segments;
                    for (qsizetype index = 0; index < images; ++index) {
                        descriptions.append("画面中有浅色方块和蓝色背景");
                        segments.append(QJsonObject{{"description", "画面中有浅色方块和蓝色背景"}, {"ocr", QJsonArray{}}});
                    }
                    answer(socket, {{"descriptions", descriptions}, {"segments", segments}});
                } else if (system.contains("根据 videos 中已识别的画面和画面文字")) {
                    const auto payload = json(client.toString().toUtf8());
                    const auto shots = payload["videos"].toArray();
                    if (model != "fixture-manager" || shots.size() < 3 ||
                        shots.first().toObject()["timeMs"].toInteger() >= shots.last().toObject()["timeMs"].toInteger() ||
                        !system.contains("开头、中段和结尾") || !client.toString().contains("浅色方块"))
                        violations << QString("命名模型没有收到按成片时间排列的画面证据，画面数 %1，含主体 %2")
                            .arg(shots.size()).arg(client.toString().contains("浅色方块"));
                    ++contentTitles;
                    answer(socket, {{"reply", ""}, {"commands", QJsonArray{
                        QJsonObject{{"type", "renameProject"}, {"name", returnSceneDescription
                            ? "画面中有蓝色背景和白色方块" : "《蓝底✨浅色方块展示（完整版）》.mp4"}}
                    }}});
                } else if (system.contains("给剪辑蚁未归档的项目按题材")) {
                    const auto projects = json(client.toString().toUtf8())["library"].toObject()["projects"].toArray();
                    QJsonArray references;
                    for (const auto &entry : projects) {
                        const auto project = entry.toObject();
                        if (project["name"] == "桂林山水" || project["name"] == "洱海日落") references.append(project["id"]);
                        if (project["name"] == "保留位置" || project["name"] == "已删除的样本")
                            violations << "整理候选包含已收纳或已删除的项目";
                    }
                    if (references.size() != 2) violations << "全库整理被本轮附件缩小了范围";
                    answer(socket, {{"reply", ""}, {"commands", QJsonArray{QJsonObject{{"type", "organizeProjects"},
                        {"groups", QJsonArray{QJsonObject{{"name", "旅行"}, {"projects", references}}}}}}}});
                } else if (system.contains("首页的项目助手")) {
                    managers << model;
                    const auto payload = json(client.toString().toUtf8());
                    const auto prompt = payload["prompt"].toString();
                    if (client.toString().contains(testKey))
                        violations << "管理上下文包含凭据";
                    if (prompt == "学习这个视频的风格") {
                        const auto attachments = payload["attachments"].toArray();
                        if (attachments.size() != 1 || attachments.first().toObject()["role"] != "auto")
                            violations << "普通拖入的视频没有到达项目助手";
                        answer(socket, {{"reply", "学习参考样片"}, {"commands", QJsonArray{QJsonObject{
                            {"type", "learnStyle"}, {"name", "拖入样片验收"}}}}});
                        return;
                    }
                    if (prompt == "核对两张项目卡" || prompt.startsWith("列出项目并记录附件")) {
                        answer(socket, {{"reply", "已收到附件"}, {"commands", QJsonArray{}}});
                        return;
                    }
                    if (prompt == "把后一个收藏起来") {
                        const auto focus = payload["focusProjects"].toArray();
                        const auto conversation = payload["conversation"].toArray();
                        QJsonArray original;
                        for (const auto &entry : conversation)
                            if (entry.toObject()["text"] == "核对两张项目卡")
                                original = entry.toObject()["attachments"].toArray();
                        if (!payload["attachments"].toArray().isEmpty() || focus.size() != 1 ||
                            focus.first().toObject()["id"] != secondReferenceProject ||
                            focus.first().toObject()["name"] != "改名后的附件项目" || original.size() != 2 ||
                            original.last().toObject()["name"] != "新导入待分析项目")
                            violations << "模型没有收到历史附件、稳定项目 ID 和最新项目名称";
                        ++groundedFollowups;
                        answer(socket, {{"reply", "已收藏相应项目"}, {"commands", QJsonArray{
                            QJsonObject{{"type", "favorite"}, {"projectId", secondReferenceProject}, {"enabled", true}}
                        }}});
                        return;
                    }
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
                        if (context.contains("甲项目会话标记") || model != "fixture-editor-study")
                            violations << "剪辑助手泄露上轮消息或未使用本项目模型";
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
                        if (model != "fixture-editor-study" || context.contains("甲项目会话标记"))
                            violations << "剪辑台未沿用所选模型或泄露其他项目历史";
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
            {"type", "subtitle"}, {"text", "浅色方块"}, {"startMs", 0}, {"durationMs", 1500}}}}});
    }
};
}

int main(int argc, char **argv) {
    QGuiApplication app(argc, argv);
    try {
        QTemporaryDir area;
        require(area.isValid(), "无法创建临时资料库");
        const QJsonArray eightSeconds{QJsonObject{{"startMs",0},{"endMs",8000}}};
        const auto lowCore = analysisSampling(eightSeconds,160,4,quint64(16)<<30);
        require(lowCore["samples"].toArray().size()==3 && lowCore["workers"]==1 &&
                lowCore["samples"]==analysisSampling(eightSeconds,160,4,quint64(16)<<30,false,true)["samples"],
                "四核剪辑采样未覆盖后续命名需要的开头、中段和结尾");
        verifyProjectGrounding(area.filePath("project-grounding"));
        const auto source = area.filePath("合成片段.mp4");
#ifdef Q_OS_WIN
        const QString encoder = "libopenh264";
#else
        const QString encoder = "libx264";
#endif
        require(QProcess::execute("ffmpeg", {"-nostdin", "-v", "error", "-f", "lavfi", "-i", "color=blue:s=160x96:r=25:d=8",
            "-vf", "drawbox=x=30:y=20:w=45:h=40:color=white:t=fill", "-an", "-c:v", encoder,
            "-pix_fmt", "yuv420p", source}) == 0, "无法生成测试视频");
        QVariantList urls;
        for (int number = 0; number < 5; ++number) {
            auto path = area.filePath(QString("素材 %1.mp4").arg(number + 1));
            require(QFile::copy(source, path), "无法复制测试视频");
            urls.append(QUrl::fromLocalFile(path));
        }
        {
            MediaEngine isolatedMedia;
            const auto library = area.filePath("no-style-model");
            Studio isolated(library, &isolatedMedia);
            isolated.newProject("参考学习排队");
            isolated.selectChatConnection("local", false);
            isolated.attachUrls({QUrl::fromLocalFile(source)});
            isolated.setAttachmentRole(isolated.attachments().first().toMap()["id"].toString(), "reference");
            const auto count = isolated.styles().size();
            isolated.send("学习这个参考视频的风格");
            isolated.send("从当前项目提取剪辑风格");
            waitFor([&] {
                int errors = 0;
                for (const auto &item : isolated.messages()) {
                    const auto message = item.toMap();
                    if (message["role"] == "user" && message["status"] == "error") ++errors;
                }
                return errors == 2;
            }, "缺少云端模型时释放消息队列");
            require(isolated.styles().size() == count, "缺少云端模型时保存了空风格");
            bool sawCloudHint = false;
            for (const auto &item : isolated.messages())
                sawCloudHint |= item.toMap()["text"].toString().contains("云端");
            require(sawCloudHint, "聊天没有提示配置云端学习模型");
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
        try {
            waitFor([&] { return endpoint.pendingEdits.size() >= 2; }, "首批进入两条剪辑计划");
        } catch (...) {
            qWarning() << "Batch scheduling: threads" << QThread::idealThreadCount()
                       << "limit" << studio.filmParallel() << "projects" << studio.projects().size()
                       << "managers" << endpoint.managers.size() << "vision" << endpoint.visionBatches
                       << "pending" << endpoint.pendingEdits.size() << "plans" << studio.homePlans().size();
            throw;
        }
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
        require(endpoint.visionBatches == 1 && endpoint.receivedImages > 0 && endpoint.violations.isEmpty(),
                endpoint.violations.join("、") + " 缺少画面分析请求或证据");
        require(studio.exportTasks().isEmpty(), "不导出的任务出现在导出记录");
        for (const auto &entry : studio.projects()) {
            studio.openProject(entry.toMap()["id"].toString());
            const auto clips = studio.project()["clips"].toList();
            require(std::any_of(clips.begin(), clips.end(), [](const QVariant &clip) {
                return clip.toMap().value("text") == "浅色方块";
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
        require(endpoint.contentTitles==0,"单独说全部不能授权模型读取画面");
        for (const auto &id : unnamed) studio.attachProject(id);
        studio.send("把这些项目按视频内容重命名");
        waitFor([&] { return studio.homePlans().isEmpty(); }, "明确确认后按画面命名");
        require(endpoint.contentTitles == 2 && endpoint.violations.isEmpty(),
                QStringLiteral("已选项目内容命名失败：") + endpoint.violations.join("、"));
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
                selected.get("projects", unnamed.last())["name"].toString().startsWith("蓝底浅色方块展示"),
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
        require(endpoint.contentTitles==0,"失败的历史请求不能成为新一轮读写授权");
        for (const auto &id : unnamed) studio.attachProject(id);
        studio.attachProject(empty);
        studio.send("把这些项目按视频内容重新命名");
        waitFor([&] { return studio.homePlans().isEmpty(); }, "按明确范围命名");
        require(endpoint.contentTitles == 2 && endpoint.violations.isEmpty(),
                QStringLiteral("只应读取两个有效项目的画面并生成名称：") + endpoint.violations.join("、"));
        const Store catalog(area.filePath("library"), Store::Access::ReadOnly);
        for (const auto &id : unnamed)
            require(catalog.get("projects", id)["name"].toString().startsWith("蓝底浅色方块展示"),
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
        const auto freshSource = area.filePath("首次分析.mp4");
        require(QFile::copy(source, freshSource), "无法准备首次识别的原片");
        {
            QFile fixture(freshSource);
            require(fixture.open(QIODevice::Append) && fixture.write(QByteArray::fromHex("0000000866726565")) == 8,
                    "无法区分首次分析与已识别副本");
        }
        studio.importBinUrls({QUrl::fromLocalFile(freshSource)});
        waitFor([&] { return studio.assets().size() == 1; }, "新视频放进素材库");
        endpoint.freshAsset = studio.assets().first().toMap()["id"].toString();
        const auto beforeAnalysis = studio.project();
        studio.goHome();
        studio.attachProject(endpoint.freshProject);
        studio.send("看看这个项目的视频画面");
        waitFor([&] { return studio.homePlans().isEmpty(); }, "主管理委派视频分析并回读");
        require(endpoint.delegatedAnalyses == 0 && studio.messages().last().toMap()["text"].toString().contains("浅色方块") &&
                endpoint.violations.isEmpty(),
                QStringLiteral("按需分析没有闭环：") + endpoint.violations.join("、"));
        {
            const Store current(area.filePath("library"), Store::Access::ReadOnly);
            const auto after = current.get("documents", endpoint.freshProject).toVariantMap();
            require(after["clips"] == beforeAnalysis["clips"] && after["revision"] == beforeAnalysis["revision"],
                    "只分析画面时修改了草稿");
        }
        studio.attachProject(unnamed.first());
        studio.attachProject(endpoint.freshProject);
        studio.send("核对两张项目卡");
        waitFor([&] { return studio.homePlans().isEmpty(); }, "保存两张项目卡");
        studio.openProject(endpoint.freshProject);
        studio.perform("rename", {{"name", "改名后的附件项目"}});
        studio.goHome();
        {
            MediaEngine reopenedMedia;
            Studio reopened(area.filePath("library"), &reopenedMedia);
            endpoint.secondReferenceProject = endpoint.freshProject;
            reopened.send("把后一个收藏起来");
            waitFor([&] { return reopened.homePlans().isEmpty(); }, "重启后按历史附件顺序收藏");
            const Store current(area.filePath("library"), Store::Access::ReadOnly);
            require(current.get("projects", endpoint.freshProject)["favorite"].toBool() &&
                        !current.get("projects", unnamed.first())["favorite"].toBool() && endpoint.violations.isEmpty(),
                    QStringLiteral("没有执行到唯一指定的项目：") + endpoint.violations.join("、"));
#ifndef Q_OS_WIN
            const auto manualPathMessage = QString("列出项目并记录附件「%1」").arg(source);
            reopened.send(manualPathMessage);
            waitFor([&] { return reopened.homePlans().isEmpty(); }, "手输路径转为消息附件");
            const auto chat = Store(area.filePath("library"), Store::Access::ReadOnly).list("chat/home");
            QJsonArray typedAttachments;
            for (const auto &entry : chat)
                if (entry.toObject()["text"] == manualPathMessage)
                    typedAttachments = entry.toObject()["attachments"].toArray();
            require(typedAttachments.size() == 1 && typedAttachments.first().toObject()["name"] == QFileInfo(source).fileName(),
                    "手输文件路径没有保存为消息附件");
#endif
        }

        studio.openProject(unnamed.first());
        require(studio.selectChatModel("fixture", "fixture-editor-study", false), studio.error());
        const auto previousMessages = studio.messages().size();
        studio.send("看看本项目历史，甲项目会话标记");
        waitFor([&] { return studio.messages().size() >= previousMessages + 2 && !studio.busy(); }, "记录项目自己的对话");
        studio.send("继续本项目会话");
        waitFor([&] { return !studio.busy() && studio.messages().size()>=previousMessages+4; }, "未授权的长期记忆请求结束");
        require(endpoint.projectConsultations==0,"不应把长期记忆提供给模型");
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
            require(endpoint.recordLookups == 0 && endpoint.violations.isEmpty(), endpoint.violations.join("、"));
            reopened.attachProject(endpoint.inspectedProject);
            reopened.send("查看这个项目的剪辑记录");
            waitFor([&] { return reopened.homePlans().isEmpty(); }, "读取请求结束");
            const Store latest(area.filePath("library"), Store::Access::ReadOnly);
            require(latest.get("projects", endpoint.inspectedProject)["name"] != "不应修改",
                    "读取历史记录时执行了修改命令");
        }
        const auto nameBeforeWeakEvidence = Store(area.filePath("library"), Store::Access::ReadOnly)
            .get("projects", unnamed.first())["name"].toString();
        const auto titleRequests = endpoint.contentTitles;
        endpoint.returnSceneDescription = true;
        studio.attachProject(unnamed.first());
        studio.send("给这个项目按视频内容命名");
        waitFor([&] { return studio.homePlans().isEmpty(); }, "弱证据命名结果");
        {
            const Store selected(area.filePath("library"), Store::Access::ReadOnly);
            require(endpoint.contentTitles == titleRequests + 1 &&
                    selected.get("projects", unnamed.first())["name"] == nameBeforeWeakEvidence,
                    "模型返回单帧描述时应保留原名");
        }
        endpoint.returnSceneDescription = false;
        Store(area.filePath("library")).erase("chat/home", "legacy-test-credential");
        const auto paste = QString("请检测并接入\n%1\nAPI Key: %2\n模型 ID: fixture-link").arg(endpoint.url(), Endpoint::testKey);
        studio.setDraft(paste);
        require(studio.draft().isEmpty(), "API Key 被保存进未发消息");
        studio.send(paste);
        waitFor([&] { return studio.homePlans().isEmpty(); }, "验证并添加 API");
        QString added;
        for(const auto &entry:studio.connections()){
            const auto c=entry.toMap();
            if(c["model"]=="fixture-link")added=c["id"].toString();
        }
        require(endpoint.verifiedCredentials == 1 && !added.isEmpty() && studio.managerConnectionId()=="fixture" && studio.activeConnectionId() == "fixture",
                "API 配置未验证、未新增连接，或意外切换了助手模型");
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
        waitFor([&] { return studio.homePlans().isEmpty(); }, "复合操作等待单独确认");
        require(!QFileInfo(firstDelivery).exists(),"剪辑委派不能同时授权导出");
        studio.send(QString("以后默认导出到「%1」，文件名用「成品联调标记」").arg(delivery));
        waitFor([&] { return studio.homePlans().isEmpty() && studio.outputDirectory()==delivery; }, "设置测试输出");
        studio.attachProject(unnamed.last());
        studio.send("导出这个项目");
        waitFor([&] { return studio.homePlans().isEmpty() && QFileInfo(firstDelivery).isFile(); }, "按单独指令导出");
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
        require(studio.saveConnection({{"id", "fixture-text"}, {"name", "文字模型验收"}, {"kind", "api"},
            {"model", "fixture-manager"}, {"visionAuto", false}, {"endpoint", endpoint.url()}}), studio.error());
        studio.selectChatConnection("fixture-text", true);
        require(studio.managerConnectionId() == "fixture-text", studio.error());
        const auto samplePath = area.filePath("学习参考.mp4");
        require(QFile::copy(source, samplePath), "无法生成参考样片");
        QFile sampleCaptions(area.filePath("学习参考.srt"));
        require(sampleCaptions.open(QIODevice::WriteOnly) &&
                sampleCaptions.write(QStringLiteral("1\n00:00:00,000 --> 00:00:01,500\n先看看这个蓝色的方块。\n").toUtf8()) > 0,
                "无法生成参考样片的字幕");
        sampleCaptions.close();
        const int beforeStyleCalls = endpoint.styleModels.size();
        studio.attachUrls({QUrl::fromLocalFile(samplePath)});
        studio.send("学习这个视频的风格");
        waitFor([&] { return studio.homePlans().isEmpty(); }, "学习普通拖入的视频");
        require(endpoint.styleModels.size() > beforeStyleCalls && endpoint.styleModels.last() == "fixture-manager",
                QStringLiteral("首页学习没有使用本轮指定的云端模型（请求模型：%1，消息：%2）")
                    .arg(endpoint.styleModels.join(", "), studio.messages().last().toMap()["text"].toString()));
        const auto learned = studio.styles();
        require(std::any_of(learned.cbegin(), learned.cend(), [](const QVariant &entry) {
            const auto style = entry.toMap();
            return style["name"] == "拖入样片验收" && style["referenceStudy"].toMap()["model"] == "fixture-manager";
        }), studio.messages().last().toMap()["text"].toString());
        studio.perform("addFolder", {{"name", "已有分类"}});
        const auto existing = studio.folders().last().toMap()["id"].toString();
        studio.newProject("保留位置");
        const auto filed = studio.project()["id"].toString();
        studio.perform("moveProject", {{"projectId", filed}, {"folderId", existing}});
        studio.newProject("桂林山水");
        const auto guilin = studio.project()["id"].toString();
        studio.newProject("洱海日落");
        const auto erhai = studio.project()["id"].toString();
        studio.newProject("已删除的样本");
        const auto removed = studio.project()["id"].toString();
        studio.goHome();
        studio.perform("trashProject", {{"projectId", removed}});
        studio.attachProject(guilin);
        studio.send("把全部项目整理一下");
        waitFor([&] { return studio.homePlans().isEmpty(); }, "按题材整理整个项目库");
        const Store organizedLibrary(area.filePath("library"), Store::Access::ReadOnly);
        const auto trips = organizedLibrary.get("projects", guilin)["folderId"].toString();
        const auto tripFolder = organizedLibrary.get("folders", trips)["name"].toString();
        require(tripFolder == "旅行", QStringLiteral("期望旅行文件夹，实际为「%1」。%2")
                .arg(tripFolder, studio.messages().last().toMap()["text"].toString()));
        require(organizedLibrary.get("projects", erhai)["folderId"] == trips, "同一题材的项目被分到了不同文件夹");
        require(organizedLibrary.get("projects", filed)["folderId"] == existing, "已归类项目被移动");
        require(organizedLibrary.get("projects", removed)["folderId"].toString().isEmpty(), "最近删除项目被移动");
        require(endpoint.violations.isEmpty(), endpoint.violations.join("、"));
        for (const auto &entry : organizedLibrary.list("projects")) {
            const auto item = entry.toObject();
            require(!item["trashedAt"].toString().isEmpty() || !item["folderId"].toString().isEmpty(), "全库整理漏掉了项目");
        }
        studio.selectChatConnection("local", true);
        studio.perform("addFolder", {{"name", "测试"}});
        const auto testFolder = studio.folders().last().toMap()["id"].toString();
        studio.newProject("验收 · 快捷键");
        const auto testProject = studio.project()["id"].toString();
        studio.goHome();
        studio.send("整理所有视频，分类存好；测试的作为测试，分文件夹管理");
        waitFor([&] { return studio.homePlans().isEmpty(); }, "理解所有视频和单独归类测试项目");
        const Store testLibrary(area.filePath("library"), Store::Access::ReadOnly);
        require(testLibrary.get("projects", testProject)["folderId"] == testFolder, "没有复用测试文件夹");
        qInfo("Home manager routes, two overlapping batches, frame-first editing, task plan visibility and credential setup verified.");
    } catch (const std::exception &error) {
        std::fprintf(stderr, "home_workflow: %s\n", error.what());
        return 1;
    }
    return 0;
}
