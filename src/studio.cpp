#include "studio.h"
#include "audiocatalog.h"
#include "core/diagnostics.h"
#include "core/transitions.h"
#include "editorskills.h"
#include "platform/motion.h"
#include "common.h"
#include "core/edits.h"
#include "core/files.h"
#include "media/mediaengine.h"
#include <QCoreApplication>
#include <QDesktopServices>
#include <QElapsedTimer>
#include <QFile>
#include <QFutureWatcher>
#include <QSaveFile>
#include <QStandardPaths>
#include <QStringDecoder>
#include <QTimer>
#include <QtConcurrent>
#include <algorithm>
#include <limits>

namespace {
QVariantList newest(QJsonArray arr, const QString &field) {
    QVariantList v = arr.toVariantList();
    std::stable_sort(v.begin(), v.end(), [&](const QVariant &a, const QVariant &b) {
        return a.toMap().value(field).toString() > b.toMap().value(field).toString();
    });
    return v;
}
bool timelineAssetKind(const QString &kind) {
    return kind == "video" || kind == "image" || kind == "audio" || kind == "subtitle" || kind == "text";
}
QJsonArray dropSubtitleCues(const QString &path, const QString &kind) {
    if (kind == "subtitle") {
        const auto cues = readSubtitles(path);
        require(!cues.isEmpty(), "字幕文件没有可用的时间码和文字");
        return cues;
    }
    QFile file(path);
    require(file.open(QIODevice::ReadOnly), "无法打开文本素材");
    constexpr qint64 maxBytes = 64 * 1024;
    const auto bytes = file.read(maxBytes + 1);
    require(bytes.size() <= maxBytes, "文本素材超过 64 KB");
    QStringDecoder utf8(QStringDecoder::Utf8);
    auto text = QString(utf8(bytes)).trimmed().replace("\r\n", "\n").replace('\r', '\n');
    require(!utf8.hasError() && !text.contains(QChar::Null) && !text.startsWith(QStringLiteral("{\\rtf")),
            "请选择 UTF-8 纯文本或支持的字幕文件");
    require(!text.isEmpty(), "文本素材为空");
    static const QRegularExpression blankLines(QStringLiteral("\\n[ \\t]*\\n+"));
    QJsonArray cues;
    for (const auto &paragraph : text.split(blankLines, Qt::SkipEmptyParts)) {
        const auto cleaned = paragraph.trimmed();
        if (!cleaned.isEmpty()) cues.append(QJsonObject{{"text", cleaned}});
    }
    require(cues.size() <= 300, "文本素材段落超过 300 段");
    return cues;
}
} // namespace
Studio::Studio(const QString &path, MediaEngine *m, QObject *parent)
    : QObject(parent), directory(path), db(path), media(m) {
    observeReducedMotion(this, [this](bool value) {
        if (value == reducedMotion) return;
        reducedMotion = value;
        emit reduceMotionChanged();
    });
    jobProgressTimer.setSingleShot(true);
    jobProgressTimer.setInterval(80);
    connect(&jobProgressTimer, &QTimer::timeout, this, &Studio::jobsChanged);
    connect(this, &Studio::jobsChanged, this, [this] {
        jobProgressTimer.stop();
        projectJobStateView.reset();
        const auto value = busy();
        if (value != lastBusy) {
            lastBusy = value;
            emit busyChanged();
        }
    });
    connect(this, &Studio::libraryChanged, this, [this] {
        projectHeadsView.reset();
        folderView.reset();
        projectJobStateView.reset();
    });
    draftWriteTimer.setSingleShot(true);
    draftWriteTimer.setInterval(350);
    connect(&draftWriteTimer, &QTimer::timeout, this, [this] { safe([&] { flushDrafts(); }); });
    prefs = db.get("app", "preferences");
    projectOrdering = db.get("app", "projectOrdering");
    media->setPreviewLimit(previewQuality() == "480" ? 854 : previewQuality() == "original" ? 0 : 1280);
    if (db.count("jobHeads") != db.count("jobs"))
        for (auto value : db.list("jobs")) {
            auto j = value.toObject();
            db.put("jobHeads", j["id"].toString(), jobSummary(j));
        }
    if (!prefs.contains("activeConnectionId"))
        prefs["activeConnectionId"] = "local";
    if (!prefs.contains("managerConnectionId"))
        prefs["managerConnectionId"] = prefs["activeConnectionId"];
    if (!prefs.contains("activeStyleId"))
        prefs["activeStyleId"] = "plain";
    if (!prefs.contains("autoMemory"))
        prefs["autoMemory"] = true;
    if (db.get("connections", "local").isEmpty())
        db.put("connections", "local",
               {{"id", "local"},
#ifdef Q_OS_WIN
                {"name", "本机剪辑与配音"},
                {"kind", "local"},
                {"model", "本机剪辑指令 · Windows 系统语音"},
#else
                {"name", "本机分析与配音"},
                {"kind", "local"},
                {"model", "Apple Vision · 本机配音"},
#endif
                {"builtIn", true}});
#ifndef Q_OS_WIN
    else {
        auto local = db.get("connections", "local");
        if (local["model"] == "Apple Vision · 系统语音") {
            local["model"] = "Apple Vision · 本机配音";
            db.put("connections", "local", local);
        }
    }
#endif
    if (db.get("connections", "codex-official").isEmpty())
        db.put("connections", "codex-official",
               {{"id", "codex-official"}, {"name", "Codex"}, {"kind", "codex"}, {"builtIn", true}});
    initializeVoices();
    initializeAudioLibrary();
    initializeBuiltInStyles();
    initializeLearnedVoices();
    proxyPool.setMaxThreadCount(1);
    proxyPool.setThreadPriority(QThread::LowPriority);
    proxyPool.setServiceLevel(QThread::QualityOfService::Eco);
    auto refreshProxyTimeline = [this] {
        if (!media->playing() && !media->scrubbing() && proxyTimelinePending) {
            proxyTimelinePending = false;
            media->setTimeline(current, true, media->preparingTimeline());
        }
    };
    connect(media, &MediaEngine::playingChanged, this, refreshProxyTimeline, Qt::QueuedConnection);
    connect(media, &MediaEngine::scrubbingChanged, this, refreshProxyTimeline, Qt::QueuedConnection);
    connect(media, &MediaEngine::mediaError, this, [this](const QString &s) {
        if (!s.isEmpty() && !current.isEmpty()) {
            Diagnostics::record("media.preview_failed", {{"projectId", Diagnostics::id(current.value("id"))},
                                {"reason", Diagnostics::errorCode(s)}}, Diagnostics::Level::Warning);
            failure(s);
        }
    });
    connect(media, &MediaEngine::exportFinished, this, &Studio::finishManualExport);
    connect(media, &MediaEngine::exportChanged, this, &Studio::exportsChanged);
    connect(this, &Studio::jobsChanged, this, &Studio::exportsChanged);
    QDir().mkpath(directory + "/generated");
    QDir().mkpath(directory + "/analysis");
    lastBusy = busy();
}
Studio::~Studio() {
    appShutdown->store(true);
    shuttingDown = true;
    safe([&] { flushDrafts(); });
    delete audioCatalog;
    stopProxy->store(true);
    for (auto p : findChildren<QProcess *>(QString(), Qt::FindDirectChildrenOnly)) {
        p->disconnect(this);
        if (p->state() != QProcess::NotRunning) {
            p->terminate();
            if (!p->waitForFinished(350)) {
                p->kill();
                p->waitForFinished(1500);
            }
        }
    }
    for (auto r : std::as_const(renderers))
        if (r) {
            r->disconnect(this);
            r->cancelExport();
        }
}
QString Studio::scope() const {
    return current["id"].toString("home");
}
QVariantList Studio::projects() const {
    if (!projectHeadsView) projectHeadsView = newest(db.list("projects"), "updatedAt");
    return *projectHeadsView;
}
QVariantList Studio::folders() const {
    if (!folderView) folderView = db.list("folders").toVariantList();
    return *folderView;
}
QString Studio::projectSortMode() const {
    return projectOrdering["mode"].toString("modified");
}
QStringList Studio::manualProjectOrder() const {
    QStringList ids;
    for (const auto &value : projectOrdering["ids"].toArray())
        ids.append(value.toString());
    return ids;
}
QStringList Studio::completeManualProjectOrder(QVariantList projectHeads) const {
    const auto saved = manualProjectOrder();
    if (saved.isEmpty() && projectSortMode() == "name")
        std::stable_sort(projectHeads.begin(), projectHeads.end(), [](const QVariant &a, const QVariant &b) {
            return QString::localeAwareCompare(a.toMap()["name"].toString(), b.toMap()["name"].toString()) < 0;
        });
    QSet<QString> remaining;
    for (const auto &head : projectHeads)
        remaining.insert(head.toMap()["id"].toString());
    QStringList order;
    for (const auto &id : saved)
        if (remaining.remove(id))
            order.append(id);
    for (const auto &head : projectHeads) {
        const auto id = head.toMap()["id"].toString();
        if (remaining.remove(id))
            order.append(id);
    }
    return order;
}
void Studio::saveProjectOrdering(const QString &mode, const QStringList &ids) {
    const QJsonObject next{{"mode", mode}, {"ids", QJsonArray::fromStringList(ids)}};
    if (next == projectOrdering)
        return;
    db.transaction([&] { db.put("app", "projectOrdering", next); });
    projectOrdering = next;
    emit projectOrderingChanged();
}
void Studio::reorderProjects(const QJsonArray &ids) {
    const auto projectHeads = projects();
    require(ids.size() >= 2 && ids.size() <= projectHeads.size(), "没有可调整的项目顺序");
    QSet<QString> active, reordered;
    for (const auto &head : projectHeads) {
        const auto project = head.toMap();
        if (project["trashedAt"].toString().isEmpty())
            active.insert(project["id"].toString());
    }
    for (const auto &value : ids) {
        const auto id = value.toString();
        require(active.contains(id) && !reordered.contains(id), "项目列表已变更，请重新排序");
        reordered.insert(id);
    }
    auto order = completeManualProjectOrder(projectHeads);
    // Keep projects hidden by search, folder, favorites, or trash in their existing slots.
    qsizetype visible = 0;
    for (auto &id : order)
        if (reordered.contains(id))
            id = ids.at(visible++).toString();
    saveProjectOrdering("manual", order);
}
QVariantList Studio::activeJobsView() const {
    return newest(db.activeJobHeads(), "createdAt");
}
QVariantMap Studio::jobSummaryById(const QString &id) const {
    return db.get("jobHeads", id).toVariantMap();
}
QVariantList Studio::jobs() const {
    return newest(db.list("jobHeads"), "createdAt");
}
QVariantMap Studio::projectJobStates() const {
    if (!projectJobStateView) projectJobStateView = db.projectJobStates();
    return *projectJobStateView;
}
QVariantList Studio::styles() const {
    return db.list("styles").toVariantList();
}
QVariantList Studio::connections() const {
    return db.list("connections").toVariantList();
}
QVariantList Studio::memories() const {
    return newest(db.list("memory"), "updatedAt");
}
QVariantList Studio::usage() const {
    return newest(db.list("usage"), "createdAt");
}
QVariantList Studio::messages() const {
    return db.list("chat/" + scope()).toVariantList();
}
QVariantMap Studio::messagePage(int limit) const {
    const auto s = scope();
    limit = qBound(1, limit, std::numeric_limits<int>::max() - 1);
    auto recent = db.latestMessages(s, limit + 1);
    const bool hasEarlier = recent.size() > limit;
    if (hasEarlier) recent.removeFirst();
    return {{"messages", recent.toVariantList()}, {"hasEarlier", hasEarlier},
            {"hasQueued", !db.activeMessages(s, false, 1).isEmpty()}};
}
QVariantList Studio::attachments() const {
    return db.list("attachment/" + scope()).toVariantList();
}
QVariantList Studio::history() const {
    return scope() == "home" ? QVariantList{} : db.history(scope()).toVariantList();
}
QString Studio::activeStyleId() const {
    return prefs["activeStyleId"].toString();
}
QString Studio::activeConnectionId() const {
    return editorConnectionFor(current["id"].toString(), prefs["activeConnectionId"].toString());
}
QString Studio::editorConnectionFor(const QString &projectId, const QString &fallback) const {
    const auto id = prefs["editorProjectRoutes"].toObject().value(projectId).toObject()["connectionId"].toString();
    return id.isEmpty() || db.get("connections", id).isEmpty() ? fallback : id;
}
QVariantMap Studio::editorModelChoices() const {
    auto choices = prefs["editorModelChoices"].toObject().toVariantMap();
    const auto project = prefs["editorProjectRoutes"].toObject().value(current["id"].toString()).toObject();
    const auto specific = project["models"].toObject();
    for (auto it = specific.constBegin(); it != specific.constEnd(); ++it)
        choices.insert(it.key(), it.value().toVariant());
    return choices;
}
QString Studio::managerConnectionId() const {
    return prefs["managerConnectionId"].toString("local");
}
bool Studio::autoMemory() const {
    return prefs["autoMemory"].toBool(true);
}
void Studio::persistPrefs() {
    db.put("app", "preferences", prefs);
    emit settingsChanged();
}
QVariantList Studio::editorSkills() const { return EditorSkills::catalog().toVariantList(); }

