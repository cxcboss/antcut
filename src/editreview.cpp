#include "studio.h"
#include "audiocatalog.h"
#include "common.h"
#include "core/edits.h"
#include "core/diagnostics.h"
#include "core/managercontext.h"
#include "editplan.h"
#include "projectroute.h"
#include "scopeevidence.h"
#include "derivedaudioauthority.h"
#include "creativeauthority.h"
#include "providerwholescope.h"
#include "selectedstylecomposition.h"
#include "core/transitions.h"

#include <algorithm>

namespace {
QString seconds(qint64 milliseconds) {
    auto text = QString::number(milliseconds / 1000., 'f', 3);
    while (text.endsWith('0')) text.chop(1);
    if (text.endsWith('.')) text.chop(1);
    return text + QStringLiteral(" 秒");
}

QJsonArray savedGaps(const QJsonObject &document) {
    QJsonArray gaps;
    for (const auto &[start, end] : Edit::videoGaps(document))
        gaps.append(QJsonObject{{"startMs", start}, {"endMs", end}});
    return gaps;
}

QString originalIntent(const Store &db, const QJsonObject &job) {
    auto text = job["prompt"].toString().trimmed();
    if (text.startsWith("是的") || text.startsWith("对，") || text.startsWith("对,") ||
        text == "对" || text.startsWith("确认") || text.startsWith("就按")) {
        const auto conversation = ManagerContext::projectConversation(db, job["projectId"].toString(), job);
        bool clarification = false;
        for (auto index = conversation.size(); index > 0; --index) {
            const auto message = conversation.at(index - 1).toObject();
            if (message["role"] == "assistant" &&
                message["status"] == "done" && containsAny(message["text"].toString(), {"确认", "还是", "？", "?"}))
                clarification = true;
            if (message["role"] == "user") {
                if (clarification) text = message["text"].toString() + '\n' + text;
                break;
            }
        }
    }
    for (const auto *field : {"acceptedGuides", "handling"})
        for (const auto &entry : job[field].toArray()) text += '\n' + entry.toObject()["text"].toString();
    return text;
}

}

QString Studio::editIntent(const QJsonObject &job) const { return originalIntent(db, job); }

