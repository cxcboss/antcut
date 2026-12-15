#include "editplan.h"
#include "wholepurpose.h"
#include "creativeauthority.h"
#include "derivedaudioauthority.h"
#include "optionalvoiceauthority.h"
#include "common.h"
#include "core/diagnostics.h"
#include "core/edits.h"
#include "core/store.h"
#include "core/transitions.h"
#include "media/motiongraphics.h"
#include <algorithm>
#include <limits>
#include <utility>

namespace EditPlan {
namespace {
bool keepsTiming(const QString &intent) {
    return containsAny(intent, {"保留黑场", "保留黑屏", "保留空白", "留出空白", "保留间距", "保持时间线",
                                "保持摆放位置", "不改变位置", "不移动", "不要移动", "只加转场", "只加音乐"});
}
bool keepsMusic(const QString &intent) {
    static const QRegularExpression keep(QStringLiteral(
        R"((?:保留|别动|不动|不要动|保持|不改|不要改|别改)[^。；，,\n]{0,12}(?:配乐|音乐|BGM)|(?:配乐|音乐|BGM)[^。；，,\n]{0,6}(?:保留|不变|不动))"),
        QRegularExpression::CaseInsensitiveOption);
    return keep.match(intent).hasMatch();
}
} // namespace

bool requestsMusic(const QString &intent) {return DerivedAudioAuthority::inspect(intent).music;}
bool requestsGlobalMix(const QString &intent) {return DerivedAudioAuthority::inspect(intent).mix;}
bool requestsTransition(const QString &intent) {
    for (const auto &clause : intent.split(QRegularExpression(QStringLiteral("[，,；;。！？\\n]")), Qt::SkipEmptyParts)) {
        if (containsAny(clause, {"不要", "不加", "不添加", "不用", "不需要", "无需", "不必", "禁止", "别加", "移除", "删除", "去掉",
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

bool specifiesSourceTimes(const QString &intent) {
    static const QRegularExpression range(QStringLiteral(
        R"((?:\b\d{1,2}:\d{2}(?::\d{2})?(?:[.,]\d+)?|(?:从|剪取|截取|保留|剪掉|裁掉)\s*(?:(?:原片|源片|素材)(?:的)?)?\s*(?:第\s*)?(?:\d+(?:\.\d+)?|[零一二两三四五六七八九十百]+)\s*(?:毫秒|秒|分钟)))"));
    return containsAny(intent, {"按我给的时间", "原片区间", "原片的第", "源片时间", "源时间", "素材时间码"}) ||
           range.match(intent).hasMatch();
}

bool requestsReplay(const QString &intent) {
    for (const auto &clause : intent.split(QRegularExpression(QStringLiteral("[，,；;。！？\\n]")), Qt::SkipEmptyParts)) {
        if (containsAny(clause, {"不要重复", "不允许重复", "别重复", "不用回放", "不要回放", "不要循环"})) continue;
        if (containsAny(clause, {"允许重复", "重复播放", "循环播放", "回放", "再播一遍", "重复使用", "重复两遍", "重复两次"}))
            return true;
    }
    return false;
}

void verifyDistinctSourceRanges(const QJsonObject &document) {
    QHash<QString, QString> videos;
    for (const auto &entry : document["assets"].toArray()) {
        const auto asset = entry.toObject();
        if (asset["kind"] == "video" && !asset["motion"].isObject())
            videos.insert(asset["id"].toString(), asset["name"].toString().left(120));
    }
    QHash<QString, QList<QPair<qint64, qint64>>> used;
    for (const auto &entry : document["clips"].toArray()) {
        const auto clip = entry.toObject();
        const auto assetId = clip["assetId"].toString();
        if (!videos.contains(assetId) || clip["track"] != "video" || !clip["videoLane"].toString().isEmpty() ||
            clip["disabled"].toBool() || clip["opacity"].toDouble(1) <= 0) continue;
        const auto first = clip["inMs"].toInteger();
        const auto length = clip["sourceDurationMs"].toInteger(qRound64(clip["durationMs"].toInteger() * clip["speed"].toDouble(1)));
        if (length <= 0) continue;
        const auto last = first + length;
        auto &ranges = used[assetId];
        for (const auto &[previousFirst, previousLast] : std::as_const(ranges)) {
            const auto overlap = qMin(last, previousLast) - qMax(first, previousFirst);
            const auto shorter = qMin(length, previousLast - previousFirst);
            if (overlap < 1000 && overlap * 4 < shorter * 3) continue;
            require(false,
                QStringLiteral("主轨重复使用了同一原片区间 · %1 的 %2–%3 毫秒与 %4–%5 毫秒。只保留一处，或改用有新内容的区间。")
                    .arg(videos.value(assetId)).arg(previousFirst).arg(previousLast).arg(first).arg(last));
        }
        ranges.append({first, last});
    }
}

QJsonArray fitSourceRanges(const QJsonObject &doc, const QJsonArray &segments) {
    const auto clips = doc["clips"].toArray();
    const auto assets = doc["assets"].toArray();
    QJsonArray result;
    for (const auto &entry : segments) {
        auto segment = entry.toObject();
        const auto assetId = segment.value("assetId").toString();
        const auto index = indexOfId(assets, assetId);
        const auto sourceIn = segment.value("inMs").toInteger(-1);
        const auto duration = segment.value("durationMs").toInteger();
        constexpr qint64 maxTime = std::numeric_limits<qint32>::max();
        if (index < 0 || sourceIn < 0 || duration < 1 || duration > maxTime || sourceIn > maxTime) {
            result.append(entry);
            continue;
        }
        const auto asset = assets.at(index).toObject();
        const auto assetDuration = asset["durationMs"].toInteger();
        if (asset["kind"] == "video" && assetDuration <= 0) {
            result.append(entry);
            continue;
        }
        qint64 bestCost = std::numeric_limits<qint64>::max();
        qint64 start = sourceIn, length = duration;
        const auto consider = [&](qint64 first, qint64 last, qint64 requested, qint64 remapPenalty) {
            first = qMax<qint64>(0, first);
            last = qMin(last, assetDuration);
            const auto candidateLength = qMin(duration, last - first);
            if (candidateLength <= 0 || first > maxTime) return;
            const auto candidate = qBound(first, requested, qMin(last - candidateLength, maxTime));
            const auto cost = qAbs(candidate - requested) + 3 * (duration - candidateLength) + remapPenalty;
            if (cost >= bestCost) return;
            bestCost = cost;
            start = candidate;
            length = candidateLength;
        };
        bool placed = false;
        for (const auto &value : clips) {
            const auto clip = value.toObject();
            if (clip["assetId"] != assetId) continue;
            placed = true;
            if (asset["kind"] != "video" || clip["track"] != "video" || !clip["videoLane"].toString().isEmpty() ||
                clip["disabled"].toBool() || clip["opacity"].toDouble(1) <= 0) continue;
            const auto clipIn = clip["inMs"].toInteger(), at = clip["startMs"].toInteger();
            const auto speed = clip["speed"].toDouble(1);
            if (clipIn < 0 || clipIn > maxTime || clipIn >= assetDuration || speed < .1 || speed > 10) continue;
            const auto clipLength = clip["durationMs"].toInteger();
            if (clipLength <= 0 || clipLength > maxTime) continue;
            const auto span = qMin(assetDuration - clipIn, clip["sourceDurationMs"].toInteger(qRound64(clipLength * speed)));
            if (span <= 0) continue;
            consider(clipIn, clipIn + span, sourceIn, 0);
            if (at >= 0 && sourceIn >= at && sourceIn - at < clipLength)
                consider(clipIn, clipIn + span, clipIn + qRound64((sourceIn - at) * speed), 1);
        }
        if (!placed && asset["kind"] == "video" && sourceIn + duration > assetDuration && QFileInfo(asset["path"].toString()).isFile())
            consider(0, assetDuration, sourceIn, 0);
        if (asset["kind"] == "image") start = 0;
        if (start != sourceIn || length != duration) {
            Diagnostics::record("plan.source_range_adjusted", {{"projectId", Diagnostics::id(doc["id"])},
                {"assetId", Diagnostics::id(asset["id"])}, {"assetDurationMs", assetDuration},
                {"requestedInMs", sourceIn}, {"requestedDurationMs", duration}, {"inMs", start}, {"durationMs", length}});
        }
        segment["inMs"] = start;
        segment["durationMs"] = length;
        result.append(segment);
    }
    return result;
}

QJsonObject fitReviewedTrim(const QJsonObject &doc, const QJsonObject &clip, QJsonObject command,
                            const QJsonObject &studiedRanges) {
    const auto assetId = clip["assetId"].toString();
    const auto ranges = studiedRanges.value(assetId).toArray();
    if (ranges.isEmpty() || clip["track"] != "video" || clip["speed"].toDouble(1) != 1.) return command;
    const auto assets = doc["assets"].toArray();
    const auto assetIndex = indexOfId(assets, assetId);
    if (assetIndex < 0) return command;
    const auto asset = assets.at(assetIndex).toObject();
    const auto assetDuration = asset["durationMs"].toInteger();
    if (asset["kind"] != "video" || assetDuration <= 0) return command;
    const auto sourceIn = command["inMs"].toInteger(clip["inMs"].toInteger());
    const auto length = command["durationMs"].toInteger(clip["durationMs"].toInteger());
    if (sourceIn < 0 || length <= 0 || length > std::numeric_limits<qint32>::max()) return command;
    QStringList allowed;
    for (const auto &entry : ranges) {
        const auto window = entry.toObject();
        const auto first = window["startMs"].toInteger();
        const auto last = qMin(assetDuration, window["endMs"].toInteger());
        const auto remaining = last - sourceIn;
        if (sourceIn >= first && remaining >= qMin<qint64>(120, length)) {
            if (length <= remaining) return command;
            command["durationMs"] = remaining;
            Diagnostics::record("plan.source_range_adjusted", {{"projectId", Diagnostics::id(doc["id"])},
                {"assetId", Diagnostics::id(asset["id"])}, {"assetDurationMs", assetDuration},
                {"requestedInMs", sourceIn}, {"requestedDurationMs", length},
                {"inMs", sourceIn}, {"durationMs", remaining}, {"reason", "review_trim_past_source_end"}});
            return command;
        }
        if (last > first && allowed.size() < 6) allowed.append(QStringLiteral("%1–%2").arg(first).arg(last));
    }
    require(false, QStringLiteral("返修修剪入点超出可用区间 · %1 的原片入点是 %2 毫秒，已分析区间为 %3 毫秒。以原片时间选入点。")
        .arg(asset["name"].toString().left(120)).arg(sourceIn).arg(allowed.join(QStringLiteral("、"))));
    return command;
}

QJsonObject fitLastShot(const QJsonObject &original, const QJsonObject &projected, qint64 measured,
                        qint64 minimum, qint64 maximum) {
    if (!original["markers"].toArray().isEmpty() || !original["workRange"].toObject().isEmpty() ||
        !original["exportSegments"].toArray().isEmpty()) return {};
    const auto clips = projected["clips"].toArray();
    QJsonObject last;
    for (const auto &entry : clips) {
        const auto clip = entry.toObject();
        if (clip["disabled"].toBool()) continue;
        if (clip["track"] != "video" || !clip["videoLane"].toString().isEmpty() ||
            clip["audioDetached"].toBool()) return {};
        if (clip["startMs"].toInteger() + clip["durationMs"].toInteger() == measured) {
            if (!last.isEmpty()) return {};
            last = clip;
        }
    }
    if (last.isEmpty() || last["speed"].toDouble(1) != 1. || !last["transition"].toObject().isEmpty())
        return {};
    const auto in = last["inMs"].toInteger(), duration = last["durationMs"].toInteger();
    const auto at = last["startMs"].toInteger();
    const auto limit = std::clamp<qint64>((minimum + maximum) / 7, 500, 3000);
    qint64 availableStart = in, availableEnd = in + duration;
    for (const auto &entry : original["clips"].toArray()) {
        const auto clip = entry.toObject();
        const auto sourceIn = clip["inMs"].toInteger();
        const auto sourceEnd = sourceIn + clip["sourceDurationMs"].toInteger(
            qRound64(clip["durationMs"].toInteger() * clip["speed"].toDouble(1)));
        if (clip["track"] == "video" && clip["assetId"] == last["assetId"] &&
            !clip["disabled"].toBool() && sourceIn <= in && sourceEnd >= in + duration &&
            sourceEnd - sourceIn > availableEnd - availableStart) {
            availableStart = sourceIn;
            availableEnd = qMax(availableEnd, sourceEnd);
        }
    }
    for (const auto &entry : clips) {
        const auto clip = entry.toObject();
        if (clip["id"] == last["id"] || clip["assetId"] != last["assetId"] || clip["disabled"].toBool()) continue;
        const auto otherIn = clip["inMs"].toInteger();
        if (otherIn < in)
            availableStart = qBound(availableStart, otherIn + clip["sourceDurationMs"].toInteger(
                qRound64(clip["durationMs"].toInteger() * clip["speed"].toDouble(1))), in);
        else
            availableEnd = qBound(in + duration, otherIn, availableEnd);
    }
    const auto shortest = qMax(qMax(at + 400, measured - limit), minimum);
    const auto longest = qMin(qMin(at + availableEnd - availableStart, measured + limit), maximum);
    if (longest < shortest) return {};
    const auto target = qBound(shortest, (minimum + maximum) / 2, longest);
    return {{"type", "trim"}, {"clipId", last["id"]}, {"inMs", qMin(in, availableEnd - (target - at))},
            {"durationMs", target - at}};
}
}

bool montage(const QString &intent) {
    if (keepsTiming(intent) || containsAny(intent, {"不用剪", "不要剪", "不要裁剪", "别动视频", "保留原样"})) return false;
    if (containsAny(intent, {"精彩片段", "精彩的片段", "精剪", "剪成片", "剪成短片", "剪辑成片",
                             "剪出一个适合", "重新剪", "重剪"})) return true;
    static const QRegularExpression format(QStringLiteral(
        R"((?:剪(?:辑)?成|剪得像|剪得有|剪(?:辑)?出|剪(?:辑)?一[条段部个]|做成|做一[条段部个]|建一个)[^。！？；\n]{0,36}(?:vlog|探店|日记|短片|成片|混剪|集锦|预告|开箱|教程|口播视频))"),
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

QJsonArray localLibraryCut(const QJsonObject &project, const QJsonArray &analysis, const QString &intent) {
    const bool startFromStyle = intent == "按照选择的风格剪辑视频";
    const bool makeFilm = montage(intent) || containsAny(intent, {"智能剪辑", "自动剪辑", "剪一条视频", "剪一段视频"});
    if ((!startFromStyle && !makeFilm) ||
        containsAny(intent, {"哪些", "有什么", "怎么", "如何", "只给方案", "只给建议", "别剪", "不要剪", "不用剪", "先别动", "不修改"}))
        return {};

    struct Candidate {
        QString id;
        qint64 duration;
        qint64 sample;
        int score;
        bool still;
    };
    QHash<QString, QJsonObject> observations;
    for (const auto &entry : analysis)
        observations.insert(entry.toObject()["assetId"].toString(), entry.toObject()["analysis"].toObject());
    QList<Candidate> candidates;
    bool hasNamedSource = false;
    for (const auto &entry : project["assets"].toArray()) {
        const auto asset = entry.toObject();
        const bool still = asset["kind"] == "image";
        if (!asset["sourceAvailable"].toBool() || (!still && asset["kind"] != "video")) continue;
        const auto id = asset["id"].toString();
        const auto duration = still ? 3000 : asset["durationMs"].toInteger();
        if (duration < 250) continue;
        const QString name = QFileInfo(asset["name"].toString()).completeBaseName();
        const bool named = name.size() >= 2 && intent.contains(name, Qt::CaseInsensitive);
        hasNamedSource |= named;
        Candidate candidate{id, duration, duration / 2, named ? 100 : 0, still};
        int best = -1;
        for (const auto &value : observations.value(id)["segments"].toArray()) {
            const auto segment = value.toObject();
            const int evidence = (!segment["description"].toString().isEmpty() ? 1 : 0) +
                (!segment["ocr"].toArray().isEmpty() ? 2 : 0) +
                (!segment["labels"].toArray().isEmpty() ? 3 : 0);
            if (evidence <= best) continue;
            best = evidence;
            candidate.sample = segment["sampleMs"].toInteger(candidate.sample);
        }
        candidate.score += qMax(0, best);
        candidates.append(candidate);
    }
    if (hasNamedSource)
        candidates.removeIf([](const Candidate &candidate) { return candidate.score < 100; });
    std::stable_sort(candidates.begin(), candidates.end(),
                     [](const Candidate &a, const Candidate &b) { return a.score > b.score; });

    const auto [minimum, maximum] = durationGoal(intent);
    qint64 remaining = maximum > 0 ? (minimum + maximum) / 2 : 0;
    qsizetype count = qMin<qsizetype>(6, candidates.size());
    if (remaining > 0) {
        count = qMin<qsizetype>(qBound(qint64(1), (remaining + 4399) / 4400, qint64(120)), candidates.size());
        qint64 capacity = 0;
        for (qsizetype i = 0; i < count; ++i) capacity += candidates[i].duration;
        while (capacity < remaining && count < qMin<qsizetype>(120, candidates.size()))
            capacity += candidates[count++].duration;
    }
    QJsonArray segments;
    for (qsizetype i = 0; i < count; ++i) {
        const auto &candidate = candidates[i];
        qint64 laterCapacity = 0;
        for (qsizetype j = i + 1; j < count; ++j) laterCapacity += candidates[j].duration;
        const auto preferred = maximum > 0 ? qMax(remaining - laterCapacity, remaining / (count - i)) : 4400;
        const auto length = qMin(candidate.duration, preferred);
        const auto from = candidate.still ? 0 : qBound<qint64>(0, candidate.sample - length / 2, candidate.duration - length);
        segments.append(QJsonObject{{"assetId", candidate.id}, {"inMs", from}, {"durationMs", length}});
        remaining -= length;
    }
    return segments;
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

QString musicClip(const QJsonObject &doc, const QString &musicId) {
    if (musicId.isEmpty()) return {};
    const auto assets = doc["assets"].toArray();
    for (const auto &entry : doc["clips"].toArray()) {
        const auto clip = entry.toObject();
        if (clip["track"] != "audio" || clip["disabled"].toBool() ||
            clip["volume"].toDouble(1) <= 0) continue;
        const auto index = indexOfId(assets, clip["assetId"].toString());
        if (index >= 0 && assets.at(index).toObject()["audioLibrary"].toObject()["id"] == musicId)
            return clip["id"].toString();
    }
    return {};
}

QJsonArray resolveReferences(const QJsonObject &project, const QJsonArray &commands) {
    QHash<QString, QString> clipIds, assetIds;
    for (const auto &entry : project["clips"].toArray()) {
        const auto row = entry.toObject();
        if (row["editRef"].isString()) clipIds.insert(row["editRef"].toString(), row["id"].toString());
    }
    for (const auto &entry : project["assets"].toArray()) {
        const auto row = entry.toObject();
        if (row["editRef"].isString()) assetIds.insert(row["editRef"].toString(), row["id"].toString());
    }
    const auto resolve = [](QJsonObject &object, const char *key, const auto &ids) {
        const auto found = ids.constFind(object.value(key).toString().toUpper());
        if (found != ids.cend()) object[key] = found.value();
    };
    QJsonArray result;
    for (const auto &entry : commands) {
        auto command = entry.toObject();
        for (const auto *key : {"clipId", "leftClipId", "rightClipId"})
            resolve(command, key, clipIds);
        resolve(command, "assetId", assetIds);
        for (const auto field : {"clipIds", "replaceVoiceClipIds"}) {
            if (command[field].isArray()) {
                QJsonArray resolved;
                for (const auto &value : command[field].toArray()) {
                    const auto id = value.toString();
                    resolved.append(clipIds.value(id.toUpper(), id));
                }
                command[field] = resolved;
            }
        }
        if (command["sourceVoice"].isObject()) {
            auto reference = command["sourceVoice"].toObject();
            resolve(reference, "assetId", assetIds);
            command["sourceVoice"] = reference;
        }
        if (command.value("segments").isArray()) {
            QJsonArray segments;
            for (const auto &value : command.value("segments").toArray()) {
                auto segment = value.toObject();
                resolve(segment, "assetId", assetIds);
                segments.append(segment);
            }
            command["segments"] = segments;
        }
        result.append(command);
    }
    return result;
}

QJsonArray anchorGraphicsAndEffects(const QJsonObject &project, const QJsonArray &commands, const QString &intent) {
    auto result = commands;
    if (containsAny(intent, {"图表", "条形图", "柱状图", "折线图", "环形图", "角标", "贴纸", "信息卡"})) {
        static const QRegularExpression range(QStringLiteral(
            R"((?:^|[在从，。；\s])\s*(\d+(?:\.\d+)?)\s*(?:秒)?\s*(?:到|至|[-–~～])\s*(\d+(?:\.\d+)?)\s*秒)"));
        const auto time = range.match(intent);
        if (time.hasMatch()) {
            const auto at = qRound64(time.captured(1).toDouble() * 1000);
            const auto end = qRound64(time.captured(2).toDouble() * 1000);
            qsizetype graphicAt = -1;
            int count = 0;
            for (qsizetype i = 0; i < result.size(); ++i) {
                const auto command = result.at(i).toObject();
                if (command["type"] != "createGraphic" && command["type"] != "addSticker") continue;
                graphicAt = i;
                ++count;
            }
            if (count == 1 && at >= 0 && end > at && end <= 12 * 60 * 60 * 1000) {
                auto graphic = result.at(graphicAt).toObject();
                graphic["startMs"] = at;
                graphic["durationMs"] = end - at;
                result[graphicAt] = graphic;
            }
        }
    }
    if (!containsAny(intent, {"图表出来", "图表出现", "图表弹出", "图表入场"}) ||
        !containsAny(intent, {"音效", "提示音", "叮"})) return result;
    const QSet<QString> chartKinds{"bar", "line", "donut", "stat", "progress"};
    QList<qint64> charts;
    for (const auto &entry : project["clips"].toArray()) {
        const auto clip = entry.toObject();
        if (clip["track"] == "sticker" && !clip["disabled"].toBool() &&
            chartKinds.contains(clip["graphic"].toObject()["kind"].toString()))
            charts.append(clip["startMs"].toInteger());
    }
    if (charts.size() != 1) return result;
    qsizetype effectAt = -1;
    int effects = 0;
    for (qsizetype i = 0; i < result.size(); ++i) {
        const auto command = result.at(i).toObject();
        if (command["type"] != "generateSound" && !(command["type"] == "addLibraryAudio" && command["kind"] == "effect"))
            continue;
        effectAt = i;
        ++effects;
    }
    if (effects == 1) {
        auto effect = result.at(effectAt).toObject();
        effect["startMs"] = charts.first();
        result[effectAt] = effect;
    } else if (effects == 0 && DerivedAudioAuthority::inspect(intent).effect &&
               containsAny(intent, {"合成", "自己做", "自己生成"}) && intent.contains("提示音")) {
        result.append(QJsonObject{{"type", "generateSound"}, {"soundId", "chime"}, {"startMs", charts.first()},
                                   {"durationMs", 450}, {"volumeDb", -15}});
    }
    return result;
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
    // A local join does not authorize the review pass to ripple every gap.
    static const QRegularExpression localJoin(QStringLiteral(
        R"((?:前面|后面|末尾|最后|这|那|选中|指定)(?:的)?(?:这|那)?(?:两|二|三|2|3)(?:段|个镜头|个片段)[^。！？；]{0,12}(?:接起来|接在一起|紧接|无缝衔接))"));
    if (localJoin.match(intent).hasMatch() && !containsAny(intent, {"全部空白","所有空隙","全部空隙","整片无缝"}))
        return false;
    return !keepsTiming(intent) && (montage(intent) || durationGoal(intent).second > 0 || containsAny(intent, {
        "把视频剪好", "无黑屏", "不要黑屏", "不要黑场", "不要空白", "不要留空白", "无缝衔接",
        "紧接", "连续短片", "连续成片", "接起来", "接在一起", "收拢空白", "去掉空白", "修复黑屏"}));
}

bool timelineCommand(const QString &type) {
    static const QSet<QString> tools{
        "addClip", "addLibraryAudio", "addMarker", "addSticker", "alignMusicBeats", "assembleVideo",
        "autoMixAudio", "cleanSpeech", "closeVideoGaps", "createGraphic", "createMotionGraphic", "detachAudio",
        "framePicture", "generateSound", "move", "narrate", "readClip", "remove", "removeClips", "resize",
        "separateVocals", "setAdjustments", "setAudioEffects", "setAudioFade", "setClipEnabled", "setFade",
        "setLook", "setSpeed", "setSticker", "setTrackEnabled", "setTransform", "setTransition", "setWorkRange",
        "split", "splitAll", "subtitle", "trim", "trimLeft", "trimRight", "unifyPicture", "volume"
    };
    return tools.contains(type);
}

bool pictureCommand(const QJsonObject &command, const QJsonArray &clips) {
    const auto type = command["type"].toString();
    if (type == "assembleVideo" || type == "closeVideoGaps" || type == "splitAll") return true;
    if (type == "createMotionGraphic" && command["clipId"].toString().isEmpty())
        return command["motion"].toObject()["mode"] == "insert";
    if (type == "addClip") return command["track"].toString("video") == "video";
    if (type == "setTrackEnabled") return command["track"] == "video";
    if (type == "removeClips") {
        const auto ids = command["clipIds"].toArray();
        return std::any_of(clips.begin(), clips.end(), [&](const auto &entry) {
            const auto clip = entry.toObject();
            return clip["track"] == "video" && ids.contains(clip["id"]);
        });
    }
    static const QSet<QString> edits{"trim", "trimLeft", "trimRight", "split", "move", "remove",
                                     "setSpeed", "setClipEnabled", "setTransform"};
    const auto index = indexOfId(clips, command["clipId"].toString());
    return edits.contains(type) && index >= 0 && clips.at(index).toObject()["track"] == "video";
}

QJsonArray prepare(QJsonObject doc, const QJsonArray &commands, const QString &intent,
                   bool modelPlan, qint64 playhead, bool requireAssembly, bool allowEndAdjustment,
                   const QString &originalIntent, const QJsonObject &studiedRanges,const QJsonObject&frozenConstraints) {
    if (!doc["id"].isString()) return commands;
    const auto start = doc["clips"].toArray();
    const auto wholeSpec=frozenConstraints.value("wholePurpose").toObject();
    const auto ownerContext=originalIntent.isEmpty()?intent:originalIntent;
    const auto owner=frozenConstraints["derivedAudioOwner"].toString(ownerContext);
    const auto audioAuthority=DerivedAudioAuthority::ownerAuthority(owner,ownerContext);
    const bool exactImportedAudio=frozenConstraints["exactImportedAudioAuthority"].toBool();
    const bool hasPicture = !Edit::videoTimelineRanges(doc).isEmpty();
    const bool connect = (continuous(intent) || continuous(originalIntent)) && hasPicture;
    const bool noMusic=frozenConstraints["forbidNewMusic"].toBool(),noCaption=frozenConstraints["forbidNewCaption"].toBool(),
        noVoice=frozenConstraints["forbidNewVoice"].toBool(),noTransition=frozenConstraints["forbidNewTransition"].toBool(),
        protectedGain=frozenConstraints["sourceGainUnchanged"].toBool()||frozenConstraints["sourceSignalUnchanged"].toBool();
    const bool protectedRate=frozenConstraints["sourceRateUnchanged"].toBool()||frozenConstraints["sourceSignalUnchanged"].toBool();
    const bool protectedTimbre=frozenConstraints["sourceTimbreUnchanged"].toBool()||frozenConstraints["sourceSignalUnchanged"].toBool();
    const bool protectedTiming=frozenConstraints["speechCoverage"].toBool()||frozenConstraints["sourceSpanUnchanged"].toBool()||frozenConstraints["sourcePositionUnchanged"].toBool()||
        frozenConstraints["sourceTimelineDurationUnchanged"].toBool();
    const bool protectedGainCurve=protectedGain&&std::any_of(start.cbegin(),start.cend(),[](const auto&v){
        const auto c=v.toObject();
        const bool original=c["track"]=="video"||(c["track"]=="audio"&&!c["separatedFrom"].toString().isEmpty());
        return original&&(c["audioFadeInMs"].toInteger(c["fadeInMs"].toInteger())>0||
            c["audioFadeOutMs"].toInteger(c["fadeOutMs"].toInteger())>0||!c["mixEnvelope"].toArray().isEmpty());
    });
    const auto guardDynamic=[&](const QString&type){
        require(!(type=="cleanSpeech"&&(protectedTiming||protectedGainCurve)),
            "用户要求保留原声范围、位置或增益曲线，请先确认能否删减口播");
        require(!(type=="alignMusicBeats"&&(protectedTiming||protectedRate||protectedGainCurve)),
            "音乐卡点可能改变原声速度或时间，请先确认允许调整范围");
        require(!(type=="separateVocals"&&(protectedGain||protectedTimbre)),
            "用户要求原声信号不变，请先确认是否允许人声分离");
        require(!(type=="autoMixAudio"&&protectedGain),"用户要求原声音量不变，请勿自动混音修改原声");
        require(type!="autoMixAudio"||audioAuthority.mix,"本轮未授权全片混音");
    };
    // Explicit owner constraints outrank both heuristic defaults and model
    // preferences. Keep legitimate effects/narration requests independent.
    const bool music=audioAuthority.music&&!noMusic&&!exactImportedAudio&&!frozenConstraints["musicDeliveredThisTurn"].toBool();
    const bool transition=requestsTransition(intent)&&!noTransition;
    const bool preserveMusic = audioAuthority.preservedRoles.contains("music") || (!music && (keepsMusic(owner) ||
        containsAny(intent, {"其他不动", "其它不动", "其他内容保持", "其他保持", "其他都留着", "不改其他内容"})));
    QSet<QString> protectedMusicClips, protectedMusicAssets;
    if (preserveMusic)
        for (const auto &entry : start) {
            const auto clip = entry.toObject();
            if (clip["track"] != "audio" || clip["libraryAudioKind"] != "music" || clip["disabled"].toBool()) continue;
            protectedMusicClips.insert(clip["id"].toString());
            protectedMusicAssets.insert(clip["assetId"].toString());
        }
    const bool noDownloadedEffects = containsAny(intent, {"不要下载音效", "不要额外下载音效", "只用合成音效", "不下载音效"});
    const bool exactSourceTimes = specifiesSourceTimes(intent) || specifiesSourceTimes(originalIntent);
    const bool fitReviewTrim = modelPlan && !studiedRanges.isEmpty() && !originalIntent.isEmpty() &&
        !specifiesSourceTimes(originalIntent);
    const auto original = doc;
    QJsonArray resolved, deferred;
    QJsonObject beatAlignment;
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

    // Transition geometry must come from the simulated *post-edit*
    // timeline, never a pre-edit frame/source timestamp. Report concrete
    // eligible timeline cut positions; IDs of newly simulated split/assembly
    // rows are not stable until native execution, so use exact atMs instead.
    const auto transitionFailure=[&](const QJsonObject&command){
        QStringList at;
        for(const auto&cut:Transition::cuts(doc)){
            if(at.size()>=12)break;
            at.append(QString::number(cut.at));
        }
        const QString requested=command.value("atMs").isDouble()
            ? QStringLiteral(" 请求的剪后 atMs=%1。").arg(command["atMs"].toInteger())
            : QStringLiteral(" 指定的右侧镜头不是有效切点。");
        return QStringLiteral("转场需要两个相邻、启用的主轨画面。")+requested+
            (at.isEmpty()?QStringLiteral(" 当前剪后没有可用切点。只能在用户允许的范围内先切分或编排相邻镜头；否则询问用户。"):
                QStringLiteral(" 当前方案剪后有效切点 atMs（毫秒）：%1。请保留已有效的剪辑目标，仅使用这些交界重新规划转场，不为转场移动或删除受保护片段。").arg(at.join("、")));
    };
    static const QSet<QString> checked{
            "addClip", "assembleVideo", "closeVideoGaps", "trim", "trimLeft", "trimRight", "split", "splitAll",
            "move", "remove", "removeClips", "setClipEnabled", "setTrackEnabled", "setWorkRange", "setSpeed", "setTransform", "volume", "setLook", "setFade",
            "setAudioFade", "setAdjustments", "setAudioEffects", "detachAudio", "addSticker", "setSticker", "createGraphic", "framePicture", "setTransition"
        };
    const auto simulate = [&](QJsonObject command) {
        const auto type=command.value("type").toString();
        const auto clipId=command.value("clipId").toString();
        if(wholeSpec.value("selectedStyle")==true){
            // Limited native current-picture commands. Sound/other
            // components, export, arbitrary generation and whole-track
            // changes do not acquire authority from the style modifier.
            require(WholePurpose::selectedStyleCommand(wholeSpec,command),"本轮所选风格仅授权当前主画面与明确转场");
        }
        require(!(noMusic&&type=="addLibraryAudio"&&command["kind"]=="music"),"用户明确禁止新配乐，请保留原声和其他剪辑目标");
        require(!(noVoice&&(type=="narrate"||type=="readClip")),"用户明确禁止新增旁白，请勿生成配音");
        require(!(noCaption&&type=="subtitle"&&clipId.isEmpty()),"用户明确禁止新增字幕");
        require(!(noTransition&&type=="setTransition"&&command["transitionId"]!="none"),"用户明确禁止新增转场");
        guardDynamic(type);
        require(DerivedAudioAuthority::commandAllowed(audioAuthority,command,doc,exactImportedAudio),"本轮未授权新增音频或全片混音");
        // Explicit no-caption overrides a narration's implicit generated
        // caption default, without removing the requested spoken text.
        if(noCaption&&type=="narrate")command["caption"]=false;
        if (!clipId.isEmpty()) {
            const auto clips = doc["clips"].toArray();
            const auto clipIndex = indexOfId(clips, clipId);
            require(clipIndex >= 0, QStringLiteral("方案引用了已移除或不存在的片段（%1）。请在删除前完成属性修改，或在添加替换镜头时直接设置其属性。").arg(type));
            if (fitReviewTrim && type == "trim")
                command = fitReviewedTrim(doc, clips.at(clipIndex).toObject(), command, studiedRanges);
        }

        if (type == "removeClips") {
            const auto ids = command["clipIds"].toArray();
            require(!ids.isEmpty() && ids.size() <= 1000 && (!command.contains("ripple") || command["ripple"].isBool()),
                    "批量删除需要一组现有片段编号，ripple 只能填布尔值");
            for (const auto &value : ids)
                require(!protectedMusicClips.contains(value.toString()), "批量删除包含用户要求保留的配乐");
        } else if (type == "setTrackEnabled") {
            const auto track = command["track"].toString(), lane = command["videoLane"].toString();
            const auto clips = doc["clips"].toArray();
            require(std::any_of(clips.begin(), clips.end(), [&](const auto &entry) {
                const auto clip = entry.toObject();
                return clip["track"] == track && clip["videoLane"].toString() == lane;
            }), "要隐藏或恢复的轨道在当前项目中没有片段");
            require(track != "audio" || command["enabled"].toBool() || protectedMusicClips.isEmpty(),
                    "隐藏音轨会同时隐藏用户要求保留的配乐");
        } else if (type == "setWorkRange") {
            require(command["clear"].toBool() || command["inMs"].isDouble() || command["outMs"].isDouble(),
                    "导出选区需要入点 inMs、出点 outMs 或 clear:true");
        }
        if (type == "assembleVideo" && !exactSourceTimes)
            command["segments"] = fitSourceRanges(doc, command.value("segments").toArray());
        if (type == "createMotionGraphic") {
            const auto draft = MotionGraphics::plan(doc,command);
            const auto material = MotionGraphics::placeholder(doc,draft,newId());
            Edit::apply(doc,"placeMotionClip",{{"command",command},{"asset",material}});
            command["motion"]=draft["motion"];
        }
        if(type=="setTransition"){
            const auto right=command.value("rightClipId").toString();
            const auto at=command.value("atMs").toInteger(-1);
            const bool hasAt=command.contains("atMs");
            const auto tolerance=(1000/qBound(1,doc["fps"].toInt(30),120)+1)/2;
            const auto eligible=Transition::cuts(doc);
            const Transition::Cut*chosen=nullptr;
            if(!hasAt||(at>=0&&at<=std::numeric_limits<qint32>::max())){
                for(const auto&cut:eligible){
                    if((!right.isEmpty()&&cut.rightId!=right)||(hasAt&&qAbs(cut.at-at)>tolerance)||
                        (right.isEmpty()&&!hasAt))continue;
                    if(!chosen||(!hasAt?false:qAbs(cut.at-at)<qAbs(chosen->at-at)))chosen=&cut;
                }
            }
            require(chosen,transitionFailure(command));
            // Both locators, when supplied, must agree. Never silently move
            // a transition to a different adjacent clip after a bad plan.
            command["atMs"]=chosen->at;
        }
        if (checked.contains(type)) {
            if (Edit::applyTimelineAction(doc, type, command).isEmpty()) Edit::apply(doc, type, command);
        }
        if(wholeSpec.value("selectedStyle")==true)
            require(WholePurpose::selectedStyleStepResult(wholeSpec,original,doc),"本轮所选风格不得修改其他轨道或素材、超出原片范围");
        resolved.append(command);
    };
    const auto validatePicture = [&] {
        if (connect && !Edit::videoGaps(doc).isEmpty())
            simulate({{"type", "closeVideoGaps"}});
        if (connect) {
            require(!Edit::videoTimelineRanges(doc).isEmpty(), "成片必须保留画面");
            require(Edit::videoGaps(doc).isEmpty(), "剪辑方案仍有无画面空白，请校正镜头的剪后位置");
        }
        const auto typedTotal=wholeSpec.value("totalDuration").toObject();
        const auto [minimum, maximum] = wholeSpec.isEmpty()?durationGoal(originalIntent.isEmpty()?intent:originalIntent):
            qMakePair(typedTotal.value("minMs").toInteger(),typedTotal.value("maxMs").toInteger());
        if ((!requireAssembly && originalIntent.isEmpty()) || maximum <= 0 || !hasPicture) return;
        const auto ranges = Edit::videoTimelineRanges(doc);
        const auto measured = ranges.isEmpty() ? 0 : ranges.last().second;
        if (measured >= minimum && measured <= maximum) return;
        const auto adjustment = wholeSpec.isEmpty() && allowEndAdjustment && !exactSourceTimes && lastPicture >= 0
            ? fitLastShot(original, doc, measured, minimum, maximum) : QJsonObject{};
        if (!adjustment.isEmpty()) {
            const auto clipId = adjustment["clipId"].toString();
            auto previous = resolved.isEmpty() ? QJsonObject{} : resolved.last().toObject();
            if (previous.value("type") == "assembleVideo") {
                auto segments = previous.value("segments").toArray();
                auto segment = segments.last().toObject();
                segment["inMs"] = adjustment["inMs"];
                segment["durationMs"] = adjustment["durationMs"];
                segments[segments.size() - 1] = segment;
                previous["segments"] = segments;
                const auto position = resolved.size() - 1;
                simulate(adjustment);
                resolved.removeLast();
                resolved[position] = previous;
                return;
            }
            if (indexOfId(start, clipId) >= 0) {
                simulate(adjustment);
                return;
            }
        }
        require(false, QString("方案画面长度为 %1 毫秒，超出目标 %2 至 %3 毫秒。请选择足够的有效镜头，用 assembleVideo 连续排布。")
            .arg(measured).arg(minimum).arg(maximum));
    };
    if (lastPicture < 0) validatePicture();
    for (qsizetype index = 0; index < commands.size(); ++index) {
        const auto command = commands.at(index).toObject();
        const auto type = command["type"].toString();
        if (type == "addLibraryAudio" && ((preserveMusic && !audioAuthority.music && command["kind"] == "music") ||
                                         (noDownloadedEffects && command["kind"] == "effect"))) continue;
        if (type == "addClip" && protectedMusicAssets.contains(command["assetId"].toString())&& !audioAuthority.music&&!exactImportedAudio) continue;
        if (protectedMusicClips.contains(command["clipId"].toString()) &&
            (type == "remove" || type == "setClipEnabled" || type == "move" || type == "trim" || type == "setSpeed")) continue;
        if (type == "alignMusicBeats") beatAlignment = command;
        else if (index <= lastPicture && (type == "addLibraryAudio" || type == "setTransition")) deferred.append(command);
        else simulate(command);
        if (index == lastPicture) validatePicture();
    }
    for (const auto &value : deferred) simulate(value.toObject());
    if (!studiedRanges.isEmpty() && lastPicture >= 0 && !requestsReplay(originalIntent.isEmpty() ? intent : originalIntent))
        verifyDistinctSourceRanges(doc);
    if (transition && !hasCommand(resolved, "setTransition")) {
        const auto cuts = Transition::cuts(doc);
        require(!cuts.isEmpty(),transitionFailure(QJsonObject{}));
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
    if(!containsAny(intent,{"不要卡点","不用卡点","别卡点"})){
        const auto existing=doc["clips"].toArray();
        const bool backing=std::any_of(existing.cbegin(),existing.cend(),[](const auto&v){
            const auto c=v.toObject();return c["track"]=="audio"&&c["libraryAudioKind"]=="music"&&!c["disabled"].toBool();
        });
        // No NEW music does not forbid explicitly aligning to existing music.
        if(!beatAlignment.isEmpty()){guardDynamic("alignMusicBeats");resolved.append(beatAlignment);}
        else if((!noMusic||backing)&&containsAny(intent,{"音乐卡点","做卡点","卡点","踩点","卡拍"})){
            guardDynamic("alignMusicBeats");resolved.append(QJsonObject{{"type","alignMusicBeats"}});
        }
    }
    if (!hasCommand(resolved, "cleanSpeech") && containsAny(intent, {"精简口播", "口播剪", "剪口播", "剪一下口播",
                    "剪掉停顿", "去掉停顿", "去语气词", "去掉语气词", "剪掉语气词", "口播顺一点"}) &&
        !containsAny(intent, {"不剪口播", "不要剪口播", "保留停顿", "不要去"})){
        guardDynamic("cleanSpeech");resolved.append(QJsonObject{{"type", "cleanSpeech"}, {"removeFillers", true}});
    }
    // The legacy product path writes directly after this simulation. Verify
    // explicit no-addition/strict source-signal constraints now as well as
    // the isolated creative path's later real publication proof. Only
    // independently known constraints are included, not generic fuzzy
    // target preservation or assumptions about generated materials.
    QJsonObject preflightProtection;
    for(auto key:{"forbidNewMusic","forbidNewCaption","forbidNewVoice","forbidNewTransition","keepSourceSound","sourceGainUnchanged",
        "sourceSignalUnchanged","sourceRateUnchanged","sourceTimbreUnchanged","sourceSpanUnchanged",
        "sourceTimelineDurationUnchanged","sourcePositionUnchanged","sourceSoundConflict"})
        if(frozenConstraints[key].toBool())preflightProtection[key]=true;
    if(!preflightProtection.isEmpty())CreativeAuthority::verifyProtected(preflightProtection,original,doc);
    DerivedAudioAuthority::verifyProtectedRows(audioAuthority,original,doc);
    if(frozenConstraints["optionalVoicePeerHash"].isString()){
        const auto peerHash=frozenConstraints["optionalVoicePeerHash"].toString();
        require(OptionalVoiceAuthority::samePeers(original,peerHash)&&OptionalVoiceAuthority::samePeers(doc,peerHash),
            "可选旁白保护的原有声音或字幕已变化");
    }
    if(audioAuthority.mix&&!protectedGain&&!hasCommand(resolved, "autoMixAudio"))
        resolved.append(QJsonObject{{"type","autoMixAudio"},{"prioritizeDialogue",
            containsAny(owner,{"突出对白","对白优先","保留对白","口播清楚","口播优先","采访原声"})}});
    if (!hasCommand(resolved, "unifyPicture") && containsAny(intent, {"统一色调", "画面色调统一", "匹配色调", "画面统一", "统一画面"}))
        resolved.append(QJsonObject{{"type", "unifyPicture"}});
    // FINAL native shadow: after all existing derived command generation.
    // An ordinary whole certificate cannot authorize an unsimulated
    // structural operation, an implicit new component or another project.
    if(!wholeSpec.isEmpty()){
        for(auto v:resolved){
            const auto c=v.toObject();const auto type=c.value("type").toString();
            const bool exportOnly=type=="export"&&wholeSpec.value("exportAllowed").toBool();
            // Existing native picture matching only emits setAdjustments /
            // framePicture. The exact current color-match request is a
            // structural identity, with a second actual measured-value
            // shadow/CAS immediately before its native property write.
            const bool appearance=type=="unifyPicture"&&wholeSpec.value("appearanceMatch").toBool()&&
                wholeSpec.value("nativeProtection").toObject().value("protectedIds").toArray().isEmpty()&&
                c.size()==1;
            require((checked.contains(type)&&type!="setWorkRange")||exportOnly||appearance,"整片方案含未能完整预检的操作");
        }
        WholePurpose::verifyPicture(wholeSpec,original,doc);
    }
    return resolved;
}
}
