#include "audiocatalog.h"
#include "editplan.h"
#include "editorskills.h"
#include "core/transitions.h"
#include "media/generatedsound.h"
#include "common.h"
#include "core/diagnostics.h"
#include "media/finishanalysis.h"
#include "media/motiongraphics.h"
#include "core/exportselection.h"
#include "core/analysisinput.h"
#include "core/projectnaming.h"
#include "core/managercontext.h"
#include "core/edits.h"
#include "core/files.h"
#include "media/mediaengine.h"
#include "media/stickers.h"
#include "studio.h"
#include <QFile>
#include <QFutureWatcher>
#include <QSettings>
#include <QTimer>
#include <QtConcurrent>
#include <algorithm>
#include <limits>
#ifdef Q_OS_WIN
#include <windows.h>
#else
#include <sys/stat.h>
#endif

namespace {
QString commandLabel(const QJsonObject &command) {
    const auto type = command["type"].toString();
    if (type == "subtitle")
        return command["clipId"].toString().isEmpty() ? QStringLiteral("添加字幕") : QStringLiteral("编辑字幕");
    static const QHash<QString, QString> labels{
        {"rename", "更新项目名称"}, {"readClip", "朗读已有片段"}, {"narrate", "生成旁白"},
        {"split", "分割片段"}, {"splitAll", "分割片段"}, {"trim", "裁剪片段"},
        {"trimLeft", "裁剪片段"}, {"trimRight", "裁剪片段"}, {"move", "移动片段"},
        {"remove", "删除片段"}, {"setTransform", "调整画面位置和大小"}, {"setSpeed", "调整播放速度"},
        {"setAdjustments", "调整画面色彩"}, {"setAudioEffects", "调整音效"}, {"setAudioFade", "调整音频淡入淡出"},
        {"addMarker", "添加时间线标记"}, {"detachAudio", "分离视频原声"}, {"separateVocals", "分离人声和背景声"},
        {"addSticker", "添加贴纸"}, {"setSticker", "调整贴纸"},
        {"setClipEnabled", "调整片段启用状态"}, {"selectStyle", "选择剪辑风格"}, {"selectConnection", "切换模型连接"},
        {"delegateEdits", "安排剪辑助手"}, {"learnStyle", "学习剪辑风格"}, {"reportSettings", "查看应用设置"},
        {"renameProject", "重命名项目"}, {"addSource", "添加素材目录"}, {"removeSource", "移除素材目录"}, {"setAutoMemory", "调整记忆设置"},
        {"nameProjectsFromVideo", "按视频画面命名"}, {"organizeProjects", "归类项目"},
        {"setOutputDirectory", "设置导出目录"}, {"setAppearance", "调整界面外观"}, {"saveStyle", "保存剪辑风格"},
        {"deleteMemory", "移除本地记忆"}, {"listSources", "查看素材目录"}, {"setLook", "调整滤镜"},
        {"setFade", "调整画面淡入淡出"}, {"newProject", "新建项目"}, {"addFolder", "新建文件夹"},
        {"makeProxy", "生成代理素材"}, {"relinkAsset", "重新关联素材"}, {"trashProject", "移到最近删除"},
        {"restoreProject", "恢复项目"}, {"openProject", "打开项目"}, {"moveProject", "移动项目到文件夹"},
        {"favorite", "调整项目收藏"}, {"setStyleDimensions", "应用风格设置"}, {"resize", "调整画布设置"},
        {"addClip", "添加片段"}, {"assembleVideo", "连续编排主轨镜头"}, {"setTransition", "布置切点转场"},
        {"closeVideoGaps", "收拢无画面空白"}, {"alignMusicBeats", "分析音乐节拍"}, {"cleanSpeech", "整理口播节奏"},
        {"createMotionGraphic","渲染动画素材"}, {"createGraphic", "生成贴纸或图表"}, {"generateSound", "合成音效"}, {"addLibraryAudio", "正在匹配音频素材"},
        {"undo", "撤销编辑"}, {"redo", "重做编辑"}, {"undoRound", "撤销整轮剪辑"},
        {"listProjects", "查看项目列表"}, {"history", "查看编辑历史"}, {"listStyles", "查看剪辑风格"},
        {"listMemory", "查看本地记忆"}, {"listConnections", "查看模型连接"}, {"usage", "查看用量统计"},
        {"search", "查找素材"}, {"volume", "调整音量"}, {"import", "导入素材"},
        {"export", "导出成片"}, {"remember", "保存剪辑偏好"},
    };
    return labels.value(type, QStringLiteral("处理剪辑指令"));
}
QString assistantStageLabel(const QJsonObject &job) {
    const auto stage = job["stage"].toString();
    if (stage == "manage") return job["phase"].toString("安排任务");
    if (stage == "awaitAnalysis") return QStringLiteral("等待项目的画面分析");
    if (stage == "prepare") return QStringLiteral("读取素材");
    if (stage == "analyze") return QStringLiteral("分析画面");
    if (stage == "plan")
        return job["handlingGuides"].toBool() ? QStringLiteral("根据引导调整计划") : QStringLiteral("生成剪辑计划");
    if (stage == "review" || stage == "expertReview") return job["phase"].toString("正在复检成片");
    if (stage == "export") return QStringLiteral("导出成片");
    return QStringLiteral("执行剪辑操作");
}
QString commandDetail(const QJsonObject &command) {
    QStringList parts;
    const auto time = [](qint64 ms) {
        return QString::number(ms / 1000., 'f', 2) + QStringLiteral(" 秒");
    };
    const auto point = command.contains("startMs") ? command["startMs"] : command["atMs"];
    if (point.isDouble()) parts << QStringLiteral("时间线 ") + time(point.toInteger());
    if (command["durationMs"].isDouble()) parts << QStringLiteral("时长 ") + time(command["durationMs"].toInteger());
    if (command["speed"].isDouble()) parts << QString::number(command["speed"].toDouble()) + QStringLiteral(" 倍速");
    const auto type = command["type"].toString();
    if (type == "narrate" || type == "subtitle")
        parts << command["text"].toString().simplified().left(96);
    return parts.join(QStringLiteral(" · "));
}
void mergeCaptionStyle(QJsonObject &target, const QJsonObject &defaults, const QJsonObject &overrides) {
    for (const auto key : Edit::captionAppearanceKeys) {
        if (overrides.contains(key))
            target[key] = overrides[key];
        else if (defaults.contains(key))
            target[key] = defaults[key];
    }
    for (const auto &[absolute, relative] : {
             std::pair{"fontSize", "fontSizeRatio"}, {"outlineWidth", "outlineWidthRatio"},
             {"verticalAlign", "captionX"}, {"verticalAlign", "captionY"}}) {
        if (overrides.contains(absolute) && !overrides.contains(relative))
            target.remove(relative);
    }
}
QString fingerprint(const QString &path) {
#ifdef Q_OS_WIN
    const auto native = QDir::toNativeSeparators(path).toStdWString();
    const HANDLE handle = CreateFileW(native.c_str(), FILE_READ_ATTRIBUTES,
                                      FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                      nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (handle == INVALID_HANDLE_VALUE)
        return {};
    BY_HANDLE_FILE_INFORMATION info{};
    const bool ok = GetFileInformationByHandle(handle, &info);
    CloseHandle(handle);
    if (!ok || (info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY))
        return {};
    const quint64 index = (quint64(info.nFileIndexHigh) << 32) | info.nFileIndexLow;
    const quint64 bytes = (quint64(info.nFileSizeHigh) << 32) | info.nFileSizeLow;
    return QString("%1/%2/%3").arg(info.dwVolumeSerialNumber).arg(index).arg(bytes);
#else
    struct stat st{};
    auto enc = QFile::encodeName(path);
    if (::stat(enc.constData(), &st) != 0 || !S_ISREG(st.st_mode))
        return {};
    return QString("%1/%2/%3").arg(qulonglong(st.st_dev)).arg(qulonglong(st.st_ino)).arg(qlonglong(st.st_size));
#endif
}
bool liveJob(const QJsonObject &j) {
    return j["status"] == "running" || j["status"] == "queued";
}
bool doneJob(const QJsonObject &j) {
    return j["status"] == "completed" || j["status"] == "failed" || j["status"] == "cancelled";
}
} // namespace
QJsonObject Studio::assistantExecution(const QJsonObject &job) const {
    // Only host-authored labels and persisted execution state belong in the disclosure.
    const auto id = job["id"].toString(), stage = job["stage"].toString(), state = job["status"].toString();
    const auto commands = job["commands"].toArray();
    const int index = qBound(0, job["index"].toInt(), int(commands.size()));
    const bool exporting = stage == "export";
    const bool exportPlanned = exporting || (job["wantsExport"].toBool() && !job["projectId"].toString().isEmpty());
    const bool imported = db.applied(id + "/source") || db.applied(id + "/extras");
    const bool analyzed = !job["analysis"].toArray().isEmpty();
    const auto review = job["editReview"].toObject();
    if (state == "completed" && commands.isEmpty() && !imported && !analyzed && !exporting && review.isEmpty())
        return {};

    QJsonArray steps;
    int omitted = 0;
    auto append = [&](const QString &label, const QString &status, const QString &detail = {}) {
        if (!steps.isEmpty() && omitted == 0) {
            auto previous = steps.last().toObject();
            if (previous["label"] == label && previous["status"] == status &&
                previous["detail"].toString() == detail) {
                previous["count"] = previous["count"].toInt() + 1;
                steps.replace(steps.size() - 1, previous);
                return;
            }
        }
        if (steps.size() >= 60) {
            ++omitted;
            return;
        }
        auto item = QJsonObject{{"label", label}, {"status", status}, {"count", 1}};
        if (!detail.isEmpty()) item["detail"] = detail;
        steps.append(item);
    };
    if (imported)
        append("导入素材", "completed");
    bool hasObservations = false;
    for (const auto &value : job["analysis"].toArray()) {
        const auto record = value.toObject();
        const auto name = record["activityName"].toString();
        if (name.isEmpty()) continue;
        const auto frames = record["activityFrames"].toInt();
        auto details = QStringLiteral("观察 %1 帧画面").arg(frames);
        if (record["cached"].toBool()) details += QStringLiteral(" · 已复用分析");
        const auto observations = record["activityDetail"].toString();
        if (!observations.isEmpty()) details += '\n' + observations;
        append(QStringLiteral("分析画面 · ") + name, "completed", details);
        hasObservations = true;
    }
    if (analyzed && !hasObservations && stage != "analyze")
        append("分析画面", "completed");
    const auto currentStatus = state == "running" ? QStringLiteral("running") : state;
    if (stage == "manage" || stage == "prepare" || stage == "analyze" || stage == "plan") {
        const auto label = assistantStageLabel(job);
        const auto phase = job["phase"].toString();
        append(label, currentStatus, phase == label ? QString() : phase);
    }
    for (int position = 0; position < commands.size(); ++position) {
        const auto step = commands.at(position).toObject();
        QString status = "pending";
        if (position < index)
            status = "completed";
        else if (position == index && stage == "execute" && state == "failed")
            status = "failed";
        else if (position == index && stage == "execute" && job["activityStepId"].isString()
                 && job["activityStepId"] == step["stepId"])
            status = currentStatus;
        append(commandLabel(step), status, commandDetail(step));
    }
    if (stage == "review" && job["reviewPass"] == "picture")
        append("配音前检查画面", currentStatus, review["report"].toString());
    if (!review.isEmpty()) {
        const auto status = stage == "review" && job["reviewPass"] == "final" ? currentStatus :
            review["done"].toBool() ? QStringLiteral("completed") : QStringLiteral("pending");
        append("复检成片", status, review["report"].toString());
    }
    if (exportPlanned)
        append("导出成片", exporting ? currentStatus : QStringLiteral("pending"));
    if (steps.isEmpty() && state != "completed")
        append(assistantStageLabel(job), currentStatus);

    const int planned = int(commands.size()) + (exportPlanned ? 1 : 0);
    const QString summary = job["planSummary"].toString();
    const QString plan = planned > 0 && !summary.isEmpty() ? summary :
        planned > 0 ? QString("安排了 %1 项操作").arg(planned)
                   : QString();
    return {{"plan", plan}, {"steps", steps}, {"omitted", omitted}};
}
QVariantList Studio::activeAssistantMessages() const {
    QVariantList rows;
    const auto activeScope = scope();
    for (const auto &value : db.activeJobHeads()) {
        const auto head = value.toObject();
        const bool paused = head["status"] == "paused";
        if (head["scope"] == "export" || (!paused && head["status"] != "running") ||
            (head["scope"] != activeScope && head["projectId"] != activeScope))
            continue;
        const auto id = head["id"].toString();
        const auto job = db.get("jobs", id);
        const auto execution = assistantExecution(job);
        auto label = assistantStageLabel(job);
        if (job["stage"] == "execute" && job["activityStepId"].isString()) {
            const auto commands = job["commands"].toArray();
            const int index = job["index"].toInt(-1);
            if (index >= 0 && index < commands.size())
                label = commandLabel(commands.at(index).toObject());
        }
        QVariantMap row{{"id", "live/" + id},
                        {"role", "assistant"},
                        {"text", paused ? QStringLiteral("任务已暂停") : label},
                        {"createdAt", job["createdAt"].toString()},
                        {"planning", !paused && job["stage"] == "plan"},
                        {"execution", execution.toVariantMap()}};
        if (!paused)
            row["progress"] = job["progress"].toDouble();
        rows.append(row);
    }
    return rows;
}
void Studio::planJob(QJsonObject j) {
    const auto id = j["id"].toString(), pid = j["projectId"].toString();
    auto doc = db.get("documents", pid);
    const bool guiding = !j["handling"].toArray().isEmpty();
    const auto ranges = requiredVideoRanges(j, doc);
    QJsonObject paths;
    for (const auto &value : doc["assets"].toArray()) {
        const auto asset = value.toObject();
        paths[asset["id"].toString()] = asset["path"];
    }
    QJsonArray refs;
    QSet<QString> ready;
    for (const auto &entry : j["analysis"].toArray()) {
        auto ref = entry.toObject();
        const auto aid = ref["assetId"].toString();
        if (ready.contains(aid) || !ranges.contains(aid) || ref["sourceRanges"] != ranges[aid] ||
            paths[aid] != ref["path"] || !ref["signature"].isString() ||
            ref["signature"] != analysisFileSignature(ref["path"].toString())) continue;
        const auto data = db.get("analysisData", ref["ref"].toString());
        if (data.isEmpty()) continue;
        ready.insert(aid);
        ref["analysis"] = data;
        refs.append(without(ref, {"path", "signature", "ref", "activityName", "activityFrames", "activityDetail"}));
    }
    if (!pid.isEmpty() && (ready.size() != ranges.size() ||
        (!ranges.isEmpty() && j["analysisRanges"] != ranges))) {
        beginAnalysis(j);
        return;
    }
    if (j["nameFromContent"].toBool()) {
        planVideoTitle(j, refs);
        return;
    }
    auto mem = db.list("memory"), relevant = QJsonArray{};
    if (autoMemory())
        for (auto v : mem) {
            auto m = v.toObject();
            if (m["scope"] == "global" || m["scope"] == pid || m["scope"] == j["batchId"])
                relevant.append(without(m, {"prior"}));
        }
    QJsonArray attached;
    for (auto v : j["attachments"].toArray()) {
        auto a = v.toObject();
        if (a["kind"] == "text" || a["kind"] == "subtitle") {
            QFile f(a["path"].toString());
            if (f.open(QIODevice::ReadOnly))
                a["content"] = QString::fromUtf8(f.read(20000));
        }
        if (a["kind"] == "project") {
            auto d = db.get("projects", a["projectId"].toString());
            a["project"] = without(d, {"thumbnail", "openedAt"});
        }
        attached.append(a);
    }
    QJsonArray assets;
    const auto placed = placedAssets(doc);
    const auto analysisFailed = j["failedLibraryAnalysis"].toArray();
    const auto libraryScope = usesSourceLibrary(j, !Edit::videoTimelineRanges(doc).isEmpty());
    for (auto v : doc["assets"].toArray()) {
        auto asset = without(v.toObject(), {"thumbnail", "waveform", "filmstrip", "proxyPath", "size"});
        const auto assetId = asset["id"].toString();
        asset["editRef"] = QString("A%1").arg(assets.size() + 1);
        asset["inTimeline"] = placed.contains(assetId);
        asset["sourceAvailable"] = QFileInfo(asset["path"].toString()).isFile();
        if (analysisFailed.contains(assetId)) asset["analysisStatus"] = "unavailable";
        else if (ready.contains(assetId)) asset["analysisStatus"] = "observed";
        assets.append(asset);
    }
    if (!doc.isEmpty()) {
        doc["assets"] = assets;
        QJsonArray clips;
        for (const auto &entry : doc["clips"].toArray()) {
            auto clip = entry.toObject();
            clip["editRef"] = QString("C%1").arg(clips.size() + 1);
            clips.append(clip);
        }
        doc["clips"] = clips;
    }
    auto cmds = j["commands"].toArray();
    int idx = j["index"].toInt();
    QJsonArray remaining;
    for (auto i = idx; i < cmds.size(); ++i)
        remaining.append(cmds[i]);
    qint64 until = 0;
    for (int i = 0; i < idx && i < cmds.size(); ++i) {
        auto c = cmds[i].toObject();
        if (c["type"] == "narrate" || c["type"] == "subtitle")
            until = qMax(until, c["startMs"].toInteger() + c["durationMs"].toInteger());
    }
    QJsonArray projectList, trashed;
    for (auto v : db.list("projects")) {
        auto d = v.toObject();
        if (d["trashedAt"].toString().isEmpty())
            projectList.append(without(d, {"thumbnail", "openedAt", "updatedAt"}));
        else
            trashed.append(QJsonObject{{"id", d["id"]}, {"name", d["name"]}, {"trashedAt", d["trashedAt"]}});
    }
    QJsonArray conn;
    for (auto c : db.list("connections"))
        conn.append(without(c.toObject(), {"hasKey", "endpoint", "lastError", "lastTest", "lastReply", "models", "savedModels", "recentModels", "catalogError"}));
    auto style = j["style"].toObject();
    style.remove("references");
    const auto visualStyle = j["analysisConnection"].toString();
    const auto vision = visualStyle.isEmpty() ? QJsonObject{} : db.get("connections", visualStyle);
    auto connCfg = connectionConfig(guiding ? activeConnectionId() : j["connectionId"].toString());
    if (guiding) {
        connCfg["model"] = chatModel(connCfg["id"].toString(), false);
    } else {
        if (j.contains("requestedModel")) connCfg["model"] = j["requestedModel"];
        j["connectionId"] = connCfg["id"];
        j["connectionName"] = connCfg["name"];
        j["model"] = connCfg["model"];
    }
    connCfg["sessionId"] = id;
    QJsonArray styleDirectory;
    for (auto v : db.list("styles")) {
        auto st = v.toObject();
        styleDirectory << QJsonObject{{"name", st["name"]}, {"id", st["id"]}, {"version", st["version"]}};
    }
    QJsonArray stickerDirectory;
    for (const auto &entry : Sticker::catalog()) {
        const auto sticker = entry.toMap();
        stickerDirectory << QJsonObject{{"id", sticker["id"].toString()}, {"name", sticker["name"].toString()},
                                       {"editableText", sticker["editableText"].toBool()}};
    }
    QJsonArray guides = j["acceptedGuides"].toArray();
    for (auto v : j["handling"].toArray())
        guides.append(v);
    QString prompt = j["prompt"].toString();
    const auto intent = editIntent(j);
    const auto skill = j["editorSkill"].toObject().isEmpty()
        ? EditorSkills::select(j["requestedSkillId"].toString("auto"), intent) : j["editorSkill"].toObject();
    j["editorSkill"] = skill;
    QJsonObject req{{"op", "plan"},
                    {"editorSkill", skill},
                    {"cacheDir", directory + "/analysis"},
                    {"planRequestId", id},
                    {"prompt", prompt},
                    {"project", doc},
                    {"analysis", refs},
                    {"sceneNarration", j["sceneNarration"]},
                    {"style", style},
                    {"localVision", vision["id"] == "local-vision"
                         ? QJsonObject{{"visionModel", vision["visionModel"]}, {"visionEndpoint", vision["visionEndpoint"]}}
                         : QJsonObject{}},
                    {"memories", relevant},
                    {"attachments", attached},
                    {"connection", connCfg},
                    {"history", db.history(pid, 30, true)},
                    {"manualEdits", db.history(pid, 12, true, QStringLiteral("用户"))},
                    {"guidance", guides},
                    {"playheadMs", j["playheadMs"]},
                    {"selectedClipId", j["selectedClipId"]},
                    {"completedUntilMs", until},
                    {"remainingCommands", remaining},
                    {"library", QJsonObject{{"projects", projectList},
                                            {"trashedProjects", trashed},
                                            {"folders", db.list("folders")},
                                            {"sources", db.list("sources")},
                                            {"styles", styleDirectory},
                                            {"stickers", stickerDirectory},
                                            {"transitions", Transition::catalog()},
                                            {"onlineAudio", AudioCatalog::capabilities()},
                                            {"generatedSounds", GeneratedSound::catalog()},
                                            {"voices", QJsonArray::fromVariantList(voiceOptions())},
                                            {"connections", conn}}}};
    if (!pid.isEmpty()) {
        req["motionCuts"] = MotionGraphics::insertionPoints(doc);
        QJsonArray soundtrack;
        const auto rows = audioCatalog->cached();
        const auto chosen = EditPlan::namedMusic(intent, rows);
        const auto [minimum, maximum] = EditPlan::durationGoal(intent);
        QJsonObject targets;
        if (maximum > 0) {
            targets["minimumPictureMs"] = minimum;
            targets["maximumPictureMs"] = maximum;
        }
        if (!chosen.isEmpty())
            targets["namedMusic"] = QJsonObject{{"audioId", chosen["id"]}, {"title", chosen["title"]}};
        if (!targets.isEmpty()) req["editingTargets"] = targets;
        if (libraryScope && !guiding && connCfg["kind"] == "local" && doc["clips"].toArray().isEmpty()) {
            const auto selection = EditPlan::localLibraryCut(doc, refs, intent);
            if (!selection.isEmpty()) req["localLibraryCut"] = selection;
        }
        const auto listAudio = [&soundtrack](const QJsonObject &audio) {
            soundtrack.append(QJsonObject{{"id", audio["id"]}, {"title", audio["title"]}, {"kind", audio["kind"]},
                                          {"tags", audio["tags"]}, {"scenes", audio["scenes"]},
                                          {"durationMs", audio["durationMs"]}});
        };
        if (!chosen.isEmpty()) listAudio(chosen);
        for (qsizetype i = rows.size() - 1; i >= 0 && soundtrack.size() < 12; --i) {
            const auto audio = rows.at(i).toObject();
            if (chosen.isEmpty() || audio["id"] != chosen["id"]) listAudio(audio);
        }
        if (!soundtrack.isEmpty()) {
            auto library = req["library"].toObject();
            library["audio"] = soundtrack;
            req["library"] = library;
        }
    }
    req["conversation"] = ManagerContext::projectConversation(db, pid, j);
    if (j.value("planFeedback").isString()) req["planFeedback"] = j["planFeedback"];
    if (j["reviewRevision"].isObject()) req["reviewRevision"] = j["reviewRevision"];
    const auto supervisor = db.get("jobs", j["homeManagerId"].toString());
    if (!supervisor.isEmpty())
        req["managerBrief"] = QJsonObject{{"projectId", pid}, {"request", ManagerContext::safeText(supervisor["prompt"].toString(), 450)},
                                           {"plan", ManagerContext::safeText(supervisor["planSummary"].toString(), 240)}};
    QJsonArray managerResults;
    for (const auto &item : j["managerRequests"].toArray()) {
        const auto query = item.toObject();
        if (query["kind"] == "memories" && !autoMemory() && !containsAny(prompt, {"记忆", "偏好", "记住"}))
            managerResults.append(QJsonObject{{"request", query}, {"error", "当前关闭了自动应用长期记忆"}});
        else
            managerResults.append(ManagerContext::lookup(db, query));
    }
    if (!managerResults.isEmpty()) req["managerResults"] = managerResults;
    if (guiding) {
        req["isSteering"] = true;
        auto g = j["handling"].toArray().last().toObject();
        if (g.contains("playheadMs"))
            req["playheadMs"] = g["playheadMs"];
        if (!g["selectedClipId"].toString().isEmpty())
            req["selectedClipId"] = g["selectedClipId"];
    } else if (j["manualContinuation"].toBool()) {
        req["manualContinuation"] = true;
    } else {
        req.remove("remainingCommands");
    }
    j["phase"] = guiding ? "正在采纳引导" : "正在整理画面和剪辑要求";
    j["progress"] = qMax(.35, j["progress"].toDouble());
    updateJob(j);
    const auto epoch = epochs.value(id);
    const QJsonObject route{{"id", id}, {"connectionId", connCfg["id"]}, {"connectionName", connCfg["name"]},
                            {"model", connCfg["model"]}, {"projectId", pid}};
    req["progressToken"] = newId();
    launchWorker(id, req, [this, id, epoch, guiding, route, doc](QJsonObject result, QString err) {
        logUsage(result, route, guiding ? "guidance" : "plan");
        if (epochs.value(id) != epoch || !activeJobs.contains(id))
            return;
        auto job = db.get("jobs", id);
        if (!err.isEmpty()) {
            if (!job.value("planFeedback").isString() && containsAny(err,
                    {"不存在的片段", "不存在的素材", "非法源时间", "连续编排需要有效的源片区间", "剪辑指令时间或数值无效"})) {
                job["planFeedback"] = err + "。使用素材和片段的短编号，按原片区间核对每个剪点。";
                job["phase"] = "正在重新核对素材区间";
                updateJob(job);
                queueAdvance(id, 30);
            } else if (!keepReviewedDraft(job, err)) failJob(id, err);
            return;
        }
        const auto consultations = result["managerLookups"].toArray();
        if (!consultations.isEmpty()) {
            const auto pid = job["projectId"].toString();
            auto queries = job["managerRequests"].toArray();
            require(!pid.isEmpty() && queries.size() < 4, "本轮可读取的管理记录已达到上限");
            const auto previous = queries.size();
            for (const auto &item : consultations) {
                auto query = ManagerContext::recordRequest(item.toObject());
                if (query.isEmpty()) continue;
                const auto requestedProject = query["projectId"].toString();
                require(requestedProject.isEmpty() || requestedProject == pid, "剪辑助手只能查看本项目的详细记录");
                query["projectId"] = pid;
                query.remove("jobId");
                if (!queries.contains(query)) queries.append(query);
                if (queries.size() == 4 || queries.size() - previous == 2) break;
            }
            require(queries.size() > previous, "没有新的管理记录可读取");
            job["managerRequests"] = queries;
            updateJob(job);
            queueAdvance(id);
            return;
        }
        if (result.value("commands").isArray())
            result["commands"] = EditPlan::resolveReferences(doc, result.value("commands").toArray());
        acceptCommands(job, result, guiding);
    }, [this, id, epoch](const QString &event) {
        if (epochs.value(id) != epoch || !activeJobs.contains(id)) return;
        auto job = db.get("jobs", id);
        if (job["stage"] != "plan") return;
        static const QHash<QString, QString> phases{
            {"plan-waiting", "等待模型返回剪辑方案"},
            {"plan-checking", "核对时间点与剪辑操作"},
            {"plan-retrying", "返回的方案未通过校验，正在重新编排"},
        };
        const auto phase = phases.value(event);
        if (!phase.isEmpty() && phase != job["phase"].toString()) {
            job["phase"] = phase;
            updateJob(job);
        }
    });
}
bool Studio::keepReviewedDraft(QJsonObject job, const QString &reason) {
    auto review = job.value("editReview").toObject();
    if (!job.value("reviewRevision").isObject() || review.value("warning").toBool()) return false;
    review["done"] = true;
    job["editReview"] = review;
    job["expertReview"] = QJsonObject{{"status", "needsChanges"},
        {"summary", QStringLiteral("已保留通过时间线检查的草稿。返修方案未通过校验 · ") + reason.left(260)}};
    job.remove("reviewRevision");
    job.remove("planFeedback");
    job["stage"] = "execute";
    job["phase"] = "审片待处理";
    job["wantsExport"] = false;
    updateJob(job);
    queueAdvance(job["id"].toString());
    return true;
}

void Studio::acceptCommands(QJsonObject j, const QJsonObject &reply, bool guiding) {
    auto id = j["id"].toString(), s = j["scope"].toString();
    auto old = j["commands"].toArray();
    auto commands = reply["commands"].toArray();
    bool plannedLibraryAudio = false;
    bool setRequestedTiming = false;
    const bool resumingAfterEdit = j["manualContinuation"].toBool();
    const bool localProvider = reply["usage"].toObject()["provider"] == "local";
    const bool emptyLocalPlan = localProvider && commands.isEmpty();
    if (localProvider && !resumingAfterEdit) {
        auto request = j["prompt"].toString();
        auto playhead = j["playheadMs"].toInteger();
        auto selected = j["selectedClipId"].toString();
        if (guiding && !j["handling"].toArray().isEmpty()) {
            const auto guide = j["handling"].toArray().last().toObject();
            request = guide["text"].toString();
            playhead = guide["playheadMs"].toInteger(playhead);
            selected = guide["selectedClipId"].toString(selected);
        }
        if (containsAny(request, {"音乐", "配乐", "BGM", "bgm", "音效", "环境音", "掌声", "提示音", "风声", "雨声",
                                  "脚步声", "撞击声", "转场声", "背景音", "背景曲", "声音素材"})) {
            QString observations;
            for (const auto &entry : j["analysis"].toArray()) {
                const auto record = db.get("analysisData", entry.toObject()["ref"].toString());
                for (const auto &value : record["segments"].toArray()) {
                    const auto description = value.toObject()["description"].toString().simplified();
                    if (!description.isEmpty()) observations += description.left(220) + "\n";
                    if (observations.size() >= 3500) break;
                }
                if (observations.size() >= 3500) break;
            }
            const auto sounds = AudioCatalog::localCommands(request, db.get("documents", j["projectId"].toString()),
                                                             observations, playhead, selected);
            for (const auto &value : sounds) commands.append(value);
            plannedLibraryAudio = !sounds.isEmpty();
        }
    }
    if (requestsProjectMetadata(j)) {
        static const QSet<QString> metadataCommands{
            "history", "listProjects", "listStyles", "listMemory", "listConnections", "listSources", "usage"
        };
        for (const auto &value : commands) {
            const auto type = value.toObject()["type"].toString();
            if (metadataCommands.contains(type) || (type == "rename" &&
                containsAny(j["prompt"].toString(), {"更名", "改名", "命名", "项目名改"}))) continue;
            failJob(id, "模型为项目信息请求提出了其他操作，已停止。");
            return;
        }
    }
    for (qsizetype i=0;i<commands.size();++i) {
        auto command=commands.at(i).toObject();
        if (command["type"]!="createMotionGraphic" || !command["clipId"].toString().isEmpty()) continue;
        auto motion=command["motion"].toObject();
        if (!motion.contains("theme"))
            motion["theme"]=MotionGraphics::themeForSkill(j["editorSkill"].toObject()["id"].toString());
        command["motion"]=motion;
        commands[i]=command;
    }
    bool skippedGeneratedName = false;
    QJsonArray normalizedCommands;
    const auto namingInstruction = editIntent(j);
    for (const auto &entry : commands) {
        auto command = entry.toObject();
        const auto proposed = command["name"].toString().trimmed();
        if (command["type"] == "rename" && (proposed.isEmpty() || !namingInstruction.contains(proposed))) {
            const auto title = ProjectNaming::videoTitle(proposed);
            if (title.isEmpty()) {
                skippedGeneratedName = true;
                continue;
            }
            command["name"] = title;
        }
        normalizedCommands.append(command);
    }
    commands = normalizedCommands;
    const auto message = skippedGeneratedName && commands.isEmpty()
        ? QStringLiteral("整段视频的主题还不够明确，已保留原名。") : reply["reply"].toString();
    const bool clarification = commands.isEmpty() && containsAny(message, {"？", "?"}) &&
        !containsAny(message, {"没有可用的音乐", "没有找到配乐", "等你提供音乐", "先提供一段音乐", "没有音乐素材"});
    if (!clarification && !j["manager"].toBool() && !j["projectId"].toString().isEmpty()) {
        try {
            auto instruction = editIntent(j);
            const auto document = db.get("documents", j["projectId"].toString());
            const auto chosen = EditPlan::namedMusic(instruction, audioCatalog->cached());
            if (j["reviewRevision"].isObject()) {
                const auto original = instruction;
                instruction = j["reviewRevision"].toObject()["instruction"].toString(instruction);
                QJsonArray refinements;
                for (const auto &entry : commands) {
                    auto command=entry.toObject();
                    if (command["type"] == "createMotionGraphic" && !command["clipId"].toString().isEmpty()) {
                        auto design=command["motion"].toObject();
                        // An automatic review can restyle an existing composition without changing its source data.
                        for (const auto *field : {"kind","mode","items","unit","value"}) design.remove(field);
                        if (design.isEmpty()) continue;
                        command["motion"]=design;
                    }
                    refinements.append(command);
                }
                commands=refinements;
                const auto musicId = EditPlan::musicClip(document, chosen["id"].toString());
                if (!musicId.isEmpty()) {
                    QJsonArray safe;
                    for (const auto &entry : commands) {
                        const auto command = entry.toObject();
                        const auto type = command["type"].toString();
                        if (type == "addLibraryAudio" && command["kind"] == "music") continue;
                        if (command["clipId"] == musicId &&
                            (type == "remove" || type == "setClipEnabled" ||
                             (type == "volume" && command["volume"].toDouble(1) <= 0))) continue;
                        safe.append(entry);
                    }
                    commands = safe;
                } else if (!chosen.isEmpty()) commands = EditPlan::preferNamedMusic(commands, chosen);
                commands = EditPlan::prepare(document, commands, instruction,
                                             reply["usage"].toObject()["provider"] != "local",
                                             j["playheadMs"].toInteger(), false, false, original);
                if (j.value("measuredBeatAlignment").isObject()) {
                    const auto clips = document["clips"].toArray();
                    bool revisesCuts = false, checksBeats = false;
                    for (const auto &entry : commands) {
                        const auto command = entry.toObject();
                        checksBeats |= command["type"] == "alignMusicBeats";
                        revisesCuts |= command["type"] != "setTransform" && EditPlan::pictureCommand(command, clips);
                    }
                    if (revisesCuts && !checksBeats)
                        commands.append(QJsonObject{{"type", "alignMusicBeats"}});
                }
                if (!musicId.isEmpty()) {
                    QJsonArray withoutExtraMusic;
                    for (const auto &entry : commands) {
                        const auto command = entry.toObject();
                        if (command["type"] != "addLibraryAudio" || command["kind"] != "music")
                            withoutExtraMusic.append(entry);
                    }
                    commands = withoutExtraMusic;
                }
            } else {
                if (!guiding && !resumingAfterEdit) {
                    const auto anchored = EditPlan::anchorGraphicsAndEffects(document, commands, instruction);
                    setRequestedTiming = anchored != commands;
                    commands = anchored;
                    commands = EditPlan::preferNamedMusic(commands, chosen);
                }
                if (resumingAfterEdit) {
                    for (const auto &entry : commands)
                        require(entry.toObject()["type"] != "assembleVideo", "继续任务时请保留当前手剪的镜头，使用局部命令修改");
                    instruction.clear();
                }
                commands = EditPlan::prepare(document, commands, instruction,
                                             reply["usage"].toObject()["provider"] != "local",
                                             j["playheadMs"].toInteger(), !guiding && !resumingAfterEdit, j.value("planFeedback").isString());
            }
        } catch (const std::exception &exception) {
            const auto reason = QString::fromUtf8(exception.what());
            const bool retry = !j.value("planFeedback").isString() && !localProvider;
            Diagnostics::record("plan.rejected", {{"jobId", Diagnostics::id(j["id"])},
                {"projectId", Diagnostics::id(j["projectId"])}, {"reason", Diagnostics::errorCode(reason)},
                {"commandCount", commands.size()}, {"retry", retry}}, Diagnostics::Level::Warning);
            if (retry) {
                j["planFeedback"] = reason;
                j["phase"] = "正在校正未执行的剪辑方案";
                updateJob(j);
                queueAdvance(id, 30);
            } else if (!keepReviewedDraft(j, reason)) {
                failJob(id, "方案校验未通过 · " + reason);
            }
            return;
        }
    }
    j.remove("planFeedback");
    if (!guiding && commands.isEmpty() && j["sceneNarration"].toBool() && !j["analysis"].toArray().isEmpty()) {
        const QString notice = j["visionNotice"].toString();
        if (!notice.isEmpty()) {
            failJob(id, "本机画面模型暂时不可用 · " + notice);
            return;
        }
        bool analyzed = false;
        for (const auto &entry : j["analysis"].toArray()) {
            const auto record = entry.toObject();
            const auto evidence = db.get("analysisData", record["ref"].toString());
            if (evidence["source"].toString().contains(" + ")) {
                analyzed = true;
                break;
            }
        }
        if (!analyzed) {
            failJob(id, "这段画面缺少可用于旁白的动作信息。请在「模型设置」配置支持图片的模型，或在剪辑对话中切换到支持图片的模型后重试。");
            return;
        }
        j["wantsExport"] = false;
    }
    QJsonArray next;
    const bool revising = j["reviewRevision"].isObject();
    const bool preserveProgress = guiding || revising || resumingAfterEdit;
    int index = preserveProgress ? j["index"].toInt() : 0;
    if (preserveProgress)
        for (int i = 0; i < index && i < old.size(); ++i)
            next << old[i];
    QString exportInstruction = j["prompt"].toString();
    for (const auto &entry : j["acceptedGuides"].toArray()) {
        const auto text = entry.toObject()["text"].toString();
        if (containsAny(text, {"导出", "export", "只存草稿", "只保存草稿"}))
            exportInstruction = text;
    }
    for (const auto &entry : j["handling"].toArray()) {
        const auto text = entry.toObject()["text"].toString();
        if (containsAny(text, {"导出", "export", "只存草稿", "只保存草稿"}))
            exportInstruction = text;
    }
    const bool draftOnly = suppressExport(exportInstruction);
    if (draftOnly)
        j["wantsExport"] = false;
    auto exportPlan = preserveProgress && !draftOnly ? j["exportPlan"].toArray() : QJsonArray{};
    QJsonArray newExports;
    for (auto v : commands) {
        auto c = v.toObject();
        if (c["type"] == "export") {
            if (!draftOnly) {
                j["wantsExport"] = true;
                newExports.append(without(c, {"type"}));
            }
            continue;
        }
        c["stepId"] = newId();
        next.append(c);
    }
    if (!newExports.isEmpty()) exportPlan = newExports;
    j["exportPlan"] = exportPlan;
    j["exportInstruction"] = exportInstruction;
    j["commands"] = next;
    j["index"] = index;
    j["stage"] = "execute";
    j["phase"] = "准备执行";
    j["reply"] = plannedLibraryAudio || setRequestedTiming || (emptyLocalPlan && next.size() > index)
        ? QJsonValue(QStringLiteral("已处理本轮剪辑要求。")) : reply["reply"];
    j["planSummary"] = reply["planSummary"].toString().trimmed().left(360);
    j["suggestedProjectName"] = reply["suggestedProjectName"].toString().trimmed().left(48);
    j.remove("reviewRevision");
    j.remove("manualContinuation");
    j.remove("interruptedRevision");
    configureEditReview(j, next, index);
    if (guiding) {
        auto accepted = j["acceptedGuides"].toArray();
        for (auto v : j["handling"].toArray()) {
            auto g = v.toObject();
            accepted.append(g);
            setMessageStatus(g["scope"].toString(s), g["id"].toString(), "received");
        }
        j["acceptedGuides"] = accepted;
        j.remove("handling");
        j["handlingGuides"] = false;
        say(s, reply["reply"].toString("已采纳引导，继续处理剩余步骤。"), j);
    }
    updateJob(j);
    queueAdvance(id, 40);
}
void Studio::applyGuides(QJsonObject j) {
    auto gs = j["guides"].toArray();
    if (gs.isEmpty())
        return;
    j["handling"] = gs;
    for (const auto &value : gs) {
        const auto prompt = value.toObject()["text"].toString();
        const auto matched = mentionedStyleId(prompt);
        if (!matched.isEmpty() && containsAny(prompt, {"风格", "来剪", "旁白", "配音", "字幕"}))
            j["style"] = styleConfig(matched);
    }
    j["guides"] = QJsonArray{};
    j["handlingGuides"] = true;
    j["stage"] = "plan";
    updateJob(j);
    queueAdvance(j["id"].toString());
}
void Studio::executeCommand(QJsonObject j, QJsonObject cmd) {
    const QString id = j["id"].toString(), pid = j["projectId"].toString(), scopeId = j["scope"].toString(),
                  type = cmd["type"].toString(), step = id + "/" + cmd["stepId"].toString();
    auto done = [this, id, type] {
        auto job = db.get("jobs", id);
        job["index"] = job["index"].toInt() + 1;
        job.remove("activityStepId");
        job["progress"] = 0.42 + 0.43 * job["index"].toInt() / qMax(1, int(job["commands"].toArray().size()));
        updateJob(job);
        const bool visible = !job["projectId"].toString().isEmpty() && current.value("id") == job["projectId"];
        const bool structural = type == "move" || type == "remove" || type == "addClip" || type == "assembleVideo" || type == "addLibraryAudio" ||
                                type == "split" || type == "splitAll" || type.startsWith("trim");
        queueAdvance(id, !visible ? 0 : structural && !reducedMotion ? 420 : 180);
    };
    if (db.applied(step)) {
        done();
        return;
    }
    auto mark = [&] {
        db.markApplied(step);
        done();
    };
    auto doc = db.get("documents", pid);
    const bool newSubtitle = type == "subtitle" && cmd["clipId"].toString().isEmpty();
    const bool fitToPicture = j["sceneNarration"].toBool() || j["editReview"].toObject()["continuous"].toBool();
    if (fitToPicture && (type == "narrate" || newSubtitle)) {
        const auto slot = Edit::videoCueDuration(doc, cmd["startMs"].toInteger(), cmd["durationMs"].toInteger());
        if (slot < 450) {
            j["narrationFitSkipped"] = j["narrationFitSkipped"].toInt() + 1;
            updateJob(j);
            mark();
            return;
        }
        cmd["durationMs"] = slot;
    }
    const bool onScreen = !pid.isEmpty() && current.value("id") == pid;
    QString panelName;
    if (type == "subtitle" && cmd["clipId"].toString().isEmpty())
        panelName = "字幕";
    if (type == "setTransition") panelName = "转场";
    if (type == "import" || type == "addClip" || type == "makeProxy" || type == "relinkAsset")
        panelName = "素材";
    if (onScreen) {
        if (!panelName.isEmpty()) setPanel(panelName);
        if (cmd.contains("clipId"))
            setSelectedClipId(cmd["clipId"].toString());
        if (cmd.contains("startMs"))
            media->seek(cmd["startMs"].toInteger());
        else if (cmd.contains("atMs"))
            media->seek(cmd["atMs"].toInteger());
    }
    const auto index = j["index"].toInt();
    j["phase"] = type == "readClip" ? QStringLiteral("正在朗读已有片段")
                 : type == "narrate" ? QString("生成旁白 · %1 / %2").arg(index + 1).arg(j["commands"].toArray().size())
                                     : commandLabel(cmd);
    j["activityStepId"] = cmd["stepId"];
    j["activeClipId"] = cmd["clipId"];
    updateJob(j);
    if (j["manager"].toBool() && executeHomeCommand(j, cmd, step, done))
        return;
    if (j["homeManagerId"].isString()) {
        static const QSet<QString> managementOnly{"newProject", "addFolder", "openProject", "moveProject", "favorite",
            "trashProject", "restoreProject", "setAppearance", "setOutputDirectory", "setAutoMemory",
            "selectConnection", "addSource", "removeSource", "saveStyle", "deleteMemory"};
        require(!managementOnly.contains(type), "剪辑助手只能处理获分配的项目");
    }
    if (type == "closeVideoGaps") {
        qint64 closed = 0;
        for (const auto &gap : Edit::videoGaps(doc)) closed += gap.second - gap.first;
        if (edit(pid, type, {}, "AI", id, step)) {
            auto currentJob = db.get("jobs", id);
            auto review = currentJob["editReview"].toObject();
            review["closedMs"] = review["closedMs"].toInteger() + closed;
            currentJob["editReview"] = review;
            updateJob(currentJob);
        }
        done();
        return;
    }
    if (type == "autoMixAudio" || type == "unifyPicture") {
        executeFinishing(j, cmd, step, done);
        return;
    }
    if (type == "cleanSpeech" || type == "alignMusicBeats") {
        executeAudioTiming(j, cmd, step, done);
        return;
    }
    require(type != "placeMotionClip" && type != "placeMotionClips", "请通过动效生成工具写入片段");
    if (type == "reviseMotionGraphics") require(j["manualTechnical"].toBool(), "批量动效需要在属性面板中修改");
    if (type == "createMotionGraphic" || type == "reviseMotionGraphics") {
        executeMotion(j,cmd,step,done);
        return;
    }
    if (type == "generateSound") {
        require(!pid.isEmpty(), "请打开要添加音效的项目");
        const auto at = cmd["startMs"].toInteger(-1);
        const auto picture = Edit::videoTimelineRanges(doc);
        require(at >= 0 && (picture.isEmpty() || at < picture.last().second), "合成音效起点超出画面");
        const auto path = directory + "/generated/" + id + "/effect-" + cmd["stepId"].toString() + ".wav";
        const auto asset = GeneratedSound::asset(cmd, path);
        QJsonObject args{{"asset", asset}, {"kind", "effect"}, {"startMs", at}};
        if (cmd.contains("volumeDb")) args["volumeDb"] = cmd["volumeDb"];
        if (!picture.isEmpty()) args["durationMs"] = picture.last().second - at;
        edit(pid, "placeLibraryAudio", args, "AI", id, step);
        done();
        return;
    }
    if (type == "addLibraryAudio") {
        executeLibraryAudio(j, cmd, step, done);
        return;
    }
    if (type == "separateVocals") {
        const auto epoch = epochs.value(id);
        runStemSeparation(pid, cmd["clipId"].toString(), "AI", id, step, [this, id, epoch, done](QString error) {
            if (epochs.value(id) != epoch || !activeJobs.contains(id)) return;
            if (error.isEmpty()) done();
            else failJob(id, error);
        }, cmd["keep"].toString("both"));
        return;
    }
    if (type == "readClip") {
        const auto choice = cmd.contains("styleId") ? "style:" + cmd["styleId"].toString()
                                                    : cmd["voicePreset"].toString();
        const auto clipId = cmd["clipId"].toString();
        qint64 slot = 0;
        if (j["editReview"].toObject()["requested"].toBool()) {
            const auto voice = Edit::speechClips(doc, clipId)["voice"].toObject();
            const auto at = voice["startMs"].toInteger();
            auto ceiling = Edit::videoCueDuration(doc, at, std::numeric_limits<qint64>::max());
            for (const auto &entry : doc["clips"].toArray()) {
                const auto next = entry.toObject();
                const auto start = next["startMs"].toInteger();
                if (next["track"] == "voice" && !next["disabled"].toBool() && next["videoLane"] == voice["videoLane"] && start > at)
                    ceiling = qMin(ceiling, start - at);
            }
            require(ceiling >= 450, "旁白起点没有足够的连续画面，请先调整这段声音的位置");
            slot = ceiling;
        }
        synthesizeClip(pid, clipId, choice, false, id, step, done, slot);
        return;
    }
    if (type == "narrate") {
        require(!pid.isEmpty(), "请指定要配音的草稿");
        if (cmd.value("voicePreset") == "system" && j["style"].toObject()["voicePreset"] != "system" &&
            !containsAny(j["prompt"].toString(), {"系统语音", "系统音色", "婷婷", "Tingting"}))
            cmd.remove("voicePreset");
        auto subdir = directory + "/generated/" + id;
        require(QDir().mkpath(subdir), "无法创建配音目录");
        const auto path = subdir + "/" + cmd["stepId"].toString() + ".wav";
        const auto epoch = epochs.value(id);
        auto commitVoice = [this, id, pid, epoch, step, cmd, subdir, path, done](const QJsonObject &result,
                                                                         QString err) {
            if (epochs.value(id) != epoch || !activeJobs.contains(id))
                return;
            if (!err.isEmpty()) {
                failJob(id, err);
                return;
            }
            auto a = MediaEngine::probe(path);
            if (a["durationMs"].toInteger() <= 0) {
                failJob(id, "合成的旁白文件不可读");
                return;
            }
            a["id"] = newId();
            a["path"] = path;
            a["kind"] = "audio";
            a["name"] = cmd["text"].toString().left(32);
            a["waveform"] = MediaEngine::timelineArtwork(path, directory + "/timeline")["waveform"];
            const auto duration = a["durationMs"].toInteger();
            auto args = cmd;
            args["asset"] = a;
            auto currentJob = db.get("jobs", id);
            const auto synthesisStyle = currentJob["style"].toObject();
            if (args.contains("startMs")) {
                const auto latest = db.get("documents", pid);
                QSet<QString> earlierNarration;
                for (const auto &entry : latest["assets"].toArray()) {
                    const auto item = entry.toObject();
                    const auto file = item["path"].toString();
                    if (file != path && file.startsWith(subdir + "/"))
                        earlierNarration.insert(item["id"].toString());
                }
                auto at = args["startMs"].toInteger();
                for (const auto &entry : latest["clips"].toArray()) {
                    const auto clip = entry.toObject();
                    if (clip["track"] == "voice" && earlierNarration.contains(clip["assetId"].toString()))
                        at = qMax(at, clip["startMs"].toInteger() + clip["durationMs"].toInteger());
                }
                if ((currentJob["sceneNarration"].toBool() || currentJob["editReview"].toObject()["continuous"].toBool()) &&
                    Edit::videoCueDuration(latest, at, duration) < duration) {
                    currentJob["narrationFitSkipped"] = currentJob["narrationFitSkipped"].toInt() + 1;
                    updateJob(currentJob);
                    db.markApplied(step);
                    logUsage(result, currentJob, "speech");
                    done();
                    return;
                }
                args["startMs"] = at;
            }
            const auto requestedPreset = cmd["voicePreset"].toString(synthesisStyle["voicePreset"].toString());
            // The worker sees an ordinary reference voice; keep the selected ID in the project.
            const auto preset = requestedPreset.startsWith("learned:") ? requestedPreset
                                : result["voicePreset"].toString(requestedPreset);
            if (!preset.isEmpty()) {
                const bool usesStyleService = preset.startsWith("learned:") && !synthesisStyle["ttsConnectionId"].toString().isEmpty();
                const bool styled = !cmd.contains("voicePreset") && (preset == "system" || preset == "reference" || usesStyleService);
                const auto styleId = synthesisStyle["id"].toString();
                args["speechChoice"] = styled && !styleId.isEmpty() ? "style:" + styleId : preset;
            }
            if (!result["source"].toString().isEmpty()) args["speechSource"] = result["source"];
            args["durationMs"] = duration;
            args["caption"] = cmd["caption"].toBool(true);
            QJsonObject look;
            mergeCaptionStyle(look, synthesisStyle["captionStyle"].toObject(), cmd);
            args["captionStyle"] = look;
            try {
                // Older versions saved voice before its caption. Resume that pair, even if no
                // explicit start time was present in the original narration command.
                if (db.applied(step + "/voice")) {
                    const auto project = db.get("documents", pid);
                    QString assetId;
                    for (const auto &entry : project["assets"].toArray()) {
                        const auto asset = entry.toObject();
                        if (asset["path"] == path) assetId = asset["id"].toString();
                    }
                    for (const auto &entry : project["clips"].toArray()) {
                        const auto clip = entry.toObject();
                        if (clip["track"] != "voice" || clip["assetId"] != assetId || assetId.isEmpty()) continue;
                        args["pairId"] = clip["pairId"];
                        args["startMs"] = clip["startMs"];
                        break;
                    }
                }
                edit(pid, "voiceClip", args, "AI", id, step);
                auto job = db.get("jobs", id);
                auto usageRoute = job;
                if (result["source"].toString().startsWith("Azure Speech")) {
                    auto serviceStyle = synthesisStyle;
                    serviceStyle["ttsConnectionId"] = "azure-speech";
                    usageRoute["style"] = serviceStyle;
                }
                logUsage(result, usageRoute, "speech");
                if (!result["source"].toString().isEmpty())
                    job["voiceSource"] = result["source"];
                updateJob(job);
                done();
            } catch (const std::exception &e) {
                failJob(id, QString::fromUtf8(e.what()));
            }
        };
        if (QFileInfo::exists(path) && MediaEngine::probe(path)["durationMs"].toInteger() > 0) {
            commitVoice({}, {});
            return;
        }
        auto style = j["style"].toObject();
        if (cmd.contains("voicePreset")) {
            const auto option = voiceOption(cmd["voicePreset"].toString());
            require(!option.isEmpty(), "指定的配音音色已不可用");
            style["voicePreset"] = cmd["voicePreset"];
            style.remove("ttsConnectionId");
        }
        if (cmd.contains("rateWPM")) {
            auto f = style["features"].toObject();
            f["rateWPM"] = cmd["rateWPM"];
            style["features"] = f;
        }
        applyLearnedVoice(style);
        auto cc = speechConnection(style);
        if (cc["kind"] == "fish")
            style["voicePreset"] = "reference";
        launchWorker(id,
                     {{"op", "speak"},
                      {"text", cmd["text"]},
                      {"output", path},
                      {"style", style},
                      {"connection", cc},
                      {"rateWPM", cmd["rateWPM"]},
                      {"durationMs", cmd["durationMs"]}},
                     commitVoice);
        return;
    }
    if (type == "makeProxy" || type == "relinkAsset") {
        assetCommand(pid, type, cmd, j, step, done);
        return;
    }
    if (type == "trashProject" || type == "restoreProject") {
        recycleCommand(j, cmd, step);
        done();
        return;
    }
    if (type == "setAppearance") {
        const QString mode = cmd.value("mode").toString();
        require(QStringList{"system", "light", "dark"}.contains(mode), "不支持的显示模式");
        QSettings settings(directory + "/appearance.ini", QSettings::IniFormat);
        settings.setValue("Appearance/mode", mode);
        settings.sync();
        require(settings.status() == QSettings::NoError, "显示模式未能保存");
        emit appearanceRequested(mode);
        mark();
        return;
    }
    if (manageCommand(j, cmd, step)) {
        done();
        return;
    }
    if (type == "remember") {
        const auto sc = cmd["scope"].toString();
        remember(cmd["text"].toString(), sc == "global" || pid.isEmpty() ? "global" : pid,
                 "用户指令 · " + j["prompt"].toString().left(100));
        mark();
        return;
    }
    if (type == "history" || type == "listProjects" || type == "listStyles" || type == "listMemory" ||
        type == "listConnections" || type == "usage") {
        QJsonArray list = type == "history"           ? db.history(pid, 12)
                          : type == "listProjects"    ? db.list("projects")
                          : type == "listStyles"      ? db.list("styles")
                          : type == "listMemory"      ? db.list("memory")
                          : type == "listConnections" ? db.list("connections")
                                                      : db.list("usage");
        QStringList lines;
        if (type == "usage") {
            qint64 in = 0, out = 0, hit = 0, local = 0;
            for (auto r : list) {
                auto u = r.toObject();
                in += u["input"].toInteger();
                out += u["output"].toInteger();
                hit += u["cached"].toInteger();
                local += u["localHits"].toInteger();
            }
            lines << QString("已统计输入 %1、输出 %2、缓存输入 %3 token，本地素材复用 %4 次。")
                         .arg(in)
                         .arg(out)
                         .arg(hit)
                         .arg(local);
        } else
            for (auto v : list) {
                auto r = v.toObject();
                if (!r["trashedAt"].toString().isEmpty())
                    continue;
                lines << r["name"].toString(r["text"].toString(r["label"].toString()));
                if (lines.size() >= 25)
                    break;
            }
        say(scopeId, lines.isEmpty() ? "当前没有相关记录。" : lines.join('\n'));
        mark();
        return;
    }
    if (type == "newProject") {
        QString created;
        db.transaction([&] {
            created = createDocument(cmd["name"].toString());
            if (pid.isEmpty() && !j["manager"].toBool()) {
                auto next = db.get("jobs", id);
                next["projectId"] = created;
                db.put("jobs", id, next);
                db.put("jobHeads", id, jobSummary(next));
            }
            db.markApplied(step);
        });
        emit libraryChanged();
        say(scopeId, "已新建「" + db.get("projects", created)["name"].toString() + "」。");
        done();
        return;
    }
    if (type == "addFolder") {
        const auto name = cmd["name"].toString().trimmed();
        require(!name.isEmpty(), "文件夹名为空");
        db.transaction([&] {
            bool exists = false;
            for (auto f : db.list("folders"))
                if (f.toObject()["name"] == name)
                    exists = true;
            if (!exists) {
                auto key = newId();
                db.put("folders", key, {{"id", key}, {"name", name}});
            }
            db.markApplied(step);
        });
        emit libraryChanged();
        done();
        return;
    }
    if (type == "openProject") {
        auto target = cmd["projectId"].toString(pid);
        require(!db.get("projects", target).isEmpty(), "没有找到这个项目");
        openProject(target);
        mark();
        return;
    }
    if (type == "import") {
        QString path = localPath(cmd["path"].toVariant());
        bool known = false;
        for (auto a : doc["assets"].toArray())
            if (a.toObject()["path"] == path)
                known = true;
        if (known) {
            mark();
            return;
        }
        bool allowed = false;
        for (auto a : j["attachments"].toArray()) {
            auto src = a.toObject()["path"].toString();
            if (includesPath(src, path))
                allowed = true;
        }
        require(allowed, "该文件尚未附到本条指令");
        require(!QFileInfo(path).isDir(), "请选择目录中的视频，或在资料库按目录创建批次");
        const auto epoch = epochs.value(id);
        auto watcher = new QFutureWatcher<QPair<QJsonArray, QStringList>>(this);
        connect(watcher, &QFutureWatcherBase::finished, this, [=, this] {
            watcher->deleteLater();
            if (epochs.value(id) != epoch || !activeJobs.contains(id))
                return;
            try {
                auto [assets, errors] = watcher->result();
                require(!assets.isEmpty(), errors.isEmpty() ? QStringLiteral("素材无法读取") : errors.join("、"));
                edit(pid, "importAssets", {{"assets", assets}, {"append", true}}, "AI", id, step);
                done();
            } catch (const std::exception &err) {
                failJob(id, QString::fromUtf8(err.what()));
            }
        });
        watcher->setFuture(QtConcurrent::run([path, cache = directory] {
            QStringList errors;
            auto assets = probeFiles({path}, cache, errors);
            return qMakePair(assets, errors);
        }));
        return;
    }
    if (type == "search") {
        QString query = cmd["query"].toString();
        QStringList found;
        for (auto v : db.list("facts")) {
            auto r = v.toObject();
            if ((r["text"].toString() + r["path"].toString()).contains(query, Qt::CaseInsensitive))
                found << r["path"].toString();
        }
        say(scopeId, found.isEmpty() ? "本机已分析的素材中没有匹配项。" : found.join('\n'));
        mark();
        return;
    }
    if (type == "undo" || type == "redo" || type == "undoRound") {
        require(!pid.isEmpty(), "请指定要撤销或重做的项目");
        auto entries = db.undoEntries(pid, type == "redo", type == "undoRound");
        require(!entries.isEmpty(), "没有可操作的历史记录");
        db.transaction([&] {
            for (auto v : entries) {
                auto e = v.toObject();
                Edit::replay(doc, e["patch"].toArray(), type != "redo");
                db.markUndo(e["seq"].toInteger(), type != "redo");
            }
            doc["updatedAt"] = nowISO();
            doc["revision"] = doc["revision"].toInteger() + 1;
            db.saveDocument(doc);
            db.markApplied(step);
        });
        refreshProject(pid);
        done();
        return;
    }
    if (type == "rename") {
        QString instruction = j["prompt"].toString();
        for (const auto &g : j["acceptedGuides"].toArray())
            instruction += " " + g.toObject()["text"].toString();
        cmd["manual"] = containsAny(
            instruction, {"重命名", "更名", "改名", "改为", "改成", "取名", "命名为", "叫作", "叫做", "rename"});
    }
    require(!pid.isEmpty(), "请提供要编辑的项目或视频");
    auto args = cmd;
    if (type == "subtitle" && cmd["clipId"].toString().isEmpty()) {
        mergeCaptionStyle(args, j["style"].toObject()["captionStyle"].toObject(), cmd);
    }
    edit(pid, type, args, "AI", id, step);
    done();
}
void Studio::exportJob(QJsonObject j) {
    const QString id = j["id"].toString(), pid = j["projectId"].toString();
    if (renderers.contains(id))
        return;
    if (!renderers.isEmpty() || media->exporting()) {
        if (j["phase"] != "等待导出") {
            j["phase"] = "等待导出";
            updateJob(j);
        }
        queueAdvance(id, 250);
        return;
    }
    auto doc = j["exportDocument"].toObject();
    if (doc.isEmpty())
        doc = db.get("documents", pid);
    else {
        auto snapshots = doc["assets"].toArray(), latest = db.get("documents", pid)["assets"].toArray();
        for (int i = 0; i < snapshots.size(); ++i) {
            auto a = snapshots[i].toObject();
            if (QFileInfo::exists(a["path"].toString()))
                continue;
            const int at = indexOfId(latest, a["id"].toString());
            if (at >= 0 && QFileInfo::exists(latest[at].toObject()["path"].toString())) {
                a["path"] = latest[at].toObject()["path"];
                snapshots[i] = a;
            }
        }
        doc["assets"] = snapshots;
    }
    require(!doc["clips"].toArray().isEmpty(), "没有可导出的片段");
    auto dest = j["outputPath"].toString();
    if (dest.isEmpty()) {
        const auto part = j["exportPart"].toObject();
        const auto dir = exportFolder(doc, part["directory"].toString(), j["sourcePath"].toString());
        require(QDir().mkpath(dir), "无法创建导出目录");
        dest = freeExportPath(dir, part["name"].toString(doc["name"].toString()));
        j["outputPath"] = dest;
        j["stageFile"] = QDir(dir).filePath(".ant-" + id + ".mp4");
        j["exportDocument"] = doc;
    }
    const QString staged = j["stageFile"].toString();
    j["phase"] = "导出成片";
    j["progress"] = .88;
    updateJob(j);
    if (QFileInfo::exists(dest) && !j["fingerprint"].toString().isEmpty() &&
        fingerprint(dest) == j["fingerprint"].toString()) {
        finishJob(j);
        return;
    }
    auto publish = [this, id, dest, staged] {
        auto job = db.get("jobs", id);
        auto info = MediaEngine::probe(staged);
        require(info["durationMs"].toInteger() > 0, "导出文件校验失败");
        job["fingerprint"] = fingerprint(staged);
        require(!job["fingerprint"].toString().isEmpty(), "无法读取导出文件");
        QString output = dest;
        if (QFileInfo::exists(output))
            output = freeExportPath(QFileInfo(dest).absolutePath(), QFileInfo(dest).completeBaseName());
        job["outputPath"] = output;
        updateJob(job);
        require(QFile::rename(staged, output), "成片移动失败，可重试此步骤");
        finishJob(job);
    };
    if (QFileInfo::exists(staged)) {
        publish();
        return;
    }
    auto renderer = new MediaEngine(this);
    renderers.insert(id, renderer);
    const auto epoch = epochs.value(id);
    connect(renderer, &MediaEngine::exportChanged, this, [this, id, epoch, renderer] {
        if (epochs.value(id) != epoch)
            return;
        auto job = db.get("jobs", id);
        double p = .88 + .115 * renderer->exportProgress();
        if (p > job["progress"].toDouble() + .01) {
            job["progress"] = p;
            updateJob(job);
        }
    });
    connect(renderer, &MediaEngine::exportFinished, this,
            [this, id, epoch, renderer, publish](const QString &, const QString &err) {
                if (renderers.value(id) == renderer)
                    renderers.remove(id);
                renderer->deleteLater();
                if (epochs.value(id) != epoch || !activeJobs.contains(id))
                    return;
                try {
                    if (!err.isEmpty())
                        throw std::runtime_error(err.toStdString());
                    publish();
                } catch (const std::exception &e) {
                    failJob(id, QString::fromUtf8(e.what()));
                }
            });
    renderer->exportProject(doc, staged);
}
void Studio::finishJob(QJsonObject j) {
    const auto id = j["id"].toString(), s = j["scope"].toString(), mid = j["messageId"].toString();
    activeJobs.remove(id);
    safe([&] { suggestProjectTitle(j, true); });
    j["status"] = "completed";
    const auto review = j["editReview"].toObject();
    j["phase"] = j["analysisOnly"].toBool() ? "画面分析已保存"
                 : review["requested"].toBool() ? "复检完成"
                 : j["nameFromContent"].toBool() && !j["manager"].toBool() ? (j["titleUnchanged"].toBool() ? "已保留原名" : "已命名")
                 : j["expertReview"].toObject()["status"] == "needsChanges" ? "审片待处理"
                 : !j["outputPath"].toString().isEmpty() ? "已导出"
                 : j["commands"].toArray().isEmpty() && !j["analysis"].toArray().isEmpty() ? "未修改时间线"
                 : "已完成";
    j["progress"] = 1.0;
    if (j.value("exportDocument").isObject())
        j["expectedStillRanges"] = FinishAnalysis::stillRanges(j.value("exportDocument").toObject());
    j.remove("exportDocument");
    updateJob(j);
    bool grouped = !j["batchId"].toString().isEmpty();
    bool others = false, failed = false;
    int count = 0;
    int retainedNames = 0;
    QStringList delivered;
    for (auto v : db.list("jobHeads")) {
        auto c = v.toObject();
        if (c["messageId"] != mid)
            continue;
        if (!c["manager"].toBool() && !c["analysisOnly"].toBool() && !c["exportOnly"].toBool())
            ++count;
        if (c["phase"] == "已保留原名") ++retainedNames;
        if (c["stage"] == "export" && c["status"] == "completed" && !c["outputPath"].toString().isEmpty())
            delivered.append(c["outputPath"].toString());
        if (c["status"] == "failed" && !c["analysisOnly"].toBool())
            failed = true;
        if (!doneJob(c) && !(c["analysisOnly"].toBool() && c["status"] == "paused"))
            others = true;
    }
    grouped = grouped || (s == "home" && count > 0 &&
                           (j["manager"].toBool() || j["homeManagerId"].isString()));
    if (!others && s != "export") {
        setMessageStatus(s, mid, failed ? "error" : "done");
        QString msg = grouped ? QString("已处理 %1 项剪辑任务。%2")
                                    .arg(count)
                                    .arg(failed ? "有项目需要单独重试。" : "可在批量任务中查看草稿和成片。")
                              : j["reply"].toString();
        if (grouped && j["nameFromContent"].toBool())
            msg = failed ? QStringLiteral("项目命名已处理，未完成的项目可单独重试。")
                         : retainedNames ? QString("已更新 %1 个项目的名称，%2 个保留原名。")
                                               .arg(count - retainedNames).arg(retainedNames)
                         : QString("已按视频内容命名 %1 个项目。").arg(count);
        if (!grouped && review["done"].toBool() && (review["warning"].toBool() || !j["audioNotices"].toArray().isEmpty()) &&
            !review["requested"].toBool() && !j["commands"].toArray().isEmpty())
            msg = QStringLiteral("已保存本轮修改。");
        if (delivered.size() == 1)
            msg += "\n成片已导出到 " + delivered.first();
        else if (delivered.size() > 1)
            msg += QString("\n已分别导出 %1 个文件，可在「导出」打开。\n%2")
                .arg(delivered.size()).arg(delivered.mid(0, 6).join('\n'));
        const auto soundtrack = j["libraryAudioDelivered"].toArray();
        if (!grouped && !soundtrack.isEmpty()) {
            QStringList titles;
            bool credit = false;
            for (const auto &entry : soundtrack) {
                const auto track = entry.toObject();
                titles.append(QStringLiteral("「%1」").arg(track["title"].toString()));
                credit |= track["requiresCredit"].toBool();
            }
            titles.removeDuplicates();
            msg += "\n已添加 " + titles.join("、") + "。";
            if (credit) msg += QStringLiteral("发布时请在「音频 → 已缓存」复制并附上曲目署名。");
        }
        if (!grouped && j["narrationFitSkipped"].toInt() > 0)
            msg += QString("\n有 %1 句旁白超出可用画面时长，已跳过。").arg(j["narrationFitSkipped"].toInt());
        if (!j["automaticTitle"].toString().isEmpty())
            msg += QStringLiteral("\n项目已命名为「%1」。").arg(j["automaticTitle"].toString());
        if (!grouped) {
            const auto notes = j["audioNotices"].toArray();
            for (const auto &note : notes) msg += "\n" + note.toString();
            const auto expert = j["expertReview"].toObject();
            if (expert["summary"].isString()) {
                const auto status = expert["status"].toString();
                const auto heading = status == "passed" ? QStringLiteral("审片通过") :
                    status == "needsChanges" ? QStringLiteral("审片仍有问题") : QStringLiteral("审片");
                msg += "\n" + heading + " · " + expert["summary"].toString();
                if (j["expertRevisionCount"].toInt() > 0)
                    msg += QStringLiteral("（已自动返修 %1 轮）").arg(j["expertRevisionCount"].toInt());
            }
        }
        if (!grouped && review["done"].toBool()) {
            if (!msg.isEmpty()) msg += '\n';
            msg += QString("%1 · %2").arg(review["warning"].toBool() ? "复检提示" : "复检结果", review["report"].toString());
        }
        say(s, msg.isEmpty() ? (j["manager"].toBool() ? "已完成。" : "剪辑已完成并保存。") : msg,
            grouped ? QJsonObject{{"messageId", mid}} : j);
    } else if (!others && s == "export" && !delivered.isEmpty()) {
        feedback(QString("已导出 %1 个文件").arg(delivered.size()));
    }
    emit conversationChanged();
    emit jobsChanged();
    if (j["analysisOnly"].toBool()) {
        const auto parent = j["homeManagerId"].toString();
        if (db.get("jobs", parent)["stage"] == "awaitAnalysis") queueAdvance(parent);
    }
    QTimer::singleShot(0, this, [this, s, j] {
        safe([&] {
            pump();
            dispatchNext(s);
            const QString pid = j["projectId"].toString();
            if (!pid.isEmpty() && pid != s)
                dispatchNext(pid);
        });
    });
}
void Studio::failJob(const QString &id, const QString &reason, const std::source_location &where) {
    auto j = db.get("jobs", id);
    if (j.isEmpty())
        return;
    Diagnostics::record("job.failed", {{"jobId", Diagnostics::id(j.value("id"))}, {"projectId", Diagnostics::id(j.value("projectId"))},
                        {"stage", j.value("stage")}, {"commandIndex", j.value("index").toInt()},
                        {"reason", Diagnostics::errorCode(reason)}}, Diagnostics::Level::Error, where);
    activeJobs.remove(id);
    safe([&] { suggestProjectTitle(j, false); });
    j["status"] = "failed";
    j["error"] = reason;
    j["phase"] = "需要重试";
    j["interruptedRevision"] = db.get("documents", j["projectId"].toString())["revision"];
    updateJob(j);
    auto s = j["scope"].toString();
    if (j["analysisOnly"].toBool()) {
        const auto parent = j["homeManagerId"].toString();
        if (db.get("jobs", parent)["stage"] == "awaitAnalysis") queueAdvance(parent);
    }
    if (s == "export") {
        failure(reason);
    } else {
        setMessageStatus(s, j["messageId"].toString(), "error");
        say(s, j["name"].toString() + " · " + reason, j);
    }
    emit jobsChanged();
    QTimer::singleShot(0, this, [this, s] {
        safe([&] {
            pump();
            dispatchNext(s);
        });
    });
}
void Studio::stopJob(const QString &id, bool pauseScope) {
    auto j = db.get("jobs", id);
    if (j.isEmpty() || doneJob(j))
        return;
    epochs[id]++;
    activeJobs.remove(id);
    const auto stopProcess = [](auto process) {
        if (!process) return;
        process->terminate();
        QTimer::singleShot(500, process.data(), [process] {
            if (process)
                process->kill();
        });
    };
    stopProcess(workers.take(id));
    stopProcess(cliWorkers.take(id));
    if (const auto rendering = motionRenders.take(id)) rendering->store(true);
    auto r = renderers.take(id);
    if (r)
        r->cancelExport();
    j["status"] = "paused";
    j["phase"] = "已暂停";
    j["interruptedRevision"] = db.get("documents", j["projectId"].toString())["revision"];
    updateJob(j);
    QString s = j["scope"].toString();
    if (pauseScope)
        db.put("paused", s, {{"value", true}});
    setMessageStatus(s, j["messageId"].toString(), "stopped");
    emit conversationChanged();
    if (j["analysisOnly"].toBool()) {
        const auto parent = j["homeManagerId"].toString();
        if (db.get("jobs", parent)["stage"] == "awaitAnalysis") queueAdvance(parent);
    }
    if (j["manager"].toBool() && j["stage"] == "awaitAnalysis") {
        for (const auto &entry : db.list("jobHeads")) {
            const auto child = entry.toObject();
            if (child["homeManagerId"] == id && child["analysisOnly"].toBool() &&
                !doneJob(child) && child["status"] != "paused")
                stopJob(child["id"].toString(), false);
        }
    }
}
void Studio::stopTask() {
    safe([&] {
        QString s = scope();
        db.put("paused", s, {{"value", true}});
        for (auto j : db.list("jobHeads")) {
            auto r = j.toObject();
            if ((r["scope"] == s || r["projectId"] == s) && liveJob(r))
                stopJob(r["id"].toString(), false);
        }
        if (dispatching.contains(s)) {
            for (auto m : db.activeMessages(s))
                if (m.toObject()["status"] == "running")
                    setMessageStatus(s, m.toObject()["id"].toString(), "stopped");
        }
        emit jobsChanged();
        emit conversationChanged();
        feedback("已停止本轮，草稿可继续手剪");
        pump();
    });
}
void Studio::resumeQueue() {
    safe([&] {
        QString s = scope();
        db.erase("paused", s);
        for (auto v : db.list("jobHeads")) {
            auto j = v.toObject();
            if ((j["scope"] == s || j["projectId"] == s) && j["status"] == "paused") {
                j = db.get("jobs", j["id"].toString());
                j["status"] = "cancelled";
                j["phase"] = "已停止";
                updateJob(j);
            }
        }
        dispatchNext(s);
        pump();
    });
}
void Studio::cancelJob(const QString &id) {
    safe([&] {
        stopJob(id, false);
        pump();
    });
}
void Studio::retryJob(const QString &id) {
    safe([&] {
        auto j = db.get("jobs", id);
        require(j["status"] == "failed" || j["status"] == "paused" || j["status"] == "cancelled",
                "这个任务无需重试");
        auto p = db.get("projects", j["projectId"].toString());
        require(p["trashedAt"].toString().isEmpty(), "请先从最近删除恢复项目");
        j["status"] = "queued";
        j["phase"] = "等待继续";
        j.remove("error");
        const auto doc = db.get("documents", j["projectId"].toString());
        if (!doc.isEmpty() && j["interruptedRevision"].isDouble() && doc["revision"] != j["interruptedRevision"] &&
            j["index"].toInt() < j["commands"].toArray().size() && !j["manualTechnical"].toBool() &&
            !j["manager"].toBool()) {
            j["manualContinuation"] = true;
            j["stage"] = "plan";
            j.remove("reviewRevision");
            j.remove("planFeedback");
        }
        if (j["sceneNarration"].toBool() && j["index"].toInt() == 0 &&
            j["commands"].toArray().isEmpty()) {
            j.remove("automaticVisionUnavailable");
            j.remove("visionNotice");
            j.remove("analysisConnection");
            j.remove("analysis");
            if (j["stage"] != "prepare")
                j["stage"] = "analyze";
        }
        db.erase("paused", j["scope"].toString());
        setMessageStatus(j["scope"].toString(), j["messageId"].toString(), "running");
        updateJob(j);
        pump();
    });
}
void Studio::steer(const QString &mid) {
    safe([&] {
        auto s = scope();
        auto m = db.get("chat/" + s, mid);
        require(m["status"] == "queued" || m["status"] == "pending", "这条消息当前不在队列中");
        QJsonObject guide{{"id", mid},
                          {"scope", s},
                          {"text", m["text"]},
                          {"selectedClipId", m["selectedClipId"]},
                          {"playheadMs", m["playheadMs"]},
                          {"attachments", m["attachments"]}};
        int n = 0;
        for (auto v : db.list("jobHeads")) {
            auto j = v.toObject();
            if (!liveJob(j) || (j["scope"] != s && j["projectId"] != s))
                continue;
            if (!m["batchId"].toString().isEmpty() && m["batchId"] != j["batchId"])
                continue;
            if (j["stage"] == "export")
                continue;
            j = db.get("jobs", j["id"].toString());
            auto guides = j["guides"].toArray();
            guides.append(guide);
            j["guides"] = guides;
            updateJob(j);
            ++n;
        }
        if (n == 0 && dispatching.contains(s)) {
            for (auto entry : db.activeMessages(s)) {
                auto owner = entry.toObject();
                if (owner["role"] != "user" || owner["status"] != "running")
                    continue;
                auto guides = owner["earlyGuides"].toArray();
                guides.append(guide);
                owner["earlyGuides"] = guides;
                db.transaction([&] {
                    recordMessage(s, owner);
                    setMessageStatus(s, mid, "steering");
                });
                emit conversationChanged();
                return;
            }
        }
        if (n == 0) {
            feedback("当前任务已到导出或完成阶段，消息保留在队列中");
            return;
        }
        setMessageStatus(s, mid, "steering");
        emit conversationChanged();
    });
}
void Studio::sendToBatch(const QString &bid, const QString &text) {
    safe([&] {
        auto prompt = text.trimmed();
        require(!prompt.isEmpty(), "请输入要求");
        QJsonArray items;
        bool running = false;
        for (auto v : db.list("jobHeads")) {
            auto j = v.toObject();
            if (j["batchId"] != bid)
                continue;
            items << QJsonObject{{"kind", "project"}, {"projectId", j["projectId"]}, {"name", j["name"]}};
            if (liveJob(j))
                running = true;
        }
        require(!items.isEmpty(), "批次不存在");
        recordMessage("home", {{"role", "user"},
                               {"text", prompt},
                               {"batchId", bid},
                               {"status", running ? "queued" : "pending"},
                               {"attachments", items},
                               {"styleId", activeStyleId()},
                               {"connectionId", activeConnectionId()}});
        emit conversationChanged();
        dispatchNext("home");
    });
}
void Studio::pauseBatch(const QString &bid) {
    safe([&] {
        for (auto v : db.list("jobHeads")) {
            auto j = v.toObject();
            if (j["batchId"] == bid && liveJob(j))
                stopJob(j["id"].toString(), false);
        }
        pump();
    });
}
void Studio::resumeBatch(const QString &bid) {
    safe([&] {
        for (auto v : db.list("jobHeads")) {
            auto j = v.toObject();
            if (j["batchId"] == bid && j["status"] == "paused")
                retryJob(j["id"].toString());
        }
        pump();
    });
}
void Studio::resumeAfterOpen() {
    safe([&] {
        restoreProxyQueue();
        struct MessageJobs { bool pending = false; bool failed = false; };
        QHash<QString, MessageJobs> indexed;
        QStringList interrupted;
        for (const auto &entry : db.list("jobHeads")) {
            const auto job = entry.toObject();
            auto &state = indexed[job["messageId"].toString()];
            state.pending = state.pending || !doneJob(job);
            state.failed = state.failed || job["status"] == "failed";
            if (job["status"] == "running") interrupted.append(job["id"].toString());
        }
        if (!interrupted.isEmpty()) {
            db.transaction([&] {
                for (const auto &id : interrupted) {
                    auto job = db.get("jobs", id);
                    job["status"] = "queued";
                    job["phase"] = "恢复上次进度";
                    db.put("jobs", id, job);
                    db.put("jobHeads", id, jobSummary(job));
                }
            });
            Diagnostics::record("job.recovered", {{"count", interrupted.size()}});
            emit jobsChanged();
        }
        QStringList scopes{"home"}, pendingScopes;
        for (const auto &entry : db.list("projects")) {
            const auto project = entry.toObject();
            if (project["trashedAt"].toString().isEmpty()) scopes << project["id"].toString();
        }
        for (const auto &scope : scopes) {
            bool dispatchPending = false;
            for (const auto &entry : db.activeMessages(scope)) {
                const auto message = entry.toObject();
                if (message["role"] != "user") continue;
                if (message["status"] == "pending" || message["status"] == "queued") dispatchPending = true;
                if (message["status"] != "running") continue;
                const auto id = message["id"].toString();
                const auto job = indexed.constFind(id);
                if (job == indexed.cend()) {
                    setMessageStatus(scope, id, "pending");
                    dispatchPending = true;
                } else if (!job->pending) {
                    setMessageStatus(scope, id, job->failed ? "error" : "done");
                }
            }
            if (dispatchPending) pendingScopes.append(scope);
        }
        restoreManualExport();
        pump();
        for (const auto &scope : pendingScopes) dispatchNext(scope);
    });
}