void Studio::configureEditReview(QJsonObject &job, const QJsonArray &commands, int completed) {
    const auto pid = job["projectId"].toString();
    if (pid.isEmpty() || job["analysisOnly"].toBool() || job["manager"].toBool()) return;
    const auto document = db.get("documents", pid);
    if(SelectedStyleComposition::requested(job)){
        // Limited main-picture trimming is a deterministic native review,
        // not consent for whole-project visual/audio review or derived edits.
        // Do not inherit generic repair flags from a prior/cold job.
        job["editReview"]=QJsonObject{{"selectedStyle",true},{"preflightIndex",-1},{"done",false}};
        return;
    }
    if(ProviderWholeScope::guardedVisual(db,job)){
        // No autonomous cleanup, trim-tail, mixing or derived review writes.
        // Final review is actual native geometry and authorized visual-only
        // evidence. A new repair must pass the original explicit scope.
        job["editReview"]=QJsonObject{{"wholeSelectedStyle",true},{"preflightIndex",-1},{"expert",true},{"done",false}};
        return;
    }
    const auto clips = document["clips"].toArray();
    int afterPicture = 0;
    bool writesVoiceOrCaption = false, producesMaterial = false;
    for (qsizetype i = 0; i < commands.size(); ++i) {
        const auto command = commands.at(i).toObject();
        if (EditPlan::pictureCommand(command, clips)) afterPicture = int(i) + 1;
        const auto type = command["type"].toString();
        producesMaterial = producesMaterial || type == "createGraphic" || type == "createMotionGraphic" || type == "generateSound" ||
                           type == "setTransition" || type == "addLibraryAudio" || type == "addClip" ||
                           type == "addSticker" || type == "move" || type == "trim" || type == "setClipEnabled" ||
                           type == "setTrackEnabled";
        writesVoiceOrCaption = writesVoiceOrCaption || type == "narrate" || type == "readClip" || type == "subtitle";
    }
    const auto previous = job["editReview"].toObject();
    const auto intent = editIntent(job);
    const auto wholeProof=ProviderWholeScope::pending(job)?ProviderWholeScope::current(db,job,document):QJsonObject{};
    const auto wholeSpec=wholeProof.value("constraints").toObject();
    const auto total=wholeSpec.value("totalDuration").toObject();
    const auto [minDuration,maxDuration]=wholeSpec.isEmpty()?EditPlan::durationGoal(intent):
        QPair<qint64,qint64>{total.value("minMs").toInteger(),total.value("maxMs").toInteger()};
    // Final technical/quality review must honor the same immutable owner
    // prohibitions as native plan preparation. Do not turn "no music" or
    // "no transition" into a missing requirement and ask the model to add it.
    auto frozen = job.contains("creativeIntentKey")
        ? creativeBasis(job) : CreativeAuthority::protection(intent,document);
    for(const auto&entry:job["creativeGuideProtections"].toArray()){
        const auto p=entry.toObject()["protection"].toObject();
        for(auto key:{"forbidNewMusic","forbidNewTransition"})
            if(p[key].toBool())frozen[key]=true;
    }
    const auto wholeFlags=WholePurpose::flags(wholeSpec);
    for(auto it=wholeFlags.constBegin();it!=wholeFlags.constEnd();++it)if(it.value().toBool())frozen[it.key()]=true;
    const bool musicRequired=DerivedAudioAuthority::ownerAuthority(job["prompt"].toString(),intent).music&&!frozen["forbidNewMusic"].toBool();
    const bool transitionRequired=EditPlan::requestsTransition(intent)&&!frozen["forbidNewTransition"].toBool();
    const auto namedMusic = musicRequired?EditPlan::namedMusic(job["prompt"].toString(), audioCatalog->cached()):QJsonObject{};
    bool overlayRequested = false, insertRequested = false;
    for (const auto &clause : intent.split(QRegularExpression(QStringLiteral("[。；;，,！？\\n]")),Qt::SkipEmptyParts)) {
        if (containsAny(clause,{"不要","不用","删除","去掉","保留","怎么","如何","有哪些","查看"})) continue;
        overlayRequested |= containsAny(clause,{"动画图表","动态图表","动画表格","动态数据表","动画信息卡"}) &&
            containsAny(clause,{"叠","加","放","做","制作","生成"});
        insertRequested |= containsAny(clause,{"章节卡","章节片段","独立过场","独立动效"}) &&
            containsAny(clause,{"插","之间放","之间加"});
    }
    if (afterPicture == 0 && !producesMaterial && !overlayRequested && !insertRequested &&
        (!writesVoiceOrCaption || Edit::videoTimelineRanges(document).isEmpty()) && previous.isEmpty()) return;
    const bool preserve = containsAny(intent, {"保留黑场", "保留黑屏", "保留空白", "留出空白", "保留间距", "保持时间线", "保持摆放位置",
                                              "不改变位置", "不移动", "不要移动", "保持现有剪辑"});
    const bool continuous = !preserve && (EditPlan::continuous(intent) ||
        job["timelineRebuild"].toBool() || (minDuration > 0 && containsAny(intent, {"剪出", "剪成", "剪一下", "精剪", "成片", "版本"})));
    const bool whole = continuous && (afterPicture > 0 || previous["continuous"].toBool());
    // Schedule existing expert review only for an actually admitted
    // picture plan with a current ordinary whole-source certificate. The
    // remote review itself still requires the durable actual picture delta.
    const bool certifiedWhole=afterPicture>0&&!wholeProof.isEmpty();
    const bool creative = certifiedWhole || overlayRequested || insertRequested || EditPlan::montage(intent) || std::any_of(commands.begin(), commands.end(), [](const auto &value) {
        return value.toObject()["type"] == "createMotionGraphic";
    }) || afterPicture > 0 &&
        containsAny(intent, {"成片", "vlog", "探店", "教程", "短剧", "口播", "开箱", "按画面", "精彩", "风格", "剪好"});
    job["editReview"] = QJsonObject{{"continuous", whole}, {"preserve", preserve},
        {"expert", creative || previous["expert"].toBool()}, {"requested", previous["requested"].toBool()},
        {"musicRequired", musicRequired}, {"transitionRequired", transitionRequired},
        {"motionOverlayRequired",overlayRequested},{"motionInsertRequired",insertRequested},
        {"musicId", namedMusic["id"]}, {"musicTitle", namedMusic["title"]},
        {"preflightIndex", whole && afterPicture >= completed && afterPicture < commands.size() && writesVoiceOrCaption ? afterPicture : -1},
        {"minMs", whole ? minDuration : 0}, {"maxMs", whole ? maxDuration : 0},
        {"originalGaps", previous["originalGaps"].isArray() ? previous.value("originalGaps") : QJsonValue(savedGaps(document))},
        {"closedMs", previous["closedMs"].toInteger()}, {"tailClipsAdjusted", previous["tailClipsAdjusted"].toInt()}};
}

