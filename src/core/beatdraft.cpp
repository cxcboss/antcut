#include "beatdraft.h"
#include "common.h"
#include "analysisinput.h"
#include "edits.h"
#include "store.h"
#include <algorithm>
#include <limits>

namespace {
using Span = QPair<qint64, qint64>;

QString signature(const QJsonObject &asset) {
    const QFileInfo file(asset["path"].toString());
    return file.isReadable() ? analysisFileSignature(file.filePath()) : QString{};
}
qint64 shotEnd(const QJsonObject &shot) {
    return shot["startMs"].toInteger() + shot["durationMs"].toInteger();
}
QJsonObject musicChoice(const QJsonObject &asset, const QJsonObject &clip = {}) {
    const bool placed = !clip.isEmpty();
    const auto file = signature(asset);
    if (file.isEmpty() || !asset["hasAudio"].toBool(true) || asset["id"].toString().isEmpty()) return {};
    const auto start = clip["inMs"].toInteger();
    const auto available = asset["durationMs"].toInteger();
    const auto duration = clip["durationMs"].toInteger(available);
    const auto source = clip["sourceDurationMs"].toInteger(qRound64(duration * clip["speed"].toDouble(1)));
    if (duration <= 0 || source < 4000 || start < 0 || start > available - source) return {};
    const auto id = placed ? clip["id"].toString() : asset["id"].toString();
    const auto label = (placed ? QStringLiteral("时间线 · ") : QStringLiteral("素材库 · ")) +
                       asset["name"].toString(QFileInfo(asset["path"].toString()).fileName());
    return {{"key", (placed ? "clip/" : "asset/") + id}, {"assetId", asset["id"]},
            {"clipId", clip["id"].toString()}, {"label", placed ? label + QStringLiteral("（%1 秒处）").arg(clip["startMs"].toInteger()/1000., 0, 'f', 1) : label},
            {"path", asset["path"]}, {"signature", file}, {"inMs", start}, {"sourceDurationMs", source},
            {"durationMs", duration}};
}

// Intersect the available source windows with the footage that this draft has already used.
QList<Span> freeWindows(const QJsonObject &range, const QJsonArray &used) {
    QList<Span> taken, free;
    const auto last = range["outMs"].toInteger();
    qint64 cursor = range["inMs"].toInteger();
    for (const auto &value : used) {
        const auto shot = value.toObject();
        if (shot["assetId"] != range["assetId"]) continue;
        const auto first = shot["inMs"].toInteger();
        taken.append({first, first + shot["durationMs"].toInteger()});
    }
    std::sort(taken.begin(), taken.end());
    for (const auto &[first, end] : taken) {
        if (first >= last) break;
        if (cursor < first) free.append({cursor, first});
        cursor = qMax(cursor, end);
    }
    if (cursor < last) free.append({cursor, last});
    return free;
}
QJsonObject pick(const QJsonArray &ranges, const QJsonArray &used, qint64 start, qint64 length,
                 qsizetype index, const QString &previousAsset, const QJsonObject &exclude = {}) {
    QJsonObject best;
    int bestRank = -1;
    const int highestRank = exclude.isEmpty() ? 2 : 6;
    for (qsizetype n = 0; n < ranges.size(); ++n) {
        const auto range = ranges.at((index + n) % ranges.size()).toObject();
        const auto windows = freeWindows(range, used);
        for (const auto &[first, end] : windows) {
            if (end - first < length) continue;
            const qint64 positions[] = {index % 2 ? end - length : first, index % 2 ? first : end - length};
            for (const auto in : positions) {
                if (range["assetId"] == exclude["assetId"] && in == exclude["inMs"].toInteger()) continue;
                const int rank = (range["assetId"] != previousAsset ? 2 : 0) +
                                 (!exclude.isEmpty() && range["assetId"] != exclude["assetId"] ? 4 : 0);
                if (rank <= bestRank) continue;
                best = {{"assetId", range["assetId"]}, {"name", range["name"]}, {"signature", range["signature"]},
                        {"inMs", in}, {"startMs", start}, {"durationMs", length}, {"locked", false}};
                bestRank = rank;
                if (rank == highestRank) return best;
            }
        }
    }
    return best;
}

QJsonArray materialize(const QJsonObject &doc, const QJsonObject &draft, qint64 offset, bool addMusic, bool preview) {
    const auto shots = draft["shots"].toArray();
    require(!shots.isEmpty() && shots.size() <= 600, "卡点草稿没有可用的镜头或超过最大镜头数");
    const auto ranges = BeatDraft::pictureRanges(doc);
    const auto music = draft["music"].toObject();
    require(BeatDraft::musicChoices(doc).contains(music), "配乐文件或使用区间已更改，请重新生成");
    QJsonArray clips;
    qint64 cursor = 0;
    const auto target = draft["targetMs"].toInteger();
    require(target > 0 && target <= BeatDraft::maxSeconds * 1000 && target <= music["durationMs"].toInteger(), "配乐目标时长无效");
    for (const auto &value : shots) {
        const auto s = value.toObject();
        const auto length = s["durationMs"].toInteger(), in = s["inMs"].toInteger(-1);
        require(s["startMs"].toInteger(-1) == cursor && length > 0 && length <= target - cursor,
                "镜头区间不连续或超出配乐范围");
        require(std::any_of(ranges.begin(), ranges.end(), [&](const auto &entry) {
            const auto r = entry.toObject();
            return r["assetId"] == s["assetId"] && r["signature"] == s["signature"] &&
                   in >= r["inMs"].toInteger() && in <= r["outMs"].toInteger() - length;
        }), "镜头素材缺失或启用范围已变，请重新生成");
        clips.append(QJsonObject{{"id", preview ? QStringLiteral("preview-shot-%1").arg(clips.size()) : newId()},
                                 {"track", "video"}, {"assetId", s["assetId"]}, {"volume", 0.0},
                                 {"startMs", offset + cursor}, {"inMs", in}, {"durationMs", length}});
        cursor += length;
    }
    require(offset >= 0 && offset <= std::numeric_limits<qint32>::max() - cursor, "草稿超出时间线范围");
    if (addMusic) {
        const auto all = doc["clips"].toArray();
        const auto idx = indexOfId(all, music["clipId"].toString());
        const auto original = idx >= 0 ? all.at(idx).toObject() : QJsonObject{};
        const auto speed = double(music["sourceDurationMs"].toInteger()) / music["durationMs"].toInteger();
        QJsonObject audio{{"id", preview ? QStringLiteral("preview-music") : newId()}, {"track", "audio"},
                          {"assetId", music["assetId"]}, {"inMs", music["inMs"]}, {"startMs", offset},
                          {"durationMs", cursor}, {"sourceDurationMs", qRound64(cursor * speed)}, {"speed", speed},
                          {"volume", original["volume"].toDouble(1)}, {"libraryAudioKind", "music"}};
        for (const auto *field : {"mixDb", "mixEnvelope", "audioEffects", "audioTimbre", "audioFadeInMs",
                                  "libraryAudioId", "libraryAudioTitle", "libraryAudioCredit"})
            if (original.contains(field)) audio[field] = original[field];
        if (original.contains("audioFadeOutMs") && cursor == original["durationMs"].toInteger())
            audio["audioFadeOutMs"] = original["audioFadeOutMs"];
        clips.append(audio);
    }
    return clips;
}
}

