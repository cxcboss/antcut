#include "officialcli.h"
#include <QDeadlineTimer>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QProcess>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <stdexcept>
#ifdef Q_OS_WIN
#include <windows.h>
#endif

namespace OfficialCli {
namespace {
[[noreturn]] void fail(const QString &detail) { throw std::runtime_error(detail.toUtf8().toStdString()); }

void save(const QString &path, const QByteArray &data) {
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size() || !file.commit())
        fail("无法写入官方工具所需的临时文件或配置");
}

QDir cliHome() {
#ifdef Q_OS_WIN
    // Node and Go use USERPROFILE. Respect the same account directory for
    // profiles, including an isolated profile supplied by the host.
    const auto profile = qEnvironmentVariable("USERPROFILE");
    if (QDir::isAbsolutePath(profile)) return QDir(profile);
#endif
    return QDir::home();
}

QStringList searchDirs() {
    QStringList dirs;
    for (const auto &dir : qEnvironmentVariable("PATH").split(QDir::listSeparator(), Qt::SkipEmptyParts))
        if (QDir::isAbsolutePath(dir)) dirs << QDir::cleanPath(dir);
    dirs << cliHome().filePath(".local/bin") << cliHome().filePath(".codex/packages/standalone/current/bin");
#ifdef Q_OS_WIN
    const auto roaming = qEnvironmentVariable("APPDATA");
    const auto local = qEnvironmentVariable("LOCALAPPDATA");
    if (!roaming.isEmpty()) dirs << QDir(roaming).filePath("npm");
    if (!local.isEmpty()) dirs << QDir(local).filePath("agy/bin") << QDir(local).filePath("Microsoft/WinGet/Links");
#endif
    dirs.removeDuplicates();
    return dirs;
}

// The helper serves one request. Killing it must also cancel every CLI descendant,
// including the native Codex process spawned by the npm launcher.
void superviseWorker() {
#ifdef Q_OS_WIN
    static const bool supervised = [] {
        HANDLE job = CreateJobObjectW(nullptr, nullptr);
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
        limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        if (job && SetInformationJobObject(job, JobObjectExtendedLimitInformation, &limits, sizeof(limits))
            && AssignProcessToJobObject(job, GetCurrentProcess())) return true;
        if (job) CloseHandle(job);
        return false;
    }();
    if (!supervised) fail("无法启动可取消的官方模型连接");
#endif
}

void start(QProcess &process, const QJsonObject &cli, const QStringList &args, const QString &cwd) {
    superviseWorker();
    auto env = QProcessEnvironment::systemEnvironment();
    for (const auto key : {"OPENAI_API_KEY", "CODEX_API_KEY", "GOOGLE_APPLICATION_CREDENTIALS",
                           "GEMINI_API_KEY", "GOOGLE_API_KEY", "DEEPSEEK_API_KEY"})
        env.remove(key);
    env.insert("PATH", cli["searchPath"].toString());
    process.setProcessEnvironment(env);
    process.setWorkingDirectory(cwd);
    process.start(cli["cliPath"].toString(), cli["prefixArgs"].toVariant().toStringList() + args);
    if (!process.waitForStarted(10000)) fail("无法启动官方 CLI，请检查模型连接中的 CLI 路径");
}

[[noreturn]] void codexFailure(QString detail) {
    detail = detail.toLower();
    if (detail.contains("model") && (detail.contains("not") || detail.contains("unsupported") || detail.contains("unknown")))
        fail("当前账号无法使用所填的 Codex 模型，请清空模型以使用官方默认，或填写账号可用的模型");
    if (detail.contains("login") || detail.contains("log in") || detail.contains("logged in") ||
        detail.contains("401") || detail.contains("unauthorized") || detail.contains("refresh_token"))
        fail("Codex 尚未登录或登录已过期，请在模型连接中点击登录");
    if (detail.contains("quota") || detail.contains("usage limit")) fail("Codex 账号已达到使用额度");
    if (detail.contains("429") || detail.contains("rate limit")) fail("Codex 当前请求受限，请稍后重试");
    if (detail.contains("unexpected argument") || detail.contains("unknown feature") || detail.contains("unrecognized"))
        fail("请更新官方 Codex CLI，此版本无法使用剪辑蚁需要的调用参数");
    fail("Codex 请求失败，请检查网络、账号和模型，并重新测试连接");
}

QByteArray codexRun(const QJsonObject &connection, const QStringList &args, const QString &cwd, const QByteArray &input) {
    QProcess process;
    start(process, runtime(connection), args, cwd);
    if (process.write(input) != input.size()) fail("无法向 Codex 发送请求");
    process.closeWriteChannel();
    if (!process.waitForFinished(180000)) {
        process.kill();
        process.waitForFinished();
        fail("Codex 请求超时");
    }
    auto output = process.readAllStandardOutput();
    if (process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0)
        codexFailure(QString::fromUtf8(output + process.readAllStandardError()));
    return output;
}

void configureAcp() {
    const auto folder = cliHome().filePath(".gemini/ant-editor-acp");
    if (!QDir().mkpath(folder)) fail("无法创建 Google 官方工具的独立配置目录");
    QFile file(QDir(folder).filePath("settings.json"));
    QJsonObject settings;
    if (file.exists()) {
        if (!file.open(QIODevice::ReadOnly)) fail("无法读取 Google 官方工具配置");
        const auto doc = QJsonDocument::fromJson(file.readAll());
        if (!doc.isObject()) fail("Google 官方工具的独立配置文件无效，请检查 settings.json");
        settings = doc.object();
        file.close();
    }
    settings["permissions"] = QJsonObject{{"deny", QJsonArray{"command(*)", "read_file(*)", "write_file(*)",
        "read_url(*)", "execute_url(*)", "mcp(*)", "unsandboxed(*)"}}};
    settings["agentMode"] = "plan";
    save(file.fileName(), QJsonDocument(settings).toJson());
}

class AcpSession {
public:
    QProcess process;
    QString text;
    ~AcpSession() {
        process.closeWriteChannel();
        if (process.state() != QProcess::NotRunning) { process.kill(); process.waitForFinished(); }
    }

