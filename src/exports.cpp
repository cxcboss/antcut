#include "selectionintentproposal.h"
#include "common.h"
#include "core/diagnostics.h"
#include "core/edits.h"
#include "core/exportselection.h"
#include "core/files.h"
#include "media/finishanalysis.h"
#include "media/mediaengine.h"
#include "studio.h"
#include "scopeevidence.h"
#include <QScopeGuard>
#ifdef Q_OS_MACOS
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QFutureWatcher>
#include <QThread>
#include <QtConcurrent>
#include <utility>
#endif
#include <algorithm>

namespace {
bool absoluteManualExportPath(const QString &path) {
    return path.endsWith(".mp4", Qt::CaseInsensitive) && ExportSelection::absoluteMediaPath(path);
}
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
#ifdef Q_OS_MACOS
    if (manual && (manualVideoNoteForExport(id) || (manualSavedOutputOwner && manualSavedOutputOwner->capture &&
        manualSavedOutputOwner->capture->binding().exportId == id)))
        invalidateManualSavedOutputScope();
#endif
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
        sessionJobExports.insert(id);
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
    if(SelectionIntentProposal::marked(db,job)){failJob(job.value("id").toString(),"只读规划不导出。");return;}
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
    // finishJob releases the parent's large export document. Persist
    // only the host-minted hashes of the independently frozen child
    // render snapshots, so their native export remains authorized.
    QJsonArray childProofs;
    for(auto v:parts){
        const auto part=v.toObject(),snapshot=exportSnapshot(doc,part);
        const auto partHash=ScopeEvidence::snapshotHash(part),snapshotHash=ScopeEvidence::snapshotHash(snapshot);
        require(partHash.size()==64&&snapshotHash.size()==64,"导出片段范围待核对");
        childProofs.append(QJsonObject{{"version",1},{"projectId",doc["id"]},
            {"partHash",partHash},{"snapshotHash",snapshotHash}});
    }
    job["exportChildProofs"]=childProofs;
    db.transaction([&] {
        db.put("jobs", id, job);
        db.put("jobHeads", id, jobSummary(job));
        sessionJobExports.insert(id);
        saveExportTasks(doc, parts, {{"scope", job["scope"]}, {"messageId", job["messageId"]},
                                    {"exportParentJobId",id},{"homeManagerId", job["homeManagerId"]}});
    });
    emit jobsChanged();
    queueAdvance(id);
}

QVariantList Studio::exportTasks() const {
    return exportRows(false);
}

QVariantList Studio::sessionExports() const {
    return exportRows(true);
}