QJsonArray BeatDraft::musicChoices(const QJsonObject &doc) {
    QJsonArray choices;
    const auto assets = doc["assets"].toArray();
    for (const auto &value : doc["clips"].toArray()) {
        const auto c = value.toObject();
        if (c["track"] != "audio" || c["disabled"].toBool() || c["volume"].toDouble(1) <= 0) continue;
        const auto i = indexOfId(assets, c["assetId"].toString());
        if (i < 0) continue;
        const auto choice = musicChoice(assets.at(i).toObject(), c);
        if (!choice.isEmpty()) choices.append(choice);
    }
    for (const auto &value : assets) {
        const auto a = value.toObject();
        if (a["kind"] != "audio") continue;
        const auto choice = musicChoice(a);
        if (!choice.isEmpty()) choices.append(choice);
    }
    return choices;
}

QJsonArray BeatDraft::pictureRanges(const QJsonObject &doc) {
    bool hasPicture = false;
    for (const auto &v : doc["clips"].toArray())
        if (v.toObject()["track"] == "video") { hasPicture = true; break; }
    // A disabled/offline video still counts as placed. Do not resurrect its discarded source range.
    const auto enabled = Edit::videoSourceRanges(doc);
    QJsonArray result;
    for (const auto &v : doc["assets"].toArray()) {
        const auto a = v.toObject();
        const auto id = a["id"].toString();
        if (id.isEmpty() || a["kind"] != "video") continue;
        const auto file = signature(a);
        if (file.isEmpty()) continue;
        const auto duration = a["durationMs"].toInteger();
        const auto ranges = hasPicture ? enabled[id].toArray() :
            QJsonArray{QJsonObject{{"startMs", 0}, {"endMs", duration}}};
        for (const auto &item : ranges) {
            const auto r = item.toObject();
            const auto first = qMax<qint64>(0, r["startMs"].toInteger());
            const auto end = qMin(duration, r["endMs"].toInteger());
            if (end > first) result.append(QJsonObject{{"assetId", id}, {"inMs", first}, {"outMs", end},
                {"name", a["name"].toString(QFileInfo(a["path"].toString()).fileName())}, {"signature", file}});
        }
    }
    return result;
}