    QJsonObject request(int id, const QString &method, const QJsonObject &params) {
        send({{"id", id}, {"method", method}, {"params", params}});
        for (;;) {
            const auto event = next();
            const auto incoming = event["method"].toString();
            if (!incoming.isEmpty()) {
                if (event.contains("id")) {
                    if (incoming == "session/request_permission")
                        send({{"id", event["id"]}, {"result", QJsonObject{{"outcome", QJsonObject{{"outcome", "cancelled"}}}}}});
                    else
                        send({{"id", event["id"]}, {"error", QJsonObject{{"code", -32601}, {"message", "Client tool unavailable"}}}});
                    fail("Google 运行时尝试调用客户端工具，本次请求已丢弃");
                }
                if (incoming == "session/update") {
                    const auto update = event["params"].toObject()["update"].toObject();
                    const auto kind = update["sessionUpdate"].toString();
                    if (kind == "tool_call" || kind == "tool_call_update")
                        fail("Google 尝试使用运行时工具，本次请求已丢弃");
                    if (kind == "agent_message_chunk")
                        text += update["content"].toObject()["text"].toString();
                    if (text.size() > 8000000) fail("Google 运行时回复过长");
                }
            } else if (event["id"].toInt(-1) == id) {
                if (event.contains("error")) fail("Google 运行时未能完成请求，请检查官方登录状态和所填模型");
                if (!event["result"].isObject()) fail("Google 运行时返回了无效的 ACP 响应");
                return event["result"].toObject();
            }
        }
    }

private:
    QDeadlineTimer deadline{180000};
    void send(QJsonObject obj) {
        obj["jsonrpc"] = "2.0";
        auto line = QJsonDocument(obj).toJson(QJsonDocument::Compact) + '\n';
        if (process.write(line) != line.size()) fail("无法向 Google 运行时发送 ACP 请求");
    }
    QJsonObject next() {
        for (;;) {
            if (deadline.hasExpired()) fail("Google 运行时请求超时");
            if (process.canReadLine()) {
                const auto line = process.readLine(8000001);
                if (!line.endsWith('\n')) fail("ACP 消息过长");
                auto event = QJsonDocument::fromJson(line).object();
                if (event["jsonrpc"] == "2.0") return event;
                continue;
            }
            if (process.bytesAvailable() > 8000000) fail("ACP 消息过长");
            if (!process.waitForReadyRead(int(deadline.remainingTime())) && !process.canReadLine())
                fail("Google 运行时没有返回 ACP 响应，请检查网络、CLI 版本和官方登录状态");
        }
    }
};
}

