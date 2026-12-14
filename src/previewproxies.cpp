#include "studio.h"
#include "core/diagnostics.h"
#include "media/mediaengine.h"
#include "media/proxycache.h"
#include <QElapsedTimer>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QTimer>
#include <QtConcurrent>
#include <algorithm>
#include <limits>

void Studio::saveProxyRecord(const QString &target) {
    const auto &task = previewProxies[target];
    db.put("readyPreviewProxies", target, {{"size", task.size}, {"modified", task.modified}, {"hasAudio", task.hasAudio}});
}

bool Studio::cachedProxy(const QString &source, const QString &target, int hasAudio, bool &adopted) {
    const QFileInfo file(target);
    auto existing = previewProxies.find(target);
    if (existing != previewProxies.end() && existing->state == "ready") {
        if (file.isFile() && file.size() == existing->size && file.lastModified().toMSecsSinceEpoch() == existing->modified)
            return true;
        previewProxies.erase(existing);
    }
    if (!file.isFile() || file.size() <= 0) return false;
    const auto saved = db.get("readyPreviewProxies", target);
    const auto modified = file.lastModified().toMSecsSinceEpoch();
    if (saved.isEmpty()) {
        if (hasAudio < 0 || !completeProxyContainer(target)) return false;
        adopted = true;
    } else {
        if (saved["size"].toInteger() != file.size() || saved["modified"].toInteger() != modified) return false;
        hasAudio = saved["hasAudio"].toInt(hasAudio);
    }
    previewProxies.insert(target, {source, "ready", {}, hasAudio, file.size(), modified});
    return true;
}

void Studio::scheduleProxy(const QString &source, const QString &target, bool persist) {
    if (previewProxies.contains(target) || shuttingDown) return;
    if (persist)
        db.put("pendingPreviewProxies", target, {{"source", source}, {"target", target}});
    previewProxies.insert(target, {source, "queued", {}});
    proxyQueue.enqueue(target);
    if (!proxyActive && proxyQueue.size() == 1)
        QTimer::singleShot(0, this, &Studio::pumpProxies);
}

