#include "edits.h"
#include <QMap>
#include <QJsonDocument>
#include <QCryptographicHash>
#include "beatdraft.h"
#include "diagnostics.h"
#include "transitions.h"
#include "store.h"
#include "media/audioeffects.h"
#include "media/finishanalysis.h"
#include "media/stickers.h"
#include "media/generatedgraphics.h"
#include "media/motiongraphics.h"

#include <QDir>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSet>
#include <algorithm>
#include <cmath>
#include <limits>
#include <optional>
#include <stdexcept>

namespace {
[[noreturn]] void fail(const QString &message) {
    throw std::runtime_error(message.toStdString());
}

qint64 number(const QJsonObject &args, const QString &field, qint64 fallback = -1) {
    QJsonValue value = args.value(field);
    if (value.isUndefined() && fallback >= 0)
        return fallback;
    qint64 result = value.toInteger(-1);
    // Bound arithmetic so that even malformed project input cannot overflow a time range.
    if (!value.isDouble() || result < 0 || result > std::numeric_limits<qint32>::max())
        fail(QStringLiteral("%1 需要有效的非负整数").arg(field));
    return result;
}
QString requiredText(const QJsonObject &args, const QString &field) {
    QString value = args[field].toString().trimmed();
    if (value.isEmpty())
        fail(QStringLiteral("%1 不能为空").arg(field));
    return value;
}
// Approximate reading time for an untimed caption. Count each CJK character
// and each other word separately so that spaces and long English words do
// not distort the estimate. Imported and manually timed cues keep their times.
qint64 readingDuration(const QString &text) {
    bool inWord = false;
    qint64 ms = 300;
    for (const auto ch : text.toUcs4()) {
        const auto script = QChar::script(ch);
        const bool cjk = script == QChar::Script_Han || script == QChar::Script_Hiragana ||
                         script == QChar::Script_Katakana || script == QChar::Script_Hangul;
        const bool word = !cjk && QChar::isLetterOrNumber(ch);
        if (cjk) ms += 225;
        else if (word && !inWord) ms += 360;
        else if (ch == '\n' || QChar::isPunct(ch)) ms += 180;
        inWord = word;
    }
    return std::clamp<qint64>(ms, 1000, std::numeric_limits<qint32>::max());
}
int indexOf(const QJsonArray &list, const QString &id) {
    for (int i = 0; i < list.size(); ++i)
        if (list.at(i).toObject()["id"].toString() == id)
            return i;
    return -1;
}
QJsonObject entity(const QJsonArray &list, const QString &id) {
    int i = indexOf(list, id);
    if (i < 0)
        fail(QStringLiteral("找不到指定素材或片段"));
    return list.at(i).toObject();
}
qint64 start(const QJsonObject &c) {
    return c["startMs"].toInteger();
}
qint64 end(const QJsonObject &c) {
    return start(c) + c["durationMs"].toInteger();
}
qint64 sourceSpan(const QJsonObject &c) {
    return c["sourceDurationMs"].toInteger(qRound64(c["durationMs"].toInteger() * c["speed"].toDouble(1)));
}
double bounded(const QJsonObject &args, const QString &key, double low, double high) {
    double value = args.value(key).toDouble(std::numeric_limits<double>::quiet_NaN());
    if (!std::isfinite(value) || value < low || value > high)
        fail(QStringLiteral("参数超出范围：%1").arg(key));
    return value;
}
void clampFades(QJsonObject &c, qint64 duration) {
    for (QString prefix : {QStringLiteral("fade"), QStringLiteral("audioFade")}) {
        QString in = prefix + "InMs", out = prefix + "OutMs";
        if (c.contains(in) || c.contains(out)) {
            c[in] = std::min(c[in].toInteger(), duration);
            c[out] = std::min(c[out].toInteger(), duration - c[in].toInteger());
        }
    }
}
qint64 laneEnd(const QJsonArray &clips, const QString &track, const QString &lane = {}) {
    qint64 last = 0;
    for (auto entry : clips) {
        auto c = entry.toObject();
        if (c["track"] == track && c["videoLane"].toString() == lane)
            last = std::max(last, end(c));
    }
    return last;
}
QList<QJsonObject> videos(const QJsonArray &clips, const QJsonValue &lane = {}) {
    QList<QJsonObject> ordered;
    for (auto entry : clips)
        if (entry.toObject()["track"] == "video" && entry.toObject().value("videoLane").toString() == lane.toString())
            ordered.append(entry.toObject());
    std::stable_sort(ordered.begin(), ordered.end(),
                     [](const auto &a, const auto &b) { return start(a) < start(b); });
    return ordered;
}

void assignLane(QJsonObject &item, const QJsonArray &clips, const QJsonObject &args) {
    if (args["newTrack"].toBool() || (item["track"] == "video" && args["newVideoLane"].toBool())) {
        int order = 0;
        for (const auto &entry : clips) {
            const auto other = entry.toObject();
            if (other["track"] == item["track"]) order = qMax(order, other["videoLaneOrder"].toInt());
        }
        item["videoLane"] = newId();
        item["videoLaneOrder"] = order + 1;
    } else if (args.contains("videoLane")) {
        const auto lane = args["videoLane"].toString();
        if (lane.isEmpty()) {
            item.remove("videoLane");
            item.remove("videoLaneOrder");
            return;
        }
        for (const auto &entry : clips) {
            const auto other = entry.toObject();
            if (other["track"] == item["track"] && other["videoLane"] == lane) {
                item["videoLane"] = lane;
                item["videoLaneOrder"] = other["videoLaneOrder"].toInt(1);
                return;
            }
        }
        fail(QStringLiteral("找不到指定轨道"));
    }
}

void packPrimaryVideo(QJsonArray &clips, const QList<QJsonObject> &ordered) {
    qint64 cursor = 0;
    for (auto item : ordered) {
        item["startMs"] = cursor;
        clips[indexOf(clips, item["id"].toString())] = item;
        cursor = end(item);
    }
}

// Place a primary clip without covering existing footage. Only following video clips that
// actually collide move forward. Audio and subtitle tracks retain their absolute timing.
void place(QJsonArray &clips, QJsonObject c, qint64 at) {
    if (c["track"] == "video") {
        auto others = videos(clips, c.value("videoLane"));
        for (const auto &other : others) {
            if (other["id"] == c["id"])
                continue;
            if (start(other) < at && at < end(other)) {
                at = end(other);
                break;
            }
        }
        qint64 cursor = at + c["durationMs"].toInteger();
        for (auto other : others) {
            if (other["id"] == c["id"] || start(other) < at)
                continue;
            if (start(other) >= cursor)
                break;
            other["startMs"] = cursor;
            cursor = end(other);
            clips[indexOf(clips, other["id"].toString())] = other;
        }
    }
    c["startMs"] = at;
    int i = indexOf(clips, c["id"].toString());
    if (i < 0)
        clips.append(c);
    else
        clips[i] = c;
}
QJsonObject clip(const QString &asset, const QString &track, qint64 length) {
    if (length <= 0)
        fail(QStringLiteral("片段时长必须大于零"));
    QJsonObject result{{"id", newId()}, {"assetId", asset}, {"track", track}, {"startMs", 0},
                       {"inMs", 0}, {"durationMs", length}, {"volume", 1.0}};
    if (track == "subtitle") {
        result["color"] = "#ffffff";
        result["outlineEnabled"] = true;
        result["outlineColor"] = "#000000";
        result["outlineWidth"] = 3;
        result["outlineJoin"] = "round";
        result["backplate"] = false;
    }
    return result;
}
QString assetPath(const QJsonObject &a) {
    QFileInfo file(a["path"].toString());
    QString path = file.canonicalFilePath();
    return path.isEmpty() ? file.absoluteFilePath() : path;
}
QJsonObject addAsset(QJsonObject &doc, QJsonObject asset, bool &added, bool timelineResult = false) {
    if (asset["path"].toString().isEmpty())
        fail(QStringLiteral("素材路径不能为空"));
    if (timelineResult) asset["imported"] = false;
    QJsonArray assets = doc["assets"].toArray();
    const QString path = assetPath(asset);
    for (qsizetype i = 0; i < assets.size(); ++i) {
        auto existing = assets.at(i).toObject();
        if (assetPath(existing) == path) {
            if (asset["imported"].toBool() && !Edit::isImportedAsset(existing)) {
                existing["imported"] = true;
                for (const auto key : {"name", "size"})
                    if (asset.contains(key)) existing[key] = asset[key];
                assets[i] = existing;
                doc["assets"] = assets;
            }
            added = false;
            return existing;
        }
    }
    if (asset["id"].toString().isEmpty())
        asset["id"] = newId();
    if (indexOf(assets, asset["id"].toString()) >= 0)
        fail(QStringLiteral("素材编号冲突"));
    bool hasVideo = false;
    for (auto entry : assets)
        if (entry.toObject()["kind"] == "video") {
            hasVideo = true;
            break;
        }
    if (!hasVideo && asset["kind"] == "video" && !doc["formatManual"].toBool()) {
        int w = asset["width"].toInt(), h = asset["height"].toInt();
        if (w >= 2 && h >= 2) {
            doc["width"] = std::clamp(w, 2, 8192) & ~1;
            doc["height"] = std::clamp(h, 2, 8192) & ~1;
        }
    }
    assets.append(asset);
    doc["assets"] = assets;
    added = true;
    return asset;
}
void splitClip(QJsonArray &clips, int i, qint64 at, bool exactInsert = false) {
    auto c = clips.at(i).toObject();
    const qint64 offset = at - start(c);
    if (offset <= 0 || at >= end(c))
        fail(QStringLiteral("请在片段内部选择分割点"));
    auto tail = c;
    tail["id"] = newId();
    tail.remove("pairId");
    tail.remove("generatedState");
    tail.remove("generatedCaption");
    tail["startMs"] = at;
    tail["durationMs"] = end(c) - at;
    const auto span = sourceSpan(c);
    qint64 sourceOffset = qRound64(double(offset) * span / c["durationMs"].toInteger());
    if (c.contains("speed")) {
        if (sourceOffset <= 0 || sourceOffset >= span) {
            if (!exactInsert)
                fail(QStringLiteral("切点超出可分割的源范围"));
            // Slow motion may map both sides to the same source millisecond.
            sourceOffset = span > 1 ? std::clamp<qint64>(sourceOffset, 1, span - 1) : 0;
        }
        tail["sourceDurationMs"] = span - sourceOffset;
        c["sourceDurationMs"] = std::max<qint64>(1, sourceOffset);
    }
    tail["inMs"] = c["inMs"].toInteger() + sourceOffset;
    if (c.contains("audioFadeInMs") || c.contains("audioFadeOutMs")) {
        tail["audioFadeInMs"] = 0;
        c["audioFadeOutMs"] = 0;
        clampFades(tail, tail["durationMs"].toInteger());
        clampFades(c, offset);
    }
    if (c.contains("fadeInMs") || c.contains("fadeOutMs")) {
        tail["fadeInMs"] = 0;
        tail["fadeOutMs"] = std::min(tail["fadeOutMs"].toInteger(), tail["durationMs"].toInteger());
        c["fadeInMs"] = std::min(c["fadeInMs"].toInteger(), offset);
        c["fadeOutMs"] = 0;
    }
    c["durationMs"] = offset;
    clips[i] = c;
    clips.insert(i + 1, tail);
}
void addMedia(QJsonArray &clips, const QJsonObject &asset, const QString &track, const QJsonObject &args) {
    const QString kind = asset["kind"].toString();
    if (!(track == "video" && (kind == "video" || kind == "image")) &&
        !((track == "audio" || track == "voice") && (kind == "audio" || kind == "video")))
        fail(QStringLiteral("该素材无法放在所选轨道"));
    qint64 sourceIn = number(args, "inMs", 0);
    qint64 available = asset["durationMs"].toInteger() - sourceIn;
    qint64 length = number(args, "durationMs", kind == "image" ? 3000 : std::max<qint64>(0, available));
    if (kind != "image" && length > available)
        fail(QStringLiteral("片段超出素材时长"));
    auto c = clip(asset["id"].toString(), track, length);
    assignLane(c, clips, args);
    c["inMs"] = sourceIn;
    if (args.contains("volume")) c["volume"] = bounded(args, "volume", 0, 4);
    if (args.contains("text"))
        c["text"] = args["text"];
    place(clips, c, number(args, "startMs", laneEnd(clips, track, c.value("videoLane").toString())));
}
// The last generated values are stored separately so re-voicing can distinguish
// fields edited by hand from values it is safe to replace.
QJsonObject generatedClip(QJsonObject current, const QJsonObject &proposal, const QString &pair) {
    QJsonObject baseline = current.value("generatedState").toObject();
    if (current.isEmpty())
        current = proposal;
    QJsonObject next;
    auto restoreGeneratedField = [&](const char *key) {
        if (baseline.isEmpty() || current.value(key) == baseline.value(key))
            current.insert(key, proposal.value(key));
        next.insert(key, proposal.value(key));
    };
    for (const auto key : {"assetId", "inMs", "startMs", "durationMs", "text"})
        restoreGeneratedField(key);
    if (proposal["track"] == "subtitle")
        for (const auto key : Edit::captionAppearanceKeys)
            restoreGeneratedField(key);
    current["pairId"] = pair;
    current["generatedState"] = next;
    return current;
}
void identifyLegacyPair(QJsonArray &clips, const QJsonArray &assets, const QJsonObject &newAsset, qint64 at) {
    // Before pair IDs, the speech worker stored WAVs in generated/<job>/<step>.wav.
    // Imported recordings may share playback positions; only adopt worker-owned audio.
    QDir generated = QFileInfo(newAsset["path"].toString()).absoluteDir();
    if (!generated.cdUp() || generated.dirName() != "generated")
        return;
    const QString root = generated.absolutePath() + "/";
    int voiceIndex = -1, captionIndex = -1;
    for (int i = 0; i < clips.size(); ++i) {
        const auto c = clips.at(i).toObject();
        if (c["track"] != "voice" || start(c) != at || !c["pairId"].toString().isEmpty())
            continue;
        int a = indexOf(assets, c["assetId"].toString());
        if (a < 0 || c["text"].toString().isEmpty())
            continue;
        const auto source = assets.at(a).toObject();
        if (!source["path"].toString().startsWith(root) || source["name"] != c["text"].toString().left(32))
            continue;
        if (voiceIndex >= 0)
            return;
        voiceIndex = i;
    }
    if (voiceIndex < 0)
        return;
    auto voice = clips.at(voiceIndex).toObject();
    QString pair = newId();
    for (int i = 0; i < clips.size(); ++i) {
        const auto c = clips.at(i).toObject();
        if (c["track"] != "subtitle" || c["durationMs"] != voice["durationMs"] || start(c) != at ||
            !c["pairId"].toString().isEmpty())
            continue;
        if (captionIndex >= 0) {
            captionIndex = -1;
            break;
        }
        captionIndex = i;
    }
    auto voiceState = voice;
    voiceState["inMs"] = 0;
    voiceState["durationMs"] = entity(assets, voice["assetId"].toString())["durationMs"];
    voice["pairId"] = pair;
    voice["generatedState"] = voiceState;
    voice["generatedCaption"] = captionIndex >= 0;
    clips[voiceIndex] = voice;
    if (captionIndex >= 0) {
        auto caption = clips.at(captionIndex).toObject();
        auto state = caption;
        state["text"] = voice["text"];
        caption["pairId"] = pair;
        caption["generatedState"] = state;
        clips[captionIndex] = caption;
    }
}
QJsonObject upsertVoice(QJsonArray &clips, const QJsonArray &assets, const QJsonObject &asset,
                       const QJsonObject &args) {
    QJsonObject spec = args;
    qint64 at = number(args, "startMs", laneEnd(clips, "voice"));
    identifyLegacyPair(clips, assets, asset, at);
    spec["startMs"] = at;
    qint64 available = asset["durationMs"].toInteger() - number(args, "inMs", 0);
    if (spec.contains("durationMs") && available > 0)
        spec["durationMs"] = std::min(number(args, "durationMs"), available);
    QJsonArray proposed;
    addMedia(proposed, asset, "voice", spec);
    QString pair = args["pairId"].toString();
    if (pair.isEmpty()) {
        for (auto value : clips) {
            auto c = value.toObject();
            if (c["track"] == "voice" && !c["pairId"].toString().isEmpty() &&
                (c["generatedState"].toObject()["startMs"].toInteger(-1) == at || start(c) == at)) {
                pair = c["pairId"].toString();
                break;
            }
        }
    }
    if (pair.isEmpty())
        pair = newId();
    QJsonObject existingVoice, existingCaption;
    for (auto value : clips) {
        auto c = value.toObject();
        if (c["pairId"] != pair)
            continue;
        if (c["track"] == "voice")
            existingVoice = c;
        if (c["track"] == "subtitle")
            existingCaption = c;
    }
    auto voice = generatedClip(existingVoice, proposed.first().toObject(), pair);
    for (const auto key : {"speechChoice", "speechSource", "speechReference", "paragraphReplaces"})
        if (args.contains(key)) voice[key] = args[key];
    if (voice["inMs"].toInteger() + voice["durationMs"].toInteger() > asset["durationMs"].toInteger())
        fail(QStringLiteral("新配音短于已手动修剪的范围"));
    bool wants = args["caption"].toBool() && !args["text"].toString().trimmed().isEmpty();
    bool userRemoved = existingVoice.value("generatedCaption").toBool() && existingCaption.isEmpty();
    const bool deferCaption = args["deferCaption"].toBool();
    voice["generatedCaption"] = deferCaption ? existingVoice["generatedCaption"].toBool() : wants;
    place(clips, voice, start(voice));
    if (deferCaption)
        return voice;
    if (wants && !userRemoved) {
        auto proposal = clip({}, "subtitle", voice["durationMs"].toInteger());
        proposal["startMs"] = start(voice);
        proposal["text"] = args["text"];
        const auto look = args["captionStyle"].toObject();
        for (auto key : Edit::captionAppearanceKeys)
            if (look.contains(key))
                proposal[key] = look[key];
        auto caption = generatedClip(existingCaption, proposal, pair);
        place(clips, caption, start(caption));
    } else if (!wants && !existingCaption.isEmpty()) {
        bool untouched = true;
        auto state = existingCaption["generatedState"].toObject();
        for (auto it = state.begin(); it != state.end(); ++it)
            untouched &= existingCaption.value(it.key()) == it.value();
        if (untouched)
            clips.removeAt(indexOf(clips, existingCaption["id"].toString()));
    }
    return voice;
}
void moveVideo(QJsonArray &clips, const QJsonObject &c, const QJsonObject &args) {
    auto ordered = videos(clips, c.value("videoLane"));
    int from = 0;
    while (from < ordered.size() && ordered[from]["id"] != c["id"])
        ++from;
    int to = -1;
    if (args.contains("direction")) {
        QString dir = args["direction"].toString().toLower();
        if (dir == "left" || dir == "earlier" || dir == "previous" || args["direction"].toInt() == -1)
            to = from - 1;
        else if (dir == "right" || dir == "later" || dir == "next" || args["direction"].toInt() == 1)
            to = from + 1;
        else
            fail(QStringLiteral("移动方向无效"));
        if (to < 0 || to >= ordered.size())
            return;
    } else {
        qint64 at = number(args, "startMs");
        for (int i = 0; i < ordered.size(); ++i) {
            if (i != from && start(ordered[i]) <= at && at < end(ordered[i])) {
                to = i;
                break;
            }
        }
        if (to < 0) {
            place(clips, c, at);
            return;
        }
    }
    // Reordering keeps the same gaps between adjacent slots even for unequal clip lengths.
    QList<qint64> gaps;
    for (int i = 1; i < ordered.size(); ++i)
        gaps.append(std::max<qint64>(0, start(ordered[i]) - end(ordered[i - 1])));
    qint64 cursor = start(ordered.first());
    ordered.move(from, to);
    for (int i = 0; i < ordered.size(); ++i) {
        auto item = ordered[i];
        item["startMs"] = cursor;
        clips[indexOf(clips, item["id"].toString())] = item;
        cursor = end(item) + (i < gaps.size() ? gaps[i] : 0);
    }
}
void moveSourceCaptions(const QJsonArray &before, QJsonArray &after) {
    QHash<QString, qint64> starts;
    for (const auto &value : before) {
        const auto clip = value.toObject();
        if (clip["track"] != "subtitle") starts.insert(clip["id"].toString(), start(clip));
    }
    QHash<QString, qint64> shifts;
    for (const auto &value : after) {
        const auto clip = value.toObject();
        const auto id = clip["id"].toString();
        const auto delta = start(clip) - starts.value(id, start(clip));
        if (delta) shifts.insert(id, delta);
    }
    if (shifts.isEmpty()) return;
    for (qsizetype index = 0; index < after.size(); ++index) {
        auto caption = after.at(index).toObject();
        const auto delta = shifts.value(caption["transcribedFrom"].toString());
        auto original = caption["transcriptionOriginal"].toObject();
        // Text and style corrections remain attached. Manually retimed captions
        // keep their chosen positions independently of the audio source.
        if (!delta || original.isEmpty() || original["startMs"] != caption["startMs"] ||
            original["durationMs"] != caption["durationMs"] || original["inMs"] != caption["inMs"])
            continue;
        const auto at = qMax<qint64>(0, start(caption) + delta);
        caption["startMs"] = at;
        original["startMs"] = at;
        caption["transcriptionOriginal"] = original;
        after[index] = caption;
    }
}

QString change(QJsonObject &doc, const QString &type, const QJsonObject &args) {
    if (type == "commitBeatDraft") return BeatDraft::apply(doc, args);
    if (type == "smartPortrait") return FinishAnalysis::applyPortrait(doc, args);
    if (type == "rename") {
        bool manual = args["manual"].toBool(true);
        if (!manual && doc["nameManual"].toBool())
            return QStringLiteral("保留手动名称");
        doc["name"] = requiredText(args, "name");
        doc["nameManual"] = manual;
        return QStringLiteral("重命名项目");
    }
    if (type == "favorite") {
        doc["favorite"] = args["enabled"].toBool(!doc["favorite"].toBool());
        return QStringLiteral("更新收藏");
    }
    if (type == "moveProject") {
        doc["folderId"] = args["folderId"].toString();
        return QStringLiteral("移动项目");
    }
    if (type == "setProxy" || type == "relinkAsset") {
        QJsonArray assets = doc["assets"].toArray();
        QString id = requiredText(args, "assetId");
        int i = indexOf(assets, id);
        if (i < 0)
            fail(QStringLiteral("找不到指定素材"));
        auto asset = assets.at(i).toObject();
        if (type == "setProxy") {
            QString proxy = args["proxyPath"].toString();
            if (asset["kind"] != "video" || (!proxy.isEmpty() && !QFileInfo(proxy).isFile()))
                fail(QStringLiteral("请选择有效的视频代理文件"));
            if (proxy.isEmpty())
                asset.remove("proxyPath");
            else
                asset["proxyPath"] = proxy;
        } else {
            auto next = args["asset"].toObject();
            if (next["kind"] != asset["kind"] || !QFileInfo(next["path"].toString()).isFile())
                fail(QStringLiteral("新文件类型与原素材不符或文件不存在"));
            if (asset["kind"] == "video" || asset["kind"] == "audio") {
                for (const auto value : doc["clips"].toArray()) {
                    const auto c = value.toObject();
                    if (c["assetId"] == id &&
                        c["inMs"].toInteger() + sourceSpan(c) > next["durationMs"].toInteger())
                        fail(QStringLiteral("新文件时长无法覆盖原有剪辑范围"));
                }
            }
            for (const auto key : {"proxyPath", "thumbnail", "waveform", "filmstrip", "contentId", "contentSignature"})
                asset.remove(key);
            asset["imported"] = Edit::isImportedAsset(asset);
            for (auto it = next.begin(); it != next.end(); ++it)
                if (it.key() != "id" && it.key() != "imported")
                    asset.insert(it.key(), it.value());
        }
        assets[i] = asset;
        doc["assets"] = assets;
        return type == "setProxy" ? QStringLiteral("设置预览代理") : QStringLiteral("重新定位素材");
    }
    if (type == "setStyleDimensions") {
        for (const auto key : {"writingStyleId", "paceStyleId", "voiceStyleId"}) {
            if (!args.contains(key))
                continue;
            if (!args[key].isString())
                fail(QStringLiteral("风格编号无效"));
            doc[key] = args[key];
        }
        return QStringLiteral("设置写作、节奏与配音风格");
    }
    if (type == "trashProject") {
        if (doc["trashedAt"].toString().isEmpty())
            doc["trashedAt"] = nowISO();
        return QStringLiteral("移到回收站");
    }
    if (type == "restoreProject") {
        doc.remove("trashedAt");
        return QStringLiteral("恢复项目");
    }
    if (type == "resize") {
        int w = number(args, "width", doc["width"].toInt()), h = number(args, "height", doc["height"].toInt());
        int fps = number(args, "fps", doc["fps"].toInt());
        if (w < 2 || h < 2 || w > 8192 || h > 8192 || w % 2 || h % 2 || fps < 1 || fps > 120)
            fail(QStringLiteral("宽高需为 2 到 8192 的偶数，帧率为 1 到 120"));
        doc["width"] = w;
        doc["height"] = h;
        doc["fps"] = fps;
        const bool followsSource = doc.value("fpsAutomatic").toBool(!doc.value("formatManual").toBool());
        doc["fpsAutomatic"] = args["fpsAutomatic"].toBool(followsSource && !args.contains("fps"));
        doc["formatManual"] = true;
        return QStringLiteral("调整画布");
    }
    QJsonArray clips = doc["clips"].toArray();
    QString label;
    if (type == "detachAudio" || type == "separateVocals") {
        const auto id = requiredText(args, "clipId");
        const auto original = entity(clips, id);
        const auto lane = original["track"].toString();
        const bool isVideo = lane == "video";
        if (!isVideo && lane != "audio" && lane != "voice")
            fail(QStringLiteral("请选择带声音的视频或音频片段"));
        const auto source = entity(doc["assets"].toArray(), original["assetId"].toString());
        if (source["kind"] == "image" || !source["hasAudio"].toBool(true) || original["audioDetached"].toBool())
            fail(QStringLiteral("该片段没有可分离的原声"));
        if (type == "detachAudio" && !isVideo)
            fail(QStringLiteral("请选择视频片段"));
        if (args.contains("expectedClip") && args["expectedClip"].toObject() != original)
            fail(QStringLiteral("处理期间片段已修改，请重新分离"));
        if (type == "separateVocals" && !original["audioStem"].toString().isEmpty())
            fail(QStringLiteral("该片段已经过人声分离"));
        if (isVideo) {
            auto picture = original;
            picture["audioDetached"] = true;
            clips[indexOf(clips, id)] = picture;
        }
        auto writeSound = [&](const QJsonObject &asset, const QString &track, const QString &stem, bool reuse) {
            auto sound = reuse ? original : clip(asset["id"].toString(), track, original["durationMs"].toInteger());
            sound["assetId"] = asset["id"];
            sound["track"] = track;
            for (const auto field : {"inMs","sourceDurationMs","speed","volume","audioFadeInMs","audioFadeOutMs",
                                     "audioTimbre","audioEffects","disabled"})
                if (original.contains(field)) sound[field] = original[field];
            for (const auto field : {"InMs","OutMs"}) {
                const auto oldKey = QStringLiteral("fade") + field;
                const auto key = QStringLiteral("audioFade") + field;
                if (!sound.contains(key) && original.contains(oldKey)) sound[key] = original[oldKey];
            }
            sound["separatedFrom"] = id;
            if (!stem.isEmpty()) sound["audioStem"] = stem;
            place(clips, sound, start(original));
        };
        if (type == "detachAudio") {
            writeSound(source, "audio", {}, false);
            label = QStringLiteral("分离音频");
        } else {
            const auto keep = args["keep"].toString("both");
            if (keep != "vocals" && keep != "backing" && keep != "both")
                fail(QStringLiteral("请选择要保留的声音"));
            for (const auto &stem : {QStringLiteral("vocals"), QStringLiteral("backing")}) {
                if (keep != "both" && keep != stem) continue;
                const bool voice = stem == "vocals";
                auto audio = args[voice ? "vocalsAsset" : "backingAsset"].toObject();
                if (audio["kind"] != "audio" || audio["durationMs"].toInteger() + 50 < original["inMs"].toInteger() + sourceSpan(original))
                    fail(QStringLiteral("分离结果不完整，请重新处理"));
                bool added = false;
                audio = addAsset(doc, audio, added, true);
                const QString track = voice ? "voice" : "audio";
                writeSound(audio, track, stem, !isVideo && (keep != "both" || lane == track));
            }
            label = keep == "both" ? QStringLiteral("分离人声和背景声") :
                    keep == "vocals" ? QStringLiteral("仅保留人声") : QStringLiteral("仅保留背景声");
        }
    } else if (type == "dropAssets") {
        const auto first = number(args, "startMs");
        const auto subtitles = args["subtitles"].toObject();
        QHash<QString, qint64> cursors;
        QHash<QString, QString> newLanes;
        const auto placements = args["placements"].toObject();
        for (const auto &entry : args["assets"].toArray()) {
            const auto incoming = entry.toObject();
            bool added = false;
            const auto asset = addAsset(doc, incoming, added);
            const auto kind = asset["kind"].toString();
            QString track = "video";
            if (kind == "audio") track = "audio";
            if (kind == "subtitle" || kind == "text") track = "subtitle";
            const auto at = cursors.value(track, first);
            auto placement = placements[track].toObject();
            if (newLanes.contains(track))
                placement = {{"videoLane", newLanes.value(track)}};
            if (track == "subtitle") {
                const auto cues = subtitles[incoming["path"].toString()].toArray();
                if (cues.isEmpty()) fail(QStringLiteral("字幕文件没有可用的时间码和文字"));
                const bool timed = kind == "subtitle";
                auto origin = std::numeric_limits<qint64>::max();
                if (timed)
                    for (const auto &cue : cues)
                        origin = std::min(origin, number(cue.toObject(), "startMs"));
                auto next = at;
                for (const auto &cue : cues) {
                    const auto data = cue.toObject();
                    const auto time = timed ? number(data, "startMs") - origin + at : next;
                    const auto text = requiredText(data, "text");
                    const auto duration = timed ? number(data, "durationMs") : readingDuration(text);
                    auto caption = clip({}, track, duration);
                    assignLane(caption, clips, placement);
                    if (placement["newTrack"].toBool()) {
                        newLanes[track] = caption["videoLane"].toString();
                        placement = {{"videoLane", newLanes.value(track)}};
                    }
                    caption["text"] = text;
                    if (!timed) caption["autoReadingMs"] = duration;
                    place(clips, caption, time);
                    next = std::max(next, time + duration);
                }
                cursors[track] = next;
                continue;
            }
            const bool primaryVideo = track == "video" && !placement["newTrack"].toBool() &&
                                      placement["videoLane"].toString().isEmpty();
            if (primaryVideo) {
                for (int i = 0; i < clips.size(); ++i) {
                    const auto existing = clips.at(i).toObject();
                    if (existing["track"] == "video" && existing["videoLane"].toString().isEmpty() &&
                        start(existing) < at && at < end(existing)) {
                        splitClip(clips, i, at, true);
                        break;
                    }
                }
            }
            placement["startMs"] = at;
            addMedia(clips, asset, track, placement);
            if (placement["newTrack"].toBool()) newLanes[track] = clips.last().toObject()["videoLane"].toString();
            cursors[track] = end(clips.last().toObject());
        }
        if (args["magnetic"].toBool() && cursors.contains("video") && !newLanes.contains("video") &&
            placements["video"].toObject()["videoLane"].toString().isEmpty()) {
            packPrimaryVideo(clips, videos(clips));
            moveSourceCaptions(doc["clips"].toArray(), clips);
        }
        label = QStringLiteral("添加素材到时间线");
    } else if (type == "importAssets") {
        QHash<QString, qint64> cursors;
        for (auto entry : args["assets"].toArray()) {
            bool added = false;
            auto a = addAsset(doc, entry.toObject(), added);
            if (!added || !args["append"].toBool(true))
                continue;
            QString kind = a["kind"].toString();
            QString track = kind == "audio" ? "audio" : "video";
            if (kind != "image" && kind != "video" && kind != "audio")
                continue;
            qint64 at = cursors.value(track, number(args, "startMs", laneEnd(clips, track)));
            addMedia(clips, a, track, {{"startMs", at}});
            cursors[track] = end(clips.last().toObject());
        }
        label = QStringLiteral("导入素材");
    } else if (type == "removeAssets") {
        auto assets = doc["assets"].toArray();
        QSet<QString> removed;
        for (const auto &entry : args["assetIds"].toArray()) {
            const auto id = entry.toString();
            const auto index = indexOf(assets, id);
            if (index < 0 || !Edit::isImportedAsset(assets.at(index).toObject()) || removed.contains(id))
                fail(QStringLiteral("选区包含无效或重复的素材"));
            removed.insert(id);
        }
        if (removed.isEmpty()) fail(QStringLiteral("请先选择素材"));
        QSet<QString> inUse;
        for (const auto &entry : clips) inUse.insert(entry.toObject()["assetId"].toString());
        for (qsizetype i = assets.size(); i > 0; --i) {
            auto asset = assets.at(i - 1).toObject();
            const auto id = asset["id"].toString();
            if (!removed.contains(id)) continue;
            if (!inUse.contains(id)) assets.removeAt(i - 1);
            else {
                asset["imported"] = false;
                assets[i - 1] = asset;
            }
        }
        doc["assets"] = assets;
        label = QStringLiteral("移除 %1 项素材").arg(removed.size());
    } else if (type == "assembleVideo") {
        const auto segments = args["segments"].toArray();
        if (segments.isEmpty() || segments.size() > 120)
            fail(QStringLiteral("连续剪辑需要 1 至 120 个源片区间"));
        if (!doc.value("markers").toArray().isEmpty() || !doc.value("workRange").toObject().isEmpty() ||
            !doc.value("exportSegments").toArray().isEmpty())
            fail(QStringLiteral("时间线上已有标记或导出区间，请按已有时间线逐段编辑"));
        const auto assets = doc["assets"].toArray();
        QJsonArray remaining;
        QHash<QString, QList<QJsonObject>> originals;
        QSet<QString> placed;
        for (const auto &entry : clips) {
            const auto current = entry.toObject();
            placed.insert(current["assetId"].toString());
            const bool primary = current["track"] == "video" && current["videoLane"].toString().isEmpty();
            if (primary && !current["disabled"].toBool() && current["opacity"].toDouble(1) > 0) {
                if (current["audioDetached"].toBool())
                    fail(QStringLiteral("主轨已有分离的原声，请按已有时间线逐段编辑"));
                originals[current["assetId"].toString()].append(current);
            } else {
                if (!current["disabled"].toBool())
                    fail(QStringLiteral("草稿已有叠轨、音频或字幕，请按已有时间线逐段编辑"));
                remaining.append(entry);
            }
        }
        QJsonArray assembled;
        QSet<QString> reused;
        qint64 at = 0;
        int segmentNumber = 0;
        for (const auto &entry : segments) {
            ++segmentNumber;
            const auto request = entry.toObject();
            const auto assetId = requiredText(request, "assetId");
            const auto media = entity(assets, assetId);
            const auto in = number(request, "inMs");
            const auto length = number(request, "durationMs");
            if (length <= 0 || at + length > std::numeric_limits<qint32>::max() ||
                (media["kind"] != "video" && media["kind"] != "image"))
                fail(QStringLiteral("连续剪辑包含无效的画面区间"));
            const auto originalClips = originals.value(assetId);
            const auto assetDuration = media["durationMs"].toInteger();
            const auto rejectRange = [&](const QString &reason, const QString &message) {
                QJsonArray ranges;
                for (const auto &original : originalClips) {
                    if (ranges.size() == 12) break;
                    const auto start = original["inMs"].toInteger();
                    ranges.append(QJsonObject{{"inMs", start}, {"outMs", start + sourceSpan(original)}});
                }
                Diagnostics::record("edit.assemble_rejected", {{"reason", reason}, {"projectId", Diagnostics::id(doc.value("id"))},
                    {"assetId", Diagnostics::id(media["id"])}, {"assetKind", media["kind"]}, {"segment", segmentNumber},
                    {"inMs", in}, {"durationMs", length}, {"outMs", in + length}, {"assetDurationMs", assetDuration},
                    {"assetOnTimeline", placed.contains(assetId)}, {"enabledRangeCount", originalClips.size()},
                    {"enabledRanges", ranges}}, Diagnostics::Level::Warning);
                fail(message);
            };
            QJsonObject selected;
            for (const auto &original : originalClips) {
                const auto source = original["inMs"].toInteger();
                if (media["kind"] == "image" || (source <= in && in + length <= source + sourceSpan(original))) {
                    selected = original;
                    break;
                }
            }
            if (in < 0 || (media["kind"] == "image" ? in != 0 : in + length > assetDuration))
                rejectRange("source_out_of_bounds", QStringLiteral("连续剪辑超出原片时长，请核对源时间"));
            if (selected.isEmpty() && !placed.contains(assetId)) {
                if (!QFileInfo(media["path"].toString()).isFile())
                    rejectRange("source_unavailable", QStringLiteral("连续剪辑引用了缺失的素材，请重新关联原片"));
                selected = clip(assetId, "video", length);
            }
            if (selected.isEmpty())
                rejectRange("enabled_source_out_of_bounds", QStringLiteral("连续剪辑超出启用的原片区间，请核对素材和源时间"));
            auto id = selected["id"].toString();
            if (reused.contains(id)) id = newId();
            reused.insert(id);
            selected["id"] = id;
            selected["startMs"] = at;
            selected["inMs"] = in;
            selected["durationMs"] = length;
            if (request.contains("volume")) {
                const auto volume = request["volume"].toDouble(-1);
                if (volume < 0 || volume > 4) fail(QStringLiteral("连续编排原声音量应在 0 到 4 之间"));
                selected["volume"] = volume;
            }
            selected.remove("transition");
            selected.remove("sourceDurationMs");
            selected.remove("speed");
            if (selected.contains("fadeInMs") || selected.contains("fadeOutMs")) {
                selected["fadeInMs"] = qMin(length, selected["fadeInMs"].toInteger());
                selected["fadeOutMs"] = qMin(length - selected["fadeInMs"].toInteger(), selected["fadeOutMs"].toInteger());
            }
            clampFades(selected, length);
            assembled.append(selected);
            at += length;
        }
        for (const auto &entry : remaining) assembled.append(entry);
        clips = assembled;
        label = QStringLiteral("连续编排主轨镜头");
    } else if (type == "editCutProperties") {
        return Transition::editSelection(doc, args);
    } else if (type == "setTransition") {
        return Transition::apply(doc, args);
    } else if (type == "placeMotionClips") {
        const auto entries = args["placements"].toArray();
        if (entries.isEmpty()) fail(QStringLiteral("缺少动效素材"));
        auto next = doc;
        for (const auto &entry : entries)
            label = Edit::apply(next, "placeMotionClip", entry.toObject());
        doc = next;
        return entries.size() == 1 ? label : QStringLiteral("批量修改动效");
    } else if (type == "placeMotionClip") {
        const auto requested = MotionGraphics::plan(doc, args["command"].toObject());
        const auto incoming = args["asset"].toObject();
        const auto length = requested["durationMs"].toInteger();
        const auto at = requested["startMs"].toInteger();
        const auto spec = requested["motion"].toObject();
        if (incoming["kind"] != "video" || incoming["durationMs"].toInteger() != length || incoming["motion"] != spec)
            fail(QStringLiteral("动效素材与设计不匹配"));
        bool added = false;
        const auto asset = addAsset(doc, incoming, added, true);
        const auto replacement = requested["clipId"].toString();
        if (!replacement.isEmpty()) {
            const auto index = indexOf(clips, replacement);
            auto current = clips.at(index).toObject();
            current["assetId"] = asset["id"];
            clips[index] = current;
            label = QStringLiteral("修改动效设计");
        } else if (spec["mode"] == "insert") {
            for (qsizetype i = 0; i < clips.size(); ++i) {
                auto current = clips.at(i).toObject();
                if (start(current) >= at) {
                    current["startMs"] = start(current) + length;
                    if (start(current) == at + length && current["track"] == "video" &&
                        current["videoLane"].toString().isEmpty()) current.remove("transition");
                } else if (current["track"] == "audio" && current["libraryAudioKind"] == "music" && end(current)>at) {
                    const auto source = entity(doc["assets"].toArray(),current["assetId"].toString());
                    const auto speed = current["speed"].toDouble(1);
                    const auto span = sourceSpan(current);
                    const auto wanted = qRound64(length*speed);
                    if (current["inMs"].toInteger()+span+wanted <= source["durationMs"].toInteger()) {
                        current["durationMs"] = end(current)-start(current)+length;
                        if (current.contains("speed")) current["sourceDurationMs"] = span+wanted;
                    }
                }
                clips[i] = current;
            }
            auto shift = [at,length](QJsonObject object, const QStringList &keys) {
                for (const auto &key : keys)
                    if (object[key].isDouble() && object[key].toInteger() >= at) object[key]=object[key].toInteger()+length;
                return object;
            };
            auto markers=doc["markers"].toArray(), exports=doc["exportSegments"].toArray();
            for (qsizetype i=0;i<markers.size();++i) markers[i]=shift(markers.at(i).toObject(),{"atMs"});
            for (qsizetype i=0;i<exports.size();++i) exports[i]=shift(exports.at(i).toObject(),{"inMs","outMs"});
            if (!markers.isEmpty()) doc["markers"]=markers;
            if (!exports.isEmpty()) doc["exportSegments"]=exports;
            if (doc["workRange"].isObject()) doc["workRange"]=shift(doc["workRange"].toObject(),{"inMs","outMs"});
            addMedia(clips,asset,"video",{{"startMs",at},{"durationMs",length}});
            label=QStringLiteral("插入动效片段");
        } else {
            addMedia(clips,asset,"video",{{"startMs",at},{"durationMs",length},{"newTrack",true}});
            label=QStringLiteral("添加动画叠层");
        }
    } else if (type == "placeLibraryAudio") {
        const auto incoming = args["asset"].toObject();
        const auto kind = args["kind"].toString();
        if (incoming["kind"] != "audio" || (kind != "music" && kind != "effect"))
            fail(QStringLiteral("找不到可用的库音频"));
        const auto at = number(args, "startMs", 0);
        const auto available = number(incoming, "durationMs");
        const auto duration = std::min(available, number(args, "durationMs", available));
        if (duration <= 0) fail(QStringLiteral("库音频时长无效"));
        const auto gainDb = args.contains("volumeDb") ? bounded(args, "volumeDb", -60, 6)
                                                     : (kind == "music" ? -18.0 : -8.0);
        bool added = false;
        const auto asset = addAsset(doc, incoming, added, true);
        auto audio = clip(asset["id"].toString(), "audio", duration);
        audio["volume"] = std::pow(10.0, gainDb / 20.0);
        audio["libraryAudioKind"] = kind;
        if (kind == "music") {
            audio["audioFadeInMs"] = std::min<qint64>(250, duration / 5);
            audio["audioFadeOutMs"] = std::min<qint64>(700, duration / 3);
        }
        // Repeating the same AI placement after a revision should update the existing cue.
        QJsonObject existing;
        if (kind == "music" && args["reuseMusic"].toBool()) {
            for (qsizetype i = 0; i < clips.size();) {
                const auto prior = clips.at(i).toObject();
                if (prior["track"] == "audio" && prior["libraryAudioKind"] == "music" &&
                    prior["assetId"] == asset["id"] && !prior["disabled"].toBool() &&
                    start(prior) == at && prior["inMs"].toInteger() == 0 && prior["durationMs"] == duration) {
                    if (!existing.isEmpty()) { clips.removeAt(i); continue; }
                    existing = prior;
                }
                ++i;
            }
        }
        if (!existing.isEmpty()) {
            if (args.contains("volumeDb")) existing["volume"] = audio["volume"];
            place(clips, existing, at);
            label = QStringLiteral("复用已有配乐");
        } else {
            QStringList lanes;
            QSet<QString> occupied;
            for (const auto &entry : clips) {
                const auto other = entry.toObject();
                const auto lane = other["videoLane"].toString();
                if (other["track"] != "audio" || lane.isEmpty()) continue;
                if (other["libraryAudioKind"] == kind && !lanes.contains(lane)) lanes.append(lane);
                if (start(other) < at + duration && end(other) > at) occupied.insert(lane);
            }
            lanes.removeIf([&](const QString &lane) { return occupied.contains(lane); });
            assignLane(audio, clips, lanes.isEmpty() ? QJsonObject{{"newTrack", true}}
                                                    : QJsonObject{{"videoLane", lanes.first()}});
            place(clips, audio, at);
            label = kind == "music" ? QStringLiteral("添加音乐") : QStringLiteral("添加音效");
        }
    } else if (type == "addClip") {
        auto a = entity(doc["assets"].toArray(), requiredText(args, "assetId"));
        QString track = args["track"].toString(a["kind"] == "audio" ? "audio" : "video");
        addMedia(clips, a, track, args);
        label = QStringLiteral("添加片段");
    } else if (type == "readClip") {
        const auto pair = Edit::speechClips(doc, requiredText(args, "clipId"));
        auto caption = pair["caption"].toObject(), voice = pair["voice"].toObject();
        const QString text = requiredText(args, "text");
        if (pair != args["expectedPair"].toObject())
            fail(QStringLiteral("片段在生成期间已更改，请重新朗读"));
        bool added = false;
        const auto asset = addAsset(doc, args["asset"].toObject(), added, true);
        const auto duration = number(asset, "durationMs");
        const bool replacing = !voice.isEmpty();
        const auto at = start(replacing ? voice : caption);
        QString pairId = (replacing ? voice : caption).value("pairId").toString();
        if (pairId.isEmpty()) pairId = newId();
        if (!replacing) voice = clip(asset["id"].toString(), "voice", duration);
        const auto oldDuration = voice["durationMs"].toInteger();
        const auto offset = voice["inMs"].toInteger();
        qint64 span = duration;
        if (replacing) {
            const auto oldAsset = entity(doc["assets"].toArray(), voice["assetId"].toString());
            const auto oldSpan = sourceSpan(voice);
            if (offset || oldSpan < oldAsset["durationMs"].toInteger()) {
                if (offset >= duration) fail(QStringLiteral("新配音短于当前裁剪起点，请调整裁剪后重试"));
                span = std::min(oldSpan, duration - offset);
            }
        }
        voice["assetId"] = asset["id"];
        voice["text"] = text;
        voice["pairId"] = pairId;
        voice["speechChoice"] = args["choice"];
        voice["speechSource"] = args["source"];
        if (args["speechReference"].isObject()) voice["speechReference"] = args["speechReference"];
        else voice.remove("speechReference");
        voice["generatedCaption"] = !caption.isEmpty();
        voice["startMs"] = at;
        voice["durationMs"] = std::max<qint64>(1, qRound64(span / voice.value("speed").toDouble(1)));
        if (voice.contains("speed")) voice["sourceDurationMs"] = span;
        clampFades(voice, voice["durationMs"].toInteger());
        QJsonObject baseline;
        for (const auto key : {"assetId", "startMs", "inMs", "durationMs", "text"}) baseline[key] = voice[key];
        voice["generatedState"] = baseline;
        place(clips, voice, at);
        if (!caption.isEmpty()) {
            const auto priorGenerated = caption.value("generatedState").toObject().value("durationMs").toInteger(-1);
            const auto before = caption["durationMs"].toInteger();
            if (before == caption.value("autoReadingMs").toInteger(-1) || before == priorGenerated ||
                (replacing && priorGenerated < 0 && before == oldDuration && start(caption) == at)) {
                caption["durationMs"] = voice["durationMs"];
                clampFades(caption, caption["durationMs"].toInteger());
            }
            caption.remove("autoReadingMs");
            caption["pairId"] = pairId;
            auto state = caption["generatedState"].toObject();
            state["startMs"] = start(caption);
            state["durationMs"] = voice["durationMs"];
            state["text"] = text;
            caption["generatedState"] = state;
            place(clips, caption, start(caption));
        }
        label = replacing ? QStringLiteral("更换配音") : QStringLiteral("字幕朗读");
    } else if (type == "voiceClip") {
        bool added = false;
        auto a = addAsset(doc, args["asset"].toObject(), added, true);
        const auto cues = args["alignedCaptions"].toArray();
        if (cues.isEmpty()) {
            upsertVoice(clips, doc["assets"].toArray(), a, args);
        } else {
            QSet<QString> oldVoices, replaced;
            QJsonObject firstVoice;
            for (const auto &entry : args["replaceVoiceClipIds"].toArray()) {
                const auto id = entry.toString();
                const auto pair = Edit::speechClips(doc, id);
                if (pair["voice"].toObject()["id"] != id || oldVoices.contains(id))
                    fail(QStringLiteral("整段重配只能替换现有旁白片段"));
                const auto previous = pair["voice"].toObject();
                if (firstVoice.isEmpty() || start(previous) < start(firstVoice)) firstVoice = previous;
                oldVoices.insert(id);
                replaced.insert(id);
                replaced.insert(pair["caption"].toObject()["id"].toString());
            }
            for (qsizetype i = clips.size(); i > 0; --i) {
                const auto row = clips.at(i - 1).toObject();
                if (replaced.contains(row["id"].toString()) || oldVoices.contains(row["paragraphVoiceId"].toString()))
                    clips.removeAt(i - 1);
            }
            auto voiceArgs = args;
            voiceArgs["caption"] = false;
            if (!voiceArgs.contains("volume") && firstVoice.contains("volume"))
                voiceArgs["volume"] = firstVoice["volume"];
            voiceArgs["paragraphReplaces"] = args["replaceVoiceClipIds"];
            const auto at = number(voiceArgs, "startMs", laneEnd(clips, "voice"));
            const auto length = number(voiceArgs, "durationMs", a["durationMs"].toInteger());
            for (const auto &entry : clips) {
                const auto item = entry.toObject();
                if (item["track"] == "voice" && !item["disabled"].toBool() &&
                    start(item) < at + length && start(item) + item["durationMs"].toInteger() > at)
                    fail(QStringLiteral("这段旁白会覆盖其他配音，请缩短或明确需要替换的片段"));
            }
            const auto voice = upsertVoice(clips, doc["assets"].toArray(), a, voiceArgs);
            const auto look = args["captionStyle"].toObject();
            qint64 previous = 0;
            for (const auto &entry : cues) {
                const auto cue = entry.toObject();
                const auto from = cue["startMs"].toInteger(-1), to = cue["endMs"].toInteger(-1);
                if (from < previous || to <= from || to > voice["durationMs"].toInteger())
                    fail(QStringLiteral("分行字幕未能与整段配音对齐"));
                auto caption = clip({}, "subtitle", to - from);
                caption["text"] = requiredText(cue, "text");
                caption["paragraphVoiceId"] = voice["id"];
                for (auto key : Edit::captionAppearanceKeys)
                    if (look.contains(key)) caption[key] = look[key];
                place(clips, caption, start(voice) + from);
                previous = to;
            }
        }
        label =
            args["committingCaption"].toBool() ? QStringLiteral("添加同步字幕") : QStringLiteral("添加配音");
    } else if (type == "addSticker" || type == "setSticker" || type == "createGraphic") {
        const bool generated = type == "createGraphic";
        const bool adding = type != "setSticker";
        auto sticker = adding ? clip({}, "sticker", 2200)
                              : entity(clips, requiredText(args, "clipId"));
        if (sticker["track"] != "sticker")
            fail(QStringLiteral("请先选择贴纸片段"));
        if (adding) {
            sticker["stickerId"] = generated ? QStringLiteral("generated") : requiredText(args, "stickerId");
            if (generated) {
                sticker["graphic"] = GeneratedGraphics::validate(args["graphic"].toObject());
                sticker["stickerY"] = 0.73;
            } else if (sticker["stickerId"] == "generated") {
                fail(QStringLiteral("请提供要生成的图形内容"));
            }
            assignLane(sticker, clips, args);
        }
        if (!adding && (args.contains("graphic") || args.contains("graphicPatch") || args.contains("graphicPoint"))) {
            if (sticker["stickerId"] != "generated")
                fail(QStringLiteral("请先选择生成的图形"));
            sticker["graphic"] = GeneratedGraphics::edited(sticker["graphic"].toObject(), args);
        }
        const auto artwork = Sticker::find(sticker["stickerId"].toString());
        if (!artwork)
            fail(QStringLiteral("找不到贴纸模板"));
        if (artwork->text && (adding || args.contains("stickerText"))) sticker["stickerAutoSize"]=true;
        auto layoutField = [&](const char *key, double low, double high) {
            if (!args.contains(key)) return;
            if (!artwork->text) fail(QStringLiteral("请选择花字贴纸"));
            sticker[key] = bounded(args,key,low,high);
            sticker["stickerAutoSize"]=true;
        };
        layoutField("stickerWidth",54,320);
        layoutField("stickerHeight",28,140);
        layoutField("stickerPadding",4,24);
        layoutField("stickerFontSize",10,48);
        layoutField("stickerRadius",0,32);
        if (args.contains("stickerText")) {
            const auto value = args["stickerText"].toString();
            if (!artwork->text || !args["stickerText"].isString() || value.toUcs4().size() > 32 ||
                value.contains('\n') || value.contains('\r'))
                fail(QStringLiteral("请输入一行、最多 32 个字的贴纸文字"));
            sticker["stickerText"] = value.trimmed();
        }
        for (const auto field : {"stickerColor", "stickerTextColor", "stickerBackgroundColor"}) {
            if (!args.contains(field)) continue;
            static const QRegularExpression pattern(QStringLiteral("^#[0-9a-fA-F]{6}$"));
            const auto color = args[field].toString();
            if (!pattern.match(color).hasMatch())
                fail(QStringLiteral("贴纸颜色需要六位十六进制颜色"));
            sticker[field] = color.toLower();
        }
        for (const auto field : {"stickerX", "stickerY", "stickerOpacity", "stickerTextOpacity", "stickerBackgroundOpacity"})
            if (args.contains(field))
                sticker[field] = bounded(args, field, 0, 1);
        if (args.contains("stickerMotion") || args.contains("stickerMotionMs")) {
            const auto motion=number(args,"stickerMotion",sticker.value("stickerMotion").toInt());
            const auto duration=number(args,"stickerMotionMs",sticker.value("stickerMotionMs").toInt(600));
            if (motion>6 || duration<100 || duration>3000) fail(QStringLiteral("贴纸入场动效或时长无效"));
            sticker["stickerMotion"]=motion;
            sticker["stickerMotionMs"]=duration;
        }
        if(args.contains("stickerExit"))sticker["stickerExit"]=args["stickerExit"].toBool();
        if(args.contains("stickerExitMode")){
            auto mode=number(args,"stickerExitMode",0);
            if(mode<0||mode>3)fail(QStringLiteral("退场效果无效"));
            sticker["stickerExitMode"]=mode;sticker["stickerExit"]=mode>0;
        }
        for(auto field:{"anchors","stickerMotif"})if(args.contains(field)){
            const auto points=args[field].toArray();
            if(points.size()>20)fail(QStringLiteral("标注轨迹过长"));
            QJsonArray checked;
            for(auto v:points){
                const auto pt=v.toObject();
                checked.append(QJsonObject{{"x",bounded(pt,"x",0,1)},{"y",bounded(pt,"y",0,1)}});
            }
            sticker[field]=checked;
        }
        if (args.contains("stickerScale"))
            sticker["stickerScale"] = bounded(args, "stickerScale", .1, 4);
        if (args.contains("stickerRotation"))
            sticker["stickerRotation"] = bounded(args, "stickerRotation", -180, 180);
        sticker["durationMs"] = number(args, "durationMs", sticker["durationMs"].toInteger());
        if (sticker["durationMs"].toInteger() <= 0)
            fail(QStringLiteral("贴纸时长必须大于零"));
        place(clips, sticker, number(args, "startMs", start(sticker)));
        label = generated ? QStringLiteral("生成图形") : adding ? QStringLiteral("添加贴纸") : QStringLiteral("调整贴纸");
    } else if (type == "subtitle") {
        QString id = args["clipId"].toString();
        QJsonObject c;
        if (id.isEmpty()) {
            const auto duration = args.contains("durationMs") ? number(args, "durationMs")
                                                               : readingDuration(requiredText(args, "text"));
            c = clip({}, "subtitle", duration);
            if (!args.contains("durationMs")) c["autoReadingMs"] = duration;
        } else {
            c = entity(clips, id);
        }
        if (c["track"] != "subtitle")
            fail(QStringLiteral("所选片段并非字幕"));
        const bool writesText = id.isEmpty() || args.contains("text");
        const auto text = writesText ? requiredText(args, "text") : QString{};
        if (args.contains("durationMs")) {
            c.remove("autoReadingMs");
        } else if (!id.isEmpty() && writesText && c.value("text") != text) {
            // Reading an absent marker through mutable QJsonObject::operator[]
            // inserts null and can invalidate the other QJsonValueRef in a
            // comparison. Only an actual, positive integer automatic duration
            // matching the current duration authorizes a reading-time update.
            // Imported/manual/legacy-null captions retain their exact timing,
            // including the distinction between an absent and explicit null.
            const auto currentDuration = c.value("durationMs").toInteger(-1);
            const auto automaticDuration = c.value("autoReadingMs").toInteger(-1);
            if (currentDuration > 0 && automaticDuration == currentDuration) {
                const auto duration = readingDuration(text);
                c["durationMs"] = duration;
                c["autoReadingMs"] = duration;
                clampFades(c, duration);
            }
        }
        if (writesText)
            c["text"] = text;
        if (args.contains("fontSize")) {
            c["fontSize"] = qRound(bounded(args, "fontSize", 8, 512));
            c.remove("fontSizeRatio");
        }
        for (const auto key : {"color", "outlineColor", "backplateColor"}) {
            if (!args.contains(key)) continue;
            const QString color = args.value(key).toString();
            static const QRegularExpression hex(QStringLiteral("^#[0-9a-fA-F]{6}$"));
            if (!hex.match(color).hasMatch())
                fail(QStringLiteral("字幕颜色需要六位十六进制颜色"));
            c[key] = color.toLower();
        }
        if (args.contains("outlineWidth")) {
            c["outlineWidth"] = bounded(args, "outlineWidth", 0.5, 24);
            c.remove("outlineWidthRatio");
        }
        if (args.contains("outlineJoin")) {
            const auto join = args["outlineJoin"].toString();
            if (join != "round" && join != "miter" && join != "bevel")
                fail(QStringLiteral("字幕描边样式无效"));
            c["outlineJoin"] = join;
        }
        if (args.contains("backplateOpacity"))
            c["backplateOpacity"] = bounded(args, "backplateOpacity", 0, 1);
        if (args.contains("fontFamily")) {
            auto family = requiredText(args, "fontFamily");
            if (family.size() > 200) fail(QStringLiteral("字体名称过长"));
            c["fontFamily"] = family;
        }
        if (args.contains("horizontalAlign")) {
            const auto align = args["horizontalAlign"].toString();
            if (align != "left" && align != "center" && align != "right")
                fail(QStringLiteral("字幕水平对齐无效"));
            c["horizontalAlign"] = align;
        }
        for (const auto key : {"letterSpacing", "lineSpacing"}) {
            if (args.contains(key)) c[key] = qRound(bounded(args, key, 0, 128));
        }
        for (const auto key : {"bold", "backplate", "italic", "underline", "outlineEnabled"}) {
            if (!args.contains(key))
                continue;
            if (!args.value(key).isBool())
                fail(QStringLiteral("字幕样式开关格式无效"));
            c[key] = args.value(key);
        }
        if (args.contains("verticalAlign")) {
            const QString anchor = args.value("verticalAlign").toString();
            if (anchor != "top" && anchor != "center" && anchor != "bottom")
                fail(QStringLiteral("字幕位置无效"));
            c["verticalAlign"] = anchor;
            c.remove("captionY");
        }
        for (const auto key : {"captionX", "captionY"})
            if (args.contains(key))
                c[key] = bounded(args, key, 0, 1);
        for (const auto key : {"fontSizeRatio", "outlineWidthRatio"})
            if (args.contains(key))
                c[key] = bounded(args, key, .00001, 1);
        c["durationMs"] = number(args, "durationMs", c["durationMs"].toInteger());
        if (c["durationMs"].toInteger() == 0)
            fail(QStringLiteral("字幕时长必须大于零"));
        place(clips, c, number(args, "startMs", start(c)));
        label = id.isEmpty() ? QStringLiteral("添加字幕") : QStringLiteral("编辑字幕");
    } else {
        QString id = requiredText(args, "clipId");
        int i = indexOf(clips, id);
        if (i < 0)
            fail(QStringLiteral("找不到指定片段"));
        auto c = clips.at(i).toObject();
        if (type == "framePicture") {
            if (c["track"] != "video") fail(QStringLiteral("请先选择画面片段"));
            const auto mode = args["mode"].toString();
            if (mode != "fit" && mode != "fill") fail(QStringLiteral("请选择适应或填满画布"));
            const auto media = entity(doc["assets"].toArray(), c["assetId"].toString());
            double scale = 1;
            if (mode == "fill") {
                const double target = doc["width"].toInt(1920) / double(qMax(1, doc["height"].toInt(1080)));
                const double source = media["width"].toInt() / double(qMax(1, media["height"].toInt()));
                if (source <= 0) fail(QStringLiteral("无法读取画面尺寸"));
                scale = std::clamp(qMax(source / target, target / source), 1., 10.);
            }
            c["scaleX"] = scale;
            c["scaleY"] = scale;
            c["positionX"] = 0;
            c["positionY"] = 0;
            clips[i] = c;
            label = mode == "fill" ? QStringLiteral("填满画布") : QStringLiteral("适应画布");
        } else if (type == "setTransform" || type == "setAdjustments") {
            if (c["track"] != "video")
                fail(QStringLiteral("请选择视频或图片片段"));
            auto field = [&](const QString &key, double lo, double hi) {
                if (args.contains(key))
                    c[key] = bounded(args, key, lo, hi);
            };
            if (type == "setTransform") {
                for (auto key : {"scaleX", "scaleY"})
                    field(key, .01, 10);
                for (auto key : {"positionX", "positionY"})
                    field(key, -32768, 32768);
                field("rotation", -360, 360);
                field("opacity", 0, 1);
                if (args.contains("flipX")) {
                    if (!args["flipX"].isBool())
                        fail(QStringLiteral("水平翻转需要布尔值"));
                    c["flipX"] = args["flipX"];
                }
                label = QStringLiteral("变换画面");
            } else {
                for (auto key : {"temperature", "tint", "saturation", "brightness", "contrast", "highlights",
                                 "shadows", "whites", "blacks"})
                    field(key, -100, 100);
                for (auto key : {"sharpness", "vignette"})
                    field(key, 0, 100);
                if (c.contains("look")) {
                    auto legacy = c["look"].toObject();
                    for (auto key : {"saturation","brightness","contrast"})
                        if (args.contains(key)) legacy.remove(key);
                    if (legacy.isEmpty()) c.remove("look");
                    else c["look"] = legacy;
                }
                label = QStringLiteral("调整画面");
            }
            clips[i] = c;
        } else if (type == "setSpeed") {
            if (c["track"] == "subtitle" ||
                entity(doc["assets"].toArray(), c["assetId"].toString())["kind"] == "image")
                fail(QStringLiteral("请选择视频或音频片段"));
            qint64 span = sourceSpan(c);
            double rate = bounded(args, "speed", .1, 10);
            qint64 duration = std::max<qint64>(1, qRound64(span / rate));
            if (c["track"] == "video" && duration < c["durationMs"].toInteger()) {
                qint64 oldCut = end(c);
                qint64 change = duration - c["durationMs"].toInteger();
                for (auto next : videos(clips, c.value("videoLane"))) {
                    if (start(next) < oldCut)
                        continue;
                    if (start(next) != oldCut)
                        break;
                    oldCut = end(next);
                    next["startMs"] = start(next) + change;
                    clips[indexOf(clips, next["id"].toString())] = next;
                }
            }
            c["speed"] = rate;
            c["sourceDurationMs"] = span;
            c["durationMs"] = duration;
            clampFades(c, duration);
            place(clips, c, start(c));
            label = QStringLiteral("常规变速");
        } else if (type == "setAudioEffects") {
            if (c["track"] != "video" && c["track"] != "audio" && c["track"] != "voice")
                fail(QStringLiteral("请选择带声音的片段"));
            const auto asset = entity(doc["assets"].toArray(), c["assetId"].toString());
            if (c["audioDetached"].toBool() || asset["kind"] == "image" || !asset["hasAudio"].toBool(true))
                fail(QStringLiteral("请选择带声音的片段"));
            if (!args.contains("audioTimbre") && !args.contains("audioEffects"))
                fail(QStringLiteral("请选择音色或声音效果"));
            if (args.contains("audioTimbre")) {
                const auto id = args["audioTimbre"].toString();
                if (!AudioEffects::validTimbre(id)) fail(QStringLiteral("未知变声音色"));
                if (id == "original") c.remove("audioTimbre");
                else c["audioTimbre"] = id;
            }
            if (args.contains("audioEffects")) {
                if (!args["audioEffects"].isArray()) fail(QStringLiteral("声音效果列表无效"));
                QJsonArray selected;
                for (const auto &entry : args["audioEffects"].toArray()) {
                    if (!AudioEffects::validEffect(entry.toString())) fail(QStringLiteral("未知声音效果"));
                    if (!selected.contains(entry)) selected.append(entry);
                }
                if (selected.isEmpty()) c.remove("audioEffects");
                else c["audioEffects"] = selected;
            }
            clips[i] = c;
            label = args.contains("audioTimbre") ? QStringLiteral("更换音色") : QStringLiteral("设置声音效果");
        } else if (type == "setAudioFade") {
            if (c["audioDetached"].toBool()) fail(QStringLiteral("请选择分离后的音轨调整淡入淡出"));
            if (c["track"] == "subtitle")
                fail(QStringLiteral("请选择带声音的片段"));
            for (auto key : {"audioFadeInMs", "audioFadeOutMs"}) {
                auto legacy = QString(key).contains("In") ? "fadeInMs" : "fadeOutMs";
                c[key] = number(args, key, c[key].toInteger(c[legacy].toInteger()));
            }
            if (c["audioFadeInMs"].toInteger() + c["audioFadeOutMs"].toInteger() >
                c["durationMs"].toInteger())
                fail(QStringLiteral("淡化时间超过片段时长"));
            clips[i] = c;
            label = QStringLiteral("音频淡入淡出");
        } else if (type == "setLook") {
            if (c["track"] != "video")
                fail(QStringLiteral("画面效果仅适用于视频或图片片段"));
            auto look = c["look"].toObject();
            if (args.contains("preset")) {
                QString preset = args["preset"].toString();
                if (!QStringList{"original", "mono", "warm", "cool"}.contains(preset))
                    fail(QStringLiteral("未知画面预设"));
                look["preset"] = preset;
            }
            auto control = [&](const QString &key, double low, double high) {
                if (!args.contains(key))
                    return;
                double value = args[key].toDouble(std::numeric_limits<double>::quiet_NaN());
                if (!std::isfinite(value) || value < low || value > high)
                    fail(QStringLiteral("调色参数超出范围：%1").arg(key));
                look[key] = value;
            };
            control("brightness", -.3, .3);
            control("contrast", .5, 1.5);
            control("saturation", 0, 2);
            c["look"] = look;
            clips[i] = c;
            label = QStringLiteral("调整画面色彩");
        } else if (type == "setFade") {
            if (c["track"] == "subtitle")
                fail(QStringLiteral("请选择视频、音频或配音片段"));
            qint64 fi = number(args, "fadeInMs", c["fadeInMs"].toInteger()),
                   fo = number(args, "fadeOutMs", c["fadeOutMs"].toInteger());
            if (fi + fo > c["durationMs"].toInteger())
                fail(QStringLiteral("淡入与淡出总时长超过片段时长"));
            if (c["track"] == "video") {
                if (!c.contains("audioFadeInMs"))
                    c["audioFadeInMs"] = c["fadeInMs"].toInteger();
                if (!c.contains("audioFadeOutMs"))
                    c["audioFadeOutMs"] = c["fadeOutMs"].toInteger();
            }
            c["fadeInMs"] = fi;
            c["fadeOutMs"] = fo;
            clips[i] = c;
            label = QStringLiteral("设置淡入淡出");
        } else if (type == "remove") {
            clips.removeAt(i);
            label = QStringLiteral("删除片段");
        } else if (type == "volume") {
            if (c.value("audioDetached").toBool()) fail(QStringLiteral("请选择分离后的音轨调整音量"));
            double gain = args["volume"].toDouble(-1);
            if (args.contains("volumeDb"))
                gain = std::pow(10.0, bounded(args, "volumeDb", -60, 12) / 20.0);
            if (!std::isfinite(gain) || gain < 0 || gain > 4)
                fail(QStringLiteral("音量超出支持范围"));
            c["volume"] = gain;
            clips[i] = c;
            label = QStringLiteral("调整音量");
        } else if (type == "split") {
            splitClip(clips, i, number(args, "atMs"));
            label = QStringLiteral("分割片段");
        } else if (type == "trim") {
            qint64 offset = number(args, "inMs", c["inMs"].toInteger());
            qint64 length = number(args, "durationMs", c["durationMs"].toInteger());
            if (length <= 0)
                fail(QStringLiteral("片段时长必须大于零"));
            if (c["track"] != "subtitle" && c["track"] != "sticker") {
                auto a = entity(doc["assets"].toArray(), c["assetId"].toString());
                qint64 span = length == c["durationMs"].toInteger()
                                  ? sourceSpan(c)
                                  : std::max<qint64>(1, qRound64(length * c["speed"].toDouble(1)));
                if (c.contains("speed"))
                    c["sourceDurationMs"] = span;
                if (a["kind"] != "image" && offset + span > a["durationMs"].toInteger())
                    fail(QStringLiteral("修剪范围超出素材时长"));
            }
            clampFades(c,length);
            c["inMs"] = offset;
            c["durationMs"] = length;
            if (c.contains("fadeInMs") || c.contains("fadeOutMs")) {
                c["fadeInMs"] = std::min(c["fadeInMs"].toInteger(), length);
                c["fadeOutMs"] = std::min(c["fadeOutMs"].toInteger(), length - c["fadeInMs"].toInteger());
            }
            place(clips, c, start(c));
            label = QStringLiteral("修剪片段");
        } else if (type == "move") {
            const auto oldLane = c.value("videoLane").toString();
            const bool fromPrimary = c["track"] == "video" && oldLane.isEmpty();
            assignLane(c, clips, args);
            const auto newLane = c.value("videoLane").toString();
            const bool toPrimary = c["track"] == "video" && newLane.isEmpty();
            const bool changedLane = oldLane != newLane;
            if (toPrimary && args["magnetic"].toBool() && args.contains("startMs")) {
                const auto at = number(args, "startMs");
                auto ordered = videos(clips);
                ordered.removeIf([&](const QJsonObject &item) { return item["id"] == c["id"]; });
                const auto before = std::find_if(ordered.cbegin(), ordered.cend(), [at](const QJsonObject &item) {
                    return at < start(item) + item["durationMs"].toInteger() / 2;
                });
                ordered.insert(before, c);
                packPrimaryVideo(clips, ordered);
            } else if (c["track"] == "video" && !changedLane)
                moveVideo(clips, c, args);
            else
                place(clips, c, number(args, "startMs"));
            if (fromPrimary && !toPrimary && args["magnetic"].toBool())
                packPrimaryVideo(clips, videos(clips));
            if (c["track"] == "video" || c["track"] == "audio" || c["track"] == "voice")
                moveSourceCaptions(doc["clips"].toArray(), clips);
            label = QStringLiteral("移动片段");
        } else
            fail(QStringLiteral("未知编辑操作：%1").arg(type));
    }
    doc["clips"] = clips;
    return label;
}
} // namespace