void Studio::setActiveSkillId(const QString &id) {
    safe([&] {
        require(EditorSkills::valid(id), "找不到剪辑技能");
        if (activeSkillId() == id) return;
        prefs["editorSkillId"] = id;
        persistPrefs();
    });
}

QVariantList Studio::transitions() const { return Transition::catalog().toVariantList(); }
QVariantList Studio::transitionCuts() const {
    if (!cutView) cutView = Transition::cutRows(current).toVariantList();
    return *cutView;
}
QVariantMap Studio::project() const {
    if (current.value("id").toString().isEmpty()) return {};
    if (!projectView) {
        auto metadata = current;
        metadata.remove("assets");
        metadata.remove("clips");
        projectView = metadata.toVariantMap();
        projectView->insert("assets", assets());
        projectView->insert("clips", timelineClips());
    }
    return *projectView;
}
QVariantList Studio::timelineClips() const {
    if (!clipView) clipView = current.value("clips").toArray().toVariantList();
    return *clipView;
}
QVariantList Studio::assets() const {
    if (!assetView) assetView = current.value("assets").toArray().toVariantList();
    return *assetView;
}
bool Studio::hasVisualAsset() const {
    for (const auto &entry : current.value("assets").toArray()) {
        const auto a = entry.toObject();
        if ((a["kind"] == "video" || a["kind"] == "image") && !a["missing"].toBool()) return true;
    }
    return false;
}
int Studio::assetCount() const {
    const auto entries = current.value("assets").toArray();
    return int(std::count_if(entries.cbegin(), entries.cend(), [](const QJsonValue &entry) {
        return Edit::isImportedAsset(entry.toObject());
    }));
}
void Studio::setAssetCategory(const QString &category) {
    if (category == binCategory || (category != "all" && category != "image" && category != "video" && category != "audio"))
        return;
    binCategory = category;
    emit assetCategoryChanged();
    Diagnostics::record("media.bin_category_changed", {{"projectId", Diagnostics::id(current.value("id"))},
                        {"category", category}});
}
QStringList Studio::matchingAssetIds(const QString &query, const QString &category) const {
    QStringList ids;
    const auto entries = current.value("assets").toArray();
    ids.reserve(entries.size());
    for (const auto &entry : entries) {
        const auto a = entry.toObject();
        if (!Edit::isImportedAsset(a)) continue;
        const auto kind = a["kind"].toString();
        if (category != "all" && category != kind && !(category == "audio" && kind == "voice")) continue;
        if (query.isEmpty() || a["name"].toString().contains(query, Qt::CaseInsensitive))
            ids.append(a["id"].toString());
    }
    return ids;
}
QVariantMap Studio::assetById(const QString &id) const {
    if (const auto found = visibleAssetViews.constFind(id); found != visibleAssetViews.constEnd()) return found.value();
    const auto entries = current.value("assets").toArray();
    if (!assetIndex) {
        auto &index = assetIndex.emplace();
        index.reserve(entries.size());
        for (qsizetype i = 0; i < entries.size(); ++i)
            index.insert(entries.at(i).toObject().value("id").toString(), i);
    }
    const auto found = assetIndex->constFind(id);
    if (found == assetIndex->constEnd()) return {};
    const auto row = entries.at(found.value()).toObject().toVariantMap();
    visibleAssetViews.insert(id, row);
    return row;
}
void Studio::invalidateAssetViews() {
    ++assetGeneration;
    ++catalogGeneration;
    assetView.reset();
    assetIndex.reset();
    visibleAssetViews.clear();
    projectView.reset();
}
void Studio::publishProxyAssets(const QString &source) {
    const auto entries = current.value("assets").toArray();
    for (const int row : proxyAssetRows.value(source))
        visibleAssetViews.remove(entries.at(row).toObject().value("id").toString());
    projectView.reset();
    assetView.reset();
    ++assetGeneration;
    emit assetsChanged();
}

