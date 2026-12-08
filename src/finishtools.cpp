#include "studio.h"
#include "common.h"
#include "core/diagnostics.h"
#include "media/finishanalysis.h"
#include <QFutureWatcher>
#include <QtConcurrentRun>

void Studio::runFinishAnalysis(bool portrait, const QString &projectId,
                               std::function<QJsonObject(const std::function<bool()> &)> operation) {
    if (finishCancel) return;
    const auto token = std::make_shared<std::atomic_bool>(false);
    finishCancel = token;
    auto &report = portrait ? portraitResult : qualityResult;
    report = QJsonObject{{"status", "running"}, {"projectId", projectId}};
    const auto kind = portrait ? QStringLiteral("portrait") : QStringLiteral("quality");
    const auto requestId = newId();
    Diagnostics::record("finish.started",
                        {{"kind", kind}, {"requestId", requestId}, {"projectId", Diagnostics::id(projectId)}});
    emit finishToolsChanged();
    auto watcher = new QFutureWatcher<QJsonObject>(this);
    connect(watcher, &QFutureWatcherBase::finished, this, [this, watcher, token, portrait, projectId, kind, requestId] {
        auto result = watcher->result();
        watcher->deleteLater();
        finishCancel.reset();
        if (token->load())
            result = {{"status", "cancelled"}, {"reason", "cancelled"}, {"message", "已取消，可以重新分析。"}};
        result["projectId"] = projectId;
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

void Studio::scanFinishedVideo(const QString &file, const QString &exportId) {
    safe([&] {
        QString path = localPath(file);
        QJsonArray stills;
        QString pid;
        if (!exportId.isEmpty()) {
            auto record = db.get("exports", exportId);
            if (record.isEmpty()) record = db.get("jobs", exportId);
            if (record["status"] == "completed") {
                path = record.value("path").toString(record.value("outputPath").toString());
                const auto finished = QDateTime::fromString(
                    record.value("finishedAt").toString(record.value("updatedAt").toString()), Qt::ISODateWithMs);
                // A file overwritten after export may have a different edit and different still shots.
                if (!finished.isValid() || QFileInfo(path).lastModified() <= finished.addSecs(2))
                    stills = record["expectedStillRanges"].toArray();
                pid = record["projectId"].toString();
            } else path.clear();
        }
        runFinishAnalysis(false, pid, [path, stills](const auto &cancelled) {
            return FinishAnalysis::scan(path, stills, cancelled);
        });
    });
}

void Studio::cancelFinishAnalysis() {
    if (finishCancel) finishCancel->store(true);
}
