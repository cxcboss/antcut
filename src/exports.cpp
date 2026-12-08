#include "common.h"
#include "core/diagnostics.h"
#include "core/edits.h"
#include "core/exportselection.h"
#include "core/files.h"
#include "media/finishanalysis.h"
#include "media/mediaengine.h"
#include "studio.h"
#include <algorithm>

namespace {
QJsonObject exportRecord(const QJsonObject &snapshot, const QString &path, const QString &id) {
    return {{"id", id}, {"projectId", snapshot["id"]}, {"name", snapshot["name"]},
            {"path", path}, {"status", "running"}, {"createdAt", nowISO()},
            {"expectedStillRanges", FinishAnalysis::stillRanges(snapshot)}};
}
QJsonObject exportSnapshot(QJsonObject doc, const QJsonObject &part) {
    const auto adjusted = Edit::trimFilmTail(doc);
    if (adjusted > 0)
        Diagnostics::record("export.tail_clamped", {{"projectId", Diagnostics::id(doc["id"])},
            {"pictureEndMs", Edit::filmEnd(doc)}, {"clipCount", adjusted}});
    doc.remove("exportRange");
    if (part["range"].isObject()) doc["exportRange"] = part["range"];
    return doc;
}
}

QString Studio::exportFolder(const QJsonObject &document, const QString &specified, const QString &sourcePath) const {
    if (!specified.isEmpty()) return specified;
    if (!outputDirectory().isEmpty()) return outputDirectory();
    auto source = sourcePath;
    if (source.isEmpty()) {
        for (const auto &entry : document["assets"].toArray()) {
            const auto asset = entry.toObject();
            if (asset["kind"] != "video" || !QFileInfo(asset["path"].toString()).isFile()) continue;
            source = asset["path"].toString();
            break;
        }
    }
    return source.isEmpty() ? directory + "/剪辑成片" : QFileInfo(source).dir().filePath("剪辑成片");
}

QString Studio::suggestedExportFile() const {
    const auto range = current["workRange"].toObject();
    auto resolved = range;
    if (!range.isEmpty() && !range.contains("outMs")) resolved["outMs"] = Edit::filmEnd(current);
    const auto folder = exportFolder(current);
    const auto chosen = QFileInfo(folder).isDir() ? folder : outputDirectory().isEmpty() ? directory : folder;
    return freeExportPath(chosen, ExportSelection::name(current, resolved, {}, prefs["exportNamePattern"].toString()));
}

QJsonArray Studio::exportParts(const QJsonObject &document, const QJsonArray &requests, const QJsonObject &options) const {
    require(!document.isEmpty() && document["trashedAt"].toString().isEmpty(), "请先恢复要导出的项目");
    QJsonArray parts;
    for (const auto &entry : requests.isEmpty() ? QJsonArray{QJsonObject{}} : requests) {
        const auto item = entry.toObject();
        const auto range = ExportSelection::range(document, item);
        const bool selected = item.contains("inMs") || item.contains("outMs") || item.contains("startMs") || item.contains("endMs");
        const auto custom = options["name"].toString(item["name"].toString());
        const auto pattern = prefs["exportNamePattern"].toString();
        const auto name = ExportSelection::name(document, selected ? range : QJsonObject{}, custom, pattern, parts.size() + 1);
        QJsonObject part{{"name", name}, {"directory", options["directory"]}};
        if (selected) part["range"] = range;
        parts.append(part);
    }
    return parts;
}

