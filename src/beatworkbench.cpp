#include "studio.h"
#include "common.h"
#include "core/beatdraft.h"
#include "core/diagnostics.h"
#include "media/audiotiming.h"
#include "media/mediaengine.h"
#include <QFutureWatcher>
#include <QtConcurrentRun>

QVariantList Studio::beatMusicChoices() const {
    QVariantList result;
    for (const auto &value : BeatDraft::musicChoices(current)) {
        const auto source = value.toObject();
        result.append(QVariantMap{{"key", source["key"].toString()}, {"label", source["label"].toString()}});
    }
    return result;
}

void Studio::beatDraftIssue(const QString &reason, const QString &message) {
    beatDraftState["busy"] = false;
    beatDraftState["reason"] = reason;
    beatDraftState["message"] = message;
    Diagnostics::record("beat_draft.failed", {{"projectId", Diagnostics::id(current.value("id"))},
                        {"requestId", beatDraftEpoch}, {"reason", reason}}, Diagnostics::Level::Warning);
    emit beatDraftChanged();
}

void Studio::clearBeatDraft() {
    if (beatDraftState["busy"].toBool())
        Diagnostics::record("beat_draft.cancelled", {{"projectId", Diagnostics::id(beatDraftState.value("projectId"))},
                            {"requestId", beatDraftEpoch}});
    ++beatDraftEpoch;
    beatDraftState = {};
    beatDraftInput = {};
    emit beatDraftChanged();
}

void Studio::generateBeatDraft(const QString &musicKey, int targetSeconds, int beatsPerCut) {
    clearBeatDraft();
    const auto epoch = beatDraftEpoch;
    try {
        guardManual();
        require(targetSeconds >= BeatDraft::minSeconds && targetSeconds <= BeatDraft::maxSeconds,
                "请输入 4 至 180 秒的目标时长");
        require(beatsPerCut == 2 || beatsPerCut == 4 || beatsPerCut == 8, "请选择切换频率");
        QJsonObject music;
        for (const auto &value : BeatDraft::musicChoices(current)) {
            if (value.toObject()["key"] == musicKey) { music = value.toObject(); break; }
        }
        require(!music.isEmpty(), "请选择时长至少 4 秒、文件可用的音乐");
        const auto ranges = BeatDraft::pictureRanges(current);
        require(!ranges.isEmpty(), "请添加可用的视频素材，或启用时间线上的视频片段");
        const double speed = double(music["sourceDurationMs"].toInteger()) / music["durationMs"].toInteger();
        const auto target = qMin<qint64>(targetSeconds * 1000, music["durationMs"].toInteger());
        const auto sourceLength = qRound64(target * speed);
        require(sourceLength >= 4000 && sourceLength <= 180000, "此配乐速度下，请选择覆盖 4 秒至 3 分钟原声的草稿时长");
        beatDraftState = {{"projectId", current["id"]}, {"revision", current["revision"]}, {"busy", true},
                          {"targetMs", target}, {"music", music}, {"destination", BeatDraft::destination(current, music)}};
        beatDraftInput = {{"ranges", ranges}};
        Diagnostics::record("beat_draft.started", {{"projectId", Diagnostics::id(current.value("id"))},
                            {"requestId", epoch}, {"targetMs", target}, {"rangeCount", ranges.size()}});
        emit beatDraftChanged();
        auto watcher = new QFutureWatcher<QJsonObject>(this);
        connect(watcher, &QFutureWatcherBase::finished, this, [this, watcher, epoch, beatsPerCut, speed] {
            watcher->deleteLater();
            if (epoch != beatDraftEpoch) return;
            if (current["id"] != beatDraftState["projectId"] || current["revision"] != beatDraftState["revision"]) {
                beatDraftIssue("project_changed", "分析期间草稿有更新，请重新生成");
                return;
            }
            const auto result = watcher->result();
            if (result.contains("error")) {
                beatDraftIssue("audio_decode_failed", result["error"].toString());
                return;
            }
            const auto measured = result["beatsMs"].toArray();
            if (measured.size() < 3) {
                beatDraftIssue("beats_unavailable", "这段音乐没有测到稳定节拍，请选择节奏更清晰的配乐");
                return;
            }
            QJsonArray ticks;
            for (const auto &v : measured) ticks.append(qRound64(v.toInteger() / speed));
            beatDraftInput["beats"] = ticks;
            beatDraftState["bpm"] = qRound(result["bpm"].toDouble() * speed);
            beatDraftState["busy"] = false;
            replanBeatDraft(beatsPerCut);
        });
        watcher->setFuture(QtConcurrent::run([music, sourceLength] {
            try { return AudioTiming::beats(music["path"].toString(), music["inMs"].toInteger(), sourceLength); }
            catch (const std::exception &e) { return QJsonObject{{"error", QString::fromUtf8(e.what())}}; }
        }));
    } catch (const std::exception &e) {
        beatDraftIssue("input_unavailable", QString::fromUtf8(e.what()));
    }
}

