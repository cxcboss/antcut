#include "editplan.h"
#include "common.h"
#include "core/edits.h"
#include "core/transitions.h"
#include <algorithm>

namespace EditPlan {
namespace {
bool keepsTiming(const QString &intent) {
    return containsAny(intent, {"保留黑场", "保留黑屏", "保留空白", "留出空白", "保留间距", "保持时间线",
                                "保持摆放位置", "不改变位置", "不移动", "不要移动", "只加转场", "只加音乐"});
}
} // namespace

bool requestsMusic(const QString &intent) {
    static const QRegularExpression action(QStringLiteral(
        R"((?:配乐|(?:加|配|选|用|找|挑|铺|补)[^。；，、\n]{0,18}(?:音乐|背景音|BGM)|音乐库[^。；，\n]{0,12}(?:添加|选|找)))"),
        QRegularExpression::CaseInsensitiveOption);
    for (const auto &clause : intent.split(QRegularExpression(QStringLiteral("[，,；;。！？\\n]")), Qt::SkipEmptyParts)) {
        if (!containsAny(clause, {"不要", "不用", "不加", "别加", "去掉", "删除", "移除", "音量", "静音", "没有找到", "如果没有"}) &&
            action.match(clause).hasMatch()) return true;
    }
    return false;
}
bool requestsTransition(const QString &intent) {
    for (const auto &clause : intent.split(QRegularExpression(QStringLiteral("[，,；;。！？\\n]")), Qt::SkipEmptyParts)) {
        if (containsAny(clause, {"不要转场", "不加转场", "不要加转场", "不用转场", "移除", "删除", "去掉",
                                 "转场音效", "转场声音", "有哪些", "查看", "打开", "怎么", "如何"})) continue;
        if (clause.contains("转场") && containsAny(clause, {"加", "放", "设计", "用", "做", "配", "合适", "合理", "片", "剪"}))
            return true;
        if (clause.trimmed() == "还有转场啊") return true;
    }
    return false;
}
namespace {
bool hasCommand(const QJsonArray &commands, const QString &type) {
    return std::any_of(commands.begin(), commands.end(), [&](const auto &value) { return value.toObject()["type"] == type; });
}
}

bool montage(const QString &intent) {
    if (keepsTiming(intent) || containsAny(intent, {"不用剪", "不要剪", "不要裁剪", "别动视频", "保留原样"})) return false;
    if (containsAny(intent, {"精彩片段", "精彩的片段", "精剪", "剪成片", "剪成短片", "剪辑成片",
                             "剪出一个适合", "重新剪", "重剪"})) return true;
    static const QRegularExpression format(QStringLiteral(
        R"((?:剪成|剪得像|剪得有|剪出|剪一[条段部个]|做成|做一[条段部个]|建一个)[^。！？；\n]{0,36}(?:vlog|探店|日记|短片|成片|混剪|集锦|预告|开箱|教程|口播视频))"),
        QRegularExpression::CaseInsensitiveOption);
    return format.match(intent).hasMatch();
}

QPair<qint64, qint64> durationGoal(const QString &intent) {
    if (keepsTiming(intent)) return {};
    static const QRegularExpression expected(QStringLiteral(
        R"((?:总时长|总长|成片时长|成片|剪成|做成|剪出|(?:^|[。！？；，,\n])\s*时长)[^。；，,\d\n]{0,10}(\d+(?:\.\d+)?)\s*(?:(?:到|至|[-–~～])\s*(\d+(?:\.\d+)?)\s*)?(秒|分钟)(左右|上下)?)"));
    QPair<qint64, qint64> goal;
    auto matches = expected.globalMatch(intent);
    while (matches.hasNext()) {
        const auto match = matches.next();
        const auto unit = match.captured(3) == "分钟" ? 60000 : 1000;
        const auto start = qRound64(match.captured(1).toDouble() * unit);
        const auto end = qRound64(match.captured(2).toDouble() * unit);
        if (start < 1000 || start > 12 * 60 * 60 * 1000 || end > 12 * 60 * 60 * 1000) continue;
        const bool approximate = containsAny(match.captured(0), {"约", "左右", "上下", "大概"});
        const auto tolerance = approximate ? std::clamp<qint64>(start / 10, 500, 3000) : 250;
        goal = end >= start ? qMakePair(start, end) : qMakePair(start - tolerance, start + tolerance);
    }
    return goal;
}

QJsonObject namedMusic(const QString &intent, const QJsonArray &catalog) {
    if (!requestsMusic(intent)) return {};
    static const QRegularExpression suffix(QStringLiteral(R"(\s+(?:[-–—]\s+|[（(]))"));
    QJsonObject match;
    qsizetype length = 0;
    for (const auto &value : catalog) {
        const auto entry = value.toObject();
        if (entry["kind"] != "music") continue;
        const auto title = entry["title"].toString().simplified();
        const auto shortTitle = title.section(suffix, 0, 0).trimmed();
        const auto name = intent.contains(title, Qt::CaseInsensitive) ? title : shortTitle;
        if (name.size() < 4 || name.size() <= length || !intent.contains(name, Qt::CaseInsensitive)) continue;
        if (name != title && name.size() < 8) continue;
        match = entry;
        length = name.size();
    }
    return match;
}

QJsonArray preferNamedMusic(const QJsonArray &commands, const QJsonObject &music) {
    if (music["id"].toString().isEmpty()) return commands;
    QJsonArray result;
    bool selected = false;
    for (const auto &value : commands) {
        auto command = value.toObject();
        if (command["type"] == "addLibraryAudio" && command["kind"] == "music") {
            if (selected) continue;
            command["audioId"] = music["id"];
            command.remove("query");
            selected = true;
        }
        result.append(command);
    }
    if (!selected)
        result.append(QJsonObject{{"type", "addLibraryAudio"}, {"kind", "music"}, {"audioId", music["id"]}, {"startMs", 0}});
    return result;
}

bool continuous(const QString &intent) {
    return !keepsTiming(intent) && (montage(intent) || durationGoal(intent).second > 0 || containsAny(intent, {
        "把视频剪好", "无黑屏", "不要黑屏", "不要黑场", "不要空白", "不要留空白", "无缝衔接",
        "紧接", "连续短片", "连续成片", "接起来", "接在一起", "收拢空白", "去掉空白", "修复黑屏"}));
}

bool pictureCommand(const QJsonObject &command, const QJsonArray &clips) {
    const auto type = command["type"].toString();
    if (type == "assembleVideo" || type == "closeVideoGaps" || type == "splitAll") return true;
    if (type == "addClip") return command["track"].toString("video") == "video";
    static const QSet<QString> edits{"trim", "trimLeft", "trimRight", "split", "move", "remove",
                                     "setSpeed", "setClipEnabled", "setTransform"};
    const auto index = indexOfId(clips, command["clipId"].toString());
    return edits.contains(type) && index >= 0 && clips.at(index).toObject()["track"] == "video";
}

QJsonArray prepare(QJsonObject doc, const QJsonArray &commands, const QString &intent,
                   bool modelPlan, qint64 playhead, bool requireAssembly) {
    if (!doc["id"].isString()) return commands;
    const auto start = doc["clips"].toArray();
    const bool hasPicture = !Edit::videoTimelineRanges(doc).isEmpty();
    const bool connect = continuous(intent) && hasPicture;
    const bool music = requestsMusic(intent);
    const bool transition = requestsTransition(intent);
    QJsonArray resolved, deferred;
    qsizetype lastPicture = -1;
    for (qsizetype index = 0; index < commands.size(); ++index)
        if (pictureCommand(commands.at(index).toObject(), start)) lastPicture = index;
    if (requireAssembly && modelPlan && montage(intent) && hasPicture) {
        bool recut = false;
        for (const auto &value : commands) {
            const auto command = value.toObject();
            if (command["type"] != "setTransform" && command["type"] != "closeVideoGaps" &&
                pictureCommand(command, start)) recut = true;
        }
        require(recut, "本轮要求剪选镜头，请用 assembleVideo 或其他实际剪镜头的指令");
    }

    const auto simulate = [&](QJsonObject command) {
        const auto type = command["type"].toString();
        const auto clipId = command["clipId"].toString();
        if (!clipId.isEmpty()) require(indexOfId(doc["clips"].toArray(), clipId) >= 0,
                                       "方案引用了已移除或不存在的片段");
        static const QSet<QString> checked{
            "addClip", "assembleVideo", "closeVideoGaps", "trim", "trimLeft", "trimRight", "split", "splitAll",
            "move", "remove", "setClipEnabled", "setSpeed", "setTransform", "volume", "setLook", "setFade",
            "setAudioFade", "setAdjustments", "setAudioEffects", "addSticker", "setSticker", "createGraphic", "framePicture", "setTransition"
        };
        if (checked.contains(type)) {
            if (Edit::applyTimelineAction(doc, type, command).isEmpty()) Edit::apply(doc, type, command);
        }
        if (type == "setTransition" && command["transitionId"] != "none") {
            for (const auto &cut : Transition::cuts(doc))
                if (cut.kind != Transition::Kind::None &&
                    (cut.rightId == command["rightClipId"].toString() ||
                     qAbs(cut.at - command["atMs"].toInteger(-10000)) <= 42)) {
                    command["atMs"] = cut.at;
                    break;
                }
        }
        resolved.append(command);
    };
    const auto compact = [&] {
        if (connect && !Edit::videoGaps(doc).isEmpty())
            simulate({{"type", "closeVideoGaps"}});
    };
    if (connect && lastPicture < 0) compact();
    for (qsizetype index = 0; index < commands.size(); ++index) {
        const auto command = commands.at(index).toObject();
        const auto type = command["type"].toString();
        if (index <= lastPicture && (type == "addLibraryAudio" || type == "setTransition")) deferred.append(command);
        else simulate(command);
        if (index == lastPicture) compact();
    }
    if (connect) {
        require(!Edit::videoTimelineRanges(doc).isEmpty(), "成片必须保留画面");
        require(Edit::videoGaps(doc).isEmpty(), "剪辑方案仍有无画面空白，请校正镜头的剪后位置");
    }
    const auto [minimum, maximum] = durationGoal(intent);
    if (requireAssembly && maximum > 0 && hasPicture) {
        const auto ranges = Edit::videoTimelineRanges(doc);
        const auto measured = ranges.isEmpty() ? 0 : ranges.last().second;
        require(measured >= minimum && measured <= maximum,
            QString("方案画面长度为 %1 毫秒，目标 %2 至 %3 毫秒。请选择足够的有效镜头，用 assembleVideo 连续排布；检查各段的 durationMs 总和。")
                .arg(measured).arg(minimum).arg(maximum));
    }
    for (const auto &value : deferred) simulate(value.toObject());
    if (transition && !hasCommand(resolved, "setTransition")) {
        const auto cuts = Transition::cuts(doc);
        if (!cuts.isEmpty()) {
            auto cut = cuts.first();
            if (playhead > 0 && lastPicture < 0)
                cut = *std::min_element(cuts.begin(), cuts.end(), [playhead](const auto &a, const auto &b) {
                    return qAbs(a.at - playhead) < qAbs(b.at - playhead);
                });
            else for (const auto &candidate : cuts) {
                const auto clips = doc["clips"].toArray();
                const auto left = clips.at(indexOfId(clips, candidate.leftId)).toObject();
                const auto right = clips.at(indexOfId(clips, candidate.rightId)).toObject();
                if (right["assetId"] != left["assetId"]) { cut = candidate; break; }
            }
            auto preset = Transition::preferred(intent);
            if (cut.rightLength < 180 && preset == "dissolve") preset = "zoom-in";
            simulate({{"type", "setTransition"}, {"atMs", cut.at},
                      {"transitionId", preset}});
        }
    }
    bool plannedMusic = false;
    for (const auto &value : resolved) {
        const auto command = value.toObject();
        plannedMusic |= command["type"] == "addLibraryAudio" && command["kind"] == "music";
        if (command["type"] == "addClip") {
            auto asset = command["assetId"].toString();
            const auto assets = doc["assets"].toArray();
            const auto index = indexOfId(assets, asset);
            plannedMusic |= index >= 0 && assets.at(index).toObject()["kind"] == "audio";
        }
    }
    if (music && !plannedMusic && !Edit::videoTimelineRanges(doc).isEmpty()) {
        QString query = "instrumental";
        if (containsAny(intent, {"vlog", "轻快", "动感", "卡点", "旅行", "滑雪"})) query = "upbeat instrumental";
        else if (containsAny(intent, {"治愈", "舒缓", "安静"})) query = "calm instrumental";
        else if (containsAny(intent, {"紧张", "悬疑"})) query = "suspense instrumental";
        resolved.append(QJsonObject{{"type", "addLibraryAudio"}, {"kind", "music"}, {"query", query}, {"startMs", 0}});
    }
    if (!hasCommand(resolved, "alignMusicBeats") && containsAny(intent, {"音乐卡点", "做卡点", "卡点", "踩点", "卡拍"}) &&
        !containsAny(intent, {"不要卡点", "不用卡点", "别卡点"}))
        resolved.append(QJsonObject{{"type", "alignMusicBeats"}});
    if (!hasCommand(resolved, "cleanSpeech") && containsAny(intent, {"精简口播", "口播剪", "剪口播", "剪一下口播",
                    "剪掉停顿", "去掉停顿", "去语气词", "去掉语气词", "剪掉语气词", "口播顺一点"}) &&
        !containsAny(intent, {"不剪口播", "不要剪口播", "保留停顿", "不要去"}))
        resolved.append(QJsonObject{{"type", "cleanSpeech"}, {"removeFillers", true}});
    const bool addingAudio = hasCommand(resolved, "narrate") || hasCommand(resolved, "readClip") || hasCommand(resolved, "addLibraryAudio");
    if (!hasCommand(resolved, "autoMixAudio") && (addingAudio || containsAny(intent, {"平衡声音", "混音", "平衡音量",
        "声音平衡", "原声小一点", "忽大忽小", "配乐不要盖过", "配音压背景"})) &&
        !containsAny(intent, {"不用混音", "不要改音量", "不要混音", "原声音量保持", "保持原声大小"}) &&
        (addingAudio || !hasCommand(resolved, "volume")))
        resolved.append(QJsonObject{{"type", "autoMixAudio"}});
    if (!hasCommand(resolved, "unifyPicture") && containsAny(intent, {"统一色调", "画面色调统一", "匹配色调", "画面统一", "统一画面"}))
        resolved.append(QJsonObject{{"type", "unifyPicture"}});
    return resolved;
}
}
