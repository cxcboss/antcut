#pragma once

#include "common.h"
#include "core/edits.h"
#include <QRegularExpression>
#include <QFileInfo>
#include <QFile>
#include <QTemporaryDir>
#include <memory>

namespace ChatStyleLearning {

inline bool voiceOnly(const QString &prompt) {
    static const QRegularExpression requested(R"((?:只|仅|单独|专门)(?:想|要|需要)?(?:学习|学|提取|克隆|复制|模仿)?[^，。；,;]{0,14}(?:音色|声音|说话人)|(?:学习|提取|克隆|复制)(?:这个|这段|参考|样片|视频|的){0,4}(?:音色|声音|说话人))");
    if (!requested.match(prompt).hasMatch()) return false;
    auto included = prompt;
    included.remove(QRegularExpression("(?:不要|不用|不需要|不学|不提取)(?:学习|提取)?(?:文案|字幕|节奏|语速|画面|风格)"));
    return !included.contains(QRegularExpression("文案|写法|文风|字幕|节奏|语速|停顿|构图|运镜|剪辑风格"));
}

inline QString cloudId(const QJsonObject &message) {
    const auto id = message["connectionId"].toString();
    return id == "local" ? QString{} : id;
}

struct Reference {
    QStringList paths;
    QJsonObject ranges;
    QJsonObject evidence;
    std::shared_ptr<QTemporaryDir> textDirectory;
    bool needsVision = false;
};

inline Reference projectReference(const QJsonObject &document, const QJsonObject &style, bool voiceOnly = false) {
    Reference ref;
    for (const auto key : {"editNotes", "pace", "writing", "learnedWritingExample", "learnedSummary", "captionStyle"})
        if (style.contains(key)) ref.evidence.insert(key, style[key]);
    auto sources = Edit::videoSourceRanges(document);
    if (voiceOnly) {
        sources = {};
        for (const auto &entry : document["clips"].toArray()) {
            const auto clip = entry.toObject();
            const auto lane = clip["track"].toString();
            if ((lane != "voice" && lane != "audio" && lane != "video") || clip["disabled"].toBool()
                || clip["audioDetached"].toBool() || clip["volume"].toDouble(1) <= 0) continue;
            const auto start = clip["inMs"].toInteger();
            const auto length = clip["sourceDurationMs"].toInteger(qRound64(clip["durationMs"].toInteger() * clip["speed"].toDouble(1)));
            if (length <= 0) continue;
            const auto id = clip["assetId"].toString();
            auto ranges = sources[id].toArray();
            ranges.append(QJsonObject{{"startMs", start}, {"endMs", start + length}});
            sources[id] = ranges;
        }
    }
    for (const auto &entry : document["assets"].toArray()) {
        const auto asset = entry.toObject();
        const auto used = sources[asset["id"].toString()].toArray();
        if (used.isEmpty() || (asset["kind"] != "video" && !(voiceOnly && asset["kind"] == "audio"))
            || (voiceOnly && !asset["hasAudio"].toBool(true))) continue;
        const QFileInfo file(asset["path"].toString());
        const auto path = file.canonicalFilePath();
        if (!file.isFile() || path.isEmpty() || (ref.paths.size() >= 6 && !ref.ranges.contains(path))) continue;
        auto ranges = ref.ranges[path].toArray();
        for (const auto &value : used) {
            if (ranges.size() >= 12) break;
            auto range = value.toObject();
            const auto end = range["endMs"].toInteger();
            range["endMs"] = qMin(end, asset["durationMs"].toInteger(end));
            if (range["endMs"].toInteger() > range["startMs"].toInteger()) ranges.append(range);
        }
        if (!ranges.isEmpty()) {
            if (!ref.ranges.contains(path)) ref.paths.append(path);
            ref.ranges[path] = ranges;
        }
    }
    ref.needsVision = !ref.paths.isEmpty();
    if (ref.paths.isEmpty()) {
        require(!voiceOnly, "当前时间线没有可用的参考原声，请加入带人声的片段");
        QStringList lines;
        for (const auto key : {"learnedWritingExample", "editNotes", "pace", "learnedSummary"}) {
            const auto line = ref.evidence[key].toString().trimmed();
            if (!line.isEmpty()) lines << line;
        }
        require(!lines.isEmpty(), "当前时间线没有可供云端学习的视频、文案或编辑记录");
        ref.textDirectory = std::make_shared<QTemporaryDir>();
        require(ref.textDirectory->isValid(), "无法准备时间线参考文案");
        QFile text(ref.textDirectory->filePath("时间线编辑记录.txt"));
        const auto bytes = lines.join('\n').left(16000).toUtf8();
        require(text.open(QIODevice::WriteOnly) && text.write(bytes) == bytes.size() && text.flush(), "无法准备时间线参考文案");
        ref.paths.append(text.fileName());
    }
    return ref;
}

} // namespace ChatStyleLearning
