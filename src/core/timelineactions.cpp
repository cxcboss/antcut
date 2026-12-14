#include "edits.h"
#include "timelinegapguard.h"
#include "analysisinput.h"
#include "exportselection.h"
#include "store.h"
#include "common.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>
#include <QSet>

namespace {
void shiftFollowing(QJsonArray &clips, qint64 from, qint64 delta, const QJsonObject &clip) {
    for (int index = 0; index < clips.size(); ++index) {
        auto other = clips.at(index).toObject();
        // Read-only lookup: optional primary lane absent must not become a
        // persisted null merely because an authorized suffix start moved.
        if (other.value("track") == "video" && other.value("id") != clip.value("id") &&
            other.value("videoLane").toString() == clip.value("videoLane").toString() && other.value("startMs").toInteger() >= from) {
            other["startMs"] = other.value("startMs").toInteger() + delta;
            clips[index] = other;
        }
    }
}

bool overlapsCaption(qint64 from, qint64 to, const QJsonObject &caption) {
    const auto start = caption["startMs"].toInteger();
    const auto end = start + caption["durationMs"].toInteger();
    return qMin(to, end) - qMax(from, start) >= qMax<qint64>(1, qMin(to - from, end - start) / 2);
}

void insertTranscription(QJsonObject &doc, const QJsonObject &args) {
    const auto id = args["clipId"].toString();
    const auto source = Edit::transcriptionSource(doc, id);
    require(source == args["source"].toObject(), "片段的源区间已变化，请重新生成字幕");
    const auto original = doc["clips"].toArray();
    const auto start = original.at(indexOfId(original, id)).toObject()["startMs"].toInteger();
    const auto sourceLength = source["sourceDurationMs"].toInteger();
    const auto timelineLength = source["durationMs"].toInteger();
    const auto cues = args["cues"].toArray();
    require(!cues.isEmpty(), "片段内没有识别到语音");

    QJsonArray clips, editedCaptions;
    for (const auto &value : original) {
        const auto caption = value.toObject();
        if (caption["track"] == "subtitle" && caption["transcribedFrom"] == id) {
            const auto snapshot = caption["transcriptionOriginal"].toObject();
            if (!snapshot.isEmpty() && without(snapshot, {"sourceEvidence"}) == without(caption, {"id", "transcriptionOriginal"})) continue;
            editedCaptions.append(caption);
        }
        clips.append(value);
    }

    const auto signature = analysisFileSignature(source["path"].toString());
    qint64 last = 0;
    for (const auto &value : cues) {
        const auto cue = value.toObject();
        const auto first = cue["fromMs"].toInteger(-1);
        const auto end = cue["toMs"].toInteger(-1);
        require(first >= 0 && end > first && end <= sourceLength, "识别返回了无效的字幕时间码");
        const auto from = qMax(last, qRound64(double(first) * timelineLength / sourceLength));
        const auto to = qRound64(double(end) * timelineLength / sourceLength);
        if (from >= to) continue;
        last = to;

        bool hasEditedCaption = false;
        for (const auto &entry : editedCaptions) {
            const auto caption = entry.toObject();
            if (overlapsCaption(start + from, start + to, caption) ||
                overlapsCaption(start + from, start + to, caption["transcriptionOriginal"].toObject())) {
                hasEditedCaption = true;
                break;
            }
        }
        if (hasEditedCaption) continue;

        QJsonObject captionDoc;
        Edit::apply(captionDoc, "subtitle", {{"text", cue["text"]}, {"startMs", start + from}, {"durationMs", to - from}});
        auto caption = captionDoc["clips"].toArray().first().toObject();
        caption["transcribedFrom"] = id;
        auto baseline = without(caption, {"id"});
        if (!signature.isEmpty()) {
            const auto origin = source["inMs"].toInteger();
            baseline["sourceEvidence"] = QJsonObject{{"assetId", source["assetId"]}, {"signature", signature},
                {"startMs", origin + first}, {"endMs", origin + end}, {"text", cue["text"]}};
        }
        caption["transcriptionOriginal"] = baseline;
        clips.append(caption);
    }
    doc["clips"] = clips;
}
}

