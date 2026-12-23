#include "selectionintentproposal.h"
#include "filmboard.h"
#include <QCryptographicHash>
#include <QJsonDocument>
#include "media/stickers.h"
#include "sourceunderstandingplanproof.h"
#include "recognizedcreativehost.h"
#include "finiteartifact.h"
#include "finitetiming.h"
#include "homescope.h"
#include "selectedstylecomposition.h"
#include "providerwholescope.h"
#include "providerrequest.h"
#include "selectedplanhistory_p.h"
#include "sourcescopecertificate.h"
#include "directionalfreshproof.h"
#include "finitesourcefresh.h"
#include "typedintent.h"
#include "typedproposalproof.h"
#include "scopeevidence.h"
#include "legacyscoped.h"
#include "selectedvoicegain.h"
#include "musicplacement.h"
#include "studio.h"
#include "bingeometryproof.h"
#include "priorreference.h"
#include "audiocatalog.h"
#include "core/diagnostics.h"
#include "core/transitions.h"
#include "editorskills.h"
#include "platform/motion.h"
#include "common.h"
#include "core/edits.h"
#include "core/files.h"
#include "media/mediaengine.h"
#include "media/speechevidence.h"
#include <QCoreApplication>
#include <QDesktopServices>
#include <QElapsedTimer>
#include <QFile>
#include <QFutureWatcher>
#include <QSaveFile>
#include <QScopedValueRollback>
#include <QStandardPaths>
#include <QStringDecoder>
#include <QTimer>
#include <QtConcurrent>
#include <algorithm>
#include <limits>
#include <utility>

