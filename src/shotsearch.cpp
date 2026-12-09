#include "studio.h"
#include "common.h"
#include "core/analysisinput.h"
#include "core/diagnostics.h"
#include "core/sourceanalysis.h"
#include "media/shotanalysis.h"
#include <QCryptographicHash>
#include <QFutureWatcher>
#include <QtConcurrentRun>

void Studio::requestShotSearch(const QString &query, bool wholeSource) {
    const auto pid = current["id"].toString();
    const auto request = ++shotRequest;
    if (shotProject != pid) {
        cancelShotIndex();
        shotState = {};
    }
    shotResults.clear();
    shotState["rows"] = QVariantList{};
    shotState["total"] = 0;
    shotState["searchError"] = QString{};
    shotProject = pid;
    shotWholeSource = wholeSource;
    shotQuery = query.left(240).trimmed();
    shotState["searching"] = !pid.isEmpty();
    emit shotSearchChanged();
    if (pid.isEmpty()) return;

    auto *watch = new QFutureWatcher<QJsonObject>(this);
    connect(watch, &QFutureWatcherBase::finished, this, [this, watch, request, pid] {
        watch->deleteLater();
        if (request != shotRequest || pid != current["id"]) return;
        const auto data = watch->result();
        shotState["searching"] = false;
        shotDocumentRevision = data["revision"].toInteger();
        const bool failed = data.contains("error");
        if (failed) shotState["searchError"] = QStringLiteral("无法读取项目素材索引，请重新搜索。");
        QVariantList rows;
        for (const auto &v : data["rows"].toArray()) {
            const auto row = v.toObject();
            shotResults.insert(row["id"].toString(), row);
            rows.append(without(row, {"path", "signature"}).toVariantMap());
        }
        shotState["rows"] = rows;
        shotState["total"] = data["total"].toInt();
        shotState["assets"] = data["assets"].toArray().toVariantList();
        QJsonObject fields{{"projectId", Diagnostics::id(pid)}, {"results", data["total"].toInt()},
                           {"sources", data["assets"].toArray().size()}};
        if (failed) fields["reason"] = "index_read_failed";
        Diagnostics::record("shot.search_finished", fields, failed ? Diagnostics::Level::Warning : Diagnostics::Level::Info);
        emit shotSearchChanged();
    });
    watch->setFuture(QtConcurrent::run([dir = directory, pid, text = shotQuery, wholeSource] {
        try { return ShotAnalysis::search(dir, pid, text, wholeSource); }
        catch (const std::exception &) { return QJsonObject{{"error", "index_read_failed"}}; }
    }));
}

QJsonObject Studio::checkedShot(const QString &resultId) {
    const auto shot = shotResults.value(resultId);
    const auto pid = current["id"].toString();
    const auto assets = current["assets"].toArray();
    const auto id = shot["assetId"].toString();
    const int i = indexOfId(assets, id);
    QString reason, message;
    if (shot.isEmpty() || pid.isEmpty() || pid != shotProject || i < 0 || current["revision"].toInteger() != shotDocumentRevision) {
        reason = "stale_result";
        message = "项目已变化，请重新搜索镜头";
    } else {
        const auto asset = assets.at(i).toObject();
        const auto path = asset["path"].toString();
        if (asset["kind"] != "video" || path != shot["path"] || !QFileInfo(path).isReadable() ||
            analysisFileSignature(path) != shot["signature"].toString()) {
            reason = "source_changed";
            message = "原片已移动或替换，请重新关联素材并更新索引";
        } else {
            const auto from = shot["inMs"].toInteger(), end = shot["outMs"].toInteger();
            for (const auto &value : ShotAnalysis::sourceRanges(current, shotWholeSource)[id].toArray()) {
                const auto r = value.toObject();
                if (from >= 0 && end > from && end <= asset["durationMs"].toInteger() &&
                    from >= r["startMs"].toInteger() && end <= r["endMs"].toInteger()) return asset;
            }
            reason = "source_range_changed";
            message = "镜头的源区间已变化，请重新搜索";
        }
    }
    Diagnostics::record("shot.action_rejected", {{"projectId", Diagnostics::id(pid)}, {"assetId", Diagnostics::id(id)},
                                                 {"reason", reason}}, Diagnostics::Level::Warning);
    failure(message);
    return {};
}

QVariantMap Studio::shotPreviewAsset(const QString &resultId) {
    const auto asset = checkedShot(resultId);
    if (asset.isEmpty()) return {};
    const auto shot = shotResults.value(resultId);
    Diagnostics::record("shot.preview_resolved", {{"projectId", Diagnostics::id(shotProject)},
        {"assetId", Diagnostics::id(asset["id"])}, {"inMs", shot["inMs"]}, {"outMs", shot["outMs"]}});
    // Keep playback on the original file even if preview proxies were built earlier.
    return without(asset, {"proxyPath", "thumbnail", "filmstrip", "waveform"}).toVariantMap();
}