QString Studio::relocateExport(const QString &id, const QJsonObject &options, const QString &step) {
    auto row = db.get("exports", id);
    const bool manual = !row.isEmpty();
    if (!manual) row = db.get("jobs", id);
    require(row["status"] == "completed" && (manual || row["stage"] == "export"), "找不到已经导出的文件");
    const auto key = manual ? "path" : "outputPath";
    auto move = db.get("exportMoves", step);
    if (move.isEmpty()) {
        const QFileInfo source(row[key].toString());
        require(source.isFile() && !source.isSymLink(), "成品已移动，找不到原文件");
        const auto destination = options["directory"].toString(source.absolutePath());
        require(QDir().mkpath(destination), "无法创建成品目录");
        auto requestedName = options["name"].toString();
        if (requestedName.endsWith(".mp4", Qt::CaseInsensitive)) requestedName.chop(4);
        const auto stem = requestedName.isEmpty() ? source.completeBaseName() : cleanFilename(requestedName);
        const auto wanted = QDir(destination).absoluteFilePath(stem + ".mp4");
        if (wanted == source.absoluteFilePath()) {
            db.markApplied(step);
            return wanted;
        }
        move = {{"from", source.absoluteFilePath()}, {"to", freeExportPath(destination, stem)}, {"size", source.size()}};
        db.put("exportMoves", step, move);
    }
    const QFileInfo source(move["from"].toString()), target(move["to"].toString());
    if (source.exists()) {
        require(source.isFile() && !source.isSymLink() && source.size() == move["size"].toInteger(), "成品文件已改变");
        require(!target.exists() && !target.isSymLink(), "成品目标位置已有文件");
        require(QFile::rename(source.absoluteFilePath(), target.absoluteFilePath()), "无法移动成品");
    } else {
        require(target.isFile() && !target.isSymLink() && target.size() == move["size"].toInteger(), "找不到要移动的成品");
    }
    row[key] = target.absoluteFilePath();
    if (manual) row["name"] = target.completeBaseName();
    else {
        auto part = row["exportPart"].toObject();
        part["name"] = target.completeBaseName();
        row["exportPart"] = part;
    }
    db.transaction([&] {
        db.put(manual ? "exports" : "jobs", id, row);
        if (!manual) db.put("jobHeads", id, jobSummary(row));
        db.erase("exportMoves", step);
        db.markApplied(step);
    });
    emit exportsChanged();
    return target.absoluteFilePath();
}

void Studio::saveExportTasks(const QJsonObject &document, const QJsonArray &parts, const QJsonObject &origin) {
    for (const auto &entry : parts) {
        const auto part = entry.toObject();
        const auto id = newId();
        auto job = origin;
        job["id"] = id;
        job["projectId"] = document["id"];
        job["name"] = part["name"];
        job["exportPart"] = part;
        job["exportDocument"] = exportSnapshot(document, part);
        job["exportOnly"] = true;
        job["stage"] = "export";
        job["status"] = "queued";
        job["phase"] = "等待导出";
        job["createdAt"] = nowISO();
        db.put("jobs", id, job);
        db.put("jobHeads", id, jobSummary(job));
    }
}

void Studio::exportSelection(const QVariantMap &range) {
    safe([&] {
        guardManual();
        require(!range.isEmpty(), "请先在时间线上框选片段");
        const auto parts = exportParts(current, QJsonArray{QJsonObject::fromVariantMap(range)}, {});
        db.transaction([&] { saveExportTasks(current, parts, {{"scope", "export"}, {"messageId", newId()}}); });
        emit jobsChanged();
        pump();
    });
}

void Studio::exportSavedSegments() {
    safe([&] {
        guardManual();
        const auto segments = current["exportSegments"].toArray();
        require(!segments.isEmpty(), "请先添加导出片段");
        const auto parts = exportParts(current, segments, {});
        db.transaction([&] { saveExportTasks(current, parts, {{"scope", "export"}, {"messageId", newId()}}); });
        emit jobsChanged();
        feedback(QString("已安排 %1 个片段导出").arg(parts.size()));
        pump();
    });
}

