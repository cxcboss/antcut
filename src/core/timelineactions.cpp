#include "edits.h"
#include "store.h"
#include "common.h"
#include <cmath>

namespace {
void shiftFollowing(QJsonArray &clips, qint64 from, qint64 delta, const QString &except) {
    for (int index = 0; index < clips.size(); ++index) {
        auto other = clips.at(index).toObject();
        if (other["track"] == "video" && other["id"] != except && other["startMs"].toInteger() >= from) {
            other["startMs"] = other["startMs"].toInteger() + delta;
            clips[index] = other;
        }
    }
}
}

QString Edit::applyTimelineAction(QJsonObject &doc, const QString &type, const QJsonObject &args) {
    if (type == "setWorkRange") {
        if (args.isEmpty() || args["clear"].toBool()) {
            doc.remove("workRange");
        } else {
            auto range = doc["workRange"].toObject();
            const auto duration = endOf(doc["clips"].toArray());
            for (const auto key : {"inMs", "outMs"})
                if (args.contains(key)) {
                    const auto value = args[key].toInteger(-1);
                    require(value >= 0 && value <= duration, "选区超出时间线");
                    range[key] = value;
                }
            if (range.contains("inMs") && range.contains("outMs") && range["inMs"].toInteger() >= range["outMs"].toInteger()) {
                if (args.contains("inMs") && !args.contains("outMs"))
                    range.remove("outMs");
                else if (args.contains("outMs") && !args.contains("inMs"))
                    range.remove("inMs");
                else
                    require(false, "出点必须晚于入点");
            }
            doc["workRange"] = range;
        }
        return QStringLiteral("设置时间线选区");
    }
    if (type == "addMarker") {
        const auto at = args["atMs"].toInteger(-1);
        require(at >= 0 && at <= endOf(doc["clips"].toArray()), "标记位置在时间线范围之外");
        auto markers = doc["markers"].toArray();
        for (auto m : markers)
            if (m.toObject()["atMs"] == at)
                return QStringLiteral("添加标记");
        markers.append(QJsonObject{{"id", newId()}, {"atMs", at}});
        doc["markers"] = markers;
        return QStringLiteral("添加标记");
    }
    auto clips = doc["clips"].toArray();
    if (type == "splitAll") {
        const auto at = args["atMs"].toInteger(-1);
        bool split = false;
        for (auto v : clips) {
            auto c = v.toObject();
            const auto start = c["startMs"].toInteger();
            if (start < at && at < start + c["durationMs"].toInteger()) {
                Edit::apply(doc, "split", {{"clipId", c["id"]}, {"atMs", at}});
                split = true;
            }
        }
        require(split, "请将播放头移到片段内部");
        return QStringLiteral("批量分割");
    }
    if (type == "pasteClip") {
        auto clip = args["clip"].toObject();
        require(!clip.isEmpty(), "剪贴板没有片段");
        if (!clip["assetId"].toString().isEmpty()) {
            const auto asset = args["asset"].toObject();
            require(!asset.isEmpty(), "剪贴板的原始素材不可用");
            Edit::apply(doc, "importAssets", {{"assets", QJsonArray{asset}}, {"append", false}});
            const auto path = QFileInfo(asset["path"].toString()).absoluteFilePath();
            for (auto item : doc["assets"].toArray()) {
                const auto a = item.toObject();
                if (QFileInfo(a["path"].toString()).absoluteFilePath() == path) {
                    clip["assetId"] = a["id"];
                    break;
                }
            }
        }
        clip = without(clip, {"pairId", "generatedState", "generatedCaption"});
        clip["id"] = args["newId"].toString();
        Edit::insertCopiedClip(doc, clip, args["atMs"].toInteger());
        return QStringLiteral("粘贴片段");
    }
    if (type == "applyCaptionStyle") {
        const auto index = indexOfId(clips, args["clipId"].toString());
        require(index >= 0 && clips.at(index).toObject()["track"] == "subtitle", "请先选择字幕片段");
        const auto source = clips.at(index).toObject();
        for (qsizetype i = 0; i < clips.size(); ++i) {
            auto caption = clips.at(i).toObject();
            if (i == index || caption["track"] != "subtitle") continue;
            for (const auto key : captionAppearanceKeys)
                caption.insert(key, source.value(key));
            clips[i] = caption;
        }
        doc["clips"] = clips;
        return QStringLiteral("应用到全部字幕");
    }
    if (type != "trimLeft" && type != "trimRight" && type != "pasteAttributes" && type != "setClipEnabled" &&
        !(type == "remove" && args["ripple"].toBool()))
        return {};
    const auto id = args["clipId"].toString();
    const auto index = indexOfId(clips, id);
    require(index >= 0, "请先选择时间线片段");
    auto clip = clips.at(index).toObject();
    const auto start = clip["startMs"].toInteger(), length = clip["durationMs"].toInteger(), end = start + length;
    const bool ripple = args["ripple"].toBool() && clip["track"] == "video";
    QString label;
    if (type == "pasteAttributes") {
        const auto source = args["source"].toObject();
        require(source["track"] == clip["track"], "请在同类型的片段之间粘贴属性");
        // Timing and paired-caption identities always belong to the destination clip.
        for (const char *key : {"look", "preset", "brightness", "contrast", "saturation", "scaleX", "scaleY",
                                "positionX", "positionY", "rotation", "flipX", "opacity", "volume", "volumeDb",
                                "temperature", "tint", "highlights", "shadows", "whites", "blacks", "sharpness",
                                "vignette", "adjustments", "audioTimbre", "audioEffects", "fadeInMs", "fadeOutMs", "audioFadeInMs", "audioFadeOutMs"}) {
            if (source.contains(key))
                clip[key] = source[key];
            else
                clip.remove(key);
        }
        if (clip["track"] == "subtitle")
            for (const auto key : captionAppearanceKeys)
                clip.insert(key, source.value(key));
        for (const auto &pair : {qMakePair("fadeInMs", "fadeOutMs"), qMakePair("audioFadeInMs", "audioFadeOutMs")}) {
            auto fi = qMin(length, clip[pair.first].toInteger());
            if (clip.contains(pair.first)) clip[pair.first] = fi;
            if (clip.contains(pair.second)) clip[pair.second] = qMin(length - fi, clip[pair.second].toInteger());
        }
        clips[index] = clip;
        label = "粘贴属性";
    } else if (type == "setClipEnabled") {
        require(args["enabled"].isBool(), "需要片段启用状态");
        clip["disabled"] = !args["enabled"].toBool();
        clips[index] = clip;
        label = args["enabled"].toBool() ? "启用片段" : "停用片段";
    } else if (type == "remove") {
        clips.removeAt(index);
        if (ripple) shiftFollowing(clips, end, -length, id);
        label = "删除片段";
    } else {
        const auto at = args["atMs"].toInteger(-1);
        require(start < at && at < end, "请将播放头移到选中片段内部");
        const bool left = type == "trimLeft";
        const auto newLength = left ? end - at : at - start;
        const double ratio = clip.contains("sourceDurationMs") && length > 0
                                 ? double(clip["sourceDurationMs"].toInteger()) / length
                                 : clip["speed"].toDouble(1);
        const auto in = clip["inMs"].toInteger() + (left ? qRound64((at - start) * ratio) : 0);
        Edit::apply(doc, "trim", {{"clipId", id}, {"inMs", in}, {"durationMs", newLength}});
        clips = doc["clips"].toArray();
        if (left && !ripple) {
            const auto i = indexOfId(clips, id);
            auto trimmed = clips.at(i).toObject();
            trimmed["startMs"] = at;
            clips[i] = trimmed;
        }
        if (ripple) shiftFollowing(clips, end, newLength - length, id);
        label = left ? "向左裁剪" : "向右裁剪";
    }
    doc["clips"] = clips;
    return label;
}
