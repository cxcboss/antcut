#include "studio.h"
#include "common.h"
#include "core/analysisinput.h"
#include "core/projectnaming.h"
#include "core/sourceanalysis.h"

#include <algorithm>

QString Studio::uniqueGeneratedTitle(const QString &title, const QString &projectId) const {
    const auto original = ProjectNaming::shortFileLabel(title);
    if (original.isEmpty() || original == "未命名项目") return QStringLiteral("未命名项目");
    QSet<QString> used;
    for (const auto &entry : db.list("projects")) {
        const auto project = entry.toObject();
        if (project["id"] != projectId && project["trashedAt"].toString().isEmpty())
            used.insert(project["name"].toString());
    }
    auto name = original;
    for (int number = 2; used.contains(name); ++number) {
        const auto suffix = QString(" %1").arg(number);
        name = ProjectNaming::shortFileLabel(original, ProjectNaming::maximumLength - int(suffix.size())) + suffix;
    }
    return name;
}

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

    const auto retained = Edit::videoSourceRanges(document);
    const auto assets = document["assets"].toArray();
    QJsonArray analysis;
    for (const auto &entry : job["analysis"].toArray()) {
        const auto record = entry.toObject();
        const auto assetId = record["assetId"].toString();
        const int index = indexOfId(assets, assetId);
        if (!retained.contains(assetId) || index < 0) continue;
        const auto source = assets.at(index).toObject()["path"].toString();
        const auto signature = analysisFileSignature(source);
        if (signature.isEmpty() || source != record["path"].toString() || record["signature"] != signature) continue;
        const auto data = db.get(SourceAnalysis::dataSpace, record["ref"].toString());
        analysis.append(QJsonObject{{"assetId", assetId}, {"analysis", data}});
    }
    const auto observations = ProjectNaming::timelineObservations(document, analysis);
    if (observations.size() < 2) return;
    const bool originalCoverage = job["analysisRanges"] == retained;
    auto proposed = originalCoverage ? ProjectNaming::videoTitle(job["suggestedProjectName"].toString()) : QString{};
    if (proposed.isEmpty()) proposed = ProjectNaming::localVideoTitle(observations);
    if (proposed.isEmpty() || proposed == currentName) return;

    const bool automatic = !document["nameManual"].toBool() && (job["autoName"].toBool() ||
        currentName == "未命名项目" || currentName == "未命名草稿");
    if (automatic) {
        if (!allowAutomaticName || (applied == 0 && !job["autoName"].toBool())) return;
        proposed = uniqueGeneratedTitle(proposed, pid);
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
                const auto title = ProjectNaming::videoTitle(suggestion["name"].toString());
                require(!title.isEmpty(), "建议标题缺少明确主题，请重新生成");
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
