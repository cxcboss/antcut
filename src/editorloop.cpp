#include "studio.h"
#include "common.h"
#include "core/diagnostics.h"
#include "core/edits.h"
#include "core/transitions.h"
#include "core/managercontext.h"
#include "editplan.h"
#include "selectedstylecomposition.h"
#include <algorithm>

namespace {
constexpr int repairLimit = 3;

QJsonObject reportedCommand(const QJsonObject &command) {
    return without(command, {"stepId", "path", "asset", "referenceAudio"});
}
}

QString Studio::verifyEditStep(QJsonObject &job, const QJsonObject &command, const QString &step) {
    const auto type = command["type"].toString();
    const auto pid = job["projectId"].toString();
    const auto document = db.get("documents", pid);
    const auto clips = document["clips"].toArray(), assets = document["assets"].toArray();
    const auto revision = document["revision"].toInteger();
    const bool changed = revision > job["stepStartRevision"].toInteger(revision);
    if (document.isEmpty() || !db.applied(step)) return QStringLiteral("此操作没有已提交的结果");
    const auto mediaExists = [&](const QJsonObject &clip) {
        const auto i = indexOfId(assets, clip["assetId"].toString());
        if (i < 0) return false;
        const auto asset = assets.at(i).toObject();
        return clip["durationMs"].toInteger() > 0 && QFileInfo(asset["path"].toString()).size() > 44;
    };
    const bool skipped = job["fitSkippedStep"] == step;
    if (skipped) {
        job.remove("fitSkippedStep");
    } else if (type == "addLibraryAudio" && job["reusedMusicStep"] == step) {
        job.remove("reusedMusicStep");
    } else if (type == "readClip") {
        const auto voice = Edit::speechClips(document, command["clipId"].toString())["voice"].toObject();
        if (!mediaExists(voice) || (command["sourceVoice"].isObject() && !voice["speechReference"].isObject()))
            return QStringLiteral("重新打开草稿后没有找到本步生成的参考配音");
    } else if (type == "narrate" || type == "generateSound" || type == "addLibraryAudio" ||
               type == "createMotionGraphic" || type == "separateVocals") {
        if (!changed) return QStringLiteral("合成或下载完成后，没有可核对的片段写入时间线");
        if (type == "narrate" && !std::any_of(clips.cbegin(), clips.cend(), [&](const auto &value) {
                const auto voice = value.toObject();
                if (voice["track"] != "voice" || voice["text"] != command["text"] || !mediaExists(voice) ||
                    (command["sourceVoice"].isObject() && !voice["speechReference"].isObject())) return false;
                const auto lines = command["captionLines"].toArray();
                if (lines.isEmpty()) return true;
                int seen = 0;
                auto cursor = voice["startMs"].toInteger();
                for (const auto &entry : clips) {
                    const auto caption = entry.toObject();
                    if (caption["track"] != "subtitle" || caption["paragraphVoiceId"] != voice["id"]) continue;
                    if (seen >= lines.size() || lines.at(seen++) != caption["text"] ||
                        caption["startMs"].toInteger() < cursor) return false;
                    cursor = caption["startMs"].toInteger() + caption["durationMs"].toInteger();
                }
                return seen == lines.size() && cursor == voice["startMs"].toInteger() + voice["durationMs"].toInteger();
            })) return QStringLiteral("没有找到与请求文案和音色对应的配音文件");
    } else if (type == "remove" || type == "removeClips") {
        const auto ids = type == "remove" ? QJsonArray{command["clipId"]} : command["clipIds"].toArray();
        for (const auto &value : ids)
            if (indexOfId(clips, value.toString()) >= 0) return QStringLiteral("要删除的片段仍在时间线上");
    } else if(type=="setTransition"){
        // A revision or unrelated delta cannot prove the intended cut.
        // Re-applying this idempotent exact transition to a private copy
        // must leave the saved clip array unchanged.
        try{
            auto check=document;
            Transition::apply(check,command);
            if(check["clips"]!=document["clips"])return QStringLiteral("保存的转场未落在指定有效切点");
        }catch(const std::exception&){return QStringLiteral("指定的转场切点已变化，无法核对");}
    } else if (type == "setTrackEnabled") {
        for (const auto &value : clips) {
            const auto clip = value.toObject();
            if (clip["track"] == command["track"] && clip["videoLane"].toString() == command["videoLane"].toString() &&
                clip["disabled"].toBool() == command["enabled"].toBool())
                return QStringLiteral("轨道启用状态与本次要求不符");
        }
    } else if (type == "setWorkRange") {
        const auto range = document["workRange"].toObject();
        if (command["clear"].toBool() ? !range.isEmpty() :
            ((command.contains("inMs") && command["inMs"] != range["inMs"]) ||
             (command.contains("outMs") && command["outMs"] != range["outMs"])))
            return QStringLiteral("保存的时间线选区与要求不符");
    }
    auto steps = job["verifiedSteps"].toArray();
    steps.append(QJsonObject{{"index", job["index"]}, {"command", reportedCommand(command)},
                             {"result", skipped ? "skipped" : changed ? "saved" : "unchanged"}, {"revision", revision},
                             {"clipCount", clips.size()}, {"durationMs", endOf(clips)}});
    if (steps.size() > 150) steps.removeFirst();
    job["verifiedSteps"] = steps;
    if (!skipped && EditPlan::timelineCommand(type) && db.applied("delta/" + pid + "/" + step))
        job["savedTimelineEdit"] = true;
    Diagnostics::record("editor.step_checked", {{"jobId", Diagnostics::id(job["id"])}, {"command", type},
        {"index", job["index"]}, {"changed", changed}, {"skipped", skipped}, {"revision", revision}});
    return {};
}

