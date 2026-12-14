#include "studio.h"
#include "common.h"
#include "core/analysisinput.h"
#include "core/diagnostics.h"
#include "core/edits.h"
#include "providerrequest.h"
#include "selectedstylecomposition.h"
#include "projectroute.h"
#include "editplan.h"
#include "core/sourceanalysis.h"
#include "core/transitions.h"
#include "media/mediaengine.h"
#include <QBuffer>
#include <QFutureWatcher>
#include <QPainter>
#include <QtConcurrent>
#include <algorithm>
#include <cmath>
#include <utility>

namespace {
QList<qint64> reviewTimes(const QJsonObject &document, bool sourceStudy) {
    const auto picture = Edit::videoTimelineRanges(document);
    if (picture.isEmpty()) return {};
    const auto first = picture.first().first, end = picture.last().second;
    const auto length = end - first;
    QSet<qint64> times;
    for (int i = 0; i < 6; ++i) times.insert(first + qMin(length - 1, length * i / 5));
    const auto edits = Transition::cuts(document);
    if (sourceStudy) {
        constexpr qsizetype limit = 12;
        const auto count = qMin(limit, edits.size());
        for (qsizetype i = 0; i < count; ++i) {
            const auto index = count <= 1 ? 0 : i * (edits.size() - 1) / (count - 1);
            const auto at = edits.at(index).at;
            times.insert(qMax(first, at - 50));
            times.insert(qMin(end - 1, at + 50));
        }
    }
    int marked = 0;
    for (const auto &cut : edits) {
        if (marked >= 2) break;
        if (cut.kind == Transition::Kind::None) continue;
        times.insert(qMin(end - 1, cut.at + qMax<qint64>(75, cut.after() / 2)));
        ++marked;
    }
    QSet<QString> graphics;
    for (const auto &entry : document["assets"].toArray()) {
        const auto asset=entry.toObject();
        if (asset["motion"].isObject()) graphics.insert(asset["id"].toString());
    }
    int motionSamples=0;
    for (const auto &entry : document["clips"].toArray()) {
        const auto clip=entry.toObject();
        if (motionSamples>=6 || clip["disabled"].toBool() || !graphics.contains(clip["assetId"].toString())) continue;
        const auto start=clip["startMs"].toInteger(), length=clip["durationMs"].toInteger();
        times.insert(start+length/5);
        times.insert(start+length*3/5);
        motionSamples+=2;
    }
    auto ordered = times.values();
    std::sort(ordered.begin(), ordered.end());
    return ordered;
}

QJsonObject storyboard(const QJsonObject &document, const QList<qint64> &times, bool motionDetails = true) {
    const auto frames = MediaEngine::reviewFrames(document, times);
    int count = 0;
    for (const auto &image : frames) if (!image.isNull()) ++count;
    if (!count) return {};
    const int cols = count >= 4 ? 4 : count;
    const int rows = (count + cols - 1) / cols;
    const QSize cell(304, 286);
    QImage sheet(QSize(cols * cell.width(), rows * cell.height()), QImage::Format_RGB32);
    sheet.fill(QColor("#151d26"));
    QPainter painter(&sheet);
    QFont font;
    font.setPixelSize(13);
    painter.setFont(font);
    painter.setPen(QColor("#eef5fc"));
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    QJsonArray actual;
    for (qsizetype i = 0; i < frames.size() && i < times.size(); ++i) {
        if (frames[i].isNull()) continue;
        const auto n = actual.size();
        const auto scaled = frames[i].size().scaled(cell - QSize(12, 28), Qt::KeepAspectRatio);
        const int x = int(n % cols) * cell.width() + (cell.width() - scaled.width()) / 2;
        const int y = int(n / cols) * cell.height() + 5;
        painter.drawImage(QRect(QPoint(x, y), scaled), frames[i]);
        painter.drawText(QRect(x, y + cell.height() - 25, scaled.width(), 17), Qt::AlignCenter,
                         QString::number(times[i] / 1000., 'f', 2) + " s");
        actual.append(times[i]);
    }
    painter.end();
    QByteArray bytes;
    QBuffer buffer(&bytes);
    buffer.open(QIODevice::WriteOnly);
    if (!sheet.save(&buffer, "JPEG", 82)) return {};
    if (!motionDetails) return {{"image", QString::fromLatin1(bytes.toBase64())}, {"timesMs", actual}};
    QHash<QString,QString> motionKinds;
    for (const auto &value : document["assets"].toArray()) {
        const auto asset = value.toObject();
        if (asset["motion"].isObject())
            motionKinds.insert(asset["id"].toString(),asset["motion"].toObject().value("mode").toString());
    }
    QList<qint64> detailTimes;
    QJsonArray detailClips;
    const auto clips = document["clips"].toArray();
    for (const auto &mode : {QStringLiteral("overlay"),QStringLiteral("insert")}) {
        for (const auto &value : clips) {
            const auto clip = value.toObject();
            if (clip["disabled"].toBool() || motionKinds.value(clip["assetId"].toString())!=mode) continue;
            detailTimes.append(clip["startMs"].toInteger()+clip["durationMs"].toInteger()*3/5);
            detailClips.append(clip["id"]);
            break;
        }
    }
    QJsonArray details;
    if (!detailTimes.isEmpty()) {
        const auto images = MediaEngine::reviewFrames(document,detailTimes,1080);
        for (qsizetype i=0;i<images.size();++i) {
            QByteArray encoded;
            QBuffer file(&encoded);
            file.open(QIODevice::WriteOnly);
            if (images[i].save(&file,"JPEG",87))
                details.append(QJsonObject{{"atMs",detailTimes[i]},{"clipId",detailClips[i]},
                    {"image",QString::fromLatin1(encoded.toBase64())}});
        }
    }
    return {{"image", QString::fromLatin1(bytes.toBase64())}, {"timesMs", actual},{"details",details}};
}

QJsonObject reviewEvidence(const QJsonObject &document, const QHash<QString, QJsonObject> &sources,bool factReview=false,bool visualOnly=false) {
    QHash<QString, QString> names;
    QHash<QString,QJsonObject> designs;
    for (const auto &entry : document["assets"].toArray()) {
        const auto row = entry.toObject();
        names.insert(row["id"].toString(), row["id"].toString());
        if (row["motion"].isObject()) designs.insert(row["id"].toString(),row["motion"].toObject());
    }
    QList<QJsonObject> timeline;
    for (const auto &entry : document["clips"].toArray()) {
        const auto c = entry.toObject();
        if (c["disabled"].toBool() || timeline.size() >= 220) continue;
        auto clip=visualOnly?ProviderRequest::fields(c,{"id","assetId","track","startMs","inMs","durationMs",
            "sourceDurationMs","speed","fadeInMs","fadeOutMs","opacity","rotation","fit","scale","offsetX","offsetY"}):ProviderRequest::clip(c,true);
        if (clip["text"].isString()) clip["text"] = clip["text"].toString().left(250);
        if(!visualOnly&&c["mixMeasures"].isObject())clip["mixMeasures"]=ProviderRequest::fields(c["mixMeasures"].toObject(),
            {"rmsDbfs","peakDbfs","integratedLufs","activeRmsDbfs","sampleCount","status","meanDbfs","targetDb","gainDb"});
        if (names.contains(c["assetId"].toString())) clip["asset"] = names.value(c["assetId"].toString());
        const auto assetId=c["assetId"].toString();
        if (!visualOnly&&designs.contains(assetId)) clip["motion"]=ProviderRequest::graphic(designs.value(assetId));
        if (c["track"] == "video" && sources.contains(assetId)) {
            const auto source = sources.value(assetId);
            const auto first = c["inMs"].toInteger(), last = first + c["sourceDurationMs"].toInteger(c["durationMs"].toInteger());
            QStringList description;QJsonArray sampleTimes;
            for (const auto &entry : source["segments"].toArray()) {
                const auto frame = entry.toObject();
                const auto at = frame["sampleMs"].toInteger(-1);
                const auto text=factReview?ProviderRequest::wholeFrameFact(frame,source):frame.value("description").toString().trimmed();
                if (at >= first && at < last && !text.isEmpty() && ProviderRequest::validText(text,1024) && !description.contains(text)){
                    description << text.left(150);sampleTimes.append(at);
                }
                if (description.size() >= 3) break;
            }
            if (!description.isEmpty()){clip["sourceDescription"] = description.join(QStringLiteral("；"));if(factReview)clip["sourceSampleTimesMs"]=sampleTimes;}
        }
        timeline.append(clip);
    }
    std::stable_sort(timeline.begin(), timeline.end(), [](const QJsonObject &left, const QJsonObject &right) {
        return left["startMs"].toInteger() < right["startMs"].toInteger();
    });
    QJsonArray ordered;
    for (const auto &clip : std::as_const(timeline)) ordered.append(clip);
    return {{"width", document["width"]}, {"height", document["height"]}, {"fps", document["fps"]},
            {"durationMs", Edit::filmEnd(document)}, {"timeline", ordered},
            {"cuts", Transition::cutRows(document)}};
}

QHash<QString, int> observationTerms(QString text) {
    static const QRegularExpression generic(QStringLiteral(
        "语音|人声|画面|同一|出现|清晰|当前|清楚|可见|视频|背景|镜头|展示|观察|明确|依旧|一直"));
    static const QRegularExpression separators(QStringLiteral(R"([^\p{L}\p{N}]+)"));
    text.replace(generic, QStringLiteral(" "));
    QHash<QString, int> terms;
    for (const auto &part : text.toLower().split(separators, Qt::SkipEmptyParts)) {
        for (const auto length : {2, 3})
            for (qsizetype i = 0; i + length <= part.size(); ++i) ++terms[part.mid(i, length)];
    }
    return terms;
}

double observationSimilarity(const QHash<QString, int> &left, const QHash<QString, int> &right) {
    double product = 0, leftPower = 0, rightPower = 0;
    for (auto it = left.cbegin(); it != left.cend(); ++it) {
        product += it.value() * right.value(it.key());
        leftPower += it.value() * it.value();
    }
    for (auto count : right) rightPower += count * count;
    return leftPower && rightPower ? product / std::sqrt(leftPower * rightPower) : 0;
}

QJsonArray repetitionPairs(const QJsonObject &timeline) {
    QJsonArray pairs;
    QJsonObject previous;
    QHash<QString, int> previousTerms;
    const auto midpoint = [](const QJsonObject &shot) {
        return shot["startMs"].toInteger() + shot["durationMs"].toInteger() / 2;
    };
    for (const auto &entry : timeline["timeline"].toArray()) {
        const auto shot = entry.toObject();
        if (shot["track"] != "video" || !shot["videoLane"].toString().isEmpty()) continue;
        if (pairs.size() >= 4) break;
        const auto terms = observationTerms(shot["sourceDescription"].toString());
        // The text only narrows the list. The reviewer compares the actual frames before requesting a change.
        if (observationSimilarity(previousTerms, terms) >= .20)
            pairs.append(QJsonObject{{"leftClipId", previous["id"]}, {"leftMs", midpoint(previous)},
                {"rightClipId", shot["id"]}, {"rightMs", midpoint(shot)}});
        previous = shot;
        previousTerms = terms;
    }
    return pairs;
}

QJsonObject confirmationReviewScope(const Store&db,const QJsonObject&job,const QJsonObject&doc){
    const auto pid=job.value("projectId").toString(),id=job.value("id").toString();
    if(job.value("scope")!=pid||doc.value("id")!=pid||!ProviderRequest::explicitConfirmation(job.value("prompt").toString())||
       !job.value("savedTimelineEdit").toBool()||!db.hasRoundEdits(pid,id))return {};
    bool verified=false;
    for(auto v:job.value("verifiedSteps").toArray())verified|=v.toObject().value("result")=="saved";
    if(!verified)return {};
    // The last actual edit must be this round, not a later manual or AI
    // edit. undoEntries returns only the latest active native AI round.
    const auto head=db.history(pid,1,false);
    if(head.size()!=1||head.first().toObject().value("roundId")!=id||head.first().toObject().value("actor")!="AI"||
       head.first().toObject().value("undone").toBool())return {};
    const auto entries=db.undoEntries(pid,false,true);
    if(entries.isEmpty()||entries.size()>150||entries.first().toObject().value("seq")!=head.first().toObject().value("seq"))return {};
    auto base=doc;
    for(auto v:entries){
        const auto patch=v.toObject().value("patch").toArray();
        if(patch.isEmpty()||Edit::replay(base,patch,true)!=0)return {};
    }
    QJsonObject rows,roles;
    for(auto v:doc.value("clips").toArray()){
        const auto row=v.toObject();const auto cid=row.value("id").toString();
        if(cid.isEmpty()||ScopeEvidence::referenceRow(doc,cid)!=row) return {};
        const auto prior=ScopeEvidence::referenceRow(base,cid);
        if(prior==row)continue;
        const auto hash=ScopeEvidence::snapshotHash(row);if(hash.size()!=64)return {};
        rows[cid]=hash;QJsonArray allowed;
        if(row.value("track")=="subtitle"){
            bool formatting=prior.isEmpty();
            for(auto k:{"fontSize","fontFamily","fontWeight","color","bold","italic","underline","letterSpacing","lineSpacing",
                        "verticalAlign","horizontalAlign","backplate","backplateColor","backplateOpacity","outlineEnabled","outlineColor","outlineWidth","outlineJoin"})
                formatting|=prior.value(k)!=row.value(k);
            if(formatting)allowed.append("subtitle_style");
        }else{
            if(prior.value("inMs")!=row.value("inMs")||prior.value("durationMs")!=row.value("durationMs"))allowed.append("trim");
            if(!prior.isEmpty()&&prior.value("volume")!=row.value("volume"))allowed.append("volume");
        }
        roles[cid]=allowed;
    }
    const auto scope=QJsonObject{{"version",1},{"projectId",pid},{"jobId",id},{"promptHash",ScopeEvidence::promptHash(job.value("prompt").toString())},
        {"revision",doc.value("revision")},{"snapshotHash",ScopeEvidence::snapshotHash(doc)},{"rows",rows},{"roles",roles}};
    return ProviderRequest::reviewReceiptTargets(scope,job,doc).isEmpty()?QJsonObject{}:scope;
}
QJsonArray preservedSpeech(const QHash<QString,QJsonObject>&sources,const QJsonObject &document) {
    QHash<QString, QJsonArray> original;
    for(auto it=sources.cbegin();it!=sources.cend();++it)original.insert(it.key(),it.value()["audio"].toObject()["speech"].toArray());
    QJsonArray tracked;
    for (const auto &entry : document["clips"].toArray()) {
        const auto clip = entry.toObject();
        if (clip["track"] != "video" || clip["disabled"].toBool() || clip["audioDetached"].toBool()) continue;
        const auto first = clip["inMs"].toInteger(), start = clip["startMs"].toInteger();
        const double speed = clip["speed"].toDouble(1);
        const auto last = first + clip["sourceDurationMs"].toInteger(qRound64(clip["durationMs"].toInteger() * speed));
        for (const auto &entry : original.value(clip["assetId"].toString())) {
            const auto line = entry.toObject();
            const auto from = line["startMs"].toInteger(), to = line["endMs"].toInteger();
            if (to <= first || from >= last || line["uncertain"].toBool()||!ProviderRequest::validText(line["text"].toString())) continue;
            tracked.append(QJsonObject{{"clipId", clip["id"]}, {"startMs", start + qRound64((qMax(first, from) - first) / speed)},
                {"endMs", start + qRound64((qMin(last, to) - first) / speed)}, {"text", line["text"]},
                {"cutInside", from + 100 < first || to - 100 > last}, {"volume", clip["volume"].toDouble(1)}});
        }
    }
    return tracked;
}
}

