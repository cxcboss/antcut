#include "studio.h"
#include "common.h"
#include "core/diagnostics.h"
#include "core/exportselection.h"
#include "media/finishanalysis.h"
#include "media/sourceaudiocache.h"
#include <QFutureWatcher>
#include <QtConcurrentRun>

namespace {
QString finishPathKey(const QString &path) {
    auto key = QDir::fromNativeSeparators(path);
#ifdef Q_OS_WIN
    if (key.startsWith("//?/UNC/", Qt::CaseInsensitive)) key = "//" + key.mid(8);
    else if (key.startsWith("//?/") && key.size() >= 7 && key.at(5) == ':') key = key.mid(4);
#endif
    key = QDir::cleanPath(key);
#if defined(Q_OS_WIN) || defined(Q_OS_MACOS)
    // Conservatively disallow case/normalization aliases without probing other outputs.
    key = key.normalized(QString::NormalizationForm_C).toCaseFolded();
#endif
    return key;
}
QJsonObject changedFinishedFile() {
    return {{"status", "failed"}, {"reason", "file_changed"}, {"message", "成片已变化，请重新扫描。"}};
}
} // namespace

void Studio::runFinishAnalysis(bool portrait, const QString &projectId,
                               std::function<QJsonObject(const std::function<bool()> &)> operation) {
    if (finishCancel) return;
    const auto token = std::make_shared<std::atomic_bool>(false);
    finishCancel = token;
    auto &report = portrait ? portraitResult : qualityResult;
    const auto kind = portrait ? QStringLiteral("portrait") : QStringLiteral("quality");
    const auto requestId = newId();
    const auto workspace = this->projectId();
    finishRequestId = requestId;
    finishWorkspaceId = workspace;
    if (!portrait) finishReviewStamp.clear();
    report = {{"status", "running"}, {"projectId", projectId}, {"requestId", requestId}};
    Diagnostics::record("finish.started",
                        {{"kind", kind}, {"requestId", requestId}, {"projectId", Diagnostics::id(projectId)}});
    auto watcher = new QFutureWatcher<QJsonObject>(this);
    connect(this, &Studio::projectChanged, watcher, [this, token, workspace] {
        if (finishCancel == token && this->projectId() != workspace) finishRequestId.clear();
    });
    connect(watcher, &QFutureWatcherBase::finished, this, [this, watcher, token, portrait, projectId, kind, requestId, workspace] {
        auto result = watcher->result();
        watcher->deleteLater();
        finishCancel.reset();
        const bool sameWorkspace = finishRequestId == requestId && this->projectId() == workspace;
        finishRequestId.clear();
        finishWorkspaceId.clear();
        if (token->load())
            result = {{"status", "cancelled"}, {"reason", "cancelled"}, {"message", "已取消，可以重新分析。"}};
        if (!portrait && result["status"] == "ready") {
            const auto stamp = result.take("_reviewStamp").toString();
            const auto exportId = result.value("exportId").toString();
            const bool strict = result.take("_strictRecord").toBool();
            if (!exportId.isEmpty()) {
                const auto live = resolveFinishedRecord(result.value("recordPath").toString(), exportId,
                                                       strict ? &projectId : nullptr);
                if (live.isEmpty() || live.value("projectId") != projectId)
                    result = {{"status", "failed"}, {"reason", "record_changed"}, {"message", "导出记录已变化，请重选。"}};
            }
            if (result["status"] == "ready") {
                const auto path = result.value("asset").toObject().value("path").toString();
                if (!stamp.isEmpty() && SourceAudioCache::strongFileStamp(path) != stamp)
                    result = changedFinishedFile();
                else if (sameWorkspace) {
                    finishReviewWorkspace = workspace;
                    finishReviewStamp = stamp;
                }
                if (result["status"] == "ready") result["canPreview"] = !finishReviewStamp.isEmpty();
            }
        }
        result["projectId"] = projectId;
        result["requestId"] = requestId;
        auto &report = portrait ? portraitResult : qualityResult;
        report = std::move(result);
        const bool failed = report["status"] == "failed";
        Diagnostics::record("finish.completed",
                            {{"kind", kind},
                             {"projectId", Diagnostics::id(projectId)},
                             {"requestId", requestId},
                             {"status", report["status"]},
                             {"reason", report["reason"].toString()},
                             {"count", report["rows"].toArray().size()},
                             {"unavailable", report["unavailable"].toInt()},
                             {"protected", report["protected"].toInt()},
                             {"cropped", report["cropped"].toInt()},
                             {"fit", report["fit"].toInt()}},
                            failed ? Diagnostics::Level::Warning : Diagnostics::Level::Info);
        emit finishToolsChanged();
    });
    emit finishToolsChanged();
    watcher->setFuture(QtConcurrent::run([operation = std::move(operation), token, shutdown = appShutdown] {
        try {
            return operation([token, shutdown] { return token->load() || shutdown->load(); });
        } catch (const std::exception &) {
            return QJsonObject{
                {"status", "failed"}, {"reason", "analysis_failed"}, {"message", "媒体分析未完成，请检查文件后重试。"}};
        }
    }));
}