void Studio::setActiveStyleId(const QString &id) {
    safe([&] {
        require(id == "none" || !db.get("styles", id).isEmpty(), "找不到风格");
        prefs["activeStyleId"] = id;
        persistPrefs();
    });
}
void Studio::setActiveConnectionId(const QString &id) {
    selectChatConnection(id, false);
}
void Studio::selectChatConnection(const QString &id, bool management) {
    safe([&] {
        auto c = db.get("connections", id);
        require(!c.isEmpty(), "找不到连接");
        require(c["kind"] != "fish" && c["kind"] != "azure", "请选择剪辑规划连接，音色服务可在风格中设置");
        if (!management && !current["id"].toString().isEmpty()) {
            const auto pid = current["id"].toString();
            auto routes = prefs["editorProjectRoutes"].toObject();
            auto route = routes[pid].toObject();
            route["connectionId"] = id;
            routes[pid] = route;
            prefs["editorProjectRoutes"] = routes;
        } else {
            prefs[management ? "managerConnectionId" : "activeConnectionId"] = id;
        }
        persistPrefs();
    });
}
bool Studio::containsClip(const QString &id) const {
    if (!clipIds) {
        auto &ids = clipIds.emplace();
        const auto clips = current.value("clips").toArray();
        ids.reserve(clips.size());
        for (const auto &clip : clips) ids.insert(clip.toObject().value("id").toString());
    }
    return clipIds->contains(id);
}
void Studio::setSelectedClipId(const QString &id) {
    if (!id.isEmpty() && !containsClip(id))
        return;
    setClipSelection(id.isEmpty() ? QStringList{} : QStringList{id}, id);
}
void Studio::setClipSelection(const QStringList &ids, const QString &primary) {
    QStringList next;
    QSet<QString> seen;
    for (const auto &id : ids) {
        if (id.isEmpty() || seen.contains(id) || !containsClip(id)) continue;
        seen.insert(id);
        next.append(id);
    }
    const QString nextPrimary = next.contains(primary) ? primary : next.value(next.size() - 1);
    if (next == clipSelection && nextPrimary == selection) return;
    clipSelection = next;
    selection = nextPrimary;
    emit selectionChanged();
}
void Studio::setPanel(const QString &p) {
    if (activePanel != p) {
        if (activePanel == "音频") stopLibraryAudio();
        activePanel = p;
        emit panelChanged();
    }
}
void Studio::safe(const std::function<void()> &fn, const std::source_location &where) {
    try {
        fn();
    } catch (const StoreError &e) {
        persisted = false;
        failure("保存失败 · " + QString::fromUtf8(e.what()), where);
    } catch (const std::exception &e) {
        failure(QString::fromUtf8(e.what()), where);
    }
}
void Studio::feedback(const QString &msg) {
    statusText = msg;
    emit feedbackChanged();
    emit feedbackPosted(msg, false);
}
void Studio::failure(const QString &msg, const std::source_location &where) {
    Diagnostics::record("studio.failed", {{"projectId", Diagnostics::id(current.value("id"))},
                         {"reason", Diagnostics::errorCode(msg)}}, Diagnostics::Level::Warning, where);
    errorText = msg;
    statusText = msg;
    emit feedbackChanged();
    emit feedbackPosted(msg, true);
}
void Studio::clearError() {
    errorText.clear();
    emit feedbackChanged();
}
void Studio::setDraft(const QString &text) {
    const auto id = scope();
    pendingDrafts.insert(id, connectionFromMessage(text).isEmpty() ? text : QString{});
    draftWriteTimer.start();
}
void Studio::flushDrafts() {
    if (pendingDrafts.isEmpty()) return;
    db.transaction([&] {
        for (auto it = pendingDrafts.cbegin(); it != pendingDrafts.cend(); ++it) {
            if (it.value().isEmpty()) db.erase("draftText", it.key());
            else db.put("draftText", it.key(), {{"text", it.value()}});
        }
    });
    pendingDrafts.clear();
}
QString Studio::draft() const {
    const auto pending = pendingDrafts.constFind(scope());
    return pending != pendingDrafts.cend() ? pending.value() : db.get("draftText", scope())["text"].toString();
}
QString Studio::createDocument(const QString &name, bool manualName) {
    const auto entered = name.trimmed();
    auto doc = Edit::newDocument(entered.isEmpty() ? "未命名项目" : entered);
    doc["nameManual"] = manualName && !entered.isEmpty();
    doc["openedAt"] = nowISO();
    db.saveDocument(doc);
    return doc["id"].toString();
}
void Studio::newProject(const QString &name) {
    safe([&] {
        QString id;
        db.transaction([&] { id = createDocument(name, true); });
        openProject(id);
        emit libraryChanged();
    });
}
void Studio::openProject(const QString &id) {
    activateProject(id, false);
}