bool Studio::repairEditStep(QJsonObject job, const QString &reason) {
    const auto id = job["id"].toString();
    const auto index = job["index"].toInt();
    const auto queue = job["commands"].toArray();
    const bool rebuild = job["timelineRebuildTarget"].isString();
    const auto previousRepairs = job["repairCount"].toInt();
    const auto perStep = job["lastRepairedIndex"].toInt(-1) == index ? job["stepRepairCount"].toInt() : 0;
    if (job["legacyUnconfirmedStep"].toBool() || !job["verifiedEditing"].toBool() || job["stage"] != "execute" || job["status"] != "running" ||
        !activeJobs.contains(id) || index < 0 || index >= queue.size() ||
        previousRepairs >= (rebuild ? 12 : repairLimit) || (rebuild && perStep >= repairLimit))
        return false;
    const auto command = queue.at(index).toObject();
    const auto marker = command["stepId"].toString();
    if (marker.isEmpty() || job["activityStepId"] != marker) return false;
    const auto tool = command["type"].toString();
    if (!EditPlan::timelineCommand(tool) || tool == "addMarker" || tool == "addSticker" || tool == "resize")
        return false;
    const auto revision = db.get("documents", job["projectId"].toString())["revision"].toInteger();
    const bool changed = revision != job["stepStartRevision"].toInteger(revision);
    if (changed && !db.applied(id + "/" + marker)) return false;
    job["executionFeedback"] = QJsonObject{{"command", reportedCommand(command)}, {"index", index},
        {"reason", ManagerContext::safeText(reason, 400)}, {"changedTimeline", changed}};
    job["repairCount"] = previousRepairs + 1;
    if (rebuild) {
        job["lastRepairedIndex"] = index;
        job["stepRepairCount"] = perStep + 1;
    }
    job["stage"] = "plan";
    job["phase"] = "正在根据操作结果重排剩余步骤";
    job.remove("activityStepId");
    job.remove("checkingCompletion");
    Diagnostics::record("editor.step_replanning", {{"jobId", Diagnostics::id(id)}, {"index", index},
        {"command", command["type"]}, {"reason", Diagnostics::errorCode(reason)}, {"attempt", job["repairCount"]}},
        Diagnostics::Level::Warning);
    updateJob(job);
    queueAdvance(id, 30);
    return true;
}