QJsonObject Edit::transcriptionSource(const QJsonObject &doc, const QString &clipId) {
    require(!doc.isEmpty() && doc["trashedAt"].toString().isEmpty(), "草稿已移除");
    const auto clips = doc["clips"].toArray();
    const auto index = indexOfId(clips, clipId);
    require(index >= 0 && !clipId.isEmpty(), "找不到要生成字幕的片段");
    const auto clip = clips.at(index).toObject();
    const auto track = clip["track"].toString();
    require(track == "video" || track == "audio" || track == "voice", "请先选择视频或音频片段");
    require(!clip["disabled"].toBool(), "请先启用此片段");
    require(track != "video" || !clip["audioDetached"].toBool(), "原声已分离，请在对应音频片段上生成字幕");
    const auto assetId = clip["assetId"].toString();
    const auto assets = doc["assets"].toArray();
    const auto assetIndex = indexOfId(assets, assetId);
    require(assetIndex >= 0 && !assetId.isEmpty(), "找不到片段原始素材");
    const auto asset = assets.at(assetIndex).toObject();
    require(asset["kind"] != "image" && asset["hasAudio"].toBool(true), "片段没有音轨");
    const auto duration = clip["durationMs"].toInteger();
    const auto in = clip["inMs"].toInteger();
    const auto sourceDuration = clip["sourceDurationMs"].toInteger(qRound64(duration * clip["speed"].toDouble(1)));
    require(duration > 0 && in >= 0 && sourceDuration > 0 && sourceDuration <= std::numeric_limits<qint32>::max(),
            "片段源区间无效");
    return {{"assetId", assetId}, {"path", asset["path"]}, {"audioStream", asset["audioStream"]}, {"track", track}, {"inMs", in},
            {"durationMs", duration}, {"sourceDurationMs", sourceDuration}};
}

