#include "studio.h"
#include "common.h"
#include "stylenames.h"

namespace {
QString textField(const QJsonObject &cmd, const QString &key) {
    require(cmd.value(key).isString(), QStringLiteral("缺少管理参数 %1").arg(key));
    return cmd.value(key).toString().trimmed();
}

QString namedDirectory(const QJsonObject &cmd) {
    QString raw = textField(cmd, "path");
    if (raw.isEmpty())
        return {};
    QUrl url(raw);
    require(url.isLocalFile() || raw.startsWith("~/") || QDir::isAbsolutePath(raw),
            QStringLiteral("请提供本地目录的完整路径"));
    return localPath(raw);
}

bool mentionsDirectory(const QJsonObject &job, const QString &directory) {
    QString prompt = job["prompt"].toString();
    for (auto v : job["acceptedGuides"].toArray())
        prompt += '\n' + v.toObject()["text"].toString();
    for (auto v : job["handling"].toArray())
        prompt += '\n' + v.toObject()["text"].toString();
    // Consume each complete path once, including quotes around paths containing spaces.
    // A mentioned child path cannot grant permission for its parent directory.
    static const QRegularExpression paths(QStringLiteral(
        R"rx(["'“‘「『]((?:file://|~/|/)[^"'”’」』\n]+)["'”’」』]|((?:file://|~/|/)[^\s,，。;；!！?？、"'”’」』）)]+))rx"));
    auto matches = paths.globalMatch(prompt);
    QString canonical = QFileInfo(directory).canonicalFilePath();
    while (matches.hasNext()) {
        auto m = matches.next();
        const QString token = m.captured(1).isEmpty() ? m.captured(2) : m.captured(1);
        if (QFileInfo(localPath(token)).canonicalFilePath() == canonical)
            return true;
    }
    return false;
}

void verifyDirectory(const QJsonObject &job, const QString &directory, const QJsonArray &sources) {
    require(QFileInfo(directory).isDir(), QStringLiteral("指定目录不存在"));
    if (job.isEmpty() || mentionsDirectory(job, directory))
        return;
    for (auto entry : job["attachments"].toArray())
        if (includesPath(entry.toObject()["path"].toString(), directory))
            return;
    for (auto entry : sources)
        if (includesPath(entry.toObject()["path"].toString(), directory))
            return;
    require(false, QStringLiteral("请在消息中写明目录的完整路径，或把目录加入附件"));
}
} // namespace

bool Studio::manageCommand(const QJsonObject &job, const QJsonObject &cmd, const QString &step) {
    const auto type = cmd["type"].toString();
    static const QSet<QString> supported{"selectStyle",  "selectConnection", "addSource",
                                         "removeSource", "setAutoMemory",    "setOutputDirectory",
                                         "saveStyle",    "deleteMemory",     "listSources"};
    if (!supported.contains(type))
        return false;
    if (db.applied(step))
        return true;

    QJsonObject nextPrefs = prefs;
    QJsonObject nextJob;
    bool wroteChat = false;
    db.transaction([&] {
        if (type == "selectStyle" || type == "selectConnection") {
            const bool style = type == "selectStyle";
            QString id = textField(cmd, style ? "styleId" : "connectionId");
            auto record = db.get(style ? "styles" : "connections", id);
            require(!record.isEmpty(), style ? "选定的风格不存在" : "选定的连接不存在");
            if (!style)
                require(record["kind"] != "fish" && record["kind"] != "azure", "音色服务不能作为剪辑规划连接");
            nextPrefs[style ? "activeStyleId" : "activeConnectionId"] = id;
            nextJob = db.get("jobs", job["id"].toString());
            if (!nextJob.isEmpty()) {
                if (style)
                    nextJob["style"] = styleConfig(id);
                else
                    nextJob["connectionId"] = id;
            }
        } else if (type == "setAutoMemory") {
            require(cmd["enabled"].isBool(), "自动记忆开关需要 true 或 false");
            nextPrefs["autoMemory"] = cmd["enabled"];
        } else if (type == "setOutputDirectory") {
            QString path = namedDirectory(cmd);
            if (!path.isEmpty()) {
                verifyDirectory(job, path, db.list("sources"));
                path = QFileInfo(path).canonicalFilePath();
                require(QFileInfo(path).isWritable(), "导出目录没有写入权限");
            }
            nextPrefs["outputDirectory"] = path;
        } else if (type == "addSource") {
            QString path = namedDirectory(cmd);
            require(!path.isEmpty(), "素材目录不能为空");
            verifyDirectory(job, path, db.list("sources"));
            path = QFileInfo(path).canonicalFilePath();
            db.put("sources", path, {{"path", path}, {"explicitDirectory", true},{"updatedAt", nowISO()}});
        } else if (type == "removeSource") {
            const QString path = namedDirectory(cmd);
            require(!path.isEmpty(), "素材目录不能为空");
            // A disconnected external disk still has a removable library entry.
            QString id = path;
            if (db.get("sources", id).isEmpty() && QFileInfo(path).isDir())
                id = QFileInfo(path).canonicalFilePath();
            require(!db.get("sources", id).isEmpty(), "该目录未加入素材库");
            db.erase("sources", id);
        } else if (type == "saveStyle") {
            QString id = cmd["id"].toString();
            QJsonObject style;
            if (id.isEmpty())
                id = newId();
            else {
                style = db.get("styles", id);
                require(!style.isEmpty(), "要追加设置的风格不存在");
            }
            // Only user-editable descriptive fields cross the planner boundary.
            // Connection credentials and learned file paths stay in native settings.
            for (const auto key : {"name", "writing", "pace", "voice", "voicePreset", "systemVoice", "ttsConnectionId"}) {
                if (!cmd.contains(key))
                    continue;
                style[key] = textField(cmd, key);
            }
            require(!style["name"].toString().trimmed().isEmpty(), "新建风格需要名称");
            if(cmd.contains("name")){
                StyleNames::Catalog(db,id).validate(style["name"].toString());
                style.remove("pendingStyleName");
            }
            if (cmd.contains("voicePreset")) {
                auto option = voiceOption(style["voicePreset"].toString());
                require(!option.isEmpty(), "请选择已有音色");
                style["voice"] = option.value("name").toString();
                style.remove("voiceStyleId");
                if (!cmd.contains("ttsConnectionId"))
                    style.remove("ttsConnectionId");
            } else if (!style.contains("id") && !style.contains("systemVoice") && !style.contains("ttsConnectionId")) {
                auto option = voices.first().toMap();
                style["voicePreset"] = option.value("id").toString();
                if (!style.contains("voice"))
                    style["voice"] = option.value("name").toString();
            }
            auto voice = style["ttsConnectionId"].toString();
            if (!voice.isEmpty())
                require(db.get("connections", voice)["kind"] == "fish", "请选择已有的音色服务");
            style["id"] = id;
            style["version"] = style["version"].toInt() + 1;
            style["updatedAt"] = nowISO();
            db.put("styles", id, style);
            if (job["style"].toObject()["id"] == id) {
                nextJob = db.get("jobs", job["id"].toString());
                if (!nextJob.isEmpty())
                    nextJob["style"] = styleConfig(id);
            }
        } else if (type == "deleteMemory") {
            QString id = textField(cmd, "memoryId");
            const auto memory = db.get("memory", id);
            require(!memory.isEmpty(), "没有找到要移除的记忆");
            QString owner = memory["scope"].toString();
            require(job.isEmpty() || job["scope"] == "home" || owner == "global" ||
                        owner == job["projectId"].toString() || owner == job["batchId"].toString(),
                    "这条记忆不属于当前项目或批次");
            db.erase("memory", id);
        } else if (type == "listSources") {
            QStringList paths;
            for (auto source : db.list("sources"))
                paths << source.toObject()["path"].toString();
            recordMessage(
                job["scope"].toString("home"),
                {{"role", "assistant"},
                 {"status", "done"},
                 {"text", paths.isEmpty() ? QStringLiteral("还没有添加素材目录。") : paths.join('\n')}});
            wroteChat = true;
        }
        if (nextPrefs != prefs)
            db.put("app", "preferences", nextPrefs);
        if (!nextJob.isEmpty()) {
            const QString id = nextJob["id"].toString();
            nextJob["updatedAt"] = nowISO();
            db.put("jobs", id, nextJob);
            db.put("jobHeads", id, jobSummary(nextJob));
        }
        db.markApplied(step);
    });
    const auto voiceRoute=selectedVoiceGainEditorRoute();
    prefs = nextPrefs;
    if(voiceRoute!=selectedVoiceGainEditorRoute())revokeSelectedVoiceGainLease();
    emit settingsChanged();
    if (!nextJob.isEmpty())
        emit jobsChanged();
    if (wroteChat)
        emit conversationChanged();
    return true;
}