void Studio::acceptCompletionCheck(QJsonObject job, const QJsonObject &reply) {
    const auto id = job["id"].toString();
    const auto check = reply["completionCheck"].toObject();
    const auto state = check["status"].toString();
    const auto summary = ManagerContext::safeText(check["summary"].toString(), 420);
    const auto commands = reply["commands"].toArray();
    const auto document = db.get("documents", job["projectId"].toString());
    if(SelectedStyleComposition::requested(job)){
        const auto proof=SelectedStyleComposition::current(db,job,document);
        if(proof.isEmpty()||!SelectedStyleComposition::recordsCurrent(db,job,proof)||!SelectedStyleComposition::reviewCurrent(db,job,document)||
           !SelectedStyleComposition::trimPlan(proof,document,commands)){
            job["outcomeNotVerified"]=true;job["outcomePartial"]=db.hasRoundEdits(job.value("projectId").toString(),id);
            job["wantsExport"]=false;updateJob(job);failJob(id,"已保存主画面或返修范围待核对。");return;
        }
    }
    const auto verified = job["verifiedSteps"].toArray();
    const bool savedEdit=job["savedTimelineEdit"].toBool()&&db.hasRoundEdits(job["projectId"].toString(),id);
    const bool requiresEdit = job["requiresTimelineEdit"].toBool();
    QJsonObject report{{"jobId", Diagnostics::id(id)}, {"projectId", Diagnostics::id(job["projectId"])},
        {"steps", verified.size()}, {"revision", document["revision"]}, {"commandCount", commands.size()},
        {"savedTimelineEdit", savedEdit}};
    if (QStringList{"passed", "needsChanges", "informational", "blocked"}.contains(state))
        report["replyStatus"] = state;
    // Host validation is independent of the provider/helper. A malformed
    // verifier cannot cause paragraph repair or any edit; at most one host
    // correction for an otherwise accepted malformed envelope. Helpers'
    // own exhausted protocol rejection remains terminal in planJob.
    const bool validStatus=report.contains("replyStatus");
    const bool validEnvelope=reply["completionCheck"].isObject()&&reply["commands"].isArray()&&validStatus&&
        !summary.isEmpty()&&((state=="needsChanges")==!commands.isEmpty());
    if(!validEnvelope){
        report["result"]="unmet";report["reason"]="completion_commands_inconsistent";
        Diagnostics::record("editor.completion_checked",report,Diagnostics::Level::Warning);
        const QString feedback=QStringLiteral("验收回复格式无效。completionCheck.status 为 needsChanges 时必须提供非空且有效的修复 commands；passed、informational、blocked 时 commands 必须为空。请核对当前已保存草稿，不重复已执行步骤。");
        if(!job["completionProtocolRepair"].toBool()&&connectionConfig(job["connectionId"].toString())["kind"]!="local"){
            job["completionProtocolRepair"]=true;job["planFeedback"]=feedback;
            job["checkingCompletion"]=true;job["stage"]="plan";job["phase"]="正在核对验收回复";
            updateJob(job);queueAdvance(id,30);return;
        }
        const auto publicProject=job["timelineRebuildTarget"].toString(job["projectId"].toString());
        job["outcomeNotVerified"]=true;job["outcomePartial"]=db.hasRoundEdits(publicProject,id);
        job["lastValidatedPlanError"]=ManagerContext::safeText(feedback,400);
        updateJob(job);failJob(id,QStringLiteral("模型验收不完整，请重新核对草稿。"));return;
    }
    const auto clips = document["clips"].toArray();
    QJsonArray missing;
    const auto ids = [](const QJsonArray &array) {
        QSet<QString> result;
        for (const auto &entry : array) result.insert(entry.toString());
        return result;
    };
    for (const auto &entry : job["paragraphTargets"].toArray()) {
        const auto command = entry.toObject();
        const auto targets = ids(command["replaceVoiceClipIds"].toArray());
        const auto completed = std::any_of(clips.cbegin(), clips.cend(), [&](const auto &value) {
            const auto voice = value.toObject();
            return voice["track"] == "voice" && !voice["disabled"].toBool() &&
                (!command["sourceVoice"].isObject() || voice["speechReference"].isObject()) &&
                ids(voice["paragraphReplaces"].toArray()) == targets;
        });
        if (!completed) missing.append(command);
    }
    const auto subtitle = job["requiredSubtitle"].toObject();
    if (!subtitle.isEmpty() && !std::any_of(clips.cbegin(), clips.cend(), [&](const auto &entry) {
            const auto clip = entry.toObject();
            return clip["track"] == "subtitle" && clip["text"] == subtitle["text"] && clip["startMs"] == subtitle["startMs"];
        })) missing.append(subtitle);
    if (!missing.isEmpty()) {
        if (job["repairCount"].toInt() < repairLimit) {
            job["executionFeedback"] = QJsonObject{{"reason", "草稿仍缺少指定的段落配音或时间点字幕"}};
            job["repairCount"] = job["repairCount"].toInt() + 1;
            report["result"] = "pending_paragraphs";
            report["missingCount"] = missing.size();
            Diagnostics::record("editor.completion_checked", report, Diagnostics::Level::Warning);
            acceptCommands(job, {{"reply", "继续写入缺少的配音或字幕"}, {"commands", missing}}, false);
        } else {
            failJob(id, QStringLiteral("仍有 %1 项指定配音或字幕没有达到要求，已保存通过核对的编辑").arg(missing.size()));
        }
        return;
    }
    if (((state == "passed" && (requiresEdit ? savedEdit : !verified.isEmpty() || job["wantsExport"].toBool())) ||
         (state == "informational" && verified.isEmpty() &&
         !requiresEdit && !job["wantsExport"].toBool() && !job["sourceStudy"].toBool())) &&
        commands.isEmpty() && !summary.isEmpty()) {
        job["completionReport"] = summary;
        job["reply"] = state == "informational" ? reply["reply"] : QJsonValue(summary);
        job["verifiedRevision"] = document["revision"];
        job["stage"] = "execute";
        job.remove("checkingCompletion");
        report["result"] = state;
        Diagnostics::record("editor.completion_checked", report);
        updateJob(job);
        queueAdvance(id);
        return;
    }
    const auto checkRepairs = job["completionRepairs"].toInt();
    if (state == "needsChanges" && !commands.isEmpty() && !summary.isEmpty() && checkRepairs < repairLimit) {
        job["completionRepairs"] = checkRepairs + 1;
        job["executionFeedback"] = QJsonObject{{"reason", summary}};
        job["repairCount"] = job["repairCount"].toInt() + 1;
        report["result"] = "repair";
        report["attempt"] = job["completionRepairs"];
        Diagnostics::record("editor.completion_checked", report);
        acceptCommands(job, reply, false);
        return;
    }
    QString reason;
    if (!reply["completionCheck"].isObject()) reason = "completion_check_missing";
    else if (!report.contains("replyStatus")) reason = "completion_status_invalid";
    else if (summary.isEmpty()) reason = "completion_summary_missing";
    else if ((state == "needsChanges") == commands.isEmpty()) reason = "completion_commands_inconsistent";
    else if (state == "blocked") reason = "completion_blocked";
    else if (state == "needsChanges") reason = "completion_repair_limit";
    else if (state == "passed") reason = "completion_no_saved_edit";
    else reason = "completion_edit_marked_informational";
    report["result"] = "unmet";
    report["reason"] = reason;
    Diagnostics::record("editor.completion_checked", report, Diagnostics::Level::Warning);
    const auto publicProject=job["timelineRebuildTarget"].toString(job["projectId"].toString());
    const bool publicSaved=db.hasRoundEdits(publicProject,id);
    QString message=(publicSaved?QStringLiteral("剪辑要求还未全部达到，已保留本轮修改 · "):
        QStringLiteral("剪辑要求还未全部达到，本轮尚未写入修改 · "))+summary;
    if(reason=="completion_no_saved_edit")message=QStringLiteral("验收时未发现本轮已保存的时间线修改");
    job["outcomeNotVerified"]=true;job["outcomePartial"]=publicSaved;updateJob(job);
    failJob(id,message);
}