void Studio::prepareProxies(QJsonObject &document, const QString &onlySource) {
    const bool active = &document == &current;
    const bool full = onlySource.isEmpty();
    const bool changedProject = active && proxyProject != document.value("id").toString();
    if (changedProject) {
        preferredProxy.clear();
        previewedProxySources.clear();
        proxyProject = document.value("id").toString();
    }
    QSet<QString> used;
    if (full) {
        for (const auto &entry : document.value("clips").toArray()) {
            const auto clip = entry.toObject();
            if (clip.value("track") == "video" && !clip.value("disabled").toBool())
                used.insert(clip.value("assetId").toString());
        }
        if (active) {
            proxyAssetRows.clear();
            proxyAssetTargets.clear();
            timelineProxyAssets = used;
            timelineProxyTargets.clear();
        }
    }
    auto assets = document.value("assets").toArray();
    const QList<int> matches = full ? QList<int>{} : proxyAssetRows.value(onlySource);
    QList<QPair<QString, QString>> pending;
    QSet<QString> pendingTargets;
    QStringList adopted, settled;
    int deferred = 0, ready = 0;
    for (int row = 0, count = full ? assets.size() : matches.size(); row < count; ++row) {
        const int i = full ? row : matches[row];
        auto asset = assets.at(i).toObject();
        if (asset.value("kind") != "video" || asset.value("alpha").toBool()) continue;
        const auto source = asset.value("path").toString();
        const auto assetId = asset.value("id").toString();
        if (active && full) proxyAssetRows[source].append(i);
        // Bin-only assets may be on an unplugged or sleeping drive. Opening a project
        // must not touch those paths until the user actually previews or places them.
        if (full && !used.contains(assetId) && !(active && previewedProxySources.contains(source))) {
            if (active) proxyAssetTargets.insert(assetId, {});
            asset.remove("proxyPath");
            asset.remove("proxyError");
            asset["proxyState"] = "deferred";
            assets[i] = asset;
            ++deferred;
            continue;
        }
        const bool available = QFileInfo(source).isFile();
        const QString target = available ? MediaEngine::proxyFilePath(source, directory + "/proxies") : QString{};
        if (active) {
            if (!full && !preferredProxy.isEmpty() && preferredProxy == proxyAssetTargets.value(assetId)) preferredProxy = target;
            proxyAssetTargets.insert(assetId, target);
            if (available && timelineProxyAssets.contains(assetId)) timelineProxyTargets.insert(target);
        }
        bool newlyAdopted = false;
        const QString state = previewProxies.value(target).state;
        if (available && (state.isEmpty() || state == "ready" || state == "queued")) {
            const bool hit = cachedProxy(source, target, asset.contains("hasAudio") ? int(asset["hasAudio"].toBool()) : -1, newlyAdopted);
            if (hit && state == "queued") {
                proxyQueue.removeOne(target);
                settled.append(target);
            }
        }
        if (newlyAdopted) adopted << target;
        const bool needed = full ? used.contains(assetId) : timelineProxyAssets.contains(assetId);
        if (available && (needed || (active && preferredProxy == target)) &&
            !previewProxies.contains(target) && !pendingTargets.contains(target)) {
            pendingTargets.insert(target);
            pending.append({source, target});
        }
        const auto task = previewProxies.value(target);
        asset.remove("proxyPath");
        asset.remove("proxyError");
        if (!available) {
            asset["proxyState"] = "failed";
            asset["proxyError"] = QStringLiteral("原片已移动，请重新关联");
        } else if (task.state == "ready") {
            asset["proxyState"] = "ready";
            asset["proxyPath"] = target;
            ++ready;
        } else if (task.state.isEmpty() && !pendingTargets.contains(target)) {
            asset["proxyState"] = "deferred";
            ++deferred;
        } else {
            asset["proxyState"] = task.state.isEmpty() ? QStringLiteral("queued") : task.state;
            if (!task.error.isEmpty()) asset["proxyError"] = task.error;
        }
        if (!asset.contains("hasAudio") && task.hasAudio >= 0)
            asset["hasAudio"] = bool(task.hasAudio);
        assets[i] = asset;
    }
    document.insert("assets", assets);
    if (!pending.isEmpty() || !adopted.isEmpty() || !settled.isEmpty())
        db.transaction([&] {
            for (const auto &target : settled) db.erase("pendingPreviewProxies", target);
            for (const auto &target : adopted) saveProxyRecord(target);
            for (const auto &[source, target] : pending) scheduleProxy(source, target);
        });
    if (changedProject || !pending.isEmpty() || !adopted.isEmpty())
        Diagnostics::record("media.proxies_prepared", {{"projectId", Diagnostics::id(document.value("id"))},
            {"cached", ready}, {"adopted", adopted.size()}, {"deferred", deferred}, {"scheduled", pending.size()}});
    if (active && proxyActive && activeProxyProject != proxyProject &&
        !timelineProxyTargets.contains(activeProxy) && preferredProxy != activeProxy) {
        // Keep interrupted work durable, but give the newly opened project its first proxy now.
        for (const auto &queued : std::as_const(proxyQueue)) {
            if (timelineProxyTargets.contains(queued) || preferredProxy == queued) {
                stopProxy->store(true);
                break;
            }
        }
    }
}

void Studio::notifyProxyChange(const QString &source, bool ready) {
    if (current.isEmpty() || !proxyAssetRows.contains(source)) return;
    if (!previewedProxySources.contains(source)) {
        const auto &rows = proxyAssetRows[source];
        const auto assets = current.value("assets").toArray();
        if (std::none_of(rows.cbegin(), rows.cend(), [&](int i) {
                return timelineProxyAssets.contains(assets.at(i).toObject().value("id").toString());
            })) return;
    }
    prepareProxies(current, source);
    publishProxyAssets(source);
    if (!ready || proxyTimelinePending || !timelineProxyTargets.contains(MediaEngine::proxyFilePath(source, directory + "/proxies"))) return;
    proxyTimelinePending = true;
    // Several small encodes can finish together. Rebuild once after the burst and only at rest.
    QTimer::singleShot(300, this, [this] {
        if (!proxyTimelinePending || media->playing() || media->scrubbing()) return;
        proxyTimelinePending = false;
        media->setTimeline(current, true, media->preparingTimeline());
    });
}