void Studio::analyzePortrait() {
    const auto snapshot = current;
    runFinishAnalysis(true, snapshot["id"].toString(),
                      [snapshot](const auto &cancelled) { return FinishAnalysis::portrait(snapshot, cancelled); });
}

void Studio::applyPortraitSuggestions(const QStringList &ids) {
    safe([&] {
        guardManual();
        const auto pid = scope();
        if (portraitResult["status"] != "ready" || portraitResult["projectId"] != pid ||
            portraitResult["revision"] != current["revision"]) {
            Diagnostics::record("finish.apply_failed",
                                {{"projectId", Diagnostics::id(pid)}, {"reason", "stale_analysis"}},
                                Diagnostics::Level::Warning);
            require(false, "草稿已变化，请重新分析竖屏构图");
        }
        const QSet<QString> selected(ids.begin(), ids.end());
        QJsonArray changes;
        for (auto value : portraitResult["rows"].toArray()) {
            auto row = value.toObject();
            if (!selected.contains(row["clipId"].toString()) || !row["transform"].isObject()) continue;
            changes.append(QJsonObject{
                {"transform", row["transform"]}, {"fileSize", row["fileSize"]}, {"fileTime", row["fileTime"]}});
        }
        try {
            edit(pid, "smartPortrait",
                 {{"projectId", pid},
                  {"revision", portraitResult["revision"]},
                  {"width", portraitResult["width"]},
                  {"height", portraitResult["height"]},
                  {"rows", changes}});
        } catch (const std::exception &) {
            Diagnostics::record("finish.apply_failed",
                                {{"projectId", Diagnostics::id(pid)}, {"reason", "apply_rejected"}},
                                Diagnostics::Level::Warning);
            throw;
        }
        portraitResult["status"] = "applied";
        emit finishToolsChanged();
    });
}

QJsonObject Studio::resolveFinishedRecord(const QString &file, const QString &exportId,
                                          const QString *expectedProjectId) const {
    if (exportId.trimmed().isEmpty() ||
        (expectedProjectId && (file.trimmed().isEmpty() || expectedProjectId->trimmed().isEmpty())))
        return {};
    try {
        const auto manual = db.manualExportRecord(exportId);
        const auto job = db.get("jobs", exportId);
        const auto head = db.get("jobHeads", exportId);
        // A present but damaged manual slot is not permission to read a queue record.
        if (manual && (!job.isEmpty() || !head.isEmpty())) return {};
        auto record = manual ? *manual : job;
        const auto path = record.value(manual ? "path" : "outputPath").toString();
        const auto project = record.value("projectId").toString();
        if (record.value("id") != exportId || record.value("status") != "completed" || project.trimmed().isEmpty() ||
            (expectedProjectId && *expectedProjectId != project) || (!file.isEmpty() && file != path) ||
            !ExportSelection::absoluteMediaPath(path)) return {};
        if (!manual) {
            if (record.value("stage") != "export") return {};
            if ((expectedProjectId || !head.isEmpty()) &&
                (head.value("id") != exportId || head.value("stage") != "export" ||
                 head.value("status") != "completed" || head.value("projectId") != project ||
                 head.value("outputPath") != path)) return {};
        }
        const auto key = finishPathKey(path);
        // The path can be reused after deleting an old export. Never choose either record.
        auto conflicts = [&](const QJsonArray &rows, const char *pathField, bool queued) {
            for (const auto &entry : rows) {
                const auto row = entry.toObject();
                if (row.value("id") != exportId && row.value("status") == "completed" &&
                    (!queued || row.value("stage") == "export") &&
                    finishPathKey(row.value(pathField).toString()) == key) return true;
            }
            return false;
        };
        if (conflicts(db.manualExportRows(), "path", false) || conflicts(db.list("jobHeads"), "outputPath", true)) return {};
        record["path"] = path;
        return record;
    } catch (const std::exception &) {
        return {}; // An unavailable or malformed record grants no read.
    }
}