void Studio::openProjectFromLibrary(const QString &id) {
    activateProject(id, true);
}

void Studio::activateProject(const QString &id, bool preparePreviewInBackground) {
    safe([&] {
        QElapsedTimer elapsed;
        elapsed.start();
        auto d = db.get("documents", id);
        if (d.isEmpty() || !d["trashedAt"].toString().isEmpty()) {
            Diagnostics::record("project.open_failed", {{"projectId", Diagnostics::id(id)}, {"elapsedMs", elapsed.elapsed()},
                                {"reason", d.isEmpty() ? "project_missing" : "project_trashed"}}, Diagnostics::Level::Warning);
            require(!d.isEmpty(), "找不到这个草稿");
            require(d["trashedAt"].toString().isEmpty(), "请先在最近删除中恢复这个项目");
        }
        d["openedAt"] = nowISO();
        auto nextPrefs = prefs;
        nextPrefs["lastProject"] = id;
        db.transaction([&] {
            db.saveDocument(d);
            db.put("app", "preferences", nextPrefs);
        });
        const auto storageMs = elapsed.elapsed();
        prefs = nextPrefs;
        const bool alreadyOpen = projectId() == id;
        stopLibraryAudio();
        if (!alreadyOpen)
            setSelectedClipId({});
        proxyTimelinePending = false;
        if (!mediaProjectId.isEmpty() && mediaProjectId != id) {
            if (media->scrubbing()) media->endScrub();
            if (media->playing()) media->playPause();
            media->setTimeline({});
        }
        mediaProjectId = id;
        current = d;
        savedAssetRows = d.value("assets").toArray();
        clipView.reset();
        clipIds.reset();
        invalidateAssetViews();
        setAssetCategory("all");
        cutView.reset();
        prepareProxies(current);
        media->setTimeline(current, false, preparePreviewInBackground);
        const auto previewQueuedMs = elapsed.elapsed();
        openingProjectId = id;
        projectOpenTime = elapsed;
        emit settingsChanged();
        emit assetCatalogChanged();
        emit assetsChanged();
        emit timelineClipsChanged();
        Diagnostics::record("project.opened", {{"projectId", Diagnostics::id(d.value("id"))}, {"revision", d.value("revision").toInteger()},
                            {"assetCount", d.value("assets").toArray().size()}, {"clipCount", d.value("clips").toArray().size()}});
        setPanel("素材");
        emit projectChanged();
        emit libraryChanged();
        emit conversationChanged();
        emit jobsChanged();
        Diagnostics::record("project.editor_prepared", {{"projectId", Diagnostics::id(d.value("id"))},
                            {"elapsedMs", elapsed.elapsed()}, {"storageMs", storageMs},
                            {"previewSetupMs", previewQueuedMs - storageMs}, {"previewPending", media->preparingTimeline()},
                            {"assetCount", d.value("assets").toArray().size()}});
        if (alreadyOpen) projectWorkspaceReady(id);
    });
}