bool Studio::appendSearchShot(const QString &resultId) {
    bool saved = false;
    safe([&] {
        guardManual();
        const auto asset = checkedShot(resultId);
        if (asset.isEmpty()) return;
        const auto hit = shotResults.value(resultId);
        const auto start = hit["inMs"].toInteger(), end = hit["outMs"].toInteger();
        saved = edit(shotProject, "addClip", {{"assetId", asset["id"]}, {"track", "video"}, {"inMs", start},
                                              {"durationMs", end - start}});
    });
    return saved;
}

void Studio::endShotIndex(const QString &key, const QString &reason, const QString &message, int scenes, int frames) {
    if (key != shotIndexKey || key.isEmpty()) return;
    QJsonObject fields{{"requestId", Diagnostics::id(key)}, {"projectId", Diagnostics::id(shotProject)},
                       {"status", reason.isEmpty() ? "completed" : reason == "cancelled" ? "cancelled" : "failed"}};
    if (!reason.isEmpty()) fields["reason"] = reason;
    if (scenes > 0) fields["scenes"] = scenes;
    if (frames > 0) fields["observations"] = frames;
    Diagnostics::record("shot.index_finished", fields, reason.isEmpty() || reason == "cancelled"
                        ? Diagnostics::Level::Info : Diagnostics::Level::Warning);
    shotIndexKey.clear();
    shotCancel.reset();
    shotState["indexing"] = false;
    shotState["indexMessage"] = message;
    emit shotSearchChanged();
}

void Studio::cancelShotIndex() {
    if (shotIndexKey.isEmpty()) return;
    if (shotCancel) shotCancel->store(true);
    if (auto worker = workers.value(shotIndexKey)) worker->kill();
    endShotIndex(shotIndexKey, "cancelled", "已停止建立索引");
}

