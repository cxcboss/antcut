#include "common.h"
#include "media/mediaengine.h"
#include "studio.h"
#include <algorithm>

namespace {
QJsonObject exportRecord(const QJsonObject &snapshot, const QString &path, const QString &id) {
    return {{"id", id}, {"projectId", snapshot["id"]}, {"name", snapshot["name"]},
            {"path", path}, {"status", "running"}, {"createdAt", nowISO()}};
}
}

QVariantList Studio::exportTasks() const {
    auto rows = db.list("exports");
    const auto currentId = db.get("app", "manualExport")["id"].toString();
    for (qsizetype i = 0; i < rows.size(); ++i) {
        auto row = rows.at(i).toObject();
        if (row["id"].toString() == currentId && row["status"] == "running") {
            row["progress"] = media->exportProgress();
            rows.replace(i, row);
        }
    }
    for (const auto &entry : db.list("jobHeads")) {
        const auto job = entry.toObject();
        if (job["stage"] != "export")
            continue;
        const auto path = job["outputPath"].toString();
        const auto status = job["status"].toString();
        const double progress = status == "completed" ? 1. :
            qBound(0., (job["progress"].toDouble() - .88) / .115, 1.);
        rows.append(QJsonObject{{"id", job["id"]}, {"projectId", job["projectId"]}, {"name", job["name"]},
                                {"path", path}, {"createdAt", job["createdAt"]}, {"status", status},
                                {"phase", job["phase"]}, {"progress", progress}, {"error", job["error"]}});
    }
    auto tasks = rows.toVariantList();
    std::stable_sort(tasks.begin(), tasks.end(), [](const QVariant &left, const QVariant &right) {
        return left.toMap().value("createdAt").toString() > right.toMap().value("createdAt").toString();
    });
    return tasks;
}

void Studio::exportTo(const QUrl &url) {
    safe([&] {
        guardManual();
        auto path = url.toLocalFile();
        if (path.isEmpty())
            return;
        if (!path.endsWith(".mp4", Qt::CaseInsensitive))
            path += ".mp4";
        require(!QFileInfo::exists(path) && !QFileInfo(path).isSymLink(), "该文件名已存在，请选择新名称");
        require(!current["clips"].toArray().isEmpty(), "时间线为空");
        require(!media->exporting() && renderers.isEmpty(), "已有导出进行中");
        auto snapshot = db.get("documents", scope());
        const auto range = snapshot["workRange"].toObject();
        if (!range.isEmpty())
            snapshot["exportRange"] = range;
        const auto id = newId();
        db.transaction([&] {
            db.put("exports", id, exportRecord(snapshot, path, id));
            db.put("app", "manualExport", {{"id", id}, {"document", snapshot}, {"path", path}});
        });
        emit exportsChanged();
        feedback("正在导出");
        media->exportProject(snapshot, path);
    });
}

void Studio::finishManualExport(const QString &path, const QString &error) {
    safe([&] {
        const auto marker = db.get("app", "manualExport");
        const auto id = marker["id"].toString();
        if (id.isEmpty())
            return;
        auto row = db.get("exports", id);
        row["status"] = error.isEmpty() ? "completed" : error.contains("取消") ? "cancelled" : "failed";
        row["finishedAt"] = nowISO();
        row["progress"] = error.isEmpty() ? 1. : 0.;
        if (!error.isEmpty())
            row["error"] = error;
        db.transaction([&] {
            db.put("exports", id, row);
            db.erase("app", "manualExport");
        });
        emit exportsChanged();
        if (error.isEmpty())
            feedback("已导出 · " + path);
        else
            failure(error);
    });
}

void Studio::restoreManualExport() {
    auto marker = db.get("app", "manualExport");
    if (marker.isEmpty() || media->exporting())
        return;
    const auto path = marker["path"].toString();
    const auto snapshot = marker["document"].toObject();
    auto id = marker["id"].toString();
    if (id.isEmpty() || db.get("exports", id).isEmpty()) {
        if (id.isEmpty())
            id = newId();
        marker["id"] = id;
        db.transaction([&] {
            db.put("exports", id, exportRecord(snapshot, path, id));
            db.put("app", "manualExport", marker);
        });
    }
    if (QFileInfo::exists(path)) {
        const bool readable = MediaEngine::probe(path)["durationMs"].toInteger() > 0;
        finishManualExport(path, readable ? QString() : QStringLiteral("待恢复的导出位置已有文件"));
        return;
    }
    feedback("正在恢复上次导出");
    media->exportProject(snapshot, path);
}
