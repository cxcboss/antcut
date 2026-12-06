#include "studio.h"
#include "media/mediaengine.h"
#include <QFileInfo>
#include <QFutureWatcher>
#include <QTimer>
#include <QtConcurrent>
#include <algorithm>

void Studio::scheduleProxy(const QString &source, const QString &target) {
    if (previewProxies.contains(target) || shuttingDown)
        return;
    previewProxies.insert(target, {source, "queued", {}});
    proxyQueue.enqueue(target);
    db.put("pendingPreviewProxies", target, {{"source", source}, {"target", target}});
    if (!proxyActive && proxyQueue.size() == 1)
        QTimer::singleShot(0, this, &Studio::pumpProxies);
}

void Studio::prepareProxies(QJsonObject &document, const QString &onlySource) {
    auto assets = document.value("assets").toArray();
    QList<QPair<QString, QString>> pending;
    QSet<QString> pendingTargets;
    bool changed = false;
    for (int i = 0; i < assets.size(); ++i) {
        auto asset = assets.at(i).toObject();
        if (asset.value("kind") != "video" || asset.value("alpha").toBool())
            continue;
        const QString source = asset.value("path").toString();
        if (!onlySource.isEmpty() && source != onlySource) continue;
        const bool available = QFileInfo::exists(source);
        const QString target = MediaEngine::proxyFilePath(source, directory + "/proxies");
        if (previewProxies.value(target).state == "ready" && !QFileInfo::exists(target))
            previewProxies.remove(target);
        if (available && !previewProxies.contains(target) && !pendingTargets.contains(target)) {
            pendingTargets.insert(target);
            pending.append({source, target});
        }
        const auto &task = previewProxies.value(target);
        // Derived metadata stays outside the saved edit history and never changes a human undo step.
        asset.remove("proxyPath");
        asset.remove("proxyError");
        asset["proxyState"] = !available ? QStringLiteral("failed")
            : pendingTargets.contains(target) ? QStringLiteral("queued") : task.state;
        if (task.state == "ready")
            asset["proxyPath"] = target;
        if (!asset.contains("hasAudio") && task.hasAudio >= 0)
            asset["hasAudio"] = bool(task.hasAudio);
        if (!available || !task.error.isEmpty())
            asset["proxyError"] = available ? task.error : QStringLiteral("原片已移动，请重新关联");
        assets[i] = asset;
        changed = true;
    }
    if (changed)
        document.insert("assets", assets);
    if (!pending.isEmpty())
        db.transaction([&] {
            for (const auto &[source, target] : pending) scheduleProxy(source, target);
        });
}

void Studio::notifyProxyChange(const QString &source, bool ready) {
    for (const auto &entry : current.value("assets").toArray()) {
        if (entry.toObject().value("path") != source)
            continue;
        const auto assetId = entry.toObject().value("id");
        prepareProxies(current, source);
        const auto clips = current["clips"].toArray();
        const bool usedOnTimeline = std::any_of(clips.begin(), clips.end(), [&](const auto &value) {
            const auto clip = value.toObject();
            return clip["assetId"] == assetId && !clip["disabled"].toBool();
        });
        if (ready && usedOnTimeline) {
            if (media->playing() || media->scrubbing())
                proxyTimelinePending = true;
            else
                media->setTimeline(current, true);
        }
        emit projectChanged();
        break;
    }
}

void Studio::pumpProxies() {
    if (proxyActive || proxyQueue.isEmpty() || shuttingDown)
        return;
    proxyActive = true;
    const QString target = proxyQueue.dequeue();
    const QString source = previewProxies.value(target).source;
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
    connect(watcher, &QFutureWatcherBase::finished, this, [this, watcher, source, target] {
        const auto [error, hasAudio] = watcher->result();
        watcher->deleteLater();
        proxyActive = false;
        encodingState.clear();
        emit proxyEncodingChanged();
        previewProxies[target].state = error.isEmpty() ? "ready" : "failed";
        previewProxies[target].error = error;
        previewProxies[target].hasAudio = hasAudio;
        db.erase("pendingPreviewProxies", target);
        notifyProxyChange(source, error.isEmpty());
        QTimer::singleShot(0, this, &Studio::pumpProxies);
    });
    watcher->setFuture(QtConcurrent::run(&proxyPool, [source, target, dir = directory, stop = stopProxy](QPromise<Result> &promise) {
        promise.setProgressRange(0, 100);
        try {
            bool audio = false;
            const auto made = MediaEngine::makeProxy(source, dir + "/proxies", stop, &audio,
                [&](int percent) { promise.setProgressValue(percent); });
            if (made != target)
                promise.addResult(qMakePair(QStringLiteral("原片已更新，正在重新匹配代理"), -1));
            else
                promise.addResult(qMakePair(QString{}, int(audio)));
        } catch (const std::exception &error) {
            promise.addResult(qMakePair(QString::fromUtf8(error.what()), -1));
        }
    }));
}

void Studio::restoreProxyQueue() {
    for (const auto entry : db.list("pendingPreviewProxies")) {
        const auto job = entry.toObject();
        const QString source = job.value("source").toString();
        const QString oldTarget = job.value("target").toString();
        const QString target = MediaEngine::proxyFilePath(source, directory + "/proxies");
        if (!QFileInfo::exists(source) || target != oldTarget)
            db.erase("pendingPreviewProxies", oldTarget);
        if (QFileInfo::exists(source))
            scheduleProxy(source, target);
    }
}

void Studio::retryProxy(const QString &assetId) {
    safe([&] {
        for (const auto entry : current.value("assets").toArray()) {
            const auto asset = entry.toObject();
            if (asset.value("id") != assetId || asset.value("kind") != "video")
                continue;
            const QString source = asset.value("path").toString();
            const QString target = MediaEngine::proxyFilePath(source, directory + "/proxies");
            if (previewProxies.value(target).state == "failed")
                previewProxies.remove(target);
            notifyProxyChange(source, false);
            break;
        }
    });
}