QJsonObject Edit::videoSourceRanges(const QJsonObject &doc) {
    QHash<QString, QList<QPair<qint64, qint64>>> used;
    for (const auto value : doc["clips"].toArray()) {
        const auto clip = value.toObject();
        if (clip["track"] != "video" || clip["disabled"].toBool() || clip["opacity"].toDouble(1) <= 0)
            continue;
        const auto asset = clip["assetId"].toString();
        const auto first = clip["inMs"].toInteger();
        const auto duration = clip["sourceDurationMs"].toInteger(
            qRound64(clip["durationMs"].toInteger() * clip["speed"].toDouble(1)));
        if (!asset.isEmpty() && duration > 0)
            used[asset].append({first, first + duration});
    }
    QJsonObject result;
    for (auto it = used.begin(); it != used.end(); ++it) {
        auto &ranges = it.value();
        std::sort(ranges.begin(), ranges.end());
        QJsonArray merged;
        auto range = ranges.first();
        for (const auto &next : std::as_const(ranges)) {
            if (next.first <= range.second) {
                range.second = qMax(range.second, next.second);
            } else {
                merged.append(QJsonObject{{"startMs", range.first}, {"endMs", range.second}});
                range = next;
            }
        }
        merged.append(QJsonObject{{"startMs", range.first}, {"endMs", range.second}});
        result[it.key()] = merged;
    }
    return result;
}