namespace {
// The UI projection may include generated proxy fields. Bind edits to its
// stored basis, including revision, not to rendered equality. Opening a
// project is only an openedAt touch and must not invalidate an unchanged edit.
bool sameEditBasis(const QJsonObject &seen, const QJsonObject &live) {
    if (seen.isEmpty() || live.isEmpty() || seen.value("id") != live.value("id") ||
        seen.value("revision") != live.value("revision")) return false;
    return seen.value("openedAt") == live.value("openedAt") ? seen == live :
           without(seen, {"openedAt"}) == without(live, {"openedAt"});
}
qint64 nextEditRevision(const QJsonObject &doc) {
    const auto field = doc.value("revision");
    const auto revision = field.isUndefined() || field.isNull() ? 0 : field.toInteger(-1);
    // QML numbers must also be able to distinguish successive revisions.
    constexpr qint64 maxExact = 9007199254740991LL;
    require(revision >= 0 && revision < maxExact, "草稿版本无效");
    return revision + 1;
}
bool savedEditProject(const Store &store, const QJsonObject &doc) {
    if (doc.value("internalTimelineDraft").toBool()) return true;
    const auto head = store.get("projects", doc.value("id").toString());
    return head.value("id") == doc.value("id") && head.value("revision") == doc.value("revision") &&
           head.value("updatedAt") == doc.value("updatedAt");
}
// First-cut native postconditions equivalent to the ordinary completion
// check, but here a mismatch can still roll back the edit and its receipt.
bool flashOriginPicture(const QJsonObject &before,const QJsonObject &after,const QJsonObject &command) {
    const auto clips=after.value("clips").toArray(),planned=command.value("segments").toArray();
    if(command.size()!=2 || command.value("type")!="assembleVideo" || !before.value("clips").isArray() ||
       !before.value("clips").toArray().isEmpty() || before.value("assets")!=after.value("assets") ||
       before.value("name")!=after.value("name") || clips.isEmpty() || clips.size()!=planned.size())return false;
    qint64 at=0;
    for(qsizetype i=0;i<clips.size();++i){
        const auto c=clips.at(i).toObject(),a=planned.at(i).toObject();
        const auto n=a.value("durationMs").toInteger(-1);
        if(n<1 || n>2147483647LL-at || c.value("assetId")!=a.value("assetId") ||
           c.value("inMs")!=a.value("inMs") || c.value("durationMs")!=a.value("durationMs") ||
           c.value("startMs").toInteger(-1)!=at || c.value("track")!="video" ||
           !c.value("videoLane").toString().isEmpty() || c.value("speed").toDouble(1)!=1 ||
           c.value("volume").toDouble(1)!=1 || c.value("disabled").toBool() ||
           c.value("audioDetached").toBool() || c.contains("transition"))return false;
        at+=n;
    }
    return true;
}
qint64 editSeq(const QJsonArray &tip) {
    return tip.isEmpty() ? 0 : tip.first().toObject().value("seq").toInteger(-1);
}
QJsonArray withoutPreviewProxyFields(const QJsonValue &value) {
    QJsonArray rows;
    for (const auto& item : value.toArray()) {
        auto row=item.toObject();
        row.remove("proxyState");row.remove("proxyPath");row.remove("proxyError");
        rows.append(row);
    }
    return rows;
}
QVariantList newest(QJsonArray arr, const QString &field) {
    QList<QPair<QString,qsizetype>> order;
    order.reserve(arr.size());
    for (qsizetype i=0; i<arr.size(); ++i)
        order.append({arr.at(i).toObject().value(field).toString(),i});
    std::stable_sort(order.begin(),order.end(),[](const auto &a,const auto &b){return a.first>b.first;});
    QVariantList v;
    v.reserve(order.size());
    for (const auto &entry:order) v.append(arr.at(entry.second).toVariant());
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
    const auto invalidateTail = [this] { resetTailPreview(); };
    connect(this, &Studio::selectionChanged, this, invalidateTail);
    connect(this, &Studio::projectChanged, this, invalidateTail);
    connect(this, &Studio::busyChanged, this, invalidateTail);
    observeReducedMotion(this, [this](bool value) {
        if (value == reducedMotion) return;
        reducedMotion = value;
        emit reduceMotionChanged();
    });
    // These receiver slots are installed ahead of callbacks that can
    // synchronously restore the old project, source, owner or job.
    const auto observePlan=[this]{observeSelectedPlan();};
    connect(this,&Studio::projectChanged,this,observePlan,Qt::DirectConnection);
    connect(this,&Studio::conversationChanged,this,observePlan,Qt::DirectConnection);
    connect(this,&Studio::jobsChanged,this,observePlan,Qt::DirectConnection);
    connect(this,&Studio::assetsChanged,this,observePlan,Qt::DirectConnection);
    connect(this,&Studio::settingsChanged,this,[this]{observeSelectedPlan(true);},Qt::DirectConnection);
    const auto observeSelectionAuthority=[this]{observeSelectedRecognition();};
    connect(this,&Studio::projectChanged,this,observeSelectionAuthority,Qt::DirectConnection);
    connect(this,&Studio::settingsChanged,this,observeSelectionAuthority,Qt::DirectConnection);
    connect(this,&Studio::conversationChanged,this,observeSelectionAuthority,Qt::DirectConnection);
    connect(this,&Studio::jobsChanged,this,observeSelectionAuthority,Qt::DirectConnection);
    // First direct catalog observer consumes this exact emission's in-stack
    // own-publication permit before any other observer can reenter Studio.
    connect(this,&Studio::assetCatalogChanged,this,[this]{
        std::function<bool()> permit;
        permit.swap(normalRoleOwnAssetSignal);
        const bool admitted=permit&&permit();
        observeSelectedRecognition();
        if(!admitted)revokeNormalRole();
    },Qt::DirectConnection);
    // Synchronous invalidation closes a transient switch/edit/revert window.
    // The continuation itself performs the full current owner/source checks.
    const auto observeMixed=[this]{observeMixedCompositionAuthority();};
    connect(this,&Studio::conversationChanged,this,observeMixed,Qt::DirectConnection);
    connect(this,&Studio::jobsChanged,this,observeMixed,Qt::DirectConnection);
    connect(this,&Studio::assetCatalogChanged,this,observeMixed,Qt::DirectConnection);
    connect(this,&Studio::projectChanged,this,&Studio::checkSourceCompose);
    connect(this,&Studio::settingsChanged,this,&Studio::checkSourceCompose);
    connect(this,&Studio::settingsChanged,this,&Studio::observeNativeCreativeAuthorityMutation,Qt::DirectConnection);
    connect(this,&Studio::projectChanged,this,&Studio::observeNativeCreativeAuthorityMutation,Qt::DirectConnection);
    connect(this,&Studio::assetCatalogChanged,this,&Studio::observeSourceClock16Authority,Qt::DirectConnection);
    connect(this,&Studio::conversationChanged,this,&Studio::observeSourceClock16Authority,Qt::DirectConnection);
    // Scope previews are single-use. Conservative invalidation on any
    // relevant UI mutation also denies switch/restore ABA.
    connect(this,&Studio::selectionChanged,this,&Studio::discardOrdinaryWholeDraft,Qt::DirectConnection);
    connect(this,&Studio::projectChanged,this,&Studio::observeNormalRoleDocument,Qt::DirectConnection);
    connect(this,&Studio::selectionChanged,this,&Studio::revokeNormalRole,Qt::DirectConnection);
    connect(this,&Studio::selectionChanged,this,&Studio::revokeReadOnlyIntentProposals,Qt::DirectConnection);
    connect(this,&Studio::assetCatalogChanged,this,&Studio::revokeReadOnlyIntentProposals,Qt::DirectConnection);
    connect(this,&Studio::assetCatalogChanged,this,&Studio::discardOrdinaryWholeDraft,Qt::DirectConnection);
    connect(this,&Studio::conversationChanged,this,&Studio::observeOrdinaryWholeDraftScope,Qt::DirectConnection);
    connect(this,&Studio::jobsChanged,this,&Studio::observeOrdinaryWholeDraftScope,Qt::DirectConnection);

    jobProgressTimer.setSingleShot(true);
    jobProgressTimer.setInterval(80);
    connect(&jobProgressTimer, &QTimer::timeout, this, &Studio::jobsChanged);
    connect(this, &Studio::jobsChanged, this, [this, lastManual = false]() mutable {
        jobProgressTimer.stop();
        const auto value = busy();
        const bool manual = value && runningFilm(projectId());
        if (value != lastBusy || manual != lastManual) {
            lastManual = manual;
            lastBusy = value;
            emit busyChanged();
        }
    });
    draftWriteTimer.setSingleShot(true);
    draftWriteTimer.setInterval(350);
    connect(&draftWriteTimer, &QTimer::timeout, this, [this] { safe([&] { flushDrafts(); }); });
    prefs = db.get("app", "preferences");
    projectOrdering = db.get("app", "projectOrdering");
    media->setPreviewLimit(previewQuality() == "480" ? 854 : previewQuality() == "original" ? 0 : 1280);
    if (db.count("jobHeads") != db.count("jobs")) {
        // Backfill missing legacy heads in row order. A corrupted job body
        // must never redirect this repair to someone else's existing head.
        db.transaction([&] {
            QSet<QString> existing;
            db.visitNewest("jobHeads", [&](const QString &key, const QJsonObject &) {
                existing.insert(key);
                return true;
            });
            QList<QPair<QString, QJsonObject>> missing;
            db.visitNewest("jobs", [&](const QString &key, const QJsonObject &job) {
                if (!key.isEmpty() && job.value("id") == key && !existing.contains(key))
                    missing.append({key, jobSummary(job)});
                return true;
            });
            for (auto it = missing.crbegin(); it != missing.crend(); ++it)
                db.put("jobHeads", it->first, it->second);
        });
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
    connect(media, &MediaEngine::exportChanged, this, &Studio::exportsChanged);
    connect(this, &Studio::jobsChanged, this, &Studio::exportsChanged);
    QDir().mkpath(directory + "/generated");
    QDir().mkpath(directory + "/analysis");
    lastBusy = busy();
}
Studio::~Studio() {
#ifdef Q_OS_MACOS
    manualSavedOutputClosing = true;
    invalidateManualSavedOutputScope();
#endif
    appShutdown->store(true);
    shuttingDown = true;
    for (const auto &cancel : std::as_const(videoTasks)) cancel();
    videoTasks.clear();
    manualExportRun.reset(); // The durable marker remains eligible for normal cold recovery.
    if(selectedPlanRun)observeSelectedPlan(true);
    selectedRecognitionPreview={};retireSelectedRecognition(selectedRecognition.owner);
    retireSourceClock16Owner(sourceClock16Lease.owner);
    // Revoke actual native HTTP analysis owners before any synchronous
    // draft flush or subsystem cleanup. On Mac, AssistantProcess is a
    // QObject rather than QProcess: the old QProcess-only child sweep
    // below cannot stop it. A retired child may still be awaiting reap.
    const auto ownedWorkerKeys = workers.keys();
    for (const auto &key : ownedWorkerKeys) {
        if (auto p = workers.value(key); p && p->property("nativeRemoteAnalysis").toBool()) {
            epochs[key]++;
            activeJobs.remove(key);
            workers.remove(key);
        }
    }
    for (auto *p : findChildren<AssistantProcess *>(QString(), Qt::FindDirectChildrenOnly)) {
        if (!p->property("nativeRemoteAnalysis").toBool()) continue;
        // Disconnect the native finished/stage/start callbacks before
        // kill. Keep the child parented for normal QObject destruction.
        p->disconnect(this);
        if (auto *deadline = p->findChild<QTimer *>("nativeRemoteAnalysisDeadline", Qt::FindDirectChildrenOnly))
            deadline->stop();
        p->kill();
    }
    longSourceNativePreparedAuthority={};longSourceNativeOwnerConfigs.clear();
    if(longRangeMonitor)longRangeMonitor->cancelled.store(true);
    longRangeMonitor.reset();longRangeRead.reset();
    SourceUnderstandingPlanProof::clear(this);
    for(const auto&monitor:std::as_const(currentTimelineEvidenceMonitors))monitor->cancelled.store(true);
    currentTimelineEvidenceMonitors.clear();
    for(const auto&token:std::as_const(sourceAudioCancels))if(token)token->store(true);
    invalidateDirectionalFreshProofs(false);invalidateBinGeometryProofs(false);invalidateDelegatedCreativeProofs(false);FiniteArtifact::revokeForStudio(this);FiniteTiming::revokeForStudio(this);
    cancelAllPendingProposalProofs();
    typedPlanSessions.clear();
    safe([&] { flushDrafts(); });
    delete audioCatalog;
    stopProxy->store(true);
    for (auto p : findChildren<QProcess *>(QString(), Qt::FindDirectChildrenOnly)) {
        p->disconnect(this);
        if (p->state() != QProcess::NotRunning) {
            if (p->property("nativeRemoteAnalysis").toBool()) {
                p->kill();
                p->waitForFinished(1500);
            } else {
                p->terminate();
                if (!p->waitForFinished(350)) {
                    p->kill();
                    p->waitForFinished(1500);
                }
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
    return newest(db.list("projects"), "updatedAt");
}
QVariantList Studio::folders() const {
    return db.list("folders").toVariantList();
}
QVariantMap Studio::projectLibraryState(QString previous) const {
    auto heads = db.list("projects");
    const auto groups = db.list("folders");
    // An open-only touch changes ordering only in the recently opened view.
    // Reuse the existing delegates when all visible data is unchanged.
    const bool opened = projectSortMode()=="opened";
    QCryptographicHash digest(QCryptographicHash::Sha256);
    for (const auto &entry : std::as_const(heads)) {
        auto head = entry.toObject();
        if (!opened) head.remove("openedAt");
        digest.addData(QJsonDocument(head).toJson(QJsonDocument::Compact));
    }
    digest.addData(QJsonDocument(groups).toJson(QJsonDocument::Compact));
    const auto stamp = QString::fromLatin1(digest.result().toHex());
    if (previous == stamp) return {};
    return {{"projects",newest(heads,"updatedAt")},{"folders",groups.toVariantList()},{"stamp",stamp}};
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
QVariantList Studio::styles() const {
    auto rows = db.list("styles").toVariantList();
    // Resolve only local cache keys. Keep URLs out of saved styles and worker requests.
    static const QRegularExpression digest(QStringLiteral("\\A[0-9a-f]{64}\\z"));
    for (auto &value : rows) {
        auto row = value.toMap();
        const auto features = row.value("features").toMap();
        const auto key = features.value("coverHash").toString();
        QString path;
        if (digest.match(key).hasMatch())
            path = directory + "/analysis/style-covers/" + key + ".jpg";
        else {
            // Older untrimmed samples may already have an imported media cover.
            const auto refs = features.value("references").toList();
            for (auto it = refs.crbegin(); it != refs.crend(); ++it) {
                const auto ref = it->toMap();
                const auto hash = ref.value("hash").toString();
                if (!ref.contains("study") || !digest.match(hash).hasMatch()) continue;
                path = directory + "/covers/" + hash + "-v2.png";
                if (QFileInfo(path).isFile()) break;
            }
        }
        row.remove("coverUrl");
        if (!path.isEmpty() && QFileInfo(path).isFile()) row["coverUrl"] = QUrl::fromLocalFile(path);
        value = row;
    }
    return rows;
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
namespace {
QJsonArray visibleChatRows(const QJsonArray&rows){
    QJsonArray visible;
    for(auto v:rows){
        auto row=v.toObject();
        if(row["role"]=="user"&&row["retryBinding"].isObject()&&row["rawUserText"].isString()){
            // The durable owner intent is reused for planning; present
            // exactly the text the human actually typed in this new turn.
            row["text"]=row["rawUserText"];
            row.remove("retryBinding");row.remove("rawUserText");
        }
        if(row["role"]=="user"&&row["ownerProjectRoute"].isObject()&&row["projectRouteRawText"].isString()){
            row["text"]=row["projectRouteRawText"];row.remove("projectRouteRawText");
        }
        row.remove("ownerProjectRoute");
        visible.append(row);
    }
    return visible;
}
}
QVariantList Studio::messages() const {
    return visibleChatRows(db.list("chat/"+scope())).toVariantList();
}
QVariantMap Studio::messagePage(int limit) const {
    const auto s = scope();
    limit = qBound(1, limit, std::numeric_limits<int>::max() - 1);
    auto recent = db.latestMessages(s, limit + 1);
    const bool hasEarlier = recent.size() > limit;
    if (hasEarlier) recent.removeFirst();
    return {{"messages",visibleChatRows(recent).toVariantList()},{"hasEarlier",hasEarlier},
            {"hasQueued", !db.activeMessages(s, false, 1).isEmpty()},
            {"queuePaused",s!="home"&&db.get("paused",s).value("value").toBool()}};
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
void Studio::observeNativeCreativeAuthorityMutation() {
    if(selectedPlanRun)observeSelectedPlan();
    observeSelectedRecognition();
    // One synchronous native mutation boundary; each independent authority
    // retains its own relevant immutable route/owner, no shared write rights.
    observeMixedCompositionAuthority();
    observeLongSourceNativeAuthority();
    observeSourceClock16Authority();
    observeDelegatedCreativeAuthority();
    revokeReadOnlyIntentProposals();
    discardOrdinaryWholeDraft();
}
void Studio::persistPrefs() {
    observeSelectedRecognition();
    revokeNormalRole();
    // prefs has already been changed in memory by the native caller.
    observeNativeCreativeAuthorityMutation();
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
        if(!management&&id!=activeConnectionId()){
            ++flashOriginSendGeneration;
            flashOriginRun.reset(); // Changing away and back cannot revive pending evidence.
            revokeSelectedVoiceGainLease();
            observeMixedCompositionAuthority(true);invalidateDelegatedCreativeProofs(true);
        }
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
#ifdef Q_OS_MACOS
    const ManualSavedOutputMutationGuard snapshotBoundary(this, true);
#endif
    clipSelection = next;
    selection = nextPrimary;
    revokeSelectedVoiceGainLease();
    emit selectionChanged();
}
// Compare only the effective editor route across a synchronous mutation.
// No network, secrets, model catalog, display labels or durable grant.
QStringList Studio::selectedVoiceGainEditorRoute() {
    if(selectedVoiceGainSelectionLease.isEmpty())return {};
    try {
        const auto id=activeConnectionId();
        const auto row=db.get("connections",id);
        if(!id.isEmpty()&&row.value("kind")=="api")
            return {id,chatModel(id,false),row.value("endpoint").toString(),
                    row.value("provider").toString(),row.value("authMode").toString()};
    } catch(const std::exception &) {
        // Loss of proof revokes only this witness, not the settings change.
    }
    revokeSelectedVoiceGainLease();
    return {};
}
void Studio::revokeSelectedVoiceGainLease() {
    if(!selectedVoiceGainSelectionLease.isEmpty()){
        for(auto it=directionalFreshRuns.cbegin();it!=directionalFreshRuns.cend();++it){
            const auto&run=it.value();
            if(run&&run->selectedVoiceGainLease==selectedVoiceGainSelectionLease&&run->monitor)
                run->monitor->cancelled.store(true,std::memory_order_relaxed);
        }
        selectedVoiceGainSelectionLease.clear();
    }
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
    if (!pendingTail.request.isEmpty() && pendingTail.request != text) resetTailPreview();
    selectedPlanDraftChanging(text);
    revokeNormalDraftIntentOnDraftChange(text);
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
        const QScopedValueRollback changingSession(changingHistorySession,true);
        const auto openingSession = ++selectedHistorySession;
        selectedHistoryClock.reset(); // retire even on same-ID reopen; never transfer across workspaces
        QElapsedTimer elapsed;
        elapsed.start();
        const auto readOpened = [&] {
            const auto doc = db.get("documents", id);
            if (doc.isEmpty() || !doc.value("trashedAt").toString().isEmpty()) {
                Diagnostics::record("project.open_failed", {{"projectId", Diagnostics::id(id)}, {"elapsedMs", elapsed.elapsed()},
                                    {"reason", doc.isEmpty() ? "project_missing" : "project_trashed"}}, Diagnostics::Level::Warning);
                require(!doc.isEmpty(), "找不到这个草稿");
                require(doc.value("trashedAt").toString().isEmpty(), "请先在最近删除中恢复这个项目");
            }
            require(doc.value("id") == id, "草稿标识不一致");
            return doc;
        };
        auto d = readOpened();
#ifdef Q_OS_MACOS
        // Includes same-ID reopen. The old epoch is retired before any
        // preview/audio/selection signal can synchronously reenter.
        const ManualSavedOutputMutationGuard snapshotBoundary(this, true);
#endif
        auto nextPrefs = prefs;
        nextPrefs["lastProject"] = id;
        db.transaction([&] {
            require(selectedHistorySession == openingSession && !shuttingDown, "工作区已切换");
            // This recency update must not rewrite the timeline read before
            // BEGIN IMMEDIATE if another window saved while we were opening.
            d = readOpened();
            d["openedAt"] = nowISO();
            db.saveDocument(d);
            db.put("app", "preferences", nextPrefs);
        });
        const auto storageMs = elapsed.elapsed();
        prefs = nextPrefs;
        const bool alreadyOpen = projectId() == id;
        if(!alreadyOpen){observeSelectedPlan(true);observeSelectedRecognition(true);observeMixedCompositionAuthority(true);}
        if(!alreadyOpen){revokeNormalRole();invalidateDirectionalFreshProofs(true);invalidateBinGeometryProofs(true);invalidateDelegatedCreativeProofs(true);FiniteArtifact::revokeForStudio(this);FiniteTiming::revokeForStudio(this);}
        stopLibraryAudio();
        if (!alreadyOpen)
            setSelectedClipId({});
        proxyTimelinePending = false;
        if (!mediaProjectId.isEmpty() && mediaProjectId != id) {
            if (media->scrubbing()) media->endScrub();
            if (media->playing()) media->playPause();
            media->setTimeline({});
        }
        if (selectedHistorySession != openingSession || shuttingDown) return;
        d = readOpened(); // show the latest committed head, not our earlier recency write
        mediaProjectId = id;
        current = d;
        manualEditDocument = d;
        observeNativeCreativeAuthorityMutation();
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
        publishProjectChanged();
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

void Studio::reportPreviewMode(bool fullscreen, bool blocked) {
    if (projectId().isEmpty()) return;
    QJsonObject data{{"projectId", Diagnostics::id(projectId())},
                     {"result", blocked ? "blocked" : fullscreen ? "fullscreen" : "workspace"}};
    if (blocked) data["reason"] = "interaction_locked";
    Diagnostics::record("editor.preview_mode", data);
}

void Studio::reportEditorFocusTransfer(bool transferred, bool locked) {
    if (projectId().isEmpty()) return;
    QJsonObject data{{"projectId", Diagnostics::id(projectId())},
                     {"result", transferred ? "transferred" : "retained"}};
    if (!transferred) data["reason"] = locked ? "interaction_locked" : "focus_unchanged";
    Diagnostics::record("editor.focus_transfer", data,
                        transferred || locked ? Diagnostics::Level::Info : Diagnostics::Level::Warning);
}

void Studio::goHome() {
    safe([&] {
        const QScopedValueRollback changingSession(changingHistorySession,true);
        ++selectedHistorySession;
        selectedHistoryClock.reset(); // retire even on same-ID reopen; never transfer across workspaces
        const auto previous = projectId();
        if (previous.isEmpty()) return;
#ifdef Q_OS_MACOS
        const ManualSavedOutputMutationGuard snapshotBoundary(this, true);
#endif
        observeSelectedPlan(true);
        observeSelectedRecognition(true);
        observeMixedCompositionAuthority(true);
        invalidateDirectionalFreshProofs(true);invalidateBinGeometryProofs(true);invalidateDelegatedCreativeProofs(true);FiniteArtifact::revokeForStudio(this);FiniteTiming::revokeForStudio(this);
        QElapsedTimer elapsed;
        elapsed.start();
        revokeNormalRole();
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
        manualEditDocument = {};
        observeNativeCreativeAuthorityMutation();
        savedAssetRows = {};
        invalidateAssetViews();
        clipView.reset();
        clipIds.reset();
        cutView.reset();
        publishProjectChanged();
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
void Studio::publishProjectChanged(ProjectPresentation *own) {
#ifdef Q_OS_MACOS
    const ManualSavedOutputMutationGuard snapshotBoundary(this, true);
#endif
    ProjectPresentation ordinary;
    // Nested publication always gets a fresh, unprivileged presentation;
    // the outer hint stays retired even if the same document returns.
    if(projectPresentation)projectPresentation->retired=true;
    // Qualify before emit: Qt/QML delivery need not follow native slot order.
    auto *frame=!projectPresentation&&own&&normalRoleProjectPresentationCurrent(*own)?own:&ordinary;
    const QScopedValueRollback guard(projectPresentation,frame);
    emit projectChanged();
}
bool Studio::normalRoleProjectPresentationCurrent(const ProjectPresentation &p) const {
    return !p.retired&&p.saved&&p.run&&!p.job.isEmpty()&&!shuttingDown&&!normalRolePending&&
        p.generation==normalRoleGeneration&&p.epoch==epochs.value(p.job)&&p.job==normalRoleJob&&
        activeJobs.contains(p.job)&&roleCompositionRuns.value(p.job).get()==p.run&&
        selection.isEmpty()&&clipSelection.isEmpty()&&current.value("id")==p.saved->value("id")&&
        current.value("revision")==p.saved->value("revision")&&current.value("clips")==p.saved->value("clips")&&
        savedAssetRows==p.saved->value("assets").toArray();
}
bool Studio::ownNormalRoleProjectPresentation() const {
    return projectPresentation&&normalRoleProjectPresentationCurrent(*projectPresentation);
}
void Studio::refreshProject(const QString &id, bool mediaChanged, const QJsonObject &saved,
                            const std::function<bool()> &ownRoleCatalogPermit, ProjectPresentation *own) {
    if (!id.isEmpty() && current.value("id") == id) {
#ifdef Q_OS_MACOS
        const ManualSavedOutputMutationGuard snapshotBoundary(this, true);
#endif
        const auto previousAssets = current.value("assets");
        const auto previousClips = current.value("clips");
        const auto previousFps = current.value("fps");
        current = saved.isEmpty() ? db.get("documents", id) : saved;
        manualEditDocument = current;
        observeSelectedRecognition();
        observeMixedCompositionAuthority();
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
                // Only this one emit may be derived from the exact native
                // CAS. No marker is active during proxy preparation or
                // subsequent notifications. The first direct receiver takes
                // it, so a nested emission cannot inherit it.
                if(ownRoleCatalogPermit&&!normalRoleOwnAssetSignal&&!saved.isEmpty()&&
                   previousAssets.isArray()&&current.value("assets").isArray()&&
                   withoutPreviewProxyFields(previousAssets)==withoutPreviewProxyFields(current.value("assets"))&&
                   withoutPreviewProxyFields(current.value("assets"))==withoutPreviewProxyFields(saved.value("assets")))
                    normalRoleOwnAssetSignal=ownRoleCatalogPermit;
                emit assetCatalogChanged();
                normalRoleOwnAssetSignal={};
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
        publishProjectChanged(own&&own->saved==&saved?own:nullptr);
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
    require(!isLocked(scope()) || runningFilm(scope()), "AI 正在修改草稿，可以先停止本轮");
}
// Shared readback of immutable receipt/job ownership. Neither the reply nor
// a saved bit alone counts; callers also check the actual Store history.
QJsonObject Studio::flashOriginReceiptForJob(const QJsonObject &job,int index,bool completed) const {
    const auto id=job.value("id").toString(),pid=job.value("projectId").toString(),mid=job.value("messageId").toString();
    if(!flashOriginRequired(job) || id.isEmpty() || pid.isEmpty() || mid.isEmpty() ||
       job.value("scope")!=pid || job.value("status")!=(completed?"completed":"running") ||
       job.value("stage")!="execute" || job.value("index").toInteger(-1)!=index ||
       (index!=0 && index!=1) || (completed && index!=1) || job.value("adviceOnly").toBool() ||
       job.value("outcomeNotVerified").toBool() || job.value("outcomePartial").toBool() ||
       job.value("manager").toBool() || job.value("wantsExport").toBool() || job.value("sourceStudy")!=false ||
       job.value("checkingCompletion").toBool() || !job.value("reviewRevision").toObject().isEmpty() ||
       db.get("jobHeads",id)!=jobSummary(job))return {};
    const auto pin=job.value("singleVisionAtSend").toObject(),whole=job.value("providerWholeScopeAtSend").toObject();
    const auto owner=db.get("chat/"+pid,mid);
    if(pin.size()!=2 || owner.value("role")!="user" || owner.value("id")!=mid ||
       owner.value("status")!=(completed?"done":"running") || owner.value("text")!=job.value("prompt") ||
       owner.value("singleVisionAtSend")!=pin || owner.value("providerWholeScopeAtSend")!=whole ||
       owner.value("connectionId")!=pin.value("connectionId") || job.value("connectionId")!=pin.value("connectionId") ||
       owner.value("requestedModel")!=pin.value("model") || job.value("requestedModel")!=pin.value("model") ||
       !SourceScope::wholeCurrent(job.value("sourceScopeCertificate").toObject(),job,owner,whole) ||
       whole.value("sourcePolicy")!="current_imported")return {};
    const auto commands=job.value("commands").toArray();
    if(commands.size()!=1)return {};
    const auto cmd=commands.first().toObject(),native=without(cmd,{"stepId"});
    const auto sid=cmd.value("stepId").toString(),step=id+"/"+sid;
    if(sid.isEmpty() || native.size()!=2 || native.value("type")!="assembleVideo" ||
       native.value("segments").toArray().isEmpty() || !db.applied(step) || !db.applied("delta/"+pid+"/"+step) ||
       !db.hasSingleActiveAIRoundEdit(pid,id))return {};
    const auto receipt=db.get(flashOriginSpace,id),basis=receipt.value("basis").toObject(),plan=receipt.value("planner").toObject();
    const auto pre=basis.value("beforeRevision").toInteger(-1),post=receipt.value("afterRevision").toInteger(-1);
    const auto observed=receipt.value("observations").toObject();
    const auto ledger=db.get("singleVisionHandoffs",plan.value("ledgerKey").toString());
    if(receipt.value("version")!=1 || receipt.value("state")!="native_committed" || receipt.value("step")!=step ||
       pre<0 || pre>=9007199254740991LL || post!=pre+1 || receipt.value("seq").toInteger(-1)<=0 ||
       basis.value("historyHead").toInteger(-1)<0 ||
       receipt.value("seq").toInteger(-1)<=basis.value("historyHead").toInteger(-1) ||
       receipt.value("patchHash").toString().size()!=64 || receipt.value("afterHash").toString().size()!=64 ||
       basis.value("beforeHash").toString().size()!=64 || basis.value("jobId")!=id || basis.value("projectId")!=pid ||
       basis.value("ownerId")!=mid || basis.value("model")!=pin.value("model") ||
       basis.value("connectionId")!=pin.value("connectionId") || basis.value("ownerHash")!=whole.value("ownerHash") ||
       basis.value("beforeRevision")!=whole.value("revision") || basis.value("historyHead")!=whole.value("historyHead") ||
       basis.value("scopeHash")!=ScopeEvidence::snapshotHash(whole) ||
       basis.value("certificateHash")!=ScopeEvidence::snapshotHash(job.value("sourceScopeCertificate").toObject()) ||
       basis.value("sourceSnapshotHash")!=ScopeEvidence::snapshotHash(whole.value("sources").toObject()) ||
       plan.value("commandHash")!=ScopeEvidence::snapshotHash(native) || plan.value("requests")!=1 || plan.value("frames")!=0 ||
       plan.value("requestHash").toString().size()!=64 || plan.value("receiptHash").toString().size()!=64 ||
       plan.value("receiptSetHash").toString().size()!=64 ||
       observed.isEmpty() || plan.value("observationsHash")!=ScopeEvidence::snapshotHash(observed) ||
       ledger.value("job")!=id || ledger.value("planner")!=true ||
       plan.value("ledgerHash")!=ScopeEvidence::snapshotHash(ledger))return {};
    if(index==0){
        const auto preceding=job.value("stepStartRevision");
        if(job.value("activityStepId")!=sid ||
           (!preceding.isUndefined() && !preceding.isNull() && preceding!=basis.value("beforeRevision")))return {};
    }else{
        const auto verified=job.value("verifiedSteps").toArray();
        const auto stepRecord=verified.size()==1?verified.first().toObject():QJsonObject{};
        if(job.value("stepStartRevision")!=basis.value("beforeRevision") || job.value("savedTimelineEdit")!=true ||
           stepRecord.value("index")!=0 || stepRecord.value("result")!="saved" ||
           stepRecord.value("command")!=native || stepRecord.value("revision")!=receipt.value("afterRevision"))return {};
    }
    if(completed && (job.value("outcomeVerified")!=true || job.value("progress")!=1 ||
        job.value("phase")!="已完成"))return {};
    return receipt;
}

// Opening even the same project retires this session. A matching document
// hash (which ignores openedAt) must not resurrect a consumed worker chain.
bool Studio::flashOriginCommitCurrent(const QJsonObject &job) const {
    const auto run=flashOriginRun;
    const auto id=job.value("id").toString(),pid=job.value("projectId").toString();
    return run && run->consumed && !run->committed.isEmpty() && !shuttingDown && !changingHistorySession &&
        run->session==selectedHistorySession && run->epoch==epochs.value(id) && activeJobs.contains(id) &&
        run->basis.value("jobId")==id && run->basis.value("ownerId")==job.value("messageId") &&
        run->basis.value("projectId")==pid && job.value("scope")==pid && scope()==pid && current.value("id")==pid &&
        run->basis.value("model")==job.value("requestedModel") && run->basis.value("connectionId")==job.value("connectionId") &&
        job.value("connectionId")==activeConnectionId() &&
        !db.get("paused",pid).value("value").toBool();
}

QJsonObject Studio::flashOriginStepReceipt(const QJsonObject &job,int index) const {
    if(!flashOriginCommitCurrent(job))return {};
    const auto run=flashOriginRun;
    const auto id=job.value("id").toString(),pid=job.value("projectId").toString();
    const auto doc=db.get("documents",pid),receipt=flashOriginReceiptForJob(job,index,false);
    const auto tip=db.undoEntries(pid,false,false),history=db.history(pid,2,false);
    if(doc.isEmpty() || receipt.isEmpty() || receipt!=run->committed || tip.size()!=1 || history.isEmpty() ||
       doc.value("revision")!=receipt.value("afterRevision") || !savedEditProject(db,doc) ||
       ScopeEvidence::snapshotHash(doc)!=receipt.value("afterHash"))return {};
    const auto raw=tip.first().toObject(),row=history.first().toObject();
    const auto prior=history.size()==1?QJsonValue(0):history.at(1).toObject().value("seq");
    if(prior!=receipt.value("basis").toObject().value("historyHead") ||
       raw.value("seq")!=receipt.value("seq") || row.value("seq")!=raw.value("seq") ||
       row.value("actor")!="AI" || row.value("roundId")!=id || row.value("undone")!=false ||
       receipt.value("patchHash")!=ScopeEvidence::snapshotHash(QJsonObject{{"patch",raw.value("patch")}}) ||
       db.get("jobs",id)!=job || !sameEditBasis(doc,db.get("documents",pid)) ||
       !savedEditProject(db,doc))return {};
    return receipt;
}

QJsonObject Studio::flashOriginParent(const QString &project) const {
    if(shuttingDown || changingHistorySession || scope()!=project || current.value("id")!=project)return {};
    // Use the existing bounded raw-history read snapshot. No write or lease:
    // this is intentionally not called by the request/worker path.
    return db.readSelectedPlanTail(project,[&](const QJsonObject &live,const QJsonArray &rows,bool capped)->QJsonObject{
        if(capped || rows.isEmpty() || !sameEditBasis(live,manualEditDocument) || !savedEditProject(db,live) ||
           live.value("internalTimelineDraft").toBool() || !live.value("trashedAt").toString().isEmpty())return {};
        const auto root=rows.last().toObject();
        const auto id=root.value("round").toString();
        if(id.isEmpty() || root.value("actor")!="AI" || root.value("undone")!=false || root.value("retired")!=false ||
           root.value("undoOrder")!=0)return {};
        const auto job=db.get("jobs",id);
        if(job.value("projectId")!=project || job.value("scope")!=project)return {};
        const auto receipt=flashOriginReceiptForJob(job,1,true);
        const auto basis=receipt.value("basis").toObject();
        const auto patch=root.value("patch").toArray();
        if(receipt.isEmpty() || basis.value("projectId")!=project || root.value("seq")!=receipt.value("seq") || patch.isEmpty() ||
           ScopeEvidence::snapshotHash(QJsonObject{{"patch",patch}})!=receipt.value("patchHash"))return {};
        const auto predecessor=db.history(project,1,false,{},int(rows.size()));
        const auto prior=predecessor.isEmpty()?QJsonValue(0):predecessor.first().toObject().value("seq");
        if(prior!=basis.value("historyHead"))return {};
        const auto reply=db.selectedPlanTerminalReply(project,id,basis.value("ownerId").toString());
        if(reply.value("role")!="assistant" || reply.value("status")!="done" || !reply.value("execution").isObject())return {};
        const auto r=live.value("revision").toInteger(-1),saved=receipt.value("afterRevision").toInteger(-1);
        if(r<saved || r-saved!=rows.size()-1)return {}; // a replay or an unrecorded edit is not a new lease
        auto after=live;
        if(rows.size()>1){
            SelectedPlanHistory::Index visible;
            SelectedPlanHistory::Manual suffix;
            if(!visible.build(live))return {};
            for(qsizetype i=0;i<rows.size()-1;++i){
                const auto row=rows.at(i).toObject();
                if(row.value("undone")!=false || row.value("retired")!=false || row.value("undoOrder")!=0 ||
                   !suffix.visit(row,visible,after))return {};
            }
            after.insert("revision",receipt.value("afterRevision"));
            after.insert("updatedAt",receipt.value("afterUpdatedAt"));
        }
        if(ScopeEvidence::snapshotHash(after)!=receipt.value("afterHash"))return {};
        auto before=after;
        if(Edit::replay(before,patch,true)!=0 || Edit::diff(before,after)!=patch)return {};
        auto forward=before;
        if(Edit::replay(forward,patch,false)!=0 || forward!=after)return {};
        before.insert("revision",basis.value("beforeRevision"));
        before.insert("updatedAt",basis.value("beforeUpdatedAt"));
        const auto cmd=without(job.value("commands").toArray().first().toObject(),{"stepId"});
        const auto observed=receipt.value("observations").toObject();
        if(ScopeEvidence::snapshotHash(before)!=basis.value("beforeHash") ||
           ScopeEvidence::snapshotHash(QJsonObject{{"assets",live.value("assets")}})!=basis.value("assetsHash") ||
           !flashOriginPicture(before,after,cmd) || flashOriginObservations(job,observed)!=observed)return {};
        return {{"version",1},{"readOnly",true},{"authorization","none"},{"projectId",project},
                {"jobId",id},{"rootSeq",root.value("seq")},{"revision",r},{"documentHash",ScopeEvidence::snapshotHash(live)},
                {"receiptHash",ScopeEvidence::snapshotHash(receipt)}};
    });
}

namespace {
// LegacyScoped verifies the native trim's explicit null speed and span.
// Keep those receipts intact. Only the local preview path preserves the
// original implicit 1x representation, checking every other field below.
QString applyTailCommand(QJsonObject &doc, const QJsonObject &args) {
    const auto original = doc.value("clips").toArray();
    const auto label = Edit::apply(doc, "trim", args);
    auto clips = doc.value("clips").toArray();
    for (int i = 0; i < clips.size() && i < original.size(); ++i) {
        const auto before = original.at(i).toObject();
        if (before.value("id") != args.value("clipId")) continue;
        auto after = clips.at(i).toObject();
        if (after.value("id") == before.value("id") && after.value("sourceDurationMs") == args.value("durationMs")) {
            if (!before.contains("speed") && after.value("speed").isNull()) after.remove("speed");
            if (!before.contains("sourceDurationMs")) after.remove("sourceDurationMs");
            clips[i] = after;
            doc["clips"] = clips;
        }
        break;
    }
    return label;
}

QJsonObject tailAsset(const QJsonObject &doc, const QString &assetId) {
    QJsonObject asset;
    for (const auto &row : doc.value("assets").toArray()) {
        if (row.toObject().value("id") != assetId) continue;
        require(asset.isEmpty(), "素材引用重复");
        asset = row.toObject();
    }
    require(!assetId.isEmpty() && asset.value("kind") == "video" && asset.value("hasAudio") == false &&
            !asset.value("motion").isObject() && !asset.value("missing").toBool(), "请选择独立无声视频");
    return asset;
}
}

void Studio::verifyTail(const TailPreview &p, const QJsonObject &live) {
    if (!p.request.isEmpty()) {
        require(draft() == p.request && attachments().isEmpty() && !selectedPlanActive() &&
                !db.get("paused", projectId()).value("value").toBool(), "预览已失效，请重新预览");
        for (const auto &entry : db.activeJobHeads()) {
            const auto job = entry.toObject();
            if (job.value("projectId") == projectId() || job.value("scope") == projectId())
                require(job.value("status") != "queued" && job.value("status") != "running", "请先完成当前任务");
        }
    }
    require(!shuttingDown && p.session == selectedHistorySession && !p.clipId.isEmpty() &&
            clipSelection == p.selection && projectId() == live.value("id") &&
            sameEditBasis(p.before, live) && sameEditBasis(manualEditDocument, live) &&
            savedEditProject(db, live) && !busy() && !isLocked(projectId()) &&
            db.undoEntries(projectId(), false, false) == p.tip, "预览已失效，请重新预览");
    for (const auto &row : live.value("clips").toArray()) {
        const auto c = row.toObject();
        if (c.value("id") != p.clipId) continue;
        const auto a = tailAsset(live, c.value("assetId").toString());
        require(!p.stamp.isEmpty() && ProposalSourceProof::nativeFileStamp(a.value("path").toString()) == p.stamp,
                "原片已变化或不可用");
        return;
    }
    require(false, "片段已失效");
}

void Studio::resetTailPreview() {
    if (pendingTail.token.isEmpty()) return;
    pendingTail = {};
    emit tailPreviewReset();
}

QVariantMap Studio::previewTailTrim(int shortenMs) {
    return prepareTailTrim(shortenMs, {}, {});
}

QVariantMap Studio::prepareTailTrim(int shortenMs, const QString &target, const QString &request) {
    resetTailPreview();
    QVariantMap result;
    safe([&] {
        require(!target.isEmpty() || clipSelection.size() == 1, "请选择一个片段");
        TailPreview p;
        p.selection = clipSelection;
        p.request = request;
        p.clipId = target.isEmpty() ? clipSelection.first() : target;
        p.session = selectedHistorySession;
        p.before = db.get("documents", projectId());
        p.tip = db.undoEntries(projectId(), false, false);
        auto clips = p.before.value("clips").toArray();
        int index = -1;
        for (int i = 0; i < clips.size(); ++i) {
            if (clips.at(i).toObject().value("id") != p.clipId) continue;
            require(index < 0, "片段引用重复");
            index = i;
        }
        require(index >= 0, "片段已失效");
        auto c = clips.at(index).toObject();
        require(c.value("track") == "video" && !c.value("disabled").toBool() &&
                !c.value("audioDetached").toBool() && c.value("pairId").toString().isEmpty() &&
                c.value("videoLane").toString().isEmpty() && (!c.contains("speed") || c.value("speed").isNull() || c.value("speed") == 1),
                "请选择原速独立主轨片段");
        for (const auto &row : clips) {
            const auto other = row.toObject();
            const auto transition = other.value("transition").toObject();
            require(transition.isEmpty() || (other.value("id") != p.clipId &&
                    transition.value("fromClipId") != p.clipId), "片段含转场");
        }
        const auto asset = tailAsset(p.before, c.value("assetId").toString());
        p.stamp = ProposalSourceProof::nativeFileStamp(asset.value("path").toString());
        verifyTail(p, p.before);
        const auto duration = c.value("durationMs").toInteger(-1);
        const auto start = c.value("startMs").toInteger(-1);
        const auto in = c.value("inMs").toInteger(-1);
        require(shortenMs > 0 && shortenMs < duration && start >= 0 && in >= 0 &&
                asset.value("durationMs").toInteger(-1) - duration >= in &&
                (!c.contains("sourceDurationMs") || c.value("sourceDurationMs") == duration),
                "请核对缩短时长和原片范围");
        const auto length = duration - shortenMs;
        p.args = {{"clipId", p.clipId}, {"durationMs", length}};
        c["durationMs"] = length;
        if (c.contains("sourceDurationMs")) c["sourceDurationMs"] = length;
        clips[index] = c;
        p.expected = p.before;
        p.expected["clips"] = clips;
        auto trial = p.before;
        applyTailCommand(trial, p.args);
        require(trial == p.expected, "修剪会影响其他设置");
        p.token = newId();
        pendingTail = p;
        result = {{"token", p.token}, {"start", start}, {"source", in}, {"before", duration}, {"after", length}};
    });
    Diagnostics::record("edit.tail_preview", {{"result", result.isEmpty() ? "rejected" : "ready"},
                         {"reason", result.isEmpty() ? Diagnostics::errorCode(errorText) : QString{}}});
    return result;
}

void Studio::cancelTailTrim(const QString &token) {
    if (token.isEmpty() || pendingTail.token != token) return;
    resetTailPreview();
    Diagnostics::record("edit.tail_cancelled", {});
}

bool Studio::applyTailTrim(const QString &token) {
    bool saved = false;
    safe([&] {
        require(!token.isEmpty() && pendingTail.token == token, "预览已失效，请重新预览");
        const auto p = std::exchange(pendingTail, TailPreview{});
        const auto id = projectId();
        verifyTail(p, db.get("documents", id));
        saved = edit(id, "trim", p.args, "用户", {}, {}, {}, {}, &p);
        if (saved && !p.request.isEmpty()) {
            if (selectedHistorySession == p.session && projectId() == id && draft() == p.request)
                setDraft({});
            emit conversationChanged();
        }
    });
    Diagnostics::record("edit.tail_apply", {{"result", saved ? "saved" : "rejected"},
                         {"reason", saved ? QString{} : Diagnostics::errorCode(errorText)}});
    return saved;
}

bool Studio::edit(const QString &id, const QString &type, QJsonObject args, const QString &actor,
                  const QString &round, const QString &step,const QJsonObject &typedReceipt,const QJsonObject &scopedAuthorization, const TailPreview *tail) {
    const auto editSession = selectedHistorySession;
    const bool manual = actor == "用户";
    // Asset jobs first check their original source/path at completion. They
    // and other owned rounds retain their own intent scope, not the active tab.
    const bool useView = manual && round.isEmpty() && !id.isEmpty() && current.value("id") == id &&
                         type != "setProxy" && type != "relinkAsset";
    // A synchronous final caption write can arrive during navigation
    // while the retiring editor is still visible. Bind it to that exact
    // basis; a separately queued inactive target still uses durable CAS.
    const QJsonObject view = useView ? manualEditDocument : QJsonObject{};
    const auto viewCurrent = [&] {
        return !shuttingDown && selectedHistorySession == editSession &&
               current.value("id") == id && sameEditBasis(view, manualEditDocument);
    };
    const auto job=actor=="AI"&&!round.isEmpty() ? db.get("jobs",round) : QJsonObject{};
    if(actor=="AI"&&!round.isEmpty()){
        require(!SelectionIntentProposal::marked(db,job)&&db.get(SelectionIntentProposal::space,"job/"+round).isEmpty()&&
            !SourceUnderstandingCatalog::selectedJobReserved(db,round,job)&&
            !SourceUnderstandingCatalog::selectedJobReserved(db,round,db.get("jobHeads",round)),"只读规划不执行剪辑。");
    }
    if (db.applied(step))
        return false;
    const auto before = db.get("documents", id);
    require(!before.isEmpty() && before.value("id") == id, "草稿不存在");
    if (useView) require(viewCurrent() && sameEditBasis(view, before), "草稿已变化，请重开后重试");
#ifdef Q_OS_MACOS
    const ManualSavedOutputMutationGuard snapshotBoundary(this, this->current.value("id") == id);
#endif
    // Existing scoped execution carries its native proof. An ordinary AI
    // write also checks the durable selected-whole marker, including
    // accidental direct repair callers. Typed receipts retain their own gate.
    const bool chosenStyle=!scopedAuthorization.isEmpty()&&SelectedStyleComposition::requested(scopedAuthorization);
    // Independently recognize the durable whole-style marker before
    // native writes, including accidental direct review/repair callers.
    const auto wholeJob=actor=="AI"&&!round.isEmpty()&&typedReceipt.isEmpty()?db.get("jobs",round):QJsonObject{};
    const auto flashRun=flashOriginRun;
    const bool flashOrigin=flashOriginRequired(job) || flashOriginRequired(wholeJob) || (actor=="AI" && flashRun &&
        flashRun->basis.value("jobId")==round);
    const bool wholeStyle=ProviderWholeScope::guardedVisual(scopedAuthorization)||ProviderWholeScope::guardedVisual(db,wholeJob);
    const bool localDirectory=HomeDirectoryBatch::requested(wholeJob);
    require(!wholeStyle||!localDirectory,"目录批量和整片草稿授权冲突。");
    std::shared_ptr<ProposalSourceProof::LiveFile> directorySource;
    if(localDirectory){
        require(actor=="AI"&&wholeJob.value("projectId")==id&&wholeJob.value("status")=="running"&&
            activeJobs.contains(round)&&HomeScope::childCurrent(db,wholeJob),"目录批量授权已变化。");
        const auto input=wholeJob.value("homeDirectoryInput").toObject(),desc=input.value("descriptor").toObject();
        const bool importing=type=="importAssets"&&step==HomeDirectoryBatch::sourceStep(wholeJob)&&
            wholeJob.value("stage")=="prepare"&&before.value("revision")==wholeJob.value("homeChildBasis").toObject().value("initialRevision")&&
            before.value("assets").toArray().isEmpty()&&before.value("clips").toArray().isEmpty()&&
            args.value("assets").toArray().size()==1&&args.value("append").toBool()&&
            args.value("assets").toArray().first().toObject().value("contentId")==input.value("proof").toObject().value("sha256");
        const auto planned=HomeDirectoryBatch::planned(wholeJob,before);
        const bool speaking=type=="voiceClip"&&step==HomeDirectoryBatch::speechStep(wholeJob)&&wholeJob.value("stage")=="execute"&&
            wholeJob.value("index").toInt(-1)==0&&!planned.isEmpty()&&wholeJob.value("commands").toArray()==QJsonArray{planned}&&
            HomeDirectoryBatch::receiptCurrent(db,wholeJob,before,HomeDirectoryBatch::sourceStep(wholeJob))&&
            args.value("text")==planned.value("text")&&args.value("startMs")==planned.value("startMs")&&args.value("caption")==planned.value("caption")&&
            args.value("asset").toObject().value("path")==directory+"/generated/"+round+"/home-directory-speech.wav"&&
            args.value("replaceVoiceClipIds").toArray().isEmpty()&&args.value("alignedCaptions").toArray().isEmpty();
        require(importing||speaking,"目录批量仅允许原片与指定旁白字幕。");
        directorySource=ProposalSourceProof::holdNativeFile(desc.value("path").toString(),desc.value("objectStamp").toString());
        require(bool(directorySource),"目录原片已变化。");
    }

    const auto artifactJob=actor=="AI"&&!round.isEmpty()&&!typedReceipt.isEmpty()?db.get("jobs",round):wholeJob;
    const bool finiteArtifact=FiniteArtifact::requested(artifactJob)||FiniteArtifact::requested(scopedAuthorization);
    if(finiteArtifact)require(!chosenStyle&&!wholeStyle&&!localDirectory&&actor=="AI"&&activeJobs.contains(round)&&
        typedReceipt.isEmpty()&&!scopedAuthorization.isEmpty()&&artifactJob==scopedAuthorization&&scope()==id&&current.value("id")==id&&
        type=="createGraphic"&&step==FiniteArtifact::step(artifactJob)&&
        artifactJob.value("commands").toArray()==QJsonArray{args}&&
        FiniteArtifact::current(this,db,artifactJob,before,epochs.value(round)),"文字标签授权已变化。");
    const bool finiteTiming=FiniteTiming::requested(artifactJob)||FiniteTiming::requested(scopedAuthorization);
    require(type!="finiteTimingNative"||finiteTiming,"仅接受本机片段授权。");
    if(finiteTiming)require(!finiteArtifact&&!chosenStyle&&!wholeStyle&&!localDirectory&&actor=="AI"&&activeJobs.contains(round)&&
        typedReceipt.isEmpty()&&!scopedAuthorization.isEmpty()&&artifactJob==scopedAuthorization&&scope()==id&&current.value("id")==id&&
        type=="finiteTimingNative"&&step==FiniteTiming::step(artifactJob)&&artifactJob.value("commands").toArray()==QJsonArray{args}&&args==FiniteTiming::command(artifactJob)&&
        FiniteTiming::current(this,db,artifactJob,before,epochs.value(round)),"片段授权已变化。");
    const bool scoped=!scopedAuthorization.isEmpty()&&!chosenStyle&&!wholeStyle&&!finiteArtifact&&!finiteTiming;
    QJsonObject wholeSpec;
    if(wholeStyle){
        const auto n=wholeJob.value("index").toInt(-1);const auto commands=wholeJob.value("commands").toArray();
        const auto command=n>=0&&n<commands.size()?commands.at(n).toObject():QJsonObject{};
        wholeSpec=ProviderWholeScope::nativeConstraints(db,wholeJob,before);
        require(!chosenStyle&&actor=="AI"&&wholeJob.value("status")=="running"&&activeJobs.contains(round)&&
            wholeJob.value("projectId")==id&&wholeJob.value("scope")==id&&wholeJob.value("index")==scopedAuthorization.value("index")&&
            wholeJob.value("providerWholeScopeAtSend")==scopedAuthorization.value("providerWholeScopeAtSend")&&
            !wholeSpec.isEmpty()&&WholePurpose::selectedStyleCommand(wholeSpec,command)&&
            step==round+"/"+command.value("stepId").toString()&&type==command.value("type")&&
            without(args,{"stepId"})==without(command,{"stepId"}),
            "整片主画面授权已变化，未修改。");
    }
    const bool sourcePlan=SourceUnderstandingPlanProof::marked(db,wholeJob)||SourceUnderstandingPlanProof::marked(db,scopedAuthorization);
    require(!sourcePlan||(wholeStyle&&wholeSpec.value("sourceUnderstandingPlanSeal")==wholeJob.value("sourceUnderstandingPlanSeal")&&
        sourceUnderstandingPlanLive(wholeJob,before,false)),"原片规划授权已变化。");
    const bool binGeometry=wholeStyle&&wholeSpec.contains("binGeometry");
    QJsonObject geometryDescriptors,geometryBinding,geometrySourceProof;
    BinGeometryProof::Held geometryFiles;
    if(binGeometry){
        const auto proof=wholeJob.value("providerWholeScopeAtSend").toObject();
        geometryDescriptors=BinGeometryProof::descriptors(proof,before);
        geometryBinding=BinGeometryProof::live(this).value(round);
        geometrySourceProof=geometryBinding.value("sourceProof").toObject();
        require(BinGeometryOwner::enabled()&&scope()==id&&current.value("id")==id&&wholeJob.value("status")=="running"&&
            !geometryBinding.isEmpty()&&geometryBinding==BinGeometryProof::binding(wholeJob,before,args,epochs.value(round),geometrySourceProof)&&
            BinGeometryProof::hold(geometryDescriptors,geometrySourceProof,geometryFiles),"原片完整字节或画布授权已变化。");
    }
    const auto scopedJob=scoped?db.get("jobs",round):QJsonObject{};
    if(FiniteSourceFresh::required(artifactJob)||FiniteSourceFresh::required(scopedAuthorization))
        require(scoped&&actor=="AI"&&typedReceipt.isEmpty()&&FiniteSourceFresh::required(scopedJob),"有限原片授权仅接受原生范围步骤。");
    const bool directionalFresh=scoped&&(DirectionalFreshProof::required(scopedJob)||
        DirectionalFreshProof::required(scopedAuthorization)||
        (DirectionalFreshProof::enabled()&&DirectionalFreshProof::directional(scopedAuthorization)));
    const bool finiteFresh=scoped&&(FiniteSourceFresh::required(scopedJob)||FiniteSourceFresh::required(scopedAuthorization)||
        (FiniteSourceFresh::enabled()&&FiniteSourceFresh::candidate(scopedJob.value("scopeAtSend").toObject(),before)));
    require(!(finiteFresh&&directionalFresh),"原片核对授权冲突。");
    const bool sourceFresh=directionalFresh||finiteFresh;
    // This process-local pointer is deliberately not serializable as an
    // authorization. The live map and epoch are checked again in SQLite.
    const auto freshRun=sourceFresh?directionalFreshRuns.value(round):std::shared_ptr<DirectionalFreshRun>{};
    QJsonObject freshReceipt;
    // Keep the exact native object held through db.transaction's commit;
    // POSIX still cannot prohibit arbitrary external writers.
    std::shared_ptr<ProposalSourceProof::LiveFile> freshObject;
    QJsonObject styleJob;
    if(chosenStyle){
        styleJob=db.get("jobs",round);
        const auto index=styleJob.value("index").toInt(-1);const auto commands=styleJob.value("commands").toArray();
        const auto command=index>=0&&index<commands.size()?commands.at(index).toObject():QJsonObject{};
        const auto proof=SelectedStyleComposition::current(db,styleJob,before);
        require(actor=="AI"&&styleJob.value("status")=="running"&&activeJobs.contains(round)&&!proof.isEmpty()&&
            proof==scopedAuthorization.value("selectedStyleProof").toObject()&&SelectedStyleComposition::recordsCurrent(db,styleJob,proof)&&
            styleJob.value("index")==scopedAuthorization.value("index")&&
            step==round+"/"+command.value("stepId").toString()&&type=="trim"&&command.value("type")==type&&
            command.value("clipId")==args.value("clipId")&&command.value("inMs")==args.value("inMs")&&
            command.value("durationMs")==args.value("durationMs")&&SelectedStyleComposition::trimPlan(proof,before,QJsonArray{args}),
            "所选风格的主画面授权已变化。");
    }
    QJsonObject scopeEntry,scopePrior;
    int scopeIndex=-1;
    if(scoped){
        require(actor=="AI"&&scopedJob.value("scopeBoundSteps").isArray()&&
            scopedAuthorization.value("scopeBoundSteps")==scopedJob.value("scopeBoundSteps")&&
            scopedAuthorization.value("scopeAtSend")==scopedJob.value("scopeAtSend")&&
            scopedAuthorization.value("index")==scopedJob.value("index"),"原片段授权已改变。");
        const auto plan=scopedJob["scopeBoundSteps"].toArray();scopeIndex=scopedJob["index"].toInt(-1);
        require(scopeIndex>=0&&scopeIndex<plan.size(),"原片段步骤不存在。");
        scopeEntry=plan.at(scopeIndex).toObject();
        if(scopeIndex>0){
            const auto priorStep=round+"/"+plan.at(scopeIndex-1).toObject()["stepId"].toString();
            if(db.applied("delta/"+id+"/"+priorStep))scopePrior=db.get("scopedWriteReceipts",priorStep);
        }
        require(id==scopedJob["projectId"]&&step==round+"/"+scopeEntry["stepId"].toString()&&
            type==scopeEntry["command"].toObject()["type"]&&
            without(args,{"stepId"})==scopeEntry["command"].toObject()&&
            ScopeEvidence::planBeforeMatches(scopedJob,scopeEntry,scopeIndex,before,scopePrior),
            "原片段授权已改变。");
        if(scopedJob["scopeAtSend"].toObject()["exactLegacyRequired"].toBool()){
            const auto binding=scopedJob["scopeAtSend"].toObject();
            require(scopeEntry["exactLegacy"].toBool()&&scopeIndex==0&&plan.size()==1&&
                scopeEntry["command"]==binding["exactLegacyPlan"].toObject()["command"]&&
                LegacyScoped::beforeMatches(binding,before,scopedJob["prompt"].toString()),
                "原片段或源素材已改变。");
        }
    }
    auto after = before;
    QString label;
    if(finiteTiming){
        after=FiniteTiming::shadow(artifactJob,before);require(!after.isEmpty(),"片段结果超出授权。");
        label=args.value("operation").toObject().value("kind")=="speed"?QStringLiteral("常规变速"):QStringLiteral("添加转场 · 叠化");
    } else if(binGeometry){
        after=Edit::prepareBinGeometry(before,args.value("segments").toArray(),wholeSpec.value("binGeometry").toObject());
        label=QStringLiteral("按明确画布连续编排主轨镜头");
    }else if (type == "trimFilmTail" && actor == "AI") {
        Edit::trimFilmTail(after);
        label = QStringLiteral("清理画面结束后的片段");
    } else if (tail) {
        label = applyTailCommand(after, args);
    } else {
        label = Edit::applyTimelineAction(after, type, args);
        if (label.isEmpty())
            label = Edit::apply(after, type, args);
        else
            Edit::updateFrameRate(after);
    }
    auto patch = Edit::diff(before, after);
    if(finiteArtifact)require(!FiniteArtifact::generatedRow(before,after,without(args,{"stepId"}),patch).isEmpty(),
        "文字标签结果超出授权。");
    if(localDirectory)require(!patch.isEmpty()&&(type=="importAssets"?HomeDirectoryBatch::basePicture(wholeJob,after):
        HomeDirectoryBatch::validSpeechResult(wholeJob,before,after)),"目录批量实际保存范围不符。");
    if(wholeStyle)require(!patch.isEmpty()&&WholePurpose::selectedStyleStepResult(wholeSpec,before,after),
        "整片主画面实际结果超出授权或未发生变化。");
    if(wholeStyle&&wholeSpec.value("emptyCreativeV2")==true){
        const auto cmd=wholeJob.value("commands").toArray().first().toObject();
        require(WholePurpose::emptyCreativeResult(wholeSpec,before,after,cmd),"实际编排超出授权范围");
        WholePurpose::verifyPicture(wholeSpec,before,after);
    }
    if(scoped&&scopeEntry["afterSemanticHash"].isString())
        require(!patch.isEmpty()&&ScopeEvidence::semanticHash(after)==scopeEntry["afterSemanticHash"],"实际片段结果与核对范围不一致。");
    if(scoped&&scopeEntry["exactLegacy"].toBool())
        require(!patch.isEmpty()&&scopeEntry["exactResultHash"].toString().size()==64&&
            LegacyScoped::resultHash(before,after,scopeEntry["command"].toObject())==scopeEntry["exactResultHash"],
            "实际片段结果与核对范围不一致。");
    if(!typedReceipt.isEmpty()){
        require(TypedIntent::enabled()&&actor=="AI"&&!round.isEmpty()&&!step.isEmpty()&&!patch.isEmpty()&&
            typedReceipt["project_id"]==id&&step==round+"/"+typedReceipt["step_id"].toString()&&
            typedReceipt["before_revision"]==before["revision"]&&
            typedReceipt["before_hash"]==TypedIntent::fingerprint(before),"写入前状态已改变");
        after["revision"]=nextEditRevision(before);
        require(typedReceipt["after_revision"]==after["revision"]&&
            typedReceipt["after_hash"]==TypedIntent::fingerprint(after),"原生修改与核验不一致");
    }
    FiniteTiming::HeldSet timingHeld;
    if(sourcePlan){
        const auto run=SourceUnderstandingPlanProof::get(this,round);
        require(run&&run->verifyResult&&run->verifyResult(run->initial,after),"原片规划实际编排待核对。");
    }
    bool alreadyApplied = false;
    QJsonArray manualCommitTip;
    QJsonObject flashBound,flashCommit;
    db.transaction([&] {
        if (db.applied(step)) {
            alreadyApplied = true;
            return;
        }
        const auto live = db.get("documents", id);
        if (tail) {
            verifyTail(*tail, live);
            require(useView && type == "trim" && sameEditBasis(tail->expected, after), "修剪结果与预览不符");
        }
        require(manual ? sameEditBasis(before, live) : before == live, "草稿已变化，请重开后重试");
        if(job.value("filmVersion")==1) {
            const auto active=db.get("jobs",round);
            require(FilmBoard::fresh(active,live),"素材已变化，请重新关联");
            require(activeJobs.contains(round)&&active.value("status")=="running"&&active.value("stage")=="execute"&&
                active.value("projectId")==id&&active.value("filmRevision")==live.value("revision")&&
                active.value("index")==job.value("index")&&!active.value("filmReplan").toBool(),"时间线已变化，请继续剪辑");
        }
        if (useView) {
            require(viewCurrent() && sameEditBasis(view, live), "草稿已变化，请重开后重试");
            require(!isLocked(id) || runningFilm(id), "AI 正在修改草稿，可以先停止本轮");
        }
        if (manual) after.insert("openedAt", live.value("openedAt"));
        const auto previousSeq = manual && !patch.isEmpty() ? editSeq(db.history(id, 1)) : 0;
        if(finiteTiming){
            require(activeJobs.contains(round)&&scope()==id&&db.get("documents",id)==before&&db.get("jobs",round)==artifactJob&&!patch.isEmpty(),"片段保存前已变化。");
            timingHeld=FiniteTiming::consume(this,db,artifactJob,before,epochs.value(round));
            require(FiniteTiming::heldCurrent(timingHeld)&&timingHeld.proof==artifactJob.value("finiteTimingAtSend").toObject().value("sources").toArray(),"原片核对已变化。");
        }
        if(finiteArtifact)require(activeJobs.contains(round)&&scope()==id&&db.get("documents",id)==before&&
            db.get("jobs",round)==artifactJob&&FiniteArtifact::consume(this,db,artifactJob,before,epochs.value(round)),
            "文字标签保存前已变化。");
        if(localDirectory)require(db.get("documents",id)==before&&db.get("jobs",round)==wholeJob&&!db.applied(step)&&
            db.get(HomeDirectoryBatch::receiptSpace(),step).isEmpty()&&HomeScope::childCurrent(db,wholeJob),"目录批量保存前已变化。");
        if(wholeStyle)require(db.get("documents",id)==before&&!db.applied(step)&&activeJobs.contains(round)&&
            db.get("jobs",round)==wholeJob&&ProviderWholeScope::nativeConstraints(db,wholeJob,before)==wholeSpec&&
            db.get("wholeStyleWriteReceipts",step).isEmpty(),"整片主画面在保存前已变化。");
        if(sourcePlan)require(sourceUnderstandingPlanLive(wholeJob,before,false)&&
            wholeSpec.value("sourceUnderstandingPlanSeal")==wholeJob.value("sourceUnderstandingPlanSeal"),"原片规划授权在保存前变化。");
        if(binGeometry)require(scope()==id&&current.value("id")==id&&BinGeometryProof::live(this).value(round)==geometryBinding&&
            geometryBinding==BinGeometryProof::binding(wholeJob,before,args,epochs.value(round),geometrySourceProof)&&
            BinGeometryProof::current(geometryDescriptors,geometryFiles),"原片或画布授权在保存前变化。");
        if(chosenStyle)require(db.get("documents",id)==before&&!db.applied(step)&&activeJobs.contains(round)&&
            db.get("jobs",round)==styleJob&&!SelectedStyleComposition::current(db,styleJob,before).isEmpty(),
            "主画面在保存前已变化。");
        if(scoped)require(db.get("documents",id)==before&&!db.applied(step)&&db.get("scopedWriteReceipts",step).isEmpty(),
            "原草稿已变更，未修改。");
        if(scoped&&SelectedVoiceGain::marked(scopedJob)){
            const auto owner=db.get("chat/"+id,scopedJob.value("messageId").toString());
            // The phase update before this transaction can notify a real
            // selection change or Stop synchronously. Recheck here too.
            require(activeJobs.contains(round)&&db.get("jobs",round)==scopedJob&&current.value("id")==id&&
                activeConnectionId()==scopedJob.value("connectionId").toString()&&!db.get("paused",id).value("value").toBool()&&
                SelectedVoiceGain::current(scopedJob,owner,before,scope(),selection,clipSelection,selectedVoiceGainSelectionLease),
                "配音选区已变化，未修改。");
        }
        // The past receipt only identifies a target. Recheck the still
        // active single native round at the same transaction as this new
        // edit; neither an undone/retired round nor a mutated receipt can
        // authorize an in-flight continuation.
        if(scoped&&PriorReference::scopedRequired(scopedJob))
            require(db.get("jobs",round)==scopedJob&&PriorReference::scopedCurrent(db,scopedJob,before),
                "上轮片段记录已变化，未修改。");
        if(sourceFresh){
            const auto live=db.get("jobs",round);
            require(freshRun&&freshRun->finite==finiteFresh&&freshRun->ready&&freshRun->executing&&!freshRun->consumed&&!patch.isEmpty()&&live==scopedJob&&
                directionalFreshCurrent(round,freshRun,live,before,args)&&
                step==round+"/"+freshRun->binding.value("stepId").toString()&&id==freshRun->binding.value("projectId").toString(),
                "原片完整字节或片段授权已变化，未修改。");
            // Consume only at the actual native transaction. A rollback
            // cannot make this in-memory one-shot writable again.
            const auto desc=finiteFresh?FiniteSourceFresh::descriptor(freshRun->binding):freshRun->binding;
            freshObject=finiteFresh?freshRun->held:ProposalSourceProof::holdNativeFile(desc.value("path").toString(),desc.value("objectStamp").toString());
            require(bool(freshObject)&&(!finiteFresh||ProposalSourceProof::nativeFileCurrent(freshObject,desc.value("path").toString(),desc.value("objectStamp").toString())),"原片对象已变化，未修改。");
            freshRun->consumed=true;
            freshReceipt=finiteFresh?FiniteSourceFresh::receipt(freshRun->binding,freshRun->nonce):DirectionalFreshProof::receipt(freshRun->binding,freshRun->nonce);
            require(!freshReceipt.isEmpty()&&freshReceipt.value("bindingHash")==live.value(finiteFresh?"finiteSourceFreshBindingHash":"directionalFreshBindingHash"),
                "原片核对记录待核实。");
        }
        if(!typedReceipt.isEmpty()){
            require(db.get("documents",id)==before&&!db.applied(step)&&
                db.get("typedIntentReceipts",step).isEmpty()&&PriorReference::basisCurrent(db,typedBasis(db.get("jobs",round))),
                "草稿或写入记录已改变");
        }
        if(flashOrigin){
            require(flashRun && flashOriginRun==flashRun && !flashRun->consumed &&
                flashRun->session==selectedHistorySession && flashRun->epoch==epochs.value(round) &&
                flashRun->basis.value("jobId")==round && flashRun->basis.value("projectId")==id &&
                !flashRun->planner.isEmpty(), "本轮在线回执已失效，未修改。");
            // A native attempt cannot reuse its proof, even on validation or SQLite rollback.
            flashRun->consumed=true;
            const auto actualJob=db.get("jobs",round);
            const auto cmd=without(args,{"stepId"});
            const auto sid=args.value("stepId").toString();
            const auto telemetry=actualJob.value("stepStartRevision");
            // The frozen receipt/transaction owns the revision. An older
            // lexical classifier may not emit this optional progress field.
            require(telemetry.isUndefined() || telemetry.isNull() || telemetry==live.value("revision"),
                "本轮草稿修订待核对，未修改。");
            require(actor=="AI" && type=="assembleVideo" && typedReceipt.isEmpty() && !patch.isEmpty() &&
                flashOriginRequired(job) && actualJob==job && actualJob.value("stage")=="execute" &&
                actualJob.value("index").toInteger(-1)==0 && actualJob.value("commands").toArray()==QJsonArray{args} &&
                actualJob.value("activityStepId")==sid &&
                !sid.isEmpty() && step==round+"/"+sid && !db.hasRoundEdits(id,round) &&
                !db.applied("delta/"+id+"/"+step) && db.get(flashOriginSpace,round).isEmpty() &&
                flashOriginBasis(actualJob,live)==flashRun->basis &&
                flashRun->planner.value("commandHash")==ScopeEvidence::snapshotHash(cmd) &&
                flashOriginPicture(before,after,cmd), "本轮在线回执或草稿已变化，未修改。");
            const auto ledgerKey=flashRun->planner.value("ledgerKey").toString();
            const auto ledger=db.get("singleVisionHandoffs",ledgerKey);
            flashBound=flashOriginObservations(actualJob,flashRun->observations);
            require(!flashBound.isEmpty() && ScopeEvidence::snapshotHash(flashBound)==flashRun->planner.value("observationsHash") &&
                ledger.value("job")==round && ledger.value("planner")==true &&
                ScopeEvidence::snapshotHash(ledger)==flashRun->planner.value("ledgerHash"),
                "本轮画面观察记录待核对，未修改。");
            auto flashSpec=ProviderWholeScope::nativeConstraints(db,actualJob,live);
            require(!flashSpec.isEmpty(), "本轮画面范围待核对，未修改。");
            if(WholePurpose::measuredToneSlots(flashSpec)){
                flashSpec["requireNativeSlotTones"]=true;
                flashSpec["nativeSlotToneFacts"]=ProviderRequest::wholeNativeSlotTones(
                    db,actualJob,flashSpec.value("observedRanges").toObject());
            }
            WholePurpose::verifyPicture(flashSpec,live,after);
        }
        if (!patch.isEmpty()) {
            after["updatedAt"] = nowISO();
            after["revision"] = nextEditRevision(before);
            require(after.value("id") == id, "草稿标识不一致");
            db.saveDocument(after);
            db.record(id, actor, label, round, patch);
            if (manual && autoMemory() && FilmBoard::rememberAppearance(db,after,patch))
                QTimer::singleShot(0,this,&Studio::settingsChanged);
            if (actor=="AI" && (type=="addSticker" || type=="createGraphic" || type=="setSticker") &&
                !after.value("internalTimelineDraft").toBool()) {
                for (const auto &v : after.value("clips").toArray()) {
                    const auto c = v.toObject();
                    if (c.value("track")!="sticker") continue;
                    if (type=="setSticker" ? c.value("id")!=args.value("clipId") :
                        indexOfId(before.value("clips").toArray(),c.value("id").toString())>=0) continue;
                    const auto art = Sticker::find(c.value("stickerId").toString());
                    if (!art) continue;
                    QJsonObject design;
                    for (auto k : {"stickerId","stickerText","stickerColor","stickerTextColor","stickerBackgroundColor",
                            "stickerOpacity","stickerTextOpacity","stickerBackgroundOpacity","stickerRotation","stickerMotion","stickerMotif","stickerExit","stickerExitMode","stickerMotionMs","stickerScale",
                            "stickerWidth","stickerHeight","stickerRadius","stickerPadding","stickerFontSize","graphic"})
                        if (c.contains(k)) design[k]=c.value(k);
                    const auto key="preset-"+ScopeEvidence::snapshotHash(design);
                    const auto name=c.value("stickerText").toString(c.value("graphic").toObject().value("title").toString());
                    db.put("stickerPresets",key,{{"id",key},{"name",name.isEmpty()?QString::fromUtf8(art->name):name},
                        {"category","我的贴纸"},{"keywords","AI 花字 "+QString::fromUtf8(art->name)},
                        {"animated",Sticker::animated(c)},{"design",design}});
                }
            }
            if (manual) {
                manualCommitTip = db.undoEntries(id, false, false);
                const auto row = manualCommitTip.isEmpty() ? QJsonObject{} : manualCommitTip.first().toObject();
                require(previousSeq >= 0 && editSeq(manualCommitTip) > previousSeq &&
                        row.value("patch").toArray() == patch && row.value("label") == label &&
                        db.get("documents", id) == after && savedEditProject(db, after), "保存记录核对失败");
            }
            if (tail && !tail->request.isEmpty()) {
                const auto message = newId();
                recordMessage(id, {{"id", message}, {"role","user"}, {"text",tail->request},
                                   {"localEvidenceOnly",true}, {"status","done"}});
                const auto length = tail->args.value("durationMs").toInteger();
                recordMessage(id, {{"role","assistant"}, {"replyTo",message}, {"status","done"},
                                   {"localEvidenceOnly",true},
                                   {"text",QStringLiteral("已将镜头缩短至 %1 秒，其他内容未改动。")
                                           .arg(length / 1000.0, 0, 'f', 3)}});
                db.erase("draftText",id);
            }
            // The applied-step index is transactional and already crash safe.
            // A receipt is specific to the job step and project, never another
            // command or an unrelated manual/proxy revision.
            if (actor == "AI" && !round.isEmpty() && !step.isEmpty()) {
                db.markApplied("delta/" + id + "/" + step);
                if(finiteTiming){
                    const auto proof=FiniteTiming::receipt(db,artifactJob,before,after,patch);
                    require(!proof.isEmpty()&&db.get(FiniteTiming::receiptSpace(),step).isEmpty(),"片段保存记录待核对。");
                    db.put(FiniteTiming::receiptSpace(),step,proof);
                }
                if(finiteArtifact){
                    const auto proof=FiniteArtifact::receipt(db,artifactJob,before,after,patch);
                    require(!proof.isEmpty()&&db.get(FiniteArtifact::receiptSpace(),step).isEmpty(),"文字标签原生记录待核对。");
                    db.put(FiniteArtifact::receiptSpace(),step,proof);
                }
                if(localDirectory){
                    const auto a=ScopeEvidence::semanticHash(after),b=ScopeEvidence::semanticHash(before);
                    require(a.size()==64&&b.size()==64,"目录批量写入记录待核对。");
                    const auto lineage=db.history(id,1,false),nativeEntries=db.undoEntries(id,false,false);
                    require(lineage.size()==1&&nativeEntries.size()==1&&lineage.first().toObject().value("seq")==nativeEntries.first().toObject().value("seq")&&
                        nativeEntries.first().toObject().value("patch")==patch,"目录批量原生记录待核对。");
                    db.put(HomeDirectoryBatch::receiptSpace(),step,{{"version",1},{"jobId",round},{"projectId",id},{"step",step},
                        {"input",wholeJob.value("homeDirectoryInput")},{"beforeHash",b},{"afterHash",a},{"afterRevision",after.value("revision")},
                        {"seq",lineage.first().toObject().value("seq")},{"patchHash",ScopeEvidence::snapshotHash(QJsonObject{{"patch",patch}})}});
                }
                if(wholeStyle){
                    const auto a=ScopeEvidence::snapshotHash(after),b=ScopeEvidence::snapshotHash(before);
                    require(a.size()==64&&b.size()==64,"整片主画面保存记录待核对。");
                    const QJsonObject marker{{"version",1},{"projectId",id},{"jobId",round},
                        {"proofHash",ScopeEvidence::snapshotHash(wholeJob.value("providerWholeScopeAtSend").toObject())}};
                    const auto priorMarker=db.get("wholeStyleRounds",round);
                    require(priorMarker.isEmpty()||priorMarker==marker,"整片主画面回合记录待核对。");
                    db.put("wholeStyleRounds",round,marker);
                    QJsonObject receipt{{"version",1},{"projectId",id},{"jobId",round},
                        {"index",wholeJob.value("index")},{"proofHash",ScopeEvidence::snapshotHash(wholeJob.value("providerWholeScopeAtSend").toObject())},
                        {"commandHash",ScopeEvidence::snapshotHash(without(args,{"stepId"}))},
                        {"beforeHash",b},{"afterHash",a},{"beforeRevision",before.value("revision")},{"afterRevision",after.value("revision")}};
                    if(sourcePlan)receipt["sourceUnderstandingPlanSeal"]=wholeSpec.value("sourceUnderstandingPlanSeal");
                    if(RecognizedCreativeHost::marked(wholeJob)){
                        const auto semanticRun=SourceUnderstandingPlanProof::get(this,round);
                        require(sourcePlan&&semanticRun&&semanticRun->semanticNativeBinding,
                                "语义草稿授权待核对。");
                        const auto binding=semanticRun->semanticNativeBinding(wholeJob,step,before,after,receipt);
                        require(!binding.isEmpty()&&RecognizedCreativeHost::persistActual(db,wholeJob,step,receipt,binding),
                                "语义草稿保存记录待核对。");
                    }
                    if(binGeometry){
                        const auto prior=TypedIntent::fingerprint(before),next=TypedIntent::fingerprint(after);
                        require(prior.size()==64&&next.size()==64,"画布原生记录待核对。");
                        receipt["binGeometry"]=wholeSpec.value("binGeometry");
                        receipt["geometryBeforeHash"]=prior;receipt["geometryAfterHash"]=next;
                        receipt["geometrySourceProof"]=geometrySourceProof;
                    }
                    db.put("wholeStyleWriteReceipts",step,receipt);
                }
                if(scoped){
                    const auto afterHash=ScopeEvidence::snapshotHash(after);
                    require(afterHash.size()==64,"片段结果无法核实。");
                    const auto beforeHash=ScopeEvidence::snapshotHash(before);
                    require(beforeHash.size()==64,"片段初始状态无法核实。");
                    QJsonObject receipt{{"projectId",id},{"stepId",scopeEntry["stepId"]},
                        {"beforeRevision",before["revision"]},{"beforeHash",beforeHash},
                        {"afterRevision",after["revision"]},{"afterHash",afterHash}};
                    const auto provenance=LegacyScoped::receiptTarget(scopedJob,scopeEntry,after);
                    for(auto it=provenance.constBegin();it!=provenance.constEnd();++it)receipt[it.key()]=it.value();
                    if(scopeEntry["exactLegacy"].toBool()){
                        receipt["exactResultHash"]=scopeEntry["exactResultHash"];
                        const auto target=scopeEntry["command"].toObject()["clipId"].toString();
                        const auto expectedSource=scopedJob["scopeAtSend"].toObject()["exactLegacyPlan"].toObject()["sourceIdentity"].toString();
                        const bool removed=type=="remove";
                        const auto sourceDoc=removed?before:after;
                        require(expectedSource.size()==64&&
                            LegacyScoped::sourceIdentity(sourceDoc,ScopeEvidence::referenceRow(sourceDoc,target))==expectedSource,
                            "源素材已改变，未修改草稿。");
                        receipt["sourceIdentity"]=expectedSource;
                        receipt["exactOwnerTurn"]=scopedJob["messageId"];
                        receipt["exactPromptHash"]=ScopeEvidence::promptHash(scopedJob["prompt"].toString());
                        const auto rows=after["clips"].toArray();
                        const int head=indexOfId(rows,target);
                        QJsonArray actualRows;
                        if(removed){
                            const auto binding=scopedJob.value("scopeAtSend").toObject(),plan=binding.value("exactLegacyPlan").toObject();
                            const auto stamp=LegacyScoped::removedRowStamp(plan);
                            require(head<0&&!stamp.isEmpty()&&plan.value("removalBeforeRow")==ScopeEvidence::referenceRow(before,target),
                                "删除结果无法核实。");
                            receipt["exactRemovedRow"]=stamp;receipt["exactResultRows"]=actualRows;
                            require(LegacyScoped::removalResultCurrent(binding,scopeEntry,receipt,after),"删除范围或原素材已改变。");
                        }else{
                            require(head>=0&&(type!="split"||head+1<rows.size()),"片段结果无法核实。");
                            for(int i=head;i<=head+(type=="split"?1:0);++i){
                                const auto row=rows.at(i).toObject();
                                actualRows.append(QJsonObject{{"id",row["id"]},{"rowHash",ScopeEvidence::snapshotHash(row)}});
                            }
                            receipt["exactResultRows"]=actualRows;
                        }
                    }
                    if(directionalFresh)receipt["directionalSourceProof"]=freshReceipt;
                    if(finiteFresh)receipt["finiteSourceProof"]=freshReceipt;
                    db.put("scopedWriteReceipts",step,receipt);
                }
                if(type=="addClip"&&args["track"]=="audio"){
                    const auto owner=db.get("jobs",round);
                    if(owner["importedMusicAuthority"].isObject()){
                        auto command=args;command["type"]=type;
                        const auto proof=MusicPlacement::receipt(owner,id,round,step,command,before,after);
                        require(!proof.isEmpty()&&db.get("importedMusicReceipts",step).isEmpty(),"配乐写入记录待核对");
                        db.put("importedMusicReceipts",step,proof);
                    }
                }
                // A source-study fact notice can only refer to text actually
                // created/changed in this exact committed step. Persist IDs
                // and hashes in the same transaction, never the raw words.
                if ((type=="subtitle"||type=="voiceClip") && db.get("jobs",round).value("sourceStudy").toBool()) {
                    const auto textReceipt=SpeechEvidence::textWriteReceipt(patch);
                    if(!textReceipt.isEmpty())db.put("factTextReceipts",id+"/"+step,textReceipt);
                }
            }
        }
        db.markApplied(step);
        if(flashOrigin){
            const auto tip=db.undoEntries(id,false,false),head=db.history(id,1,false);
            const auto row=tip.isEmpty()?QJsonObject{}:tip.first().toObject();
            const auto history=head.isEmpty()?QJsonObject{}:head.first().toObject();
            const auto seq=editSeq(tip);
            const auto afterHash=ScopeEvidence::snapshotHash(after),patchHash=ScopeEvidence::snapshotHash(QJsonObject{{"patch",patch}});
            const auto priorSeq=flashRun->basis.value("historyHead").toInteger(-1);
            require(priorSeq>=0 && seq>priorSeq && history.value("seq")==seq && history.value("actor")=="AI" && history.value("roundId")==round &&
                history.value("undone")==false && row.value("patch")==patch &&
                db.hasSingleActiveAIRoundEdit(id,round) && db.applied(step) && db.applied("delta/"+id+"/"+step) &&
                db.get("documents",id)==after && savedEditProject(db,after) && !afterHash.isEmpty() && !patchHash.isEmpty(),
                "本轮在线草稿保存记录待核对。");
            // This proves a native commit only. A later reader must additionally
            // bind the completed same-owner job and active, non-retired history.
            const QJsonObject receipt{{"version",1},{"state","native_committed"},{"basis",flashRun->basis},
                {"step",step},{"seq",seq},{"patchHash",patchHash},{"observations",flashBound},{"planner",flashRun->planner},
                {"afterHash",afterHash},{"afterRevision",after.value("revision")},{"afterUpdatedAt",after.value("updatedAt")}};
            db.put(flashOriginSpace,round,receipt);
            require(db.get(flashOriginSpace,round)==receipt &&
                ProviderRebuild::recordRanges(job.value("providerWholeScopeAtSend").toObject(),job)==
                    job.value("analysisRanges").toObject(),"本轮在线草稿来源保存失败。");
            flashCommit=receipt;
        }
        if(!typedReceipt.isEmpty())db.put("typedIntentReceipts",step,typedReceipt);
        // The worker proved an opened object; sample its current path once
        // more after the native save/receipt but before transaction commit.
        // Detection here rolls back doc, history, delta and proof together.
        // This cannot create a global atomic lock spanning SQLite and the
        // external filesystem (particularly remote/unsupported filesystems).
        if(localDirectory){
            const auto desc=wholeJob.value("homeDirectoryInput").toObject().value("descriptor").toObject();
            require(ProposalSourceProof::nativeFileCurrent(directorySource,desc.value("path").toString(),desc.value("objectStamp").toString()),
                "目录原片在保存时变化，未修改。");
        }
        if(finiteTiming)require(FiniteTiming::heldCurrent(timingHeld),"原片在保存时发生变化，未修改。");
        if(binGeometry)require(BinGeometryProof::current(geometryDescriptors,geometryFiles),"原片在画布保存时变化，未修改。");
        if(sourceFresh){
            const auto desc=finiteFresh?FiniteSourceFresh::descriptor(freshRun->binding):freshRun->binding;
            require(ProposalSourceProof::nativeFileCurrent(freshObject,desc.value("path").toString(),
                desc.value("objectStamp").toString()),"原片在保存时发生变化，未修改。");
        }
    });
    if (alreadyApplied) return false;
    // Keep the original consumed witness through refresh and delayed finish.
    // Never reattach a revoked run, even if the same project is visible again.
    if (flashOrigin && flashRun && flashOriginRun==flashRun) flashRun->committed=flashCommit;
    if (type == "rename" && patch.isEmpty()) feedback("项目名称已保留");
    const bool geometryCurrentAfterCommit=!binGeometry||BinGeometryProof::current(geometryDescriptors,geometryFiles);
    const bool timingAfterCommit=!finiteTiming||FiniteTiming::heldCurrent(timingHeld);
    freshObject.reset();
    if (!patch.isEmpty()) {
        persisted = true;
        if (actor=="AI" && (type=="addSticker" || type=="createGraphic" || type=="setSticker"))
            emit stickerPresetsChanged();
        Diagnostics::record("edit.saved", {{"projectId", Diagnostics::id(id)}, {"jobId", Diagnostics::id(round)},
                             {"command", type}, {"actor", actor == "AI" ? "ai" : "user"}, {"revision", after["revision"]}});
        if (manual) {
            // COMMIT succeeded. A later writer or read error is not a
            // rollback and must never trigger replay of the user command.
            bool verified = false;
            try {
                const bool headBeforeTip = sameEditBasis(after, db.get("documents", id));
                const auto tip = db.undoEntries(id, false, false);
                const bool applied = step.isEmpty() || db.applied(step);
                const bool savedProject = savedEditProject(db, after);
                const auto head = db.get("documents", id);
                verified = headBeforeTip && sameEditBasis(after, head) &&
                           tip == manualCommitTip && applied && savedProject;
                if (verified) after = head;
            } catch (const StoreError &) {
                // Store logs the read error; retain the successful commit.
            }
            if (!verified) {
                Diagnostics::record("edit.readback_pending", {{"projectId", Diagnostics::id(id)},
                                     {"command", type}, {"revision", after["revision"]}}, Diagnostics::Level::Warning);
                if (selectedHistorySession == editSession && !shuttingDown) feedback("已保存，请重开核对");
                return true;
            }
            // An old presentation must not rebind a newly opened same-ID view.
            if (selectedHistorySession != editSession || shuttingDown) return true;
        }
        const auto publishSavedView = [&] {
            if (id != scope() && (type == "importAssets" || type == "dropAssets" || type == "relinkAsset" || type == "pasteClips"))
                prepareProxies(after);
            const bool libraryOnly = type == "removeAssets" || (type == "importAssets" && !args["append"].toBool(true) &&
                (before["clips"].toArray().isEmpty() || (before["width"] == after["width"] &&
                    before["height"] == after["height"] && before["fps"] == after["fps"])));
            refreshProject(id, !libraryOnly && type != "rename" && type != "favorite" && type != "moveProject" &&
                               type != "setWorkRange" && type != "addMarker" && !type.endsWith("ExportSegment") &&
                               type != "clearExportSegments", after);
        };
        if (manual) {
            try {
                publishSavedView();
            } catch (const std::exception &) {
                Diagnostics::record("edit.presentation_pending", {{"projectId", Diagnostics::id(id)},
                                     {"command", type}, {"revision", after["revision"]}}, Diagnostics::Level::Warning);
                if (selectedHistorySession == editSession && !shuttingDown) feedback("已保存，界面请重开");
                return true;
            }
            if (selectedHistorySession != editSession || shuttingDown) return true;
        } else {
            publishSavedView();
            if (flashOrigin && !flashOriginCommitCurrent(job)) return true; // done() closes the running job.
        }
        feedback("已保存 · " + label);
        if ((manual && (selectedHistorySession != editSession || shuttingDown)) ||
            (flashOrigin && !flashOriginCommitCurrent(job))) return true;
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
        if (id == scope() && (!manual || (selectedHistorySession == editSession && !shuttingDown)))
            reportTimelineEdit(id, type, args["clipId"].toString(), actor == "AI", patch);
    }
    // External source bytes and SQLite cannot form a global transaction.
    // A post-commit change is reported as an already-saved result pending
    // verification; it is never relabeled as rolled back.
    if(!geometryCurrentAfterCommit)require(false,"已有画布写入，原片状态待核对。");
    if(!timingAfterCommit&&activeJobs.contains(round))throw std::runtime_error("原片已发生变化，草稿已有写入待核对。");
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
#ifdef Q_OS_MACOS
            const ManualSavedOutputMutationGuard snapshotBoundary(this,
                std::any_of(children.cbegin(), children.cend(), [this](const QJsonObject &doc) {
                    return doc.value("id") == current.value("id");
                }));
#endif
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
        require(!isLocked(id) || (id==scope()&&runningFilm(id)&&!QStringList{"trashProject","relinkAsset","makeProxy","moveProject","restoreProject"}.contains(type)), "AI 正在修改这个项目，可以先停止任务");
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
        const auto id = scope();
        const auto session = selectedHistorySession;
        const auto view = manualEditDocument;
        const auto sameWorkspace = [&] {
            return !shuttingDown && !changingHistorySession && selectedHistorySession == session &&
                   current.value("id") == id;
        };
        const auto before = db.get("documents", id);
        require(sameWorkspace() && view.value("id") == id && sameEditBasis(view, before) &&
                before.value("trashedAt").toString().isEmpty(), "草稿已变化，请重开后重试");
        using EditHistory = Store::EditHistory;
        using Mode = EditHistory::Mode;
        require(!(redoAction && round), "撤重操作不明确");
        const auto mode = redoAction ? Mode::RedoOne : round ? Mode::UndoAIRound : Mode::UndoOne;
        auto prepared = EditHistory::prepare(db, id, mode, before);
        require(!prepared.empty(), redoAction ? "没有可以重做的操作" : "没有可以撤销的操作");
        const auto count = prepared.size();
#ifdef Q_OS_MACOS
        const ManualSavedOutputMutationGuard snapshotBoundary(this, true);
#endif
        QJsonObject expected;
        QJsonArray undoTip, redoTip;
        qsizetype conflicts = 0, preserved = 0;
        bool changed = false;
        db.transaction([&] {
            const auto doc = db.get("documents", id);
            require(sameWorkspace() && sameEditBasis(view, manualEditDocument) &&
                    sameEditBasis(before, doc), "草稿已变化，请重开后重试");
            guardManual();
            const auto operation = std::move(prepared).commit();
            expected = operation.document;
            require(operation.affectedRows == count && expected.value("id") == id &&
                    nextEditRevision(doc) == operation.revision && expected.value("revision") == operation.revision,
                    "撤重保存核对失败");
            conflicts = operation.conflicts;
            preserved = operation.preserved;
            changed = without(expected, {"revision","updatedAt","openedAt"}) !=
                      without(doc, {"revision","updatedAt","openedAt"});
            undoTip = db.undoEntries(id, false, false);
            redoTip = db.undoEntries(id, true, false);
            require(db.get("documents", id) == expected && savedEditProject(db, expected), "撤销保存核对失败");
        });
        persisted = true;
        bool verified = false;
        try {
            const bool headBeforeTips = sameEditBasis(expected, db.get("documents", id));
            const auto undo = db.undoEntries(id, false, false);
            const auto redo = db.undoEntries(id, true, false);
            const bool savedProject = savedEditProject(db, expected);
            const auto head = db.get("documents", id);
            verified = headBeforeTips && sameEditBasis(expected, head) &&
                       undo == undoTip && redo == redoTip && savedProject;
            if (verified) expected = head;
        } catch (const StoreError &) {
            // A failed post-COMMIT read cannot undo the recorded operations.
        }
        Diagnostics::record("edit.replayed", {{"projectId", Diagnostics::id(id)}, {"revision", expected.value("revision")},
                             {"action", redoAction ? "redo" : round ? "undo_round" : "undo"},
                             {"changes", qint64(count)}, {"conflicts", qint64(conflicts)}, {"retained", qint64(preserved)},
                             {"readback", verified ? "current" : "pending"}});
        if (!sameWorkspace()) return;
        if (!verified) {
            feedback("已提交，请重开核对");
            return;
        }
        try {
            refreshProject(id, true, expected);
        } catch (const std::exception &) {
            Diagnostics::record("edit.replay_presentation_pending", {{"projectId", Diagnostics::id(id)},
                                 {"revision", expected.value("revision")}}, Diagnostics::Level::Warning);
            if (sameWorkspace()) feedback("已提交，界面请重开");
            return;
        }
        if (!sameWorkspace()) return;
        if (!changed) {
            feedback("历史已更新，内容未改");
        } else if (preserved || conflicts) {
            feedback(redoAction ? "已部分重做，保留冲突项" : "已部分撤销，保留冲突项");
        } else {
            feedback(redoAction ? "已重做" : round ? "已撤销这轮 AI 剪辑" : "已撤销");
        }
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
    revokeNormalDraftIntentOnDraftChange(QString{});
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
        revokeNormalDraftIntentOnDraftChange(QString{});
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
        revokeNormalDraftIntentOnDraftChange(QString{});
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
    if(selectedRecognition.owner==msg["id"].toString())observeSelectedRecognition();
    if(sourceClock16Lease.generation&&sourceClock16Lease.owner==msg["id"].toString())
        observeSourceClock16Authority();
}
void Studio::setMessageStatus(const QString &s, const QString &id, const QString &state) {
    auto m = db.get("chat/" + s, id);
    if (!m.isEmpty()) {
        if(state=="done"||state=="error"||state=="stopped"){
            if(flashOriginRun && flashOriginRun->project==s && flashOriginRun->owner==id)flashOriginRun.reset();
            longSourceNativeOwnerConfigs.remove(id);FiniteArtifact::revoke(m);FiniteSourceFresh::revoke(m);FiniteTiming::revoke(m);
        }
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
        if(job.value("ordinarySelectedPlanVersion")==1||SelectedVoiceGain::marked(job))message["localEvidenceOnly"]=true;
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

QVariantList Studio::sessionBatches() const {
    QJsonArray rows;
    for (const auto &id : sessionBatchJobs) {
        const auto job = db.get("jobHeads",id);
        if (!job.value("batchId").toString().isEmpty()) rows.append(job);
    }
    return newest(rows,"createdAt");
}

void Studio::expireTrash() {
    safe([&] {
        QStringList expired;
        const auto cutoff = QDateTime::currentDateTimeUtc().addDays(-7);
        for (const auto &value : db.list("projects")) {
            const auto head = value.toObject();
            const auto date = QDateTime::fromString(head.value("trashedAt").toString(), Qt::ISODateWithMs);
            if (date.isValid() && date <= cutoff) expired.append(head.value("id").toString());
        }
        if (!expired.isEmpty()) changeLibraryProjects("expire",expired);
    });
}

bool Studio::changeLibraryProjects(const QString &operation, const QStringList &ids) {
    bool success = false;
    safe([&] {
        const bool automatic = operation == "expire";
        const bool purge = automatic || operation == "purge";
        const bool restore = operation == "restoreProject";
        const bool favorite = operation == "favorite" || operation == "unfavorite";
        require((automatic || projectId().isEmpty()) && !ids.isEmpty() && (purge || restore || favorite || operation=="trashProject"),
                "项目操作无效");
        QSet<QString> blocked, changed;
        for (const auto &value : db.activeJobHeads()) {
            const auto job = value.toObject();
            if (job["status"] != "paused") blocked.insert(job["projectId"].toString());
        }
        blocked.insert(projectId());
        blocked.insert(db.get("app","manualExport")["document"].toObject()["id"].toString());
        const auto cutoff = QDateTime::currentDateTimeUtc().addDays(-7);
        db.transaction([&] {
            for (const auto &id : ids) {
                if (changed.contains(id)) continue;
                if (automatic && blocked.contains(id)) continue;
                require(!id.isEmpty() && !blocked.contains(id),"项目仍有任务在执行");
                const auto before = db.get("documents",id);
                const auto head = db.get("projects",id);
                const auto trashed = before.value("trashedAt").toString();
                require(before["id"]==id && head["id"]==id && head["trashedAt"]==before["trashedAt"] &&
                        !trashed.isEmpty()==(restore || purge),"项目状态已变化");
                if (purge) {
                    const auto when = QDateTime::fromString(trashed, Qt::ISODateWithMs);
                    if (automatic && (!when.isValid() || when>cutoff)) continue;
                    db.purgeTrashedProject(id);
                } else {
                    auto after = before;
                    const auto label = Edit::apply(after, favorite ? QStringLiteral("favorite") : operation,
                                                   {{"enabled",operation=="favorite"}});
                    const auto patch = Edit::diff(before,after);
                    if (patch.isEmpty()) continue;
                    after["updatedAt"]=nowISO();
                    after["revision"]=nextEditRevision(before);
                    db.saveDocument(after);
                    db.record(id,"用户",label,{},patch);
                }
                changed.insert(id);
            }
        });
        success = true;
        if (changed.isEmpty()) return;
        if (purge) {
            for (const auto &id : changed) pendingDrafts.remove(id);
            emit conversationChanged();
            emit jobsChanged();
            emit settingsChanged();
        }
        emit libraryChanged();
        Diagnostics::record("library.projects_changed",{{"operation",operation},{"count",changed.size()}});
    });
    if (!success) Diagnostics::record("library.change_failed",{{"reason","selection_unavailable"},{"count",ids.size()}},
                                      Diagnostics::Level::Warning);
    return success;
}