void Studio::projectWorkspaceReady(const QString &id) {
    if (openingProjectId != id || projectId() != id || !projectOpenTime.isValid()) return;
    const auto elapsed = projectOpenTime.elapsed();
    projectOpenTime.invalidate();
    emit projectViewPrepared(id, elapsed);
}

void Studio::goHome() {
    safe([&] {
        const auto previous = projectId();
        if (previous.isEmpty()) return;
        QElapsedTimer elapsed;
        elapsed.start();
        projectOpenTime.invalidate();
        openingProjectId.clear();
        stopLibraryAudio();
        proxyTimelinePending = false;
        media->cancelTimelinePreparation();
        if (media->scrubbing()) media->endScrub();
        if (media->playing()) media->playPause();
        media->clearHoverPreview();
        setSelectedClipId({});
        current = {};
        savedAssetRows = {};
        invalidateAssetViews();
        clipView.reset();
        clipIds.reset();
        cutView.reset();
        emit projectChanged();
        emit assetCatalogChanged();
        emit assetsChanged();
        emit timelineClipsChanged();
        prefs.remove("lastProject");
        emit conversationChanged();
        emit jobsChanged();
        persistPrefs();
        emit libraryViewPrepared(previous, elapsed.elapsed());
    });
}
void Studio::refreshProject(const QString &id, bool mediaChanged, const QJsonObject &saved) {
    if (!id.isEmpty() && current.value("id") == id) {
        const auto previousAssets = current.value("assets");
        const auto previousClips = current.value("clips");
        const auto previousFps = current.value("fps");
        current = saved.isEmpty() ? db.get("documents", id) : saved;
        projectView.reset();
        const auto nextClips = current.value("clips").toArray();
        const bool clipsChanged = previousClips != nextClips;
        if (clipsChanged) {
            clipView.reset();
            clipIds.reset();
        }
        if (clipsChanged || previousFps != current.value("fps")) cutView.reset();
        bool prepare = savedAssetRows != current.value("assets").toArray();
        if (!prepare && clipsChanged) {
            QSet<QString> referenced;
            for (const auto &entry : nextClips) {
                const auto clip = entry.toObject();
                if (clip["track"] == "video" && !clip["disabled"].toBool())
                    referenced.insert(clip["assetId"].toString());
            }
            prepare = referenced != timelineProxyAssets;
        }
        if (prepare) {
            savedAssetRows = current.value("assets").toArray();
            prepareProxies(current);
            if (previousAssets != current.value("assets")) {
                invalidateAssetViews();
                emit assetCatalogChanged();
                emit assetsChanged();
            }
        } else {
            // Keep derived proxy metadata in memory without rechecking files on each edit.
            current.insert("assets", previousAssets);
        }
        setClipSelection(clipSelection, selection);
        if (mediaChanged)
            media->setTimeline(current, true, media->preparingTimeline());
        if (clipsChanged) emit timelineClipsChanged();
        emit projectChanged();
    }
    emit libraryChanged();
}
bool Studio::isLocked(const QString &id) const {
    for (const auto &j : db.activeJobHeads()) {
        const auto v = j.toObject();
        if (v["projectId"] == id && v["status"] == "running" && !v["exportOnly"].toBool())
            return true;
    }
    return false;
}
bool Studio::busy() const {
    const auto s = scope();
    if (dispatching.contains(s)) return true;
    if (s != "home") return isLocked(s);
    for (const auto &entry : db.activeJobHeads()) {
        const auto job = entry.toObject();
        if (job["scope"] == "home" && (job["status"] == "running" || job["status"] == "queued")) return true;
    }
    return false;
}
void Studio::guardManual() const {
    require(scope() != "home", "请先打开草稿");
    require(!isLocked(scope()), "AI 正在修改草稿，可以先停止本轮");
}
bool Studio::edit(const QString &id, const QString &type, QJsonObject args, const QString &actor,
                  const QString &round, const QString &step) {
    if (db.applied(step))
        return false;
    auto before = db.get("documents", id);
    require(!before.isEmpty(), "草稿不存在");
    auto after = before;
    QString label;
    if (type == "trimFilmTail" && actor == "AI") {
        Edit::trimFilmTail(after);
        label = QStringLiteral("清理画面结束后的片段");
    } else {
        label = Edit::applyTimelineAction(after, type, args);
        if (label.isEmpty())
            label = Edit::apply(after, type, args);
        else
            Edit::updateFrameRate(after);
    }
    auto patch = Edit::diff(before, after);
    if (type == "rename" && patch.isEmpty())
        feedback("项目名称已保留");
    db.transaction([&] {
        if (!patch.isEmpty()) {
            after["updatedAt"] = nowISO();
            after["revision"] = before["revision"].toInteger() + 1;
            db.saveDocument(after);
            db.record(id, actor, label, round, patch);
        }
        db.markApplied(step);
    });
    if (!patch.isEmpty()) {
        persisted = true;
        Diagnostics::record("edit.saved", {{"projectId", Diagnostics::id(id)}, {"jobId", Diagnostics::id(round)},
                             {"command", type}, {"actor", actor == "AI" ? "ai" : "user"}, {"revision", after["revision"]}});
        if (id != scope() && (type == "importAssets" || type == "dropAssets" || type == "relinkAsset" || type == "pasteClips"))
            prepareProxies(after);
        const bool libraryOnly = type == "removeAssets" || (type == "importAssets" && !args["append"].toBool(true) &&
            (before["clips"].toArray().isEmpty() || (before["width"] == after["width"] &&
                before["height"] == after["height"] && before["fps"] == after["fps"])));
        refreshProject(id, !libraryOnly && type != "rename" && type != "favorite" && type != "moveProject" &&
                           type != "setWorkRange" && type != "addMarker" && !type.endsWith("ExportSegment") &&
                           type != "clearExportSegments", after);
        feedback("已保存 · " + label);
        if (id == scope() && (type == "detachAudio" || type == "separateVocals")) {
            const auto source = args["clipId"].toString();
            const auto keep = args["keep"].toString("both");
            for (const auto &value : after["clips"].toArray()) {
                const auto result = value.toObject();
                if (result["separatedFrom"] != source) continue;
                const auto stem = result["audioStem"].toString();
                if (type == "detachAudio" ? !stem.isEmpty() : stem != (keep == "backing" ? "backing" : "vocals")) continue;
                emit audioSplitCommitted(id, source, result["id"].toString(), label);
                break;
            }
        }
        if (id == scope())
            reportTimelineEdit(id, type, args["clipId"].toString(), actor == "AI", patch);
    }
    return !patch.isEmpty();
}
void Studio::perform(const QString &type, const QVariantMap &input) {
    safe([&] {
        auto a = QJsonObject::fromVariantMap(input);
        if (type == "addFolder") {
            auto name = a["name"].toString().trimmed();
            require(!name.isEmpty(), "请输入文件夹名称");
            for (auto f : db.list("folders"))
                require(f.toObject()["name"] != name, "同名文件夹已存在");
            auto id = newId();
            db.put("folders", id, {{"id", id}, {"name", name}});
            emit libraryChanged();
            return;
        }
        if (type == "deleteFolder") {
            const auto folder = a["folderId"].toString();
            require(!db.get("folders", folder).isEmpty(), "找不到这个文件夹");
            QList<QJsonObject> children;
            for (const auto &entry : db.list("projects")) {
                const auto project = entry.toObject();
                if (project["folderId"] != folder) continue;
                const auto id = project["id"].toString();
                require(!isLocked(id), "文件夹中有正在剪辑的项目，请先停止任务");
                children.append(db.get("documents", id));
            }
            const auto deleted = nowISO();
            bool closeCurrent = false;
            db.transaction([&] {
                for (auto before : children) {
                    auto after = before;
                    const auto id = before["id"].toString();
                    closeCurrent = closeCurrent || id == scope();
                    before.remove("folderId");
                    after.remove("folderId");
                    if (after["trashedAt"].toString().isEmpty()) after["trashedAt"] = deleted;
                    const auto patch = Edit::diff(before, after);
                    after["updatedAt"] = deleted;
                    after["revision"] = before["revision"].toInteger() + 1;
                    db.saveDocument(after);
                    if (!patch.isEmpty()) db.record(id, "用户", "删除文件夹中的项目", {}, patch);
                }
                db.erase("folders", folder);
            });
            if (closeCurrent) goHome();
            emit libraryChanged();
            feedback("文件夹已删除，项目已移到最近删除");
            return;
        }
        if (type == "setProjectSort") {
            const auto mode = a["mode"].toString();
            require(mode == "modified" || mode == "opened" || mode == "name" || mode == "manual", "无效的项目排序方式");
            saveProjectOrdering(mode, mode == "manual" ? completeManualProjectOrder(projects()) : manualProjectOrder());
            return;
        }
        if (type == "reorderProjects") {
            reorderProjects(a["projectIds"].toArray());
            return;
        }
        if (type == "setAutoMemory") {
            prefs["autoMemory"] = a["enabled"].toBool();
            persistPrefs();
            return;
        }
        if (type == "setOutputDirectory") {
            auto dir = localPath(input.value("path"));
            require(dir.isEmpty() || QFileInfo(dir).isDir(), "导出目录不存在");
            prefs["outputDirectory"] = dir;
            persistPrefs();
            return;
        }
        if (type == "addSource") {
            auto path = localPath(input.value("path"));
            require(QFileInfo(path).isDir(), "素材目录不存在");
            saveSource(path);
            feedback("已添加素材目录");
            return;
        }
        if (type == "removeSource") {
            db.erase("sources", localPath(input.value("path")));
            emit settingsChanged();
            return;
        }
        QString id = a["projectId"].toString(current.value("id").toString());
        require(!id.isEmpty(), "请先选择一个项目");
        require(!isLocked(id), "AI 正在修改这个项目，可以先停止任务");
        if (type == "makeProxy" || type == "relinkAsset") {
            assetCommand(id, type, a);
            return;
        }
        if (type == "moveProject" && !a["folderId"].toString().isEmpty())
            require(!db.get("folders", a["folderId"].toString()).isEmpty(), "找不到目标文件夹");
        if (type == "rename")
            a["manual"] = true;
        edit(id, type, a);
    });
}
void Studio::reverseEdit(bool redoAction, bool round) {
    safe([&] {
        guardManual();
        auto rows = db.undoEntries(scope(), redoAction, round);
        require(!rows.isEmpty(), redoAction ? "没有可以重做的操作" : "没有可以撤销的操作");
        auto doc = db.get("documents", scope());
        int conflicts = 0;
        db.transaction([&] {
            for (auto v : rows) {
                auto row = v.toObject();
                conflicts += Edit::replay(doc, row["patch"].toArray(), !redoAction);
                db.markUndo(row["seq"].toInteger(), !redoAction);
            }
            doc["updatedAt"] = nowISO();
            doc["revision"] = doc["revision"].toInteger() + 1;
            db.saveDocument(doc);
        });
        Diagnostics::record("edit.replayed", {{"projectId", Diagnostics::id(doc["id"])}, {"revision", doc["revision"]},
                             {"action", redoAction ? "redo" : round ? "undo_round" : "undo"},
                             {"changes", rows.size()}, {"conflicts", conflicts}});
        refreshProject(scope());
        feedback((redoAction ? QString("已重做")
                  : round    ? QString("已撤销这轮 AI 剪辑")
                             : QString("已撤销")) +
                 (conflicts ? QString("，保留 %1 处后续修改").arg(conflicts) : QString()));
    });
}
void Studio::undo() {
    reverseEdit(false, false);
}
void Studio::redo() {
    reverseEdit(true, false);
}
void Studio::undoRound() {
    reverseEdit(false, true);
}
void Studio::saveSource(const QString &path) {
    saveSources({path});
}
void Studio::saveSources(const QStringList &paths) {
    QHash<QString, bool> directories;
    for (const auto &path : paths) {
        const QFileInfo file(path);
        const bool explicitDirectory = file.isDir();
        const auto directoryPath = explicitDirectory ? file.canonicalFilePath() : file.dir().canonicalPath();
        if (!directoryPath.isEmpty())
            directories[directoryPath] = explicitDirectory || directories.value(directoryPath);
    }
    if (directories.isEmpty()) return;
    db.transaction([&] {
        for (auto it = directories.cbegin(); it != directories.cend(); ++it) {
            auto row = db.get("sources", it.key());
            row["path"] = it.key();
            row["updatedAt"] = nowISO();
            if (it.value()) row["explicitDirectory"] = true;
            db.put("sources", it.key(), row);
        }
    });
    emit settingsChanged();
}
void Studio::updateImport(const QString &key, const QVariantMap &changes) {
    for (auto &value : importRows) {
        auto row = value.toMap();
        if (row.value("id") != key) continue;
        row.insert(changes);
        if (value == row) return;
        value = row;
        emit importActivityChanged();
        return;
    }
}
void Studio::handleUrls(const QString &id, QStringList paths, ImportDestination destination, qint64 at, const QJsonObject &placement) {
    struct Result {
        QJsonArray assets;
        QStringList errors;
        QJsonObject subtitles;
    };
    const auto key = newId();
    Diagnostics::record("import.started", {{"importId", key}, {"projectId", Diagnostics::id(id)}, {"inputCount", paths.size()}});
    importRows.append(QVariantMap{{"id",key},{"projectId",id},{"stage","scan"},{"completed",0},{"total",0}});
    emit importActivityChanged();
    auto watcher = new QFutureWatcher<Result>(this);
    const auto progress = [this, key, watcher] {
        updateImport(key, {{"stage","read"}, {"completed",watcher->progressValue()},
                           {"total",watcher->progressMaximum()}, {"name",watcher->progressText()}});
    };
    connect(watcher, &QFutureWatcherBase::progressTextChanged, this, progress);
    connect(watcher, &QFutureWatcherBase::progressValueChanged, this, progress);
    connect(watcher, &QFutureWatcherBase::finished, this, [this, watcher, id, paths, key, destination, at, placement] {
        watcher->deleteLater();
        qsizetype skipped = 0;
        try {
            auto [arr, errs, subtitles] = watcher->result();
            skipped = errs.size();
            require(!arr.isEmpty(), errs.isEmpty() ? "没有可导入的文件" : errs.join("、"));
            require(!isLocked(id), "项目已由 AI 接手，请稍后重新导入");
            require(db.get("projects", id)["trashedAt"].toString().isEmpty(), "项目已移到最近删除");
            if (destination == ImportDestination::Timeline) {
                edit(id, "dropAssets", {{"assets", arr}, {"subtitles", subtitles}, {"startMs", at},
                                        {"placements", placement["placements"]}, {"magnetic", placement["magnetic"]}});
            } else {
                const bool append = destination == ImportDestination::Default;
                edit(id, "importAssets", {{"assets", arr}, {"append", append}});
                if (append)
                    for (auto v : arr) {
                        auto a = v.toObject();
                        if (a["kind"] == "subtitle")
                            for (auto line : readSubtitles(a["path"].toString()))
                                edit(id, "subtitle", line.toObject());
                    }
            }
            saveSources(paths);
            const auto last = arr.last().toObject();
            QString assetId;
            const auto document = id == scope() ? current : db.get("documents", id);
            for (const auto &entry : document["assets"].toArray()) {
                const auto asset = entry.toObject();
                if (asset["path"] == last["path"]) { assetId = asset["id"].toString(); break; }
            }
            updateImport(key, {{"stage","saved"},{"count",arr.size()},{"skipped",errs.size()},
                               {"assetId",assetId},{"name",last["name"].toString()},{"detail",errs.join("、")}});
            Diagnostics::record("import.finished", {{"importId", key}, {"projectId", Diagnostics::id(id)},
                                {"assetCount", arr.size()}, {"skipped", skipped}});
            if (id == scope()) {
                feedback(errs.isEmpty() ? (destination == ImportDestination::Timeline ? "已添加到时间线" : "素材已导入并保存")
                                        : QString("已导入 %1 项，%2").arg(arr.size()).arg(errs.join("、")));
                emit assetsArrived(id, assetId, int(arr.size()));
            }
        } catch (const std::exception &e) {
            const auto error = QString::fromUtf8(e.what());
            Diagnostics::record("import.failed", {{"importId", key}, {"projectId", Diagnostics::id(id)},
                                {"reason", Diagnostics::errorCode(error)}, {"skipped", skipped}}, Diagnostics::Level::Warning);
            updateImport(key, {{"stage","failed"},{"detail",error}});
            if (id == scope()) failure(error);
        }
        QTimer::singleShot(9500, this, [this, key] {
            importRows.removeIf([&](const QVariant &v){ return v.toMap().value("id") == key; });
            emit importActivityChanged();
        });
    });
    watcher->setFuture(QtConcurrent::run([paths, dir=directory, destination](QPromise<Result> &promise) {
        auto files = collectFiles(paths);
        Result result;
        if (destination == ImportDestination::Timeline)
            files.removeIf([&](const auto &path) {
                if (timelineAssetKind(pathKind(path))) return false;
                result.errors << QFileInfo(path).fileName() + " 无法添加到时间线";
                return true;
            });
        promise.setProgressRange(0, int(files.size()));
        auto probed = probeFiles(files, dir, result.errors, [&](int completed, const QString &name) {
            promise.setProgressValueAndText(completed, name);
        });
        for (const auto &entry : probed) {
            const auto asset = entry.toObject();
            const auto kind = asset["kind"].toString();
            if (destination == ImportDestination::Timeline && (kind == "subtitle" || kind == "text")) {
                const auto path = asset["path"].toString();
                try {
                    result.subtitles[path] = dropSubtitleCues(path, kind);
                } catch (const std::exception &e) {
                    result.errors << asset["name"].toString() + " " + QString::fromUtf8(e.what());
                    continue;
                }
            }
            result.assets.append(entry);
        }
        promise.setProgressValue(int(files.size()));
        promise.addResult(std::move(result));
    }));
}
void Studio::importUrls(const QVariantList &urls) {
    importUrlsTo(urls, ImportDestination::Default);
}
void Studio::importBinUrls(const QVariantList &urls) {
    importUrlsTo(urls, ImportDestination::Bin);
}
void Studio::dropTimelineUrls(const QVariantList &urls, qint64 at, const QVariantMap &placement) {
    importUrlsTo(urls, ImportDestination::Timeline, at, QJsonObject::fromVariantMap(placement));
}
void Studio::dropTimelineAsset(const QString &assetId, qint64 at, const QVariantMap &placement) {
    safe([&] {
        guardManual();
        const auto assets = current["assets"].toArray();
        const int index = indexOfId(assets, assetId);
        require(index >= 0, "找不到指定素材");
        const auto asset = assets.at(index).toObject();
        const auto kind = asset["kind"].toString();
        require(timelineAssetKind(kind), "该素材无法添加到时间线");
        const auto path = asset["path"].toString();
        require(QFileInfo(path).isFile(), "原素材已移动，请重新关联后继续");
        QJsonObject subtitles;
        if (kind == "subtitle" || kind == "text") subtitles[path] = dropSubtitleCues(path, kind);
        auto args = QJsonObject::fromVariantMap(placement);
        args["assets"] = QJsonArray{asset};
        args["subtitles"] = subtitles;
        args["startMs"] = at;
        edit(scope(), "dropAssets", args);
    });
}
void Studio::importUrlsTo(const QVariantList &urls, ImportDestination destination, qint64 at, const QJsonObject &placement) {
    safe([&] {
        if (urls.isEmpty())
            return;
        if (scope() == "home")
            newProject("");
        guardManual();
        QStringList paths;
        for (auto u : urls) {
            const auto url = u.toUrl();
            if (destination == ImportDestination::Default || url.isLocalFile())
                paths << localPath(u);
        }
        require(!paths.isEmpty(), "请选择本地文件");
        feedback("正在读取素材");
        handleUrls(scope(), paths, destination, at, placement);
    });
}
void Studio::attach(QJsonObject a) {
    auto space = "attachment/" + scope();
    for (auto old : db.list(space)) {
        auto v = old.toObject();
        if (v["kind"] == a["kind"] && v["path"] == a["path"] && v["projectId"] == a["projectId"] &&
            v["folderId"] == a["folderId"])
            return;
    }
    auto id = newId();
    a["id"] = id;
    a["role"] = "auto";
    db.put(space, id, a);
}
void Studio::attachUrls(const QVariantList &urls) {
    safe([&] {
        for (auto u : urls) {
            auto path = localPath(u);
            if (path.isEmpty())
                continue;
            QFileInfo f(path);
            attach({{"name", f.fileName()}, {"path", path}, {"kind", pathKind(path)}});
        }
        emit conversationChanged();
    });
}
void Studio::attachProject(const QString &id) {
    attachLibraryItems({QVariantMap{{"id", id}, {"kind", "project"}}});
}
void Studio::attachFolder(const QString &id) {
    attachLibraryItems({QVariantMap{{"id", id}, {"kind", "folder"}}});
}
void Studio::attachLibraryItems(const QVariantList &items) {
    safe([&] {
        db.transaction([&] {
            for (const auto &item : items) {
                const auto reference = item.toMap();
                const auto id = reference.value("id").toString();
                const bool folder = reference.value("kind").toString() == "folder";
                const auto value = db.get(folder ? "folders" : "projects", id);
                require(!value.isEmpty() && value["trashedAt"].toString().isEmpty(),
                        folder ? "文件夹不存在" : "项目不存在或已移到最近删除");
                attach({{folder ? "folderId" : "projectId", id}, {"name", value["name"]},
                        {"kind", folder ? "folder" : "project"}});
            }
        });
        emit conversationChanged();
    });
}
void Studio::removeAttachment(const QString &id) {
    safe([&] {
        db.erase("attachment/" + scope(), id);
        emit conversationChanged();
    });
}
void Studio::setAttachmentRole(const QString &id, const QString &role) {
    safe([&] {
        if (!QStringList{"auto", "source", "reference", "music", "subtitles", "script"}.contains(role))
            return;
        auto s = "attachment/" + scope();
        auto a = db.get(s, id);
        if (a.isEmpty())
            return;
        a["role"] = role;
        db.put(s, id, a);
        emit conversationChanged();
    });
}
void Studio::showFile(const QString &p) {
    if (p.isEmpty())
        return;
    auto path = localPath(p);
    if (QFileInfo(path).isDir())
        QDesktopServices::openUrl(QUrl::fromLocalFile(path));
    else if (QFileInfo::exists(path)) {
#ifdef Q_OS_WIN
        QProcess::startDetached("explorer.exe", {"/select,", QDir::toNativeSeparators(path)});
#else
        QProcess::startDetached("/usr/bin/open", {"-R", path});
#endif
    }
}
void Studio::openLogDirectory() {
    const auto folder = Diagnostics::activeDirectory();
    if (folder.isEmpty() || !QDir().mkpath(folder)) {
        failure("无法创建日志目录，请检查系统存储空间和目录权限");
        return;
    }
    if (!QDesktopServices::openUrl(QUrl::fromLocalFile(folder))) {
        failure("无法打开日志目录");
        return;
    }
    Diagnostics::record("log.directory_opened");
}
void Studio::recordMessage(const QString &s, QJsonObject msg) {
    if (!msg.contains("id"))
        msg["id"] = newId();
    if (!msg.contains("createdAt"))
        msg["createdAt"] = nowISO();
    db.put("chat/" + s, msg["id"].toString(), msg);
}
void Studio::setMessageStatus(const QString &s, const QString &id, const QString &state) {
    auto m = db.get("chat/" + s, id);
    if (!m.isEmpty()) {
        if ((state == "done" || state == "error" || state == "stopped") && m.contains("earlyGuides")) {
            const auto guides = m.take("earlyGuides").toArray();
            for (const auto &item : guides) {
                const auto guideId = item.toObject()["id"].toString();
                if (guideId != id && db.get("chat/" + s, guideId)["status"] == "steering")
                    setMessageStatus(s, guideId, state == "stopped" ? "stopped" : "queued");
            }
        }
        m["status"] = state;
        recordMessage(s, m);
    }
}
void Studio::say(const QString &s, const QString &text, const QJsonObject &job) {
    if (!text.isEmpty()) {
        QJsonObject message{{"role", "assistant"}, {"text", text}, {"status", "done"}};
        if (job["messageId"].isString())
            message["replyTo"] = job["messageId"];
        if (job["id"].isString()) {
            message["jobId"] = job["id"];
            const auto execution = assistantExecution(job);
            if (!execution.isEmpty())
                message["execution"] = execution;
        }
        recordMessage(s, message);
    }
    emit conversationChanged();
}