bool Studio::prepareRequestedEditReview(QJsonObject &job) {
    if (job["projectId"].toString().isEmpty() || job["analysisOnly"].toBool() || job["manager"].toBool()) return false;
    static const QRegularExpression direct(QStringLiteral(
        R"(^(?:(?:请|帮我|再|先)\s*)*(?:复检|检查|自检|复查|审片)(?:一下|一下这个|一下这条)?(?:成片|视频|剪辑|项目|时间线)?(?:[，、,并且\s]*(?:并)?修复(?:中间的|时间线的)?(?:黑屏|黑场|空白|空隙|片尾越界|片尾多余素材))?[。！!？?]?$)"));
    auto prompt = job["prompt"].toString().trimmed();
    static const QRegularExpression replaceVoice(QStringLiteral(R"([，,、；;]\s*(?:把)?(?:换掉系统配音|系统配音换成当前风格)[。！!]?$)"));
    const auto replacement = replaceVoice.match(prompt);
    if (replacement.hasMatch()) prompt.truncate(replacement.capturedStart());
    if (!direct.match(prompt).hasMatch()) return false;
    QJsonArray readings;
    if (replacement.hasMatch()) {
        const auto document = db.get("documents", job["projectId"].toString());
        for (const auto &entry : document["clips"].toArray()) {
            const auto clip = entry.toObject();
            if (clip["track"] != "voice" || clip["disabled"].toBool() ||
                !containsAny(clip["speechSource"].toString(), {"macOS 系统语音", "Windows 系统语音"})) continue;
            QJsonObject command{{"type", "readClip"}, {"clipId", clip["id"]}, {"stepId", newId()}};
            const auto choice = clip["speechChoice"].toString();
            const auto style = styleConfig(choice.startsWith("style:") ? choice.mid(6) : QString());
            const auto voice = style["voicePreset"].toString();
            if (!voice.isEmpty() && voice != "system") command["styleId"] = style["id"];
            else {
                const auto natural = styleConfig("shop-visit");
                require(natural["voicePreset"].isString() && natural["voicePreset"] != "system", "请先在剪辑风格选一个配音音色");
                command["styleId"] = natural["id"];
            }
            readings.append(command);
        }
    }
    job["wantsExport"] = false;
    job["commands"] = readings;
    job["reviewPass"] = readings.isEmpty() ? "final" : "picture";
    const bool tailOnly = prompt.contains("片尾");
    job["editReview"] = QJsonObject{{"requested", true}, {"expert", prompt.contains("审片")},
                                    {"continuous", prompt.contains("修复") && !tailOnly}, {"trimTail", tailOnly},
                                    {"preflightIndex", -1}, {"originalGaps", QJsonArray{}}};
    job["stage"] = "review";
    job["phase"] = readings.isEmpty() ? "正在复检成片" : "配音前检查画面";
    updateJob(job);
    queueAdvance(job["id"].toString(), 35);
    return true;
}