bool Studio::confirmedReviewCurrent(const QJsonObject &job, const QJsonObject &document) const {
    if(!job.value("reviewRevision").isObject()||!job.value("providerReviewScope").isObject())return false;
    // Reconstruct the current receipt from the latest active native AI
    // history and exact replay, rather than trusting a persisted flag.
    const auto actual=confirmationReviewScope(db,job,document);
    return !actual.isEmpty()&&actual==job.value("providerReviewScope").toObject();
}

void Studio::expertReview(QJsonObject job) {
    // Recovery of an old persisted expertReview stage must not gain whole
    // project authority from the selected-style wording. Intercept before
    // any storyboard, connection or payload is constructed.
    if(SelectedStyleComposition::requested(job)){reviewSelectedStyle(job);return;}

    if(!ProjectRoute::jobValid(db,job)){updateJob(ProjectRoute::invalidated(db,job));failJob(job["id"].toString(),QStringLiteral("目标项目已变化，未审片。"));return;}
    const auto id = job["id"].toString(), pid = job["projectId"].toString();
    const auto document = db.get("documents", pid);
    const auto intent = editIntent(job);
    const auto owner=job["prompt"].toString();
    const bool titleOnly = containsAny(intent, {"只改标题","只修改标题","只改图表标题"});
    const auto deterministic = job["editReview"].toObject();
    const auto epoch = epochs.value(id);
    const auto active = [this, id, epoch] { return epochs.value(id) == epoch && activeJobs.contains(id); };
    auto connection = connectionConfig(job["connectionId"].toString());
    if (job["model"].isString()) connection["model"] = job["model"];
    const auto kind = connection["kind"].toString();
    const bool sourceStudy = job["sourceStudy"].toBool();
    const bool semanticWhole=ProviderWholeScope::pending(job)&&job.value("providerWholeScopeAtSend").toObject()
        .value("constraints").toObject().value("semanticReview").toBool();
    const auto semanticSpec=job.value("providerWholeScopeAtSend").toObject().value("constraints").toObject();
    const bool slotReview=semanticWhole&&semanticSpec.value("semanticSlots").isArray();
    auto evidenceReceipt=std::make_shared<QJsonObject>();
    if (kind == "api" && !connection["visionModel"].toString().isEmpty())
        connection["model"] = connection["visionModel"];
    const auto model = connection["model"].toString();
    const auto capabilities = db.get("connections", connection["id"].toString())["visionModels"].toArray();
    const bool withImages = kind == "codex" || kind == "gemini" || connection["vision"].toBool() ||
                            capabilities.contains(model) || connection["visionModel"] == model || ((sourceStudy||semanticWhole)&&officialVisionModel(connection));
    const bool expectsVisual = (sourceStudy||ProviderWholeScope::pending(job)) && withImages && kind != "local" && !kind.isEmpty() &&
        (kind != "gemini" || !connection["apiKey"].toString().isEmpty());
    const auto finish = [this, active, id, deterministic, owner, titleOnly, sourceStudy, expectsVisual, semanticWhole, slotReview, semanticSpec, evidenceReceipt](const QJsonObject &result, const QString &error) {
        if (!active()) return;
        auto currentJob = db.get("jobs", id);
        const bool systemIssue = deterministic["warning"].toBool();
        const bool modelDone = error.isEmpty() && result["approved"].isBool();
        const bool visual = modelDone && result["visual"].toBool();
        const bool factual=semanticWhole&&modelDone&&evidenceReceipt->value("mode")=="facts";
        bool validSlots=true;
        if(slotReview&&modelDone&&result.value("approved").toBool()){
            const auto actual=db.get("documents",currentJob.value("projectId").toString());
            auto assignments=evidenceReceipt->value("slotAssignments").toArray();
            const auto proposed=result.value("slotAssignments").toArray();
            if(assignments.isEmpty())assignments=proposed;
            else if(!proposed.isEmpty()&&proposed!=assignments)
                validSlots=WholePurpose::verifySlotAssignments(semanticSpec,actual,proposed);
            validSlots&=WholePurpose::verifySlotAssignments(semanticSpec,actual,assignments);
            if(validSlots)(*evidenceReceipt)["slotAssignments"]=assignments;
        }
        if(semanticWhole&&(!modelDone||!validSlots||evidenceReceipt->value("evidenceHash").toString().size()!=64||(!visual&&!factual))){
            currentJob.remove("providerWholeReviewReceipt");currentJob["wantsExport"]=false;
            currentJob["outcomeNotVerified"]=true;currentJob["outcomePartial"]=db.hasRoundEdits(currentJob.value("projectId").toString(),id);
            updateJob(currentJob);failJob(id,QStringLiteral("选材或顺序缺少独立实际复检。"));return;
        }
        if (expectsVisual && !visual) {
            Diagnostics::record("editor_review.finished", {{"jobId", Diagnostics::id(id)}, {"result", "visual_unavailable"},
                {"reason", error.isEmpty() ? QStringLiteral("review_frames_unavailable") : Diagnostics::errorCode(error)},
                {"round", currentJob["expertRevisionCount"].toInt()}, {"visual", false}}, Diagnostics::Level::Warning);
            if (!currentJob["reviewVisualRetried"].toBool()) {
                currentJob["reviewVisualRetried"] = true;
                currentJob["phase"] = "正在重试成片画面复检";
                updateJob(currentJob);
                queueAdvance(id, 35);
            } else {
                failJob(id, QStringLiteral("画面复检暂未完成，已保留可继续编辑的草稿。"));
            }
            return;
        }
        currentJob.remove("reviewVisualRetried");
        const bool needsChanges = systemIssue || ((visual||factual) && !result["approved"].toBool());
        if(semanticWhole){
            currentJob.remove("providerWholeReviewReceipt");
            if(needsChanges){
                currentJob["outcomeNotVerified"]=true;
                currentJob["outcomePartial"]=db.hasRoundEdits(currentJob.value("projectId").toString(),id);
                currentJob["wantsExport"]=false;
            }
        }
        auto instruction = (visual||factual) ? result["fix"].toString().trimmed().left(1500) : QString();
        if (systemIssue) {
            const auto warnings = deterministic["missingRequirements"].toArray();
            for (const auto &entry : warnings) {
                if (entry.toString().contains("配乐尚未添加"))
                    instruction += "\n请为现有成片添加原始需求中指定的背景音乐。";
                if (entry == "转场尚未添加") instruction += "\n请在合适的相邻镜头切点添加转场。";
                if (entry == "动画叠层尚未添加") instruction += "\n按原始要求添加动画叠层。";
                if (entry == "独立章节或过场尚未插入") instruction += "\n按原始要求在安全切点插入独立动效片段。";
            }
            instruction = instruction.trimmed();
        }
        auto earlierRepairs = currentJob.value("earlierReviewInstructions").toArray();
        const auto previousInstruction = currentJob.value("lastReviewInstruction").toString();
        const int revisionLimit = sourceStudy ? 3 : 2;
        if (needsChanges && modelDone && (!titleOnly || systemIssue) && !instruction.isEmpty() &&
            currentJob["expertRevisionCount"].toInt() < revisionLimit &&
            previousInstruction.simplified() != instruction.simplified()) {
            currentJob["expertRevisionCount"] = currentJob["expertRevisionCount"].toInt() + 1;
            currentJob["lastReviewInstruction"] = instruction;
            if (sourceStudy && !previousInstruction.isEmpty()) {
                if (earlierRepairs.size() >= revisionLimit) earlierRepairs.removeFirst();
                earlierRepairs.append(previousInstruction);
                currentJob["earlierReviewInstructions"] = earlierRepairs;
            }
            currentJob["reviewRevision"] = QJsonObject{{"instruction", instruction}, {"originalIntent", owner},
                                                       {"earlierRepairs", earlierRepairs},
                                                       {"reason", result["summary"].toString().left(300)}};
            currentJob["stage"] = "plan";
            currentJob["phase"] = "正在按审片意见返修";
            auto review = deterministic;
            review["done"] = false;
            currentJob["editReview"] = review;
            Diagnostics::record("editor_review.finished", {{"jobId", Diagnostics::id(id)},
                {"result", "revision_requested"}, {"round", currentJob["expertRevisionCount"]}, {"visual", visual}});
            updateJob(currentJob);
            queueAdvance(id, 35);
            return;
        }
        QString status = (visual||factual) ? QStringLiteral("passed") : QStringLiteral("local");
        QString summary = visual ? result["summary"].toString().trimmed().left(450)
                       : factual ? QStringLiteral("已按实际选段观察复核 · ")+result["summary"].toString().trimmed().left(360)
                       : modelDone ? QStringLiteral("已检查时间线与量测 · ") + deterministic["report"].toString().left(360)
                       : error.isEmpty() ? QStringLiteral("已完成本机时间线检查")
                                         : QStringLiteral("模型审片未完成，已执行本机检查 · ") + error.left(160);
        if (needsChanges) {
            status = "needsChanges";
            if (summary.isEmpty()) summary = "仍有需要调整的地方";
            if (systemIssue) summary += " · " + deterministic["report"].toString().left(360);
            currentJob["wantsExport"] = false;
        } else if (visual) {
            summary = "已查看剪后画面抽样 · " + summary;
        }
        if(semanticWhole&&!needsChanges&&modelDone&&result.value("approved").toBool())
            currentJob["providerWholeReviewReceipt"]=*evidenceReceipt;
        currentJob["expertReview"] = QJsonObject{{"status", status}, {"summary", summary},
                                                  {"visual", visual}};
        currentJob["stage"] = "execute";
        currentJob["phase"] = needsChanges ? "审片待处理" : "审片完成";
        Diagnostics::record("editor_review.finished", {{"jobId", Diagnostics::id(id)}, {"result", status},
            {"round", currentJob["expertRevisionCount"].toInt()}, {"visual", visual},
            {"reason", error.isEmpty() ? QString() : Diagnostics::errorCode(error)}},
            needsChanges || !error.isEmpty() ? Diagnostics::Level::Warning : Diagnostics::Level::Info);
        updateJob(currentJob);
        if (needsChanges && (semanticWhole || sourceStudy || deterministic["technicalIssue"].toBool() ||
                             !deterministic["missingRequirements"].toArray().isEmpty())) {
            if(semanticWhole){currentJob["outcomeNotVerified"]=true;currentJob["outcomePartial"]=db.hasRoundEdits(currentJob.value("projectId").toString(),id);
                currentJob["wantsExport"]=false;updateJob(currentJob);}
            failJob(id, QStringLiteral("审片未通过，草稿已保留 · ") + summary);
            return;
        }
        queueAdvance(id);
    };
    if (kind.isEmpty() || kind == "local") { finish({}, {}); return; }
    if(ProviderWholeScope::foreignActiveSource(owner)){
        finish({},QStringLiteral("请切换到目标项目后再发起。"));return;
    }

    const auto purpose=ProviderRequest::currentPurpose(owner);
    const bool legacyRebuild=ProviderRebuild::pending(job);
    const auto rebuildProof=legacyRebuild?ProviderRebuild::current(db,job,document):QJsonObject{};
    if(legacyRebuild&&rebuildProof.isEmpty()){
        finish({},QStringLiteral("重剪原片范围已变化。"));return;
    }
    const bool ordinaryWhole=ProviderWholeScope::pending(job);
    const auto wholeProof=ordinaryWhole?ProviderWholeScope::current(db,job,document):QJsonObject{};
    if((ordinaryWhole||ProviderWholeScope::guardedVisual(db,job))&&wholeProof.isEmpty()){
        finish({},QStringLiteral("整片原片范围已变化。"));return;
    }
    if(ordinaryWhole){
        if(!job.value("savedTimelineEdit").toBool()||!db.hasRoundEdits(pid,id)||
           ProviderWholeScope::pictureHash(document)==wholeProof.value("pictureHash").toString()){
            finish({},QStringLiteral("本轮未保存可复检的画面。"));return;
        }
        const auto outputRanges=ProviderWholeScope::guardedVisual(db,job)?ProviderWholeScope::primarySourceRanges(document):Edit::videoSourceRanges(document);
        const auto observed=ProviderRebuild::recordRanges(wholeProof,job);
        for(auto v:document.value("assets").toArray()){
            const auto asset=v.toObject();const auto aid=asset.value("id").toString();
            if(Edit::isImportedAsset(asset)&&outputRanges.contains(aid)&&
               !ProviderWholeScope::covers(observed.value(aid).toArray(),outputRanges.value(aid).toArray())){
                finish({},QStringLiteral("成片含未核对的原片区间。"));return;
            }
        }
    }
    const auto scoped=ScopeEvidence::inspect(owner,!document["clips"].toArray().isEmpty());
    const bool whole=ordinaryWhole||legacyRebuild||(!scoped.scoped&&!titleOnly&&ProviderRequest::positiveAction(owner)&&
        (EditPlan::montage(owner)||containsAny(purpose,{"成片","vlog","探店","教程","短剧","口播","开箱","按画面","精彩","风格","剪好","剪辑"})));
    const bool requestedReview=deterministic["requested"].toBool()&&
        containsAny(purpose,{"复检","检查","自检","复查","审片"})&&!scoped.scoped;
    auto ids=ScopeEvidence::targets(document,scoped,false);
    if(scoped.currentObject){
        const auto selected=job["selectedClipId"].toString();
        if(!ScopeEvidence::referenceRow(document,selected).isEmpty())ids.insert(selected);
    }
    if(!whole&&!requestedReview&&ids.isEmpty()){
        const auto receipt=confirmationReviewScope(db,job,document);
        if(!receipt.isEmpty()){
            ids=ProviderRequest::reviewReceiptTargets(receipt,job,document);
            job["providerReviewScope"]=receipt;job.remove("providerReviewExpectedCommand");
            job.remove("providerReviewRepairIndex");updateJob(job);
        }
    }
    if(ProviderRequest::privateText(owner)||(!whole&&!requestedReview&&ids.isEmpty())){
        finish({},QStringLiteral("本轮未确认远端审片范围。"));return;
    }
    const bool wholeSelectedStyle=ordinaryWhole&&wholeProof.value("constraints").toObject().value("selectedStyle")==true;
    auto reviewDoc=document;
    if(wholeSelectedStyle){
        // The actual rendered sheet uses the same primary-only copy as
        // the structured review. Protected captions, audio and overlays
        // cannot escape inside pixels or metadata.
        QJsonArray clips,assets;const auto authorized=wholeProof.value("sources").toObject();
        for(const auto&row:WholePurpose::actualPrimaryRows(document))
            if(authorized.contains(row.value("assetId").toString()))clips.append(row);
        for(auto v:document.value("assets").toArray())
            if(authorized.contains(v.toObject().value("id").toString()))assets.append(v);
        if(clips.isEmpty()){finish({},QStringLiteral("主画面审片范围待核对。"));return;}
        reviewDoc["clips"]=clips;reviewDoc["assets"]=assets;
        reviewDoc.remove("markers");reviewDoc.remove("workRange");reviewDoc.remove("exportSegments");
    }

    if(!whole&&!requestedReview){
        QJsonArray clips,assets;QSet<QString> aids;
        for(auto v:document["clips"].toArray())if(ids.contains(v.toObject()["id"].toString())){
            clips.append(v);aids.insert(v.toObject()["assetId"].toString());
        }
        for(auto v:document["assets"].toArray())if(aids.contains(v.toObject()["id"].toString()))assets.append(v);
        reviewDoc["clips"]=clips;reviewDoc["assets"]=assets;
    }
    const auto skill = wholeSelectedStyle?QJsonObject{}:ProviderRequest::fields(job["editorSkill"].toObject(),{"id","name","summary","edit","review"},4096);
    QHash<QString, QJsonObject> sources;
    QJsonArray available;
    const auto currentRanges=job["analysisRanges"].toObject();
    const auto placed=placedAssets(reviewDoc);
    if ((sourceStudy||ordinaryWhole)&&whole) for (const auto &value : job["analysis"].toArray()) {
        const auto entry = value.toObject();const auto aid=entry["assetId"].toString();
        QJsonObject asset;
        for(auto v:reviewDoc["assets"].toArray())if(v.toObject()["id"]==aid){asset=v.toObject();break;}
        if(asset.isEmpty()||entry["path"]!=asset["path"]||entry["signature"].toString().isEmpty()||
           entry["signature"].toString()!=analysisFileSignature(asset["path"].toString())||
           entry["sourceRanges"]!=currentRanges.value(aid)||!entry["sourceRanges"].isArray()||
           (ordinaryWhole?!ProviderRebuild::record(wholeProof,entry):legacyRebuild?!ProviderRebuild::record(rebuildProof,entry):
             !ProviderRequest::sourceAssetAuthorized(purpose,asset,placed.contains(aid),placed.isEmpty(),
               job.contains("creativeIntentKey")&&creativeStillCurrent(job)&&job["timelineRebuild"].toBool())))continue;
        const auto evidence=db.get(SourceAnalysis::dataSpace,entry["ref"].toString());
        auto bounded=ProviderRequest::analysisRow({{"assetId",aid},{"sourceRanges",entry["sourceRanges"]},{"analysis",evidence}})["analysis"].toObject();
        if(ordinaryWhole&&!sourceStudy)bounded.remove("audio");
        sources.insert(aid,bounded);
        // File identity is only an opaque current-project reference, not a
        // basename from the media or source cache record. Whole ordinary
        // review uses only the already bounded actual source frame facts,
        // never a wider cached source summary.
        QString summary=evidence["summary"].toString();
        if(ordinaryWhole){
            QStringList facts;
            for(auto v:bounded.value("segments").toArray()){
                const auto f=v.toObject();
                const auto text=semanticWhole&&!withImages?ProviderRequest::wholeFrameFact(f,bounded):
                    f.value("description").toString(f.value("localDescription").toString()).trimmed();
                if(!text.isEmpty()&&!facts.contains(text))facts.append(text);
            }
            summary=facts.join("；");
        }
        if(available.size()<60&&!summary.isEmpty()&&ProviderRequest::validText(summary,1024))
            available.append(QJsonObject{{"asset",aid},{"observed",summary.left(270)}});
    }
    auto request = QJsonObject{{"op", "reviewEditor"}, {"intent", owner}, {"skill", skill},
                              {"timeline", reviewEvidence(reviewDoc,sources,semanticWhole&&!withImages,wholeSelectedStyle)},
                              {"technicalReview", wholeSelectedStyle?ProviderRequest::fields(deterministic,{"done","warning","technicalIssue","durationMs","pictureContinuous","videoCount"}):ProviderRequest::review(deterministic)},
                              {"connection", connection}};
    if(ordinaryWhole&&!available.isEmpty())request["availableSourceObservations"]=available;
    if(slotReview){
        // Existing native picture and observed-range gates have already
        // admitted the actual rows. Exact unique graph order maps positions
        // to IDs; otherwise only independent evidence may resolve labels.
        const auto rows=WholePurpose::actualPrimaryRows(document);
        QJsonArray selectedClipIds;for(const auto&row:rows)selectedClipIds.append(row.value("id"));
        const auto entries=semanticSpec.value("semanticSlots").toArray();
        const auto assignments=WholePurpose::hostSlotAssignments(semanticSpec,document);
        if(selectedClipIds.size()!=entries.size()||entries.size()<2||
           (semanticSpec.value("slotOrder").isArray()&&!WholePurpose::verifySlotAssignments(semanticSpec,document,assignments))){
            finish({},QStringLiteral("实际语义选段结构待核对。"));return;
        }
        QJsonObject contract{{"version",1},{"slots",entries},{"before",semanticSpec.value("slotBefore").toArray()},
            {"selectedClipIds",selectedClipIds}};
        if(!assignments.isEmpty())contract["hostAssignments"]=assignments;
        request["wholeSlotReview"]=contract;
    }
    bool factsReady=false;
    if(semanticWhole&&!withImages){
        const auto rows=request.value("timeline").toObject().value("timeline").toArray();
        QJsonObject actualRows;for(auto v:rows)actualRows[v.toObject().value("id").toString()]=v;
        factsReady=true;int checked=0;QJsonArray selectedClipIds;
        for(auto v:document.value("clips").toArray()){
            const auto c=v.toObject();if(c.value("track")!="video"||!c.value("videoLane").toString().isEmpty()||
                c.value("disabled").toBool()||c.value("opacity").toDouble(1)<=0)continue;
            if(!wholeProof.value("sources").toObject().contains(c.value("assetId").toString()))continue;
            ++checked;const auto row=actualRows.value(c.value("id").toString()).toObject();
            factsReady&=!row.value("sourceDescription").toString().isEmpty()&&!row.value("sourceSampleTimesMs").toArray().isEmpty();
            selectedClipIds.append(c.value("id"));
        }
        factsReady&=checked>0;
        if(!factsReady){finish({},QStringLiteral("实际选段缺少可复检的原片观察。"));return;}
        request["factReview"]=QJsonObject{{"version",1},{"kind","currentSelectedSourceFacts"},{"selectedClipIds",selectedClipIds}};
    }
    if (sourceStudy&&whole&&!wholeSelectedStyle) {
        request["originalSpeech"] = preservedSpeech(sources,reviewDoc);
        request["availableSourceObservations"] = available;
        request["sourceStudy"] = true;
        auto prior = job["earlierReviewInstructions"].toArray();
        if (job["lastReviewInstruction"].isString()) prior.append(job["lastReviewInstruction"]);
        prior=ProviderRequest::scalarArray(prior,3,1500);
        if (!prior.isEmpty()) request["earlierRepairs"] = prior;
    }
    if (titleOnly) request["scope"] = "motionTitleOnly";
    if (!wholeSelectedStyle&&job["measuredBeatAlignment"].isObject()) {
        auto alignment = ProviderRequest::fields(job["measuredBeatAlignment"].toObject(),{"bpm","adjustedCuts","medianOffsetMs","meanOffsetMs","maxOffsetMs","beatCount"});
        QSet<qint64> currentCuts;
        for (const auto &cut : Transition::cuts(reviewDoc)) currentCuts.insert(cut.at);
        QJsonArray currentOffsets;
        for (const auto &offset : job["measuredBeatAlignment"].toObject().value("offsets").toArray())
            if (currentCuts.contains(offset.toObject()["cutMs"].toInteger())) currentOffsets.append(ProviderRequest::fields(offset.toObject(),
                {"cutMs","offsetMs","beatOffsetMs","halfBeatOffsetMs","subdivisionOffsetMs","rhythmicOffsetMs"}));
        if (!currentOffsets.isEmpty()) {
            alignment["offsets"] = currentOffsets;
            request["measuredBeatAlignment"] = alignment;
        }
    }
    const auto pairs = sourceStudy && !slotReview && !titleOnly && !deterministic["warning"].toBool()
        ? repetitionPairs(request["timeline"].toObject()) : QJsonArray{};
    const auto reviewHash=ScopeEvidence::snapshotHash(document);
    const auto validReview=[this,pid,id,reviewHash,legacyRebuild,ordinaryWhole]{
        const auto current=db.get("documents",pid);
        return ProjectRoute::jobValid(db,db.get("jobs",id))&&reviewHash.size()==64&&reviewHash==ScopeEvidence::snapshotHash(current)&&
            (!legacyRebuild||!ProviderRebuild::current(db,db.get("jobs",id),current).isEmpty())&&
            (!ordinaryWhole||!ProviderWholeScope::current(db,db.get("jobs",id),current).isEmpty());
    };
    const auto run = [this, active, id, pid, finish, connection, request, pairs, validReview,
                      semanticWhole,slotReview,factsReady,evidenceReceipt,reviewHash,wholeProof](const QJsonObject &sheet) {
        auto payload = request;
        if (!active()) return;
        if(!validReview()){
            const auto routeJob=db.get("jobs",id);
            if(!ProjectRoute::jobValid(db,routeJob)){updateJob(ProjectRoute::invalidated(db,routeJob));failJob(id,QStringLiteral("目标项目已变化，未审片。"));return;}
            finish({},QStringLiteral("审片范围已变化。"));return;
        }
        if (!sheet.isEmpty()) {
            payload["frameSheet"] = sheet["image"];
            payload["frameTimesMs"] = sheet["timesMs"];
            payload["reviewDetailFrames"] = sheet["details"];
        }
        if(slotReview&&!factsReady){
            const auto actualRows=WholePurpose::actualPrimaryRows(db.get("documents",pid));
            const auto frameTimes=payload.value("frameTimesMs").toArray();
            for(const auto&row:actualRows){
                const auto start=row.value("startMs").toInteger(),duration=row.value("durationMs").toInteger();
                bool sampled=false;for(auto t:frameTimes){const auto at=t.toInteger(-1);sampled|=at>=start&&at-start<duration;}
                if(!sampled){finish({},QStringLiteral("实际语义选段缺少剪后画面样本。"));return;}
            }
        }
        if(semanticWhole){
            // Private host receipt for a separate actual review request, not
            // a model's plan claim. In the text-only route the selected
            // output intervals must already contain actual safe facts.
            QJsonObject evidence{{"timeline",payload.value("timeline")},{"available",payload.value("availableSourceObservations")},
                {"frameTimesMs",payload.value("frameTimesMs")},{"factReview",payload.value("factReview")},
                {"wholeSlotReview",payload.value("wholeSlotReview")}};
            QJsonArray imageHashes;const auto imageHash=[&](const QJsonValue&v){
                const auto bytes=QByteArray::fromBase64(v.toString().toLatin1());
                if(!bytes.isEmpty())imageHashes.append(QString::fromLatin1(QCryptographicHash::hash(bytes,QCryptographicHash::Sha256).toHex()));
            };
            imageHash(payload.value("frameSheet"));
            const auto detail=payload.value("reviewDetailFrames").toArray();
            for(qsizetype k=0;k<qMin<qsizetype>(2,detail.size());++k)imageHash(detail.at(k).toObject().value("image"));
            if(!imageHashes.isEmpty())evidence["imageHashes"]=imageHashes;
            const auto actual=db.get("documents",pid);
            const auto hash=ScopeEvidence::snapshotHash(evidence);
            const auto mode=!imageHashes.isEmpty()?QString("visual"):factsReady?QString("facts"):QString();
            if(mode.isEmpty()||hash.size()!=64){finish({},QStringLiteral("独立复检证据不足。"));return;}
            *evidenceReceipt={{"version",1},{"jobId",id},{"projectId",pid},{"ownerHash",wholeProof.value("ownerHash")},
                {"revision",actual.value("revision")},{"snapshotHash",reviewHash},{"evidenceHash",hash},{"mode",mode}};
            if(slotReview)(*evidenceReceipt)["slotAssignments"]=payload.value("wholeSlotReview").toObject().value("hostAssignments").toArray();
        }
        const auto logReview = [this, id, connection](const QJsonObject &result) {
            auto usageJob = db.get("jobs", id);
            usageJob["model"] = connection["model"];
            logUsage(result, usageJob, "review");
        };
        const auto comparisonSheet = sheet["comparison"].toObject();
        launchWorker(id, payload, [this, active, id, finish, logReview, payload, pairs, comparisonSheet, validReview](QJsonObject result, QString error) {
            if (!active()) return;
            if(!validReview()){finish({},QStringLiteral("审片范围已变化。"));return;}
            logReview(result);
            if (comparisonSheet.isEmpty() || !error.isEmpty() || !result["visual"].toBool() || !result["approved"].toBool()) {
                finish(result, error);
                return;
            }
            auto current = db.get("jobs", id);
            current["phase"] = "正在复查重复镜头";
            updateJob(current);
            auto comparison = payload;
            comparison["reviewFocus"] = "repetition";
            comparison["comparisonPairs"] = pairs;
            comparison["frameSheet"] = comparisonSheet["image"];
            comparison["frameTimesMs"] = comparisonSheet["timesMs"];
            comparison.remove("reviewDetailFrames");
            comparison.remove("availableSourceObservations");
            launchWorker(id, comparison, [active, id, finish, logReview, result, validReview](QJsonObject compared, QString comparisonError) {
                if (!active()) return;
                if(!validReview()){finish({},QStringLiteral("审片范围已变化。"));return;}
                logReview(compared);
                const bool observed = comparisonError.isEmpty() && compared["visual"].toBool();
                const bool approved = observed && compared["approved"].toBool();
                Diagnostics::record("editor_review.repetition_checked", {{"jobId", Diagnostics::id(id)},
                    {"result", !observed ? "unavailable" : approved ? "passed" : "needs_changes"}},
                    approved ? Diagnostics::Level::Info : Diagnostics::Level::Warning);
                if (approved)
                    finish(result, {});
                else
                    finish(compared, comparisonError);
            });
        });
    };
    if (!withImages) { run({}); return; }
    auto times = reviewTimes(reviewDoc, sourceStudy&&whole);
    if(slotReview){
        for(const auto&row:WholePurpose::actualPrimaryRows(document)){
            const auto start=row.value("startMs").toInteger(),duration=row.value("durationMs").toInteger();
            const auto mid=start+duration/2;if(!times.contains(mid))times.append(mid);
        }
        std::sort(times.begin(),times.end());
    }
    if (times.isEmpty()) { run({}); return; }
    QSet<qint64> pairTimes;
    for (const auto &pair : pairs) {
        pairTimes.insert(pair.toObject()["leftMs"].toInteger());
        pairTimes.insert(pair.toObject()["rightMs"].toInteger());
    }
    auto orderedPairs = pairTimes.values();
    std::sort(orderedPairs.begin(), orderedPairs.end());
    auto watcher = new QFutureWatcher<QJsonObject>(this);
    connect(watcher, &QFutureWatcherBase::finished, this, [watcher, run]() mutable {
        watcher->deleteLater();
        run(watcher->result());
    });
    watcher->setFuture(QtConcurrent::run([reviewDoc, times, orderedPairs] {
        auto sheet = storyboard(reviewDoc, times);
        if (!sheet.isEmpty() && !orderedPairs.isEmpty())
            sheet["comparison"] = storyboard(reviewDoc, orderedPairs, false);
        return sheet;
    }));
}