QJsonObject runtime(const QJsonObject &connection) {
    const bool isCodex = connection["kind"] == "codex";
    if (!isCodex && connection["kind"] != "gemini") fail("请选择官方账号连接");
    const QString name = isCodex ? "codex" : "agy";
    auto dirs = searchDirs();
    const auto custom = QDir::fromNativeSeparators(connection["cliPath"].toString().trimmed());
    QStringList candidates;
    if (custom.isEmpty()) {
        for (const auto &dir : dirs) {
#ifdef Q_OS_WIN
            candidates << QDir(dir).filePath(name + ".exe");
            if (isCodex) candidates << QDir(dir).filePath("codex.cmd");
#else
            candidates << QDir(dir).filePath(name);
#endif
        }
    } else candidates << custom;
    for (const auto &path : candidates) {
        const QFileInfo info(path);
        if (!info.isAbsolute() || !info.isFile()) continue;
        QString program = info.absoluteFilePath();
        const auto bin = info.absolutePath();
        QStringList prefix;
#ifdef Q_OS_WIN
        // Invoke npm's fixed JavaScript entry point directly. No user-supplied
        // model, prompt, path or command line passes through cmd.exe.
        if (isCodex && info.fileName().compare("codex.cmd", Qt::CaseInsensitive) == 0) {
            const auto script = QDir(bin).filePath("node_modules/@openai/codex/bin/codex.js");
            if (!QFileInfo(script).isFile()) continue;
            program = QStandardPaths::findExecutable("node.exe", QStringList{bin} + dirs);
            if (program.isEmpty()) fail("当前 Codex CLI 需要 Node.js，请安装 Node.js 或指定独立版 codex.exe");
            prefix << script;
        } else if (info.suffix().compare("exe", Qt::CaseInsensitive) != 0) continue;
#else
        if (!info.isExecutable()) continue;
#endif
        dirs.removeAll(bin);
        dirs.prepend(bin);
        return {{"cliPath", program}, {"searchPath", dirs.join(QDir::listSeparator())},
                {"prefixArgs", QJsonArray::fromStringList(prefix)}};
    }
    const auto label = isCodex ? "Codex CLI" : "Google Antigravity CLI (agy)";
    fail(QString("未找到官方 %1，请安装该工具，或在模型连接中填写其可执行文件的完整路径").arg(label));
}

QJsonObject codexModels() {
    const auto home = qEnvironmentVariable("CODEX_HOME", cliHome().filePath(".codex"));
    QFile file(QDir(home).filePath("models_cache.json"));
    QStringList names;
    if (file.open(QIODevice::ReadOnly)) {
        for (const auto &value : QJsonDocument::fromJson(file.readAll()).object()["models"].toArray()) {
            const auto row = value.toObject();
            const auto id = row["slug"].toString();
            if (row["visibility"] != "hide" && !id.isEmpty() && id.size() <= 256) names << id;
        }
    }
    if (names.isEmpty()) fail("本机 Codex 暂无模型目录，可留空使用官方默认或填写模型 ID");
    names.removeDuplicates();
    names.sort();
    return {{"models", QJsonArray::fromStringList(names)}};
}

void checkCodexLogin(const QJsonObject &connection) {
    QTemporaryDir temp;
    if (!temp.isValid()) fail("无法创建 Codex 临时目录");
    codexRun(connection, {"login", "status"}, temp.path(), {});
}

Reply codex(const QJsonObject &connection, const QString &instructions, const QString &user,
            const QList<QByteArray> &images) {
    QTemporaryDir temp;
    if (!temp.isValid()) fail("无法创建 Codex 临时目录");
    const auto policy = temp.filePath("instructions.txt");
    const auto reply = temp.filePath("reply");
    save(policy, ("你在剪辑蚁内处理给定的编辑数据。只输出所要求的 JSON，由宿主校验并执行。禁止调用运行时工具。\n" + instructions).toUtf8());
    const auto quoted = QJsonDocument(QJsonArray{policy}).toJson(QJsonDocument::Compact);
    QStringList args{"exec", "--ignore-user-config", "--ephemeral", "--skip-git-repo-check", "-s", "read-only"};
    for (const QString &setting : QStringList{"approval_policy=\"never\"", "web_search=\"disabled\"",
         "model_instructions_file=" + QString::fromUtf8(quoted.mid(1, quoted.size() - 2)), "project_doc_max_bytes=0",
         "skills.include_instructions=false", "include_environment_context=false", "include_collaboration_mode_instructions=false",
         "agents.enabled=false", "tools.update_plan.enabled=false", "tools.experimental_request_user_input.enabled=false",
         "features.code_mode.excluded_tool_namespaces=[\"functions\",\"clock\",\"collaboration\"]"}) args << "-c" << setting;
    for (const auto feature : {"shell_tool", "unified_exec", "apps", "plugins", "multi_agent"}) args << "--disable" << feature;
    for (const auto feature : {"hooks", "memories", "multi_agent_v2", "browser_use", "computer_use", "view_image",
                               "image_generation", "skill_search", "tool_suggest", "sleep_tool"})
        args << "-c" << QString("features.%1=false").arg(feature);
    args << "-C" << temp.path() << "--json" << "-o" << reply;
    const auto model = connection["model"].toString().trimmed();
    if (!model.isEmpty()) args << "-m" << model;
    for (qsizetype i = 0; i < images.size(); ++i) {
        auto path = temp.filePath(QString("frame-%1.jpg").arg(i));
        save(path, images[i]);
        args << "--image=" + path;
    }
    args << "--" << "-";
    const auto output = codexRun(connection, args, temp.path(), user.toUtf8());
    QJsonObject usage{{"provider", "codex"}, {"model", model}, {"remoteRequests", 1}};
    QString answer, lastError;
    bool completed = false;
    for (const auto &line : output.split('\n')) {
        const auto event = QJsonDocument::fromJson(line).object();
        const auto type = event["type"].toString();
        if (type == "error") lastError = event["message"].toString();
        if (type == "turn.failed") codexFailure(event["error"].toObject()["message"].toString() + lastError);
        if (type == "item.started" || type == "item.completed" || type == "item.updated") {
            const auto item = event["item"].toObject();
            if (item["type"] == "agent_message") {
                if (type == "item.completed") answer = item["text"].toString();
            } else if (item["type"] != "reasoning") fail("Codex 尝试使用运行时工具，本次请求已丢弃");
        }
        if ((type == "thread.started" || type == "turn.started") && event["model"].isString()) usage["model"] = event["model"];
        if (type == "turn.completed") {
            completed = true;
            const auto counts = event["usage"].toObject();
            usage["input"] = counts["input_tokens"];
            usage["output"] = counts["output_tokens"];
            usage["cached"] = counts["cached_input_tokens"];
        }
    }
    if (!completed) codexFailure(lastError);
    QFile file(reply);
    if (file.open(QIODevice::ReadOnly)) {
        const auto message = QString::fromUtf8(file.readAll()).trimmed();
        if (!message.isEmpty()) answer = message;
    }
    if (answer.trimmed().isEmpty()) codexFailure(lastError);
    return {answer, usage};
}

