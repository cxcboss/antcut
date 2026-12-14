#pragma once

#include <QJsonArray>
#include <QJsonObject>
#include <QRegularExpression>
#include <algorithm>
#include <optional>
#include <utility>

#ifdef ANTCUT_TARGET_PILOT
#include "targetbridge.h"
#endif

namespace WindowsLocalPlan {

inline QString capture(const QString &text, const QString &pattern) {
    return QRegularExpression(pattern).match(text).captured(1);
}

inline std::optional<qint64> seconds(const QString &text) {
    const auto number = capture(text, R"(([+-]?\d+(?:\.\d+)?)\s*秒)");
    bool ok = false;
    const double value = number.toDouble(&ok);
    if (!ok || value < 0 || value > 2000000) return {};
    return qRound64(value * 1000);
}

inline bool covers(const QJsonObject &clip, qint64 at) {
    const auto start = clip["startMs"].toInteger();
    return at >= start && at - start < clip["durationMs"].toInteger();
}

inline QJsonObject targetClip(const QString &text, const QJsonObject &request) {
    const auto selection = request["selection"];
    const auto selectedId = request["selectedClipId"].toString(selection.toString(
        selection.toObject()["clipId"].toString(selection.toObject()["id"].toString())));
    QString lane;
    if (text.contains("字幕")) lane = "subtitle";
    else if (text.contains("配音") || text.contains("旁白")) lane = "voice";
    else if (text.contains("视频") || text.contains("画面")) lane = "video";
    else if (text.contains("音乐") || text.contains("音轨")) lane = "audio";
    QJsonObject selected;
    QList<QJsonObject> candidates;
    for (const auto &entry : request["project"].toObject()["clips"].toArray()) {
        const auto clip = entry.toObject();
        if (clip["id"].toString().isEmpty()) continue;
        if (clip["id"] == selectedId) selected = clip;
        if (!clip["disabled"].toBool() && clip["track"] == (lane.isEmpty() ? QString("video") : lane))
            candidates.append(clip);
    }
    std::stable_sort(candidates.begin(), candidates.end(), [](const auto &a, const auto &b) {
        return a["startMs"].toInteger() < b["startMs"].toInteger();
    });
    const auto ordinal = capture(text, R"(第\s*([0-9一二三四五六七八九十]+)\s*[个段条])");
    if (!ordinal.isEmpty()) {
        bool ok = false;
        int index = ordinal.toInt(&ok);
        if (!ok && ordinal.size() == 1) index = QStringLiteral("一二三四五六七八九十").indexOf(ordinal) + 1;
        return index > 0 && index <= candidates.size() ? candidates[index - 1] : QJsonObject{};
    }
    if (text.contains("最后一段") || text.contains("最后一个") || text.contains("最后一条"))
        return candidates.isEmpty() ? QJsonObject{} : candidates.last();
    if (!selectedId.isEmpty() && (lane.isEmpty() || selected["track"] == lane)) {
        if (!selected["disabled"].toBool()) return selected;
        return {};
    }
    if (text.contains("选中") || text.contains("选段")) return {};
    const bool split = text.contains("分割") || text.contains("切开");
    const auto time = split ? seconds(text) : std::nullopt;
    const auto at = time.value_or(request["playheadMs"].toInteger());
    for (const auto &clip : candidates)
        if (covers(clip, at)) return clip;
    return candidates.size() == 1 ? candidates.first() : QJsonObject{};
}

inline QJsonObject inspectorEdit(const QString &text, const QJsonObject &clip, bool hasAudio) {
    QJsonObject edit{{"clipId", clip["id"]}};
    if (hasAudio) {
        const bool adding = text.contains(QRegularExpression("添加|加上|加入|加点|加|开启|使用|叠加|应用|设置|改成|切换"));
        const bool removing = text.contains(QRegularExpression("取消|去掉|移除|删除|去除|清除|关闭"));
        auto effects = clip["audioEffects"].toArray();
        if (removing && text.contains(QRegularExpression("(?:取消|去掉|移除|删除|去除|清除|关闭)(?:全部|所有)?(?:声音效果|音效)")))
            edit["audioEffects"] = QJsonArray{};
        else if (adding || removing) {
            for (const auto &[name, key] : {std::pair{"回声", "echo"}, {"混响", "room"}, {"电话音", "phone"},
                                            {"颤音", "tremolo"}, {"水下", "underwater"}}) {
                if (!text.contains(name)) continue;
                if (removing) {
                    for (auto i = effects.size(); i-- > 0;) if (effects.at(i) == key) effects.removeAt(i);
                } else if (!effects.contains(key)) effects.append(key);
                edit["audioEffects"] = effects;
            }
        }
        for (const auto &[name, key] : {std::pair{"原声", "original"}, {"低沉", "deep"},
                                        {"花栗鼠", "chipmunk"}, {"机器人", "robot"}}) {
            if (text.contains(QRegularExpression(QStringLiteral("(?:换|变|改|调|恢复|使用|设)(?:成|为|到|回|音色|声音|得|更)*") + name)))
                edit["audioTimbre"] = key;
        }
        if (edit.size() > 1) {
            edit["type"] = "setAudioEffects";
            return edit;
        }
    }
    if (clip["track"] != "video") return {};
    const auto read = [&](const QString &name, double min, double max, const QString &unit = {}) -> std::optional<double> {
        const auto value = capture(text, name + R"(\s*(?:设为|调至|调到|设成|改成|到|为)?\s*([+-]?\d+(?:\.\d+)?))" + unit);
        if (value.isEmpty()) return {};
        const auto number = value.toDouble();
        if (number < min || number > max) return {};
        return number;
    };
    if (const auto scale = read("缩放", 1, 1000, R"(\s*[%％])")) {
        edit["scaleX"] = *scale / 100;
        edit["scaleY"] = *scale / 100;
    }
    if (const auto rotation = read("旋转", -360, 360)) edit["rotation"] = *rotation;
    if (text.contains("镜像")) edit["flipX"] = !text.contains("取消") && !text.contains("关闭");
    if (edit.size() > 1) {
        edit["type"] = "setTransform";
        return edit;
    }
    for (const auto &[name, key] : {std::pair{"色温", "temperature"}, {"色调", "tint"}, {"高光", "highlights"},
                                    {"阴影", "shadows"}, {"白色", "whites"}, {"黑色", "blacks"},
                                    {"锐化", "sharpness"}, {"暗角", "vignette"}}) {
        const auto lower = QString(key) == "sharpness" || QString(key) == "vignette" ? 0 : -100;
        if (const auto amount = read(name, lower, 100)) edit[key] = *amount;
    }
    if (edit.size() > 1) {
        edit["type"] = "setAdjustments";
        return edit;
    }
    for (const auto &[name, key] : {std::pair{"黑白", "mono"}, {"暖色", "warm"}, {"冷色", "cool"},
                                    {"原片滤镜", "original"}, {"取消滤镜", "original"}}) {
        if (text.contains(name)) return {{"type", "setLook"}, {"clipId", clip["id"]}, {"preset", key}};
    }
    return {};
}

inline QJsonObject clipEdit(const QString &text, const QJsonObject &request, const QJsonObject *verified = nullptr) {
    if (text.contains(QRegularExpression("不要|不用|无需|不需要|先别|别(?:分|删|切|改|动|移)|如何|怎么|能否|可以吗|能不能|[？?]")))
        return {};
    const auto clip = verified ? *verified : targetClip(text, request);
    const auto id = clip["id"].toString();
    if (id.isEmpty()) return {};
    const auto lane = clip["track"].toString();
    const auto duration = clip["durationMs"].toInteger();
    const bool playableAudio = lane == "video" || lane == "audio" || lane == "voice";
    bool hasAudio = playableAudio && !clip["audioDetached"].toBool();
    for (const auto &assetValue : request["project"].toObject()["assets"].toArray()) {
        const auto asset = assetValue.toObject();
        if (asset["id"] != clip["assetId"]) continue;
        hasAudio &= asset["kind"] != "image" && asset["hasAudio"].toBool(true) && asset["sourceAvailable"].toBool(true);
        break;
    }
    auto edit = [&](const QString &type, QJsonObject args = {}) {
        args["type"] = type;
        args["clipId"] = id;
        return args;
    };
    const bool vocals = text.contains(QRegularExpression("人声分离|分离(?:出)?人声|提取人声|(?:仅保留|只留|只保留)(?:人声|背景声)|提取伴奏"));
    const bool detach = text.contains(QRegularExpression("分离音频|音频分离|音画分离|分离原声|提取原声"));
    if (vocals || detach) {
        if (!hasAudio || text.contains("取消")) return {};
        if (vocals && clip["audioStem"].toString().isEmpty()) {
            const auto keep = text.contains("提取伴奏") || text.contains(QRegularExpression("(?:只留|只保留|仅保留)背景声")) ? "backing"
                : text.contains(QRegularExpression("(?:仅保留|只留|只保留|提取)人声")) ? "vocals" : "both";
            return edit("separateVocals", {{"keep", keep}});
        }
        return detach && lane == "video" ? edit("detachAudio") : QJsonObject{};
    }
    const auto time = seconds(text);
    if (text.contains("分割") || text.contains("切开")) {
        if (text.contains("取消") || (!time && text.contains("秒"))) return {};
        const auto at = time.value_or(request["playheadMs"].toInteger());
        return at > clip["startMs"].toInteger() && covers(clip, at) ? edit("split", {{"atMs", at}}) : QJsonObject{};
    }
    if (const auto inspector = inspectorEdit(text, clip, hasAudio); !inspector.isEmpty()) return inspector;
    if (text.contains("取消") && !text.contains("淡入") && !text.contains("淡出")) return {};
    if (text.contains("移到") || text.contains("移动到"))
        return time ? edit("move", {{"startMs", *time}}) : QJsonObject{};
    if (text.contains(QRegularExpression("保留|裁成|截成|剪成|截取")) && time && *time > 0 && *time <= duration) {
        const bool tail = text.contains("结尾") || text.contains("最后") || text.contains("末尾");
        auto in = clip["inMs"].toInteger();
        if (tail) {
            const auto speed = clip["speed"].toDouble(1);
            const auto sourceSpan = clip["sourceDurationMs"].toInteger(qRound64(duration * speed));
            in += qMax<qint64>(0, sourceSpan - qRound64(*time * speed));
        }
        return edit("trim", {{"durationMs", *time}, {"inMs", in}});
    }
    if (text.contains("淡入") || text.contains("淡出")) {
        if (!playableAudio) return {};
        const bool audio = lane != "video" || text.contains("音频") || text.contains("原声") || text.contains("音量");
        if (audio && !hasAudio) return {};
        QJsonObject args;
        qint64 total = 0;
        for (const auto &word : {QString("淡入"), QString("淡出")}) {
            const auto suffix = word == "淡入" ? QString("InMs") : QString("OutMs");
            const auto field = (audio ? "audioFade" : "fade") + suffix;
            auto ms = clip[field].toInteger(clip["fade" + suffix].toInteger());
            if (text.contains(word)) {
                const auto after = capture(text, word + R"(\s*([+-]?\d+(?:\.\d+)?\s*秒))");
                const auto before = capture(text, R"(([+-]?\d+(?:\.\d+)?\s*秒)\s*)" + word);
                const auto value = after.isEmpty() ? before : after;
                if (!value.isEmpty() && !seconds(value)) return {};
                ms = text.contains("取消") ? 0 : seconds(value).value_or(1000);
                args[field] = ms;
            }
            total += ms;
        }
        return total <= duration ? edit(audio ? "setAudioFade" : "setFade", args) : QJsonObject{};
    }
    if (hasAudio && text.contains("静音")) return edit("volume", {{"volume", 0}});
    if (hasAudio && text.contains("音量")) {
        const auto percent = capture(text, R"(([-+]?\d+(?:\.\d+)?)\s*[%％])");
        if (!percent.isEmpty() && percent.toDouble() >= 0 && percent.toDouble() <= 100)
            return edit("volume", {{"volume", percent.toDouble() / 100}});
        const auto db = capture(text, R"(([-+]?\d+(?:\.\d+)?)\s*(?:[dD][bB]|分贝))");
        if (!db.isEmpty() && db.toDouble() >= -60 && db.toDouble() <= 12)
            return edit("volume", {{"volumeDb", db.toDouble()}});
    }
    const auto speed = capture(text, R"((?:速度|变速)[为调到设成\s]*([+-]?\d+(?:\.\d+)?))");
    if (playableAudio && !speed.isEmpty() && speed.toDouble() >= .1 && speed.toDouble() <= 10)
        return edit("setSpeed", {{"speed", speed.toDouble()}});
    if (text.contains(QRegularExpression("(?:删除|移除)(?:选中(?:的)?(?:片段|视频|字幕|音乐|配音|旁白)?|这段|第.{1,4}[个段条](?:视频|字幕|音乐|配音|旁白)?|最后一[段个条])(?:片段|视频|字幕|音乐|配音|旁白)?[。！!\\s]*$")))
        return edit("remove");
    if (text.contains("朗读") && (lane == "subtitle" || lane == "voice")) return edit("readClip");
    return {};
}

inline QJsonArray clipCommands(const QString &prompt, const QJsonObject &request) {
#ifdef ANTCUT_TARGET_PILOT
    const auto resolved = resolveTarget(prompt, request);
    if (resolved.tag != ANT_TARGET_NOT_APPLICABLE) {
        if (resolved.tag != ANT_TARGET_RESOLVED) return {};
        const auto clips = request["project"].toObject()["clips"].toArray();
        if (resolved.index < 0 || resolved.index >= clips.size()) return {};
        const auto verified = clips.at(resolved.index).toObject();
        auto actionText = prompt.trimmed();
        actionText.replace(QRegularExpression("最后一[个段条]|末镜头|末段|(?:开头|结尾|末尾)(?:的)?(?=视频|镜头|画面)"), "选中");
        if(prompt.contains("删除")||prompt.contains("移除"))actionText="删除选中片段";
        const auto cmd = clipEdit(actionText, request, &verified);
        if (!cmd.isEmpty() && cmd["clipId"] == verified["id"]) return {cmd};
        return {};
    }
#endif
    // Script text and names are data. A quoted line can itself contain an edit verb.
    if (prompt.contains(QRegularExpression("字幕内容|字幕写|旁白内容|配音内容|旁白文案|记住|记一下|重命名|命名为|改名")))
        return {};
    QJsonArray result;
    auto context = request;
    for (const auto &clause : prompt.split(QRegularExpression("[，,。；;\n]|然后|并且"), Qt::SkipEmptyParts)) {
        const auto command = clipEdit(clause.trimmed(), context);
        if (command.isEmpty()) continue;
        result.append(command);
        if (command.contains("audioEffects")) {
            // Each command supplies the entire effects list, including changes from previous clauses.
            auto project = context["project"].toObject();
            auto clips = project["clips"].toArray();
            for (auto i = 0; i < clips.size(); ++i) {
                auto clip = clips.at(i).toObject();
                if (clip["id"] != command["clipId"]) continue;
                clip["audioEffects"] = command["audioEffects"];
                clips[i] = clip;
                break;
            }
            project["clips"] = clips;
            context["project"] = project;
        }
    }
    return result;
}

inline std::optional<QJsonObject> revisedQueue(const QJsonObject &request) {
    auto guidance = request["guidance"].toArray();
    if (!request["remainingCommands"].isArray() || (!request["isSteering"].toBool() && guidance.isEmpty()))
        return {};
    if (guidance.isEmpty()) guidance.append(request["prompt"]);
    auto queue = request["remainingCommands"].toArray();
    for (const auto &entry : guidance) {
        const auto text = entry.toString(entry.toObject()["text"].toString());
        const bool onlyCaptions = text.contains(QRegularExpression("(?:只|仅).{0,4}字幕"));
        const bool noVoice = text.contains(QRegularExpression("(?:取消|不要|去掉|停止).{0,8}(?:旁白|配音|解说|朗读)"));
        const bool noCaptions = text.contains(QRegularExpression("(?:取消|不要|去掉).{0,6}字幕"));
        const bool noExport = text.contains(QRegularExpression("(?:取消|不要|不用|无需).{0,3}导出"));
        QJsonArray revised;
        for (const auto &value : queue) {
            auto command = value.toObject();
            const auto type = command["type"].toString();
            if ((onlyCaptions || noVoice) && type == "readClip") continue;
            if ((onlyCaptions || noVoice) && type == "narrate") {
                if (!onlyCaptions && !command["caption"].toBool(true)) continue;
                command["type"] = "subtitle";
                command.remove("caption");
                command.remove("rateWPM");
            }
            if (noCaptions && command["type"] == "subtitle") continue;
            if (noCaptions && command["type"] == "narrate") command["caption"] = false;
            if (noExport && type == "export") continue;
            revised.append(command);
        }
        queue = revised;
        const bool ending = text.contains(QRegularExpression("最后|结尾|末句|末尾"));
        int rate = 0;
        if (text.contains(QRegularExpression("(?:语速|速度|节奏|说|读).{0,7}(?:慢|缓)|慢一点|慢一些"))) rate = 145;
        else if (text.contains(QRegularExpression("(?:语速|速度|节奏|说|读).{0,7}快|快一点|快一些"))) rate = 235;
        else if (text.contains(QRegularExpression("(?:语速|速度|节奏).{0,7}(?:恢复|正常|改回)|改回.{0,7}(?:语速|速度)"))) rate = 185;
        if (rate) {
            for (auto i = queue.size(); i-- > 0;) {
                auto command = queue.at(i).toObject();
                if (command["type"] != "narrate") continue;
                command["rateWPM"] = rate;
                queue[i] = command;
                if (ending) break;
            }
        }
        const auto line = capture(text, R"((?:最后(?:一|1)?句|末句|结尾(?:旁白|字幕)?)(?:的?(?:旁白|字幕|文案))?\s*(?:改成|换成|改为|换为|写成|说)[：: “「『]*(.+?)[”」』”]*$)");
        if (!line.isEmpty()) {
            for (auto i = queue.size(); i-- > 0;) {
                auto command = queue.at(i).toObject();
                if (command["type"] != "narrate" && command["type"] != "subtitle") continue;
                command["text"] = line;
                queue[i] = command;
                break;
            }
        }
    }
    return QJsonObject{{"commands", queue}, {"reply", queue.isEmpty() ? "后续操作已清空。" : "已按引导更新剩余操作。"},
                       {"usage", QJsonObject{{"provider", "local"}, {"remoteRequests", 0}}}};
}

} // namespace WindowsLocalPlan
