#include "studio.h"
#include "common.h"
#include "core/edits.h"
#include "core/managercontext.h"
#include "core/transitions.h"
#include "media/mediaengine.h"
#include <QBuffer>
#include <QFutureWatcher>
#include <QPainter>
#include <QtConcurrent>
#include <algorithm>

namespace {
QList<qint64> reviewTimes(const QJsonObject &document) {
    const auto picture = Edit::videoTimelineRanges(document);
    if (picture.isEmpty()) return {};
    const auto first = picture.first().first, end = picture.last().second;
    const auto length = end - first;
    QSet<qint64> times;
    for (int i = 0; i < 6; ++i) times.insert(first + qMin(length - 1, length * i / 5));
    const auto edits = Transition::cuts(document);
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

QJsonObject storyboard(const QJsonObject &document, const QList<qint64> &times) {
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

QJsonObject reviewEvidence(const QJsonObject &document) {
    QHash<QString, QString> names;
    QHash<QString,QJsonObject> designs;
    for (const auto &entry : document["assets"].toArray()) {
        const auto row = entry.toObject();
        names.insert(row["id"].toString(), row["name"].toString().left(130));
        if (row["motion"].isObject()) designs.insert(row["id"].toString(),row["motion"].toObject());
    }
    QJsonArray timeline;
    for (const auto &entry : document["clips"].toArray()) {
        const auto c = entry.toObject();
        if (c["disabled"].toBool() || timeline.size() >= 220) continue;
        QJsonObject clip;
        for (const auto *key : {"id", "track", "startMs", "inMs", "durationMs", "volume", "libraryAudioKind",
                                "audioDetached", "text", "graphic", "stickerId", "speed", "mixDb", "mixMeasures"}) {
            if (c.contains(key)) clip[key] = c[key];
        }
        if (c["text"].isString()) clip["text"] = c["text"].toString().left(250);
        if (names.contains(c["assetId"].toString())) clip["asset"] = names.value(c["assetId"].toString());
        const auto assetId=c["assetId"].toString();
        if (designs.contains(assetId)) clip["motion"]=designs.value(assetId);
        timeline.append(clip);
    }
    return {{"width", document["width"]}, {"height", document["height"]}, {"fps", document["fps"]},
            {"durationMs", endOf(document["clips"].toArray())}, {"timeline", timeline},
            {"cuts", Transition::cutRows(document)}};
}
}

void Studio::expertReview(QJsonObject job) {
    const auto id = job["id"].toString(), pid = job["projectId"].toString();
    const auto document = db.get("documents", pid);
    const auto intent = editIntent(job);
    const bool titleOnly = containsAny(intent, {"只改标题","只修改标题","只改图表标题"});
    const auto deterministic = job["editReview"].toObject();
    const auto epoch = epochs.value(id);
    const auto active = [this, id, epoch] { return epochs.value(id) == epoch && activeJobs.contains(id); };
    auto connection = connectionConfig(job["connectionId"].toString());
    if (job["model"].isString()) connection["model"] = job["model"];
    const auto kind = connection["kind"].toString();
    if (kind == "api" && !connection["visionModel"].toString().isEmpty())
        connection["model"] = connection["visionModel"];
    const auto model = connection["model"].toString();
    const auto capabilities = db.get("connections", connection["id"].toString())["visionModels"].toArray();
    const bool withImages = kind == "codex" || kind == "gemini" || connection["vision"].toBool() ||
                            capabilities.contains(model) || connection["visionModel"] == model;
    const auto finish = [this, active, id, deterministic, intent, titleOnly](const QJsonObject &result, const QString &error) {
        if (!active()) return;
        auto currentJob = db.get("jobs", id);
        const bool systemIssue = deterministic["warning"].toBool();
        const bool modelDone = error.isEmpty() && result["approved"].isBool();
        const bool visual = modelDone && result["visual"].toBool();
        const bool needsChanges = systemIssue || (visual && !result["approved"].toBool());
        auto instruction = visual ? result["fix"].toString().trimmed().left(1500) : QString();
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
        const auto previousInstruction = currentJob.value("lastReviewInstruction").toString();
        if (needsChanges && modelDone && (!titleOnly || systemIssue) && !instruction.isEmpty() &&
            currentJob["expertRevisionCount"].toInt() < 2 &&
            previousInstruction.simplified() != instruction.simplified()) {
            currentJob["expertRevisionCount"] = currentJob["expertRevisionCount"].toInt() + 1;
            currentJob["lastReviewInstruction"] = instruction;
            currentJob["reviewRevision"] = QJsonObject{{"instruction", instruction}, {"originalIntent", intent},
                                                       {"reason", result["summary"].toString().left(300)}};
            currentJob["stage"] = "plan";
            currentJob["phase"] = "正在按审片意见返修";
            auto review = deterministic;
            review["done"] = false;
            currentJob["editReview"] = review;
            updateJob(currentJob);
            queueAdvance(id, 35);
            return;
        }
        QString status = visual ? QStringLiteral("passed") : QStringLiteral("local");
        QString summary = visual ? result["summary"].toString().trimmed().left(450)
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
        currentJob["expertReview"] = QJsonObject{{"status", status}, {"summary", summary},
                                                  {"visual", visual}};
        currentJob["stage"] = "execute";
        currentJob["phase"] = needsChanges ? "审片待处理" : "审片完成";
        updateJob(currentJob);
        if (needsChanges && (deterministic["technicalIssue"].toBool() ||
                             !deterministic["missingRequirements"].toArray().isEmpty())) {
            failJob(id, QStringLiteral("审片未通过，草稿已保留 · ") + summary);
            return;
        }
        queueAdvance(id);
    };
    if (kind.isEmpty() || kind == "local") { finish({}, {}); return; }

    const auto skill = job["editorSkill"].toObject();
    auto request = QJsonObject{{"op", "reviewEditor"}, {"intent", intent}, {"skill", skill},
                              {"timeline", reviewEvidence(document)}, {"technicalReview", deterministic},
                              {"connection", connection}};
    const auto conversation = ManagerContext::projectConversation(db,pid,job);
    QJsonArray earlierInstructions;
    for (qsizetype i = conversation.size(); i > 0 && earlierInstructions.size() < 4; --i) {
        const auto message = conversation.at(i-1).toObject();
        if (message["role"] == "user")
            earlierInstructions.prepend(message["text"].toString().left(1000));
    }
    if (!earlierInstructions.isEmpty()) request["earlierUserInstructions"] = earlierInstructions;
    if (titleOnly) request["scope"] = "motionTitleOnly";
    if (job["measuredBeatAlignment"].isObject()) {
        auto alignment = job["measuredBeatAlignment"].toObject();
        QSet<qint64> currentCuts;
        for (const auto &cut : Transition::cuts(document)) currentCuts.insert(cut.at);
        QJsonArray currentOffsets;
        for (const auto &offset : alignment.value("offsets").toArray())
            if (currentCuts.contains(offset.toObject()["cutMs"].toInteger())) currentOffsets.append(offset);
        if (!currentOffsets.isEmpty()) {
            alignment["offsets"] = currentOffsets;
            request["measuredBeatAlignment"] = alignment;
        }
    }
    const auto run = [this, active, id, finish, connection, request](const QJsonObject &sheet) {
        auto payload = request;
        if (!active()) return;
        if (!sheet.isEmpty()) {
            payload["frameSheet"] = sheet["image"];
            payload["frameTimesMs"] = sheet["timesMs"];
            payload["reviewDetailFrames"] = sheet["details"];
        }
        launchWorker(id, payload, [this, active, id, finish, connection](QJsonObject result, QString error) {
            if (!active()) return;
            auto usageJob = db.get("jobs",id);
            usageJob["model"] = connection["model"];
            logUsage(result, usageJob, "review");
            finish(result, error);
        });
    };
    if (!withImages) { run({}); return; }
    const auto times = reviewTimes(document);
    if (times.isEmpty()) { run({}); return; }
    auto watcher = new QFutureWatcher<QJsonObject>(this);
    connect(watcher, &QFutureWatcherBase::finished, this, [watcher, run]() mutable {
        watcher->deleteLater();
        run(watcher->result());
    });
    watcher->setFuture(QtConcurrent::run([document, times] { return storyboard(document, times); }));
}