QVariantList Studio::exportRows(bool sessionOnly) const {
    QJsonArray rows, heads;
    if (sessionOnly) {
        for (const auto &id : sessionManualExports)
            if (auto row = db.manualExportRecord(id); row && !row->isEmpty()) rows.append(*row);
        for (const auto &id : sessionJobExports) heads.append(db.get("jobHeads", id));
    } else {
        rows = db.manualExportRows();
        heads = db.list("jobHeads");
    }
    const auto markerBody = db.manualExportMarkerBody();
    const auto currentId = markerBody ? QJsonDocument::fromJson(*markerBody).object().value("id").toString() : QString{};
    for (qsizetype i = 0; i < rows.size(); ++i) {
        auto row = rows.at(i).toObject();
        if (row["status"] != "running")
            continue;
        if (!currentId.isEmpty() && row["id"].toString() == currentId) {
            row["progress"] = media->exporting() ? media->exportProgress() : 0.;
        } else {
            // A retired marker must not leave an old row looking active.
            // This is presentation only; leave the original row untouched.
            row["status"] = "paused";
            row["error"] = "旧导出待核对";
        }
        rows.replace(i, row);
    }
    for (const auto &entry : std::as_const(heads)) {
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

#ifdef Q_OS_MACOS
void Studio::exportTo(const QUrl &url) {
    if (manualSavedOutputWorkspace || manualSavedOutputOwner || manualVideoUi)
        invalidateManualSavedOutputScope();
    exportToInternal(url, nullptr);
}
QString Studio::beginManualSavedOutputDialogScope() {
    auto *app = QCoreApplication::instance();
    if (QThread::currentThread() != thread() || !app || app->thread() != thread() || shuttingDown ||
        manualSavedOutputClosing || manualSavedOutputMutating)
        return {};
    invalidateManualSavedOutputScope();
    const auto project = current.value("id").toString();
    const auto revision = current.value("revision").toInteger(-1);
    if (project.isEmpty() || project == "home" || revision < 0 || current.value("internalTimelineDraft").toBool() ||
        !current.value("trashedAt").toString().isEmpty())
        return {};
    // Installed only for a real private dialog. No work at normal startup.
    if (!manualSavedOutputQuit)
        manualSavedOutputQuit = connect(app, &QCoreApplication::aboutToQuit, this, [this] {
            manualSavedOutputClosing = true;
            invalidateManualSavedOutputScope();
        }, Qt::DirectConnection);
    if (!manualSavedOutputQuit)
        return {};
    manualSavedOutputWorkspace = std::make_shared<const ManualSavedOutputWorkspaceEpoch>(
        ManualSavedOutputWorkspaceEpoch{newId()});
    const auto nonce = newId();
    manualSavedOutputDialog = ManualSavedOutputDialogScope{manualSavedOutputWorkspace, nonce, project,
        revision, ManualSavedOutputMac::Window::start()};
    return nonce;
}

void Studio::abandonManualSavedOutputDialogScope(const QString &scopeNonce) noexcept {
    if (QThread::currentThread() == thread() && manualSavedOutputDialog && !scopeNonce.isEmpty() &&
        manualSavedOutputDialog->nonce == scopeNonce)
        invalidateManualSavedOutputScope();
}

Studio::ManualSavedOutputDialogAcceptance Studio::acceptManualSavedOutputDialog(
    const QString &scopeNonce, const QUrl &nativeUrl, bool approvedThisSave,
    ManualSavedOutputMac::Consumer consume, ManualSavedOutputMac::Completion complete) {
    using DialogStatus = ManualSavedOutputDialogAcceptance::Status;
    using AgeState = ManualSavedOutputMac::Window::State;
    if (QThread::currentThread() != thread() || shuttingDown || manualSavedOutputClosing ||
        scopeNonce.isEmpty() || !manualSavedOutputDialog || manualSavedOutputDialog->nonce != scopeNonce)
        return {};
    // Consume before inspecting the reply. A stale callback cannot even cause
    // an ordinary export of a replacement project, or publish an old failure.
    const auto dialog = *std::exchange(manualSavedOutputDialog, std::nullopt);
    const auto epoch = dialog.workspace.lock();
    if (manualSavedOutputMutating || !epoch || epoch != manualSavedOutputWorkspace ||
        current.value("id") != dialog.projectId || current.value("revision").toInteger(-1) != dialog.revision)
        return {};
    const auto selected = nativeUrl.toLocalFile();
    if (!nativeUrl.isValid() || !nativeUrl.isLocalFile() || !nativeUrl.authority().isEmpty() ||
        nativeUrl.hasQuery() || nativeUrl.hasFragment() || !selected.startsWith('/') ||
        selected.startsWith("//") || selected.endsWith('/') || selected.contains(QChar::Null))
        return {};
    // Only a proven age expiry can downgrade the opt-in. A bad clock
    // never admits a checked callback or manufactures an expiry.
    const auto age = approvedThisSave ? dialog.age.state() : AgeState::Current;
    if (age == AgeState::Invalid)
        return {};
    const auto saveNormally = [&] {
        // As in exportTo, revoke every read authority before ordinary export.
        // Retain only this sheet's transient UI to explain the downgrade.
        // Any subsequent invalidation (including reentry) retires it too.
        invalidateManualSavedOutputScope(dialog.nonce);
        exportToInternal(nativeUrl, nullptr);
    };
    if (age == AgeState::Expired) {
        saveNormally();
        return {DialogStatus::OptInExpired, {}};
    }
    // No authority for an auto-appended extension or a normalized alternative.
    // A current ordinary Save still uses the original export path and rules.
    if (!approvedThisSave || !consume || !complete ||
        !absoluteManualExportPath(selected) || QDir::cleanPath(selected) != selected ||
        QUrl::fromLocalFile(selected) != nativeUrl) {
        saveNormally();
        return {DialogStatus::NotAdmitted, {}};
    }
    std::unique_ptr<ApprovedManualOutputSnapshot> approval;
    try {
        approval.reset(new ApprovedManualOutputSnapshot(epoch, dialog.nonce, dialog.projectId, selected,
                                                       dialog.revision, std::move(consume), std::move(complete)));
    } catch (...) {
        saveNormally();
        return {DialogStatus::NotAdmitted, {}};
    }
    auto runNonce = exportToWithApprovedOutputSnapshot(nativeUrl, std::move(approval));
    if (runNonce.isEmpty())
        return {DialogStatus::NotAdmitted, {}};
    return {DialogStatus::Admitted, std::move(runNonce)};
}

QString Studio::exportToWithApprovedOutputSnapshot(const QUrl &url, std::unique_ptr<ApprovedManualOutputSnapshot> approval) {
    const QPointer<Studio> guard(this);
    exportToInternal(url, approval.get());
    if (!guard || !approval || approval->acceptedRunNonce.isEmpty())
        return {};
    const auto owner = manualSavedOutputOwner;
    if (!owner || !owner->capture || owner->capture->binding().nonce != approval->acceptedRunNonce)
        return {};
    owner->admitting = false;
    queueManualSavedOutputDelivery(owner);
    if (manualSavedOutputClosing || shuttingDown || owner->workspace != manualSavedOutputWorkspace ||
        manualSavedOutputOwner != owner)
        return {};
    return approval->acceptedRunNonce;
}
void Studio::exportToInternal(const QUrl &url, ApprovedManualOutputSnapshot *approval) {
#else
void Studio::exportTo(const QUrl &url) {
#endif
    safe([&] {
        guardManual();
        auto requested = url.toLocalFile();
        if (requested.isEmpty())
            return;
        require(!requested.contains(QChar(u'\0')), "请选择有效导出位置");
        if (!requested.endsWith(".mp4", Qt::CaseInsensitive))
            requested += ".mp4";
        // Resolve once, before validation and any reentrant notification.
        const auto path = QFileInfo(requested).absoluteFilePath();
        require(absoluteManualExportPath(path), "请选择有效导出位置");
        const QFileInfo target(path);
        require(!target.exists() && !target.isSymLink(), "该文件名已存在，请选择新名称");
        require(!current["clips"].toArray().isEmpty(), "时间线为空");
        require(!shuttingDown && !manualExportRun && !media->exporting() && renderers.isEmpty(), "已有导出进行中");
        const auto document = db.get("documents", scope());
        const auto range = document["workRange"].toObject();
        auto snapshot = exportSnapshot(document, range.isEmpty() ? QJsonObject{} :
                                       QJsonObject{{"range", ExportSelection::range(document, range)}});
        const auto id = newId();
        const QJsonObject marker{{"id", id}, {"document", snapshot}, {"path", path}};
        const auto row = exportRecord(snapshot, path, id);
        const auto run = std::make_shared<ManualExportRun>(ManualExportRun{
            QPointer<MediaEngine>(media), marker, row, QJsonDocument(marker).toJson(QJsonDocument::Compact), path, false});
        db.transaction([&] {
            // No reentrant start or pre-recovery save may replace the pending marker.
            require(!db.manualExportMarkerBody(), "旧导出待恢复，请重开应用");
            require(!db.manualExportRecord(id), "导出记录已存在");
            db.put("exports", id, row);
            db.put("app", "manualExport", marker);
        });
        sessionManualExports.insert(id);
#ifdef Q_OS_MACOS
        if (approval)
            prepareManualSavedOutput(run, document, *approval);
#endif
        beginManualExport(run);
    });
}

bool Studio::manualExportCurrent(const std::shared_ptr<ManualExportRun> &run) const {
    return run && manualExportRun == run && run->engine && run->engine.data() == media && !shuttingDown &&
           db.manualExportMarkerBody() == std::optional<QByteArray>{run->markerBody} &&
           db.manualExportRecord(run->record.value("id").toString()) == std::optional<QJsonObject>{run->record};
}

void Studio::beginManualExport(const std::shared_ptr<ManualExportRun> &run) {
    require(!shuttingDown && !manualExportRun, "已有导出进行中");
    // Bind before any notifying signal. These Studio signals precede the
    // existing media busy/cancel state. A dispatch error preserves the marker
    // for cold recovery instead of guessing an export result.
    manualExportRun = run;
    const QPointer<Studio> guard(this);
    auto retireOnFailure = qScopeGuard([guard, run] {
        if (guard && guard->manualExportRun == run)
            guard->manualExportRun.reset();
#ifdef Q_OS_MACOS
        if (guard)
            guard->finishManualSavedOutputExport(run->savedOutput);
#endif
    });
    require(manualExportCurrent(run), "导出记录已变化");
    const auto &path = run->absolutePath;
    const auto snapshot = run->marker.value("document").toObject();
    const auto id = run->record.value("id").toString();
    if (run->recovered) {
        Diagnostics::record("export.recovered", {{"exportId", Diagnostics::id(id)}, {"projectId", Diagnostics::id(snapshot["id"])}});
        if (QFileInfo::exists(path)) {
            const bool readable = MediaEngine::probe(path)["durationMs"].toInteger() > 0;
            finishManualExport(run, readable ? path : QString{},
                               readable ? QString{} : QStringLiteral("待恢复的导出位置已有文件"));
            return;
        }
        Diagnostics::record("export.interrupted", {{"exportId", Diagnostics::id(id)}, {"projectId", Diagnostics::id(snapshot["id"])}});
        finishManualExport(run, {}, QStringLiteral("上次导出已中断，请手动重新导出"));
        return;
    } else {
        Diagnostics::record("export.started", {{"exportId", id}, {"projectId", Diagnostics::id(snapshot["id"])},
                            {"width", snapshot["width"].toInt()}, {"height", snapshot["height"].toInt()},
                            {"fps", snapshot["fps"].toDouble()}, {"clipCount", snapshot["clips"].toArray().size()}});
        emit exportsChanged();
        if (!guard)
            return;
        feedback("正在导出");
    }
    if (!guard)
        return;
    require(manualExportCurrent(run), "导出记录已变化");
    // Do not preempt a queue renderer admitted during the start notifications.
    if (!run->recovered && !renderers.isEmpty()) {
        finishManualExport(run, {}, QStringLiteral("已有导出进行中"));
        return;
    }
#ifdef Q_OS_MACOS
    if (const auto owner = run->savedOutput) {
        auto capture = manualSavedOutputOwner == owner && !owner->retired ? owner->capture : nullptr;
        run->engine->exportProjectImpl(snapshot, path, [guard, run](const QString &output, const QString &error) {
            if (guard)
                guard->finishManualExport(run, output, error);
            if (guard)
                guard->finishManualSavedOutputExport(run->savedOutput);
        }, std::move(capture));
        retireOnFailure.dismiss();
        return;
    }
#endif
    run->engine->exportProjectImpl(snapshot, path, [guard, run](const QString &output, const QString &error) {
        if (guard)
            guard->finishManualExport(run, output, error);
    });
    retireOnFailure.dismiss();
}

void Studio::finishManualExport(const std::shared_ptr<ManualExportRun> &run, const QString &path, const QString &error) {
    if (!run || manualExportRun != run || run->settling || shuttingDown)
        return;
    run->settling = true;
    const QPointer<Studio> guard(this);
#ifdef Q_OS_MACOS
    if (!error.isEmpty() && run->savedOutput && run->savedOutput->capture)
        run->savedOutput->capture->abandon();
    const auto snapshotSettlement = qScopeGuard([guard, run] {
        // R4's own scope guard runs first. Defer any private completion.
        if (guard)
            guard->finishManualSavedOutputExport(run->savedOutput);
    });
#endif
    const auto retire = qScopeGuard([guard, run] {
        if (guard && guard->manualExportRun == run)
            guard->manualExportRun.reset();
    });
    safe([&] {
        require(error.isEmpty() ? !path.isEmpty() && path == run->absolutePath : path.isEmpty(),
                "导出返回位置不符");
        const auto id = run->record.value("id").toString();
        auto row = run->record;
        row["status"] = error.isEmpty() ? "completed" : error.contains("取消") ? "cancelled" : "failed";
        row["finishedAt"] = nowISO();
        row["progress"] = error.isEmpty() ? 1. : 0.;
        if (!error.isEmpty())
            row["error"] = error;
        db.transaction([&] {
            require(manualExportCurrent(run), "导出记录已变化");
            db.put("exports", id, row);
            db.erase("app", "manualExport");
        });
        Diagnostics::record("export.finished", {{"exportId", Diagnostics::id(id)}, {"projectId", Diagnostics::id(row["projectId"])},
                            {"status", row["status"]}, {"reason", error.isEmpty() ? QString{} : Diagnostics::errorCode(error)}},
                            row["status"] == "failed" ? Diagnostics::Level::Error : Diagnostics::Level::Info);
        emit exportsChanged();
        if (!guard)
            return;
        if (error.isEmpty())
            feedback("已导出 · " + path);
        else
            failure(error);
#ifdef Q_OS_MACOS
        if (guard && run->savedOutput)
            guard->finishManualSavedOutput(run, row, error);
#endif
    });
}

void Studio::restoreManualExport() {
    // A damaged manual recovery must not abort the general startup pump.
    safe([&] {
        if (shuttingDown || manualExportRun || media->exporting())
            return;
        auto body = db.manualExportMarkerBody();
        if (!body)
            return;
        auto marker = QJsonDocument::fromJson(*body).object();
        const auto savedPath = marker.value("path").toString();
        const auto snapshot = marker.value("document").toObject();
        const auto projectId = snapshot.value("id").toString();
        const auto idValue = marker.value("id");
        auto id = idValue.toString();
        std::optional<QJsonObject> record;
        bool sawRecordSlot = false;
        QString reason;
        QString path;
        if (marker.isEmpty() || (!idValue.isUndefined() && !idValue.isString()) ||
            projectId.isEmpty()) {
            reason = "invalid_marker";
        } else if (!ExportSelection::recoverableSnapshot(snapshot)) {
            reason = "invalid_snapshot";
        } else if (!absoluteManualExportPath(savedPath)) {
            // A legacy relative spelling cannot recover its original cwd.
            reason = "invalid_destination";
        } else {
            path = QFileInfo(savedPath).absoluteFilePath();
            if (!absoluteManualExportPath(path)) {
                reason = "invalid_destination";
            } else {
                const auto project = db.get("projects", projectId);
                if (project.value("id") != projectId || !project.value("trashedAt").toString().isEmpty())
                    reason = "project_unavailable";
            }
        }
        if (reason.isEmpty() && !id.isEmpty()) {
            record = db.manualExportRecord(id);
            sawRecordSlot = true;
            if (record && (record->value("id") != id || record->value("projectId") != projectId ||
                           record->value("path").toString() != savedPath || record->value("status") != "running"))
                reason = "record_mismatch";
        }
        if (reason.isEmpty()) {
            // Metadata checks only after the stored binding is coherent.
            const QFileInfo target(path);
            if (target.isSymLink() || (target.exists() && !target.isFile()))
                reason = "unsafe_destination";
        }
        if (!reason.isEmpty()) {
            const auto archiveId = newId();
            db.transaction([&] {
                require(!manualExportRun && (!sawRecordSlot || db.manualExportRecord(id) == record) &&
                        db.isolateManualExportMarker(archiveId, *body), "旧导出记录已变化");
            });
            Diagnostics::record("export.recovery_isolated",
                                {{"exportId", Diagnostics::id(id)}, {"archiveId", Diagnostics::id(archiveId)}, {"reason", reason}},
                                Diagnostics::Level::Warning);
            const QPointer<Studio> guard(this);
            failure("旧导出待核对，请另存为");
            if (guard)
                emit exportsChanged();
            return;
        }

        // Retain the upstream missing-id/absent-row compatibility for an
        // otherwise sane legacy marker. An existing empty or malformed row was
        // isolated above. No recovery result grants a verification capability.
        if (!record) {
            if (id.isEmpty())
                id = newId();
            marker["id"] = id;
            marker["path"] = path;
            record = exportRecord(snapshot, path, id);
            db.transaction([&] {
                require(db.manualExportMarkerBody() == body && !db.manualExportRecord(id), "旧导出记录已变化");
                db.put("exports", id, *record);
                db.put("app", "manualExport", marker);
            });
            body = QJsonDocument(marker).toJson(QJsonDocument::Compact);
        }
        beginManualExport(std::make_shared<ManualExportRun>(ManualExportRun{
            QPointer<MediaEngine>(media), marker, *record, *body, path, true}));
    });
}

#ifdef Q_OS_MACOS
namespace {
QString manualSnapshotStatus(ManualSavedOutputMac::Status status) {
    using S = ManualSavedOutputMac::Status;
    switch (status) {
    case S::Unsupported: return QStringLiteral("unsupported");
    case S::Changed: return QStringLiteral("changed");
    case S::TooLarge: return QStringLiteral("too_large");
    case S::Cancelled: return QStringLiteral("cancelled");
    case S::Expired: return QStringLiteral("expired");
    case S::IoFailed: return QStringLiteral("io_failed");
    case S::ConsumerRejected: return QStringLiteral("consumer_rejected");
    case S::SnapshotObserved: return QStringLiteral("snapshot_observed");
    case S::Unavailable: return QStringLiteral("unavailable");
    }
    return QStringLiteral("unavailable");
}
QJsonObject manualSnapshotHead(const Store &db, const QString &project) {
    const auto active = db.undoEntries(project, false, false);
    if (active.isEmpty())
        return {{"seq", 0}, {"patch", QJsonArray{}}};
    const auto head = active.first().toObject();
    if (active.size() != 1 || head.value("seq").toInteger(-1) <= 0 || head.value("patch").toArray().isEmpty())
        return {};
    return head;
}
QString manualExactHash(const QJsonObject &object) {
    // ScopeEvidence normally omits a top-level openedAt. Bind even that field
    // for this one workspace, and keep its existing bounded serialization.
    return object.isEmpty() ? QString{} : ScopeEvidence::snapshotHash({{"exact", object}});
}
QString manualSnapshotReceipt(const ManualSavedOutputMac::Binding &b, const QJsonObject &row) {
    const auto rowHash = manualExactHash(row);
    if (rowHash.isEmpty() || row.value("id") != b.exportId || row.value("projectId") != b.projectId ||
        row.value("path") != b.destination || row.value("status") != "completed" ||
        row.value("finishedAt").toString().isEmpty() || row.value("progress") != 1 || row.contains("error"))
        return {};
    return ScopeEvidence::snapshotHash({{"version", 1}, {"exportId", b.exportId}, {"runNonce", b.nonce},
        {"projectId", b.projectId}, {"revision", b.revision}, {"headSeq", b.headSeq}, {"headHash", b.headHash},
        {"documentHash", b.documentHash}, {"markerHash", b.markerHash}, {"renderHash", b.renderHash},
        {"rowHash", rowHash}});
}
}

Studio::ManualSavedOutputMutationGuard::ManualSavedOutputMutationGuard(Studio *s, bool active) noexcept
    : studio(active ? s : nullptr), previous(active && s->manualSavedOutputMutating) {
    if (studio) {
        studio->manualSavedOutputMutating = true;
        studio->invalidateManualSavedOutputScope();
    }
}
Studio::ManualSavedOutputMutationGuard::~ManualSavedOutputMutationGuard() {
    if (studio) {
        studio->manualSavedOutputMutating = previous;
        if (!previous)
            studio->queueManualSavedOutputDelivery(studio->manualSavedOutputOwner);
    }
}

void Studio::prepareManualSavedOutput(const std::shared_ptr<ManualExportRun> &run, const QJsonObject &document,
                                     ApprovedManualOutputSnapshot &approval) noexcept {
    namespace C = ManualSavedOutputMac;
    if (manualSavedOutputOwner || manualSavedOutputMutating || shuttingDown || manualSavedOutputClosing ||
        !approval.completion || !approval.window.current() || !run || run->recovered || db.writeTransactionActive())
        return;
    QFutureWatcher<void> *watcher = nullptr;
    try {
        const auto project = document.value("id").toString();
        const auto revision = document.value("revision").toInteger(-1);
        if (!run->engine || run->engine.data() != media || media->thread() != thread() ||
            !approval.workspace || approval.workspace != manualSavedOutputWorkspace ||
            approval.dialogNonce.isEmpty() || project.isEmpty() || project != scope() || project != approval.projectId ||
            revision < 0 || revision != approval.revision || approval.absoluteDestination != run->absolutePath ||
            !approval.consumer || !manualSnapshotMatchesEditor(document) ||
            db.manualExportMarkerBody() != std::optional<QByteArray>{run->markerBody} ||
            db.manualExportRecord(run->record.value("id").toString()) != std::optional<QJsonObject>{run->record})
            return;
        const auto active = manualSnapshotHead(db, project);
        const auto render = run->marker.value("document").toObject();
        if (render.value("id") != project || render.value("revision").toInteger(-1) != revision ||
            run->record.value("projectId") != project || run->marker.value("path") != run->absolutePath ||
            run->record.value("path") != run->absolutePath || run->record.value("status") != "running" ||
            run->marker.value("id") != run->record.value("id"))
            return;
        // The held-FD permit and durable-row readback both use this run
        // nonce, also bound to the irreversible workspace and dialog identities.
        const auto nonce = ScopeEvidence::snapshotHash({{"workspace", approval.workspace->nonce},
            {"dialog", approval.dialogNonce}, {"fresh", newId()}});
        C::Binding binding{run->record.value("id").toString(), nonce, project, run->absolutePath,
            revision, active.value("seq").toInteger(-1), manualExactHash(active),
            manualExactHash(document),
            QString::fromLatin1(QCryptographicHash::hash(run->markerBody, QCryptographicHash::Sha256).toHex()),
            manualExactHash(render), approval.window};
        const auto capture = C::Capture::create(C::Activation(std::move(binding)));
        if (!capture)
            return;
        const auto owner = std::make_shared<ManualSavedOutputRun>();
        owner->engine = run->engine;
        owner->workspace = approval.workspace;
        owner->capture = capture;
        // Arm before the first reentrant export notification. Never take a
        // second owner's stop slot, including on a shared engine.
        if (!owner->engine->armManualSavedOutputStop(capture))
            return;
        approval.acceptedRunNonce = capture->binding().nonce;
        owner->completion = std::exchange(approval.completion, {});
        owner->consumer = std::move(approval.consumer);
        run->savedOutput = owner;
        manualSavedOutputOwner = owner;
        QTimer::singleShot(C::snapshotLifetimeMs, Qt::PreciseTimer, this, [weak = std::weak_ptr<C::Capture>(capture)] {
            if (const auto active = weak.lock())
                active->expire();
        });
        watcher = new QFutureWatcher<void>(this);
        connect(watcher, &QObject::destroyed, this, [this, owner] {
            if (owner->preparing && !owner->preparedReturn) {
                retireManualSavedOutput(owner, {}); // Lost observation; never free an unproven live slot.
                return;
            }
            owner->preparing = false;
            queueManualSavedOutputDelivery(owner);
        });
        connect(watcher, &QFutureWatcherBase::finished, this, [owner, watcher] {
            owner->preparedReturn = true;
            watcher->deleteLater();
        });
        const auto preparation = QtConcurrent::run([capture] { capture->prepareParents(); });
        owner->preparing = true;
        watcher->setFuture(preparation);
    } catch (...) {
        if (watcher)
            watcher->deleteLater();
        retireManualSavedOutput(run->savedOutput, {});
    }
}

void Studio::stopManualSavedOutputVerification(const QString &runNonce) noexcept {
    if (QThread::currentThread() != thread())
        return;
    const auto owner = manualSavedOutputOwner;
    if (owner && owner->capture && !runNonce.isEmpty() && owner->capture->binding().nonce == runNonce)
        revokeManualSavedOutput();
}

void Studio::invalidateManualSavedOutputScope(const QString &presentingDialog) noexcept {
    manualSavedOutputDialog.reset();
    manualSavedOutputWorkspace.reset(); // same ID/revision never resurrects this epoch
    revokeManualSavedOutput();
    retireManualVideoUi(presentingDialog);
}

void Studio::revokeManualSavedOutput() noexcept {
    retireManualSavedOutput(manualSavedOutputOwner, {ManualSavedOutputMac::Status::Cancelled, 0, {}});
}

void Studio::retireManualSavedOutput(const std::shared_ptr<ManualSavedOutputRun> &owner,
                                    ManualSavedOutputMac::Result result) noexcept {
    namespace C = ManualSavedOutputMac;
    if (!owner || manualSavedOutputOwner != owner)
        return;
    if (owner->capture) {
        if (result.status == C::Status::Cancelled)
            owner->capture->revoke();
        else
            owner->capture->abandon();
    }
    if (!owner->retired || result.status == C::Status::Cancelled)
        owner->terminal = std::move(result);
    owner->retired = true;
    queueManualSavedOutputDelivery(owner);
}

void Studio::finishManualSavedOutputExport(const std::shared_ptr<ManualSavedOutputRun> &owner) noexcept {
    if (!owner || manualSavedOutputOwner != owner || owner->exportSettled)
        return;
    owner->exportSettled = true;
    if (!owner->reading && !owner->terminal)
        retireManualSavedOutput(owner, {});
    else
        queueManualSavedOutputDelivery(owner);
}

bool Studio::manualSnapshotMatchesEditor(const QJsonObject &document) const {
    // current.assets may have derived preview proxy fields. Compare the
    // original saved rows, not the local preview projection.
    return !document.isEmpty() && !document.value("internalTimelineDraft").toBool() &&
           document.value("trashedAt").toString().isEmpty() && current.value("id") == document.value("id") &&
           current.value("revision") == document.value("revision") && current.value("clips") == document.value("clips") &&
           current.value("width") == document.value("width") && current.value("height") == document.value("height") &&
           current.value("fps") == document.value("fps") &&
           current.value("workRange").toObject() == document.value("workRange").toObject() &&
           savedAssetRows == document.value("assets").toArray();
}

bool Studio::manualSavedOutputCurrent(const std::shared_ptr<ManualSavedOutputRun> &owner) const {
    if (shuttingDown || manualSavedOutputClosing || manualSavedOutputMutating || db.writeTransactionActive() ||
        !owner || owner->retired || !owner->workspace || !owner->engine || owner->engine.data() != media ||
        owner->workspace != manualSavedOutputWorkspace || !owner->capture || !owner->capture->active() ||
        manualSavedOutputOwner != owner)
        return false;
    const auto &b = owner->capture->binding();
    if (scope() != b.projectId)
        return false;
    const auto document = db.get("documents", b.projectId);
    const auto active = manualSnapshotHead(db, b.projectId);
    return document.value("id") == b.projectId && document.value("revision").toInteger(-1) == b.revision &&
           manualSnapshotMatchesEditor(document) && manualExactHash(document) == b.documentHash &&
           active.value("seq").toInteger(-1) == b.headSeq && manualExactHash(active) == b.headHash;
}

void Studio::finishManualSavedOutput(const std::shared_ptr<ManualExportRun> &run, const QJsonObject &saved,
                                    const QString &error) noexcept {
    namespace C = ManualSavedOutputMac;
    const auto owner = run->savedOutput;
    if (!owner || manualSavedOutputOwner != owner || owner->retired)
        return;
    const auto capture = owner->capture;
    if (!error.isEmpty() || !capture) {
        retireManualSavedOutput(owner, {error.contains("取消") ? C::Status::Cancelled : C::Status::Unavailable, 0, {}});
        return;
    }
    if (!capture->active()) {
        retireManualSavedOutput(owner, capture->unavailable());
        return;
    }
    QFutureWatcher<C::Result> *watcher = nullptr;
    try {
        const auto &b = capture->binding();
        const auto receipt = manualSnapshotReceipt(b, saved);
        // Only this live R4 transaction may mint the in-memory CAS proof.
        // A completed legacy row or a public callback is insufficient.
        if (manualExportRun == run && run->settling && run->engine && run->engine.data() == media &&
            !run->recovered && saved.value("status") == "completed" &&
            saved.value("path") == b.destination && b.exportId == run->record.value("id").toString() &&
            b.markerHash == QString::fromLatin1(QCryptographicHash::hash(run->markerBody, QCryptographicHash::Sha256).toHex()) &&
            b.renderHash == manualExactHash(run->marker.value("document").toObject()) &&
            !db.manualExportMarkerBody() && db.manualExportRecord(b.exportId) == std::optional<QJsonObject>{saved} &&
            manualSavedOutputCurrent(owner) && !receipt.isEmpty() && capture->permitRead(C::SavedCas(b, receipt))) {
            owner->saved = saved;
            owner->receipt = receipt;
            watcher = new QFutureWatcher<C::Result>(this);
            connect(watcher, &QObject::destroyed, this, [this, owner] {
                if (owner->reading && !owner->readReturn) {
                    retireManualSavedOutput(owner, {});
                    return;
                }
                owner->reading = false;
                queueManualSavedOutputDelivery(owner);
            });
            connect(watcher, &QFutureWatcherBase::finished, this, [this, watcher, owner] {
                // End of the private worker stack (and its FD/view).
                owner->readReturn = true;
                if (manualSavedOutputOwner == owner && !owner->retired) {
                    try {
                        if (!watcher->isCanceled() && watcher->future().resultCount() == 1)
                            owner->terminal = watcher->result();
                        else
                            retireManualSavedOutput(owner, {});
                    } catch (...) {
                        retireManualSavedOutput(owner, {});
                    }
                }
                watcher->deleteLater();
            });
            // The native consumer must itself be worker-safe. Do not capture
            // the owner, Studio or the completion in this task.
            const auto reading = QtConcurrent::run([capture, consume = std::move(owner->consumer)] {
                return capture->readOnce(consume);
            });
            owner->reading = true;
            watcher->setFuture(reading);
            return;
        }
        retireManualSavedOutput(owner, capture->unavailable());
    } catch (...) {
        if (watcher)
            watcher->deleteLater();
        retireManualSavedOutput(owner, {});
    }
}

void Studio::queueManualSavedOutputDelivery(const std::shared_ptr<ManualSavedOutputRun> &owner) noexcept {
    namespace C = ManualSavedOutputMac;
    if (!owner || manualSavedOutputOwner != owner || shuttingDown || manualSavedOutputClosing ||
        manualSavedOutputMutating || owner->admitting || !owner->exportSettled || owner->preparing ||
        owner->reading || !owner->terminal || owner->deliveryQueued)
        return;
    owner->deliveryQueued = true;
    if (!QMetaObject::invokeMethod(this, [this, owner] {
        if (manualSavedOutputOwner != owner || shuttingDown || manualSavedOutputClosing)
            return;
        owner->deliveryQueued = false;
        if (manualSavedOutputMutating)
            return; // Outermost mutation guard schedules the same owner again.
        auto accepted = *owner->terminal;
        const auto capture = owner->capture;
        const bool sameWorkspace = owner->workspace && owner->workspace == manualSavedOutputWorkspace &&
            owner->engine && owner->engine.data() == media && capture && scope() == capture->binding().projectId &&
            current.value("revision").toInteger(-1) == capture->binding().revision;
        try {
            if (!sameWorkspace)
                accepted = {C::Status::Cancelled, 0, {}};
            else if (capture && capture->unavailable().status == C::Status::Cancelled)
                accepted = {C::Status::Cancelled, 0, {}};
            else if (accepted.status == C::Status::SnapshotObserved) {
                if (!capture)
                    accepted = {};
                else if (!capture->active())
                    accepted = capture->unavailable();
                else if (manualExportRun || db.manualExportMarkerBody() || !manualSavedOutputCurrent(owner) ||
                    db.manualExportRecord(capture->binding().exportId) != std::optional<QJsonObject>{owner->saved} ||
                    manualSnapshotReceipt(capture->binding(), owner->saved) != owner->receipt ||
                    !capture->claimResult(accepted, owner->receipt))
                    accepted = {C::Status::Changed, 0, {}};
            }
        } catch (...) {
            accepted = {};
        }
        if (capture) {
            if (owner->engine)
                owner->engine->disarmManualSavedOutputStop(capture);
            capture->abandon();
        }
        auto completion = std::move(owner->completion);
        manualSavedOutputOwner.reset(); // Worker/watcher are fully retired.
        if (accepted.status != C::Status::SnapshotObserved)
            accepted = {accepted.status, 0, {}};
        // A superseded dialog/epoch receives nothing, including a late failure.
        const auto status = accepted.status;
        if (sameWorkspace && !manualSavedOutputClosing && !shuttingDown && !manualSavedOutputMutating &&
            owner->workspace == manualSavedOutputWorkspace && owner->engine && owner->engine.data() == media)
            deliverManualSavedOutput(std::move(completion), std::move(accepted));
        try {
            // No path, nonce, digest, native error, text or payload.
            Diagnostics::record("export.snapshot_observation", {{"status", manualSnapshotStatus(status)}});
        } catch (...) {
            // Optional diagnostics cannot affect the settled export.
        }
    }, Qt::QueuedConnection)) {
        // Do not hold a phantom claim or run callback synchronously on failure.
        if (owner->capture) {
            owner->capture->abandon();
            if (owner->engine)
                owner->engine->disarmManualSavedOutputStop(owner->capture);
        }
        manualSavedOutputOwner.reset();
    }
}

void Studio::deliverManualSavedOutput(ManualSavedOutputMac::Completion completion,
                                     ManualSavedOutputMac::Result result) noexcept {
    try {
        if (completion)
            completion(std::move(result));
    } catch (...) {
        // Optional scope. R4's already-settled export stays untouched.
    }
}
#endif