void Studio::indexShotAsset(const QString &assetId) {
    if (!shotIndexKey.isEmpty()) return;
    const auto pid = current["id"].toString();
    shotIndexKey = newId();
    const auto key = shotIndexKey;
    const auto assets = current["assets"].toArray();
    const int i = indexOfId(assets, assetId);
    const auto asset = i < 0 ? QJsonObject{} : assets.at(i).toObject();
    const auto path = asset["path"].toString();
    const auto signature = analysisFileSignature(path);
    const QFileInfo file(path);
    const bool wholeSource = shotWholeSource;
    const auto ranges = ShotAnalysis::sourceRanges(current, wholeSource)[assetId].toArray();
    if (pid.isEmpty() || pid != shotProject || assetId.isEmpty() || asset["kind"] != "video" || ranges.isEmpty() ||
        !file.isAbsolute() || !file.isReadable() || signature.isEmpty()) {
        endShotIndex(key, "source_unavailable", "原片或可搜索区间已失效，请检查素材后重试");
        return;
    }
    const auto cacheKey = QFileInfo(path).canonicalFilePath() + "|shot-search-v1|" +
        QString::fromUtf8(QJsonDocument(ranges).toJson(QJsonDocument::Compact));
    const auto ref = QString::fromLatin1(QCryptographicHash::hash((cacheKey + "|" + signature).toUtf8(),
                                                                QCryptographicHash::Sha256).toHex());
    try {
        if (db.get(SourceAnalysis::pathSpace, cacheKey)["ref"] == ref &&
            !db.get(SourceAnalysis::dataSpace, ref)["segments"].toArray().isEmpty()) {
            endShotIndex(key, {}, "本机索引已是最新");
            requestShotSearch(shotQuery, shotWholeSource);
            return;
        }
    } catch (const std::exception &) {
        endShotIndex(key, "index_read_failed", "无法读取本机索引，请检查资料库");
        return;
    }
    shotCancel = std::make_shared<std::atomic_bool>(false);
    auto watch = new QFutureWatcher<QJsonObject>(this);
    connect(watch, &QObject::destroyed, [cancel = shotCancel] { cancel->store(true); });
    shotState["indexing"] = true;
    shotState["indexMessage"] = QStringLiteral("正在本机检测镜头切换…");
    Diagnostics::record("shot.index_started", {{"requestId", Diagnostics::id(key)}, {"projectId", Diagnostics::id(pid)},
                                               {"assetId", Diagnostics::id(assetId)}, {"ranges", ranges.size()}});
    emit shotSearchChanged();
    auto sourceValid = [this, pid, assetId, path, signature, ranges, wholeSource] {
        if (current["id"] != pid || signature != analysisFileSignature(path)) return false;
        const auto all = current["assets"].toArray();
        const int idx = indexOfId(all, assetId);
        return idx >= 0 && all.at(idx).toObject()["path"] == path &&
               ShotAnalysis::sourceRanges(current, wholeSource)[assetId].toArray() == ranges;
    };
    connect(watch, &QFutureWatcherBase::finished, this,
            [this, watch, key, pid, asset, path, cacheKey, ref, signature, sourceValid] {
        watch->deleteLater();
        if (key != shotIndexKey) return;
        if (!sourceValid()) {
            endShotIndex(key, "source_changed", "项目或原片区间已变化，请重新建立索引");
            return;
        }
        const auto scenes = watch->result();
        const auto selected = scenes["ranges"].toArray();
        if (selected.isEmpty()) {
            const auto reason = scenes["error"].toString("no_scenes");
            const auto message = reason == "ffmpeg_missing" ? "安装包缺少 FFmpeg，无法检测镜头" :
                reason == "scene_scan_limit" ? "素材较长，请先在时间线上选取一段后再建立索引" :
                                               "无法读取原片画面，请检查素材格式和读取权限";
            endShotIndex(key, reason, message);
            return;
        }
        const auto policy = analysisSampling(selected, qMax(asset["width"].toInt(), asset["height"].toInt()),
                                             QThread::idealThreadCount(), 0);
        const auto samples = policy["samples"].toArray();
        QJsonObject request{{"op", "analyze"}, {"path", path}, {"assetKind", "video"}, {"durationMs", asset["durationMs"]},
                            {"sourceRanges", selected}, {"sampling", policy}, {"sourceKey", ref},
                            {"connection", QJsonObject{{"kind", "local"}, {"vision", false}}},
                            {"progressToken", key}, {"cacheDir", SourceAnalysis::cacheDirectory(directory)}};
        shotState["indexMessage"] = QStringLiteral("检测到 %1 个镜头，正在本机识别 %2 帧画面和文字…")
            .arg(scenes["totalScenes"].toInt()).arg(samples.size());
        emit shotSearchChanged();
        launchWorker(key, request, [this, key, pid, sourceValid, cacheKey, ref, signature, samples,
                                    sceneCount = scenes["totalScenes"].toInt()](QJsonObject reply, QString error) {
            if (key != shotIndexKey) return;
            if (!sourceValid()) {
                endShotIndex(key, "source_changed", "项目或原片区间已变化，请重新建立索引");
                return;
            }
            const auto data = reply["analysis"].toObject();
            const auto segments = data["segments"].toArray();
            if (!error.isEmpty() || segments.isEmpty()) {
                endShotIndex(key, "observation_failed", "本机画面和文字识别失败，请检查随包分析工具后重试");
                return;
            }
            int observed = 0;
            QJsonArray valid;
            for (const auto &v : segments) {
                const auto s = v.toObject();
                const auto sample = s["sampleMs"].toInteger(-1);
                const auto from = s["startMs"].toInteger(-1), to = s["endMs"].toInteger(-1);
                if (s["description"].toString().trimmed().isEmpty() && s["ocr"].toArray().isEmpty()) continue;
                if (sample < from || sample >= to) continue;
                for (const auto &w : samples) {
                    const auto requested = w.toObject();
                    if (requested["startMs"] == from && requested["endMs"] == to) {
                        valid.append(s); ++observed; break;
                    }
                }
            }
            if (!observed) {
                endShotIndex(key, "no_evidence", "本机识别没有返回带有效时间码的画面或文字");
                return;
            }
            try {
                auto record = data;
                record["segments"] = valid;
                db.transaction([&] {
                    db.put(SourceAnalysis::dataSpace, ref, record);
                    db.put(SourceAnalysis::pathSpace, cacheKey, {{"ref", ref}, {"signature", signature}});
                });
            } catch (const std::exception &) {
                endShotIndex(key, "index_write_failed", "无法保存本机索引，请检查资料库写入权限");
                return;
            }
            endShotIndex(key, {}, QStringLiteral("检测到 %1 个镜头，已保存 %2 帧画面和文字索引。")
                         .arg(sceneCount).arg(observed), sceneCount, observed);
            if (pid == current["id"]) requestShotSearch(shotQuery, shotWholeSource);
        });
    });
    watch->setFuture(QtConcurrent::run([path, ranges, cancel = shotCancel] {
        return ShotAnalysis::detectScenes(path, ranges, cancel);
    }));
}