void Studio::prepareExportJob(QJsonObject job) {
    const auto id = job["id"].toString();
    const auto doc = db.get("documents", job["projectId"].toString());
    auto requested = job["exportPlan"].toArray();
    const auto instruction = job["exportInstruction"].toString(job["prompt"].toString());
    const bool explicitRanges = std::any_of(requested.begin(), requested.end(), [](const QJsonValue &item) {
        const auto entry = item.toObject();
        return entry.contains("startMs") || entry.contains("endMs") || entry.contains("inMs") || entry.contains("outMs");
    });
    if (explicitRanges) {
        QJsonArray ranges;
        for (const auto &item : requested) {
            const auto entry = item.toObject();
            if (entry.contains("startMs") || entry.contains("endMs") || entry.contains("inMs") || entry.contains("outMs"))
                ranges.append(entry);
        }
        requested = ranges;
    }
    if (!explicitRanges && requested.size() <= 1 &&
        containsAny(instruction, {"分别导出", "单独导出", "各自导出"})) {
        static const QRegularExpression split(QStringLiteral(R"((?:切成|剪辑成|剪成|分成|分为)\s*([0-9]{1,3}|[一二两三四五六七八九十])\s*(?:个|条|段)?)"));
        const auto count = split.match(instruction).captured(1);
        const auto numerals = QStringLiteral("一二三四五六七八九十");
        const int pieces = count == "两" ? 2 : numerals.contains(count) && count.size() == 1 ? numerals.indexOf(count) + 1 : count.toInt();
        if (pieces >= 2) {
            requested = {};
            const auto length = Edit::filmEnd(doc);
            require(length >= pieces, "时间线过短，无法按指定数量分段");
            for (int index = 0; index < pieces; ++index)
                requested.append(QJsonObject{{"inMs", length * index / pieces}, {"outMs", length * (index + 1) / pieces}});
        } else if (!doc["exportSegments"].toArray().isEmpty()) {
            requested = doc["exportSegments"].toArray();
        } else if (!job["batch"].toBool() && job["batchId"].toString().isEmpty()) {
            require(false, "请指定要分别导出的时间段或视频数量");
        }
    }
    auto options = job["exportOptions"].toObject();
    const auto liveOptions = ExportSelection::options({}, instruction);
    for (auto it = liveOptions.begin(); it != liveOptions.end(); ++it)
        if (!options.contains(it.key())) options[it.key()] = it.value();
    auto parts = exportParts(doc, requested, options);
    const auto first = parts.first().toObject();
    parts.removeFirst();
    job["stage"] = "export";
    job["exportPart"] = first;
    job["exportDocument"] = exportSnapshot(doc, first);
    db.transaction([&] {
        db.put("jobs", id, job);
        db.put("jobHeads", id, jobSummary(job));
        saveExportTasks(doc, parts, {{"scope", job["scope"]}, {"messageId", job["messageId"]},
                                    {"homeManagerId", job["homeManagerId"]}});
    });
    emit jobsChanged();
    queueAdvance(id);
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
        const auto name = job["exportPart"].toObject()["name"].toString(job["name"].toString());
        rows.append(QJsonObject{{"id", job["id"]}, {"projectId", job["projectId"]}, {"name", name},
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
        const auto document = db.get("documents", scope());
        const auto range = document["workRange"].toObject();
        auto snapshot = exportSnapshot(document, range.isEmpty() ? QJsonObject{} :
                                       QJsonObject{{"range", ExportSelection::range(document, range)}});
        const auto id = newId();
        db.transaction([&] {
            db.put("exports", id, exportRecord(snapshot, path, id));
            db.put("app", "manualExport", {{"id", id}, {"document", snapshot}, {"path", path}});
        });
        Diagnostics::record("export.started", {{"exportId", id}, {"projectId", Diagnostics::id(snapshot["id"])},
                            {"width", snapshot["width"].toInt()}, {"height", snapshot["height"].toInt()},
                            {"fps", snapshot["fps"].toDouble()}, {"clipCount", snapshot["clips"].toArray().size()}});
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
        Diagnostics::record("export.finished", {{"exportId", Diagnostics::id(id)}, {"projectId", Diagnostics::id(row["projectId"])},
                            {"status", row["status"]}, {"reason", error.isEmpty() ? QString{} : Diagnostics::errorCode(error)}},
                            row["status"] == "failed" ? Diagnostics::Level::Error : Diagnostics::Level::Info);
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
    Diagnostics::record("export.recovered", {{"exportId", Diagnostics::id(id)}, {"projectId", Diagnostics::id(snapshot["id"])}});
    if (QFileInfo::exists(path)) {
        const bool readable = MediaEngine::probe(path)["durationMs"].toInteger() > 0;
        finishManualExport(path, readable ? QString() : QStringLiteral("待恢复的导出位置已有文件"));
        return;
    }
    feedback("正在恢复上次导出");
    media->exportProject(snapshot, path);
}