QList<QPair<qint64, qint64>> Edit::videoTimelineRanges(const QJsonObject &doc) {
    QList<QPair<qint64, qint64>> ranges;
    for (const auto value : doc["clips"].toArray()) {
        const auto clip = value.toObject();
        if (clip["track"] != "video" || clip["disabled"].toBool() || clip["opacity"].toDouble(1) <= 0)
            continue;
        const auto first = clip["startMs"].toInteger();
        const auto end = first + clip["durationMs"].toInteger();
        if (end > first)
            ranges.append({first, end});
    }
    std::sort(ranges.begin(), ranges.end());
    QList<QPair<qint64, qint64>> merged;
    for (const auto &range : std::as_const(ranges)) {
        if (merged.isEmpty() || range.first > merged.last().second)
            merged.append(range);
        else
            merged.last().second = qMax(merged.last().second, range.second);
    }
    return merged;
}

namespace {
qint64 pictureEnd(const QJsonArray &clips) {
    qint64 primary = 0, overlay = 0;
    for (const auto &value : clips) {
        const auto clip = value.toObject();
        if (clip["track"] != "video" || clip["disabled"].toBool() || clip["opacity"].toDouble(1) <= 0 ||
            clip["durationMs"].toInteger() <= 0) continue;
        auto &last = clip["videoLane"].toString().isEmpty() ? primary : overlay;
        last = qMax(last, end(clip));
    }
    return primary > 0 ? primary : overlay;
}
}