void Studio::pumpProxies() {
    if (proxyActive || proxyQueue.isEmpty() || shuttingDown) return;
    QString target;
    if (!current.isEmpty() && previewProxies.value(preferredProxy).state == "queued")
        target = preferredProxy;
    if (target.isEmpty() && !current.isEmpty()) {
        const auto at = media->positionMs();
        qint64 closest = std::numeric_limits<qint64>::max();
        for (const auto &entry : current.value("clips").toArray()) {
            const auto clip = entry.toObject();
            if (clip.value("track") != "video" || clip.value("disabled").toBool()) continue;
            const auto candidate = proxyAssetTargets.value(clip.value("assetId").toString());
            if (previewProxies.value(candidate).state != "queued") continue;
            const auto start = clip.value("startMs").toInteger();
            const auto end = start + clip.value("durationMs").toInteger();
            const auto distance = std::max<qint64>({0, start - at, at - end + 1});
            if (distance < closest) {
                target = candidate;
                closest = distance;
                if (!distance) break;
            }
        }
    }
    if (target.isEmpty()) target = proxyQueue.head();
    proxyQueue.removeOne(target);
    const QString source = previewProxies.value(target).source;
    proxyActive = true;
    activeProxy = target;
    activeProxyProject = timelineProxyTargets.contains(target) || preferredProxy == target ? scope() : QString{};
    stopProxy = std::make_shared<std::atomic_bool>(false);
    previewProxies[target].state = "encoding";
    notifyProxyChange(source, false);
    using Result = QPair<QString, int>;
    auto watcher = new QFutureWatcher<Result>(this);
    encodingState = {{"source", source}, {"percent", -1}};
    emit proxyEncodingChanged();
    connect(watcher, &QFutureWatcherBase::progressValueChanged, this, [this](int value) {
        encodingState["percent"] = value;
        emit proxyEncodingChanged();
    });
    QElapsedTimer elapsed;
    elapsed.start();
    const QString requestId = newId();
    Diagnostics::record("media.proxy_started", {{"requestId", requestId}, {"projectId", Diagnostics::id(activeProxyProject)},
                                              {"queueCount", proxyQueue.size()}});
    connect(watcher, &QFutureWatcherBase::finished, this, [this, watcher, source, target, elapsed, requestId] {
        const auto [error, hasAudio] = watcher->result();
        watcher->deleteLater();
        proxyActive = false;
        activeProxy.clear();
        encodingState.clear();
        emit proxyEncodingChanged();
        const bool interrupted = stopProxy->load() && !error.isEmpty();
        auto &task = previewProxies[target];
        if (interrupted) {
            task.state = "queued";
            proxyQueue.enqueue(target);
        } else {
            task.state = error.isEmpty() ? "ready" : "failed";
            task.error = error;
            task.hasAudio = hasAudio;
            if (error.isEmpty()) {
                const QFileInfo file(target);
                task.size = file.size();
                task.modified = file.lastModified().toMSecsSinceEpoch();
            }
            safe([&] {
                db.transaction([&] {
                    if (error.isEmpty()) saveProxyRecord(target);
                    db.erase("pendingPreviewProxies", target);
                });
            });
        }
        QString reason = interrupted ? QStringLiteral("project_switched") : error.isEmpty() ? QStringLiteral("ready") : Diagnostics::errorCode(error);
        if (error.startsWith(u"无法创建预览代理目录")) reason = "cache_directory_unavailable";
        if (error.startsWith(u"无法锁定预览代理文件")) reason = "cache_lock_unavailable";
        if (error.startsWith(u"原片已更新")) reason = "source_changed";
        const auto fields = QJsonObject{{"requestId", requestId}, {"elapsedMs", elapsed.elapsed()},
                                        {"queueCount", proxyQueue.size()}, {"reason", reason}};
        Diagnostics::record(interrupted ? "media.proxy_deferred" : error.isEmpty() ? "media.proxy_ready" : "media.proxy_failed",
                            fields, !interrupted && !error.isEmpty() ? Diagnostics::Level::Warning : Diagnostics::Level::Info);
        safe([&] { notifyProxyChange(source, error.isEmpty()); });
        QTimer::singleShot(0, this, &Studio::pumpProxies);
    });
    watcher->setFuture(QtConcurrent::run(&proxyPool, [source, target, dir = directory, stop = stopProxy](QPromise<Result> &promise) {
        promise.setProgressRange(0, 100);
        try {
#ifdef Q_OS_WIN
            // A moved or replaced source must not create a fresh target
            // as a side effect of a stale queue item. Keep the post-check.
            if (MediaEngine::proxyFilePath(source, dir + "/proxies") != target) {
                promise.addResult(qMakePair(QStringLiteral("原片已更新，正在重新匹配代理"), -1));
                return;
            }
#endif
            bool audio = false;
            const auto made = MediaEngine::makeProxy(source, dir + "/proxies", stop, &audio,
                [&](int percent) { promise.setProgressValue(percent); });
            if (made != target || MediaEngine::proxyFilePath(source, dir + "/proxies") != target)
                promise.addResult(qMakePair(QStringLiteral("原片已更新，正在重新匹配代理"), -1));
            else
                promise.addResult(qMakePair(QString{}, int(audio)));
        } catch (const std::exception &error) {
            promise.addResult(qMakePair(QString::fromUtf8(error.what()), -1));
        }
    }));
}

