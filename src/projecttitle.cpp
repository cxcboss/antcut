#include "studio.h"
#include "common.h"
#include "core/analysisinput.h"

#include <algorithm>

void Studio::suggestProjectTitle(QJsonObject &job, bool allowAutomaticName) {
    const auto pid = job["projectId"].toString(), id = job["id"].toString();
    if (pid.isEmpty() || job["manager"].toBool() || job["nameFromContent"].toBool() || job["exportOnly"].toBool() ||
        job["editReview"].toObject()["requested"].toBool())
        return;
    const auto document = db.get("documents", pid);
    const auto currentName = document["name"].toString();
    if (currentName.isEmpty() || !document["trashedAt"].toString().isEmpty()) return;
    const auto commands = job["commands"].toArray();
    const int applied = qMin(job["index"].toInt(), int(commands.size()));
    if (!commands.isEmpty() && std::all_of(commands.begin(), commands.end(), [](const auto &entry) {
            return entry.toObject()["type"] == "addLibraryAudio";
        })) return;
    for (int i = 0; i < applied; ++i)
        if (commands[i].toObject()["type"] == "rename") return;

    auto retained = Edit::videoSourceRanges(document);
    if (retained.isEmpty() && job["analysisOnly"].toBool())
        retained = requiredVideoRanges(job, document);
    const auto assets = document["assets"].toArray();
    QString observation;
    for (const auto &entry : job["analysis"].toArray()) {
        const auto record = entry.toObject();
        const auto assetId = record["assetId"].toString();
        const auto ranges = retained[assetId].toArray();
        const int index = indexOfId(assets, assetId);
        if (ranges.isEmpty() || index < 0) continue;
        const auto source = assets[index].toObject()["path"].toString();
        const auto signature = analysisFileSignature(source);
        if (signature.isEmpty() || source != record["path"].toString() || record["signature"] != signature) continue;
        const auto analysis = db.get("analysisData", record["ref"].toString());
        for (const auto &value : analysis["segments"].toArray()) {
            const auto segment = value.toObject();
            const auto time = segment["sampleMs"].toInteger(segment["startMs"].toInteger(-1));
            if (!std::any_of(ranges.begin(), ranges.end(), [time](const QJsonValue &value) {
                    const auto range = value.toObject();
                    return time >= range["startMs"].toInteger() && time < range["endMs"].toInteger();
                })) continue;
            observation = segment["description"].toString().simplified();
            for (const auto *prefix : {"画面中可以看到", "画面中有", "画面中是", "画面里有", "这一段画面"})
                if (observation.startsWith(QString::fromUtf8(prefix)))
                    observation.remove(0, QString::fromUtf8(prefix).size());
            observation = observation.section(QRegularExpression(QStringLiteral("[。！？；]")), 0, 0).trimmed();
            if (!observation.isEmpty()) break;
        }
        if (!observation.isEmpty()) break;
    }
    QString caption;
    if (applied > 0 && observation.isEmpty()) {
        for (const auto &value : document["clips"].toArray()) {
            const auto clip = value.toObject();
            if (clip["track"] != "subtitle" || clip["disabled"].toBool()) continue;
            caption = clip["text"].toString().simplified();
            if (!caption.isEmpty() && caption != "默认字幕") break;
            caption.clear();
        }
    }
    if (observation.isEmpty() && caption.isEmpty()) return;
    const bool planCoversRetainedContent = !observation.isEmpty() && job["analysisRanges"] == retained;
    auto proposed = cleanFilename(planCoversRetainedContent ? job["suggestedProjectName"].toString().left(32) : QString());
    if (proposed == "未命名项目")
        proposed = cleanFilename((observation.isEmpty() ? caption : observation).left(28));
    if (proposed == "未命名项目" || proposed == "未命名草稿" || proposed == currentName) return;

    const bool unnamed = !document["nameManual"].toBool() &&
        (currentName == "未命名项目" || currentName == "未命名草稿");
    if (unnamed) {
        if (!allowAutomaticName || applied == 0) return;
        if (edit(pid, "rename", {{"name", proposed}, {"manual", false}}, "AI", id, id + "/auto-title")) {
            job["name"] = proposed;
            job["automaticTitle"] = proposed;
        }
        return;
    }
    const auto space = "chat/" + pid;
    const auto suggestionId = id + "/title-suggestion";
    if (!db.get(space, suggestionId).isEmpty()) return;
    for (const auto &entry : db.list(space)) {
        const auto suggestion = entry.toObject()["titleSuggestion"].toObject();
        if (suggestion["name"] == proposed && suggestion["original"] == currentName &&
            (suggestion["state"] == "kept" || suggestion["revision"] == document["revision"])) return;
    }
    recordMessage(pid, {{"id", suggestionId}, {"role", "assistant"}, {"status", "done"},
        {"text", QStringLiteral("要把项目重命名为「%1」吗？").arg(proposed)},
        {"titleSuggestion", QJsonObject{{"name", proposed}, {"original", currentName},
                                       {"revision", document["revision"]}, {"state", "pending"}}}});
    if (scope() == pid) emit conversationChanged();
}

void Studio::resolveProjectTitle(const QString &messageId, bool adopt) {
    safe([&] {
        const auto pid = scope();
        const auto document = db.get("documents", pid);
        require(!document.isEmpty() && document["trashedAt"].toString().isEmpty(), "请先打开这个项目");
        auto message = db.get("chat/" + pid, messageId);
        auto suggestion = message["titleSuggestion"].toObject();
        if (suggestion["state"] != "pending") return;
        if (adopt) {
            require(!isLocked(pid), "剪辑助手正在处理这个项目");
            const auto step = messageId + "/adopt";
            if (db.applied(step)) {
                suggestion["state"] = "adopted";
            } else if (document["name"] != suggestion["original"] || document["revision"] != suggestion["revision"]) {
                suggestion["state"] = "expired";
            } else {
                const auto title = suggestion["name"].toString();
                require(!title.isEmpty(), "项目名称不能为空");
                edit(pid, "rename", {{"name", title}, {"manual", true}}, "用户", {}, step);
                suggestion["state"] = "adopted";
            }
        } else {
            suggestion["state"] = "kept";
        }
        message["titleSuggestion"] = suggestion;
        recordMessage(pid, message);
        emit conversationChanged();
    });
}