qint64 Edit::filmEnd(const QJsonObject &doc) {
    const auto clips = doc["clips"].toArray();
    const auto picture = pictureEnd(clips);
    if (picture > 0) return picture;
    qint64 last = 0;
    for (const auto &value : clips) last = qMax(last, end(value.toObject()));
    return last;
}

int Edit::trimFilmTail(QJsonObject &doc) {
    const auto clips = doc["clips"].toArray();
    const auto last = pictureEnd(clips);
    if (last <= 0) return 0;
    QJsonArray kept;
    int adjusted = 0;
    for (const auto &value : clips) {
        auto clip = value.toObject();
        if (end(clip) <= last) {
            kept.append(value);
            continue;
        }
        ++adjusted;
        const auto length = last - start(clip);
        if (length <= 0) continue;
        if (clip.contains("sourceDurationMs") || clip.contains("speed"))
            clip["sourceDurationMs"] = qMax<qint64>(1, qRound64(double(sourceSpan(clip)) * length /
                                                                clip["durationMs"].toInteger()));
        clip["durationMs"] = length;
        clampFades(clip, length);
        if (clip.contains("fadeInMs") || clip.contains("fadeOutMs")) {
            const auto fadeIn = qBound<qint64>(0, clip["fadeInMs"].toInteger(), length);
            clip["fadeInMs"] = fadeIn;
            clip["fadeOutMs"] = qBound<qint64>(0, clip["fadeOutMs"].toInteger(), length - fadeIn);
        }
        kept.append(clip);
    }
    if (adjusted > 0) doc["clips"] = kept;
    return adjusted;
}