void Studio::reviewSelectedStyle(QJsonObject job) {
    const auto id=job.value("id").toString(),pid=job.value("projectId").toString();
    const auto document=db.get("documents",pid);
    if(!activeJobs.contains(id)||job.value("status")!="running"||
       !SelectedStyleComposition::reviewCurrent(db,job,document)){
        job.remove("outcomeVerified");job["outcomeNotVerified"]=true;
        job["outcomePartial"]=db.hasRoundEdits(pid,id);job["wantsExport"]=false;
        updateJob(job);failJob(id,QStringLiteral("主画面复检未通过，已保留草稿。"));return;
    }
    // Actual saved scope/history replay, no new gaps, protected playback
    // intervals intact. We did not view edited media or perform an aesthetic
    // assessment. The independent scoped completion verify still follows.
    const QString report=QStringLiteral("已核对主画面缩短、画面间隙及其他片段保留");
    job["editReview"]=QJsonObject{{"selectedStyle",true},{"preflightIndex",-1},{"done",true},
        {"report",report},{"warning",false},{"technicalIssue",false}};
    job["expertReview"]=QJsonObject{{"status","local"},{"summary",report},{"visual",false}};
    job.remove("reviewPass");job["stage"]="execute";job["phase"]="复检完成";
    updateJob(job);queueAdvance(id);
}