void Studio::replanBeatDraft(int beatsPerCut) {
    try {
        const auto shots = BeatDraft::plan(beatDraftInput["ranges"].toArray(), beatDraftInput["beats"].toArray(),
            beatDraftState["targetMs"].toInteger(), beatsPerCut, beatDraftState["shots"].toArray(),
            beatDraftState["previewVersion"].toInt());
        beatDraftState["shots"] = shots;
        beatDraftState["durationMs"] = endOf(shots);
        beatDraftState["cadence"] = beatsPerCut;
        beatDraftState["previewVersion"] = beatDraftState["previewVersion"].toInt() + 1;
        beatDraftState.remove("reason");
        beatDraftState.remove("message");
        Diagnostics::record("beat_draft.planned", {{"projectId", Diagnostics::id(current.value("id"))},
                            {"requestId", beatDraftEpoch}, {"beatCount", beatDraftInput["beats"].toArray().size()},
                            {"bpm", beatDraftState["bpm"]}, {"shotCount", shots.size()}, {"durationMs", endOf(shots)},
                            {"targetMs", beatDraftState["targetMs"]}, {"beatsPerCut", beatsPerCut}});
        emit beatDraftChanged();
    } catch (const std::exception &e) {
        beatDraftIssue("arrangement_unavailable", QString::fromUtf8(e.what()));
    }
}

void Studio::changeBeatShot(int row) {
    try {
        beatDraftState["shots"] = BeatDraft::replace(beatDraftInput["ranges"].toArray(), beatDraftState["shots"].toArray(), row);
        beatDraftState["previewVersion"] = beatDraftState["previewVersion"].toInt() + 1;
        beatDraftState.remove("message");
        emit beatDraftChanged();
    } catch (const std::exception &e) {
        beatDraftIssue("replacement_unavailable", QString::fromUtf8(e.what()));
    }
}

void Studio::lockBeatShot(int row) {
    auto shots = beatDraftState["shots"].toArray();
    if (row < 0 || row >= shots.size()) return;
    auto shot = shots.at(row).toObject();
    shot["locked"] = !shot["locked"].toBool();
    shots[row] = shot;
    beatDraftState["shots"] = shots;
    beatDraftState.remove("message");
    emit beatDraftChanged();
}

void Studio::loadBeatPreview(QObject *object) {
    auto player = qobject_cast<MediaEngine *>(object);
    if (!player || player == media) return;
    try {
        const auto preview = BeatDraft::preview(current, beatDraftState);
        if (player->playing()) player->playPause();
        player->setPreviewLimit(720);
        player->setTimeline(preview);
    } catch (const std::exception &e) {
        player->closeSource();
        beatDraftIssue("preview_source_changed", QString::fromUtf8(e.what()));
    }
}

bool Studio::commitBeatDraft() {
    bool savedDraft = false;
    safe([&] {
        try {
            guardManual();
            savedDraft = edit(scope(), "commitBeatDraft", beatDraftState);
            if (savedDraft) media->seek(beatDraftState["destination"].toObject()["atMs"].toInteger());
        } catch (const std::exception &e) {
            beatDraftIssue("commit_rejected", QString::fromUtf8(e.what()));
            throw;
        }
    });
    return savedDraft;
}