QList<QPair<qint64, qint64>> Edit::videoGaps(const QJsonObject &doc) {
    QList<QPair<qint64, qint64>> gaps;
    qint64 end = 0;
    for (const auto &[first, last] : videoTimelineRanges(doc)) {
        if (first > end) gaps.append({end, first});
        end = last;
    }
    return gaps;
}

qint64 Edit::videoCueDuration(const QJsonObject &doc, qint64 start, qint64 duration) {
    duration = qBound<qint64>(0, filmEnd(doc) - start, duration);
    qint64 end = start;
    for (const auto &[first, last] : videoTimelineRanges(doc)) {
        if (first > end)
            break;
        end = qMax(end, last);
        if (end - start >= duration)
            return duration;
    }
    return qMin(duration, end - start);
}

QJsonObject Edit::speechClips(const QJsonObject &doc, const QString &clipId) {
    const auto clips = doc["clips"].toArray();
    const auto selected = entity(clips, clipId);
    const bool caption = selected["track"] == "subtitle";
    if (!caption && selected["track"] != "voice") fail(QStringLiteral("请选择字幕或生成的配音"));
    QJsonObject other;
    const QString otherTrack = caption ? "voice" : "subtitle";
    const auto pair = selected["pairId"].toString();
    for (const auto &entry : clips) {
        const auto candidate = entry.toObject();
        if (candidate["track"] != otherTrack) continue;
        if (pair.isEmpty()) {
            if (!candidate["pairId"].toString().isEmpty() || candidate["text"] != selected["text"] ||
                candidate["startMs"] != selected["startMs"] || candidate["durationMs"] != selected["durationMs"])
                continue;
            // Old projects have no pair IDs. Adopt only an unambiguous match
            // backed by the speech worker's generated/<job>/<step>.wav.
            const auto oldVoice = caption ? candidate : selected;
            const auto asset = entity(doc["assets"].toArray(), oldVoice["assetId"].toString());
            auto folder = QFileInfo(asset["path"].toString()).absoluteDir();
            if (asset["name"] != oldVoice["text"].toString().left(32) || !folder.cdUp() || folder.dirName() != "generated")
                continue;
        } else if (candidate["pairId"] != pair) continue;
        if (!other.isEmpty()) fail(QStringLiteral("发现多条匹配的配音或字幕，无法确定关联片段"));
        other = candidate;
    }
    return {{"caption", caption ? selected : other}, {"voice", caption ? other : selected}};
}

