#include "audiocatalog.h"
#include "editplan.h"
#include "editorskills.h"
#include "core/transitions.h"
#include "media/generatedsound.h"
#include "common.h"
#include "core/diagnostics.h"
#include "media/finishanalysis.h"
#include "media/motiongraphics.h"
#include "core/exportselection.h"
#include "core/analysisinput.h"
#include "core/sourceanalysis.h"
#include "core/projectnaming.h"
#include "core/managercontext.h"
#include "core/edits.h"
#include "core/files.h"
#include "media/mediaengine.h"
#include "media/audiotiming.h"
#include "media/stickers.h"
#include "studio.h"
#include <QFile>
#include <QFutureWatcher>
#include <QSettings>
#include <QTimer>
#include <QtConcurrent>
#include <algorithm>
#include <cmath>
#include <limits>
#ifdef Q_OS_WIN
#include <windows.h>
#else
#include <sys/stat.h>
#endif

namespace {
bool wantsSourceVoice(const QString &prompt) {
    if (containsAny(prompt, {"不要克隆", "不用克隆", "不克隆", "别克隆"})) return false;
    if (prompt.contains("克隆") && containsAny(prompt, {"素材", "原片", "原声", "原来的声音", "原来的音色"})) return true;
    static const QRegularExpression originalTone(QStringLiteral(
        R"((?:使用|沿用|用|换成|换为)[^。！？\n]{0,28}(?:素材|原片|原视频)[^。！？\n]{0,18}音色)"));
    static const QRegularExpression originalDub(QStringLiteral(
        R"((?:使用|沿用|用|以)[^。！？
]{0,18}(?:原(?:来|版|始|有)?素材|原片|原视频)[^。！？
]{0,22}(?:配音|声音|人声|口播)[^。！？
]{0,24}(?:旁白|解说|作为参考|做参考))"));
    return originalTone.match(prompt).hasMatch() || originalDub.match(prompt).hasMatch();
}

bool optionalSourceNarration(const QString &intent) {
    static const QRegularExpression conditional(QStringLiteral(
        R"((?:如果需要|如果有必要|若需要|如需|如有需要|必要时|需要[^。！？\n]{0,30}才)[^。！？\n]{0,64}克隆)"));
    return conditional.match(intent).hasMatch() &&
        !containsAny(intent, {"必须补写", "必须补配", "必须新增旁白", "必须加旁白", "必须生成旁白", "必须生成配音",
                              "必须新生成", "一定要加旁白", "一定要配音"});
}

QJsonObject voiceReferenceKey(const QJsonObject &reference) {
    if (reference.isEmpty()) return {};
    return {{"assetId", reference["assetId"]}, {"startMs", reference["startMs"]}, {"endMs", reference["endMs"]}};
}

QJsonObject comparableCommand(const QJsonObject &command) {
    QJsonObject result;
    for (auto i = command.constBegin(); i != command.constEnd(); ++i)
        if (!i.value().isNull() && !i.value().isUndefined() && i.key() != "stepId")
            result.insert(i.key(), i.value());
    return result;
}

QString connectedSpeech(const QJsonArray &lines) {
    QStringList clauses;
    for (const auto &value : lines) {
        auto clause = value.toString().trimmed();
        while (!clause.isEmpty() && QStringLiteral("。！？!?；;，,").contains(clause.back())) clause.chop(1);
        if (!clause.isEmpty()) clauses.append(clause);
    }
    return clauses.join(QStringLiteral("，")) + QStringLiteral("。");
}

QJsonArray applyRequestedParagraphGroups(const QJsonObject &document, const QJsonArray &commands, const QString &intent) {
    static const QRegularExpression groupRule(QStringLiteral(
        R"((?:^|[，,。；！\n])\s*(?:请)?\s*(?:把|将)?\s*([前后])\s*(\d{1,2}|[一二两三四五六七八九十])\s*句[^，。！？；\n]{0,12}(?:同一|一)段)"));
    const auto count = [](const QString &text) {
        if (text == "两") return 2;
        if (text.size() == 1) {
            const auto digit = QStringLiteral("一二三四五六七八九十").indexOf(text);
            if (digit >= 0) return int(digit) + 1;
        }
        return text.toInt();
    };
    int firstCount = 0, lastCount = 0;
    auto matches = groupRule.globalMatch(intent);
    while (matches.hasNext()) {
        const auto match = matches.next();
        (match.captured(1) == "前" ? firstCount : lastCount) = count(match.captured(2));
    }
    if (firstCount < 2 || firstCount > 12 || lastCount < 2 || lastCount > 12) return commands;
    QList<QJsonObject> voices;
    for (const auto &entry : document["clips"].toArray()) {
        const auto voice = entry.toObject();
        if (voice["track"] == "voice" && !voice["disabled"].toBool()) voices.append(voice);
    }
    if (firstCount + lastCount > voices.size()) return commands;
    std::stable_sort(voices.begin(), voices.end(), [](const auto &a, const auto &b) {
        return a["startMs"].toInteger() < b["startMs"].toInteger();
    });
    QJsonObject modelChoice;
    for (const auto &entry : commands) {
        const auto command = entry.toObject();
        if (command["type"] == "narrate" && !command["replaceVoiceClipIds"].toArray().isEmpty()) {
            modelChoice = command;
            break;
        }
    }
    const auto paragraph = [&](int from, int count) {
        QJsonArray ids, lines;
        for (int i = from; i < from + count; ++i) {
            ids.append(voices.at(i)["id"]);
            lines.append(voices.at(i)["text"]);
        }
        auto result = modelChoice;
        result["type"] = "narrate";
        result["replaceVoiceClipIds"] = ids;
        result["captionLines"] = lines;
        result["text"] = connectedSpeech(lines);
        return result;
    };
    QJsonArray result{paragraph(0, firstCount), paragraph(int(voices.size()) - lastCount, lastCount)};
    for (const auto &entry : commands)
        if (entry.toObject()["replaceVoiceClipIds"].toArray().isEmpty()) result.append(entry);
    return result;
}

QJsonArray prepareVoiceParagraphs(const QJsonObject &document, const QJsonArray &commands, bool keepWords) {
    const auto clips = document["clips"].toArray();
    QSet<QString> replaced, voices;
    QJsonArray adjusted;
    for (const auto &entry : commands) {
        auto command = entry.toObject();
        const auto ids = command["replaceVoiceClipIds"].toArray();
        if (command["type"] == "narrate" && !ids.isEmpty()) {
            require(command["captionLines"].toArray().size() >= 2, "连贯旁白需要提供分行字幕 captionLines");
            qint64 first = std::numeric_limits<qint64>::max(), last = -1, originalEnd = 0;
            QList<QJsonObject> group;
            for (const auto &value : ids) {
                const auto id = value.toString();
                const auto pair = Edit::speechClips(document, id);
                const auto voice = pair["voice"].toObject();
                require(!id.isEmpty() && voice["id"] == id && !voices.contains(id),
                        "每段旁白只能替换本组现有的配音，不能重复引用同一段");
                voices.insert(id);
                group.append(voice);
                replaced.insert(id);
                const auto caption = pair["caption"].toObject()["id"].toString();
                if (!caption.isEmpty()) replaced.insert(caption);
                for (const auto &row : clips) {
                    const auto child = row.toObject();
                    if (child["paragraphVoiceId"] == id) replaced.insert(child["id"].toString());
                }
                first = qMin(first, voice["startMs"].toInteger());
                last = qMax(last, voice["startMs"].toInteger());
                originalEnd = qMax(originalEnd, voice["startMs"].toInteger() + voice["durationMs"].toInteger());
            }
            auto slot = Edit::videoCueDuration(document, first, 30000);
            if (Edit::videoTimelineRanges(document).isEmpty()) slot = originalEnd - first;
            for (const auto &row : clips) {
                const auto voice = row.toObject();
                if (voice["track"] != "voice" || voice["disabled"].toBool() || ids.contains(voice["id"])) continue;
                const auto at = voice["startMs"].toInteger();
                require(at < first || at > last, "合并的语句中间还有其他旁白，请按相邻段落分组");
                if (at > last) slot = qMin(slot, at - first);
            }
            require(slot >= 500, "这一组旁白没有可用的连续时间，请重新选择段落");
            command["startMs"] = first;
            command["durationMs"] = slot;
            if (keepWords && group.size() >= 2) {
                std::stable_sort(group.begin(), group.end(), [](const auto &a, const auto &b) {
                    return a["startMs"].toInteger() < b["startMs"].toInteger();
                });
                QJsonArray lines;
                for (const auto &voice : group) lines.append(voice["text"]);
                command["captionLines"] = lines;
            }
            command["text"] = connectedSpeech(command["captionLines"].toArray());
        }
        adjusted.append(command);
    }
    if (replaced.isEmpty()) return adjusted;
    QJsonArray safe;
    for (const auto &entry : adjusted) {
        auto command = entry.toObject();
        const auto type = command["type"].toString();
        if ((type == "remove" || type == "readClip") && replaced.contains(command["clipId"].toString()))
            continue;
        if (type == "removeClips") {
            QJsonArray independent;
            for (const auto &id : command["clipIds"].toArray())
                if (!replaced.contains(id.toString())) independent.append(id);
            if (independent.isEmpty()) continue;
            command["clipIds"] = independent;
        }
        safe.append(command);
    }
    return safe;
}

QJsonArray groupNewNarrations(const QJsonArray &commands) {
    QJsonArray grouped;
    for (const auto &entry : commands) {
        auto next = entry.toObject();
        if (grouped.isEmpty() || next["type"] != "narrate" || !next["caption"].toBool(true) ||
            !next["replaceVoiceClipIds"].toArray().isEmpty() || next["captionLines"].isArray()) {
            grouped.append(entry);
            continue;
        }
        auto current = grouped.last().toObject();
        const auto start = current["startMs"].toInteger(), end = current["startMs"].toInteger() + current["durationMs"].toInteger();
        const auto nextStart = next["startMs"].toInteger(), nextEnd = nextStart + next["durationMs"].toInteger();
        const auto sameVoice = [](const QJsonObject &command) {
            return comparableCommand(without(command, {"text", "startMs", "durationMs", "captionLines"}));
        };
        if (current["captionLines"].toArray().size() >= 12 || sameVoice(current) != sameVoice(next) || nextStart < end || nextStart - end > 850 ||
            nextEnd - start > 14000 || current["text"].toString().size() + next["text"].toString().size() > 95 ||
            current["text"].toString().size() > 48 && !current["captionLines"].isArray() || next["text"].toString().size() > 48) {
            grouped.append(entry);
            continue;
        }
        auto lines = current["captionLines"].toArray();
        if (lines.isEmpty()) lines.append(current["text"]);
        lines.append(next["text"]);
        current["captionLines"] = lines;
        current["text"] = connectedSpeech(lines);
        current["durationMs"] = nextEnd - start;
        grouped[grouped.size() - 1] = current;
    }
    return grouped;
}

qint64 narrationWindowEnd(const QJsonArray &commands, qsizetype index, qint64 pictureEnd) {
    const auto at = commands.at(index).toObject()["startMs"].toInteger();
    for (const auto &entry : commands) {
        const auto next = entry.toObject();
        if (next["type"] == "narrate" && next["startMs"].toInteger() > at)
            pictureEnd = qMin(pictureEnd, next["startMs"].toInteger());
    }
    return pictureEnd;
}

void checkRebuildNarrationSchedule(const QJsonObject &document, const QJsonArray &commands) {
    qint64 pictureEnd = Edit::filmEnd(document);
    for (const auto &entry : commands) {
        const auto command = entry.toObject();
        if (command["type"] != "assembleVideo") continue;
        pictureEnd = 0;
        for (const auto &segment : command["segments"].toArray())
            pictureEnd += segment.toObject()["durationMs"].toInteger();
    }
    if (pictureEnd <= 0) return;
    QStringList overfull;
    static const QRegularExpression written(QStringLiteral(R"([^\p{L}\p{N}]+)"));
    for (qsizetype i = 0; i < commands.size(); ++i) {
        const auto command = commands.at(i).toObject();
        if (command["type"] != "narrate" || !command["startMs"].isDouble() ||
            !command["replaceVoiceClipIds"].toArray().isEmpty()) continue;
        const auto start = command["startMs"].toInteger();
        const auto seconds = qMax(0., (narrationWindowEnd(commands, i, pictureEnd) - start) / 1000.);
        const auto spoken = command["text"].toString().remove(written).size();
        const auto budget = qMax(0, int((seconds - .25) * 4.2));
        if (spoken > budget) overfull << QStringLiteral("%1 秒开始的一段有 %2 字，只容得下约 %3 字")
            .arg(QString::number(start / 1000., 'f', 2)).arg(spoken).arg(budget);
    }
    require(overfull.isEmpty(), QStringLiteral("旁白合成前时长校验 · 主轨 %1 秒 · %2。编写两至三段简短的连贯旁白，缩短或重排这些段落并留出停顿。")
        .arg(QString::number(pictureEnd / 1000., 'f', 2), overfull.join(QStringLiteral("；"))));
}

QJsonObject explicitTimedSubtitle(const QString &intent) {
    static const QRegularExpression quoteFirst(QStringLiteral(
        R"caption((?:^|[。；，,！\n])\s*(?:请帮我|帮我|请)?\s*先?\s*(?:在|从)\s*(\d+(?:\.\d+)?)\s*秒(?:钟|处)?\s*(?:加上|添加|新增|加|放上)\s*(?:一[条行段个])?\s*[「“『"]([^」”』"\r\n]{1,80})[」”』"]\s*字幕)caption"));
    static const QRegularExpression kindFirst(QStringLiteral(
        R"caption((?:^|[。；，,！\n])\s*(?:请帮我|帮我|请)?\s*先?\s*(?:在|从)\s*(\d+(?:\.\d+)?)\s*秒(?:钟|处)?\s*(?:加上|添加|新增|加|放上)\s*(?:一[条行段个])?\s*字幕\s*[:：]?\s*[「“『"]([^」”』"\r\n]{1,80})[」”』"])caption"));
    auto match = quoteFirst.match(intent);
    if (!match.hasMatch()) match = kindFirst.match(intent);
    if (!match.hasMatch()) return {};
    const auto seconds = match.captured(1).toDouble();
    if (!std::isfinite(seconds) || seconds > 86400) return {};
    const auto text = match.captured(2).trimmed();
    if (text.isEmpty()) return {};
    const auto length = qBound(700, int(text.toUcs4().size()) * 220, 4000);
    return {{"type", "subtitle"}, {"startMs", qRound64(seconds * 1000)}, {"durationMs", length}, {"text", text}};
}

QJsonArray enforceTimedSubtitle(const QJsonObject &document, const QJsonArray &commands, const QJsonObject &subtitle) {
    if (subtitle.isEmpty()) return commands;
    const auto clips = document["clips"].toArray();
    bool present = std::any_of(clips.cbegin(), clips.cend(), [&](const auto &entry) {
        const auto clip = entry.toObject();
        return clip["track"] == "subtitle" && clip["text"] == subtitle["text"] && clip["startMs"] == subtitle["startMs"];
    });
    QJsonArray verified;
    for (const auto &entry : commands) {
        const auto command = entry.toObject();
        const auto type = command["type"].toString();
        const bool candidate =
            (type == "subtitle" && command["clipId"].toString().isEmpty() && command["text"] == subtitle["text"]) ||
            (type == "addSticker" && command["stickerText"] == subtitle["text"]) ||
            (type == "createGraphic" && command["graphic"].toObject()["title"] == subtitle["text"]);
        if (!candidate) {
            verified.append(entry);
        } else if (!present) {
            auto edit = type == "subtitle" ? command : subtitle;
            edit["startMs"] = subtitle["startMs"];
            if (command["durationMs"].toInteger() > 0) edit["durationMs"] = command["durationMs"];
            verified.append(edit);
            present = true;
        }
    }
    if (!present) verified.prepend(subtitle);
    return verified;
}

QJsonObject sourceVoiceReference(const Store &store, const QJsonObject &job, const QJsonObject &reference) {
    const auto chosen = job["originalVoice"].toObject();
    if (!chosen.isEmpty() && voiceReferenceKey(chosen) == voiceReferenceKey(reference) &&
        chosen["signature"].toString() == analysisFileSignature(chosen["path"].toString())) return chosen;
    const auto id = reference["assetId"].toString();
    const auto start = reference["startMs"].toInteger(-1), end = reference["endMs"].toInteger(-1);
    for (const auto &entry : job["analysis"].toArray()) {
        const auto row = entry.toObject();
        const auto path = row["path"].toString();
        if (row["assetId"] != id || row["signature"].toString().isEmpty() || row["signature"] != analysisFileSignature(path)) continue;
        const auto audio = store.get(SourceAnalysis::dataSpace, row["ref"].toString())["audio"].toObject();
        for (const auto &value : AudioTiming::voiceReferences(audio)) {
            auto cue = value.toObject();
            if (cue["startMs"].toInteger() != start || cue["endMs"].toInteger() != end) continue;
            cue["path"] = path;
            cue["assetId"] = id;
            cue["assetName"] = QFileInfo(path).fileName().left(100);
            return cue;
        }
    }
    return {};
}

QJsonArray validatedNarration(const Store &store, const QJsonObject &job, const QJsonArray &commands,
                              const QString &intent, int &omittedCount) {
    const bool needsSourceVoice = wantsSourceVoice(intent);
    const bool optional = needsSourceVoice && optionalSourceNarration(intent);
    const auto choice = voiceReferenceKey(job["originalVoice"].toObject());
    QJsonArray supported, skipped;
    for (const auto &entry : commands) {
        auto command = entry.toObject();
        const bool speech = command["type"] == "readClip" || command["type"] == "narrate";
        if (!speech || (!needsSourceVoice && !command["sourceVoice"].isObject())) {
            supported.append(entry);
            continue;
        }
        if (needsSourceVoice && !choice.isEmpty()) command["sourceVoice"] = choice;
        if (!sourceVoiceReference(store, job, command["sourceVoice"].toObject()).isEmpty()) {
            command.remove("voicePreset");
            command.remove("styleId");
            supported.append(command);
            continue;
        }
        if (optional) {
            skipped.append(entry);
            continue;
        }
        require(false, QStringLiteral("未取得已核对的原片单人参考音色，请使用已提供的原片参考区间"));
    }
    omittedCount = skipped.size();
    if (skipped.isEmpty()) return supported;
    QJsonArray result;
    for (const auto &entry : supported) {
        const auto caption = entry.toObject();
        const auto text = caption["text"].toString().simplified();
        const bool paired = caption["type"] == "subtitle" && caption["clipId"].toString().isEmpty() &&
            !text.isEmpty() && std::any_of(skipped.cbegin(), skipped.cend(), [&](const QJsonValue &value) {
                const auto narration = value.toObject();
                return narration["type"] == "narrate" && narration["text"].toString().simplified() == text &&
                    qAbs(narration["startMs"].toInteger() - caption["startMs"].toInteger()) <= 50;
            });
        if (!paired) result.append(entry);
    }
    return result;
}

QString commandLabel(const QJsonObject &command) {
    const auto type = command["type"].toString();
    if (type == "subtitle")
        return command["clipId"].toString().isEmpty() ? QStringLiteral("添加字幕") : QStringLiteral("编辑字幕");
    static const QHash<QString, QString> labels{
        {"rename", "更新项目名称"}, {"readClip", "朗读已有片段"}, {"narrate", "生成旁白"},
        {"split", "分割片段"}, {"splitAll", "分割片段"}, {"trim", "裁剪片段"},
        {"trimLeft", "裁剪片段"}, {"trimRight", "裁剪片段"}, {"move", "移动片段"},
        {"remove", "删除片段"}, {"removeClips", "批量删除片段"}, {"setTrackEnabled", "调整轨道启用状态"},
        {"setWorkRange", "调整导出选区"}, {"setTransform", "调整画面位置和大小"}, {"setSpeed", "调整播放速度"},
        {"setAdjustments", "调整画面色彩"}, {"setAudioEffects", "调整音效"}, {"setAudioFade", "调整音频淡入淡出"},
        {"addMarker", "添加时间线标记"}, {"detachAudio", "分离视频原声"}, {"separateVocals", "分离人声和背景声"},
        {"addSticker", "添加贴纸"}, {"setSticker", "调整贴纸"},
        {"setClipEnabled", "调整片段启用状态"}, {"selectStyle", "选择剪辑风格"}, {"selectConnection", "切换模型连接"},
        {"delegateEdits", "安排剪辑助手"}, {"learnStyle", "学习剪辑风格"}, {"reportSettings", "查看应用设置"},
        {"renameProject", "重命名项目"}, {"addSource", "添加素材目录"}, {"removeSource", "移除素材目录"}, {"setAutoMemory", "调整记忆设置"},
        {"nameProjectsFromVideo", "按视频画面命名"}, {"organizeProjects", "归类项目"},
        {"setOutputDirectory", "设置导出目录"}, {"setAppearance", "调整界面外观"}, {"saveStyle", "保存剪辑风格"},
        {"deleteMemory", "移除本地记忆"}, {"listSources", "查看素材目录"}, {"setLook", "调整滤镜"},
        {"setFade", "调整画面淡入淡出"}, {"newProject", "新建项目"}, {"addFolder", "新建文件夹"},
        {"makeProxy", "生成代理素材"}, {"relinkAsset", "重新关联素材"}, {"trashProject", "移到最近删除"},
        {"restoreProject", "恢复项目"}, {"openProject", "打开项目"}, {"moveProject", "移动项目到文件夹"},
        {"favorite", "调整项目收藏"}, {"setStyleDimensions", "应用风格设置"}, {"resize", "调整画布设置"},
        {"addClip", "添加片段"}, {"assembleVideo", "连续编排主轨镜头"}, {"setTransition", "布置切点转场"},
        {"closeVideoGaps", "收拢无画面空白"}, {"alignMusicBeats", "分析音乐节拍"}, {"cleanSpeech", "整理口播节奏"},
        {"createMotionGraphic","渲染动画素材"}, {"createGraphic", "生成贴纸或图表"}, {"generateSound", "合成音效"}, {"addLibraryAudio", "正在匹配音频素材"},
        {"undo", "撤销编辑"}, {"redo", "重做编辑"}, {"undoRound", "撤销整轮剪辑"},
        {"listProjects", "查看项目列表"}, {"history", "查看编辑历史"}, {"listStyles", "查看剪辑风格"},
        {"listMemory", "查看本地记忆"}, {"listConnections", "查看模型连接"}, {"usage", "查看用量统计"},
        {"search", "查找素材"}, {"volume", "调整音量"}, {"import", "导入素材"},
        {"export", "导出成片"}, {"remember", "保存剪辑偏好"},
    };
    return labels.value(type, QStringLiteral("处理剪辑指令"));
}
QString assistantStageLabel(const QJsonObject &job) {
    const auto stage = job["stage"].toString();
    if (stage == "manage") return job["phase"].toString("安排任务");
    if (stage == "awaitAnalysis") return QStringLiteral("等待项目的画面分析");
    if (stage == "prepare") return QStringLiteral("读取素材");
    if (stage == "analyze") return QStringLiteral("分析画面");
    if (stage == "plan")
        return job["handlingGuides"].toBool() ? QStringLiteral("根据引导调整计划") : QStringLiteral("生成剪辑计划");
    if (stage == "review" || stage == "expertReview") return job["phase"].toString("正在复检成片");
    if (stage == "export") return QStringLiteral("导出成片");
    return QStringLiteral("执行剪辑操作");
}
QString commandDetail(const QJsonObject &command) {
    QStringList parts;
    const auto time = [](qint64 ms) {
        return QString::number(ms / 1000., 'f', 2) + QStringLiteral(" 秒");
    };
    const auto point = command.contains("startMs") ? command["startMs"] : command["atMs"];
    if (point.isDouble()) parts << QStringLiteral("时间线 ") + time(point.toInteger());
    if (command["durationMs"].isDouble()) parts << QStringLiteral("时长 ") + time(command["durationMs"].toInteger());
    if (command["speed"].isDouble()) parts << QString::number(command["speed"].toDouble()) + QStringLiteral(" 倍速");
    const auto type = command["type"].toString();
    if (type == "narrate" || type == "subtitle")
        parts << command["text"].toString().simplified().left(96);
    return parts.join(QStringLiteral(" · "));
}
void mergeCaptionStyle(QJsonObject &target, const QJsonObject &defaults, const QJsonObject &overrides) {
    for (const auto key : Edit::captionAppearanceKeys) {
        if (overrides.contains(key))
            target[key] = overrides[key];
        else if (defaults.contains(key))
            target[key] = defaults[key];
    }
    for (const auto &[absolute, relative] : {
             std::pair{"fontSize", "fontSizeRatio"}, {"outlineWidth", "outlineWidthRatio"},
             {"verticalAlign", "captionX"}, {"verticalAlign", "captionY"}}) {
        if (overrides.contains(absolute) && !overrides.contains(relative))
            target.remove(relative);
    }
}
QString fingerprint(const QString &path) {
#ifdef Q_OS_WIN
    const auto native = QDir::toNativeSeparators(path).toStdWString();
    const HANDLE handle = CreateFileW(native.c_str(), FILE_READ_ATTRIBUTES,
                                      FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                      nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (handle == INVALID_HANDLE_VALUE)
        return {};
    BY_HANDLE_FILE_INFORMATION info{};
    const bool ok = GetFileInformationByHandle(handle, &info);
    CloseHandle(handle);
    if (!ok || (info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY))
        return {};
    const quint64 index = (quint64(info.nFileIndexHigh) << 32) | info.nFileIndexLow;
    const quint64 bytes = (quint64(info.nFileSizeHigh) << 32) | info.nFileSizeLow;
    return QString("%1/%2/%3").arg(info.dwVolumeSerialNumber).arg(index).arg(bytes);
#else
    struct stat st{};
    auto enc = QFile::encodeName(path);
    if (::stat(enc.constData(), &st) != 0 || !S_ISREG(st.st_mode))
        return {};
    return QString("%1/%2/%3").arg(qulonglong(st.st_dev)).arg(qulonglong(st.st_ino)).arg(qlonglong(st.st_size));
#endif
}
bool liveJob(const QJsonObject &j) {
    return j["status"] == "running" || j["status"] == "queued";
}
bool doneJob(const QJsonObject &j) {
    return j["status"] == "completed" || j["status"] == "failed" || j["status"] == "cancelled";
}

bool requiresTimelineEdit(const QString &intent, bool hasStyle, bool hasObservations, bool hasClips) {
    if (containsAny(intent, {"怎么", "如何", "想知道", "有哪些", "什么风格", "只给方案", "只给建议",
                             "只分析", "先别动", "不修改", "不用剪", "不要剪", "别剪"}))
        return false;
    static const QRegularExpression applyStyle(QStringLiteral(
        R"(^(?:(?:请|帮我|麻烦|直接)\s*)*(?:按(?:照)?|用|依照)\s*(?:选择的|选中的|已选的|所选(?:的)?|当前(?:的)?)\s*(?:剪辑)?风格\s*(?:来)?剪(?:辑)?)"));
    if (applyStyle.match(intent.trimmed()).hasMatch()) return hasStyle && hasObservations;
    if ((EditPlan::montage(intent) || EditPlan::durationGoal(intent).second > 0) && hasObservations) return true;
    static const QRegularExpression directEdit(QStringLiteral(
        R"(^(?:(?:请|帮我|麻烦|直接|先|把|将)\s*)*(?:修剪|裁剪|剪短|分割|删掉|删除|添加|加上|修改|调整)[^，。！？\n]{0,32}(?:视频|片段|镜头|字幕|配音|旁白|音轨|贴纸|转场|时间线))"));
    return (hasClips || hasObservations) &&
        (directEdit.match(intent.trimmed()).hasMatch() || !explicitTimedSubtitle(intent).isEmpty());
}

QJsonObject planLogFields(const QJsonObject &job, bool guiding) {
    const auto mode = guiding ? "guidance" : job["checkingCompletion"].toBool() ? "verify"
        : job["executionFeedback"].isObject() ? "repair" : job["manualContinuation"].toBool() ? "resume"
        : job["reviewRevision"].isObject() ? "review" : "plan";
    return {{"jobId", Diagnostics::id(job["id"])}, {"projectId", Diagnostics::id(job["projectId"])},
        {"mode", mode}, {"validationAttempt", job["planValidationAttempts"].toInt()}};
}

bool recordPlanChecks(const QJsonObject &context, const QJsonArray &checks) {
    static const QSet<QString> reasons{"plan_reply_not_json", "plan_lookup_limit", "plan_commands_invalid",
        "plan_command_type_missing", "plan_reply_missing", "completion_lookup_not_allowed", "completion_check_missing",
        "completion_status_invalid", "completion_summary_missing", "completion_commands_inconsistent"};
    static const QSet<QString> fields{"managerLookups", "commands", "commands.type", "reply",
        "completionCheck", "completionCheck.status", "completionCheck.summary"};
    bool rejected = false;
    for (qsizetype i = 0; i < qMin<qsizetype>(checks.size(), 2); ++i) {
        const auto check = checks.at(i).toObject();
        const auto reason = check["reason"].toString(), field = check["field"].toString();
        const bool invalid = reasons.contains(reason);
        auto data = context;
        data["attempt"] = i + 1;
        data["result"] = invalid ? "rejected" : "accepted";
        if (check["rawCommandCount"].isDouble()) data["rawCommandCount"] = check["rawCommandCount"];
        if (invalid) {
            data["reason"] = reason;
            data["retry"] = check["retry"].toBool();
            if (fields.contains(field)) data["field"] = field;
            rejected = !check["retry"].toBool();
        }
        Diagnostics::record("plan.reply_checked", data, invalid ? Diagnostics::Level::Warning : Diagnostics::Level::Info);
    }
    return rejected;
}
} // namespace
QJsonObject Studio::assistantExecution(const QJsonObject &job) const {
    // Only host-authored labels and persisted execution state belong in the disclosure.
    const auto id = job["id"].toString(), stage = job["stage"].toString(), state = job["status"].toString();
    const auto commands = job["commands"].toArray();
    const int index = qBound(0, job["index"].toInt(), int(commands.size()));
    const bool exporting = stage == "export";
    const bool exportPlanned = exporting || (job["wantsExport"].toBool() && !job["projectId"].toString().isEmpty());
    const bool imported = db.applied(id + "/source") || db.applied(id + "/extras");
    const bool analyzed = !job["analysis"].toArray().isEmpty();
    const auto review = job["editReview"].toObject();
    if (state == "completed" && commands.isEmpty() && !imported && !analyzed && !exporting && review.isEmpty())
        return {};

    QJsonArray steps;
    int omitted = 0;
    auto append = [&](const QString &label, const QString &status, const QString &detail = {}) {
        if (!steps.isEmpty() && omitted == 0) {
            auto previous = steps.last().toObject();
            if (previous["label"] == label && previous["status"] == status &&
                previous["detail"].toString() == detail) {
                previous["count"] = previous["count"].toInt() + 1;
                steps.replace(steps.size() - 1, previous);
                return;
            }
        }
        if (steps.size() >= 60) {
            ++omitted;
            return;
        }
        auto item = QJsonObject{{"label", label}, {"status", status}, {"count", 1}};
        if (!detail.isEmpty()) item["detail"] = detail;
        steps.append(item);
    };
    if (imported)
        append("导入素材", "completed");
    bool hasObservations = false;
    for (const auto &value : job["analysis"].toArray()) {
        const auto record = value.toObject();
        const auto name = record["activityName"].toString();
        if (name.isEmpty()) continue;
        const auto frames = record["activityFrames"].toInt();
        auto details = QStringLiteral("观察 %1 帧画面").arg(frames);
        if (record["cached"].toBool()) details += QStringLiteral(" · 已复用分析");
        const auto observations = record["activityDetail"].toString();
        if (!observations.isEmpty()) details += '\n' + observations;
        append(QStringLiteral("分析画面 · ") + name, "completed", details);
        hasObservations = true;
    }
    if (analyzed && !hasObservations && stage != "analyze")
        append("分析画面", "completed");
    const auto currentStatus = state == "running" ? QStringLiteral("running") : state;
    if (stage == "manage" || stage == "prepare" || stage == "analyze" || stage == "plan") {
        const auto label = assistantStageLabel(job);
        const auto phase = job["phase"].toString();
        append(label, currentStatus, phase == label ? QString() : phase);
    }
    for (int position = 0; position < commands.size(); ++position) {
        const auto step = commands.at(position).toObject();
        QString status = "pending";
        if (position < index)
            status = "completed";
        else if (position == index && stage == "execute" && state == "failed")
            status = "failed";
        else if (position == index && stage == "execute" && job["activityStepId"].isString()
                 && job["activityStepId"] == step["stepId"])
            status = currentStatus;
        append(commandLabel(step), status, commandDetail(step));
    }
    if (stage == "review" && job["reviewPass"] == "picture")
        append("配音前检查画面", currentStatus, review["report"].toString());
    if (!review.isEmpty()) {
        const auto status = stage == "review" && job["reviewPass"] == "final" ? currentStatus :
            review["done"].toBool() ? QStringLiteral("completed") : QStringLiteral("pending");
        append("复检成片", status, review["report"].toString());
    }
    if (exportPlanned)
        append("导出成片", exporting ? currentStatus : QStringLiteral("pending"));
    if (steps.isEmpty() && state != "completed")
        append(assistantStageLabel(job), currentStatus);

    const int planned = int(commands.size()) + (exportPlanned ? 1 : 0);
    const QString summary = job["planSummary"].toString();
    const QString plan = planned > 0 && !summary.isEmpty() ? summary :
        planned > 0 ? QString("安排了 %1 项操作").arg(planned)
                   : QString();
    return {{"plan", plan}, {"steps", steps}, {"omitted", omitted}};
}
QVariantList Studio::activeAssistantMessages() const {
    QVariantList rows;
    const auto activeScope = scope();
    for (const auto &value : db.activeJobHeads()) {
        const auto head = value.toObject();
        const bool paused = head["status"] == "paused";
        if (head["scope"] == "export" || (!paused && head["status"] != "running") ||
            (head["scope"] != activeScope && head["projectId"] != activeScope))
            continue;
        const auto id = head["id"].toString();
        const auto job = db.get("jobs", id);
        const auto execution = assistantExecution(job);
        auto label = assistantStageLabel(job);
        if (job["stage"] == "execute" && job["activityStepId"].isString()) {
            const auto commands = job["commands"].toArray();
            const int index = job["index"].toInt(-1);
            if (index >= 0 && index < commands.size())
                label = commandLabel(commands.at(index).toObject());
        }
        QVariantMap row{{"id", "live/" + id},
                        {"role", "assistant"},
                        {"text", paused ? QStringLiteral("任务已暂停") : label},
                        {"createdAt", job["createdAt"].toString()},
                        {"planning", !paused && job["stage"] == "plan"},
                        {"execution", execution.toVariantMap()}};
        if (!paused)
            row["progress"] = job["progress"].toDouble();
        rows.append(row);
    }
    return rows;
}
void Studio::planJob(QJsonObject j) {
    const auto id = j["id"].toString(), pid = j["projectId"].toString();
    auto doc = db.get("documents", pid);
    const bool guiding = !j["handling"].toArray().isEmpty();
    const bool checking = j["checkingCompletion"].toBool() && !guiding;
    const bool recovering = j["executionFeedback"].isObject();
    const auto ranges = requiredVideoRanges(j, doc);
    QJsonObject paths;
    for (const auto &value : doc["assets"].toArray()) {
        const auto asset = value.toObject();
        paths[asset["id"].toString()] = asset["path"];
    }
    QJsonArray refs;
    QSet<QString> ready;
    bool needsFreshEvidence = false;
    for (const auto &entry : j["analysis"].toArray()) {
        auto ref = entry.toObject();
        const auto aid = ref["assetId"].toString();
        if (ready.contains(aid) || (!checking && !recovering &&
            (!ranges.contains(aid) || ref["sourceRanges"] != ranges[aid])) ||
            paths[aid] != ref["path"] || !ref["signature"].isString() ||
            ref["signature"] != analysisFileSignature(ref["path"].toString())) continue;
        auto data = db.get(SourceAnalysis::dataSpace, ref["ref"].toString());
        if (data.isEmpty()) {
            needsFreshEvidence = true;
            continue;
        }
        if (data["audio"].isObject() && j["sourceStudy"].toBool()) {
            auto audio = data["audio"].toObject();
            audio["voiceReferences"] = AudioTiming::voiceReferences(audio);
            data["audio"] = audio;
        }
        ready.insert(aid);
        ref["analysis"] = data;
        refs.append(without(ref, {"path", "signature", "contentId", "ref", "activityName", "activityFrames", "activityDetail"}));
    }
    if (((!checking && !recovering) || needsFreshEvidence) && !pid.isEmpty() && (ready.size() != ranges.size() ||
        (!ranges.isEmpty() && j["analysisRanges"] != ranges))) {
        beginAnalysis(j);
        return;
    }
    if (j["nameFromContent"].toBool()) {
        planVideoTitle(j, refs);
        return;
    }
    const auto intent = editIntent(j);
    const bool originalVoiceRequested = wantsSourceVoice(intent);
    if (originalVoiceRequested && !pid.isEmpty() && (!j["sourceStudy"].toBool() || j["timelineRebuild"].toBool()) &&
        j["originalVoiceIntent"] != intent) {
        analyzeOriginalVoice(j, doc, intent);
        return;
    }
    auto mem = db.list("memory"), relevant = QJsonArray{};
    if (autoMemory())
        for (auto v : mem) {
            auto m = v.toObject();
            if (m["scope"] == "global" || m["scope"] == pid || m["scope"] == j["batchId"])
                relevant.append(without(m, {"prior"}));
        }
    QJsonArray attached;
    for (auto v : j["attachments"].toArray()) {
        auto a = v.toObject();
        if (a["kind"] == "text" || a["kind"] == "subtitle") {
            QFile f(a["path"].toString());
            if (f.open(QIODevice::ReadOnly))
                a["content"] = QString::fromUtf8(f.read(20000));
        }
        if (a["kind"] == "project") {
            auto d = db.get("projects", a["projectId"].toString());
            a["project"] = without(d, {"thumbnail", "openedAt"});
        }
        attached.append(a);
    }
    QJsonArray assets;
    const auto placed = placedAssets(doc);
    const auto analysisFailed = j["failedLibraryAnalysis"].toArray();
    const auto libraryScope = usesSourceLibrary(j, !Edit::videoTimelineRanges(doc).isEmpty());
    for (auto v : doc["assets"].toArray()) {
        auto asset = without(v.toObject(), {"thumbnail", "waveform", "filmstrip", "proxyPath", "size"});
        const auto assetId = asset["id"].toString();
        asset["editRef"] = QString("A%1").arg(assets.size() + 1);
        asset["inTimeline"] = placed.contains(assetId);
        asset["sourceAvailable"] = QFileInfo(asset["path"].toString()).isFile();
        if (analysisFailed.contains(assetId)) asset["analysisStatus"] = "unavailable";
        else if (ready.contains(assetId)) asset["analysisStatus"] = "observed";
        assets.append(asset);
    }
    if (!doc.isEmpty()) {
        doc["assets"] = assets;
        QJsonArray clips;
        for (const auto &entry : doc["clips"].toArray()) {
            auto clip = without(entry.toObject(), {"speechReference"});
            clip["editRef"] = QString("C%1").arg(clips.size() + 1);
            clips.append(clip);
        }
        doc["clips"] = clips;
    }
    auto cmds = j["commands"].toArray();
    int idx = j["index"].toInt();
    QJsonArray remaining;
    for (auto i = idx; i < cmds.size(); ++i)
        remaining.append(cmds[i]);
    qint64 until = 0;
    for (int i = 0; i < idx && i < cmds.size(); ++i) {
        auto c = cmds[i].toObject();
        if (c["type"] == "narrate" || c["type"] == "subtitle")
            until = qMax(until, c["startMs"].toInteger() + c["durationMs"].toInteger());
    }
    QJsonArray projectList, trashed;
    for (auto v : db.list("projects")) {
        auto d = v.toObject();
        if (d["trashedAt"].toString().isEmpty())
            projectList.append(without(d, {"thumbnail", "openedAt", "updatedAt"}));
        else
            trashed.append(QJsonObject{{"id", d["id"]}, {"name", d["name"]}, {"trashedAt", d["trashedAt"]}});
    }
    QJsonArray conn;
    for (auto c : db.list("connections"))
        conn.append(without(c.toObject(), {"hasKey", "endpoint", "lastError", "lastTest", "lastReply", "models", "savedModels", "recentModels", "catalogError"}));
    auto style = j["style"].toObject();
    style.remove("references");
    const auto visualStyle = j["analysisConnection"].toString();
    const auto vision = visualStyle.isEmpty() ? QJsonObject{} : db.get("connections", visualStyle);
    auto connCfg = connectionConfig(guiding ? activeConnectionId() : j["connectionId"].toString());
    if (guiding) {
        connCfg["model"] = chatModel(connCfg["id"].toString(), false);
    } else {
        if (j.contains("requestedModel")) connCfg["model"] = j["requestedModel"];
        j["connectionId"] = connCfg["id"];
        j["connectionName"] = connCfg["name"];
        j["model"] = connCfg["model"];
    }
    connCfg["sessionId"] = id;
    if (!pid.isEmpty() && !j["manager"].toBool() && !j["manualTechnical"].toBool() &&
        !j["nameFromContent"].toBool() && connCfg["kind"] == "api" &&
        (connCfg["model"].toString().startsWith("mimo-", Qt::CaseInsensitive) ||
         QUrl(connCfg["endpoint"].toString()).host().endsWith(".xiaomimimo.com")))
        j["verifiedEditing"] = true;
    QJsonArray styleDirectory;
    for (auto v : db.list("styles")) {
        auto st = v.toObject();
        styleDirectory << QJsonObject{{"name", st["name"]}, {"id", st["id"]}, {"version", st["version"]}};
    }
    QJsonArray stickerDirectory;
    for (const auto &entry : Sticker::catalog()) {
        const auto sticker = entry.toMap();
        stickerDirectory << QJsonObject{{"id", sticker["id"].toString()}, {"name", sticker["name"].toString()},
                                       {"editableText", sticker["editableText"].toBool()}};
    }
    QJsonArray guides = j["acceptedGuides"].toArray();
    for (auto v : j["handling"].toArray())
        guides.append(v);
    QString prompt = j["prompt"].toString();
    const auto skill = j["editorSkill"].toObject().isEmpty()
        ? EditorSkills::select(j["requestedSkillId"].toString("auto"), intent) : j["editorSkill"].toObject();
    j["editorSkill"] = skill;
    QJsonObject req{{"op", "plan"},
                    {"editorSkill", skill},
                    {"cacheDir", directory + "/analysis"},
                    {"planRequestId", id},
                    {"prompt", prompt},
                    {"project", doc},
                    {"analysis", refs},
                    {"sourceStudy", j["sourceStudy"]},
                    {"timelineRebuild", j["timelineRebuild"]},
                    {"sceneNarration", j["sceneNarration"]},
                    {"style", style},
                    {"localVision", vision["id"] == "local-vision"
                         ? QJsonObject{{"visionModel", vision["visionModel"]}, {"visionEndpoint", vision["visionEndpoint"]}}
                         : QJsonObject{}},
                    {"memories", relevant},
                    {"attachments", attached},
                    {"connection", connCfg},
                    {"history", db.history(pid, 30, true)},
                    {"manualEdits", db.history(pid, 12, true, QStringLiteral("用户"))},
                    {"guidance", guides},
                    {"playheadMs", j["playheadMs"]},
                    {"selectedClipId", j["selectedClipId"]},
                    {"selectedClipIds", j["selectedClipIds"]},
                    {"completedUntilMs", until},
                    {"remainingCommands", remaining},
                    {"library", QJsonObject{{"projects", projectList},
                                            {"trashedProjects", trashed},
                                            {"folders", db.list("folders")},
                                            {"sources", db.list("sources")},
                                            {"styles", styleDirectory},
                                            {"stickers", stickerDirectory},
                                            {"transitions", Transition::catalog()},
                                            {"onlineAudio", AudioCatalog::capabilities()},
                                            {"generatedSounds", GeneratedSound::catalog()},
                                            {"voices", QJsonArray::fromVariantList(voiceOptions())},
                                            {"connections", conn}}}};
    if (!pid.isEmpty()) {
        req["sourceVoiceRequested"] = originalVoiceRequested;
        if (j["timelineRebuild"].toBool()) req["pictureEndMs"] = Edit::filmEnd(doc);
        const auto source = j["originalVoice"].toObject();
        auto reference = voiceReferenceKey(source);
        if (!reference.isEmpty()) {
            reference["assetName"] = source["assetName"];
            reference["audioOnly"] = source["audioOnly"].toBool();
        }
        if (originalVoiceRequested) req["sourceVoiceReference"] = reference;
        req["motionCuts"] = MotionGraphics::insertionPoints(doc);
        QJsonArray soundtrack;
        const auto rows = audioCatalog->cached();
        const auto chosen = EditPlan::namedMusic(intent, rows);
        const auto [minimum, maximum] = EditPlan::durationGoal(intent);
        QJsonObject targets;
        if (maximum > 0) {
            targets["minimumPictureMs"] = minimum;
            targets["maximumPictureMs"] = maximum;
        }
        if (!chosen.isEmpty())
            targets["namedMusic"] = QJsonObject{{"audioId", chosen["id"]}, {"title", chosen["title"]}};
        if (!targets.isEmpty()) req["editingTargets"] = targets;
        if (libraryScope && !guiding && connCfg["kind"] == "local" && doc["clips"].toArray().isEmpty()) {
            const auto selection = EditPlan::localLibraryCut(doc, refs, intent);
            if (!selection.isEmpty()) req["localLibraryCut"] = selection;
        }
        const auto listAudio = [&soundtrack](const QJsonObject &audio) {
            soundtrack.append(QJsonObject{{"id", audio["id"]}, {"title", audio["title"]}, {"kind", audio["kind"]},
                                          {"tags", audio["tags"]}, {"scenes", audio["scenes"]},
                                          {"durationMs", audio["durationMs"]}});
        };
        if (!chosen.isEmpty()) listAudio(chosen);
        for (qsizetype i = rows.size() - 1; i >= 0 && soundtrack.size() < 12; --i) {
            const auto audio = rows.at(i).toObject();
            if (chosen.isEmpty() || audio["id"] != chosen["id"]) listAudio(audio);
        }
        if (!soundtrack.isEmpty()) {
            auto library = req["library"].toObject();
            library["audio"] = soundtrack;
            req["library"] = library;
        }
    }
    req["conversation"] = ManagerContext::projectConversation(db, pid, j);
    if (j["verifiedEditing"].toBool()) {
        if ((!checking && !recovering) || !j.value("requiresTimelineEdit").isBool())
            j["requiresTimelineEdit"] = requiresTimelineEdit(intent, !style.isEmpty(), !refs.isEmpty(), !doc["clips"].toArray().isEmpty());
        req["executionMode"] = checking ? "verify" : recovering ? "repair" : "plan";
        req["requiresTimelineEdit"] = j["requiresTimelineEdit"];
        req["verifiedSteps"] = j["verifiedSteps"].toArray();
        req["executionFeedback"] = j["executionFeedback"];
        req["pendingExport"] = j["wantsExport"].toBool();
        req["technicalReview"] = j["editReview"];
        req["audioNotices"] = j["audioNotices"];
    }
    if (j.value("planFeedback").isString()) req["planFeedback"] = j["planFeedback"];
    if (j["reviewRevision"].isObject()) req["reviewRevision"] = j["reviewRevision"];
    const auto supervisor = db.get("jobs", j["homeManagerId"].toString());
    if (!supervisor.isEmpty())
        req["managerBrief"] = QJsonObject{{"projectId", pid}, {"request", ManagerContext::safeText(supervisor["prompt"].toString(), 450)},
                                           {"plan", ManagerContext::safeText(supervisor["planSummary"].toString(), 240)}};
    QJsonArray managerResults;
    for (const auto &item : j["managerRequests"].toArray()) {
        const auto query = item.toObject();
        if (query["kind"] == "memories" && !autoMemory() && !containsAny(prompt, {"记忆", "偏好", "记住"}))
            managerResults.append(QJsonObject{{"request", query}, {"error", "当前关闭了自动应用长期记忆"}});
        else
            managerResults.append(ManagerContext::lookup(db, query));
    }
    if (!managerResults.isEmpty()) req["managerResults"] = managerResults;
    if (guiding) {
        req["isSteering"] = true;
        auto g = j["handling"].toArray().last().toObject();
        if (g.contains("playheadMs"))
            req["playheadMs"] = g["playheadMs"];
        if (!g["selectedClipId"].toString().isEmpty())
            req["selectedClipId"] = g["selectedClipId"];
        if (g["selectedClipIds"].isArray())
            req["selectedClipIds"] = g["selectedClipIds"];
    } else if (j["manualContinuation"].toBool()) {
        req["manualContinuation"] = true;
    } else if (!recovering) {
        req.remove("remainingCommands");
    }
    j["phase"] = checking ? "正在按原要求核对已保存的草稿" : recovering ? "正在重排未完成的剪辑步骤" :
                 guiding ? "正在采纳引导" : "正在整理画面和剪辑要求";
    j["progress"] = qMax(.35, j["progress"].toDouble());
    updateJob(j);
    const auto epoch = epochs.value(id);
    const QJsonObject route{{"id", id}, {"connectionId", connCfg["id"]}, {"connectionName", connCfg["name"]},
                            {"model", connCfg["model"]}, {"projectId", pid}};
    req["progressToken"] = newId();
    const auto context = planLogFields(j, guiding);
    auto requestLog = context;
    requestLog["assetCount"] = assets.size();
    requestLog["analysisCount"] = refs.size();
    requestLog["styleSelected"] = !style.isEmpty();
    requestLog["requiresTimelineEdit"] = j["requiresTimelineEdit"].toBool();
    requestLog["hasFeedback"] = j["planFeedback"].isString() || recovering;
    Diagnostics::record("plan.requested", requestLog);
    launchWorker(id, req, [this, id, epoch, guiding, checking, route, doc, context](QJsonObject result, QString err) {
        logUsage(result, route, checking ? "completion_check" : guiding ? "guidance" : "plan");
        const bool protocolRejected = recordPlanChecks(context, result["planChecks"].toArray());
        if (epochs.value(id) != epoch || !activeJobs.contains(id))
            return;
        auto job = db.get("jobs", id);
        if (!err.isEmpty()) {
            const int transientRetries = job["transientPlanRetries"].toInt();
            if (job["timelineRebuildTarget"].isString() && transientRetries < 2 &&
                containsAny(err, {"超时", "响应中断开", "HTTP 502", "HTTP 503", "HTTP 504"})) {
                job["transientPlanRetries"] = transientRetries + 1;
                job["phase"] = "模型连接暂时中断，正在续试";
                Diagnostics::record("editor.plan_replanning", {{"jobId", Diagnostics::id(id)},
                    {"reason", Diagnostics::errorCode(err)}, {"attempt", transientRetries + 1}}, Diagnostics::Level::Warning);
                updateJob(job);
                queueAdvance(id, (transientRetries + 1) * 800);
                return;
            }
            if (!protocolRejected && job["verifiedEditing"].toBool() && job["repairCount"].toInt() < 3 && containsAny(err, {
                    "captionLines", "durationMs", "clipIds", "completionCheck", "剪辑指令",
                    "未知编辑操作", "不存在的片段", "素材音色需要", "模型回复缺少", "格式不正确"})) {
                job["repairCount"] = job["repairCount"].toInt() + 1;
                job["planFeedback"] = ManagerContext::safeText(err, 400);
                job["phase"] = "正在按具体校验结果修正";
                Diagnostics::record("editor.plan_replanning", {{"jobId", Diagnostics::id(id)},
                    {"reason", Diagnostics::errorCode(err)}, {"attempt", job["repairCount"]}}, Diagnostics::Level::Warning);
                updateJob(job);
                queueAdvance(id, 30);
                return;
            }
            if (!job.value("planFeedback").isString() && containsAny(err,
                    {"不存在的片段", "不存在的素材", "非法源时间", "连续编排需要有效的源片区间", "剪辑指令时间或数值无效"})) {
                job["planFeedback"] = err + "。使用素材和片段的短编号，按原片区间核对每个剪点。";
                job["phase"] = "正在重新核对素材区间";
                updateJob(job);
                queueAdvance(id, 30);
            } else if (!keepReviewedDraft(job, err)) failJob(id, err);
            return;
        }
        job.remove("transientPlanRetries");
        const auto consultations = result["managerLookups"].toArray();
        if (!consultations.isEmpty()) {
            const auto pid = job["projectId"].toString();
            auto queries = job["managerRequests"].toArray();
            require(!pid.isEmpty() && queries.size() < 4, "本轮可读取的管理记录已达到上限");
            const auto previous = queries.size();
            for (const auto &item : consultations) {
                auto query = ManagerContext::recordRequest(item.toObject());
                if (query.isEmpty()) continue;
                const auto requestedProject = query["projectId"].toString();
                require(requestedProject.isEmpty() || requestedProject == pid, "剪辑助手只能查看本项目的详细记录");
                query["projectId"] = pid;
                query.remove("jobId");
                if (!queries.contains(query)) queries.append(query);
                if (queries.size() == 4 || queries.size() - previous == 2) break;
            }
            require(queries.size() > previous, "没有新的管理记录可读取");
            job["managerRequests"] = queries;
            updateJob(job);
            queueAdvance(id);
            return;
        }
        if (result.value("commands").isArray())
            result["commands"] = EditPlan::resolveReferences(doc, result.value("commands").toArray());
        if (checking) acceptCompletionCheck(job, result);
        else acceptCommands(job, result, guiding);
    }, [this, id, epoch, checking](const QString &event) {
        if (epochs.value(id) != epoch || !activeJobs.contains(id)) return;
        auto job = db.get("jobs", id);
        if (job["stage"] != "plan") return;
        QString phase;
        if (event == "plan-waiting") phase = checking ? "等待模型核对已保存的草稿" : "等待模型返回剪辑方案";
        else if (event == "plan-checking") phase = checking ? "核对验收结果" : "核对时间点与剪辑操作";
        else if (event == "plan-retrying") phase = checking ? "验收回复未通过校验，正在重新核对" : "返回的方案未通过校验，正在重新编排";
        if (!phase.isEmpty() && phase != job["phase"].toString()) {
            job["phase"] = phase;
            updateJob(job);
        }
    });
}
bool Studio::keepReviewedDraft(QJsonObject job, const QString &reason) {
    auto review = job.value("editReview").toObject();
    if (!job.value("reviewRevision").isObject() || review.value("warning").toBool()) return false;
    review["done"] = true;
    job["editReview"] = review;
    job["expertReview"] = QJsonObject{{"status", "needsChanges"},
        {"summary", QStringLiteral("已保留通过时间线检查的草稿。返修方案未通过校验 · ") + reason.left(260)}};
    job.remove("reviewRevision");
    job.remove("planFeedback");
    job["stage"] = "execute";
    job["phase"] = "审片待处理";
    job["wantsExport"] = false;
    updateJob(job);
    if (job["sourceStudy"].toBool()) {
        failJob(job["id"].toString(), QStringLiteral("审片返修未完成，草稿已保留 · ") + reason.left(260));
        return true;
    }
    queueAdvance(job["id"].toString());
    return true;
}

void Studio::acceptCommands(QJsonObject j, const QJsonObject &reply, bool guiding) {
    auto id = j["id"].toString(), s = j["scope"].toString();
    auto old = j["commands"].toArray();
    auto commands = reply["commands"].toArray();
    const auto workerCommandCount = commands.size();
    const bool recovering = j["executionFeedback"].isObject();
    if (recovering) {
        QJsonArray remaining;
        for (const auto &entry : commands) {
            const auto command = comparableCommand(entry.toObject());
            bool applied = false;
            for (int index = 0; index < qMin(j["index"].toInt(), int(old.size())); ++index)
                applied |= comparableCommand(old.at(index).toObject()) == command;
            if (!applied) remaining.append(entry);
        }
        commands = remaining;
    }
    bool plannedLibraryAudio = false;
    bool setRequestedTiming = false;
    const bool resumingAfterEdit = j["manualContinuation"].toBool();
    const bool localProvider = reply["usage"].toObject()["provider"] == "local";
    const bool emptyLocalPlan = localProvider && commands.isEmpty();
    if (localProvider && !resumingAfterEdit) {
        auto request = j["prompt"].toString();
        auto playhead = j["playheadMs"].toInteger();
        auto selected = j["selectedClipId"].toString();
        if (guiding && !j["handling"].toArray().isEmpty()) {
            const auto guide = j["handling"].toArray().last().toObject();
            request = guide["text"].toString();
            playhead = guide["playheadMs"].toInteger(playhead);
            selected = guide["selectedClipId"].toString(selected);
        }
        if (containsAny(request, {"音乐", "配乐", "BGM", "bgm", "音效", "环境音", "掌声", "提示音", "风声", "雨声",
                                  "脚步声", "撞击声", "转场声", "背景音", "背景曲", "声音素材"})) {
            QString observations;
            for (const auto &entry : j["analysis"].toArray()) {
                const auto record = db.get(SourceAnalysis::dataSpace, entry.toObject()["ref"].toString());
                for (const auto &value : record["segments"].toArray()) {
                    const auto description = value.toObject()["description"].toString().simplified();
                    if (!description.isEmpty()) observations += description.left(220) + "\n";
                    if (observations.size() >= 3500) break;
                }
                if (observations.size() >= 3500) break;
            }
            const auto sounds = AudioCatalog::localCommands(request, db.get("documents", j["projectId"].toString()),
                                                             observations, playhead, selected);
            for (const auto &value : sounds) commands.append(value);
            plannedLibraryAudio = !sounds.isEmpty();
        }
    }
    if (requestsProjectMetadata(j)) {
        static const QSet<QString> metadataCommands{
            "history", "listProjects", "listStyles", "listMemory", "listConnections", "listSources", "usage"
        };
        for (const auto &value : commands) {
            const auto type = value.toObject()["type"].toString();
            if (metadataCommands.contains(type) || (type == "rename" &&
                containsAny(j["prompt"].toString(), {"更名", "改名", "命名", "项目名改"}))) continue;
            failJob(id, "模型为项目信息请求提出了其他操作，已停止。");
            return;
        }
    }
    for (qsizetype i=0;i<commands.size();++i) {
        auto command=commands.at(i).toObject();
        if (command["type"]!="createMotionGraphic" || !command["clipId"].toString().isEmpty()) continue;
        auto motion=command["motion"].toObject();
        if (!motion.contains("theme"))
            motion["theme"]=MotionGraphics::themeForSkill(j["editorSkill"].toObject()["id"].toString());
        command["motion"]=motion;
        commands[i]=command;
    }
    bool skippedGeneratedName = false;
    QJsonArray normalizedCommands;
    const auto namingInstruction = editIntent(j);
    for (const auto &entry : commands) {
        auto command = entry.toObject();
        const auto proposed = command["name"].toString().trimmed();
        if (command["type"] == "rename" && (proposed.isEmpty() || !namingInstruction.contains(proposed))) {
            const auto title = ProjectNaming::videoTitle(proposed);
            if (title.isEmpty()) {
                skippedGeneratedName = true;
                continue;
            }
            command["name"] = title;
        }
        normalizedCommands.append(command);
    }
    commands = normalizedCommands;
    const auto message = skippedGeneratedName && commands.isEmpty()
        ? QStringLiteral("整段视频的主题还不够明确，已保留原名。") : reply["reply"].toString();
    const bool needsFilm = j["sourceStudy"].toBool() && !guiding && !resumingAfterEdit && !recovering && !j["reviewRevision"].isObject();
    const bool needsTimelineEdit = j["requiresTimelineEdit"].toBool() && !localProvider && !guiding &&
        !resumingAfterEdit && !recovering && !j["reviewRevision"].isObject();
    const bool clarification = !needsTimelineEdit && commands.isEmpty() && containsAny(message, {"？", "?"}) &&
        (!needsFilm || containsAny(message, {"请确认", "请提供", "需要确认"})) &&
        !containsAny(message, {"没有可用的音乐", "没有找到配乐", "等你提供音乐", "先提供一段音乐", "没有音乐素材"});
    auto planLog = planLogFields(j, guiding);
    planLog["workerCommandCount"] = workerCommandCount;
    if (!clarification && !j["manager"].toBool() && !j["projectId"].toString().isEmpty()) {
        int omittedNarration = 0;
        try {
            auto instruction = editIntent(j);
            const auto document = db.get("documents", j["projectId"].toString());
            if (j["verifiedEditing"].toBool()) {
                if (!recovering && containsAny(instruction, {"旁白", "配音", "口播"}))
                    commands = applyRequestedParagraphGroups(document, commands, instruction);
                const auto literal = explicitTimedSubtitle(instruction);
                if (!literal.isEmpty()) {
                    j["requiredSubtitle"] = literal;
                    commands = enforceTimedSubtitle(document, commands, literal);
                }
            }
            if (!j["reviewRevision"].isObject() &&
                containsAny(instruction, {"分段念", "分段连续", "连贯旁白", "连续口播", "连起来读", "连读", "连起来念"}) &&
                containsAny(instruction, {"配音", "旁白", "口播"}) && !commands.isEmpty()) {
                require(std::any_of(commands.cbegin(), commands.cend(), [](const QJsonValue &entry) {
                    return entry.toObject()["captionLines"].toArray().size() >= 2;
                }) || recovering, "需要提交整段 narrate 和 captionLines，不能先删除原配音或逐句另配");
            }
            if (recovering && !j["paragraphTargets"].toArray().isEmpty()) {
                QSet<QString> planned;
                for (const auto &entry : commands)
                    for (const auto &value : entry.toObject()["replaceVoiceClipIds"].toArray())
                        planned.insert(value.toString());
                for (const auto &entry : j["paragraphTargets"].toArray()) {
                    const auto ids = entry.toObject()["replaceVoiceClipIds"].toArray();
                    if (std::all_of(ids.cbegin(), ids.cend(), [&](const auto &id) {
                            return !planned.contains(id.toString()) &&
                                indexOfId(document["clips"].toArray(), id.toString()) >= 0;
                        })) commands.append(entry);
                }
            }
            commands = prepareVoiceParagraphs(document, commands, containsAny(instruction,
                {"保留原文", "保持原文", "原稿", "原文不变", "原有文案", "原来文案", "六句原文", "不改文案", "不要改词"}));
            if (needsFilm) {
                const auto clips = document["clips"].toArray();
                require(j["analysis"].toArray().size() > 0, "没有可核对的素材画面，请先检查原片是否可读");
                require(std::any_of(commands.begin(), commands.end(), [&](const QJsonValue &entry) {
                    const auto command = entry.toObject();
                    return command["type"] != "setTransform" && command["type"] != "closeVideoGaps" &&
                        EditPlan::pictureCommand(command, clips);
                }), "这次要求剪出一条片子。素材已分析，请根据素材画面、原话与时间码返回实际选材和剪辑指令");
            }
            const bool cloneRequested = wantsSourceVoice(instruction);
            if (j["sourceStudy"].toBool() || cloneRequested)
                commands = validatedNarration(db, j, commands, instruction, omittedNarration);
            if (j["verifiedEditing"].toBool() && !containsAny(instruction, {"逐句配音", "每句单独", "一句一句念"}))
                commands = groupNewNarrations(commands);
            const bool rebuild = j["timelineRebuildTarget"].isString();
            if (rebuild) {
                static const QSet<QString> external{"undo", "redo", "undoRound", "moveExport", "selectStyle", "selectConnection",
                    "addSource", "removeSource", "setAutoMemory", "setOutputDirectory", "saveStyle", "deleteMemory", "remember",
                    "setAppearance", "trashProject", "restoreProject", "purgeProject", "newProject", "createProject", "copyProject", "moveProject",
                    "addFolder", "openProject", "favorite", "setStyleDimensions", "makeProxy", "relinkAsset", "rename"};
                for (const auto &entry : commands)
                    require(!external.contains(entry.toObject()["type"].toString()), "重剪任务只能编辑当前草稿");
            }
            if (cloneRequested && !recovering && !j["reviewRevision"].isObject() &&
                (!j["sourceStudy"].toBool() || rebuild) && !optionalSourceNarration(instruction))
                require(std::any_of(commands.begin(), commands.end(), [rebuild](const QJsonValue &entry) {
                    const auto cmd = entry.toObject();
                    return (cmd["type"] == "narrate" || (!rebuild && cmd["type"] == "readClip")) && cmd["sourceVoice"].isObject();
                }), j["originalVoice"].toObject().isEmpty()
                    ? QStringLiteral("未取得已核对的原片单人参考音色")
                    : QStringLiteral("请使用已核对的原片音色，返回替换现有旁白的 readClip 或新增旁白的 narrate 指令"));
            const auto chosen = EditPlan::namedMusic(instruction, audioCatalog->cached());
            if (j["reviewRevision"].isObject()) {
                const auto original = instruction;
                instruction = j["reviewRevision"].toObject()["instruction"].toString(instruction);
                QJsonArray refinements;
                for (const auto &entry : commands) {
                    auto command=entry.toObject();
                    if (command["type"] == "createMotionGraphic" && !command["clipId"].toString().isEmpty()) {
                        auto design=command["motion"].toObject();
                        // An automatic review can restyle an existing composition without changing its source data.
                        for (const auto *field : {"kind","mode","items","unit","value"}) design.remove(field);
                        if (design.isEmpty()) continue;
                        command["motion"]=design;
                    }
                    refinements.append(command);
                }
                commands=refinements;
                const auto musicId = EditPlan::musicClip(document, chosen["id"].toString());
                if (!musicId.isEmpty()) {
                    QJsonArray safe;
                    for (const auto &entry : commands) {
                        const auto command = entry.toObject();
                        const auto type = command["type"].toString();
                        if (type == "addLibraryAudio" && command["kind"] == "music") continue;
                        if (command["clipId"] == musicId &&
                            (type == "remove" || type == "setClipEnabled" ||
                             (type == "volume" && command["volume"].toDouble(1) <= 0))) continue;
                        safe.append(entry);
                    }
                    commands = safe;
                } else if (!chosen.isEmpty()) commands = EditPlan::preferNamedMusic(commands, chosen);
                commands = EditPlan::prepare(document, commands, instruction,
                                             reply["usage"].toObject()["provider"] != "local",
                                             j["playheadMs"].toInteger(), false, false, original,
                                             j["sourceStudy"].toBool() ? j["analysisRanges"].toObject() : QJsonObject{});
                if (j.value("measuredBeatAlignment").isObject()) {
                    const auto clips = document["clips"].toArray();
                    bool revisesCuts = false, checksBeats = false;
                    for (const auto &entry : commands) {
                        const auto command = entry.toObject();
                        checksBeats |= command["type"] == "alignMusicBeats";
                        revisesCuts |= command["type"] != "setTransform" && EditPlan::pictureCommand(command, clips);
                    }
                    if (revisesCuts && !checksBeats)
                        commands.append(QJsonObject{{"type", "alignMusicBeats"}});
                }
                if (!musicId.isEmpty()) {
                    QJsonArray withoutExtraMusic;
                    for (const auto &entry : commands) {
                        const auto command = entry.toObject();
                        if (command["type"] != "addLibraryAudio" || command["kind"] != "music")
                            withoutExtraMusic.append(entry);
                    }
                    commands = withoutExtraMusic;
                }
            } else {
                if (!guiding && !resumingAfterEdit && !recovering) {
                    const auto anchored = EditPlan::anchorGraphicsAndEffects(document, commands, instruction);
                    setRequestedTiming = anchored != commands;
                    commands = anchored;
                    commands = EditPlan::preferNamedMusic(commands, chosen);
                }
                if (resumingAfterEdit) {
                    for (const auto &entry : commands)
                        require(entry.toObject()["type"] != "assembleVideo", "继续任务时请保留当前手剪的镜头，使用局部命令修改");
                    instruction.clear();
                }
                commands = EditPlan::prepare(document, commands, instruction,
                                             reply["usage"].toObject()["provider"] != "local",
                                             j["playheadMs"].toInteger(), !guiding && !resumingAfterEdit && !recovering, j.value("planFeedback").isString(),
                                             {}, needsFilm ? j["analysisRanges"].toObject() : QJsonObject{});
                if (rebuild) checkRebuildNarrationSchedule(document, commands);
            }
            if (needsTimelineEdit) {
                require(std::any_of(commands.cbegin(), commands.cend(), [](const auto &value) {
                    return EditPlan::timelineCommand(value.toObject()["type"].toString());
                }), "模型未返回可执行的时间线剪辑指令。请按用户要求和当前素材、风格或片段，返回能实际修改草稿的 commands。");
            }
        } catch (const std::exception &exception) {
            const auto reason = QString::fromUtf8(exception.what());
            const auto validationAttempts = j["planValidationAttempts"].toInt(j["planFeedback"].isString() ? 1 : 0);
            const int validationLimit = j["timelineRebuildTarget"].isString() ? 3 : 1;
            const bool retry = validationAttempts < validationLimit && !localProvider;
            planLog["reason"] = Diagnostics::errorCode(reason);
            planLog["commandCount"] = commands.size();
            planLog["retry"] = retry;
            Diagnostics::record("plan.rejected", planLog, Diagnostics::Level::Warning);
            if (retry) {
                auto feedback = reason;
                const auto prior = j["planFeedback"].toString();
                if (!prior.isEmpty() && prior != reason) feedback += "。上一处校验问题：" + prior.left(220);
                j["planFeedback"] = feedback;
                j["planValidationAttempts"] = validationAttempts + 1;
                j["phase"] = "正在校正未执行的剪辑方案";
                updateJob(j);
                queueAdvance(id, 30);
            } else if (!keepReviewedDraft(j, reason)) {
                failJob(id, "方案校验未通过 · " + reason);
            }
            return;
        }
        if (omittedNarration > 0) {
            const auto notice = QStringLiteral("没找到素材中的单人原声参考，已保留现场原声。");
            auto notices = j["audioNotices"].toArray();
            if (!notices.contains(notice)) notices.append(notice);
            j["audioNotices"] = notices;
            Diagnostics::record("source_study.voice_skipped", {{"jobId", Diagnostics::id(id)},
                {"reason", "unclear_voice_reference"}, {"narrationCount", omittedNarration}}, Diagnostics::Level::Warning);
        }
    }
    if (j["paragraphTargets"].toArray().isEmpty()) {
        QJsonArray targets;
        for (const auto &entry : commands)
            if (!entry.toObject()["replaceVoiceClipIds"].toArray().isEmpty()) targets.append(entry);
        if (!targets.isEmpty()) j["paragraphTargets"] = targets;
    }
    j.remove("planFeedback");
    j.remove("planValidationAttempts");
    if (!guiding && commands.isEmpty() && j["sceneNarration"].toBool() && !j["analysis"].toArray().isEmpty()) {
        const QString notice = j["visionNotice"].toString();
        if (!notice.isEmpty()) {
            failJob(id, "本机画面模型暂时不可用 · " + notice);
            return;
        }
        bool analyzed = false;
        for (const auto &entry : j["analysis"].toArray()) {
            const auto record = entry.toObject();
            const auto evidence = db.get(SourceAnalysis::dataSpace, record["ref"].toString());
            if (evidence["source"].toString().contains(" + ")) {
                analyzed = true;
                break;
            }
        }
        if (!analyzed) {
            failJob(id, "这段画面缺少可用于旁白的动作信息。请在「模型设置」配置支持图片的模型，或在剪辑对话中切换到支持图片的模型后重试。");
            return;
        }
        j["wantsExport"] = false;
    }
    QJsonArray next;
    const bool revising = j["reviewRevision"].isObject();
    const bool preserveProgress = guiding || revising || resumingAfterEdit || recovering;
    int index = preserveProgress ? j["index"].toInt() : 0;
    if (preserveProgress)
        for (int i = 0; i < index && i < old.size(); ++i)
            next << old[i];
    QString exportInstruction = j["prompt"].toString();
    for (const auto &entry : j["acceptedGuides"].toArray()) {
        const auto text = entry.toObject()["text"].toString();
        if (containsAny(text, {"导出", "export", "只存草稿", "只保存草稿"}))
            exportInstruction = text;
    }
    for (const auto &entry : j["handling"].toArray()) {
        const auto text = entry.toObject()["text"].toString();
        if (containsAny(text, {"导出", "export", "只存草稿", "只保存草稿"}))
            exportInstruction = text;
    }
    static const QRegularExpression rangeWord(QStringLiteral("导出\\s*(?:选区|区间|范围|入点|出点)"));
    auto fileInstruction = exportInstruction;
    fileInstruction.remove(rangeWord);
    const bool rangeOnly = !j["batch"].toBool() && j["exportOptions"].toObject().isEmpty() &&
        !containsAny(fileInstruction, {"导出", "输出成品", "export"}) &&
        std::any_of(commands.begin(), commands.end(), [](const auto &value) {
            return value.toObject()["type"] == "setWorkRange";
        });
    const bool draftOnly = suppressExport(exportInstruction) || rangeOnly;
    if (draftOnly)
        j["wantsExport"] = false;
    auto exportPlan = preserveProgress && !draftOnly ? j["exportPlan"].toArray() : QJsonArray{};
    QJsonArray newExports;
    for (auto v : commands) {
        auto c = v.toObject();
        if (c["type"] == "export") {
            if (!draftOnly) {
                j["wantsExport"] = true;
                newExports.append(without(c, {"type"}));
            }
            continue;
        }
        c["stepId"] = newId();
        next.append(c);
    }
    if (!newExports.isEmpty()) exportPlan = newExports;
    planLog["effectiveCommandCount"] = qMax<qsizetype>(0, next.size() - index);
    planLog["exportCommandCount"] = exportPlan.size();
    planLog["clarification"] = clarification;
    Diagnostics::record("plan.accepted", planLog);
    j["exportPlan"] = exportPlan;
    j["exportInstruction"] = exportInstruction;
    j["commands"] = next;
    j["index"] = index;
    j["stage"] = "execute";
    j["phase"] = "准备执行";
    j["reply"] = plannedLibraryAudio || setRequestedTiming || (emptyLocalPlan && next.size() > index)
        ? QJsonValue(QStringLiteral("已处理本轮剪辑要求。")) : reply["reply"];
    j["planSummary"] = reply["planSummary"].toString().trimmed().left(360);
    j["suggestedProjectName"] = reply["suggestedProjectName"].toString().trimmed().left(48);
    j.remove("reviewRevision");
    j.remove("checkingCompletion");
    j.remove("verifiedRevision");
    j.remove("executionFeedback");
    j.remove("manualContinuation");
    j.remove("interruptedRevision");
    configureEditReview(j, next, index);
    if (guiding) {
        auto accepted = j["acceptedGuides"].toArray();
        for (auto v : j["handling"].toArray()) {
            auto g = v.toObject();
            accepted.append(g);
            setMessageStatus(g["scope"].toString(s), g["id"].toString(), "received");
        }
        j["acceptedGuides"] = accepted;
        j.remove("handling");
        j["handlingGuides"] = false;
        say(s, reply["reply"].toString("已采纳引导，继续处理剩余步骤。"), j);
    }
    updateJob(j);
    queueAdvance(id, 40);
}
void Studio::applyGuides(QJsonObject j) {
    auto gs = j["guides"].toArray();
    if (gs.isEmpty())
        return;
    j["handling"] = gs;
    for (const auto &value : gs) {
        const auto prompt = value.toObject()["text"].toString();
        const auto matched = mentionedStyleId(prompt);
        if (!matched.isEmpty() && containsAny(prompt, {"风格", "来剪", "旁白", "配音", "字幕"}))
            j["style"] = styleConfig(matched);
    }
    j["guides"] = QJsonArray{};
    j["handlingGuides"] = true;
    j["stage"] = "plan";
    updateJob(j);
    queueAdvance(j["id"].toString());
}
void Studio::executeCommand(QJsonObject j, QJsonObject cmd) {
    const QString id = j["id"].toString(), pid = j["projectId"].toString(), scopeId = j["scope"].toString(),
                  type = cmd["type"].toString(), step = id + "/" + cmd["stepId"].toString();
    auto done = [this, id, type, cmd, step] {
        auto job = db.get("jobs", id);
        if (job["verifiedEditing"].toBool()) {
            const auto problem = verifyEditStep(job, cmd, step);
            if (!problem.isEmpty()) {
                failJob(id, problem);
                return;
            }
        }
        job["index"] = job["index"].toInt() + 1;
        job.remove("activityStepId");
        job["progress"] = qMax(job["progress"].toDouble(), 0.42 + 0.43 * job["index"].toInt() / qMax(1, int(job["commands"].toArray().size())));
        updateJob(job);
        const bool visible = !job["projectId"].toString().isEmpty() && current.value("id") == job["projectId"];
        const bool structural = type == "move" || type == "remove" || type == "removeClips" || type == "addClip" || type == "assembleVideo" || type == "addLibraryAudio" ||
                                type == "split" || type == "splitAll" || type.startsWith("trim");
        queueAdvance(id, !visible ? 0 : structural && !reducedMotion ? 420 : 180);
    };
    auto doc = db.get("documents", pid);
    if (j["verifiedEditing"].toBool() && j["activityStepId"] != cmd["stepId"]) {
        j["activityStepId"] = cmd["stepId"];
        j["stepStartRevision"] = doc["revision"];
        updateJob(j);
    }
    if (db.applied(step)) {
        done();
        return;
    }
    auto mark = [&] {
        db.markApplied(step);
        done();
    };
    const bool newSubtitle = type == "subtitle" && cmd["clipId"].toString().isEmpty();
    const bool fitToPicture = j["sceneNarration"].toBool() || j["editReview"].toObject()["continuous"].toBool();
    if (fitToPicture && (type == "narrate" || newSubtitle)) {
        const auto slot = Edit::videoCueDuration(doc, cmd["startMs"].toInteger(), cmd["durationMs"].toInteger());
        if (slot < 450) {
            j["fitSkippedStep"] = step;
            j["narrationFitSkipped"] = j["narrationFitSkipped"].toInt() + 1;
            updateJob(j);
            mark();
            return;
        }
        cmd["durationMs"] = slot;
    }
    const bool onScreen = !pid.isEmpty() && current.value("id") == pid;
    QString panelName;
    if (type == "subtitle" && cmd["clipId"].toString().isEmpty())
        panelName = "字幕";
    if (type == "setTransition") panelName = "转场";
    if (type == "import" || type == "addClip" || type == "makeProxy" || type == "relinkAsset")
        panelName = "素材";
    if (onScreen) {
        if (!panelName.isEmpty()) setPanel(panelName);
        if (cmd.contains("clipId"))
            setSelectedClipId(cmd["clipId"].toString());
        if (cmd.contains("startMs"))
            media->seek(cmd["startMs"].toInteger());
        else if (cmd.contains("atMs"))
            media->seek(cmd["atMs"].toInteger());
    }
    const auto index = j["index"].toInt();
    j["phase"] = type == "readClip" ? cmd["sourceVoice"].isObject() ? QStringLiteral("正在用原片音色重配旁白")
                                                                  : QStringLiteral("正在朗读已有片段")
                 : type == "narrate" ? QString("生成旁白 · %1 / %2").arg(index + 1).arg(j["commands"].toArray().size())
                                     : commandLabel(cmd);
    j["activityStepId"] = cmd["stepId"];
    j["activeClipId"] = cmd["clipId"];
    updateJob(j);
    if (j["manager"].toBool() && executeHomeCommand(j, cmd, step, done))
        return;
    if (j["homeManagerId"].isString()) {
        static const QSet<QString> managementOnly{"newProject", "addFolder", "openProject", "moveProject", "favorite",
            "trashProject", "restoreProject", "setAppearance", "setOutputDirectory", "setAutoMemory",
            "selectConnection", "addSource", "removeSource", "saveStyle", "deleteMemory"};
        require(!managementOnly.contains(type), "剪辑助手只能处理获分配的项目");
    }
    if (type == "closeVideoGaps") {
        qint64 closed = 0;
        for (const auto &gap : Edit::videoGaps(doc)) closed += gap.second - gap.first;
        if (edit(pid, type, {}, "AI", id, step)) {
            auto currentJob = db.get("jobs", id);
            auto review = currentJob["editReview"].toObject();
            review["closedMs"] = review["closedMs"].toInteger() + closed;
            currentJob["editReview"] = review;
            updateJob(currentJob);
        }
        done();
        return;
    }
    if (type == "autoMixAudio" || type == "unifyPicture") {
        executeFinishing(j, cmd, step, done);
        return;
    }
    if (type == "cleanSpeech" || type == "alignMusicBeats") {
        executeAudioTiming(j, cmd, step, done);
        return;
    }
    require(type != "placeMotionClip" && type != "placeMotionClips", "请通过动效生成工具写入片段");
    if (type == "reviseMotionGraphics") require(j["manualTechnical"].toBool(), "批量动效需要在属性面板中修改");
    if (type == "createMotionGraphic" || type == "reviseMotionGraphics") {
        executeMotion(j,cmd,step,done);
        return;
    }
    if (type == "generateSound") {
        require(!pid.isEmpty(), "请打开要添加音效的项目");
        const auto at = cmd["startMs"].toInteger(-1);
        const auto picture = Edit::videoTimelineRanges(doc);
        require(at >= 0 && (picture.isEmpty() || at < picture.last().second), "合成音效起点超出画面");
        const auto path = directory + "/generated/" + id + "/effect-" + cmd["stepId"].toString() + ".wav";
        const auto asset = GeneratedSound::asset(cmd, path);
        QJsonObject args{{"asset", asset}, {"kind", "effect"}, {"startMs", at}};
        if (cmd.contains("volumeDb")) args["volumeDb"] = cmd["volumeDb"];
        if (!picture.isEmpty()) args["durationMs"] = picture.last().second - at;
        edit(pid, "placeLibraryAudio", args, "AI", id, step);
        done();
        return;
    }
    if (type == "addLibraryAudio") {
        executeLibraryAudio(j, cmd, step, done);
        return;
    }
    if (type == "separateVocals") {
        const auto epoch = epochs.value(id);
        runStemSeparation(pid, cmd["clipId"].toString(), "AI", id, step, [this, id, epoch, done](QString error) {
            if (epochs.value(id) != epoch || !activeJobs.contains(id)) return;
            if (error.isEmpty()) done();
            else failJob(id, error);
        }, cmd["keep"].toString("both"));
        return;
    }
    if (type == "readClip") {
        const auto choice = cmd.contains("styleId") ? "style:" + cmd["styleId"].toString()
                                                    : cmd["voicePreset"].toString();
        const auto clipId = cmd["clipId"].toString();
        const bool original = cmd["sourceVoice"].isObject();
        qint64 slot = 0;
        if (j["editReview"].toObject()["requested"].toBool() || (original && !Edit::videoTimelineRanges(doc).isEmpty())) {
            const auto pair = Edit::speechClips(doc, clipId);
            const auto existing = pair["voice"].toObject();
            const auto voice = existing.isEmpty() ? pair["caption"].toObject() : existing;
            const auto at = voice["startMs"].toInteger();
            auto ceiling = Edit::videoCueDuration(doc, at, std::numeric_limits<qint64>::max());
            for (const auto &entry : doc["clips"].toArray()) {
                const auto next = entry.toObject();
                const auto start = next["startMs"].toInteger();
                if (next["track"] == "voice" && !next["disabled"].toBool() && next["videoLane"] == voice["videoLane"] && start > at)
                    ceiling = qMin(ceiling, start - at);
            }
            require(ceiling >= 450, "旁白起点没有足够的连续画面，请先调整这段声音的位置");
            slot = ceiling;
        }
        if (original) {
            extractOriginalVoice(j, sourceVoiceReference(db, j, cmd["sourceVoice"].toObject()),
                [this, pid, clipId, id, step, done, slot](QJsonObject reference) {
                    synthesizeClip(pid, clipId, {}, false, id, step, done, slot, reference);
                });
        } else {
            synthesizeClip(pid, clipId, choice, false, id, step, done, slot);
        }
        return;
    }
    if (type == "narrate") {
        require(!pid.isEmpty(), "请指定要配音的草稿");
        const auto lines = cmd["captionLines"].toArray();
        if (!lines.isEmpty()) {
            QString joined;
            for (const auto &line : lines) {
                const auto content = AudioTiming::spokenText(line.toString());
                require(!content.isEmpty() && line.toString().size() <= 48, "请将整段文案拆成便于阅读的短字幕");
                joined += content;
            }
            require(lines.size() >= 2 && lines.size() <= 12 && joined == AudioTiming::spokenText(cmd["text"].toString()) &&
                    cmd["durationMs"].toInteger() <= 30000, "分行字幕须保持整段旁白的文案和顺序");
            for (const auto &entry : cmd["replaceVoiceClipIds"].toArray()) {
                const auto clipId = entry.toString();
                require(Edit::speechClips(doc, clipId)["voice"].toObject()["id"] == clipId, "请指定要重新合成的旁白片段");
            }
        } else require(cmd["replaceVoiceClipIds"].toArray().isEmpty(), "重配整段旁白时需要提供分行字幕");
        if (cmd.value("voicePreset") == "system" && j["style"].toObject()["voicePreset"] != "system" &&
            !containsAny(j["prompt"].toString(), {"系统语音", "系统音色", "婷婷", "Tingting"}))
            cmd.remove("voicePreset");
        auto subdir = directory + "/generated/" + id;
        require(QDir().mkpath(subdir), "无法创建配音目录");
        const auto path = subdir + "/" + cmd["stepId"].toString() + ".wav";
        const auto epoch = epochs.value(id);
        auto commitVoice = [this, id, pid, epoch, step, cmd, subdir, path, done](const QJsonObject &result,
                                                                         QString err) {
            if (epochs.value(id) != epoch || !activeJobs.contains(id))
                return;
            if (!err.isEmpty()) {
                failJob(id, err);
                return;
            }
            auto a = MediaEngine::probe(path);
            if (a["durationMs"].toInteger() <= 0) {
                failJob(id, "合成的旁白文件不可读");
                return;
            }
            a["id"] = newId();
            a["path"] = path;
            a["kind"] = "audio";
            a["name"] = cmd["text"].toString().left(32);
            a["waveform"] = MediaEngine::timelineArtwork(path, directory + "/timeline")["waveform"];
            const auto duration = a["durationMs"].toInteger();
            auto args = cmd;
            args["asset"] = a;
            auto currentJob = db.get("jobs", id);
            const auto synthesisStyle = currentJob["style"].toObject();
            if (args.contains("startMs")) {
                const auto latest = db.get("documents", pid);
                QSet<QString> earlierNarration;
                for (const auto &entry : latest["assets"].toArray()) {
                    const auto item = entry.toObject();
                    const auto file = item["path"].toString();
                    if (file != path && file.startsWith(subdir + "/"))
                        earlierNarration.insert(item["id"].toString());
                }
                auto at = args["startMs"].toInteger();
                QList<QPair<qint64, qint64>> occupied;
                for (const auto &entry : latest["clips"].toArray()) {
                    const auto clip = entry.toObject();
                    if (clip["track"] != "voice" || !earlierNarration.contains(clip["assetId"].toString()) ||
                        cmd["replaceVoiceClipIds"].toArray().contains(clip["id"])) continue;
                    const auto start = clip["startMs"].toInteger();
                    occupied.append({start, start + clip["durationMs"].toInteger()});
                }
                std::sort(occupied.begin(), occupied.end());
                for (const auto &[start, end] : occupied) {
                    if (start >= at + duration) break;
                    at = qMax(at, end);
                }
                if ((!cmd["captionLines"].toArray().isEmpty() || currentJob["sceneNarration"].toBool() ||
                     currentJob["editReview"].toObject()["continuous"].toBool()) &&
                    Edit::videoCueDuration(latest, at, duration) < duration) {
                    if (!cmd["captionLines"].toArray().isEmpty()) {
                        failJob(id, QStringLiteral("整段旁白实际读了 %1 毫秒，当前连续画面容纳不下，请调整整段时长或断段位置").arg(duration));
                        return;
                    }
                    currentJob["fitSkippedStep"] = step;
                    currentJob["narrationFitSkipped"] = currentJob["narrationFitSkipped"].toInt() + 1;
                    updateJob(currentJob);
                    db.markApplied(step);
                    logUsage(result, currentJob, "speech");
                    done();
                    return;
                }
                args["startMs"] = at;
            }
            const auto requestedPreset = cmd["voicePreset"].toString(synthesisStyle["voicePreset"].toString());
            // The worker sees an ordinary reference voice; keep the selected ID in the project.
            const auto preset = requestedPreset.startsWith("learned:") ? requestedPreset
                                : result["voicePreset"].toString(requestedPreset);
            if (!preset.isEmpty()) {
                const bool usesStyleService = preset.startsWith("learned:") && !synthesisStyle["ttsConnectionId"].toString().isEmpty();
                const bool styled = !cmd.contains("voicePreset") && (preset == "system" || preset == "reference" || usesStyleService);
                const auto styleId = synthesisStyle["id"].toString();
                args["speechChoice"] = styled && !styleId.isEmpty() ? "style:" + styleId : preset;
            }
            const auto reference = result["speechReference"].toObject();
            auto source = result["source"].toString();
            if (!reference.isEmpty()) {
                args["speechReference"] = reference;
                source += QStringLiteral(" · 原片 %1").arg(reference["assetName"].toString());
            }
            if (!source.isEmpty()) args["speechSource"] = source;
            args["durationMs"] = duration;
            args["caption"] = cmd["caption"].toBool(true);
            QJsonObject look;
            if (const auto replace = cmd["replaceVoiceClipIds"].toArray(); !replace.isEmpty()) {
                const auto pair = Edit::speechClips(db.get("documents", pid), replace.first().toString());
                const auto old = pair["caption"].toObject();
                for (const auto key : Edit::captionAppearanceKeys)
                    if (old.contains(key)) look[key] = old[key];
            }
            mergeCaptionStyle(look, synthesisStyle["captionStyle"].toObject(), cmd);
            args["captionStyle"] = look;
            if (result["alignedCaptions"].isArray()) args["alignedCaptions"] = result["alignedCaptions"];
            try {
                // Older versions saved voice before its caption. Resume that pair, even if no
                // explicit start time was present in the original narration command.
                if (db.applied(step + "/voice")) {
                    const auto project = db.get("documents", pid);
                    QString assetId;
                    for (const auto &entry : project["assets"].toArray()) {
                        const auto asset = entry.toObject();
                        if (asset["path"] == path) assetId = asset["id"].toString();
                    }
                    for (const auto &entry : project["clips"].toArray()) {
                        const auto clip = entry.toObject();
                        if (clip["track"] != "voice" || clip["assetId"] != assetId || assetId.isEmpty()) continue;
                        args["pairId"] = clip["pairId"];
                        args["startMs"] = clip["startMs"];
                        break;
                    }
                }
                const bool written = edit(pid, "voiceClip", args, "AI", id, step);
                auto job = db.get("jobs", id);
                auto usageRoute = job;
                if (result["source"].toString().startsWith("Azure Speech")) {
                    auto serviceStyle = synthesisStyle;
                    serviceStyle["ttsConnectionId"] = "azure-speech";
                    usageRoute["style"] = serviceStyle;
                }
                logUsage(result, usageRoute, "speech");
                if (!source.isEmpty()) job["voiceSource"] = source;
                if (written && !reference.isEmpty()) {
                    if (!cmd["replaceVoiceClipIds"].toArray().isEmpty()) {
                        job["originalVoiceParagraphs"] = job["originalVoiceParagraphs"].toInt() + 1;
                        job["originalVoiceParagraphReplaced"] = job["originalVoiceParagraphReplaced"].toInt() +
                            cmd["replaceVoiceClipIds"].toArray().size();
                    } else job["originalVoiceAdditions"] = job["originalVoiceAdditions"].toInt() + 1;
                }
                updateJob(job);
                done();
            } catch (const std::exception &e) {
                failJob(id, QString::fromUtf8(e.what()));
            }
        };
        const auto finishVoice = [this, id, epoch, path, lines, cmd, commitVoice](QJsonObject result, QString error) {
            if (epochs.value(id) != epoch || !activeJobs.contains(id)) return;
            if (lines.isEmpty() || !error.isEmpty()) {
                commitVoice(result, error);
                return;
            }
            const auto duration = MediaEngine::probe(path)["durationMs"].toInteger();
            auto slot = cmd["durationMs"].toInteger();
            const auto job = db.get("jobs", id);
            if (job["timelineRebuildTarget"].isString()) {
                const auto doc = db.get("documents", job["projectId"].toString());
                const auto at = cmd["startMs"].toInteger();
                const auto limit = narrationWindowEnd(job["commands"].toArray(), job["index"].toInt(), Edit::filmEnd(doc));
                slot = Edit::videoCueDuration(doc, at, qMax<qint64>(0, limit - at));
            }
            if (duration > slot) {
                failJob(id, QStringLiteral("整段旁白实测 %1 毫秒，只能使用 %2 毫秒。保留完整句意并缩短这段文案，或在主轨长度内重新安排后续段落。")
                    .arg(duration).arg(slot));
                return;
            }
            auto *worker = new QFutureWatcher<QPair<QJsonArray, QString>>(this);
            connect(worker, &QFutureWatcherBase::finished, this, [this, id, worker, commitVoice, result]() mutable {
                const auto [captions, problem] = worker->result();
                worker->deleteLater();
                result["alignedCaptions"] = captions;
                try { commitVoice(result, problem); }
                catch (const std::exception &e) { failJob(id, QString::fromUtf8(e.what())); }
            });
            worker->setFuture(QtConcurrent::run([path, duration, lines]() -> QPair<QJsonArray, QString> {
                try { return {AudioTiming::alignCaptionLines(path, duration, lines), {}}; }
                catch (const std::exception &e) { return {{}, QString::fromUtf8(e.what())}; }
            }));
        };
        if (!cmd["sourceVoice"].isObject() && QFileInfo::exists(path) && MediaEngine::probe(path)["durationMs"].toInteger() > 0) {
            finishVoice({}, {});
            return;
        }
        auto style = j["style"].toObject();
        if (cmd.contains("voicePreset")) {
            const auto option = voiceOption(cmd["voicePreset"].toString());
            require(!option.isEmpty(), "指定的配音音色已不可用");
            style["voicePreset"] = cmd["voicePreset"];
            style.remove("ttsConnectionId");
        }
        if (cmd.contains("rateWPM")) {
            auto f = style["features"].toObject();
            f["rateWPM"] = cmd["rateWPM"];
            style["features"] = f;
        }
        if (cmd["sourceVoice"].isObject() || (j["sourceStudy"].toBool() && wantsSourceVoice(editIntent(j)))) {
            extractOriginalVoice(j, sourceVoiceReference(db, j, cmd["sourceVoice"].toObject()),
                [this, id, cmd, style, path, finishVoice](QJsonObject reference) mutable {
                useOriginalVoice(style, reference);
                launchWorker(id, {{"op", "speak"}, {"cacheDir", directory + "/analysis"}, {"text", cmd["text"]}, {"output", path}, {"style", style},
                    {"connection", QJsonObject{{"id", "local"}, {"kind", "local"}}}, {"rateWPM", cmd["rateWPM"]},
                    {"durationMs", cmd["durationMs"]}, {"paragraphSpeech", cmd["captionLines"].isArray()}}, [finishVoice, reference](QJsonObject result, QString error) {
                        if (error.isEmpty()) result["speechReference"] = reference;
                        finishVoice(result, error);
                    });
            });
            return;
        }
        applyLearnedVoice(style);
        auto cc = speechConnection(style);
        if (cc["kind"] == "fish")
            style["voicePreset"] = "reference";
        launchWorker(id,
                     {{"op", "speak"}, {"cacheDir", directory + "/analysis"},
                      {"text", cmd["text"]},
                      {"output", path},
                      {"style", style},
                      {"connection", cc},
                      {"rateWPM", cmd["rateWPM"]},
                      {"paragraphSpeech", !lines.isEmpty()},
                      {"durationMs", cmd["durationMs"]}},
                     finishVoice);
        return;
    }
    if (type == "makeProxy" || type == "relinkAsset") {
        assetCommand(pid, type, cmd, j, step, done);
        return;
    }
    if (type == "trashProject" || type == "restoreProject") {
        recycleCommand(j, cmd, step);
        done();
        return;
    }
    if (type == "setAppearance") {
        const QString mode = cmd.value("mode").toString();
        require(QStringList{"system", "light", "dark"}.contains(mode), "不支持的显示模式");
        QSettings settings(directory + "/appearance.ini", QSettings::IniFormat);
        settings.setValue("Appearance/mode", mode);
        settings.sync();
        require(settings.status() == QSettings::NoError, "显示模式未能保存");
        emit appearanceRequested(mode);
        mark();
        return;
    }
    if (manageCommand(j, cmd, step)) {
        done();
        return;
    }
    if (type == "remember") {
        const auto sc = cmd["scope"].toString();
        remember(cmd["text"].toString(), sc == "global" || pid.isEmpty() ? "global" : pid,
                 "用户指令 · " + j["prompt"].toString().left(100));
        mark();
        return;
    }
    if (type == "history" || type == "listProjects" || type == "listStyles" || type == "listMemory" ||
        type == "listConnections" || type == "usage") {
        QJsonArray list = type == "history"           ? db.history(pid, 12)
                          : type == "listProjects"    ? db.list("projects")
                          : type == "listStyles"      ? db.list("styles")
                          : type == "listMemory"      ? db.list("memory")
                          : type == "listConnections" ? db.list("connections")
                                                      : db.list("usage");
        QStringList lines;
        if (type == "usage") {
            qint64 in = 0, out = 0, hit = 0, local = 0;
            for (auto r : list) {
                auto u = r.toObject();
                in += u["input"].toInteger();
                out += u["output"].toInteger();
                hit += u["cached"].toInteger();
                local += u["localHits"].toInteger();
            }
            lines << QString("已统计输入 %1、输出 %2、缓存输入 %3 token，本地素材复用 %4 次。")
                         .arg(in)
                         .arg(out)
                         .arg(hit)
                         .arg(local);
        } else
            for (auto v : list) {
                auto r = v.toObject();
                if (!r["trashedAt"].toString().isEmpty())
                    continue;
                lines << r["name"].toString(r["text"].toString(r["label"].toString()));
                if (lines.size() >= 25)
                    break;
            }
        say(scopeId, lines.isEmpty() ? "当前没有相关记录。" : lines.join('\n'));
        mark();
        return;
    }
    if (type == "newProject") {
        QString created;
        db.transaction([&] {
            created = createDocument(cmd["name"].toString());
            if (pid.isEmpty() && !j["manager"].toBool()) {
                auto next = db.get("jobs", id);
                next["projectId"] = created;
                db.put("jobs", id, next);
                db.put("jobHeads", id, jobSummary(next));
            }
            db.markApplied(step);
        });
        emit libraryChanged();
        say(scopeId, "已新建「" + db.get("projects", created)["name"].toString() + "」。");
        done();
        return;
    }
    if (type == "addFolder") {
        const auto name = cmd["name"].toString().trimmed();
        require(!name.isEmpty(), "文件夹名为空");
        db.transaction([&] {
            bool exists = false;
            for (auto f : db.list("folders"))
                if (f.toObject()["name"] == name)
                    exists = true;
            if (!exists) {
                auto key = newId();
                db.put("folders", key, {{"id", key}, {"name", name}});
            }
            db.markApplied(step);
        });
        emit libraryChanged();
        done();
        return;
    }
    if (type == "openProject") {
        auto target = cmd["projectId"].toString(pid);
        require(!db.get("projects", target).isEmpty(), "没有找到这个项目");
        openProject(target);
        mark();
        return;
    }
    if (type == "import") {
        QString path = localPath(cmd["path"].toVariant());
        bool known = false;
        for (auto a : doc["assets"].toArray())
            if (a.toObject()["path"] == path)
                known = true;
        if (known) {
            mark();
            return;
        }
        bool allowed = false;
        for (auto a : j["attachments"].toArray()) {
            auto src = a.toObject()["path"].toString();
            if (includesPath(src, path))
                allowed = true;
        }
        require(allowed, "该文件尚未附到本条指令");
        require(!QFileInfo(path).isDir(), "请选择目录中的视频，或在资料库按目录创建批次");
        const auto epoch = epochs.value(id);
        auto watcher = new QFutureWatcher<QPair<QJsonArray, QStringList>>(this);
        connect(watcher, &QFutureWatcherBase::finished, this, [=, this] {
            watcher->deleteLater();
            if (epochs.value(id) != epoch || !activeJobs.contains(id))
                return;
            try {
                auto [assets, errors] = watcher->result();
                require(!assets.isEmpty(), errors.isEmpty() ? QStringLiteral("素材无法读取") : errors.join("、"));
                edit(pid, "importAssets", {{"assets", assets}, {"append", true}}, "AI", id, step);
                done();
            } catch (const std::exception &err) {
                failJob(id, QString::fromUtf8(err.what()));
            }
        });
        watcher->setFuture(QtConcurrent::run([path, cache = directory] {
            QStringList errors;
            auto assets = probeFiles({path}, cache, errors);
            return qMakePair(assets, errors);
        }));
        return;
    }
    if (type == "search") {
        QString query = cmd["query"].toString();
        QStringList found;
        for (auto v : db.list(SourceAnalysis::factsSpace)) {
            auto r = v.toObject();
            if ((r["text"].toString() + r["path"].toString()).contains(query, Qt::CaseInsensitive))
                found << r["path"].toString();
        }
        say(scopeId, found.isEmpty() ? "本机已分析的素材中没有匹配项。" : found.join('\n'));
        mark();
        return;
    }
    if (type == "undo" || type == "redo" || type == "undoRound") {
        require(!pid.isEmpty(), "请指定要撤销或重做的项目");
        auto entries = db.undoEntries(pid, type == "redo", type == "undoRound");
        require(!entries.isEmpty(), "没有可操作的历史记录");
        db.transaction([&] {
            for (auto v : entries) {
                auto e = v.toObject();
                Edit::replay(doc, e["patch"].toArray(), type != "redo");
                db.markUndo(e["seq"].toInteger(), type != "redo");
            }
            doc["updatedAt"] = nowISO();
            doc["revision"] = doc["revision"].toInteger() + 1;
            db.saveDocument(doc);
            db.markApplied(step);
        });
        refreshProject(pid);
        done();
        return;
    }
    if (type == "rename") {
        QString instruction = j["prompt"].toString();
        for (const auto &g : j["acceptedGuides"].toArray())
            instruction += " " + g.toObject()["text"].toString();
        cmd["manual"] = containsAny(
            instruction, {"重命名", "更名", "改名", "改为", "改成", "取名", "命名为", "叫作", "叫做", "rename"});
    }
    require(!pid.isEmpty(), "请提供要编辑的项目或视频");
    auto args = cmd;
    if (type == "subtitle" && cmd["clipId"].toString().isEmpty()) {
        mergeCaptionStyle(args, j["style"].toObject()["captionStyle"].toObject(), cmd);
    }
    edit(pid, type, args, "AI", id, step);
    done();
}
void Studio::exportJob(QJsonObject j) {
    const QString id = j["id"].toString(), pid = j["projectId"].toString();
    if (renderers.contains(id))
        return;
    if (!renderers.isEmpty() || media->exporting()) {
        if (j["phase"] != "等待导出") {
            j["phase"] = "等待导出";
            updateJob(j);
        }
        queueAdvance(id, 250);
        return;
    }
    auto doc = j["exportDocument"].toObject();
    if (doc.isEmpty())
        doc = db.get("documents", pid);
    else {
        auto snapshots = doc["assets"].toArray(), latest = db.get("documents", pid)["assets"].toArray();
        for (int i = 0; i < snapshots.size(); ++i) {
            auto a = snapshots[i].toObject();
            if (QFileInfo::exists(a["path"].toString()))
                continue;
            const int at = indexOfId(latest, a["id"].toString());
            if (at >= 0 && QFileInfo::exists(latest[at].toObject()["path"].toString())) {
                a["path"] = latest[at].toObject()["path"];
                snapshots[i] = a;
            }
        }
        doc["assets"] = snapshots;
    }
    require(!doc["clips"].toArray().isEmpty(), "没有可导出的片段");
    auto dest = j["outputPath"].toString();
    if (dest.isEmpty()) {
        const auto part = j["exportPart"].toObject();
        const auto dir = exportFolder(doc, part["directory"].toString(), j["sourcePath"].toString());
        require(QDir().mkpath(dir), "无法创建导出目录");
        dest = freeExportPath(dir, part["name"].toString(doc["name"].toString()));
        j["outputPath"] = dest;
        j["stageFile"] = QDir(dir).filePath(".ant-" + id + ".mp4");
        j["exportDocument"] = doc;
    }
    const QString staged = j["stageFile"].toString();
    j["phase"] = "导出成片";
    j["progress"] = .88;
    updateJob(j);
    if (QFileInfo::exists(dest) && !j["fingerprint"].toString().isEmpty() &&
        fingerprint(dest) == j["fingerprint"].toString()) {
        finishJob(j);
        return;
    }
    auto publish = [this, id, dest, staged] {
        auto job = db.get("jobs", id);
        auto info = MediaEngine::probe(staged);
        require(info["durationMs"].toInteger() > 0, "导出文件校验失败");
        job["fingerprint"] = fingerprint(staged);
        require(!job["fingerprint"].toString().isEmpty(), "无法读取导出文件");
        QString output = dest;
        if (QFileInfo::exists(output))
            output = freeExportPath(QFileInfo(dest).absolutePath(), QFileInfo(dest).completeBaseName());
        job["outputPath"] = output;
        updateJob(job);
        require(QFile::rename(staged, output), "成片移动失败，可重试此步骤");
        finishJob(job);
    };
    if (QFileInfo::exists(staged)) {
        publish();
        return;
    }
    auto renderer = new MediaEngine(this);
    renderers.insert(id, renderer);
    const auto epoch = epochs.value(id);
    connect(renderer, &MediaEngine::exportChanged, this, [this, id, epoch, renderer] {
        if (epochs.value(id) != epoch)
            return;
        auto job = db.get("jobs", id);
        double p = .88 + .115 * renderer->exportProgress();
        if (p > job["progress"].toDouble() + .01) {
            job["progress"] = p;
            updateJob(job);
        }
    });
    connect(renderer, &MediaEngine::exportFinished, this,
            [this, id, epoch, renderer, publish](const QString &, const QString &err) {
                if (renderers.value(id) == renderer)
                    renderers.remove(id);
                renderer->deleteLater();
                if (epochs.value(id) != epoch || !activeJobs.contains(id))
                    return;
                try {
                    if (!err.isEmpty())
                        throw std::runtime_error(err.toStdString());
                    publish();
                } catch (const std::exception &e) {
                    failJob(id, QString::fromUtf8(e.what()));
                }
            });
    renderer->exportProject(doc, staged);
}
void Studio::publishTimelineRebuild(QJsonObject &job) {
    const auto target = job["timelineRebuildTarget"].toString(), draftId = job["projectId"].toString();
    const auto id = job["id"].toString();
    const auto original = db.get("documents", target);
    auto draft = db.get("documents", draftId);
    require(original["revision"] == job["timelineRebuildBaseRevision"] && !original.isEmpty(),
            "原时间线在重剪期间已更改，重新发起可按最新草稿重剪");
    require(draft["internalTimelineDraft"].toBool() && Edit::filmEnd(draft) > 0 && Edit::videoGaps(draft).isEmpty(),
            "重剪后的画面缺失或有空段");
    require(Edit::trimFilmTail(draft) == 0, "重剪后的时间线仍有元素超出画面");
    const auto clips = draft["clips"].toArray(), newAssets = draft["assets"].toArray();
    const bool requiresVoice = wantsSourceVoice(editIntent(job)) && !optionalSourceNarration(editIntent(job));
    int pictures = 0, narration = 0;
    for (const auto &entry : clips) {
        const auto clip = entry.toObject();
        if (clip["disabled"].toBool()) continue;
        if (clip["track"] == "video" && clip["videoLane"].toString().isEmpty() && clip["opacity"].toDouble(1) > 0) ++pictures;
        if (clip["track"] != "voice" || !requiresVoice) continue;
        const auto index = indexOfId(newAssets, clip["assetId"].toString());
        const auto asset = index < 0 ? QJsonObject{} : newAssets.at(index).toObject();
        require(!sourceVoiceReference(db, job, clip["speechReference"].toObject()).isEmpty() &&
                    QFileInfo(asset["path"].toString()).isFile(), "旁白缺少可核对的原片音色或音频文件");
        ++narration;
    }
    require(pictures > 0, "重剪方案缺少主轨画面");
    require(!requiresVoice || narration > 0, "重剪方案还缺少原片音色旁白");

    auto result = without(original, {"markers", "workRange", "exportSegments"});
    auto assets = original["assets"].toArray();
    for (const auto &value : newAssets) {
        const auto index = indexOfId(assets, value.toObject()["id"].toString());
        if (index < 0) assets.append(value);
        else assets.replace(index, value);
    }
    result["clips"] = clips;
    result["assets"] = assets;
    for (const auto *key : {"width", "height", "fps", "fpsAutomatic", "formatManual", "markers", "workRange", "exportSegments"}) {
        if (draft.contains(key)) result[key] = draft[key];
    }
    Edit::updateFrameRate(result);
    const auto patch = Edit::diff(original, result);
    result["revision"] = original["revision"].toInteger() + 1;
    result["updatedAt"] = nowISO();
    job["projectId"] = target;
    job.remove("timelineRebuildTarget");
    job["timelineRebuildPublished"] = true;
    job["verifiedRevision"] = result["revision"];
    job["updatedAt"] = nowISO();
    db.transaction([&] {
        db.saveDocument(result);
        db.record(target, "AI", QStringLiteral("用原片重剪时间线"), id, patch);
        db.discardTimelineDraft(draftId);
        db.put("jobs", id, job);
        db.put("jobHeads", id, jobSummary(job));
    });
    persisted = true;
    refreshProject(target, true, result);
    Diagnostics::record("timeline_rebuild.published", {{"jobId", Diagnostics::id(id)}, {"projectId", Diagnostics::id(target)},
        {"revision", result["revision"]}, {"pictureEndMs", Edit::filmEnd(result)}, {"shotCount", pictures}, {"narrationCount", narration}});
}

void Studio::finishJob(QJsonObject j) {
    const auto id = j["id"].toString(), s = j["scope"].toString(), mid = j["messageId"].toString();
    activeJobs.remove(id);
    releaseSourceAnalysis(id);
    safe([&] { suggestProjectTitle(j, true); });
    j["status"] = "completed";
    setGuideStatus(j, "queued");
    const auto review = j["editReview"].toObject();
    j["phase"] = j["analysisOnly"].toBool() ? "画面分析已保存"
                 : review["requested"].toBool() ? "复检完成"
                 : j["nameFromContent"].toBool() && !j["manager"].toBool() ? (j["titleUnchanged"].toBool() ? "已保留原名" : "已命名")
                 : j["expertReview"].toObject()["status"] == "needsChanges" ? "审片待处理"
                 : !j["outputPath"].toString().isEmpty() ? "已导出"
                 : j["commands"].toArray().isEmpty() && !j["analysis"].toArray().isEmpty() ? "未修改时间线"
                 : "已完成";
    j["progress"] = 1.0;
    const auto replaced = j["originalVoiceReplacements"].toInt(), added = j["originalVoiceAdditions"].toInt();
    const auto paragraphs = j["originalVoiceParagraphs"].toInt(), groupedTakes = j["originalVoiceParagraphReplaced"].toInt();
    if (!j["sourceStudy"].toBool() && replaced + added + paragraphs > 0) {
        QStringList results;
        if (replaced > 0) results << QStringLiteral("替换 %1 段现有旁白").arg(replaced);
        if (paragraphs > 0) results << QStringLiteral("将 %1 段旧配音重配为 %2 段连贯旁白，字幕逐句显示").arg(groupedTakes).arg(paragraphs);
        if (added > 0) results << QStringLiteral("新增 %1 段旁白").arg(added);
        const auto name = j["originalVoice"].toObject()["assetName"].toString();
        const auto reply = QStringLiteral("已用原片「%1」的参考音色%2。").arg(name, results.join(QStringLiteral("，")));
        j["reply"] = reply;
        j["planSummary"] = reply;
    }
    if (j["sourceStudy"].toBool() && !j["commands"].toArray().isEmpty() && !j["projectId"].toString().isEmpty()) {
        const auto document = db.get("documents", j["projectId"].toString());
        const auto clips = document["clips"].toArray();
        const auto assets = document["assets"].toArray();
        int shots = 0, voice = 0;
        for (const auto &entry : clips) {
            const auto clip = entry.toObject();
            if (clip["disabled"].toBool()) continue;
            if (clip["track"] == "video" && clip["videoLane"].toString().isEmpty()) ++shots;
            if (clip["track"] != "voice") continue;
            const auto index = indexOfId(assets, clip["assetId"].toString());
            if (index >= 0 && assets.at(index).toObject()["path"].toString().startsWith(directory + "/generated/" + id + "/")) ++voice;
        }
        auto outcome = QStringLiteral("已分析 %1 条原片，剪成 %2 秒的草稿，共 %3 个主轨镜头。").arg(j["analysis"].toArray().size())
            .arg(QString::number(Edit::filmEnd(document) / 1000., 'f', 2)).arg(shots);
        if (wantsSourceVoice(editIntent(j))) outcome += voice > 0
            ? QStringLiteral("用原素材音色新增 %1 段配音。").arg(voice) : QStringLiteral("本轮新增配音 0 段。");
        int unavailable = 0;
        for (const auto &entry : j["analysis"].toArray())
            if (db.get(SourceAnalysis::dataSpace, entry.toObject()["ref"].toString())["audio"].toObject()["status"] == "unavailable") ++unavailable;
        if (unavailable) outcome += QStringLiteral("%1 条原片的原声转录未完成。").arg(unavailable);
        j["reply"] = outcome;
        j["planSummary"] = outcome;
    }
    if (j.value("exportDocument").isObject())
        j["expectedStillRanges"] = FinishAnalysis::stillRanges(j.value("exportDocument").toObject());
    j.remove("exportDocument");
    updateJob(j);
    bool grouped = !j["batchId"].toString().isEmpty();
    bool others = false, failed = false;
    int count = 0;
    int retainedNames = 0;
    QStringList delivered;
    for (auto v : db.list("jobHeads")) {
        auto c = v.toObject();
        if (c["messageId"] != mid)
            continue;
        if (!c["manager"].toBool() && !c["analysisOnly"].toBool() && !c["exportOnly"].toBool())
            ++count;
        if (c["phase"] == "已保留原名") ++retainedNames;
        if (c["stage"] == "export" && c["status"] == "completed" && !c["outputPath"].toString().isEmpty())
            delivered.append(c["outputPath"].toString());
        if (c["status"] == "failed" && !c["analysisOnly"].toBool())
            failed = true;
        if (!doneJob(c) && !(c["analysisOnly"].toBool() && c["status"] == "paused"))
            others = true;
    }
    grouped = grouped || (s == "home" && count > 0 &&
                           (j["manager"].toBool() || j["homeManagerId"].isString()));
    if (!others && s != "export") {
        setMessageStatus(s, mid, failed ? "error" : "done");
        QString msg = grouped ? QString("已处理 %1 项剪辑任务。%2")
                                    .arg(count)
                                    .arg(failed ? "有项目需要单独重试。" : "可在批量任务中查看草稿和成片。")
                              : j["reply"].toString();
        if (grouped && j["nameFromContent"].toBool())
            msg = failed ? QStringLiteral("项目命名已处理，未完成的项目可单独重试。")
                         : retainedNames ? QString("已更新 %1 个项目的名称，%2 个保留原名。")
                                               .arg(count - retainedNames).arg(retainedNames)
                         : QString("已按视频内容命名 %1 个项目。").arg(count);
        if (!grouped && !j["sourceStudy"].toBool() && replaced + added == 0 && review["done"].toBool() &&
            (review["warning"].toBool() || !j["audioNotices"].toArray().isEmpty()) &&
            !review["requested"].toBool() && !j["commands"].toArray().isEmpty())
            msg = QStringLiteral("已保存本轮修改。");
        if (delivered.size() == 1)
            msg += "\n成片已导出到 " + delivered.first();
        else if (delivered.size() > 1)
            msg += QString("\n已分别导出 %1 个文件，可在「导出」打开。\n%2")
                .arg(delivered.size()).arg(delivered.mid(0, 6).join('\n'));
        const auto soundtrack = j["libraryAudioDelivered"].toArray();
        if (!grouped && !soundtrack.isEmpty()) {
            QStringList titles;
            bool credit = false;
            for (const auto &entry : soundtrack) {
                const auto track = entry.toObject();
                titles.append(QStringLiteral("「%1」").arg(track["title"].toString()));
                credit |= track["requiresCredit"].toBool();
            }
            titles.removeDuplicates();
            msg += "\n已添加 " + titles.join("、") + "。";
            if (credit) msg += QStringLiteral("发布时请在「音频 → 已缓存」复制并附上曲目署名。");
        }
        if (!grouped && j["narrationFitSkipped"].toInt() > 0)
            msg += QString("\n有 %1 句旁白超出可用画面时长，已跳过。").arg(j["narrationFitSkipped"].toInt());
        if (!j["automaticTitle"].toString().isEmpty())
            msg += QStringLiteral("\n项目已命名为「%1」。").arg(j["automaticTitle"].toString());
        if (!grouped) {
            const auto notes = j["audioNotices"].toArray();
            for (const auto &note : notes) msg += "\n" + note.toString();
            const auto expert = j["expertReview"].toObject();
            if (expert["summary"].isString()) {
                const auto status = expert["status"].toString();
                const auto heading = status == "passed" ? QStringLiteral("审片通过") :
                    status == "needsChanges" ? QStringLiteral("审片仍有问题") : QStringLiteral("审片");
                msg += "\n" + heading + " · " + expert["summary"].toString();
                if (j["expertRevisionCount"].toInt() > 0)
                    msg += QStringLiteral("（已自动返修 %1 轮）").arg(j["expertRevisionCount"].toInt());
            }
        }
        if (!grouped && review["done"].toBool()) {
            if (!msg.isEmpty()) msg += '\n';
            msg += QString("%1 · %2").arg(review["warning"].toBool() ? "复检提示" : "复检结果", review["report"].toString());
        }
        say(s, msg.isEmpty() ? (j["manager"].toBool() ? "已完成。" : "剪辑已完成并保存。") : msg,
            grouped ? QJsonObject{{"messageId", mid}} : j);
    } else if (!others && s == "export" && !delivered.isEmpty()) {
        feedback(QString("已导出 %1 个文件").arg(delivered.size()));
    }
    emit conversationChanged();
    emit jobsChanged();
    if (j["analysisOnly"].toBool()) {
        const auto parent = j["homeManagerId"].toString();
        if (db.get("jobs", parent)["stage"] == "awaitAnalysis") queueAdvance(parent);
    }
    QTimer::singleShot(0, this, [this, s, j] {
        safe([&] {
            pump();
            dispatchNext(s);
            const QString pid = j["projectId"].toString();
            if (!pid.isEmpty() && pid != s)
                dispatchNext(pid);
        });
    });
}
void Studio::failJob(const QString &id, const QString &reason, const std::source_location &where) {
    auto j = db.get("jobs", id);
    if (j.isEmpty())
        return;
    if (repairEditStep(j, reason)) return;
    Diagnostics::record("job.failed", {{"jobId", Diagnostics::id(j.value("id"))}, {"projectId", Diagnostics::id(jobSummary(j).value("projectId"))},
                        {"stage", j.value("stage")}, {"commandIndex", j.value("index").toInt()},
                        {"reason", Diagnostics::errorCode(reason)}}, Diagnostics::Level::Error, where);
    activeJobs.remove(id);
    releaseSourceAnalysis(id);
    if (!j["timelineRebuildTarget"].isString()) safe([&] { suggestProjectTitle(j, false); });
    j["status"] = "failed";
    setGuideStatus(j, "error");
    j["error"] = reason;
    j["phase"] = "需要重试";
    j["interruptedRevision"] = db.get("documents", j["projectId"].toString())["revision"];
    updateJob(j);
    auto s = j["scope"].toString();
    if (j["analysisOnly"].toBool()) {
        const auto parent = j["homeManagerId"].toString();
        if (db.get("jobs", parent)["stage"] == "awaitAnalysis") queueAdvance(parent);
    }
    if (s == "export") {
        failure(reason);
    } else {
        setMessageStatus(s, j["messageId"].toString(), "error");
        if (j["verifiedEditing"].toBool()) {
            const auto prefix = j["timelineRebuildTarget"].isString() ? QStringLiteral("原时间线仍在。")
                : j["verifiedSteps"].toArray().isEmpty() ? QStringLiteral("本轮尚未写入修改。")
                : QStringLiteral("本轮已核对 %1 步，草稿已保存。").arg(j["verifiedSteps"].toArray().size());
            const auto list = j["commands"].toArray();
            const auto index = j["index"].toInt(-1);
            const auto action = j["stage"] == "execute" && index >= 0 && index < list.size()
                ? commandLabel(list.at(index).toObject()) : j["checkingCompletion"].toBool()
                    ? QStringLiteral("核对原剪辑要求") : QStringLiteral("整理剩余操作");
            say(s, prefix + action + QStringLiteral("未能完成。") + ManagerContext::safeText(reason, 400), j);
        } else say(s, j["name"].toString() + " · " + reason, j);
    }
    emit jobsChanged();
    QTimer::singleShot(0, this, [this, s] {
        safe([&] {
            pump();
            dispatchNext(s);
        });
    });
}
void Studio::stopJob(const QString &id, bool pauseScope, bool cancel) {
    auto j = db.get("jobs", id);
    if (j.isEmpty() || doneJob(j))
        return;
    epochs[id]++;
    activeJobs.remove(id);
    releaseSourceAnalysis(id);
    const auto stopProcess = [](auto process) {
        if (!process) return;
        process->terminate();
        QTimer::singleShot(500, process.data(), [process] {
            if (process)
                process->kill();
        });
    };
    stopProcess(workers.take(id));
    stopProcess(cliWorkers.take(id));
    if (const auto rendering = motionRenders.take(id)) rendering->store(true);
    auto r = renderers.take(id);
    if (r)
        r->cancelExport();
    j["status"] = cancel ? "cancelled" : "paused";
    j["phase"] = cancel ? "已取消" : "已暂停";
    setGuideStatus(j, "stopped");
    j["interruptedRevision"] = db.get("documents", j["projectId"].toString())["revision"];
    updateJob(j);
    QString s = j["scope"].toString();
    if (pauseScope)
        db.put("paused", s, {{"value", true}});
    setMessageStatus(s, j["messageId"].toString(), "stopped");
    emit conversationChanged();
    if (cancel && j["analysisOnly"].toBool()) {
        const auto parent = j["homeManagerId"].toString();
        if (db.get("jobs", parent)["stage"] == "awaitAnalysis") queueAdvance(parent);
    }
    if (j["manager"].toBool() && j["stage"] == "awaitAnalysis") {
        for (const auto &entry : db.list("jobHeads")) {
            const auto child = entry.toObject();
            if (child["homeManagerId"] == id && child["analysisOnly"].toBool() &&
                !doneJob(child) && (cancel || child["status"] != "paused"))
                stopJob(child["id"].toString(), false, cancel);
        }
    }
}
void Studio::stopTask() {
    safe([&] {
        QString s = scope();
        db.put("paused", s, {{"value", true}});
        for (auto j : db.activeJobHeads()) {
            auto r = j.toObject();
            if ((r["scope"] == s || r["projectId"] == s) && liveJob(r))
                stopJob(r["id"].toString(), false);
        }
        const auto preparing = dispatching.take(s);
        if (!preparing.isEmpty()) {
            setMessageStatus(s, preparing, "stopped");
            if (auto worker = workers.value("reference/" + preparing)) worker->kill();
        }
        emit jobsChanged();
        emit conversationChanged();
        feedback("已停止本轮，草稿可继续手剪");
        pump();
    });
}
void Studio::resumeQueue() {
    safe([&] {
        QString s = scope();
        db.erase("paused", s);
        for (auto v : db.activeJobHeads()) {
            auto j = v.toObject();
            if ((j["scope"] == s || j["projectId"] == s) && j["status"] == "paused") {
                j = db.get("jobs", j["id"].toString());
                j["status"] = "cancelled";
                j["phase"] = "已停止";
                updateJob(j);
            }
        }
        dispatchNext(s);
        pump();
    });
}
void Studio::cancelJob(const QString &id) {
    safe([&] {
        stopJob(id, false, true);
        pump();
    });
}
void Studio::retryJob(const QString &id) {
    safe([&] {
        auto j = db.get("jobs", id);
        require(j["status"] == "failed" || j["status"] == "paused" || j["status"] == "cancelled",
                "这个任务无需重试");
        const auto target = j["timelineRebuildTarget"].toString(j["projectId"].toString());
        const auto project = db.get("projects", target);
        require(project["trashedAt"].toString().isEmpty(), "请先从最近删除恢复项目");
        require(!j["timelineRebuildTarget"].isString() || project["revision"] == j["timelineRebuildBaseRevision"],
                "原时间线已更新，请发一条新的重剪指令");
        j["status"] = "queued";
        j["phase"] = "等待继续";
        j.remove("error");
        for (const auto field : {"repairCount", "stepRepairCount", "completionRepairs", "lastRepairedIndex",
                                 "transientPlanRetries", "planValidationAttempts", "expertRevisionCount",
                                 "lastReviewInstruction", "reviewVisualRetried"}) j.remove(field);
        setGuideStatus(j, "steering");
        const auto doc = db.get("documents", j["projectId"].toString());
        if (!doc.isEmpty() && j["interruptedRevision"].isDouble() && doc["revision"] != j["interruptedRevision"] &&
            j["index"].toInt() < j["commands"].toArray().size() && !j["manualTechnical"].toBool() &&
            !j["manager"].toBool()) {
            j["manualContinuation"] = true;
            j["stage"] = "plan";
            j.remove("reviewRevision");
            j.remove("planFeedback");
        }
        if (j["sceneNarration"].toBool() && j["index"].toInt() == 0 &&
            j["commands"].toArray().isEmpty()) {
            j.remove("automaticVisionUnavailable");
            j.remove("visionNotice");
            j.remove("analysisConnection");
            j.remove("analysis");
            if (j["stage"] != "prepare")
                j["stage"] = "analyze";
        }
        db.erase("paused", j["scope"].toString());
        setMessageStatus(j["scope"].toString(), j["messageId"].toString(), "running");
        updateJob(j);
        pump();
    });
}
void Studio::setGuideStatus(const QJsonObject &job, const QString &status) {
    for (const auto field : {"guides", "handling"}) {
        for (const auto &item : job[field].toArray()) {
            const auto guide = item.toObject();
            const auto scope = guide["scope"].toString(job["scope"].toString()), id = guide["id"].toString();
            const auto previous = db.get("chat/" + scope, id)["status"].toString();
            if (previous == "steering" || (status == "steering" && (previous == "error" || previous == "stopped")))
                setMessageStatus(scope, id, status);
        }
    }
}

void Studio::steer(const QString &mid) {
    safe([&] {
        auto s = scope();
        auto m = db.get("chat/" + s, mid);
        require(m["status"] == "queued" || m["status"] == "pending", "这条消息当前不在队列中");
        QJsonObject guide{{"id", mid},
                          {"scope", s},
                          {"text", m["text"]},
                          {"selectedClipId", m["selectedClipId"]},
                          {"selectedClipIds", m["selectedClipIds"]},
                          {"playheadMs", m["playheadMs"]},
                          {"attachments", m["attachments"]}};
        int n = 0;
        for (auto v : db.activeJobHeads()) {
            auto j = v.toObject();
            if (!liveJob(j) || (j["scope"] != s && j["projectId"] != s))
                continue;
            if (!m["batchId"].toString().isEmpty() && m["batchId"] != j["batchId"])
                continue;
            if (j["stage"] == "export" || j["manager"].toBool() || j["analysisOnly"].toBool())
                continue;
            j = db.get("jobs", j["id"].toString());
            auto guides = j["guides"].toArray();
            guides.append(guide);
            j["guides"] = guides;
            updateJob(j);
            ++n;
        }
        if (n == 0 && s != "home" && dispatching.contains(s)) {
            auto owner = db.get("chat/" + s, dispatching.value(s));
            if (owner["status"] == "running") {
                auto guides = owner["earlyGuides"].toArray();
                guides.append(guide);
                owner["earlyGuides"] = guides;
                db.transaction([&] {
                    recordMessage(s, owner);
                    setMessageStatus(s, mid, "steering");
                });
                emit conversationChanged();
                return;
            }
        }
        if (n == 0) {
            feedback("当前任务已到导出或完成阶段，消息保留在队列中");
            return;
        }
        setMessageStatus(s, mid, "steering");
        emit conversationChanged();
    });
}
void Studio::sendToBatch(const QString &bid, const QString &text) {
    safe([&] {
        auto prompt = text.trimmed();
        require(!prompt.isEmpty(), "请输入要求");
        QJsonArray items;
        QSet<QString> attached;
        bool running = false;
        for (auto v : db.list("jobHeads")) {
            auto j = v.toObject();
            if (j["batchId"] != bid)
                continue;
            const auto pid = j["timelineRebuildTarget"].toString(j["projectId"].toString());
            if (!pid.isEmpty() && !attached.contains(pid)) {
                attached.insert(pid);
                items << QJsonObject{{"kind", "project"}, {"projectId", pid}, {"name", j["name"]}};
            }
            if (liveJob(j))
                running = true;
        }
        require(!items.isEmpty(), "批次不存在");
        recordMessage("home", {{"role", "user"},
                               {"text", prompt},
                               {"batchId", bid},
                               {"status", running ? "queued" : "pending"},
                               {"attachments", items},
                               {"styleId", activeStyleId()},
                               {"connectionId", managerConnectionId()}});
        emit conversationChanged();
        dispatchNext("home");
    });
}
void Studio::pauseBatch(const QString &bid) {
    safe([&] {
        for (auto v : db.list("jobHeads")) {
            auto j = v.toObject();
            if (j["batchId"] == bid && liveJob(j))
                stopJob(j["id"].toString(), false);
        }
        pump();
    });
}
void Studio::resumeBatch(const QString &bid) {
    safe([&] {
        for (auto v : db.list("jobHeads")) {
            auto j = v.toObject();
            if (j["batchId"] == bid && j["status"] == "paused")
                retryJob(j["id"].toString());
        }
        pump();
    });
}
void Studio::resumeAfterOpen() {
    safe([&] {
        restoreProxyQueue();
        struct MessageJobs { bool pending = false; bool failed = false; };
        QHash<QString, MessageJobs> indexed;
        QStringList interrupted;
        for (const auto &entry : db.list("jobHeads")) {
            const auto job = entry.toObject();
            auto &state = indexed[job["messageId"].toString()];
            state.pending = state.pending || !doneJob(job);
            state.failed = state.failed || job["status"] == "failed";
            if (job["status"] == "running") interrupted.append(job["id"].toString());
        }
        if (!interrupted.isEmpty()) {
            db.transaction([&] {
                for (const auto &id : interrupted) {
                    auto job = db.get("jobs", id);
                    job["status"] = "queued";
                    job["phase"] = "恢复上次进度";
                    db.put("jobs", id, job);
                    db.put("jobHeads", id, jobSummary(job));
                }
            });
            Diagnostics::record("job.recovered", {{"count", interrupted.size()}});
            emit jobsChanged();
        }
        QStringList scopes{"home"}, pendingScopes;
        for (const auto &entry : db.list("projects")) {
            const auto project = entry.toObject();
            if (project["trashedAt"].toString().isEmpty()) scopes << project["id"].toString();
        }
        for (const auto &scope : scopes) {
            bool dispatchPending = false;
            for (const auto &entry : db.activeMessages(scope)) {
                const auto message = entry.toObject();
                if (message["role"] != "user") continue;
                if (message["status"] == "pending" || message["status"] == "queued") dispatchPending = true;
                if (message["status"] != "running") continue;
                const auto id = message["id"].toString();
                const auto job = indexed.constFind(id);
                if (job == indexed.cend()) {
                    setMessageStatus(scope, id, "pending");
                    dispatchPending = true;
                } else if (!job->pending) {
                    setMessageStatus(scope, id, job->failed ? "error" : "done");
                }
            }
            if (dispatchPending) pendingScopes.append(scope);
        }
        restoreManualExport();
        pump();
        for (const auto &scope : pendingScopes) dispatchNext(scope);
    });
}