bool Studio::finishedRecordMatches(const QString &file, const QString &exportId, const QString &expectedProjectId) const {
    return !resolveFinishedRecord(file, exportId, &expectedProjectId).isEmpty();
}

bool Studio::finishedReviewCurrent(const QString &requestId, const QString &workspaceId) const {
    if (requestId.isEmpty() || qualityResult.value("requestId") != requestId || qualityResult.value("status") != "ready" ||
        projectId() != workspaceId || finishReviewWorkspace != workspaceId || finishReviewStamp.isEmpty()) return false;
    const auto id = qualityResult.value("exportId").toString();
    if (!id.isEmpty() && !finishedRecordMatches(qualityResult.value("recordPath").toString(), id,
                                                qualityResult.value("projectId").toString())) return false;
    return SourceAudioCache::strongFileStamp(qualityResult.value("asset").toObject().value("path").toString()) == finishReviewStamp;
}

void Studio::scanFinishedRecord(const QString &file, const QString &exportId, const QString &expectedProjectId) {
    // Never fall through to the explicit external-file path, including with an empty ID.
    scanFinishedVideoInternal(file, exportId, &expectedProjectId);
}

void Studio::scanFinishedVideo(const QString &file, const QString &exportId) {
    scanFinishedVideoInternal(file, exportId, nullptr);
}

void Studio::scanFinishedVideoInternal(const QString &file, const QString &exportId, const QString *expectedProjectId) {
    if (finishCancel) return;
    safe([&] {
        QString path;
        QJsonArray stills;
        QString pid;
        if (!expectedProjectId && exportId.isEmpty()) {
            path = localPath(file);
        } else {
            const auto record = resolveFinishedRecord(file, exportId, expectedProjectId);
            if (record.isEmpty()) {
                const auto requestId = newId();
                finishReviewStamp.clear();
                qualityResult = {{"status", "failed"}, {"reason", "record_changed"}, {"requestId", requestId},
                                 {"message", "导出记录已变化，请重选。"}};
                Diagnostics::record("finish.rejected", {{"kind", "quality"}, {"requestId", requestId},
                                    {"reason", "record_changed"}}, Diagnostics::Level::Warning);
                emit finishToolsChanged();
                return;
            }
            path = record.value("path").toString();
            pid = record.value("projectId").toString();
            const auto finished = QDateTime::fromString(
                record.value("finishedAt").toString(record.value("updatedAt").toString()), Qt::ISODateWithMs);
            // A file overwritten after export may have a different edit and different still shots.
            if (!finished.isValid() || QFileInfo(path).lastModified() <= finished.addSecs(2))
                stills = record["expectedStillRanges"].toArray();
        }
        const auto admissionStamp = SourceAudioCache::strongFileStamp(path);
        runFinishAnalysis(false, pid, [path, stills, exportId, strict = expectedProjectId != nullptr,
                                       admissionStamp](const auto &cancelled) {
            if (SourceAudioCache::strongFileStamp(path) != admissionStamp) return changedFinishedFile();
            auto result = FinishAnalysis::scan(path, stills, cancelled);
            if (result["status"] == "ready") {
                if (SourceAudioCache::strongFileStamp(path) != admissionStamp) return changedFinishedFile();
                result["_reviewStamp"] = admissionStamp;
                if (!exportId.isEmpty()) {
                    result["exportId"] = exportId;
                    result["recordPath"] = path;
                    result["_strictRecord"] = strict;
                }
            }
            return result;
        });
    });
}

bool Studio::cancelFinishRequest(const QString &requestId, const QString &workspaceId) {
    if (!finishCancel || requestId.isEmpty() || finishRequestId != requestId ||
        finishWorkspaceId != workspaceId || projectId() != workspaceId) return false;
    finishCancel->store(true);
    return true;
}

void Studio::releaseFinishRequest(const QString &requestId, const QString &workspaceId) {
    if (requestId.isEmpty()) return;
    if (finishRequestId == requestId && finishWorkspaceId == workspaceId) finishRequestId.clear();
    if (qualityResult.value("requestId") == requestId && finishReviewWorkspace == workspaceId)
        finishReviewStamp.clear();
}

void Studio::cancelFinishAnalysis() {
    if (finishCancel) finishCancel->store(true);
}