QJsonObject Edit::newDocument(const QString &name) {
    QString now = nowISO();
    return {{"id", newId()},
            {"name", name.trimmed().isEmpty() ? QStringLiteral("未命名草稿") : name.trimmed()},
            {"nameManual", false},
            {"width", 1920},
            {"height", 1080},
            {"fps", 30},
            {"favorite", false},
            {"folderId", ""},
            {"assets", QJsonArray{}},
            {"clips", QJsonArray{}},
            {"createdAt", now},
            {"updatedAt", now},
            {"openedAt", now},
            {"revision", 0}};
}
bool Edit::isImportedAsset(const QJsonObject &asset) {
    if (asset["imported"].isBool()) return asset["imported"].toBool();
    if (asset["generated"].toBool() || asset.contains("audioLibrary") || asset.contains("generatedSound") ||
        asset.contains("motion") || asset.contains("stemModel")) return false;
    // Older narration takes, including ones that have since been replaced, have no import file size.
    // The speech workers wrote them to generated/<job or manual>/<take>.wav.
    if (asset["kind"] == "audio" && !asset.contains("size")) {
        const auto path = asset["path"].toString();
        if (path.endsWith(".wav", Qt::CaseInsensitive) && path.section('/', -3, -3) == "generated")
            return false;
    }
    return true;
}

QString Edit::apply(QJsonObject &doc, const QString &type, const QJsonObject &args) {
    QJsonObject updated = doc;
    QString label = change(updated, type, args);
    updateFrameRate(updated);
    doc = updated;
    return label;
}

void Edit::updateFrameRate(QJsonObject &doc) {
    if (!doc.value("fpsAutomatic").toBool(!doc.value("formatManual").toBool())) return;
    QSet<QString> timelineAssets;
    for (const auto &entry : doc["clips"].toArray()) {
        const auto clip = entry.toObject();
        if (clip["track"] == "video")
            timelineAssets.insert(clip["assetId"].toString());
    }
    int firstRate = 0, timelineRate = 0;
    for (const auto &entry : doc["assets"].toArray()) {
        const auto asset = entry.toObject();
        if (asset["kind"] != "video") continue;
        const double rate = asset["fps"].toDouble();
        if (!std::isfinite(rate) || rate < 1) continue;
        const int fps = qRound(std::min(120., rate));
        if (!firstRate) firstRate = fps;
        if (timelineAssets.contains(asset["id"].toString()))
            timelineRate = std::max(timelineRate, fps);
    }
    if (timelineRate || firstRate)
        doc["fps"] = timelineRate ? timelineRate : firstRate;
}