void Studio::restoreProxyQueue() {
#ifdef Q_OS_WIN
    // Durable keys are part of the recovery proof. Finish the cursor before
    // any writes. Do not enqueue in memory until the transaction commits.
    if (!db.count("pendingPreviewProxies")) return;
    QList<QPair<QString, QString>> pending;
    int obsolete = 0, withheld = 0;
    const auto cache = directory + "/proxies";
    db.transaction([&] {
        QList<QString> retire;
        db.visitNewest("pendingPreviewProxies", [&](const QString &key, const QJsonObject &job) {
            if (key.isEmpty() || job.value("target") != key) {
                ++withheld;
                return true;
            }
            const auto version = WindowsPreviewCache::generation(cache, key);
            if (version == WindowsPreviewCache::Generation::Unknown) {
                ++withheld;
                return true;
            }
            if (version == WindowsPreviewCache::Generation::Retired) {
                // Superseded queue work only. Do not decode, re-key, remove
                // old media, or grant a new source read during migration.
                retire.append(key);
                return true;
            }
            const auto source = job.value("source").toString();
            if (source.isEmpty() || previewProxies.value(key).state == "ready")
                retire.append(key);
            else if (!previewProxies.contains(key))
                pending.append({source, key});
            return true;
        });
        for (const auto &key : retire) db.erase("pendingPreviewProxies", key);
        obsolete = int(retire.size());
    });
    for (auto it = pending.crbegin(); it != pending.crend(); ++it)
        scheduleProxy(it->first, it->second, false);
    Diagnostics::record("media.proxy_queue_restored", {{"restored", int(pending.size())},
                                                        {"obsolete", obsolete}, {"withheld", withheld}});
#else
    const auto entries = db.list("pendingPreviewProxies");
    if (entries.isEmpty()) return;
    int restored = 0, obsolete = 0;
    db.transaction([&] {
        for (const auto entry : entries) {
            const auto job = entry.toObject();
            const auto source = job.value("source").toString(), oldTarget = job.value("target").toString();
            // Restoring an old queue must not stat every disconnected drive on the UI
            // thread. The worker resolves the current source identity as each item starts.
            if (oldTarget.isEmpty() || source.isEmpty() || previewProxies.value(oldTarget).state == "ready") {
                db.erase("pendingPreviewProxies", oldTarget);
                ++obsolete;
            } else if (!previewProxies.contains(oldTarget)) {
                scheduleProxy(source, oldTarget, false);
                ++restored;
            }
        }
    });
    Diagnostics::record("media.proxy_queue_restored", {{"restored", restored}, {"obsolete", obsolete}});
#endif
}

void Studio::prioritizeProxy(const QString &assetId, bool retry) {
    safe([&] {
        if (!proxyAssetTargets.contains(assetId) || current.isEmpty()) return;
        const auto source = assetById(assetId).value("path").toString();
        previewedProxySources.insert(source);
        const auto target = QFileInfo(source).isFile() ? MediaEngine::proxyFilePath(source, directory + "/proxies") : QString{};
        const auto oldTarget = proxyAssetTargets.value(assetId);
        if (!target.isEmpty() && target == oldTarget) {
            const auto state = previewProxies.value(target).state;
            bool adopted = false;
            if (state == "ready" && cachedProxy(source, target, -1, adopted)) return;
            if (state == "encoding" || (state == "failed" && !retry)) return;
            if (state == "failed") previewProxies.remove(target);
            if (state == "queued" && preferredProxy == target) return;
        }
        preferredProxy = target;
        notifyProxyChange(source, false);
    });
}

void Studio::requestPreviewProxy(const QString &assetId) { prioritizeProxy(assetId, false); }
void Studio::retryProxy(const QString &assetId) { prioritizeProxy(assetId, true); }
