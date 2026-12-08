#include "studio.h"
#include "common.h"
#include "core/edits.h"
#include "core/transitions.h"
#include "media/audiotiming.h"
#include <QFutureWatcher>
#include <QtConcurrent>

void Studio::executeAudioTiming(const QJsonObject &job, const QJsonObject &command, const QString &step,
                                const std::function<void()> &done) {
    const auto id = job["id"].toString(), pid = job["projectId"].toString();
    const bool beat = command["type"] == "alignMusicBeats";
    const auto doc = db.get("documents", pid);
    auto clipId = command["clipId"].toString();
    const auto clips = doc["clips"].toArray();
    if (beat) {
        for (const auto &entry : clips) {
            const auto clip = entry.toObject();
            if (clip["track"] == "audio" && clip["libraryAudioKind"] == "music" && !clip["disabled"].toBool()) {
                clipId = clip["id"].toString();
                break;
            }
        }
        if (clipId.isEmpty()) {
            const auto assets = doc["assets"].toArray();
            for (const auto &entry : clips) {
                const auto clip = entry.toObject();
                if (clip["track"] != "audio" || clip["disabled"].toBool() || !clip["separatedFrom"].toString().isEmpty()) continue;
                const auto index = indexOfId(assets, clip["assetId"].toString());
                if (index >= 0 && containsAny(assets.at(index).toObject()["name"].toString(), {"音乐", "配乐", "BGM", "music"})) {
                    clipId = clip["id"].toString();
                    break;
                }
            }
        }
    } else if (clipId.isEmpty()) {
        const auto at = job["playheadMs"].toInteger();
        const auto selection = job["selectedClipId"].toString();
        if (!selection.isEmpty()) {
            try { Edit::transcriptionSource(doc, selection); clipId = selection; }
            catch (const std::exception &) {}
        }
        for (const auto &entry : clips) {
            if (!clipId.isEmpty()) break;
            const auto clip = entry.toObject();
            const auto start = clip["startMs"].toInteger();
            if (at >= start && at < start + clip["durationMs"].toInteger() &&
                (clip["track"] == "video" || clip["track"] == "voice")) {
                try {
                    Edit::transcriptionSource(doc, clip["id"].toString());
                    clipId = clip["id"].toString();
                } catch (const std::exception &) {}
            }
        }
    }

    const auto note = [this, id](const QString &message) {
        auto current = db.get("jobs", id);
        auto notices = current["audioNotices"].toArray();
        if (!notices.contains(message)) notices.append(message);
        current["audioNotices"] = notices;
        updateJob(current);
    };
    if (clipId.isEmpty()) {
        note(beat ? QStringLiteral("音乐卡点需要先在草稿中添加配乐") : QStringLiteral("没有找到可分析的口播片段"));
        db.markApplied(step);
        done();
        return;
    }
    const auto index = indexOfId(clips, clipId);

    QJsonObject source;
    try { source = Edit::transcriptionSource(doc, clipId); }
    catch (const std::exception &error) {
        note(QString::fromUtf8(error.what()));
        db.markApplied(step);
        done();
        return;
    }
    const auto clip = clips.at(index).toObject();
    const auto epoch = epochs.value(id);
    auto watcher = new QFutureWatcher<QJsonObject>(this);
    connect(watcher, &QFutureWatcherBase::finished, this, [=, this] {
        watcher->deleteLater();
        if (epochs.value(id) != epoch || !activeJobs.contains(id)) return;
        try {
            const auto result = watcher->result();
            require(!result["error"].isString(), result["error"].toString());
            if (beat) {
                const auto relative = result["beatsMs"].toArray();
                if (relative.isEmpty()) note("未检出稳定节拍，已保留原剪点");
                else {
                    QJsonArray beats;
                    const auto start = clip["startMs"].toInteger();
                    const auto scale = clip["durationMs"].toInteger() / double(source["sourceDurationMs"].toInteger());
                    for (const auto &value : relative) beats.append(start + qRound64(value.toInteger() * scale));
                    const bool adjusted = edit(pid, "alignBeatCuts", {{"beatsMs", beats}}, "AI", id, step);
                    QJsonArray offsets;
                    for (const auto &cut : Transition::cuts(db.get("documents", pid))) {
                        if (offsets.size() >= 60 || cut.at < beats.first().toInteger() || cut.at > beats.last().toInteger()) continue;
                        qint64 nearestBeat = 1000, nearestSubdivision = 1000;
                        for (qsizetype i = 0; i < beats.size(); ++i) {
                            nearestBeat = qMin(nearestBeat, qAbs(cut.at - beats.at(i).toInteger()));
                            if (i > 0) nearestSubdivision = qMin(nearestSubdivision,
                                qAbs(cut.at - (beats.at(i - 1).toInteger() + beats.at(i).toInteger()) / 2));
                        }
                        offsets.append(QJsonObject{{"cutMs", cut.at}, {"beatOffsetMs", nearestBeat},
                            {"halfBeatOffsetMs", nearestSubdivision},
                            {"rhythmicOffsetMs", qMin(nearestBeat, nearestSubdivision)}});
                    }
                    auto updated = db.get("jobs", id);
                    updated["measuredBeatAlignment"] = QJsonObject{{"bpm", result["bpm"]},
                        {"adjustedCuts", adjusted}, {"offsets", offsets}};
                    updateJob(updated);
                    if (adjusted)
                        note(QStringLiteral("已按实测约 %1 BPM 的节拍微调切点").arg(qRound(result["bpm"].toDouble())));
                    else note(QStringLiteral("已测得约 %1 BPM，现有同步关系或切点已保留").arg(qRound(result["bpm"].toDouble())));
                }
            } else {
                const auto ranges = result["ranges"].toArray();
                if (ranges.isEmpty()) note("没有发现可安全移除的长停顿或单独语气词");
                else if (edit(pid, "cleanSpeechRanges", {{"clipId", clipId}, {"source", source}, {"ranges", ranges}}, "AI", id, step))
                    note(QStringLiteral("已清理 %1 处口播停顿或单独语气词").arg(ranges.size()));
                if (command["removeFillers"].toBool(true) && !result["fillersChecked"].toBool())
                    note("本轮已检查停顿，语气词需要可用的本地语音模型");
            }
        } catch (const std::exception &error) {
            note((beat ? QStringLiteral("卡点未调整 · ") : QStringLiteral("口播未调整 · ")) + QString::fromUtf8(error.what()));
        }
        if (!db.applied(step)) db.markApplied(step);
        done();
    });
    watcher->setFuture(QtConcurrent::run([source, command, beat] {
        try {
            return beat ? AudioTiming::beats(source["path"].toString(), source["inMs"].toInteger(),
                                             source["sourceDurationMs"].toInteger())
                        : AudioTiming::speech(source, command["removeFillers"].toBool(true));
        } catch (const std::exception &error) {
            return QJsonObject{{"error", QString::fromUtf8(error.what())}};
        }
    }));
}