namespace {
QStringList fields(const QJsonObject &a, const QJsonObject &b) {
    QSet<QString> keys;
    for (auto i = a.begin(); i != a.end(); ++i)
        keys.insert(i.key());
    for (auto i = b.begin(); i != b.end(); ++i)
        keys.insert(i.key());
    auto result = keys.values();
    result.sort();
    return result;
}
void fieldChanges(QJsonArray &patch, const QString &space, const QString &id, const QJsonObject &a,
                  const QJsonObject &b) {
    static const QSet<QString> metadata{"id",       "createdAt", "updatedAt", "openedAt",
                                        "revision", "assets",    "clips"};
    for (const auto &key : fields(a, b)) {
        if (key == "id" || (space == "project" && metadata.contains(key)))
            continue;
        if (a.value(key) == b.value(key))
            continue;
        QJsonObject entry{{"space", space}, {"id", id}, {"field", key}};
        if (key == "look") {
            const auto old = a[key].toObject(), next = b[key].toObject();
            for (const auto &control : fields(old, next)) {
                if (old.value(control) == next.value(control))
                    continue;
                auto part = entry;
                part["subfield"] = control;
                part.insert("before", old.value(control));
                part.insert("after", next.value(control));
                patch.append(part);
            }
            continue;
        }
        // Missing keys encode absence separately from an explicit JSON null.
        entry.insert("before", a.value(key));
        entry.insert("after", b.value(key));
        patch.append(entry);
    }
}
// Order is part of the document, including ties between simultaneous layers.
// Only unambiguous stable entity identities may participate in an order patch.
QJsonArray entityOrder(const QJsonArray &rows) {
    QJsonArray out;
    for (const auto &row : rows) out.append(row.toObject().value("id"));
    return out;
}
QJsonArray entityChanges(const QString &space, const QJsonArray &a, const QJsonArray &b) {
    QJsonArray patch;
    if (a == b) return patch;
    QHash<QString, qsizetype> nextById;
    QSet<QString> existing;
    nextById.reserve(b.size());
    existing.reserve(a.size());
    // Preserve first-occurrence lookup and legacy patch order. Reuse these
    // indexes to detect a changed relative order of surviving common rows;
    // simple field edits/insertion/removal produce no additional metadata.
    for (qsizetype i = b.size(); i > 0; --i)
        nextById.insert(b.at(i - 1).toObject().value("id").toString(), i - 1);
    qsizetype previousCommonIndex = -1;
    bool reordered = false, removed = false, added = false;
    for (qsizetype i = 0; i < a.size(); ++i) {
        const auto old = a.at(i).toObject();
        const auto id = old["id"].toString();
        existing.insert(id);
        const auto next = nextById.constFind(id);
        if (next == nextById.constEnd()) {
            removed = true;
            patch.append(QJsonObject{{"space", space}, {"id", id}, {"before", old}, {"index", i}});
        } else {
            if (*next < previousCommonIndex) reordered = true;
            previousCommonIndex = *next;
            if (const auto updated = b.at(*next).toObject(); updated != old)
                fieldChanges(patch, space, id, old, updated);
        }
    }
    for (qsizetype i = 0; i < b.size(); ++i) {
        const auto item = b.at(i).toObject();
        const auto id = item["id"].toString();
        if (!existing.contains(id)) {
            added = true;
            patch.append(QJsonObject{{"space", space}, {"id", id}, {"after", item}, {"index", i}});
        }
    }
    // Older history has only entity insert/remove indexes. They cannot
    // encode a permutation of retained IDs. Assets also must be restored
    // before clip references and removed after them; in a mixed add/remove
    // the temporary array can shift a restored asset's recorded index.
    // This structural case needs the exact final order too, even when
    // survivors have not moved relative to one another.
    if ((reordered || (space == "assets" && removed && added)) && nextById.size() == b.size() && existing.size() == a.size() &&
        !nextById.contains(QString()) && !existing.contains(QString())) {
        patch.append(QJsonObject{{"space", "entityOrder"}, {"entitySpace", space}, {"version", 1},
                                 {"beforeOrder", entityOrder(a)}, {"afterOrder", entityOrder(b)}});
    }
    return patch;
}

std::optional<QStringList> uniqueOrder(const QJsonValue &array) {
    if (!array.isArray()) return std::nullopt;
    QStringList ids;
    QSet<QString> seen;
    const auto values = array.toArray();
    ids.reserve(values.size());
    seen.reserve(values.size());
    for (const auto &value : values) {
        if (!value.isString()) return std::nullopt;
        const auto id = value.toString();
        if (id.isEmpty() || seen.contains(id)) return std::nullopt;
        seen.insert(id);
        ids.append(id);
    }
    return ids;
}
bool relativeCommonOrderChanged(const QStringList &before, const QStringList &after) {
    QHash<QString, qsizetype> indexes;
    indexes.reserve(after.size());
    for (qsizetype i = 0; i < after.size(); ++i) indexes.insert(after.at(i), i);
    qsizetype prior = -1;
    for (const auto &id : before) {
        const auto at = indexes.constFind(id);
        if (at == indexes.cend()) continue;
        if (*at < prior) return true;
        prior = *at;
    }
    return false;
}
bool assetTurnover(const QStringList &before, const QStringList &after) {
    const QSet<QString> old(before.cbegin(), before.cend()), next(after.cbegin(), after.cend());
    return std::any_of(before.cbegin(), before.cend(), [&](const auto &id) { return !next.contains(id); }) &&
           std::any_of(after.cbegin(), after.cend(), [&](const auto &id) { return !old.contains(id); });
}
struct ReplayOrder {
    QString space;
    QStringList target;
    bool valid = false;
    bool inputMatches = false;
};
QList<ReplayOrder> prepareOrders(const QJsonObject &original, const QList<QJsonObject> &orderChanges,
                                 const QList<QJsonObject> &changes, bool reverse, QSet<QString> &blocked) {
    QList<ReplayOrder> out;
    QSet<QString> seen;
    for (const auto &op : orderChanges) {
        ReplayOrder r;
        r.space = op.value("entitySpace").toString();
        const bool knownSpace = r.space == "clips" || r.space == "assets";
        if (knownSpace) {
            if (seen.contains(r.space)) blocked.insert(r.space);
            seen.insert(r.space);
        }
        const auto before = uniqueOrder(op.value("beforeOrder"));
        const auto after = uniqueOrder(op.value("afterOrder"));
        if (knownSpace && op.size() == 5 && op.value("version") == 1 && before && after &&
            (relativeCommonOrderChanged(*before, *after) || (r.space == "assets" && assetTurnover(*before, *after))) &&
            original.value(r.space).isArray()) {
            r.target = reverse ? *before : *after;
            const auto expected = reverse ? *after : *before;
            const auto current = uniqueOrder(entityOrder(original.value(r.space).toArray()));
            if (current) {
                r.valid = true;
                r.inputMatches = *current == expected;
            }
        }
        if (knownSpace && !r.valid) blocked.insert(r.space);
        out.append(std::move(r));
    }
    // The new diff never emits a direct entity-table replacement nor an ID
    // field patch for an ordered namespace. Treat ambiguous mixed versions
    // conservatively rather than let a corrupt delta change row identities.
    for (const auto &p : changes) {
        const auto space = p.value("space").toString(), field = p.value("field").toString();
        if (space == "project" && seen.contains(field)) blocked.insert(field);
        if (seen.contains(space) && field == "id") blocked.insert(space);
    }
    return out;
}
int replayOrders(QJsonObject &doc, const QList<ReplayOrder> &orders, const QSet<QString> &blocked) {
    int conflicts = 0;
    for (const auto &order : orders) {
        if (!order.valid || blocked.contains(order.space) || !doc.value(order.space).isArray()) {
            ++conflicts;
            continue;
        }
        const auto list = doc.value(order.space).toArray();
        const auto current = uniqueOrder(entityOrder(list));
        if (current && *current == order.target) continue; // already restored / idempotent
        // Never reorder around a later manual insertion/removal/permutation,
        // or around a failed structural restoration/timing collision. The
        // legacy conditional field operations have kept those live edits.
        if (!order.inputMatches || !current || current->size() != order.target.size()) {
            ++conflicts;
            continue;
        }
        QHash<QString, qsizetype> positions;
        positions.reserve(current->size());
        for (qsizetype i = 0; i < current->size(); ++i) positions.insert(current->at(i), i);
        QJsonArray reordered;
        bool complete = true;
        for (const auto &id : order.target) {
            const auto at = positions.constFind(id);
            if (at == positions.cend()) {
                complete = false;
                break;
            }
            // Reorder actual rows, never copy old entity contents on top of
            // property changes a user made after the recorded edit.
            reordered.append(list.at(*at));
        }
        if (!complete) {
            ++conflicts;
            continue;
        }
        doc[order.space] = reordered;
    }
    return conflicts;
}
bool uniqueAssetReference(const QJsonObject &doc, const QString &assetId) {
    if (assetId.isEmpty()) return true;
    int count = 0;
    for (const auto &v : doc.value("assets").toArray())
        if (v.toObject().value("id") == assetId && ++count > 1) return false;
    return count == 1;
}
bool referenced(const QJsonObject &doc, const QString &assetId) {
    for (auto v : doc["clips"].toArray())
        if (v.toObject()["assetId"] == assetId)
            return true;
    return false;
}
// A conditional undo can preserve a manually changed split tail while also trying
// to restore the original full-length head. Keep the safe timing that existed before
// replay for any affected clip; independent fields (e.g. gain or text) still replay.
// A continuous assembly can retain a disabled video over an enabled slot.
// Ordinary placement still treats the disabled row as a real timeline row.
// Persist the geometry of actual historical overlap pairs privately on an
// existing field delta (not a second edit, row, or semantic effect).
const QStringList &overlapGeometryKeys() {
    static const QStringList keys{"id", "assetId", "track", "startMs", "durationMs", "inMs",
                                  "sourceDurationMs", "speed", "videoLane", "videoLaneOrder", "disabled"};
    return keys;
}
QJsonObject overlapGeometry(const QJsonObject &row) {
    QJsonObject snapshot;
    for (const auto &key : overlapGeometryKeys()) snapshot.insert(key, row.value(key));
    return snapshot;
}
bool validOverlapGeometry(const QJsonObject &row) {
    constexpr qint64 maxTime = std::numeric_limits<qint32>::max();
    const auto at = row.value("startMs").toInteger(-1), duration = row.value("durationMs").toInteger(-1);
    return row == overlapGeometry(row) && row.value("track") == "video" &&
           !row.value("id").toString().isEmpty() && !row.value("assetId").toString().isEmpty() &&
           at >= 0 && duration > 0 && at <= maxTime && duration <= maxTime;
}
bool disabledOverlap(const QJsonObject &a, const QJsonObject &b) {
    return validOverlapGeometry(a) && validOverlapGeometry(b) &&
           a.value("id") != b.value("id") &&
           a.value("disabled").toBool() != b.value("disabled").toBool() &&
           a.value("videoLane").toString() == b.value("videoLane").toString() &&
           start(a) < end(b) && start(b) < end(a);
}
QString overlapPairKey(QString a, QString b) {
    if (a > b) std::swap(a, b);
    return QString::fromUtf8(QJsonDocument(QJsonArray{a,b}).toJson(QJsonDocument::Compact));
}
QHash<QString, QJsonObject> videoOverlapRows(const QJsonArray &rows) {
    QHash<QString, QJsonObject> result;
    for (const auto &v : rows) {
        const auto row = overlapGeometry(v.toObject());
        if (validOverlapGeometry(row)) result.insert(row.value("id").toString(), row);
    }
    return result;
}
QJsonArray overlapPair(const QJsonObject &a, const QJsonObject &b) {
    if (a.value("id").toString() < b.value("id").toString()) return QJsonArray{a,b};
    return QJsonArray{b,a};
}
constexpr qsizetype overlapComparisonBudget = 250000;
std::optional<QMap<QString, QJsonArray>> disabledOverlapPairs(const QHash<QString, QJsonObject> &geometry) {
    QMap<QString, QList<QJsonObject>> lanes;
    bool disabled = false;
    for (auto it = geometry.cbegin(); it != geometry.cend(); ++it) {
        lanes[it->value("videoLane").toString()].append(it.value());
        disabled |= it->value("disabled").toBool();
    }
    QMap<QString, QJsonArray> result;
    if (!disabled) return result;
    qsizetype comparisons = 0;
    for (auto &lane : lanes) {
        std::sort(lane.begin(), lane.end(), [](const auto &a, const auto &b){return start(a) < start(b);});
        for (qsizetype i = 0; i < lane.size(); ++i) {
            for (qsizetype j = i + 1; j < lane.size() && start(lane[j]) < end(lane[i]); ++j) {
                if (++comparisons > overlapComparisonBudget) return std::nullopt;
                const auto &a = lane[i], &b = lane[j];
                if (!disabledOverlap(a,b)) continue;
                result.insert(overlapPairKey(a.value("id").toString(), b.value("id").toString()), overlapPair(a,b));
                // Unusually dense malformed historic timelines must not
                // create an unbounded replay proof or partial authorization.
                if (result.size() > 128) return std::nullopt;
            }
        }
    }
    return result;
}
QString overlapDigest(const QJsonArray &pair) {
    return QString::fromLatin1(QCryptographicHash::hash(QJsonDocument(pair).toJson(QJsonDocument::Compact),
                                                      QCryptographicHash::Sha256).toHex());
}
void recordDisabledOverlapGeometry(QJsonArray &delta, const QJsonObject &before, const QJsonObject &after) {
    const auto a = before.value("clips").toArray(), b = after.value("clips").toArray();
    if (a == b || !std::any_of(delta.cbegin(),delta.cend(),[](const auto &v){const auto op=v.toObject();return op.value("space")=="clips"&&overlapGeometryKeys().contains(op.value("field").toString());})) return;
    const auto hasDisabled = [](const QJsonArray &rows) {return std::any_of(rows.cbegin(), rows.cend(), [](const auto &v){const auto r=v.toObject();return r.value("track")=="video"&&r.value("disabled").toBool();});};
    if ((!hasDisabled(a) && !hasDisabled(b)) || !uniqueOrder(entityOrder(a)) || !uniqueOrder(entityOrder(b))) return;
    const auto old = videoOverlapRows(a), next = videoOverlapRows(b);
    auto oldPairs = disabledOverlapPairs(old);
    const auto nextPairs = disabledOverlapPairs(next);
    if (!oldPairs || !nextPairs) return;
    auto pairs = std::move(*oldPairs);
    for (auto it = nextPairs->cbegin(); it != nextPairs->cend(); ++it) pairs.insert(it.key(),it.value());
    if (pairs.size() > 128) return;
    for (auto it = pairs.cbegin(); it != pairs.cend(); ++it) {
        const auto pair = it.value();
        const auto first = pair[0].toObject().value("id").toString(), second = pair[1].toObject().value("id").toString();
        if (!old.contains(first)||!old.contains(second)||!next.contains(first)||!next.contains(second)) continue;
        const auto from = overlapPair(old.value(first),old.value(second)), to = overlapPair(next.value(first),next.value(second));
        if (from == to) continue;
        // Stable row/source identity only; structural/retargeted changes use
        // the existing conservative collision policy instead.
        if (from[0].toObject().value("assetId") != to[0].toObject().value("assetId") ||
            from[1].toObject().value("assetId") != to[1].toObject().value("assetId")) continue;
        for (qsizetype i = 0; i < delta.size(); ++i) {
            auto op = delta.at(i).toObject();
            const auto id = op.value("id").toString(), field = op.value("field").toString();
            if (op.value("space") != "clips" || (id != first && id != second) || !overlapGeometryKeys().contains(field)) continue;
            auto evidence = op.value("replayOverlap").toArray();
            evidence.append(QJsonObject{{"version",1},{"before",from},{"after",to},
                                        {"beforeSha256",overlapDigest(from)},{"afterSha256",overlapDigest(to)}});
            op["replayOverlap"] = evidence;
            delta[i] = op;
            break;
        }
    }
}
struct ReplayOverlap {
    QJsonArray target;
};
QHash<QString, ReplayOverlap> exactReplayOverlaps(const QJsonObject &original, const QList<QJsonObject> &changes,
                                                const QString &oldKey, const QString &newKey) {
    QHash<QString, ReplayOverlap> proofs;
    if (!std::any_of(changes.cbegin(), changes.cend(), [](const auto &p){return p.contains("replayOverlap");})) return proofs;
    const auto rows = original.value("clips").toArray();
    if (!uniqueOrder(entityOrder(rows))) return proofs;
    const auto geometry = videoOverlapRows(rows);
    QSet<QString> seen;
    for (const auto &op : changes) {
        if (!op.contains("replayOverlap")) continue;
        if (op.value("space") != "clips" || !overlapGeometryKeys().contains(op.value("field").toString()) ||
            !op.value("replayOverlap").isArray() || op.value("replayOverlap").toArray().size() > 128) continue;
        for (const auto &e : op.value("replayOverlap").toArray()) {
            const auto proof = e.toObject();
            const auto from = proof.value(oldKey).toArray(), to = proof.value(newKey).toArray();
            if (proof.size() != 5 || proof.value("version") != 1 || from.size() != 2 || to.size() != 2 ||
                proof.value(oldKey+"Sha256") != overlapDigest(from) || proof.value(newKey+"Sha256") != overlapDigest(to)) continue;
            const auto t0 = to[0].toObject(), t1 = to[1].toObject(), f0 = from[0].toObject(), f1 = from[1].toObject();
            const auto id0 = t0.value("id").toString(), id1 = t1.value("id").toString();
            if (id0.isEmpty() || id1.isEmpty() || id0 >= id1) continue;
            const auto key = overlapPairKey(id0,id1);
            if (seen.contains(key)) {proofs.remove(key);continue;}
            seen.insert(key);
            const auto anchorId = op.value("id").toString(), anchorField = op.value("field").toString();
            if ((anchorId != id0 && anchorId != id1) || !disabledOverlap(t0,t1) || !validOverlapGeometry(f0) || !validOverlapGeometry(f1) ||
                f0.value("id") != id0 || f1.value("id") != id1 || f0.value("assetId") != t0.value("assetId") || f1.value("assetId") != t1.value("assetId") ||
                !geometry.contains(id0) || !geometry.contains(id1) || geometry.value(id0) != f0 || geometry.value(id1) != f1 ||
                ((anchorId==id0?f0:f1).value(anchorField) == (anchorId==id0?t0:t1).value(anchorField))) continue;
            // Every geometry difference must be exactly the same native
            // field transition in the journal, and every geometry action
            // for these rows must be represented. No fabricated, duplicated,
            // partial, structural or stale proof can bypass collision review.
            bool exact = true;
            for (int n = 0; n < 2 && exact; ++n) {
                const auto f = from[n].toObject(), t = to[n].toObject();
                const auto id = t.value("id").toString();
                QSet<QString> observed;
                for (const auto &p : changes) {
                    if (p.value("space") != "clips" || p.value("id") != id) continue;
                    const auto field = p.value("field").toString();
                    if (field.isEmpty()) {exact=false;break;}
                    if (!overlapGeometryKeys().contains(field)) continue;
                    if (observed.contains(field) || p.contains("subfield") || f.value(field) == t.value(field) ||
                        p.value(oldKey) != f.value(field) || p.value(newKey) != t.value(field)) {exact=false;break;}
                    observed.insert(field);
                }
                for (const auto &field : overlapGeometryKeys())
                    if ((f.value(field) != t.value(field)) != observed.contains(field)) exact=false;
            }
            if (exact) proofs.insert(key,{to});
        }
    }
    return proofs;
}
bool exactDisabledOverlapRestore(const QJsonObject &a, const QJsonObject &b,
                                const QHash<QString, ReplayOverlap> &proofs) {
    if (proofs.isEmpty() || a.value("disabled").toBool() == b.value("disabled").toBool()) return false;
    const auto proof = proofs.constFind(overlapPairKey(a.value("id").toString(), b.value("id").toString()));
    return proof != proofs.cend() && overlapPair(overlapGeometry(a),overlapGeometry(b)) == proof->target;
}
int preserveVideoRanges(QJsonObject &result, const QJsonObject &before,
                        const QHash<QString, ReplayOverlap> &proofs) {
    const QJsonArray original = before["clips"].toArray();
    QJsonArray clips = result["clips"].toArray();
    int skipped = 0;
    bool allowProofs = !proofs.isEmpty();
    qsizetype comparisons = 0;
    while (true) {
        QSet<QString> collisions;
        QSet<QString> lanes;
        for (const auto &value : clips) {
            const auto c = value.toObject();
            if (c["track"] == "video") lanes.insert(c["videoLane"].toString());
        }
        const auto collide = [&](const QJsonObject &a, const QJsonObject &b){
            collisions.insert(a.value("id").toString());
            collisions.insert(b.value("id").toString());
        };
        if (allowProofs) {
            for (const auto &lane : lanes) {
                const auto ordered = videos(clips, lane);
                for (qsizetype i = 0; i < ordered.size() && allowProofs; ++i) {
                    // A permitted disabled row must not hide a later
                    // enabled picture's independent collision.
                    for (qsizetype j = i + 1; j < ordered.size() && start(ordered[j]) < end(ordered[i]); ++j) {
                        if (++comparisons > overlapComparisonBudget) {allowProofs=false;break;}
                        if (!exactDisabledOverlapRestore(ordered[i], ordered[j], proofs)) collide(ordered[i],ordered[j]);
                    }
                }
                if (!allowProofs) break;
            }
        }
        if (!allowProofs) {
            // Legacy and normal edits retain the original O(n) adjacent
            // collision scan. If the all-pairs proof budget was exhausted,
            // discard every exemption and recalculate conservatively.
            collisions.clear();
            for (const auto &lane : lanes) {
                const auto ordered = videos(clips, lane);
                for (qsizetype i = 1; i < ordered.size(); ++i)
                    if (start(ordered[i]) < end(ordered[i-1])) collide(ordered[i-1],ordered[i]);
            }
        }
        bool changed = false;
        for (const auto &id : collisions) {
            int i = indexOf(clips, id), prior = indexOf(original, id);
            if (prior < 0) {
                clips.removeAt(i);
                ++skipped;
                changed = true;
                continue;
            }
            auto item = clips.at(i).toObject();
            const auto old = original.at(prior).toObject();
            for (const auto key : {"startMs", "durationMs", "inMs", "sourceDurationMs", "speed", "videoLane", "videoLaneOrder", "disabled"}) {
                // Accessing an absent key through QJsonValueRef materializes
                // an explicit null. Replay must retain the exact live data.
                if (item.value(key) == old.value(key)) continue;
                item.insert(key, old.value(key));
                ++skipped;
                changed = true;
            }
            clips[i] = item;
        }
        if (!changed)
            break;
    }
    result["clips"] = clips;
    return skipped;
}

// A field-only replay cannot reorder or rename entities. Build each index
// lazily (first duplicate wins, as in indexOf) and detach its Qt array once.
struct ReplayFieldTable {
    QJsonArray list;
    QHash<QString, int> firstIndex;
    int scanned = 0;
    bool loaded = false, changed = false;
    void load(QJsonArray values) {
        if (loaded)
            return;
        list = std::move(values);
        loaded = true;
    }
    int locate(const QString &wanted) {
        const auto known = firstIndex.constFind(wanted);
        if (known != firstIndex.cend())
            return known.value();
        // A short batch may only touch the first clip in a very large draft.
        // Grow the prefix on demand; each row is indexed at most once.
        while (scanned < list.size()) {
            const int i = scanned++;
            const auto id = list.at(i).toObject().value("id").toString();
            if (!firstIndex.contains(id))
                firstIndex.insert(id, i);
            if (id == wanted)
                return i;
        }
        return -1;
    }
};
bool indexableFieldBatch(const QList<QJsonObject> &changes) {
    // Avoid allocating an entire-project index to undo a single property.
    if (changes.size() < 32)
        return false;
    return std::all_of(changes.cbegin(), changes.cend(), [](const QJsonObject &p) {
        const auto space = p.value("space").toString(), field = p.value("field").toString();
        if (field.isEmpty())
            return false;
        if (space == "project")
            return field != "assets" && field != "clips";
        return (space == "assets" || space == "clips") && field != "id";
    });
}

} // namespace