QJsonArray BeatDraft::plan(const QJsonArray &ranges, const QJsonArray &beats, qint64 target, int cadence,
                           const QJsonArray &previous, int variation) {
    require(!ranges.isEmpty(), "请添加可用的视频素材，或启用时间线上的视频片段");
    require(cadence == 2 || cadence == 4 || cadence == 8, "请选择每 2、4 或 8 拍切换");
    QList<qint64> ticks;
    for (const auto &beat : beats) {
        const auto at = beat.toInteger(-1);
        if (at >= 0 && at < target && (ticks.isEmpty() || ticks.last() < at)) ticks.append(at);
    }
    require(ticks.size() >= 3, "这段配乐没有测到足够的稳定节拍，请换一首音乐");
    QJsonArray locked;
    for (const auto &v : previous) if (v.toObject()["locked"].toBool()) locked.append(v);
    QJsonArray used = locked, shots;
    qsizetype lock = 0;
    qint64 at = 0;
    while (at < target) {
        const auto anchor = lock < locked.size() ? locked.at(lock).toObject() : QJsonObject{};
        if (!anchor.isEmpty() && anchor["startMs"].toInteger() == at) {
            shots.append(anchor);
            at = shotEnd(anchor);
            ++lock;
            continue;
        }
        const auto stop = anchor.isEmpty() ? target : anchor["startMs"].toInteger();
        require(stop > at, "锁定镜头的切点冲突");
        auto proposed = stop;
        // The first measured beat is the phase anchor. Every interior edit lands on a detected beat.
        for (qsizetype i = cadence; i < ticks.size(); i += cadence) {
            if (ticks.at(i) <= at || ticks.at(i) >= stop) continue;
            if (stop - ticks.at(i) >= 300) proposed = ticks.at(i);
            break;
        }
        auto previousAsset = shots.isEmpty() ? QString{} : shots.last().toObject()["assetId"].toString();
        const auto index = shots.size() + variation;
        auto shot = pick(ranges, used, at, proposed - at, index, previousAsset);
        if (shot.isEmpty()) {
            for (auto i = ticks.crbegin(); i != ticks.crend(); ++i) {
                if (*i >= proposed || *i - at < 300) continue;
                shot = pick(ranges, used, at, *i - at, index, previousAsset);
                if (!shot.isEmpty()) break;
            }
        }
        if (shot.isEmpty()) {
            require(anchor.isEmpty(), "当前素材无法填满锁定切点前的画面，请调整切换频率或解锁镜头");
            break;
        }
        shots.append(shot);
        used.append(shot);
        at = shotEnd(shot);
    }
    require(!shots.isEmpty(), "启用的画面太短，无法覆盖一个节拍，请增加可用视频");
    return shots;
}

QJsonArray BeatDraft::replace(const QJsonArray &ranges, QJsonArray shots, int row) {
    require(row >= 0 && row < shots.size(), "请选择镜头");
    const auto old = shots.at(row).toObject();
    require(!old["locked"].toBool(), "请先解锁这个镜头");
    auto used = shots;
    used.removeAt(row);
    const auto previous = row > 0 ? shots.at(row - 1).toObject()["assetId"].toString() : QString{};
    const auto replacement = pick(ranges, used, old["startMs"].toInteger(), old["durationMs"].toInteger(),
                                  row + 1, previous, old);
    require(!replacement.isEmpty(), "没有足够长的备用画面，可缩短草稿或增加视频素材");
    shots[row] = replacement;
    return shots;
}

QJsonObject BeatDraft::destination(const QJsonObject &doc, const QJsonObject &music) {
    const auto all = doc["clips"].toArray();
    if (all.size() == 1 && !music["clipId"].toString().isEmpty() && all.first().toObject()["id"] == music["clipId"])
        return {{"atMs", all.first().toObject()["startMs"]}, {"reuseMusic", true}};
    return {{"atMs", endOf(all)}, {"reuseMusic", false}};
}

QJsonObject BeatDraft::preview(const QJsonObject &doc, const QJsonObject &draft) {
    return {{"id", "beat-draft-preview"}, {"width", doc["width"]}, {"height", doc["height"]},
            {"fps", doc["fps"]}, {"assets", doc["assets"]}, {"clips", materialize(doc, draft, 0, true, true)}};
}

QString BeatDraft::apply(QJsonObject &doc, const QJsonObject &draft) {
    require(doc["id"] == draft["projectId"] && doc["revision"].toInteger() == draft["revision"].toInteger(-1),
            "草稿在预览后发生变化，请重新生成");
    const auto dest = destination(doc, draft["music"].toObject());
    const auto pieces = materialize(doc, draft, dest["atMs"].toInteger(), !dest["reuseMusic"].toBool(), false);
    auto all = doc["clips"].toArray();
    for (const auto &c : pieces) all.append(c);
    doc["clips"] = all;
    return QStringLiteral("按音乐生成卡点草稿 · %1 个镜头").arg(draft["shots"].toArray().size());
}
