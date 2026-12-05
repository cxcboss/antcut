#include "edits.h"
#include "common.h"
#include "store.h"
#include "transitions.h"
#include <algorithm>
#include <cmath>

namespace {
qint64 sourceLength(const QJsonObject &clip) {
    return clip["sourceDurationMs"].toInteger(qRound64(clip["durationMs"].toInteger() * clip["speed"].toDouble(1)));
}
bool positionAnchors(const QJsonObject &document) {
    return !document["markers"].toArray().isEmpty() || !document["workRange"].toObject().isEmpty() ||
           !document["exportSegments"].toArray().isEmpty();
}
}

QString Edit::alignBeatCuts(QJsonObject &doc, const QJsonObject &args) {
    const auto beats = args["beatsMs"].toArray();
    if (beats.isEmpty() || positionAnchors(doc)) return QStringLiteral("保留已有切点");
    auto clips = doc["clips"].toArray();
    for (const auto &entry : clips) {
        const auto c = entry.toObject();
        if (c["disabled"].toBool()) continue;
        if (c["track"] == "voice" || c["track"] == "subtitle" || c["track"] == "video" &&
            (!c["videoLane"].toString().isEmpty() || c["audioDetached"].toBool()))
            return QStringLiteral("保留与字幕、旁白或叠轨同步的切点");
    }
    const auto maxNudge = qint64(170);
    int moved = 0;
    for (const auto &cut : Transition::cuts(doc)) {
        const auto a = indexOfId(clips, cut.leftId), b = indexOfId(clips, cut.rightId);
        auto left = clips.at(a).toObject(), right = clips.at(b).toObject();
        const auto leftDuration = left["durationMs"].toInteger(), rightDuration = right["durationMs"].toInteger();
        const auto limit = qMin(maxNudge, qRound64(qMin(cut.leftLength, cut.rightLength) * .075));
        qint64 delta = maxNudge + 1;
        for (const auto &beat : beats) {
            const auto proposed = beat.toInteger(-2000) - cut.at;
            if (qAbs(proposed) < qAbs(delta)) delta = proposed;
        }
        if (qAbs(delta) > limit)
            for (qsizetype i = 1; i < beats.size(); ++i) {
                const auto previous = beats.at(i - 1).toInteger(), next = beats.at(i).toInteger();
                if (next <= previous || next - previous > 1100) continue;
                const auto proposed = (previous + next) / 2 - cut.at;
                if (qAbs(proposed) < qAbs(delta)) delta = proposed;
            }
        if (qAbs(delta) < 12 || qAbs(delta) > limit) continue;
        const auto adjust = [](QJsonObject c, qint64 duration) {
            const auto source = sourceLength(c);
            c["durationMs"] = duration;
            c["sourceDurationMs"] = source;
            c["speed"] = double(source) / duration;
            for (const auto *prefix : {"fade", "audioFade"}) {
                const auto in = QString(prefix) + "InMs", out = QString(prefix) + "OutMs";
                if (c.contains(in)) c[in] = qMin(duration, c[in].toInteger());
                if (c.contains(out)) c[out] = qMin(duration - c[in].toInteger(), c[out].toInteger());
            }
            return c;
        };
        left = adjust(left, leftDuration + delta);
        right = adjust(right, rightDuration - delta);
        right["startMs"] = right["startMs"].toInteger() + delta;
        clips[a] = left;
        clips[b] = right;
        ++moved;
    }
    doc["clips"] = clips;
    return moved ? QStringLiteral("贴合音乐节拍 · %1 个切点").arg(moved) : QStringLiteral("保留已有切点");
}

QString Edit::cleanSpeechRanges(QJsonObject &doc, const QJsonObject &args) {
    const auto id = args["clipId"].toString();
    const auto source = transcriptionSource(doc, id);
    require(source == args["source"].toObject(), "口播片段在分析期间已更改");
    auto before = doc["clips"].toArray();
    const auto atIndex = indexOfId(before, id);
    const auto original = before.at(atIndex).toObject();
    const auto duration = original["durationMs"].toInteger(), assetDuration = source["sourceDurationMs"].toInteger();
    const auto begin = original["startMs"].toInteger();
    const auto end = begin + duration;
    const bool picture = original["track"] == "video";
    const bool primary = picture && original["videoLane"].toString().isEmpty();
    require(!picture || primary, "口播画面清理适用于主轨片段");
    require(original["pairId"].toString().isEmpty(), "字幕配音可通过修改文案后重新朗读");
    if (primary) require(!positionAnchors(doc), "时间线上已有标记或导出范围，请先确认口播剪点");
    qint64 cursor = 0;
    QList<QPair<qint64, qint64>> kept;
    for (const auto &entry : args["ranges"].toArray()) {
        const auto span = entry.toObject();
        const auto a = span["fromMs"].toInteger(-1), b = span["toMs"].toInteger(-1);
        require(a >= cursor && b > a && b <= assetDuration, "口播删减区间无效");
        if (a > cursor) kept.append({cursor, a});
        cursor = b;
    }
    if (cursor < assetDuration) kept.append({cursor, assetDuration});
    if (kept.size() == 1 && kept.first() == qMakePair(qint64(0), assetDuration)) return QStringLiteral("口播时轴已保留");
    require(!kept.isEmpty(), "未找到可保留的人声片段");
    QJsonArray edited;
    qint64 writeAt = begin;
    const double ratio = double(duration) / assetDuration;
    for (const auto &[first, last] : std::as_const(kept)) {
        const auto length = qRound64((last - first) * ratio);
        if (length < 20) continue;
        auto clip = original;
        if (!edited.isEmpty()) {
            clip["id"] = newId();
            clip.remove("transition");
        }
        clip["startMs"] = writeAt;
        clip["inMs"] = original["inMs"].toInteger() + first;
        clip["durationMs"] = length;
        clip["sourceDurationMs"] = last - first;
        clip["speed"] = double(last - first) / length;
        for (const auto *prefix : {"fade", "audioFade"}) {
            const auto in = QString(prefix) + "InMs", out = QString(prefix) + "OutMs";
            if (clip.contains(in)) clip[in] = first > 0 ? 0 : qMin(length, clip[in].toInteger());
            if (clip.contains(out)) clip[out] = last < assetDuration ? 0 : qMin(length - clip[in].toInteger(), clip[out].toInteger());
        }
        writeAt += length;
        edited.append(clip);
    }
    require(!edited.isEmpty() && writeAt - begin > duration / 8, "可保留的语音太短，请手动核对");
    const auto shift = qMax<qint64>(0, end - writeAt);
    QJsonArray after;
    for (const auto &entry : before) {
        auto clip = entry.toObject();
        if (clip["id"] == id) {
            for (const auto &item : edited) after.append(item);
            continue;
        }
        const auto start = clip["startMs"].toInteger();
        if (start < end && start + clip["durationMs"].toInteger() > begin && !clip["disabled"].toBool())
            require(!primary && clip["transcribedFrom"] != id, "已有叠轨、音频或字幕和口播重叠，需保留同步");
        if (primary && start >= end) clip["startMs"] = start - shift;
        after.append(clip);
    }
    doc["clips"] = after;
    return QStringLiteral("清理口播 · 缩短 %1 秒").arg(shift / 1000., 0, 'f', 2);
}