QJsonArray Edit::diff(const QJsonObject &before, const QJsonObject &after) {
    QJsonArray result;
    fieldChanges(result, "project", {}, before, after);
    for (const QString &space : {QStringLiteral("assets"), QStringLiteral("clips")})
        for (auto value : entityChanges(space, before[space].toArray(), after[space].toArray()))
            result.append(value);
    recordDisabledOverlapGeometry(result, before, after);
    return result;
}
int Edit::replay(QJsonObject &doc, const QJsonArray &delta, bool reverse) {
    const QJsonObject original = doc;
    int conflicts = 0;
    const QString oldKey = reverse ? "after" : "before", newKey = reverse ? "before" : "after";
    QList<QJsonObject> changes, orderChanges;
    for (auto value : delta) {
        auto part = value.toObject();
        if (part.value("space") == "entityOrder") orderChanges.append(std::move(part));
        else changes.append(std::move(part));
    }
    if (reverse)
        std::reverse(changes.begin(), changes.end());
    QSet<QString> blockedOrderSpaces;
    const auto orders = orderChanges.isEmpty() ? QList<ReplayOrder>{} :
        prepareOrders(original, orderChanges, changes, reverse, blockedOrderSpaces);
    const bool indexed = orderChanges.isEmpty() && indexableFieldBatch(changes);
    auto priority = [&](const QJsonObject &p) {
        if (p.contains("field"))
            return 1;
        if (p["space"] == "assets")
            return p.contains(newKey) ? 0 : 4;
        return p.contains(newKey) ? 3 : 2;
    };
    // Restore referenced assets before clips; check for remaining references after clip removals.
    // All indexable patches have priority 1; input order is already stable.
    if (!indexed) {
        std::stable_sort(changes.begin(), changes.end(), [&](const auto &a, const auto &b) {
            const int left = priority(a), right = priority(b);
            if (left != right)
                return left < right;
            if (left == 0 || left == 3)
                return a["index"].toInt() < b["index"].toInt();
            return false;
        });
    }
    // Speed, source span and timeline duration encode one time mapping. If a
    // later trim changed that mapping, keep it intact during conditional undo.
    QSet<QString> retimed, blocked;
    const QSet<QString> timingFields{"speed", "sourceDurationMs", "durationMs", "inMs"};
    for (const auto &p : changes)
        if (p["space"] == "clips" && p["field"] == "speed")
            retimed.insert(p["id"].toString());
    ReplayFieldTable originalTimes, clipFields, assetFields;
    if (indexed && !retimed.isEmpty()) originalTimes.load(original["clips"].toArray());
    for (const auto &p : changes) {
        QString id = p["id"].toString(), field = p["field"].toString();
        if (p["space"] != "clips" || !retimed.contains(id) || !timingFields.contains(field))
            continue;
        const auto list = original["clips"].toArray();
        int index = indexed ? originalTimes.locate(id) : indexOf(list, id);
        if (index < 0)
            continue;
        auto value = list[index].toObject().value(field);
        if (value != p.value(oldKey) && value != p.value(newKey))
            blocked.insert(id);
    }
    for (const auto &p : changes) {
        QString space = p["space"].toString(), id = p["id"].toString(), key = p["field"].toString();
        QJsonValue expected = p.value(oldKey), replacement = p.value(newKey);
        if (blockedOrderSpaces.contains(space) || (space == "project" && blockedOrderSpaces.contains(key))) {
            ++conflicts;
            continue;
        }
        if (space == "clips" && blockedOrderSpaces.contains(QStringLiteral("assets"))) {
            const auto asset = key == "assetId" ? replacement.toString() :
                key.isEmpty() ? replacement.toObject().value("assetId").toString() : QString();
            // A corrupt/duplicate ordered asset table cannot prove an
            // identity for a restored or reassigned clip reference.
            if (!uniqueAssetReference(doc, asset)) {
                ++conflicts;
                continue;
            }
        }
        if (space == "clips" && blocked.contains(id) && timingFields.contains(key)) {
            ++conflicts;
            continue;
        }
        if (space == "project") {
            if (key.isEmpty()) {
                ++conflicts;
                continue;
            }
            if (doc.value(key) == replacement)
                continue;
            if (doc.value(key) != expected) {
                ++conflicts;
                continue;
            }
            doc.insert(key, replacement);
            continue;
        }
        if (space != "clips" && space != "assets") {
            ++conflicts;
            continue;
        }
        ReplayFieldTable *table = indexed ? (space == "clips" ? &clipFields : &assetFields) : nullptr;
        QJsonArray single;
        if (table) {
            if (!table->loaded) table->load(doc[space].toArray());
        } else {
            single = doc[space].toArray();
        }
        QJsonArray &list = table ? table->list : single;
        int i = table ? table->locate(id) : indexOf(list, id);
        if (!key.isEmpty()) {
            if (i < 0) {
                ++conflicts;
                continue;
            }
            QJsonObject item = list.at(i).toObject();
            QString subfield = p["subfield"].toString();
            auto nested = item.value(key).toObject();
            auto current = subfield.isEmpty() ? item.value(key) : nested.value(subfield);
            if (current == replacement)
                continue;
            if (current != expected) {
                ++conflicts;
                continue;
            }
            if (subfield.isEmpty())
                item.insert(key, replacement);
            else {
                nested.insert(subfield, replacement);
                if (nested.isEmpty())
                    item.remove(key);
                else
                    item[key] = nested;
            }
            list[i] = item;
        } else {
            const QJsonValue current = i >= 0 ? list.at(i) : QJsonValue(QJsonValue::Undefined);
            if (current == replacement)
                continue;
            if (current != expected) {
                ++conflicts;
                continue;
            }
            if (replacement.isUndefined()) {
                if (space == "assets" && referenced(doc, id)) {
                    ++conflicts;
                    continue;
                }
                list.removeAt(i);
            } else {
                QString assetId = replacement.toObject()["assetId"].toString();
                if (space == "clips" && !assetId.isEmpty() && indexOf(doc["assets"].toArray(), assetId) < 0) {
                    ++conflicts;
                    continue;
                }
                list.insert(std::clamp(p["index"].toInt(), 0, int(list.size())), replacement);
            }
        }
        if (table) table->changed = true;
        else doc[space] = list;
    }
    if (clipFields.changed) doc["clips"] = clipFields.list;
    if (assetFields.changed) doc["assets"] = assetFields.list;
    if (!blockedOrderSpaces.contains(QStringLiteral("clips")))
        conflicts += preserveVideoRanges(doc, original, exactReplayOverlaps(original, changes, oldKey, newKey));
    conflicts += replayOrders(doc, orders, blockedOrderSpaces);
    // When a versioned ordered namespace is malformed, don't infer derived
    // frame-rate state by reading or materializing its unknown contents.
    if (blockedOrderSpaces.isEmpty()) updateFrameRate(doc);
    return conflicts;
}

void Edit::insertCopiedClip(QJsonObject &doc, QJsonObject clip, qint64 at) {
    auto clips = doc["clips"].toArray();
    place(clips, clip, at);
    doc["clips"] = clips;
}