void Studio::reviewEdit(QJsonObject job) {
    if(SelectedStyleComposition::requested(job)){reviewSelectedStyle(job);return;}
    if(ProviderWholeScope::guardedVisual(db,job)){
        const auto id=job.value("id").toString(),pid=job.value("projectId").toString();
        const auto document=db.get("documents",pid),proof=ProviderWholeScope::current(db,job,document);
        auto spec=ProviderWholeScope::nativeConstraints(db,job,document);
        QJsonObject initial;QString error;
        try{
            require(activeJobs.contains(id)&&job.value("status")=="running"&&job.value("reviewPass")=="final"&&
                !proof.isEmpty()&&!spec.isEmpty()&&ProviderWholeScope::nativeRoundCurrent(db,job,document,proof,&initial)&&
                db.hasRoundEdits(pid,id)&&job.value("savedTimelineEdit").toBool(),"主画面实际保存待核对。");
            WholePurpose::verifyPicture(spec,initial,document);
        }catch(const std::exception&e){error=QString::fromUtf8(e.what());}
        if(!error.isEmpty()){
            job["outcomeNotVerified"]=true;job["outcomePartial"]=db.hasRoundEdits(pid,id);job["wantsExport"]=false;
            updateJob(job);failJob(id,error);return;
        }
        // Only facts derived from certified primary picture. No full-doc
        // report, audio count, source name, voice script or hidden peers.
        const auto primary=WholePurpose::actualPrimaryRows(document);
        const auto ranges=Edit::videoTimelineRanges(ProviderWholeScope::primaryDocument(document));
        const auto end=ranges.isEmpty()?0:ranges.last().second;
        const bool continuous=ranges.size()==1&&ranges.first().first==0;
        job["editReview"]=QJsonObject{{"wholeSelectedStyle",true},{"preflightIndex",-1},{"done",true},
            {"warning",false},{"technicalIssue",false},{"durationMs",end},{"pictureContinuous",continuous},{"videoCount",primary.size()}};
        job.remove("reviewPass");job["stage"]="expertReview";job["phase"]="正在审片";
        updateJob(job);queueAdvance(id);return;
    }
    auto review = job["editReview"].toObject();
    const auto id = job["id"].toString(), pid = job["projectId"].toString();
    const auto pass = job["reviewPass"].toString();
    const bool final = pass == "final";
    const bool requested = review.value("requested").toBool();
    const bool repair = review["continuous"].toBool();
    // A direct review only authorizes its named repair, even on the local path.
    const bool trimTail = !requested || review.value("trimTail").toBool();
    auto document = db.get("documents", pid);
    auto gaps = Edit::videoGaps(document);
    QStringList issues;
#ifdef Q_OS_MACOS
    // Online technical review receives only enabled track clocks and local
    // pair ordinals. A model may select repairs, never supply native commands.
    const bool locked = job.contains("singleVisionAtSend");
    const bool eligible = final && !flashOriginRequired(job) && job.value("scope")==pid &&
        !job.value("scopeBoundSteps").isArray() && !job.value("typedIntentKey").isString() &&
        !job.value("creativeIntentKey").isString() && !job.value("manager").toBool() &&
        (locked || requested || (repair && review.value("expert").toBool()));
    const auto connectionId = job.value("connectionId").toString();
    const auto auditHash = eligible ? ScopeEvidence::snapshotHash(document) : QString{};
    if (eligible && (auditHash.isEmpty() || (job.contains("auditSnapshot") && job.value("auditSnapshot")!=auditHash))) {
        failJob(id,"复检期间草稿已变化，请重新发起复检");return;
    }
    if (eligible && job.value("timingAuditVerified").toString()!=auditHash && db.get("connections",connectionId).value("kind")=="api" &&
        !Edit::videoTimelineRanges(document).isEmpty()) {
        const auto hash = auditHash;
        auto connection = connectionConfig(connectionId);
        connection["model"]=chatModel(connectionId,false,pid);
        if (scope()!=pid || activeConnectionId()!=connectionId || !ProjectRoute::jobValid(db,job) ||
            (!job.value("requestedModel").toString().isEmpty() && connection.value("model")!=job.value("requestedModel"))) {
            failJob(id,"请切回原项目和模型再复检");return;
        }
        const auto end = Edit::videoTimelineRanges(document).last().second;
        QJsonArray rows, allowed;
        QHash<QString,int> pairs;
        QHash<QString,QJsonObject> voices, captions;
        QSet<QString> ambiguous;
        bool tail=false;
        const auto manual = db.manualClipFields(document);
        bool protectedTail=false;
        for (auto v : document.value("clips").toArray()) {
            const auto c=v.toObject();
            if(c.value("disabled").toBool()) continue;
            const auto track=c.value("track").toString();
            const auto start=c.value("startMs").toInteger(), length=c.value("durationMs").toInteger();
            if(!QStringList{"video","audio","voice","subtitle","sticker"}.contains(track)) continue;
            QJsonObject row{{"track",track},{"startMs",start},{"durationMs",length}};
            const auto pair=c.value("pairId").toString();
            if(!pair.isEmpty() && (track=="voice" || track=="subtitle")){
                if(!pairs.contains(pair)) pairs.insert(pair,pairs.size()+1);
                row["pair"]=pairs.value(pair);
                auto &index=track=="voice"?voices:captions;
                if(index.contains(pair))ambiguous.insert(pair);
                index.insert(pair,c);
            }
            if(start+length>end){
                tail=true;
                protectedTail |= manual.contains(c.value("id").toString());
            }
            rows.append(row);
        }
        QJsonArray sync;
        for(auto it=captions.cbegin();it!=captions.cend();++it){
            const auto voice=voices.value(it.key()),caption=it.value();
            if(voice.isEmpty()||ambiguous.contains(it.key()))continue;
            const auto target=caption.value("id").toString();
            if((voice.value("startMs")!=caption.value("startMs")||voice.value("durationMs")!=caption.value("durationMs")) &&
               !manual.contains(target))
                sync.append(QJsonObject{{"clipId",target},{"startMs",voice.value("startMs")},{"durationMs",voice.value("durationMs")}});
        }
        if (!locked && repair && !review.value("preserve").toBool() && !gaps.isEmpty()) allowed.append("closeGaps");
        if (!locked && !requested && repair && !sync.isEmpty()) allowed.append("syncCaptions");
        if (!locked && trimTail && (requested || repair) && tail && (!protectedTail || requested)) allowed.append("trimTail");
        if (rows.size()>512) {failJob(id,"复检片段过多，请分段检查");return;}
        const QJsonObject timing{{"rows",rows},{"allowed",allowed},{"pictureEndMs",end},{"gaps",savedGaps(document)}};
        const auto epoch=epochs.value(id);
        const auto round=review.value("auditRound").toInt();
        job["auditSnapshot"]=hash;job["phase"]="在线检查时间线";updateJob(job);
        Diagnostics::record("editor_review.audit_started",{{"jobId",id},{"clipCount",rows.size()},{"round",round}});
        launchWorker(id,{{"op","reviewEditor"},{"scope","timingAudit"},{"timeline",timing},{"connection",connection}},
            [this,id,pid,epoch,hash,connectionId,allowed,sync,round,locked](QJsonObject result,QString error){
            if(epochs.value(id)!=epoch || !activeJobs.contains(id))return;
            auto currentJob=db.get("jobs",id);
            logUsage(result,currentJob,"review");
            const auto reject=[&](const QString &reason){
                Diagnostics::record("editor_review.audit_failed",{{"jobId",id},{"round",round},{"reason",reason}});
                failJob(id,"在线复检未完成，请重试");
            };
            if(scope()!=pid || activeConnectionId()!=connectionId || !ProjectRoute::jobValid(db,currentJob) ||
               (!currentJob.value("requestedModel").toString().isEmpty() &&
                chatModel(connectionId,false,pid)!=currentJob.value("requestedModel")) ||
               currentJob.value("stage")!="review" || ScopeEvidence::snapshotHash(db.get("documents",pid))!=hash){
                reject("draft_changed");return;
            }
            const auto repairs=result.value("repairs").toArray();
            if(!error.isEmpty() || !result.value("repairs").isArray() || repairs.size()!=allowed.size()){
                reject(error.isEmpty()?"assessment_mismatch":"worker_failed");return;
            }
            for(auto v:allowed)if(!repairs.contains(v)){reject("missing_repair");return;}
            auto state=currentJob.value("editReview").toObject();
            if(!repairs.isEmpty()){
                if(locked || round>=3){reject("repair_limit");return;}
                const auto step=id+"/audit/"+hash;
                try {
                    if(repairs.contains("syncCaptions")){
                        const auto args=sync.first().toObject();
                        const auto original=db.get("documents",pid);
                        auto shadow=original;
                        Edit::apply(shadow,"subtitle",args);
                        for(auto p:Edit::diff(original,shadow)){
                            const auto change=p.toObject();
                            require(change.value("id")==args.value("clipId") && change.value("space")=="clips" &&
                                QStringList{"startMs","durationMs","autoReadingMs"}.contains(change.value("field").toString()),"字幕会影响其他片段");
                        }
                        require(edit(pid,"subtitle",args,"AI",id,step),"字幕未改变");
                    }else if(repairs.contains("trimTail")){
                        auto draft=db.get("documents",pid);
                        const int adjusted=Edit::trimFilmTail(draft);
                        require(adjusted>0 && edit(pid,"trimFilmTail",{},"AI",id,step),"片尾未改变");
                        state["tailClipsAdjusted"]=state.value("tailClipsAdjusted").toInt()+adjusted;
                        Diagnostics::record("editor_review.tail_checked",{{"jobId",Diagnostics::id(id)},
                            {"pictureEndMs",Edit::filmEnd(draft)},{"clipCount",adjusted},{"result","corrected"}});
                    }else{
                        require(edit(pid,"closeVideoGaps",{},"AI",id,step),"空白未改变");
                    }
                } catch(const std::exception &){reject("edit_conflict");return;}
                state["auditRound"]=round+1;
                currentJob["editReview"]=state;
                currentJob["auditSnapshot"]=ScopeEvidence::snapshotHash(db.get("documents",pid));
                updateJob(currentJob);
                Diagnostics::record("editor_review.audit_repaired",{{"jobId",id},{"round",round}});
                queueAdvance(id,35);return;
            }
            Diagnostics::record("editor_review.audit_finished",{{"jobId",id},{"round",round}});
            currentJob.remove("auditSnapshot");
            currentJob["timingAuditVerified"]=hash;
            updateJob(currentJob);
            reviewEdit(currentJob);
        });
        return;
    }
#endif
    const bool audited = !job.value("timingAuditVerified").toString().isEmpty() &&
        job.value("timingAuditVerified").toString()==ScopeEvidence::snapshotHash(document);
    if (!audited && repair && !gaps.isEmpty()) {
        const auto step = id + "/review-close/" + pass + "/" + QString::number(document["revision"].toInteger());
        qint64 removed = 0;
        for (const auto &[from, to] : std::as_const(gaps)) removed += to - from;
        try {
            if (edit(pid, "closeVideoGaps", {}, "AI", id, step))
                review["closedMs"] = review["closedMs"].toInteger() + removed;
            document = db.get("documents", pid);
            gaps = Edit::videoGaps(document);
        } catch (const std::exception &error) {
            issues << QString::fromUtf8(error.what());
        }
    }
    if (final) {
        auto corrected = document;
        const auto adjusted = audited || !trimTail ? 0 : Edit::trimFilmTail(corrected);
        if (adjusted > 0) {
            try {
                if (edit(pid, "trimFilmTail", {}, "AI", id, id + "/review-tail/" + QString::number(document["revision"].toInteger())))
                    review["tailClipsAdjusted"] = review["tailClipsAdjusted"].toInt() + adjusted;
                document = db.get("documents", pid);
                Diagnostics::record("editor_review.tail_checked", {{"jobId", Diagnostics::id(id)},
                    {"pictureEndMs", Edit::filmEnd(document)}, {"clipCount", adjusted}, {"result", "corrected"}});
            } catch (const std::exception &error) {
                issues << QStringLiteral("片尾仍有 %1 段越界内容 · %2").arg(adjusted).arg(QString::fromUtf8(error.what()));
                Diagnostics::record("editor_review.tail_checked", {{"jobId", Diagnostics::id(id)},
                    {"result", "failed"}, {"reason", Diagnostics::errorCode(QString::fromUtf8(error.what()))}},
                    Diagnostics::Level::Warning);
            }
        }
        gaps = Edit::videoGaps(document);
    }
    const auto ranges = Edit::videoTimelineRanges(document);
    const auto clips = document["clips"].toArray();
    const auto assets = document["assets"].toArray();
    const auto before = review["originalGaps"].toArray();
    bool musicPresent = false, motionOverlay = false, motionInsert = false;
    if (ranges.isEmpty() && (repair || review["requested"].toBool())) issues << "时间线没有启用的画面";
    if (!review["preserve"].toBool()) {
        for (const auto &[from, to] : std::as_const(gaps)) {
            const bool known = std::any_of(before.cbegin(), before.cend(), [from, to](const QJsonValue &entry) {
                const auto gap = entry.toObject();
                return from >= gap["startMs"].toInteger() && to <= gap["endMs"].toInteger();
            });
            if (repair || !known) issues << QString("%1 至 %2 没有画面").arg(seconds(from), seconds(to));
            if (issues.size() >= 3) break;
        }
    }
    const auto duration = Edit::filmEnd(document);
    int uncoveredCues = 0;
    QSet<QString> missing;
    for (const auto &entry : clips) {
        const auto clip = entry.toObject();
        if (clip["disabled"].toBool()) continue;
        const auto track = clip["track"].toString();
        const auto start = clip["startMs"].toInteger(), length = clip["durationMs"].toInteger();
        const auto assetId = clip["assetId"].toString();
        musicPresent |= track == "audio" && (clip["libraryAudioKind"] == "music" ||
                           (clip["libraryAudioKind"].toString().isEmpty() && clip["separatedFrom"].toString().isEmpty()));
        if ((track == "video" || (final && (track == "voice" || track == "audio"))) && !missing.contains(assetId)) {
            const auto index = indexOfId(assets, assetId);
            const auto asset = index >= 0 ? assets.at(index).toObject() : QJsonObject{};
            if (!QFileInfo(asset["path"].toString()).isFile()) missing.insert(assetId);
            const auto mode = asset["motion"].toObject().value("mode").toString();
            motionOverlay |= track == "video" && mode == "overlay";
            motionInsert |= track == "video" && mode == "insert" && clip["videoLane"].toString().isEmpty();
        }
        if (final && (repair || review["requested"].toBool()) && !ranges.isEmpty() &&
            (track == "voice" || track == "subtitle") &&
            Edit::videoCueDuration(document, start, length) + 50 < length)
            ++uncoveredCues;
    }
    if (!missing.isEmpty()) issues << QString("%1 项画面或声音素材不可读取").arg(missing.size());
    if (uncoveredCues > 0) issues << QString("%1 段字幕或配音超出了画面").arg(uncoveredCues);
    const auto minimum = review["minMs"].toInteger(), maximum = review["maxMs"].toInteger();
    const auto measured = final || ranges.isEmpty() ? duration : ranges.last().second;
    if (maximum > 0 && (measured < minimum || measured > maximum))
        issues << QString("实际时长 %1，超出目标 %2 至 %3").arg(seconds(measured), seconds(minimum), seconds(maximum));
    QStringList report{QString("时间线时长 %1").arg(seconds(duration))};
    if (audited) report << QStringLiteral("已在线复检时间线");
    if (review["closedMs"].toInteger() > 0) report << QString("已收拢 %1 无画面空白").arg(seconds(review["closedMs"].toInteger()));
    if (review["tailClipsAdjusted"].toInt() > 0)
        report << QString("已清理 %1 个越过画面终点的片段").arg(review["tailClipsAdjusted"].toInt());
    if (issues.isEmpty() && !ranges.isEmpty() && gaps.isEmpty()) report << "画面连续";
    if (!issues.isEmpty()) report << issues;
    QStringList requestedMissing;
    if (final && review["musicRequired"].toBool()) {
        const auto id = review["musicId"].toString();
        if (!id.isEmpty() && EditPlan::musicClip(document, id).isEmpty())
            requestedMissing << QString("指定的配乐尚未添加 · %1").arg(review["musicTitle"].toString());
        else if (!musicPresent) requestedMissing << "配乐尚未添加";
    }
    if (final && review["transitionRequired"].toBool()) {
        const auto cutList = Transition::cuts(document);
        if (std::none_of(cutList.begin(), cutList.end(), [](const auto &cut) { return cut.kind != Transition::Kind::None; }))
            requestedMissing << "转场尚未添加";
    }
    if (final && review["motionOverlayRequired"].toBool() && !motionOverlay)
        requestedMissing << "动画叠层尚未添加";
    if (final && review["motionInsertRequired"].toBool() && !motionInsert)
        requestedMissing << "独立章节或过场尚未插入";
    report << requestedMissing;
    if (final && job["voiceSource"].isString()) report << QString("配音来源 %1").arg(job["voiceSource"].toString());
    review["report"] = report.join(QStringLiteral(" · "));
    review["warning"] = !issues.isEmpty() || !requestedMissing.isEmpty();
    review["technicalIssue"] = !issues.isEmpty();
    review["missingRequirements"] = QJsonArray::fromStringList(requestedMissing);
    review[final ? "done" : "beforeDone"] = true;
    job["editReview"] = review;
    if (final && review["expert"].toBool() && !ranges.isEmpty() && missing.isEmpty()) {
        job.remove("reviewPass");
        job["stage"] = "expertReview";
        job["phase"] = "正在审片";
        updateJob(job);
        queueAdvance(id);
        return;
    }
    if (!issues.isEmpty() && (repair || !missing.isEmpty())) {
        updateJob(job);
        failJob(id, QString("复检发现问题，草稿已保留。%1").arg(review["report"].toString()));
        return;
    }
    if (final && requested && (repair || trimTail) && job.value("commands").toArray().isEmpty()) {
        // Direct repairs are Studio transactions, not commands from the planner.
        // Verify the saved result, including an already-correct repeat request.
        auto saved = db.get("documents", pid);
        if (ranges.isEmpty() || ScopeEvidence::snapshotHash(saved) != ScopeEvidence::snapshotHash(document) ||
            (repair && !Edit::videoGaps(saved).isEmpty()) || (trimTail && Edit::trimFilmTail(saved) != 0)) {
            failJob(id, "复检后的时间线仍需核对，请重新检查");
            return;
        }
        job["outcomeVerified"] = true;
    }
    job.remove("reviewPass");
    job["stage"] = "execute";
    job["phase"] = final ? "复检完成" : "画面检查完成";
    updateJob(job);
    queueAdvance(id);
}