QString Edit::applyTimelineAction(QJsonObject &doc, const QString &type, const QJsonObject &args) {
    if (type == "removeClips") {
        const auto ids = args["clipIds"].toArray();
        require(!ids.isEmpty(), "请先选择时间线片段");
        const auto clips = doc["clips"].toArray();
        QSet<QString> seen;
        QList<QJsonObject> selected;
        for (const auto &value : ids) {
            const auto id = value.toString();
            const auto index = indexOfId(clips, id);
            require(!id.isEmpty() && index >= 0 && !seen.contains(id), "选区包含无效或重复的片段");
            selected.append(clips.at(index).toObject());
            seen.insert(id);
        }
        std::stable_sort(selected.begin(), selected.end(), [](const auto &a, const auto &b) {
            return a["startMs"].toInteger() > b["startMs"].toInteger();
        });
        auto updated = doc;
        for (const auto &clip : std::as_const(selected)) {
            const QJsonObject remove{{"clipId", clip["id"]}, {"ripple", args["ripple"]}};
            if (Edit::applyTimelineAction(updated, "remove", remove).isEmpty()) Edit::apply(updated, "remove", remove);
        }
        doc = updated;
        return QStringLiteral("删除 %1 个片段").arg(selected.size());
    }
    if (type == "batchClipProperties") {
        const auto command = args["command"].toString();
        static const QSet<QString> properties{"setTransform", "setAdjustments", "setLook", "framePicture",
            "setFade", "volume", "setAudioFade", "setAudioEffects", "setSpeed", "subtitle", "setSticker",
            "setClipEnabled", "clipDuration", "visualProperty", "trim"};
        require(properties.contains(command), "此属性不支持批量修改");
        const auto edits = args["edits"].toArray();
        require(!edits.isEmpty(), "请先选择片段");
        auto updated = doc;
        QSet<QString> seen;
        QString label;
        for (const auto &entry : edits) {
            auto fields = entry.toObject();
            const auto id = fields["clipId"].toString();
            const auto clips = updated["clips"].toArray();
            const auto index = indexOfId(clips, id);
            require(!id.isEmpty() && index >= 0 && !seen.contains(id), "选区包含无效或重复的片段");
            seen.insert(id);
            const auto clip = clips.at(index).toObject();
            const auto track = clip["track"].toString();
            auto action = command;
            if (action == "visualProperty") {
                require(track == "video" || track == "subtitle" || track == "sticker", "请选择画面、字幕或贴纸片段");
                action = track == "video" ? "setTransform" : track == "subtitle" ? "subtitle" : "setSticker";
            }
            if (action == "clipDuration") {
                action = track == "subtitle" ? "subtitle" : track == "sticker" ? "setSticker" : "trim";
            }
            if (action == "volume" || action == "setAudioFade" || action == "setAudioEffects") {
                require(track == "audio" || track == "voice" || track == "video", "请选择带声音的片段");
                const auto assets = updated["assets"].toArray();
                const auto source = indexOfId(assets, clip["assetId"].toString());
                require(source >= 0, "找不到片段原始素材");
                const auto asset = assets.at(source).toObject();
                const bool audio = asset.contains("hasAudio") ? asset["hasAudio"].toBool()
                    : asset.contains("audio") ? asset["audio"].toBool()
                    : !asset["waveform"].isArray() || !asset["waveform"].toArray().isEmpty();
                require(!clip["audioDetached"].toBool() && asset["kind"] != "image" &&
                        (track != "video" || audio), "请选择带声音的片段");
            }
            if (action == "setFade") require(track == "video", "请选择画面片段");
            if (action == "setClipEnabled") label = Edit::applyTimelineAction(updated, action, fields);
            else label = Edit::apply(updated, action, fields);
        }
        doc = updated;
        return edits.size() == 1 ? label : QStringLiteral("批量%1（%2 个片段）")
            .arg(command == "clipDuration" ? QStringLiteral("设置时长") :
                 command == "visualProperty" ? QStringLiteral("设置画面属性") : label).arg(edits.size());
    }
    if (type == "applyAudioMix") {
        auto clips = doc["clips"].toArray();
        for (const auto &entry : args["changes"].toArray()) {
            const auto item = entry.toObject();
            const auto index = indexOfId(clips, item["clipId"].toString());
            require(index >= 0, "混音时片段已变更");
            auto clip = clips.at(index).toObject();
            require(QStringList{"video", "audio", "voice"}.contains(clip["track"].toString()), "此片段不含音轨");
            clip["mixDb"] = std::clamp(item["mixDb"].toDouble(), -24., 8.);
            clip["mixEnvelope"] = item["mixEnvelope"].toArray();
            clip["mixMeasures"] = item["mixMeasures"].toObject();
            clips[index] = clip;
        }
        doc["clips"] = clips;
        return QStringLiteral("平衡全片音量");
    }
    if (type == "applyPictureMatch") {
        auto updated = doc;
        for (const auto &entry : args["changes"].toArray()) {
            const auto change = entry.toObject();
            const auto action = change["type"].toString();
            require(action == "setAdjustments" || action == "framePicture", "画面匹配操作无效");
            Edit::apply(updated, action, change);
        }
        doc = updated;
        return QStringLiteral("统一主轨画面");
    }
    if (type == "alignBeatCuts") return alignBeatCuts(doc, args);
    if (type == "cleanSpeechRanges") return cleanSpeechRanges(doc, args);
    if (type == "addExportSegment" || type == "removeExportSegment" || type == "clearExportSegments") {
        auto segments = doc["exportSegments"].toArray();
        if (type == "addExportSegment") {
            auto segment = ExportSelection::range(doc, args);
            for (const auto &entry : segments) {
                const auto existing = entry.toObject();
                if (existing["inMs"] == segment["inMs"] && existing["outMs"] == segment["outMs"])
                    return QStringLiteral("加入导出片段");
            }
            segment["id"] = newId();
            segments.append(segment);
        } else if (type == "removeExportSegment") {
            const auto index = indexOfId(segments, args["segmentId"].toString());
            if (index >= 0) segments.removeAt(index);
        } else {
            segments = {};
        }
        if (segments.isEmpty()) doc.remove("exportSegments");
        else doc["exportSegments"] = segments;
        return type == "addExportSegment" ? QStringLiteral("加入导出片段") : QStringLiteral("移除导出片段");
    }
    if (type == "transcribeTimelineCaptions") {
        auto updated = doc;
        for (const auto &part : args["parts"].toArray())
            insertTranscription(updated, part.toObject());
        doc = updated;
        return QStringLiteral("一键生成字幕");
    }
    if (type == "transcribeCaptions") {
        insertTranscription(doc, args);
        return QStringLiteral("生成字幕");
    }
    if (type == "setTrackEnabled") {
        auto clips = doc["clips"].toArray();
        const auto track = args["track"].toString();
        const auto lane = args["videoLane"].toString();
        require(QStringList{"video", "audio", "voice", "subtitle", "sticker"}.contains(track) &&
                args["enabled"].isBool(), "无效的轨道启用状态");
        for (int index = 0; index < clips.size(); ++index) {
            auto clip = clips.at(index).toObject();
            if (clip.value("track") != track || clip.value("videoLane").toString() != lane) continue;
            clip["disabled"] = !args["enabled"].toBool();
            clips[index] = clip;
        }
        doc["clips"] = clips;
        return args["enabled"].toBool() ? QStringLiteral("显示轨道") : QStringLiteral("隐藏轨道");
    }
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
        clip = without(clip, {"pairId", "generatedState", "generatedCaption", "transcribedFrom", "transcriptionOriginal"});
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
    if (type == "closeVideoGaps") {
        // Check before videoTimelineRanges computes any signed endpoints.
        for (const auto &value : std::as_const(clips)) {
            const auto clip = value.toObject();
            TimelineGap::checkedEnd(clip["startMs"].toInteger(), clip["durationMs"].toInteger());
        }
        const auto video = videoTimelineRanges(doc);
        const TimelineGap::Map gaps(video);
        if (gaps.empty() || video.isEmpty()) return QStringLiteral("检查画面连续性");
        require(doc["workRange"].toObject().isEmpty() && doc["exportSegments"].toArray().isEmpty() &&
                    doc["markers"].toArray().isEmpty(), "时间线有标记或指定导出区间，保留了原位置，请核对空白段");
        const auto videoEnd = gaps.at(video.last().second, video.last().second).compacted;
        // Preserve QJsonValue equality: missing/null, numbers, arrays and
        // objects used by older files must not collapse to an empty string.
        QHash<QPair<QJsonValue,QJsonValue>, uint64_t> lanes;
        std::vector<TimelineGap::Row> rows;
        rows.reserve(size_t(clips.size()));
        for (qsizetype i = 0; i < clips.size(); ++i) {
            auto clip = clips.at(i).toObject();
            const auto from = clip["startMs"].toInteger();
            const auto duration = clip["durationMs"].toInteger();
            const auto to = from + duration; // preflight above
            const auto pos = gaps.at(from, to);
            auto newStart = pos.compacted;
            // v0.8.8 materializes null optional keys on this short-circuited
            // path. Keep its serialized draft byte-for-byte for readable input.
            if (pos.intersects && !clip["disabled"].toBool() && clip["track"] != "video") {
                require(pos.startsInGap && to <= videoEnd, "有声音或字幕横跨空白段，收拢会改变已有内容的同步，请核对空白段");
                newStart = from;
            }
            const auto track = clip.value("track");
            if (!clip.value("disabled").toBool() && track != "video") {
                TimelineGap::checkedEnd(newStart, duration);
                const auto key = qMakePair(track, clip.value("videoLane"));
                auto it = lanes.constFind(key);
                const auto group = it != lanes.cend() ? it.value() : uint64_t(lanes.size());
                if (it == lanes.cend()) lanes.insert(key, group);
                rows.push_back({group, from, newStart, duration});
            }
            clip["startMs"] = newStart;
            clips[i] = clip;
        }
        require(!TimelineGap::newOverlap(rows), "收拢会让同一轨道上的片段重叠，请核对空白段");
        doc["clips"] = clips;
        return QStringLiteral("收拢无画面空白");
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
        if (ripple) shiftFollowing(clips, end, -length, clip);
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
        if (ripple) shiftFollowing(clips, end, newLength - length, clip);
        label = left ? "向左裁剪" : "向右裁剪";
    }
    doc["clips"] = clips;
    return label;
}