Reply antigravity(const QJsonObject &connection, const QString &prompt, const QList<QByteArray> &images, const QByteArray &audio) {
    const auto cli = runtime(connection);
    QTemporaryDir temp;
    if (!temp.isValid()) fail("无法创建 Google 官方工具的临时目录");
    configureAcp();
    AcpSession session;
    session.process.setStandardErrorFile(QProcess::nullDevice());
    start(session.process, cli, {"acp", "--app-data-dir", "ant-editor-acp", "--sandbox",
          "--include-default-customizations=false", "--disable-telemetry"}, temp.path());
    const auto hello = session.request(1, "initialize", {{"protocolVersion", 1}, {"clientCapabilities", QJsonObject{}},
        {"clientInfo", QJsonObject{{"name", "AntEditor"}, {"version", "1"}}}});
    if (hello["protocolVersion"].toInt() != 1) fail("Google 运行时未协商 ACP 协议版本 1");
    const auto caps = hello["agentCapabilities"].toObject()["promptCapabilities"].toObject();
    if (!audio.isEmpty() && !caps["audio"].toBool()) fail("所选 Google 官方运行时不支持音频，请提供同名字幕或文稿");
    if (!images.isEmpty() && !caps["image"].toBool())
        fail("该 Google 运行时未报告图像输入能力");
    const auto opened = session.request(2, "session/new", {{"cwd", temp.path()}, {"mcpServers", QJsonArray{}}});
    const auto id = opened["sessionId"].toString();
    if (id.isEmpty()) fail("Google 运行时未返回会话");
    QJsonObject usage{{"provider", "gemini-acp"}};
    if (prompt.isNull()) return {"Google 官方运行时会话连接成功。", usage};
    const auto model = connection["model"].toString().trimmed();
    if (!model.isEmpty()) {
        QString config;
        for (const auto &value : opened["configOptions"].toArray()) {
            const auto option = value.toObject();
            if (option["category"] == "model" && option["type"] == "select") {
                config = option["id"].toString();
                break;
            }
        }
        if (config.isEmpty()) session.request(3, "session/set_model", {{"sessionId", id}, {"modelId", model}});
        else session.request(3, "session/set_config_option", {{"sessionId", id}, {"configId", config}, {"value", model}});
        usage["model"] = model;
    }
    QJsonArray parts{QJsonObject{{"type", "text"}, {"text", prompt}}};
    if (!audio.isEmpty()) parts.append(QJsonObject{{"type", "audio"}, {"mimeType", "audio/wav"}, {"data", QString::fromLatin1(audio.toBase64())}});
    for (const auto &image : images)
        parts.append(QJsonObject{{"type", "image"}, {"mimeType", "image/jpeg"}, {"data", QString::fromLatin1(image.toBase64())}});
    const auto response = session.request(4, "session/prompt", {{"sessionId", id}, {"prompt", parts}});
    if (response["stopReason"] != "end_turn" || session.text.trimmed().isEmpty()) fail("Google 运行时未返回完整答复");
    const auto counts = response["usage"].toObject();
    usage["remoteRequests"] = 1;
    usage["input"] = counts["inputTokens"];
    usage["output"] = counts["outputTokens"];
    usage["cached"] = counts["cachedReadTokens"];
    return {session.text, usage};
}
}
