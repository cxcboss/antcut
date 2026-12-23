#include "selectionintentproposal.h"
#include "selectedplanusage.h"
#include "selectedvoicegain.h"
#include "sourceunderstandingplanproof.h"
#include "finiteartifact.h"
#include "finitetiming.h"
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
#include "core/readevidence.h"
#include "core/sourceunderstandingtimedtextstore.h"
#include "providerrequest.h"
#include "provideropaquefinite.h"
#include "provideropaquewhole.h"
#include "providergenericaliaspilot.h"
#include "providerfinalegressguard.h"
#include "productprofile.h"
#include "providerreadalias.h"
#include "providerdirectionalalias.h"
#include "emptycreativeconstraints.h"
#include "homebatchstyle.h"
#include "homeprivatestage.h"
#include "projectroute.h"
#include "typedproposalproof.h"
#include "directionalfreshproof.h"
#include "finitesourcefresh.h"
#include "core/sourceanalysis.h"
#include "core/visualtextevidence.h"
#include "core/projectnaming.h"
#include "core/managercontext.h"
#include "core/localprojectintent.h"
#include "core/localprojectreceipt.h"
#include "core/edits.h"
#include "core/files.h"
#include "media/mediaengine.h"
#include "media/audiotiming.h"
#include "media/speechevidence.h"
#include "media/stickers.h"
#include "studio.h"
#include "selectedplanhistory_p.h"
#include <QThread>
#include "bingeometryproof.h"
#include "priorreference.h"
#include "retrybinding.h"
#include "editrequest.h"
#include "editoutcome.h"
#include "musicplacement.h"
#include "scopeevidence.h"
#include "legacyscoped.h"
#include "legacycompoundcommit.h"
#include "ownerauthorityexclusive.h"
#include "legacypublication.h"
#include "ownerroute.h"
#include "sourcescopecertificate.h"
#include "guidancelifecycle.h"
#include "typedintent.h"
#include "creativeauthority.h"
#include "derivedaudioauthority.h"
#include "optionalvoiceauthority.h"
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

// Reuse the existing immutable owner + finite range and persisted native
// observation proofs at every pre-write boundary. A successful local
// observation does not itself authorize a timeline command. No synchronous
// file hashing is added here; native analysis already identifies bytes off
// the UI thread, while current source/display metadata remains bound.
bool directionalEvidenceCurrent(const Store &db,const QJsonObject&job,const QJsonObject&doc){
    const auto turn=job.value("turnExecutionContract").toObject(),cert=job.value("sourceScopeCertificate").toObject();
    const auto owner=db.get("chat/"+job.value("scope").toString(),job.value("messageId").toString());
    const auto records=job.value("analysis").toArray();
    if(!SourceScope::finiteDirectional(cert,turn)||!SourceScope::finiteCurrent(cert,turn,job,owner,doc)||
       !LegacyScoped::priorDirectionalCurrent(db,job,doc)||records.size()!=1||job.value("analysisRanges")!=cert.value("ranges"))return false;
    const auto ref=records.first().toObject();
    return SourceScope::directionalRecordCurrent(cert,doc,ref,db.get(SourceAnalysis::dataSpace,ref.value("ref").toString()));
}

// Missing project authority is ordinary for timeline editing. A legacy
// persisted null or malformed authority is not permission; preserve fail
// closed behavior, including after interruption or before a completion claim.
// This shape check never substitutes for localProjectStillAuthorized's
// current owner, connection, target and revision proof.
bool malformedLocalProjectAuthority(const QJsonObject &job,bool requireCommand=false) {
    const bool hasSent=job.contains("localProjectAtSend"),hasCommand=job.contains("localProjectCommand");
    if(!hasSent&&!hasCommand)return false;
    const auto s=job.value("localProjectAtSend"),c=job.value("localProjectCommand");
    if(!hasSent||!s.isObject()||(hasCommand&&!c.isObject())||(requireCommand&&!hasCommand))return true;
    const auto sent=s.toObject();
    if(sent.value("version")!=1||sent.value("messageId")!=job.value("messageId")||
       sent.value("scope")!=job.value("scope")||sent.value("connectionId")!=job.value("connectionId")||
       !sent.value("originRevision").isDouble()||!sent.value("command").isObject())return true;
    // An empty send-time command is a deliberate abstention, handled by the
    // existing localProjectStillAuthorized/plan path, not a prepared write.
    if(!hasCommand)return false;
    const auto cmd=c.toObject();
    return cmd.isEmpty()||c!=sent.value("command")||
        !QStringList{"trashProject","restoreProject"}.contains(cmd.value("type").toString())||
        cmd.value("projectId").toString().isEmpty()||!sent.value("targetRevision").isDouble();
}

// Recompute against live host-owned metadata at accept and again immediately before mutation.
bool localProjectStillAuthorized(const Store &db,const QJsonObject &j,const QString &foreground) {
    const auto pid=j["projectId"].toString();
    if (pid.isEmpty() || foreground!=pid || j["scope"]!=pid || !j["targetPilotEligible"].toBool() ||
        j["adviceOnly"].toBool() || j["manager"].toBool() || j["verifiedEditing"].toBool() ||
        !j["acceptedGuides"].toArray().isEmpty() || !j["handling"].toArray().isEmpty() ||
        !j["guides"].toArray().isEmpty() || j["wantsExport"].toBool()) return false;
    const auto origin=db.get("documents",pid), saved=j["localProjectCommand"].toObject();
    const auto sent=j.value("localProjectAtSend").toObject();
    if (saved.isEmpty() || sent.value("version").toInt()!=1 || sent.value("messageId")!=j["messageId"] ||
        sent.value("connectionId")!=j["connectionId"] || sent.value("scope")!=pid ||
        sent.value("command").toObject()!=saved || !j["targetSnapshotRevision"].isDouble() ||
        sent.value("originRevision")!=j["targetSnapshotRevision"] ||
        sent.value("targetRevision")!=j["localProjectRevision"] || origin["revision"]!=j["targetSnapshotRevision"]) return false;
    QJsonArray active,trashed;
    for (const auto &r : db.list("projects")) {
        if (r.toObject()["trashedAt"].toString().isEmpty()) active.append(r); else trashed.append(r);
    }
    const auto current=LocalProjectIntent::resolve(LocalProjectIntent::parse(j["prompt"].toString()),origin,active,trashed);
    const auto target=db.get("documents",saved["projectId"].toString());
    return !target.isEmpty() && current==saved && j["localProjectRevision"].isDouble() &&
           target["revision"]==j["localProjectRevision"];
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

// Strict owner clause proof for the new retry-only omission path. The
// optional conditional source-voice clause is not an audio write grant. Other
// speech/caption clauses must be unambiguously existing-row protections.
bool optionalRetryNarrationOwner(const QString&owner){
    if(!wantsSourceVoice(owner)||!optionalSourceNarration(owner))return false;
    const auto turn=ClauseCertificate::classify(owner);
    if(!turn.complete)return false;
    static const QRegularExpression conditional(QStringLiteral(
        R"(^(?:(?:如果|若|如)(?:有)?需要|如果有必要|如有需要|必要时|需要)(?:时)?(?:再)?(?:追加|补充|补写|新增|补配|补上)(?:一段|一点|一些|少量|新的)?(?:文案|旁白|解说|配音)(?:时)?(?:才|再)克隆[^，。；！？!?]{1,32}$)"));
    const QString role=QStringLiteral(
        R"((?:(?:素材|原片|原视频)(?:中的|里的|的)?(?:原来的|原有的|原)?|原(?:来的|有的|有)?|既有|现有|已有)(?:口播|旁白|配音|对白|人声|声音|原声|字幕))");
    const QString roles=role+"(?:(?:和|与|、)"+role+")*";
    static const QRegularExpression existing("^(?:(?:保留|保持|维持)"+roles+"(?:原样|不变)?|(?:有)?"+roles+
        "(?:就)?(?:保留|保持原样|维持原样|原样|不变|不改|不动))$");
    int count=0;
    for(const auto&span:turn.spans){
        const auto clause=ClauseCertificate::speechHead(ClauseCertificate::masked(owner,span));
        if(span.act==ClauseCertificate::Act::GlobalHold)return false;
        if(conditional.match(clause).hasMatch()&&optionalSourceNarration(clause)&&wantsSourceVoice(clause)){
            if(span.act==ClauseCertificate::Act::QueryNow)return false;
            ++count;continue;
        }
        if(containsAny(clause,{"克隆","口播","原声","人声","声音","音色","对白","旁白","配音","字幕","文字","屏显","台词","文案","解说"})&&
            !existing.match(clause).hasMatch())return false;
    }
    return count==1;
}
bool retryHasNoTrustedVoice(Store&db,const QJsonObject&job,const QJsonObject&doc){
    const auto binding=job["retryBinding"].toObject(),studied=binding["studiedSources"].toObject();
    if(studied.isEmpty()||!RetryBinding::valid(db,job)||job["projectId"]!=job["scope"]||
        job["timelineRebuildTarget"].isString()||!job["sourceStudy"].toBool()||!job["originalVoice"].toObject().isEmpty()||
        RetryBinding::studiedSources(job,doc,true)!=studied||
        RetryBinding::possiblePublicWrite(db,job["scope"].toString(),job)||job["index"].toInt()!=0||
        !job["commands"].toArray().isEmpty()||job["reviewRevision"].isObject()||job["executionFeedback"].isObject()||
        job["manualContinuation"].toBool()||job["continuedFrom"].isString())return false;
    for(const auto *key:{"sourcePaths","attachments","guides","acceptedGuides","handling"})
        if(!job[key].toArray().isEmpty())return false;
    // A lack of a chosen voice alone does not prove lack of a reference.
    // Check all frozen actual analyzed sources against current native
    // signatures/ranges and their local speech records, not provider hints.
    for(auto it=studied.constBegin();it!=studied.constEnd();++it){
        QJsonObject ref;
        for(auto v:job["analysis"].toArray())if(v.toObject()["assetId"]==it.key())ref=v.toObject();
        const auto data=db.get(SourceAnalysis::dataSpace,ref["ref"].toString());
        const auto audio=data["audio"].toObject();const auto status=audio["status"].toString();
        const auto asset=ReadEvidence::findAsset(doc,it.key());
        if(data.isEmpty()||asset.isEmpty()||!SpeechEvidence::current(audio)||
            !QStringList{"no_audio_track","silence","no_clear_words","transcribed"}.contains(status)||
            !AudioTiming::voiceReferences(audio).isEmpty())return false;
        if(status=="no_audio_track"&&assetHasOriginalAudio(asset))return false;
        if(AudioTiming::sourceEvidenceCacheEnabled()&&assetHasOriginalAudio(asset)&&
            !AudioTiming::sourceEvidenceReceiptCurrent(ref["audioReceipt"].toObject(),audio,ref["path"].toString(),
                ref["sourceRanges"].toArray(),ref["contentId"].toString(),ref["signature"].toString()))return false;
    }
    return true;
}
bool plainNewOptionalCommand(const QJsonObject&command,bool voice){
    static const QSet<QString> common{"type","startMs","durationMs","text"};
    for(auto it=command.constBegin();it!=command.constEnd();++it){
        if(common.contains(it.key())||(voice&&it.key()=="sourceVoice"))continue;
        // Reference normalization can materialize absent fields as null.
        if((it.key()=="name"||it.key()=="clipId"||it.key()=="clipIds"||it.key()=="replaceVoiceClipIds"||it.key()=="sourceVoice")&&it.value().isNull())continue;
        if(voice&&it.key()=="caption"&&it.value().isBool()&&it.value().toBool())continue;
        return false;
    }
    const auto start=command["startMs"].toInteger(-1),duration=command["durationMs"].toInteger(-1);
    return command["startMs"].toDouble(-1)==double(start)&&start>=0&&command["durationMs"].toDouble(-1)==double(duration)&&duration>0&&
        command["text"].isString()&&!command["text"].toString().trimmed().isEmpty();
}
QJsonObject optionalComparable(QJsonObject command){
    // Only known host-materialized null defaults may differ after reference
    // and naming normalization. Any real field difference remains invalid.
    for(const auto*key:{"name","clipId","clipIds","replaceVoiceClipIds","sourceVoice"})
        if(command.value(key).isNull())command.remove(key);
    return command;
}
QSet<qsizetype> optionalRetryPair(Store&db,const QJsonObject&job,const QJsonObject&doc,const QJsonArray&raw,
                                  const QJsonObject&constraints){
    QSet<qsizetype> omitted;
    const auto owner=job["prompt"].toString();
    if(!job["retryBinding"].isObject()||!wantsSourceVoice(owner))return omitted;
    QList<qsizetype> voice,caption;
    for(qsizetype i=0;i<raw.size();++i){
        const auto type=raw.at(i).toObject()["type"].toString();
        if(type=="narrate"||type=="readClip")voice.append(i);
        if(type=="subtitle")caption.append(i);
    }
    if(voice.isEmpty()||!retryHasNoTrustedVoice(db,job,doc))return omitted;
    require(optionalRetryNarrationOwner(owner),"未取得已核对的原片单人参考音色，旁白或字幕要求需重新确认");
    require(!constraints["forbidNewVoice"].toBool()&&!constraints["forbidNewCaption"].toBool()&&
        voice.size()==1&&caption.size()==1,"可选旁白和字幕要求需重新核对");
    const auto narration=raw.at(voice.first()).toObject(),subtitle=raw.at(caption.first()).toObject();
    require(narration["type"]=="narrate"&&plainNewOptionalCommand(narration,true)&&plainNewOptionalCommand(subtitle,false)&&
        narration["text"]==subtitle["text"]&&narration["startMs"]==subtitle["startMs"]&&narration["durationMs"]==subtitle["durationMs"],
        "可选旁白和新增字幕不成对，需重新核对");
    const auto reference=narration["sourceVoice"].toObject();
    const auto begin=reference["startMs"].toInteger(-1),end=reference["endMs"].toInteger(-1);
    const auto ranges=job["retryBinding"].toObject()["studiedSources"].toObject()[reference["assetId"].toString()].toObject()["ranges"].toArray();
    bool inside=false;
    for(auto v:ranges){const auto r=v.toObject();inside|=r["startMs"].toInteger(-1)<=begin&&r["endMs"].toInteger(-1)>=end;}
    require(reference.size()==3&&reference["assetId"].isString()&&reference["startMs"].toDouble(-1)==double(begin)&&
        reference["endMs"].toDouble(-1)==double(end)&&begin>=0&&end>begin&&inside&&
        sourceVoiceReference(db,job,reference).isEmpty(),"可选旁白的原片区间需重新核对");
    omitted.insert(voice.first());omitted.insert(caption.first());return omitted;
}

QJsonArray validatedNarration(const Store &store, const QJsonObject &job, const QJsonArray &commands,
                              const QString &intent, int &omittedCount, bool allowLegacyOptional=true) {
    const bool needsSourceVoice = wantsSourceVoice(intent);
    const bool optional = allowLegacyOptional && needsSourceVoice && optionalSourceNarration(intent);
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
// Recovery marker for the renderer tag policy. A native object stamp is
// not a byte hash. Home retains its separate, stronger full-byte proof.
constexpr int renderedTagPolicy = 1;
QString stagedTagBinding(const QString &id, const QString &path) {
    const auto stamp = ProposalSourceProof::nativeFileStamp(path);
    if (stamp.isEmpty()) return {};
    return ScopeEvidence::snapshotHash({{"renderedTagPolicy", renderedTagPolicy},
                                       {"job", id}, {"stage", path}, {"stamp", stamp}});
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
    return j["status"] == "completed" || j["status"] == "failed" || j["status"] == "cancelled" || j["status"] == "awaiting_input";
}

// An explicitly selected-style split batch has one Home owner message but
// one independently certified native project/source per child. A failure
// in one child is not owner cancellation and must not invalidate valid
// siblings. The existing ownerCurrent/childCurrent checks remain strict.
bool selectedHomeBatchMember(const Store&db,const QJsonObject&j){
    const auto parentId=j.value("homeManagerId").toString(),dispatch=j.value("homeParentDispatchStep").toString();
    if(j.value("scope")!="home"||j.value("manager").toBool()||!j.value("batch").toBool()||
       j.value("batchId").toString().isEmpty()||j.value("id").toString().isEmpty()||j.value("projectId").toString().isEmpty()||
       j.value("messageId").toString().isEmpty()||parentId.isEmpty()||dispatch.isEmpty()||
       j.value("sourcePaths").toArray().size()!=1||j.value("attachments").toArray().size()!=1)return false;
    const auto parent=db.get("jobs",parentId),operation=HomeScope::acceptedStep(parent,dispatch,"delegateEdits");
    const auto style=operation.value("homeBatchStyle").toObject();
    return parent.value("scope")=="home"&&parent.value("manager").toBool()&&parent.value("messageId")==j.value("messageId")&&
        parent.value("prompt")==j.value("prompt")&&db.applied(dispatch)&&!style.isEmpty()&&
        style==parent.value("homeScopeAtSend").toObject().value("selectedVideoBatchStyle")&&
        parent.value("sourcePaths").toArray().contains(j.value("sourcePaths").toArray().first())&&
        parent.value("attachments").toArray().contains(j.value("attachments").toArray().first());
}
bool sameSelectedHomeBatch(const QJsonObject&a,const QJsonObject&b){
    for(auto k:{"scope","homeManagerId","homeParentDispatchStep","batchId","messageId"})
        if(a.value(k)!=b.value(k))return false;
    return a.value("id")!=b.value("id")&&!b.value("manager").toBool();
}
bool selectedHomeBatchSiblingPending(const Store&db,const QJsonObject&j){
    if(!selectedHomeBatchMember(db,j))return false;
    for(auto v:db.jobsForMessages({j.value("messageId").toString()})){
        const auto head=v.toObject();
        if(!sameSelectedHomeBatch(j,head)||!QStringList{"queued","running","paused"}.contains(head.value("status").toString()))continue;
        const auto sibling=db.get("jobs",head.value("id").toString());
        if(sameSelectedHomeBatch(j,sibling)&&selectedHomeBatchMember(db,sibling)&&
           sibling.value("projectId")!=j.value("projectId")&&sibling.value("sourcePaths")!=j.value("sourcePaths")&&
           HomeScope::childCurrent(db,sibling))return true;
    }
    return false;
}
struct SelectedHomeBatchResult { int saved=0,incomplete=0; bool pending=false; };
SelectedHomeBatchResult selectedHomeBatchResult(const Store&db,const QJsonObject&j){
    SelectedHomeBatchResult result;
    if(!selectedHomeBatchMember(db,j))return result;
    for(auto v:db.jobsForMessages({j.value("messageId").toString()})){
        const auto head=v.toObject();
        if(head.value("id")!=j.value("id")&&!sameSelectedHomeBatch(j,head))continue;
        const auto child=db.get("jobs",head.value("id").toString());
        if(!doneJob(child)){result.pending=true;continue;}
        const auto id=child.value("id").toString(),pid=child.value("projectId").toString();
        const auto commands=child.value("commands").toArray();
        bool saved=child.value("status")=="completed"&&selectedHomeBatchMember(db,child)&&
            !commands.isEmpty()&&db.hasRoundEdits(pid,id);
        for(auto v:commands){
            const auto step=v.toObject().value("stepId").toString(),receipt=id+"/"+step;
            if(step.isEmpty()||!db.applied(receipt)||!db.applied("delta/"+pid+"/"+receipt))saved=false;
        }
        if(saved)++result.saved;else ++result.incomplete;
    }
    return result;
}
QString selectedHomeBatchSummary(const SelectedHomeBatchResult&r){
    return QStringLiteral("已保存 %1 项草稿，%2 项未完成。").arg(r.saved).arg(r.incomplete);
}

// A commandless owner "other" turn is not inherently a read-only answer.
// This check only closes a completion shortcut. Keep original routing and
// media permissions unchanged, and require the immutable owner row.
bool terminalOnlyOwnerEdit(const Store &db,const QJsonObject &j){
    const auto pid=j.value("projectId").toString();
    if(pid.isEmpty()||pid!=j.value("scope")||j.value("manager").toBool()||j.value("batch").toBool())return false;
    const auto cert=j.value("turnExecutionContract").toObject();
    const auto kind=cert.value("kind").toString();
    if(kind!="other"&&kind!="read"&&kind!="clarify")return false;
    const auto owner=db.get("chat/"+pid,j.value("messageId").toString());
    return TurnExecutionContract::identity(cert,j,owner)&&ClauseCertificate::terminalEditSyntax(j.value("prompt").toString());
}

// The provider supplies question wording only. To admit a property-first
// question, prove the current owner is actually missing that native
// operation's parameter on a unique existing target. No authority to write.
bool ownerMissingPropertyInput(const Store &db,const QJsonObject &j,const QString &question){
    const auto pid=j.value("projectId").toString(),id=j.value("id").toString();
    if(pid.isEmpty()||pid!=j.value("scope")||db.hasRoundEdits(pid,id))return false;
    const auto doc=db.get("documents",pid);
    const auto prompt=j.value("prompt").toString();
    const auto cert=j.value("turnExecutionContract").toObject();
    const auto owner=db.get("chat/"+pid,j.value("messageId").toString());
    const auto binding=j.value("scopeAtSend").toObject();
    if(!TurnExecutionContract::presentEdit(cert)||!TurnExecutionContract::identity(cert,j,owner)||
       !TurnExecutionContract::documentCurrent(cert,doc)||binding.value("exactLegacyPlan").isObject()||
       owner.value("scopeAtSend")!=binding||!ScopeEvidence::matches(binding,pid,j.value("messageId").toString(),prompt,doc)||
       binding.value("referenceTarget").isString())return false;
    const auto turn=TurnExecutionContract::inspect(prompt);
    const auto clauses=ClauseCertificate::classify(question);
    if(turn.kind!=TurnExecutionContract::Kind::Edit||!clauses.complete||clauses.spans.size()!=1||
       clauses.spans.first().act!=ClauseCertificate::Act::QueryNow)return false;
    static const QRegularExpression propertyQuestion(QStringLiteral(
        R"rx(^(?:(?:目标|期望|所需|希望的|最终)(?:的)?)?(?<property>音量|播放速度|速度|时长|长度|淡入时长|淡出时长)\s*(?:(?:想要|希望|要|应|需|需要)(?:设(?:置)?|调(?:整)?)?\s*)?(?:是|为|到)?\s*(?:多少|多长|几(?:秒|毫秒|分钟|帧|倍))\s*(?:呢)?[？?]$)rx"));
    const auto ask=propertyQuestion.match(question);
    if(!ask.hasMatch())return false;
    const auto property=ask.captured("property");
    QString aliases;
    QStringList allowedTracks;
    if(property=="音量"){aliases="(?:音量|声音|原声|原音)";allowedTracks={"video","audio","voice"};}
    else if(property=="播放速度"||property=="速度"){aliases="(?:播放速度|速度|倍速)";allowedTracks={"video","audio","voice"};}
    else if(property=="时长"||property=="长度"){aliases="(?:时长|长度)";allowedTracks={"video","audio","voice","subtitle"};}
    else {aliases=property=="淡入时长"?"淡入(?:时长)?":"淡出(?:时长)?";allowedTracks={"video","audio","voice"};}
    // Require an actual operation on this property, not merely an object
    // mentioned in an unrelated request, and rule out independently given
    // numeric, symbolic or directional values (mute / half / faster etc.).
    const auto actions=turn.currentActions;
    static const QRegularExpression valueGiven(QStringLiteral(
        R"rx((?:[0-9０-９]+(?:[.．][0-9０-９]+)?|[零〇一二两三四五六七八九十百半]+)\s*(?:毫秒|秒|分钟|帧|%|％|倍|个百分点|分贝|dB)|一半|减半|静音|无声|关掉|关闭|最大|最小|调高|调低|降低|提高|加速|减速|更快|更慢|剪短|缩短|延长|一点|一些)rx"),
        QRegularExpression::CaseInsensitiveOption);
    const QRegularExpression change(QStringLiteral("(?:(?:调整|修改|改变|设置|设定|更改|调节)[^，。；！？!?\\n]{0,45}%1|%1[^，。；！？!?\\n]{0,12}(?:调整|修改|改变|设置|设定|更改|调节))").arg(aliases));
    if(!change.match(actions).hasMatch()||valueGiven.match(actions).hasMatch())return false;
    const auto scope=ScopeEvidence::inspect(prompt,!doc.value("clips").toArray().isEmpty());
    const auto targets=ScopeEvidence::targets(doc,scope,false);
    const auto protectedTargets=ScopeEvidence::targets(doc,scope,true);
    const auto mentions=std::count_if(scope.mentions.cbegin(),scope.mentions.cend(),
        [](const auto &m){return !m.protectedTarget;});
    if(!scope.scoped||scope.readOnly||scope.historical||scope.explicitNew||targets.size()!=1||mentions!=1||
       protectedTargets.contains(*targets.cbegin()))return false;
    const auto row=ScopeEvidence::referenceRow(doc,*targets.cbegin());
    if(row.isEmpty()||row.value("disabled").toBool()||!allowedTracks.contains(row.value("track").toString())||
       ScopeEvidence::referenceAssetHash(doc,row).isEmpty())return false;
    // Verify feasibility against the actual target's source metadata, e.g.
    // do not request a volume for a still image or already detached audio.
    if(row.value("track")=="subtitle")return property=="时长"||property=="长度";
    QJsonObject asset;
    for(const auto &v:doc.value("assets").toArray()){
        const auto a=v.toObject();
        if(a.value("id")!=row.value("assetId"))continue;
        if(!asset.isEmpty())return false;
        asset=a;
    }
    if(asset.isEmpty())return false;
    if(property=="音量")return asset.value("hasAudio").toBool()&&!row.value("audioDetached").toBool();
    if(property=="播放速度"||property=="速度")return asset.value("kind")!="image";
    return true;
}

bool requiresTimelineEdit(const QString &intent, bool hasStyle, bool hasObservations, bool hasClips) {
    const auto kind = EditRequest::classify(intent, hasClips || hasObservations);
    if (kind == EditRequest::Kind::Advice) return false;
    if (kind == EditRequest::Kind::Edit) return true;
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
    const bool dialogueOnly=(state=="awaiting_input"||job["typedReadOnlyAnswer"].toBool())&&!job["outcomePartial"].toBool();
    if(dialogueOnly&&!analyzed)return {};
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
        const auto video = record.value("activityVideo").toString();
        if (video=="openai_video" || video=="codex_video")
            details = QStringLiteral("%1 视频理解 · %2 个片段").arg(video=="openai_video"?"OpenAI":"Codex").arg(frames);
        if (video=="fallback") details.prepend(QStringLiteral("视频理解不可用，已改用抽帧 · "));
        if (record["cached"].toBool()) details += QStringLiteral(" · 已复用分析");
        const auto observations = record["activityDetail"].toString();
        if (!observations.isEmpty()) details += '\n' + observations;
        append(QStringLiteral("分析画面 · ") + name, "completed", details);
        hasObservations = true;
    }
    if (analyzed && !hasObservations && stage != "analyze")
        append("分析画面", "completed");
    if(dialogueOnly)return steps.isEmpty()?QJsonObject{}:QJsonObject{{"plan",""},{"steps",steps},{"omitted",omitted}};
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
    if(SourceUnderstandingCatalog::selectedJobReserved(db,j.value("id").toString(),j)){
        stopSelectedRecognition(j.value("messageId").toString(),j.value("id").toString());return;
    }
    if(HomeDirectoryBatch::requested(j)){j["outcomeNotVerified"]=true;updateJob(j);failJob(j.value("id").toString(),"目录批量方案待核对，请重新发起。");return;}
    if(malformedLocalProjectAuthority(j)){
        const auto id=j.value("id").toString();
        j["outcomeNotVerified"]=true;j["outcomePartial"]=db.hasRoundEdits(j.value("scope").toString(),id);
        j["wantsExport"]=false;updateJob(j);failJob(id,QStringLiteral("项目授权待核对，请重新发起。"));return;
    }
    if(!ProjectRoute::jobValid(db,j)){updateJob(ProjectRoute::invalidated(db,j));failJob(j["id"].toString(),QStringLiteral("目标项目已变化，请重新发起。"));return;}
    if(j.value("providerWholeClarification").isObject()){
        completeDialogue(j,EmptyCreativeConstraints::clarification(j),true);return;
    }
    if(j.value("scope")!="home"&&!j.value("manager").toBool()&&ProviderWholeScope::foreignActiveSource(j.value("prompt").toString())){
        completeDialogue(j,QStringLiteral("请切换到目标项目后再发起。"),true);return;
    }
    if(!HomeScope::childCurrent(db,j)){failJob(j.value("id").toString(),"项目委派范围已变化。");return;}
    if(prepareTypedPlan(j))return;
    const auto id = j["id"].toString(), pid = j["projectId"].toString();
    auto doc = db.get("documents", pid);
    const auto turn=j.value("turnExecutionContract").toObject();
    const auto owner=db.get("chat/"+j.value("scope").toString(),j.value("messageId").toString());
    const bool selectedStyle=SelectedStyleComposition::requested(j);
    const auto selectedStyleProof=selectedStyle?SelectedStyleComposition::current(db,j,doc):QJsonObject{};
    if(selectedStyle&&(selectedStyleProof.isEmpty()||!SelectedStyleComposition::recordsCurrent(db,j,selectedStyleProof))){
        j["outcomeNotVerified"]=true;j["outcomePartial"]=db.hasRoundEdits(pid,id);j["wantsExport"]=false;
        updateJob(j);failJob(id,"所选风格或主画面待核对。");return;
    }
    // Optional QJson keys may be explicit null after native bookkeeping.
    // Only an actual independently bound route competes with this cert.
    const bool genericTurn=!j.value("typedIntentKey").isString()&&!j.value("creativeIntentKey").isString()&&!ProviderWholeScope::pending(j)&&
        !j.value("retryBinding").isObject()&&!j.value("scopeBoundSteps").isArray()&&j.value("guides").toArray().isEmpty()&&
        j.value("handling").toArray().isEmpty()&&j.value("acceptedGuides").toArray().isEmpty();
    const bool dialogue=genericTurn&&TurnExecutionContract::dialogue(turn);
    if(dialogue&&(!TurnExecutionContract::identity(turn,j,owner)||!TurnExecutionContract::documentCurrent(turn,doc)||
       db.hasRoundEdits(pid,id))){completeDialogue(j,QStringLiteral("草稿已变化，请重新发起。"),true);return;}
    if(dialogue){
        j["sceneNarration"]=false;j["sourceStudy"]=false;j["wantsExport"]=false;j["autoName"]=false;
        if(connectionConfig(j.value("connectionId").toString()).value("kind")=="local"){
            auto answer=EditOutcome::localHowTo(j.value("prompt").toString());
            if(answer.isEmpty()&&turn.value("kind")=="hold")answer=QStringLiteral("已保持原样，草稿未修改。");
            if(!answer.isEmpty()){
                j["dialogueVerified"]=true;completeDialogue(j,answer,false);return;
            }
        }
    }
    const auto retryPlanHash=j["retryBinding"].isObject()?ScopeEvidence::snapshotHash(doc):QString();
    if(j["retryBinding"].isObject()&&(!RetryBinding::valid(db,j)||retryPlanHash.size()!=64)){
        j["outcomeNotVerified"]=true;j["outcomePartial"]=db.hasRoundEdits(j["scope"].toString(),id);
        updateJob(j);failJob(id,QStringLiteral("重试草稿已变化，请重新发起。"));return;
    }
    const bool guiding = !j["handling"].toArray().isEmpty();
    if(j.contains("creativeIntentKey")&&guiding){
        auto recorded=j["creativeGuideProtections"].toArray();
        for(auto v:j["handling"].toArray()){
            const auto guide=v.toObject();const auto turn=guide["id"].toString(),text=guide["text"].toString();
            const auto owner=db.get("chat/"+j["scope"].toString(),turn);
            if(owner["role"]!="user"||owner["text"]!=text||!guide["attachments"].toArray().isEmpty()||TypedIntent::readOnlyRequest(text)){
                stopCreativeDraft(j,QStringLiteral("新引导超出原剪辑范围，原草稿未改动。"));return;
            }
            const auto scope=ScopeEvidence::inspect(text,!doc["clips"].toArray().isEmpty());
            if(scope.scoped&&scope.action&&!scope.explicitNew&&
                (scope.mentions.isEmpty()||!ScopeEvidence::targets(doc,scope,false).isEmpty())){
                // A new precise edit should be independently bound on the
                // final visible draft, rather than a still-changing ordinal.
                stopCreativeDraft(j,QStringLiteral("请在可见草稿上重新指定片段，原草稿未改动。"));return;
            }
            if(suppressExport(text))j["creativeExportSuppressed"]=true;
            bool present=false;for(auto item:recorded)present|=item.toObject()["turnId"]==turn;
            if(!present){
                const auto protection=CreativeAuthority::protection(text,doc);
                recorded.append(QJsonObject{{"turnId",turn},{"promptHash",ScopeEvidence::promptHash(text)},
                    {"protection",protection},{"base",QJsonObject{{"clips",doc["clips"]}}}});
            }
        }
        if(recorded.size()>16||QJsonDocument(recorded).toJson(QJsonDocument::Compact).size()>8*1024*1024){
            stopCreativeDraft(j,QStringLiteral("剪辑引导过多，请分轮处理。"));return;
        }
        j["creativeGuideProtections"]=recorded;
    }
    const bool checking = j["checkingCompletion"].toBool() && !guiding;
    const bool recovering = j["executionFeedback"].isObject();
    const bool ordinaryWhole=ProviderWholeScope::pending(j);
    const auto wholeProof=ordinaryWhole?ProviderWholeScope::current(db,j,doc):QJsonObject{};
    if(ordinaryWhole&&(wholeProof.isEmpty()||(j.value("sourceScopeCertificate").isObject()&&
        !SourceScope::wholeCurrent(j.value("sourceScopeCertificate").toObject(),j,owner,wholeProof)))){
        failJob(id,"整片原片或草稿已变化，请重新发起。");return;
    }
    const auto sourceCert=j.value("sourceScopeCertificate").toObject();
    const bool finiteVisual=sourceCert.value("kind")=="finite_visual";
    const bool directional=SourceScope::finiteDirectional(sourceCert,turn);
    if(TurnExecutionContract::inspect(j.value("prompt").toString()).directionalShorten&&(!directional||
       sourceCert.value("ranges").toObject().isEmpty()||!genericTurn||checking||recovering||guiding||
       j.value("reviewRevision").isObject()||db.hasRoundEdits(pid,id))){
        j["outcomeNotVerified"]=true;j["outcomePartial"]=db.hasRoundEdits(pid,id);j["wantsExport"]=false;
        updateJob(j);failJob(id,"片段范围待核对，请重新发起。");return;
    }
    if(finiteVisual&&!checking&&!recovering&&!j.value("reviewRevision").isObject()&&
        !SourceScope::finiteCurrent(sourceCert,turn,j,owner,doc)){
        completeDialogue(j,QStringLiteral("片段观察范围已变化，请重新发起。"),true);return;
    }
    const bool receiptRepair=j.value("reviewRevision").isObject()&&j.value("providerReviewScope").isObject();
    // A genuine current-round confirmation repair has a complete native
    // receipt for the actual changed rows. The independent reviewer already
    // identified the requested correction; re-observing footage here would
    // widen the repair-only projection, and would incorrectly compare the
    // new same-round draft to the pre-edit send snapshot.
    if(receiptRepair){
        const auto kind=turn.value("kind").toString();
        if((kind!="edit"&&kind!="other")||ordinaryWhole||
           !TurnExecutionContract::identity(turn,j,owner)||!confirmedReviewCurrent(j,doc)){
            j["outcomeNotVerified"]=true;j["outcomePartial"]=db.hasRoundEdits(pid,id);j["wantsExport"]=false;
            updateJob(j);failJob(id,QStringLiteral("返修目标已变化，请重新指定。"));return;
        }
    }
    auto ranges = (j.contains("typedIntentKey")||receiptRepair)?QJsonObject{}:requiredVideoRanges(j, doc);
    if(ordinaryWhole){
        ranges=(checking||recovering||j["reviewRevision"].isObject())?ProviderWholeScope::nativeRanges(wholeProof,j["analysisRanges"].toObject()):
            ProviderWholeScope::nativeRequired(wholeProof,j,doc);
        if(ranges.isEmpty()){failJob(id,"没有可核对的整片原片。");return;}
    }
    QJsonObject paths;
    for (const auto &value : doc["assets"].toArray()) {
        const auto asset = value.toObject();
        paths[asset["id"].toString()] = asset["path"];
    }
    const bool visualTextStudy=j["sourceStudy"].toBool()&&j.contains("creativeIntentKey")&&
        TypedIntent::readNeedsVisualText(j["prompt"].toString());
    const auto readScope=j["readEvidenceScope"].toObject();
    const bool readScoped=!readScope.isEmpty(),strictRead=readScope["strict"].toBool();
    QJsonArray refs,readRefs;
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
        const auto am=ReadEvidence::assetMode(readScope,aid);
        const bool needsSpeech=j["sourceStudy"].toBool()&&(!readScoped||am["speech"].toBool());
        const bool requiresVisual=strictRead?am["visual"].toBool():visualTextStudy;
        const bool speechOnly=readScoped&&am["speech"].toBool()&&
            (!am["visual"].toBool()||ReadEvidence::findAsset(doc,aid)["kind"]=="audio")&&data.value("readSpeechOnly").toBool();
        const auto audio=data.value("audio").toObject();
        const bool receiptCurrent=!AudioTiming::sourceEvidenceCacheEnabled()||!needsSpeech||!assetHasOriginalAudio(ReadEvidence::findAsset(doc,aid))||
            AudioTiming::sourceEvidenceReceiptCurrent(ref["audioReceipt"].toObject(),audio,ref["path"].toString(),ref["sourceRanges"].toArray(),
                ref["contentId"].toString(),ref["signature"].toString());
        if (data.isEmpty() || !receiptCurrent || (directional&&!SourceScope::directionalRecordCurrent(sourceCert,doc,ref,data)) ||
            (requiresVisual&&!speechOnly&&!VisualTextEvidence::current(data)) ||
            (!checking&&!recovering&&needsSpeech&&!SpeechEvidence::current(audio)&&!(speechOnly&&audio["status"]=="unavailable"))||
            (strictRead&&((requiresVisual&&!data["readScopedLocalVisual"].toBool())||
                (!needsSpeech&&data.value("audio").isObject())||(!requiresVisual&&!speechOnly)))) {
            needsFreshEvidence = true;
            continue;
        }
        if(readScoped){auto proof=ref;proof["analysis"]=data;readRefs.append(proof);}
        if (data["audio"].isObject() && j["sourceStudy"].toBool()) {
            auto audio = data["audio"].toObject();
            audio["voiceReferences"] = AudioTiming::voiceReferences(audio);
            // Alternate decoder strings persist for review, but never become
            // assertable source words in an editing/narration prompt.
            audio.remove("reviewCandidates");
            data["audio"] = audio;
        }
        ready.insert(aid);
        // Low-confidence candidates and local frame identities are never
        // included in ordinary planning/creative/edit/metadata payloads.
        ref["analysis"] = visualTextStudy?QJsonValue(data):VisualTextEvidence::stripped(data);
        refs.append(without(ref, {"path", "signature", "contentId", "ref", "activityName", "activityFrames", "activityDetail", "activityVideo", "audioReceipt", "audioCacheHit"}));
    }
    if (((!checking && !recovering) || needsFreshEvidence) && !pid.isEmpty() && (ready.size() != ranges.size() ||
        (!ranges.isEmpty() && j["analysisRanges"] != ranges))) {
        beginAnalysis(j);
        return;
    }
    if(directional&&(refs.size()!=1||!directionalEvidenceCurrent(db,j,doc))){
        failJob(id,"指定片段缺少可核对的本机画面观察，未修改。");return;
    }
    if(j.contains("creativeIntentKey")){
        auto b=creativeBasis(j);
        if(b["speechCoverage"].toBool()&&!b.contains("speechStudy")){
            try{
                require(creativeStillCurrent(j),"发言来源已变，请重新核对");
                b["speechStudy"]=CreativeAuthority::bindSpeechStudy(db,b,j["analysis"].toArray());
                b["speechContractHash"]=CreativeAuthority::speechContractHash(b);
                require(b["speechContractHash"].toString().size()==64,"发言证据过多，请分批剪辑");
                db.put("creativeIntentBases",j["creativeIntentKey"].toString(),b);
            }catch(const std::exception&e){completeDialogue(j,QString::fromUtf8(e.what()),true);return;}
        }
    }
    if(readScoped){
        j["readEvidenceCatalog"]=ReadEvidence::catalog(readScope,readRefs,doc,j["messageId"].toString());
        j.remove("visualTextGuardedAnswer");
        const bool localRead=connectionConfig(j.value("connectionId").toString()).value("kind")=="local";
        if(readScope.value("localContentLoss").toBool()&&!localRead){
            completeDialogue(j,QStringLiteral("请用本机助手重新核对素材取舍。"),true);return;
        }
        if(strictRead&&localRead&&!guiding&&j.value("sourceScopeCertificate").toObject().value("kind")=="read"){
            if(!j.value("commands").toArray().isEmpty()||j.value("wantsExport").toBool()||db.hasRoundEdits(pid,id)){
                stopCreativeDraft(j,QStringLiteral("只读证据任务待重新核对。"));return;
            }
            // Host chooses evidence from the verified catalog directly.
            // No generic local planner, remote post, or synthetic model
            // decision can acquire source facts. Reuse the exact existing
            // current-record and background full-source SHA verification.
            updateJob(j);
            acceptCommands(j,{{"reply",QStringLiteral("本机核对原片证据。")},{"commands",QJsonArray{}},
                {"usage",QJsonObject{{"provider","local"}}}},false);
            return;
        }
    }else if(visualTextStudy){
        const auto text=j["prompt"].toString();
        const bool spokenRequested=containsAny(text,{"原声","声音","听到","念了","说了","读出","说的是","讲话"});
        j["visualTextGuardedAnswer"]=VisualTextEvidence::guardedAnswer(refs,doc["assets"].toArray(),spokenRequested);
    }else j.remove("visualTextGuardedAnswer");
    if (j["nameFromContent"].toBool()) {
        planVideoTitle(j, refs);
        return;
    }
    const auto intent = editIntent(j);
    const auto currentSpeech=TurnExecutionContract::inspect(j.value("prompt").toString());
    const bool suppressSourceVoice=dialogue||j.value("sourceScopeCertificate").toObject().value("kind")=="read"||
        (genericTurn&&TurnExecutionContract::noMedia(turn));
    // A negative preservation/reminder or hypothetical mention does not
    // create an obligation to identify/clone anyone's original voice.
    const bool originalVoiceRequested = !j.contains("singleVisionAtSend")&&!suppressSourceVoice&&!j.contains("typedIntentKey")&&
        (turn.isEmpty()||j.contains("retryBinding")||optionalSourceNarration(j.value("prompt").toString())?
            wantsSourceVoice(intent):wantsSourceVoice(currentSpeech.currentActions));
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
    const auto ownerText=j["prompt"].toString();
    const bool requestedReadState=dialogue||(j.contains("typedIntentKey")&&TypedIntent::readOnlyRequest(ownerText)&&!TypedIntent::readNeedsContent(ownerText));
    const bool readFileSize=requestedReadState&&containsAny(ownerText,{"文件大小","占用空间","占多少空间","多大文件","多少MB","多少兆","多少M","多大内存","文件容量","体积"});
    QJsonArray assets;
    const auto placed = placedAssets(doc);
    const auto analysisFailed = j["failedLibraryAnalysis"].toArray();
    const auto libraryScope = usesSourceLibrary(j, !Edit::videoTimelineRanges(doc).isEmpty());
    for (auto v : doc["assets"].toArray()) {
        const auto storedAsset=v.toObject();
        auto asset = without(storedAsset, {"thumbnail", "waveform", "filmstrip", "proxyPath", "size"});
        if(readFileSize&&storedAsset["size"].isDouble())asset["size"]=storedAsset["size"];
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
    if(ordinaryWhole&&wholeProof.value("constraints").toObject().value("semanticReview").toBool()){
        const auto kind=connCfg.value("kind").toString(),model=connCfg.value("visionModel").toString(connCfg.value("model").toString());
        const auto capabilities=db.get("connections",connCfg.value("id").toString()).value("visionModels").toArray();
        const bool visual=(kind=="codex"||kind=="gemini"||connCfg.value("vision").toBool()||capabilities.contains(model)||
            (!connCfg.value("visionModel").toString().isEmpty()&&connCfg.value("visionModel")==model)||officialVisionModel(connCfg))&&
            kind!="local"&&!kind.isEmpty()&&(kind!="gemini"||!connCfg.value("apiKey").toString().isEmpty());
        j["providerWholeTextReview"]=!visual;
    }
    if (!directional && !pid.isEmpty() && !j["manager"].toBool() && !j["manualTechnical"].toBool() &&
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
    if (!pid.isEmpty() && !j["manager"].toBool() && !j["manualTechnical"].toBool() &&
        !j["nameFromContent"].toBool() && !j["analysisOnly"].toBool() &&
        ((!checking && !recovering) || !j.value("requiresTimelineEdit").isBool())) {
        const bool hasClips = !doc["clips"].toArray().isEmpty();
        j["editGuardVersion"] = 1;
        auto scopeIntent = intent;
        const bool material = hasClips || !refs.isEmpty();
        const auto guides = guiding ? j["handling"].toArray() : j["acceptedGuides"].toArray();
        for (auto index = guides.size(); index > 0; --index) {
            const auto latest = guides.at(index - 1).toObject()["text"].toString();
            if (EditRequest::classify(latest, material) != EditRequest::Kind::Unspecified) {
                scopeIntent = latest;
                break;
            }
        }
        if (guiding && j["guardGuideId"] != guides.last().toObject()["id"]) {
            // A previous successful action cannot discharge a new steering request.
            j.remove("savedTimelineEdit");
            j["guardGuideId"] = guides.last().toObject()["id"];
        }
        // A separate broad completion expectation does not confer model
        // write authority. It accepts no-op only where another independently
        // verified contract already proves the requested state.
        auto outcomeIntent=scopeIntent;
        QString outcomeGuideId;
        for(auto i=guides.size();i>0;--i){
            const auto g=guides.at(i-1).toObject();const auto latest=g["text"].toString();
            if(EditRequest::classify(latest,material)!=EditRequest::Kind::Unspecified||
                !EditOutcome::expected(latest,material).isEmpty()){
                outcomeIntent=latest;outcomeGuideId=g["id"].toString();break;
            }
        }
        if(guiding&&!outcomeGuideId.isEmpty()&&j["outcomeGuideId"]!=outcomeGuideId){
            QJsonArray excluded=j["outcomeExcludedSteps"].toArray();
            const auto oldSteps=j["commands"].toArray();
            for(int i=0;i<qMin(j["index"].toInt(),int(oldSteps.size()));++i){
                const auto sid=oldSteps.at(i).toObject().value("stepId");
                if(sid.isString()&&!excluded.contains(sid))excluded.append(sid);
            }
            j["outcomeExcludedSteps"]=excluded;j["outcomeGuideId"]=outcomeGuideId;
            j.remove("outcomeVerified");
        }
        if(genericTurn&&!dialogue&&TurnExecutionContract::presentEdit(turn)&&!currentSpeech.currentActions.isEmpty()&&guides.isEmpty())
            outcomeIntent=currentSpeech.currentActions;
        auto effects=EditOutcome::expected(outcomeIntent,material);auto effectNames=QStringList(effects.begin(),effects.end());
        effectNames.sort();j["expectedOutcomeEffects"]=QJsonArray::fromStringList(effectNames);
        j["exportSliceCount"] = EditRequest::splitExportCount(scopeIntent);
        j["requiresTimelineEdit"] = j["exportSliceCount"].toInt() < 2 && requiresTimelineEdit(scopeIntent, !style.isEmpty(), !refs.isEmpty(), hasClips);
        j["exportOnlyIntent"] = EditRequest::exportOnly(scopeIntent);
        j["adviceOnly"] = j["exportOnlyIntent"].toBool() || EditRequest::classify(scopeIntent, material) == EditRequest::Kind::Advice;
        if (j["adviceOnly"].toBool()) {
            j["requiresTimelineEdit"] = false;
            j["wantsExport"] = j["exportOnlyIntent"];
        }
        if(genericTurn&&TurnExecutionContract::presentEdit(turn)&&TurnExecutionContract::noMedia(turn)&&!j["exportOnlyIntent"].toBool()){
            j["adviceOnly"]=false;j["requiresTimelineEdit"]=true;
        }
        if(ordinaryWhole&&ProviderWholeScope::guardedVisual(j)){
            // This route already has an independently consumed present
            // selected-style whole composition and current source proof.
            // Generic keyword heuristics cannot erase its edit obligation.
            j["adviceOnly"]=false;j["requiresTimelineEdit"]=true;
            j["wantsExport"]=false;j["exportOnlyIntent"]=false;
        }
    }
    if(dialogue){
        j["requiresTimelineEdit"]=false;j["adviceOnly"]=true;j["verifiedEditing"]=false;
        j["wantsExport"]=false;j["expectedOutcomeEffects"]=QJsonArray{};
        req["dialogueContract"]=TurnExecutionContract::schema();req["requiresTimelineEdit"]=false;
    }
    if(j.contains("creativeIntentKey")){
        const auto basis=creativeBasis(j);
        const bool studyOnly=basis["studyOnly"].toBool();
        if(!creativeStillCurrent(j)||j["exportOnlyIntent"].toBool()){
            stopCreativeDraft(j,QStringLiteral("剪辑范围已变化，原草稿未改动。"));return;
        }
        j["wantsExport"]=!studyOnly&&basis["exportAllowed"].toBool()&&!j["creativeExportSuppressed"].toBool();
        j["requiresTimelineEdit"]=!studyOnly;j["adviceOnly"]=studyOnly;
        req["creativeAuthority"]=true;req["creativeStudyOnly"]=studyOnly;
        if(studyOnly&&j["readEvidenceCatalog"].isObject())req["readEvidence"]=ReadEvidence::projection(j["readEvidenceCatalog"].toObject());
        if(basis["maxDurationMs"].toInteger()>0){
            auto targets=req["editingTargets"].toObject();
            targets["minimumPictureMs"]=basis["minDurationMs"];targets["maximumPictureMs"]=basis["maxDurationMs"];
            req["editingTargets"]=targets;
        }
    }
    if(directional){
        // The single independently scoped native trim receipt is the outcome
        // authority; don't ask for a second broad verification plan, title,
        // narration or export. Only the certified local observation is used.
        j["verifiedEditing"]=false;j["adviceOnly"]=false;j["requiresTimelineEdit"]=true;
        j["wantsExport"]=false;j["autoName"]=false;j["expectedOutcomeEffects"]=QJsonArray{"trim"};
        req["executionMode"]="plan";req["requiresTimelineEdit"]=true;
    }
    if(HomeBatchStyle::requested(j)){
        j["verifiedEditing"]=false;j["requiresTimelineEdit"]=true;j["adviceOnly"]=false;
        j["wantsExport"]=false;j["autoName"]=false;j["exportOnlyIntent"]=false;
        req["executionMode"]="plan";req["requiresTimelineEdit"]=true;
    }
    if (j["verifiedEditing"].toBool()) {
        req["executionMode"] = checking ? "verify" : recovering ? "repair" : "plan";
        // The planner may request missing source media instead of fabricating
        // commands. The completion verifier still requires a real draft edit.
        req["requiresTimelineEdit"] = j["requiresTimelineEdit"].toBool() &&
            (checking || !doc["clips"].toArray().isEmpty() || !assets.isEmpty() || !refs.isEmpty());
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
    // A model lookup is not owner authorization. Legacy pending lookups
    // are not read at all for an external normal-edit planner.
    if(connCfg["kind"]=="local")for (const auto &item : j["managerRequests"].toArray()) {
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
    // Eligibility belongs to the dispatching host, not to the provider response.
    const bool scopeForSingleTarget = !directional && !j.contains("typedIntentKey") && connCfg["kind"]=="local" && !pid.isEmpty() && !j["manager"].toBool() &&
        !j["batch"].toBool() && !j["sourceStudy"].toBool() && !j["wantsExport"].toBool() &&
        !j["manualContinuation"].toBool() && !j["timelineRebuild"].toBool() &&
        !guiding && !checking && !recovering && !j["reviewRevision"].isObject() && !j["planFeedback"].isString();
    if(j.contains("typedIntentKey")){
        const auto contract=typedPlannerContract(j);
        if(contract.isEmpty()){failJob(id,QStringLiteral("核验方案不可用。"));return;}
        // This explicit scoped task needs only IDs / timing / media kinds.
        // Do not send the frozen base, file paths, unrelated text, memories
        // or historical conversation to the API for an already-known target.
        const bool structuredProposal=contract["mode"]=="propose";
        const bool readState=structuredProposal&&requestedReadState;
        // Querying a stored property may require a few more actual fields;
        // include only requested public display facts, never local paths or
        // the frozen authority document. An absent codec is unknown, not
        // inferred from file extension.
        const bool readNames=readState&&containsAny(ownerText,{"名字","名称","叫什么","叫啥","项目名","工程名","素材名","文件名","哪些素材","哪些文件","列出素材","列出文件","有哪些素材","有哪些文件"});
        const bool readDates=readState&&containsAny(ownerText,{"创建时间","什么时候创建","何时创建","创建日期","更新时间","上次修改","什么时候修改","最近更新","何时修改","哪天"});
        const bool readCodec=readState&&containsAny(ownerText,{"编码","解码格式","压缩格式","codec","Codec","编码器","采样率","声道"});
        const bool readSoundField=readState&&containsAny(ownerText,{"音量","原声","原音","声音","音色","音效","增益","响度","静音","音轨","声道"});
        const bool readVisualField=readState&&containsAny(ownerText,{"透明度","旋转","变换","缩放","裁剪","位置","翻转","滤镜","画幅","画面偏移"});
        auto displayName=[](QString value){
            value.replace('\\','/');return QFileInfo(value).fileName().left(512);
        };
        auto projectName=[&](const QString&value){
            const bool looksLikePath=value.startsWith("/")||value.startsWith("file://")||
                QRegularExpression(QStringLiteral("^[A-Za-z]:[/\\\\]")).match(value).hasMatch();
            return looksLikePath?displayName(value):value.left(512);
        };
        QJsonArray clipProjection,assetProjection;
        for(auto v:doc["clips"].toArray()){
            const auto clip=v.toObject();QJsonObject row;
            for(auto k:{"id","editRef","assetId","track","videoLane","startMs","inMs","durationMs","volume","disabled","speed","sourceDurationMs"})
                if(clip.contains(k))row[k]=clip.value(k);
            if(structuredProposal){
                for(auto k:{"fadeInMs","fadeOutMs","audioFadeInMs","audioFadeOutMs","audioDetached","autoReadingMs"})
                    if(clip.contains(k))row[k]=clip.value(k);
                if(clip["track"]=="subtitle")row["text"]=clip["text"];
                if(clip["track"]=="audio"&&containsAny(ownerText,{"音轨","音频","音乐","配乐","原声","伴奏","BGM","bgm","音效","效果音"})&&clip.contains("libraryAudioKind"))
                    row["libraryAudioKind"]=clip["libraryAudioKind"];
                if(clip["track"]=="audio"&&containsAny(ownerText,{"原声轨","原声音轨"}))
                    for(auto k:{"separatedFrom","audioStem"})if(clip.contains(k))row[k]=clip.value(k);
            }
            if(readSoundField){
                for(auto k:{"mixDb","mixEnvelope","audioTimbre","audioEffects","separatedFrom","audioStem","libraryAudioKind"})
                    if(clip.contains(k))row[k]=clip.value(k);
            }
            if(readVisualField){
                for(auto k:{"opacity","rotation","fit","scale","offsetX","offsetY","flipX","flipY","crop","videoLaneOrder"})
                    if(clip.contains(k))row[k]=clip.value(k);
            }
            clipProjection.append(row);
        }
        for(auto v:doc["assets"].toArray()){
            const auto asset=v.toObject();QJsonObject row;
            for(auto k:{"id","editRef","kind","durationMs","hasAudio","fps","width","height"})
                if(asset.contains(k))row[k]=asset.value(k);
            if(readNames&&!asset["name"].toString().isEmpty())row["name"]=displayName(asset["name"].toString());
            if(readFileSize&&asset["size"].isDouble())row["size"]=asset["size"];
            if(readCodec){
                for(auto k:{"videoCodec","audioCodec","codec","codecName","sampleRate","channels","audioStream","pixelFormat"})
                    if(asset.contains(k))row[k]=asset.value(k);
                QJsonArray missing;
                if(asset["kind"]=="video"&&!row.contains("videoCodec")&&!row.contains("codec")&&!row.contains("codecName"))missing.append("videoCodec");
                if(asset["hasAudio"].toBool()&&!row.contains("audioCodec"))missing.append("audioCodec");
                if(asset["hasAudio"].toBool()&&!row.contains("sampleRate"))missing.append("sampleRate");
                if(asset["hasAudio"].toBool()&&!row.contains("channels"))missing.append("channels");
                if(!missing.isEmpty())row["unknownMetadataFields"]=missing;
            }
            assetProjection.append(row);
        }
        QJsonObject projected{{"id",doc["id"]},{"revision",doc["revision"]},{"clips",clipProjection},{"assets",assetProjection},
            {"width",doc["width"]},{"height",doc["height"]},{"fps",doc["fps"]}};
        if(readNames&&!doc["name"].toString().isEmpty())projected["name"]=projectName(doc["name"].toString());
        if(readDates)for(auto k:{"createdAt","updatedAt"})if(doc.contains(k))projected[k]=doc.value(k);
        req=QJsonObject{{"op","plan"},{"connection",connCfg},{"prompt",j["prompt"]},{"project",projected},
            {"selectedClipId",j["selectedClipId"]},{"selectedClipIds",j["selectedClipIds"]},{"playheadMs",j["playheadMs"]},
            {"typedIntentContract",contract},{"requiresTimelineEdit",true}};
        if(structuredProposal)req["executionMode"]="propose";
        j["typedProviderProposal"]=true; // immutable dispatch route for raw-proof requirement
        j["adviceOnly"]=false;j["verifiedEditing"]=false;j["requiresTimelineEdit"]=true;
        j["wantsExport"]=false;
    }
    if((genericTurn&&TurnExecutionContract::noMedia(turn)&&TurnExecutionContract::presentEdit(turn))||
       (ordinaryWhole&&wholeProof.value("constraints").toObject().value("emptyBinStarter")==true))
        req["suppressDerivedNarration"]=true;
    req["targetPilotEligible"]=scopeForSingleTarget;
    j["targetPilotEligible"]=scopeForSingleTarget;
    j.remove("singleTargetRevision");
    j.remove("singleTargetOutcome");
    if (scopeForSingleTarget) j["targetSnapshotRevision"]=doc["revision"]; else j.remove("targetSnapshotRevision");
    j.remove("localProjectCommand");
    j.remove("localProjectRevision");
    const auto projectIntent=LocalProjectIntent::parse(prompt);
    const auto sent=j.value("localProjectAtSend").toObject();
    if (!sent.isEmpty() || (projectIntent.matched && scopeForSingleTarget && !j["adviceOnly"].toBool())) {
        const auto expected=sent.value("command").toObject();
        j["localProjectCommand"]=expected; // Preserve fail-closed scope before any worker launch.
        const auto actual=LocalProjectIntent::resolve(projectIntent,doc,projectList,trashed);
        if (!scopeForSingleTarget || j["adviceOnly"].toBool() || j["verifiedEditing"].toBool() || !guides.isEmpty() ||
            !j["guides"].toArray().isEmpty() || scope()!=pid || j["scope"]!=pid || sent.value("version").toInt()!=1 ||
            sent.value("messageId")!=j.value("messageId") || sent.value("scope")!=pid ||
            sent.value("connectionId")!=j.value("connectionId") || !sent.value("originRevision").isDouble() ||
            sent.value("originRevision")!=doc.value("revision") || expected.isEmpty() || expected!=actual ||
            !sent.value("targetRevision").isDouble() ||
            sent.value("targetRevision")!=db.get("documents",expected.value("projectId").toString()).value("revision")) {
            updateJob(j);
            failJob(id,QStringLiteral("项目目标未确认或已变化，未操作。"));
            return;
        }
        j["localProjectRevision"]=sent.value("targetRevision");
    }
    if(dialogue){
        req["dialogueContract"]=TurnExecutionContract::schema();
        req["requiresTimelineEdit"]=false;req["sceneNarration"]=false;req["sourceStudy"]=false;
        for(auto field:{"executionMode","sourceVoiceReference","sourceVoiceRequested","editingTargets","localLibraryCut"})req.remove(field);
        j["requiresTimelineEdit"]=false;j["adviceOnly"]=true;j["verifiedEditing"]=false;j["wantsExport"]=false;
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
    QString manualSnapshot;
    std::shared_ptr<ProviderOpaqueFinite::Grant> finiteGrant;
    std::shared_ptr<ProviderOpaqueWhole::Grant> wholeGrant;
    std::shared_ptr<ProviderTurnAliasCodec::Codec> genericAliasGrant;
    QList<ScopeEvidence::LegacyAllowance> genericAliasAuthority;
    std::shared_ptr<ProviderReadAlias::Frozen> readAliasGrant;
    std::shared_ptr<ProviderTurnAliasCodec::Codec> directionalAliasGrant;
    QJsonObject directionalAliasCert;
    if(connCfg["kind"]!="local"){
        const auto actual=pid.isEmpty()?QJsonObject{}:db.get("documents",pid);
        if(j.contains("typedIntentKey")&&!PriorReference::basisCurrent(db,typedBasis(j))){
            completeDialogue(j,QStringLiteral("上轮修改记录已变化，请重新指定片段。"),true);return;
        }
        if(PriorReference::scopedRequired(j)&&!db.hasRoundEdits(pid,id)&&!PriorReference::scopedCurrent(db,j,actual)){
            completeDialogue(j,QStringLiteral("上轮修改记录已变化，请重新指定片段。"),true);return;
        }
        const bool legacyRebuild=ProviderRebuild::pending(j);
        const auto rebuildInputs=ProviderRebuild::inputs(db,j);
        const auto rebuildProof=legacyRebuild?ProviderRebuild::current(j,actual,rebuildInputs):QJsonObject{};
        if(legacyRebuild&&rebuildProof.isEmpty()){
            failJob(id,"重剪原片范围已变化，请重新发起。");return;
        }
        const auto binding=j.value("scopeAtSend").toObject();
        const bool currentBinding=!binding.isEmpty()&&ScopeEvidence::matches(binding,pid,j["messageId"].toString(),j["prompt"].toString(),actual);
        const bool sealedCreative=j.contains("creativeIntentKey")&&creativeStillCurrent(j);
        const auto owner=j["prompt"].toString();
        const auto purpose=ProviderRequest::currentPurpose(owner);
        const bool actualRead=sealedCreative&&j.value("readEvidenceScope").isObject();
        const bool actualLegacyProduction=ProviderRequest::positiveAction(owner)&&
            (ProviderRequest::explicitLibrarySelection(owner)||EditPlan::montage(owner)||containsAny(purpose,{"剪辑","剪成","旁白","配音","解说","讲解","口播","选材","挑素材","成片","风格剪","混剪"}));
        const auto currentWhole=ordinaryWhole?ProviderWholeScope::current(db,j,actual):QJsonObject{};
        if(ordinaryWhole&&currentWhole.isEmpty()){failJob(id,"整片原片或草稿已变化，未发送。");return;}
        if(directional&&!directionalEvidenceCurrent(db,j,actual)){
            failJob(id,"指定片段画面观察已变化，未发送。");return;
        }
        // The fully parsed selected-style affirmative turn has already
        // established its own bounded native picture/source certificate.
        // Do not additionally depend on incidental generic action words.
        const auto currentStyle=selectedStyle?SelectedStyleComposition::current(db,j,actual):QJsonObject{};
        if(selectedStyle&&(currentStyle.isEmpty()||currentStyle!=selectedStyleProof||
            !SelectedStyleComposition::recordsCurrent(db,j,currentStyle))){
            failJob(id,"所选风格或主画面已变化，未发送。");return;
        }
        const bool sourceAuthorized=!(genericTurn&&TurnExecutionContract::noMedia(turn))&&
            (selectedStyle?!currentStyle.isEmpty():
            finiteVisual?!sourceCert.value("ranges").toObject().isEmpty()&&!checking&&!recovering:
            ordinaryWhole?!currentWhole.isEmpty():legacyRebuild?!rebuildProof.isEmpty():sealedCreative||actualRead||actualLegacyProduction);
        auto safeRanges=ranges;
        if((checking||recovering)&&j["analysisRanges"].isObject()&&sourceAuthorized)
            safeRanges=j["analysisRanges"].toObject();
        if(legacyRebuild)safeRanges=ProviderRebuild::recordRanges(rebuildProof,j);
        if(ordinaryWhole)safeRanges=ProviderWholeScope::nativeRanges(currentWhole,safeRanges);
        if(sealedCreative&&visualTextStudy&&!req.value("readEvidence").isObject()){
            req["visualTextStudy"]=true;req["visualTextCandidates"]=VisualTextEvidence::candidates(refs);
        }
        auto musicOwner=actual;
        if(legacyRebuild)musicOwner=rebuildInputs.original;
        else if(sealedCreative&&j.value("timelineRebuildTarget").isString()&&j.value("timelineRebuildTarget")==j.value("scope"))
            musicOwner=db.get("documents",j.value("timelineRebuildTarget").toString());
        if(selectedStyle&&safeRanges!=currentStyle.value("ranges").toObject()){
            failJob(id,"所选风格原片范围已变化，未发送。");return;
        }
        QJsonObject homeBatch;
        if(HomeBatchStyle::requested(j)){
            const auto proof=HomeBatchStyle::current(db,j,actual);
            const auto ref=HomeBatchStyle::observation(db,j,proof);
            if(proof.isEmpty()||ref.isEmpty()){failJob(id,"批量剪辑原片待核对。");return;}
            homeBatch={{"proof",proof},{"observation",ref}};
        }
        ProviderRequest::Context providerContext{j,actual,safeRanges,sealedCreative,currentBinding,sourceAuthorized,rebuildInputs,musicOwner,currentWhole,ProjectRoute::jobValid(db,j),currentStyle,homeBatch};
        if (genericTurn && !dialogue && !checking && !recovering && !guiding && !legacyRebuild &&
            providerContext.ownerProjectVerified && scope()==pid && j.value("scope")==pid &&
            j.value("requiresTimelineEdit")==true && actual.value("id")==pid &&
            !actual.value("internalTimelineDraft").toBool() && !actual.value("clips").toArray().isEmpty())
            providerContext.manualFields = db.manualClipFields(actual);
        ProviderRequest::Result projected;
        const bool exactOpaque=binding.value("exactLegacyRequired").toBool()&&!j.contains("typedIntentKey")&&!j.contains("creativeIntentKey");
        if(ProviderDirectionalAlias::enabled()&&directional){
            // The certified directional media route is separately claimed;
            // failed admission, codec or transport must never use raw IDs.
            projected={{},QStringLiteral("当前片段观察待核对，未发送方案。")};
            const auto ownerId=j.value("messageId").toString(),connectionId=connCfg.value("id").toString();
            const auto expectedConnection=ProviderGenericAliasPilot::connection(connCfg);
            const auto expectedCert=j.value("sourceScopeCertificate").toObject();
            const auto expectedScope=j.value("scopeAtSend"),expectedTurn=j.value("turnExecutionContract");
            if(genericTurn&&!dialogue&&!guiding&&!checking&&!recovering&&!exactOpaque&&!ordinaryWhole&&!legacyRebuild&&
               !selectedStyle&&sourceAuthorized&&currentBinding&&!expectedConnection.isEmpty()&&
               scope()==pid&&activeConnectionId()==connectionId&&!db.hasRoundEdits(pid,id)&&
               ProjectRoute::jobValid(db,j)&&
               ProviderDirectionalAlias::eligible(j,actual,db.get("chat/"+pid,ownerId))){
                const ProviderTurnAliasCodec::Binding bound{pid,ownerId,id,ScopeEvidence::snapshotHash(actual),
                    actual.value("revision").toInteger(-1),epoch};
                const auto live=[this,id,pid,ownerId,connectionId,expectedConnection,expectedCert,expectedScope,expectedTurn]()
                    ->std::optional<ProviderTurnAliasCodec::Binding>{
                    if(!activeJobs.contains(id)||scope()!=pid||activeConnectionId()!=connectionId||db.hasRoundEdits(pid,id))return std::nullopt;
                    const auto job=db.get("jobs",id),doc=db.get("documents",pid),owner=db.get("chat/"+pid,ownerId);
                    if(job.value("connectionId")!=connectionId||job.value("messageId")!=ownerId||
                       job.value("sourceScopeCertificate")!=expectedCert||job.value("scopeAtSend")!=expectedScope||
                       job.value("turnExecutionContract")!=expectedTurn||!ProjectRoute::jobValid(db,job)||
                       !ProviderDirectionalAlias::eligible(job,doc,owner)||!directionalEvidenceCurrent(db,job,doc))return std::nullopt;
                    try{
                        auto config=connectionConfig(connectionId);
                        config["model"]=chatModel(connectionId,false,pid);
                        if(ProviderGenericAliasPilot::connection(config)!=expectedConnection)return std::nullopt;
                    }catch(const std::exception&){return std::nullopt;}
                    return ProviderTurnAliasCodec::Binding{pid,ownerId,id,ScopeEvidence::snapshotHash(doc),
                        doc.value("revision").toInteger(-1),epochs.value(id)};
                };
                const auto purpose=ProviderRequest::project(req,providerContext);
                const auto native=QJsonDocument::fromJson(purpose.envelope.value("payloadJson").toString().toUtf8()).object();
                const auto payload=purpose?ProviderDirectionalAlias::only(native,actual,expectedCert):QJsonObject{};
                auto codec=ProviderTurnAliasCodec::Codec::freeze(payload,actual,bound,live);
                const auto transport=codec.ready()?ProviderDirectionalAlias::helperRequest(codec.providerPayload(),connCfg,newId()):QJsonObject{};
                const auto envelope=transport.value("providerEnvelope").toObject();
                if(!transport.isEmpty()&&ProviderFinalEgressGuard::validate(envelope,actual,j).allowed()){
                    directionalAliasGrant=std::make_shared<ProviderTurnAliasCodec::Codec>(std::move(codec));
                    directionalAliasCert=expectedCert;req=transport;projected={envelope,{}};
                }
            }
        }else if(exactOpaque){
            const auto dispatch=ProviderOpaqueFinite::prepare(req,providerContext,epoch);
            projected=dispatch.wire;
            if(projected){
                finiteGrant=std::make_shared<ProviderOpaqueFinite::Grant>(dispatch.grant);
                const auto payload=QJsonDocument::fromJson(projected.envelope.value("payloadJson").toString().toUtf8()).object();
                // The remote helper must never resolve against a native project.
                // Keep only transport metadata and the same frozen opaque payload.
                req=payload;
                req["op"]="plan";req["connection"]=connCfg;req["opaqueFinitePlan"]=true;
                req["progressToken"]=newId();
            }
        }else if(ProviderOpaqueWhole::enabled()&&ProviderWholeScope::emptyCreative(j)){
            const auto dispatch=ProviderOpaqueWhole::prepare(db,req,providerContext,epoch);
            projected=dispatch.wire;
            if(projected){
                wholeGrant=std::make_shared<ProviderOpaqueWhole::Grant>(dispatch.grant);
                req=QJsonDocument::fromJson(projected.envelope.value("payloadJson").toString().toUtf8()).object();
                req["op"]="plan";req["connection"]=connCfg;req["opaqueWholePlan"]=true;req["progressToken"]=newId();
            }
        }else {
            projected=ProviderRequest::project(req,providerContext);
            // Strict source read is its own purpose: the independently
            // authorized observation catalog may travel under ephemeral
            // source/row aliases, not raw project/turn identities. This
            // boundary never confers native editing authority or a verified
            // factual terminal; existing read proof still rebuilds actual
            // observations and rehashes current sources before completion.
            if(projected&&ProviderReadAlias::enabled()&&actualRead&&req.value("readEvidence").isObject()&&
               j.value("readEvidenceScope").toObject().value("strict").toBool()&&
               !guiding&&!checking&&!recovering&&connCfg.value("kind")=="api"){
                const auto expectedScope=j.value("readEvidenceScope").toObject(),expectedCatalog=j.value("readEvidenceCatalog").toObject();
                const auto expectedCert=j.value("sourceScopeCertificate").toObject();
                const auto ownerId=j.value("messageId").toString(),connectionId=connCfg.value("id").toString();
                // Certified reads operate on an internal creative analysis
                // copy, whose projectId is the job ID. Its public owner and
                // actual revision must be bound separately from that copy.
                const auto publicPid=j.value("scope").toString();const auto publicDoc=db.get("documents",publicPid);
                const auto expectedConnection=ProviderGenericAliasPilot::connection(connCfg);
                const auto basis=ProviderReadAlias::Basis{publicPid,pid,ownerId,id,ScopeEvidence::snapshotHash(publicDoc),ScopeEvidence::snapshotHash(actual),
                    ScopeEvidence::snapshotHash(expectedScope),ScopeEvidence::snapshotHash(expectedCatalog),
                    publicDoc.value("revision").toInteger(-1),actual.value("revision").toInteger(-1),epoch};
                const auto live=[this,id,pid,publicPid,ownerId,connectionId,expectedScope,expectedCatalog,expectedCert,expectedConnection]() -> std::optional<ProviderReadAlias::Basis>{
                    if(expectedConnection.isEmpty()||!activeJobs.contains(id)||scope()!=publicPid||activeConnectionId()!=connectionId||
                       db.hasRoundEdits(publicPid,id)||db.hasRoundEdits(pid,id))return std::nullopt;
                    const auto job=db.get("jobs",id),doc=db.get("documents",pid),original=db.get("documents",publicPid),owner=db.get("chat/"+publicPid,ownerId);
                    if(job.value("status")!="running"||job.value("connectionId")!=connectionId||job.value("messageId")!=ownerId||
                       job.value("scope")!=publicPid||job.value("projectId")!=pid||job.value("timelineRebuildTarget")!=publicPid||
                       owner.value("id")!=ownerId||owner.value("role")!="user"||owner.value("text")!=job.value("prompt")||job.value("readEvidenceScope")!=expectedScope||
                       job.value("readEvidenceCatalog")!=expectedCatalog||job.value("sourceScopeCertificate")!=expectedCert||
                       !ProjectRoute::jobValid(db,job)||!creativeStillCurrent(job))return std::nullopt;
                    try{
                        auto config=connectionConfig(connectionId);config["model"]=chatModel(connectionId,false,publicPid);
                        if(ProviderGenericAliasPilot::connection(config)!=expectedConnection)return std::nullopt;
                    }catch(const std::exception&){return std::nullopt;}
                    return ProviderReadAlias::Basis{publicPid,pid,ownerId,id,ScopeEvidence::snapshotHash(original),ScopeEvidence::snapshotHash(doc),
                        ScopeEvidence::snapshotHash(expectedScope),ScopeEvidence::snapshotHash(expectedCatalog),
                        original.value("revision").toInteger(-1),doc.value("revision").toInteger(-1),epochs.value(id)};
                };
                const auto raw=QJsonDocument::fromJson(projected.envelope.value("payloadJson").toString().toUtf8()).object();
                const bool advisory=EditorialAdvice::enabled()&&EditorialAdvice::ownerGoal(j.value("prompt").toString())&&EditorialAdvice::eligibleScope(expectedScope);
                auto grant=ProviderReadAlias::Frozen::freeze(raw,publicDoc,actual,j,expectedScope,expectedCatalog,basis,live,ProviderReadAlias::freshNonce(),advisory);
                const auto wire=grant.payload();const auto encoded=ProviderRequest::envelope(wire);
                if(!grant.ready()||!encoded){projected={{},QStringLiteral("只读证据范围待核对，请重新发起。")} ;}
                else{
                    readAliasGrant=std::make_shared<ProviderReadAlias::Frozen>(std::move(grant));
                    const auto progress=req.value("progressToken");
                    req=wire;req["op"]="plan";req["connection"]=connCfg;req["progressToken"]=progress;
                    projected.envelope=encoded.envelope;
                }
            }
            if(projected&&!readAliasGrant&&ProviderGenericAliasPilot::enabled()&&genericTurn&&!dialogue&&!guiding&&!checking&&!recovering&&
               !ordinaryWhole&&!legacyRebuild&&!selectedStyle&&!sourceAuthorized&&safeRanges.isEmpty()&&
               currentBinding&&connCfg.value("kind")=="api"&&scope()==pid&&activeConnectionId()==connCfg.value("id").toString()&&
               !db.hasRoundEdits(pid,id)){
                genericAliasAuthority=ProviderGenericAliasPilot::authority(j,actual,db.get("chat/"+pid,j.value("messageId").toString()));
                if(!genericAliasAuthority.isEmpty()){
                    const auto expectedConnection=ProviderGenericAliasPilot::connection(connCfg);
                    const auto expectedBinding=j.value("scopeAtSend").toObject(),expectedTurn=j.value("turnExecutionContract").toObject();
                    const auto ownerId=j.value("messageId").toString(),connectionId=connCfg.value("id").toString();
                    const ProviderTurnAliasCodec::Binding binding{pid,ownerId,id,ScopeEvidence::snapshotHash(actual),
                        actual.value("revision").toInteger(-1),epoch};
                    const auto live=[this,id,pid,ownerId,connectionId,expectedConnection,expectedBinding,expectedTurn]() -> std::optional<ProviderTurnAliasCodec::Binding> {
                        if(!activeJobs.contains(id)||scope()!=pid||activeConnectionId()!=connectionId||db.hasRoundEdits(pid,id))return std::nullopt;
                        const auto job=db.get("jobs",id),doc=db.get("documents",pid),owner=db.get("chat/"+pid,ownerId);
                        if(job.value("connectionId")!=connectionId||job.value("messageId")!=ownerId||
                           job.value("scopeAtSend")!=expectedBinding||job.value("turnExecutionContract")!=expectedTurn||
                           !ProjectRoute::jobValid(db,job)||ProviderGenericAliasPilot::authority(job,doc,owner).isEmpty())return std::nullopt;
                        try {
                            auto config=connectionConfig(connectionId);
                            const auto model=chatModel(connectionId,false,pid);
                            if(model!=expectedConnection.value("model").toString())return std::nullopt;
                            config["model"]=model;
                            if(ProviderGenericAliasPilot::connection(config)!=expectedConnection)return std::nullopt;
                        }catch(const std::exception&){return std::nullopt;}
                        return ProviderTurnAliasCodec::Binding{pid,ownerId,id,ScopeEvidence::snapshotHash(doc),
                            doc.value("revision").toInteger(-1),epochs.value(id)};
                    };
                    const auto raw=projected.envelope.value("payloadJson").toString().toUtf8();
                    const auto authorized=QJsonDocument::fromJson(raw).object();
                    const auto payload=ProviderGenericAliasPilot::minimalPayload(authorized,actual,genericAliasAuthority);
                    auto grant=ProviderTurnAliasCodec::Codec::freeze(payload,actual,binding,live);
                    const auto transport=grant.ready()?ProviderGenericAliasPilot::helperRequest(grant.providerPayload(),connCfg,newId()):QJsonObject{};
                    if(transport.isEmpty()){
                        // An owned pilot never silently falls back to stable native IDs.
                        j["opaqueGenericBoundaryIssue"]=QJsonObject{{"projectionReady",!payload.isEmpty()},
                            {"codecFailure",int(grant.failure())},{"codecReady",grant.ready()},
                            {"allowedTargets",genericAliasAuthority.size()}};
                        updateJob(j);
                        projected={{},QStringLiteral("当前编辑资料待核对，未发送方案。")};
                    }else{
                        genericAliasGrant=std::make_shared<ProviderTurnAliasCodec::Codec>(std::move(grant));
                        req=transport;projected.envelope=req.value("providerEnvelope").toObject();
                    }
                }else if(TurnExecutionContract::presentEdit(turn)&&ScopeEvidence::inspect(j.value("prompt").toString(),true).scoped){
                    // A claimed experimental current/no-media scoped route
                    // cannot recover missing owner proof by exposing stable IDs.
                    projected={{},QStringLiteral("请明确当前片段的修改范围。")};
                }
            }
        }
        if(!projected){completeDialogue(j,projected.error,true);return;}
        // The final model-visible envelope has already passed exactly one
        // purpose minimizer; finite/whole/generic aliases, if applicable, are
        // now frozen. Never recover an unbound route through its raw IDs.
        // A claimed purpose-owned route cannot bypass its final host check
        // when the legacy audit switch is absent or explicitly disabled.
        // Other legacy routes are not implicitly promoted by this boundary.
        const auto finalPurpose=genericAliasGrant?ProductProfile::Purpose::FrozenCurrentEdit:
            directionalAliasGrant?ProductProfile::Purpose::FrozenDirectionalEdit:
            readAliasGrant?ProductProfile::Purpose::FrozenReadEvidence:
            finiteGrant?ProductProfile::Purpose::FrozenFiniteEdit:
            wholeGrant?ProductProfile::Purpose::FrozenWholeEdit:ProductProfile::Purpose::LegacyPlanner;
        if(ProductProfile::requiresFinalGuard(finalPurpose,ProviderFinalEgressGuard::enabled())){
            const auto final=ProviderFinalEgressGuard::validate(projected.envelope,actual,j);
            if(!final.allowed()){
                j["providerFinalEgressRefused"]=int(final.failure);
                updateJob(j);
                completeDialogue(j,QStringLiteral("本轮编辑资料待核对，请明确修改范围。"),true);
                return;
            }
        }
        if (!providerContext.manualFields.isEmpty()) {
            const auto wire = QJsonDocument::fromJson(projected.envelope.value("payloadJson").toString().toUtf8()).object();
            const auto project = wire.value("project").toObject();
            const bool manualOverview = project.contains("manualTimeline");
            if (manualOverview) manualSnapshot = ScopeEvidence::snapshotHash(actual);
            const auto rows = project.value(manualOverview ? "manualTimeline" : "clips").toArray();
            int count = 0;
            for (const auto &v : rows) if (v.toObject().contains("manualFields")) ++count;
            Diagnostics::record("plan.manual_context", {{"jobId",id},{"clipCount",count},{"overview",manualOverview}});
        }
        if(dialogue){
            // The helper sees the same bounded query projection before any
            // raw reply handling; no ambient native planning context needed.
            const auto payload=QJsonDocument::fromJson(projected.envelope.value("payloadJson").toString().toUtf8()).object();
            req=QJsonObject{{"op","plan"},{"connection",connCfg},{"prompt",payload.value("prompt")},
                {"project",payload.value("project")},{"dialogueContract",TurnExecutionContract::schema()},
                {"providerEnvelope",projected.envelope}};
        }else req["providerEnvelope"]=projected.envelope;
        j["providerPlanProjected"]=true;updateJob(j);
    }else if(dialogue){
        const auto projected=ProviderRequest::dialogueProject(req,db.get("documents",pid),j);
        if(projected.isEmpty()){completeDialogue(j,QStringLiteral("当前咨询资料无法安全核对。"),true);return;}
        req=QJsonObject{{"op","plan"},{"connection",connCfg},{"prompt",j.value("prompt")},
            {"project",projected},{"dialogueContract",TurnExecutionContract::schema()}};
    }else if(j.contains("creativeIntentKey")&&j["readEvidenceScope"].toObject()["strict"].toBool()){
        req=CreativeAuthority::providerRequest(req);
    }
    const bool detachedGuide=j.value("detachedGuidance").isObject();
    launchWorker(id, req, [this, id, epoch, guiding, checking, route, doc, context,retryPlanHash,pid,dialogue,detachedGuide,manualSnapshot,finiteGrant,wholeGrant,genericAliasGrant,genericAliasAuthority,readAliasGrant,directionalAliasGrant,directionalAliasCert](QJsonObject result, QString err) {
        logUsage(result, route, checking ? "completion_check" : (guiding||detachedGuide) ? "guidance" : "plan");
        const bool protocolRejected = recordPlanChecks(context, result["planChecks"].toArray());
        if (epochs.value(id) != epoch || !activeJobs.contains(id))
            return;
        auto job = db.get("jobs", id);
        if(!ProjectRoute::jobValid(db,job)){
            // An invalid embedded guide must not strand the actual local
            // steering owner or update a foreign chat row. The ordinary
            // no-write lifecycle will not requeue anything unless the
            // original project/owner and independent guide are valid.
            if(!guiding&&!checking&&finishUnwrittenGuidance(job))return;
            updateJob(ProjectRoute::invalidated(db,job));failJob(id,QStringLiteral("目标项目已变化，未接纳迟到方案。"));return;
        }
        // Steering can arrive while A's request is pending. Admit neither
        // A's stale plan nor an unrelated retry once the new independent
        // owner is atomically queued; observed usage remains accounted.
        const bool noAdmissibleReply=!err.isEmpty()||!result.value("commands").isArray()||result.value("commands").toArray().isEmpty();
        if(noAdmissibleReply&&!guiding&&!checking&&finishUnwrittenGuidance(job))return;
        if(detachedGuide&&!db.hasRoundEdits(pid,id)&&
           !GuidanceLifecycle::detachedCurrent(db,job,db.get("documents",pid))){
            completeDialogue(job,QStringLiteral("引导范围已变化，请重新发起。"),true);return;
        }
        if (!manualSnapshot.isEmpty()) {
            // An anonymous overview is never a grant to execute commands.
            const auto question = result.value("reply").toString().trimmed();
            const bool current = scope()==pid && activeConnectionId()==job.value("connectionId").toString() &&
                ScopeEvidence::snapshotHash(db.get("documents",pid))==manualSnapshot;
            const bool usable = current && err.isEmpty() && !protocolRejected &&
                result.value("commands").isArray() && result.value("commands").toArray().isEmpty() &&
                !question.isEmpty() && question.size()<=600 && !ProviderRequest::privateText(question) &&
                !containsAny(question,{"已修改草稿","已保存修改","已替你剪好","已导出","剪辑已完成","已删除"}) &&
                (question.endsWith("？") || question.endsWith("?"));
            Diagnostics::record("plan.manual_clarification", {{"jobId",id},{"accepted",usable},
                {"reason",usable ? "ok" : current ? "invalid_reply" : "draft_changed"}});
            completeDialogue(job, usable ? question : QStringLiteral("未修改草稿。请指定要继续剪的镜头和保留时长。"),true);
            return;
        }
        if(job["providerPlanProjected"].toBool()&&ProviderRebuild::pending(job)&&
           ProviderRebuild::current(db,job,db.get("documents",pid)).isEmpty()){
            failJob(id,"重剪原片或草稿已变化，未接纳迟到方案。");return;
        }
        if(job["providerPlanProjected"].toBool()&&ProviderWholeScope::pending(job)&&
           ProviderWholeScope::current(db,job,db.get("documents",pid)).isEmpty()){
            failJob(id,"整片原片或草稿已变化，未接纳迟到方案。");return;
        }
        if(job.contains("singleVisionAtSend")){
            if(!err.isEmpty()){failJob(id,err);return;}
            if(guiding||checking||detachedGuide||protocolRejected||job.value("projectId")!=pid||
               scope()!=pid||current.value("id")!=pid||!job.value("providerPlanProjected").toBool()||
               job.value("singleVisionAtSend").toObject().value("connectionId")!=activeConnectionId()){
                failJob(id,QStringLiteral("画面方案未通过核对，未写入。"));return;
            }
            acceptCommands(job,result,false);return;
        }
        if(job["retryBinding"].isObject()&&(!RetryBinding::valid(db,job)||
            (retryPlanHash.size()!=64||retryPlanHash!=ScopeEvidence::snapshotHash(db.get("documents",pid))))){
            job["outcomeNotVerified"]=true;job["outcomePartial"]=db.hasRoundEdits(job["scope"].toString(),id);
            updateJob(job);failJob(id,QStringLiteral("重试方案已过期，未执行迟到修改。"));return;
        }
        if(readAliasGrant){
            const auto decoded=readAliasGrant->decode(result);
            if(!err.isEmpty()||decoded.isEmpty()){
                completeDialogue(job,QStringLiteral("只读证据待核对，请重新发起。"),true);return;
            }
            // Native strict read path independently revalidates source
            // catalog, current source bytes and actual answer. Do not pass
            // arbitrary helper fields into the native command machinery.
            acceptCommands(job,decoded,false);return;
        }
        if(directionalAliasGrant){
            const auto raw=result.value("rawCandidate");
            const auto candidate=directionalAliasGrant->decode(raw.isString()?raw.toString().toUtf8():QByteArray{});
            const auto actual=db.get("documents",pid);
            if(!err.isEmpty()||candidate.isEmpty()||!directionalEvidenceCurrent(db,job,actual)||
               job.value("sourceScopeCertificate")!=directionalAliasCert||
               !ProviderDirectionalAlias::allows(candidate,directionalAliasCert,actual)){
                job["outcomeNotVerified"]=true;job["wantsExport"]=false;
                updateJob(job);failJob(id,QStringLiteral("片段方案待核对，草稿未修改。"));return;
            }
            if(candidate.value("commands").toArray().isEmpty()){
                completeDialogue(job,QStringLiteral("暂不能确定剪短位置，请明确范围。"),true);return;
            }
            // The existing native directional scope/transaction/actual
            // source-byte checks remain independently authoritative.
            acceptCommands(job,QJsonObject{{"commands",candidate.value("commands")}},false);return;
        }
        if(genericAliasGrant){
            // Raw model content is retained only in this callback, never
            // persisted or passed to legacy native-normalization as a reply.
            const auto raw=result.value("rawCandidate");
            const auto candidate=genericAliasGrant->decode(raw.isString()?raw.toString().toUtf8():QByteArray{});
            const auto actual=db.get("documents",pid);
            if(!err.isEmpty()||candidate.isEmpty()||!ProviderGenericAliasPilot::allows(candidate,genericAliasAuthority,actual)){
                job["outcomeNotVerified"]=true;job["outcomePartial"]=db.hasRoundEdits(pid,id);
                job["wantsExport"]=false;updateJob(job);failJob(id,QStringLiteral("方案未满足片段要求，草稿未修改。"));return;
            }
            // The older native scoped shadow/transaction/receipt path
            // still validates independently. Model text cannot claim success.
            acceptCommands(job,QJsonObject{{"commands",candidate.value("commands")}},false);return;
        }
        if(finiteGrant){
            QJsonArray resolved;
            // Consume even a rejected or malformed reply. No provider repair,
            // generic alias resolution or previous-plan fallback can grant it.
            const auto actual=db.get("documents",pid);
            const bool valid=ProviderOpaqueFinite::resolve(*finiteGrant,job,actual,epoch,result.value("commands").toArray(),resolved);
            if(!err.isEmpty()||result.value("opaqueFiniteRawVerified")!=true||!valid){
                if(finishUnwrittenGuidance(job))return;
                job["outcomeNotVerified"]=true;job["outcomePartial"]=db.hasRoundEdits(pid,id);
                job["wantsExport"]=false;updateJob(job);failJob(id,QStringLiteral("片段方案与原要求不一致，未修改。"));return;
            }
            // Never pass unrecognized provider top-level fields downstream.
            acceptCommands(job,QJsonObject{{"commands",resolved}},guiding);return;
        }
        if(wholeGrant){
            QJsonArray resolved;
            const auto actual=db.get("documents",pid);
            const bool valid=ProviderOpaqueWhole::resolve(db,*wholeGrant,job,actual,epoch,result.value("commands").toArray(),resolved);
            if(!err.isEmpty()||result.value("opaqueWholeRawVerified")!=true||!valid||
               (wholeGrant->spec.contains("binGeometry")&&result.value("geometryRawVerified")!=true)){
                job["outcomeNotVerified"]=true;job["wantsExport"]=false;updateJob(job);
                failJob(id,QStringLiteral("主画面方案与原要求不一致，未修改。"));return;
            }
            QJsonObject accepted{{"commands",resolved}};
            if(result.value("geometryRawVerified")==true)accepted["geometryRawVerified"]=true;
            acceptCommands(job,accepted,guiding);return;
        }
        if(dialogue){
            const auto cert=job.value("turnExecutionContract").toObject();
            const auto owner=db.get("chat/"+job.value("scope").toString(),job.value("messageId").toString());
            const auto actual=db.get("documents",pid);
            if(!TurnExecutionContract::identity(cert,job,owner)||!TurnExecutionContract::documentCurrent(cert,actual)||
               db.hasRoundEdits(pid,id)||!job.value("commands").toArray().isEmpty()){
                completeDialogue(job,QStringLiteral("草稿已变化，请重新发起。"),true);return;
            }
            // A separate current imperative can survive a subsequent
            // read question. Do not claim its completion from this
            // read-only route. Keep the immutable read permission and
            // honestly distinguish the outstanding edit.
            if(terminalOnlyOwnerEdit(db,job)){
                completeDialogue(job,QStringLiteral("本轮未修改，请明确操作。"),true);return;
            }
            const auto disposition=result.value("readOnlyDisposition").toString();
            const auto message=result.value("reply").toString().trimmed();
            const bool valid=err.isEmpty()&&result.value("dialogueRawVerified").toBool()&&
                result.value("commands").isArray()&&result.value("commands").toArray().isEmpty()&&
                !message.isEmpty()&&(disposition=="answer"||disposition=="clarify");
            // A bare answer is legal for an independently certified read,
            // but a claimed saved edit is not a valid read result.
            const bool claimsSavedEdit=containsAny(message,{"已修改草稿","已保存修改","已替你剪好","已导出","剪辑已完成","已删除","已经删除"});
            if(!valid||claimsSavedEdit){
                // An independently certified explicit hold already supplies
                // the user's answer: do not turn an invalid provider reply
                // (including a raw edit rejected by the helper) into a
                // question asking the owner to clarify their no-write intent.
                // Stale snapshots above and actual uncertain reads/questions
                // retain their existing honest clarification terminal.
                if(cert.value("kind")=="hold"&&err.isEmpty()&&result.value("dialogueRawVerified").isBool()){
                    job["outcomeNotVerified"]=true;job["outcomePartial"]=false;
                    job["wantsExport"]=false;job.remove("dialogueVerified");job.remove("needsInputQuestion");
                    job.remove("reply");updateJob(job);
                    failJob(id,QStringLiteral("已拦截不合要求的方案，草稿未修改。"));return;
                }
                completeDialogue(job,QStringLiteral("只读答复待核对，草稿未修改。"),true);return;
            }
            job["dialogueVerified"]=true;
            completeDialogue(job,message,disposition=="clarify");return;
        }
        if(BinGeometryProof::requested(job)&&(!err.isEmpty()||result.value("geometryRawVerified")!=true)){
            job["outcomeNotVerified"]=true;job["wantsExport"]=false;
            updateJob(job);failJob(id,QStringLiteral("主画面方案未通过画布核对，请重试。"));return;
        }
        if(job.contains("typedIntentKey")){
            if(!err.isEmpty()){failJob(id,QStringLiteral("模型方案未通过核验。"));return;}
            // Typed provider context explicitly contains the stable host IDs.
            // Do not run legacy alias/normalization heuristics that can change
            // the command schema or materialize ambient fields.
            acceptCommands(job,result,guiding);return;
        }
        if (!err.isEmpty()) {
            if(protocolRejected){
                // The helper already consumed its own bounded protocol
                // correction. Do not launch an unbounded third repair or
                // call a commandless verification completed.
                const auto publicProject=job["timelineRebuildTarget"].toString(job["projectId"].toString());
                job["outcomeNotVerified"]=true;job["outcomePartial"]=db.hasRoundEdits(publicProject,id);
                job["lastValidatedPlanError"]=ManagerContext::safeText(err,400);
                // Retain exact protocol evidence for diagnostics/fresh
                // replanning, but show a concise actionable product error.
                updateJob(job);failJob(id,checking?QStringLiteral("模型验收不完整，请重新核对草稿。"):
                    QStringLiteral("模型方案不完整，请重试。"));return;
            }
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
            if(job["providerPlanProjected"].toBool()){
                completeDialogue(job,"请明确要核对的本项目记录。",true);return;
            }
            if(job.contains("creativeIntentKey")){stopCreativeDraft(job,"隔离剪辑不读取其它项目或历史记录。");return;}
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
        if(job["reviewRevision"].isObject()&&job["providerReviewScope"].isObject()){
            const auto actual=db.get("documents",pid);
            const auto ids=ProviderRequest::reviewReceiptTargets(job["providerReviewScope"].toObject(),job,actual);
            const auto commands=result.value("commands").toArray();
            auto command=commands.size()==1?commands.first().toObject():QJsonObject{};
            const auto target=command.value("clipId").toString();
            // The generic legacy resolver materializes absent null fields.
            // For this exact receipt use only current authorized clip aliases;
            // no generic asset/array/voice rebinding and no added raw fields.
            if(!target.isEmpty()&&!ids.contains(target)){
                QString resolved;
                for(const auto &cid:ids){
                    const auto alias=ScopeEvidence::referenceRow(actual,cid).value("editRef").toString();
                    if(alias.isEmpty()||alias!=target.toUpper())continue;
                    if(!resolved.isEmpty()){resolved.clear();break;}resolved=cid;
                }
                if(!resolved.isEmpty())command["clipId"]=resolved;
            }
            if(ids.isEmpty()||commands.size()!=1||!ProviderRequest::confirmationRepairCommand(command,actual,ids,job["providerReviewScope"].toObject())){
                failJob(id,QStringLiteral("返修超出本轮已核对范围，请重新指定。"));return;
            }
            result["commands"]=QJsonArray{command};
            job["providerReviewExpectedCommand"]=command;updateJob(job);
        }else if(ProviderWholeScope::emptyCreative(job)&&result.value("commands").isArray())
            result["commands"]=ProviderWholeScope::resolveEmptyCreative(doc,job.value("providerWholeScopeAtSend").toObject(),result.value("commands").toArray());
        else if (result.value("commands").isArray())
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

// New single-model picture drafts are a strict subset of the ordinary
// whole-project route. No generic reference repair or synthesized edits.
static bool singlePictureDraft(const Store& db,const QJsonObject& j,const QJsonObject& doc,const QJsonArray& cmds){
    if(!j.value("singleVisionAtSend").isObject()||!ProviderWholeScope::pending(j)||
       j.value("wantsExport").toBool()||!doc.value("clips").isArray()||!doc.value("clips").toArray().isEmpty()||
       cmds.size()!=1||!j.value("guides").toArray().isEmpty()||!j.value("acceptedGuides").toArray().isEmpty())return false;
    const auto proof=ProviderWholeScope::current(db,j,doc);
    const auto spec=ProviderWholeScope::nativeConstraints(db,j,doc);
    const auto observed=spec.value("observedRanges").toObject(),sources=proof.value("sources").toObject();
    const auto command=cmds.first().toObject();const auto parts=command.value("segments").toArray();
    if(proof.value("sourcePolicy")!="current_imported"||!proof.value("available").toBool()||
       observed.isEmpty()||observed.size()!=sources.size()||spec.value("explicitExport").toBool()||
       command.size()!=2||command.value("type")!="assembleVideo"||parts.isEmpty()||parts.size()>120)return false;
    qint64 total=0;
    for(const auto &v:parts){
        const auto p=v.toObject();const auto aid=p.value("assetId").toString();
        const auto start=p.value("inMs").toInteger(-1),n=p.value("durationMs").toInteger(-1);
        if(p.size()!=3||aid.isEmpty()||start<0||n<1||n>2147483647LL||start>2147483647LL-n||
           total>2147483647LL-n||!WholePurpose::covers(observed.value(aid).toArray(),start,start+n))return false;
        const auto src=sources.value(aid).toObject();
        if(src.value("available")!=true||!WholePurpose::covers(src.value("ranges").toArray(),start,start+n))return false;
        bool found=false;
        for(const auto&a:doc.value("assets").toArray()){
            const auto row=a.toObject();if(row.value("id")!=aid)continue;
            if(found||row.value("kind")!="video"||ProviderRebuild::sourceDescriptor(row)!=src)return false;
            found=true;
        }
        if(!found)return false;
        total+=n;
    }
    return true;
}
void Studio::acceptCommands(QJsonObject j, const QJsonObject &reply, bool guiding) {
    if(SelectionIntentProposal::marked(db,j)){failJob(j.value("id").toString(),"只读规划不执行剪辑。");return;}
    if(FiniteTiming::requested(j)){failJob(j.value("id").toString(),"仅接受本机片段授权。");return;}
    if(FiniteArtifact::requested(j)){failJob(j.value("id").toString(),"标签仅接受本机授权。");return;}
    if(malformedLocalProjectAuthority(j)){
        const auto id=j.value("id").toString();
        j["outcomeNotVerified"]=true;j["outcomePartial"]=db.hasRoundEdits(j.value("scope").toString(),id);
        j["wantsExport"]=false;updateJob(j);failJob(id,QStringLiteral("项目授权待核对，未操作。"));return;
    }
    if(j.contains("typedIntentKey")){acceptTypedPlan(j,reply,guiding);return;}
    auto id = j["id"].toString(), s = j["scope"].toString();
    // Re-read durable parent/child authorization at the acceptance edge.
    // Loss of either marker while a provider response is in flight must
    // never convert a Home delegation into direct project authority.
    if(!HomeScope::childCurrent(db,j)){
        j["wantsExport"]=false;updateJob(j);failJob(id,"项目委派范围已变化，未执行剪辑。");return;
    }
    if(DirectionalFreshProof::required(j)){
        j["outcomeNotVerified"]=true;j["outcomePartial"]=db.hasRoundEdits(j.value("projectId").toString(),id);
        j["wantsExport"]=false;updateJob(j);failJob(id,QStringLiteral("原片核对授权已使用，请重新发起。"));return;
    }
    auto old = j["commands"].toArray();
    auto commands = reply["commands"].toArray();
    if(j.contains("singleVisionAtSend")){
        const auto pid=j.value("projectId").toString();
        if(guiding||!old.isEmpty()||j.value("index").toInt(0)!=0||db.hasRoundEdits(pid,id)||
           !singlePictureDraft(db,j,db.get("documents",pid),commands)){
            failJob(id,QStringLiteral("画面方案超出本轮范围，未写入。"));return;
        }
    }
    if(HomeDirectoryBatch::requested(j)){
        j["outcomeNotVerified"]=true;updateJob(j);failJob(id,"目录批量仅接受本机指定操作。");return;
    }
    if(ProviderWholeScope::emptyCreative(j)){
        const auto pid=j.value("projectId").toString();const auto doc=db.get("documents",pid);
        const auto spec=ProviderWholeScope::nativeConstraints(db,j,doc);
        const auto reject=[&](const QString&reason){
            j["wantsExport"]=false;j["outcomeNotVerified"]=true;
            j["outcomePartial"]=db.hasRoundEdits(pid,id);
            // Only one bounded pre-write correction with a generic fixed
            // diagnostic. No raw provider claims or new source access.
            if(!SourceUnderstandingPlanProof::marked(db,j)&&!guiding&&!spec.isEmpty()&&!j.value("outcomePartial").toBool()&&old.isEmpty()&&
               j.value("planValidationAttempts").toInt()==0&&activeJobs.contains(id)){
                j["planValidationAttempts"]=1;j["planFeedback"]=QStringLiteral("仅返回一个主画面编排操作，遵守本轮已授权原片、时长及禁止添加项。");
                j["stage"]="plan";updateJob(j);queueAdvance(id,40);return;
            }
            updateJob(j);failJob(id,reason);
        };
        if(guiding||!activeJobs.contains(id)||db.get("jobs",id).value("providerWholeScopeAtSend")!=j.value("providerWholeScopeAtSend")||
           spec.value("emptyCreativeV2")!=true||(spec.contains("binGeometry")&&reply.value("geometryRawVerified")!=true)||!old.isEmpty()||j.value("index").toInt()!=0||
           db.hasRoundEdits(pid,id)||commands.size()!=1||reply.value("completionCheck").isObject()||
           !reply.value("managerLookups").toArray().isEmpty()||!reply.value("managerRequests").toArray().isEmpty()){
            reject(QStringLiteral("本轮主画面方案待核对，未修改。"));return;
        }
        const auto command=commands.first().toObject();
        if(SourceUnderstandingPlanProof::marked(db,j)&&
           (!sourceUnderstandingPlanLive(j,doc,false)||
            SourceUnderstandingPlanProof::get(this,id)->seal.value("command")!=command)){
            reject("本轮素材规划待核对。");return;
        }
        auto shadow=doc;
        try{
            require(!command.contains("stepId")&&WholePurpose::selectedStyleCommand(spec,command),"本轮只接受一次授权主画面编排");
            if(spec.contains("binGeometry"))shadow=Edit::prepareBinGeometry(doc,command.value("segments").toArray(),spec.value("binGeometry").toObject());
            else {
                const auto label=Edit::applyTimelineAction(shadow,"assembleVideo",command);
                if(label.isEmpty())Edit::apply(shadow,"assembleVideo",command);else Edit::updateFrameRate(shadow);
            }
            require(WholePurpose::emptyCreativeResult(spec,doc,shadow,command),"实际编排超出授权范围");
            WholePurpose::verifyPicture(spec,doc,shadow);
        }catch(const std::exception&e){reject(QString::fromUtf8(e.what()));return;}
        auto executable=command;executable["stepId"]=newId();
        j["commands"]=QJsonArray{executable};j["index"]=0;j["requiresTimelineEdit"]=true;
        j["expectedOutcomeEffects"]=QJsonArray{"timeline"};j["verifiedEditing"]=false;
        j["wantsExport"]=false;j["adviceOnly"]=false;j["autoName"]=false;j["sourceStudy"]=false;
        j["editGuardVersion"]=1;j["stage"]="execute";j["phase"]="准备执行";j["progress"]=.42;
        j.remove("reply");j.remove("planSummary");j.remove("editReview");j.remove("expertReview");j.remove("reviewRevision");
        j.remove("planFeedback");j.remove("outcomeNotVerified");j.remove("outcomePartial");
        if(spec.contains("binGeometry")){
            const auto proof=j.value("providerWholeScopeAtSend").toObject();
            const auto descriptors=BinGeometryProof::descriptors(proof,doc);
            const auto key="geometry/"+id;
            if(!BinGeometryOwner::enabled()||scope()!=pid||current.value("id")!=pid||descriptors.isEmpty()||
               pendingProposalProofs.contains(key)||BinGeometryProof::live(this).contains(id)){
                j["outcomeNotVerified"]=true;updateJob(j);failJob(id,"原片或画布授权待重新核对。");return;
            }
            const auto epoch=epochs.value(id);
            const auto monitor=std::make_shared<ProposalSourceProof::Monitor>();
            pendingProposalProofs.insert(key,monitor);
            j["stage"]="geometry_source_proof";j["phase"]="正在核对原片字节";updateJob(j);
            const auto prepared=db.get("jobs",id);
            const auto initialHash=ScopeEvidence::snapshotHash(doc);
            if(!activeJobs.contains(id)||epochs.value(id)!=epoch||pendingProposalProofs.value(key)!=monitor||
               scope()!=pid||current.value("id")!=pid||prepared.value("stage")!="geometry_source_proof"||
               prepared.value("commands")!=j.value("commands")||ScopeEvidence::snapshotHash(db.get("documents",pid))!=initialHash){
                cancelPendingProposalProof(key);if(activeJobs.contains(id))queueAdvance(id);return;
            }
            auto *watch=new QFutureWatcher<QJsonObject>(this);
            connect(watch,&QFutureWatcherBase::finished,this,[this,watch,id,pid,key,epoch,monitor,prepared,proof,descriptors,initialHash,executable]{
                watch->deleteLater();
                if(pendingProposalProofs.value(key)!=monitor)return;
                pendingProposalProofs.remove(key);
                if(shuttingDown||monitor->cancelled.load()||epochs.value(id)!=epoch||!activeJobs.contains(id))return;
                const auto reject=[&]{
                    BinGeometryProof::live(this).remove(id);
                    if(shuttingDown||epochs.value(id)!=epoch||!activeJobs.contains(id))return;
                    auto live=db.get("jobs",id);if(live.value("status")!="running")return;
                    live["outcomeNotVerified"]=true;live["outcomePartial"]=db.hasRoundEdits(pid,id);live["wantsExport"]=false;
                    const auto saved=live.value("outcomePartial").toBool();
                    updateJob(live);if(activeJobs.contains(id)&&epochs.value(id)==epoch)failJob(id,
                        saved?QStringLiteral("已有画布写入，原片状态待核对。"):QStringLiteral("原片或画布授权已变化，未修改。"));
                };
                try{
                    const auto result=watch->result(),hashed=result.value("proof").toObject();
                    auto live=db.get("jobs",id);const auto actual=db.get("documents",pid);
                    if(live!=prepared||scope()!=pid||current.value("id")!=pid||ScopeEvidence::snapshotHash(actual)!=initialHash||
                       !BinGeometryOwner::enabled()||ProviderWholeScope::nativeConstraints(db,live,actual).isEmpty()||
                       !result.value("ok").toBool()||!BinGeometryProof::matches(descriptors,hashed)||
                       BinGeometryProof::descriptors(proof,actual)!=descriptors){reject();return;}
                    live["stage"]="execute";live["phase"]="准备执行";updateJob(live);
                    live=db.get("jobs",id);
                    if(shuttingDown||epochs.value(id)!=epoch||!activeJobs.contains(id)||scope()!=pid||current.value("id")!=pid||
                       live.value("stage")!="execute"||live.value("status")!="running"||live.value("commands")!=QJsonArray{executable}||
                       live.value("providerWholeScopeAtSend")!=proof||ScopeEvidence::snapshotHash(db.get("documents",pid))!=initialHash){
                        reject();return;
                    }
                    const auto binding=BinGeometryProof::binding(live,actual,executable,epoch,hashed);
                    BinGeometryProof::live(this).insert(id,binding);
                    executeCommand(live,executable);
                    BinGeometryProof::live(this).remove(id);
                }catch(...){try{reject();}catch(...){
                    BinGeometryProof::live(this).remove(id);
                    if(!shuttingDown&&epochs.value(id)==epoch){
                        activeJobs.remove(id);++epochs[id];persisted=false;
                        try{releaseSourceAnalysis(id);}catch(...){}
                        try{failure(QStringLiteral("画布核对状态异常，请重新打开草稿"));}catch(...){}
                    }
                }}
            });
            watch->setFuture(QtConcurrent::run([descriptors,monitor]{
                return ProposalSourceProof::hash(descriptors,monitor,BinGeometryProof::byteBudget,true);
            }));
            return;
        }
        updateJob(j);queueAdvance(id,40);return;
    }

    const bool homeDraftOnly=HomeScope::delegatedEdit(j);
    if(homeDraftOnly){
        if(!HomeScope::childCurrent(db,j)||std::any_of(commands.cbegin(),commands.cend(),[](const QJsonValue&v){
                return v.toObject().value("type")=="export";
            })){
            j["wantsExport"]=false;updateJob(j);failJob(id,"本轮仅授权剪辑草稿，未授权导出。");return;
        }
    }
    if(HomeBatchStyle::requested(j)){
        if(guiding||!HomeScope::childCurrent(db,j)||commands.isEmpty()){
            failJob(id,"批量剪辑方案待核对。");return;
        }
        for(auto v:commands)if(!QStringList{"trim","trimLeft","trimRight","split","move","remove","removeClips","assembleVideo",
            "closeVideoGaps","setTransform","setLook","setFade","setAdjustments","framePicture","subtitle"}.contains(v.toObject().value("type").toString())){
            failJob(id,"批量剪辑包含未授权操作。");return;
        }
    }
    const auto exactBinding=j["scopeAtSend"].toObject();
    if(FiniteSourceFresh::required(j)&&!exactBinding.value("exactLegacyRequired").toBool()){
        j["outcomeNotVerified"]=true;j["wantsExport"]=false;updateJob(j);failJob(id,"原片授权范围待核对。");return;
    }
    if(TurnExecutionContract::inspect(j.value("prompt").toString()).directionalShorten){
        const auto doc=db.get("documents",j.value("projectId").toString());
        const auto cert=j.value("sourceScopeCertificate").toObject();
        const auto candidate=commands.size()==1?commands.first().toObject():QJsonObject{};
        // A commandless pre-write reply follows the existing bounded retry
        // or honest clarification. A concrete reply may be only one trim of
        // the already bound row; the existing native scope compiler below
        // still proves the exact interval and unchanged peer rows.
        if(guiding||!directionalEvidenceCurrent(db,j,doc)||commands.size()>1||
           (!commands.isEmpty()&&(candidate.value("type")!="trim"||candidate.value("clipId")!=cert.value("rowId")))){
            j["outcomeNotVerified"]=true;j["outcomePartial"]=db.hasRoundEdits(doc.value("id").toString(),id);j["wantsExport"]=false;
            updateJob(j);failJob(id,"指定片段或画面观察待核对，未继续修改。");return;
        }
    }
    if(exactBinding["exactLegacyRequired"].toBool()){
        const auto pid=j["projectId"].toString(),stage=j["stage"].toString();
        const auto doc=db.get("documents",pid);
        const auto cmd=exactBinding["exactLegacyPlan"].toObject()["command"].toObject();
        const auto durable=db.get("jobs",id);
        const bool voiceGain=SelectedVoiceGain::marked(j);
        const auto entryEpoch=epochs.value(id);
        const auto canReport=[&]{
            return !voiceGain||(!shuttingDown&&activeJobs.contains(id)&&epochs.value(id)==entryEpoch&&
                                db.get("jobs",id).value("status")=="running");
        };
        if(!canReport())return;
        const bool pendingIndependentGuide=!voiceGain&&GuidanceLifecycle::plainUnwritten(db,durable)&&
            GuidanceLifecycle::originalCurrent(db,durable,doc);
        auto stop=[&](const QString &reason){
            // This exact candidate failed its own native scope/shape
            // checks. A real newer independent guide may now take over.
            if(!canReport())return;
            if(!voiceGain&&finishUnwrittenGuidance(db.get("jobs",id)))return;
            j["outcomeNotVerified"]=true;j["outcomePartial"]=db.hasRoundEdits(pid,id);
            updateJob(j);
            if(canReport())failJob(id,reason);
        };
        // Inspect the raw candidate before any planner repair, fallback or
        // supplementary command could disguise a wrong source edge or cut.
        const bool clear=pid==s&&!pid.isEmpty()&&!guiding&&!j.contains("creativeIntentKey")&&!j.contains("localProjectAtSend")&&
            !j["manager"].toBool()&&!j["batch"].toBool()&&!j["analysisOnly"].toBool()&&!j["wantsExport"].toBool()&&
            !j.value("retryBinding").isObject()&&!j.value("executionFeedback").isObject()&&!j.value("reviewRevision").isObject()&&
            (stage=="prepare"||stage=="plan")&&old.isEmpty()&&j["index"].toInt()==0&&
            j["sourcePaths"].toArray().isEmpty()&&j["attachments"].toArray().isEmpty()&&
            (j["guides"].toArray().isEmpty()||pendingIndependentGuide)&&
            j["handling"].toArray().isEmpty()&&j["acceptedGuides"].toArray().isEmpty();
        // The stronger independently compiled exact plan must not erase
        // raw audio authority diagnostics. Preserve the specific reason
        // before exact candidate equality rejects the whole command set.
        if(clear&&ScopeEvidence::matches(exactBinding,pid,j["messageId"].toString(),j["prompt"].toString(),doc)&&
           LegacyScoped::beforeMatches(exactBinding,doc,j["prompt"].toString())){
            const auto ownerAudio=DerivedAudioAuthority::ownerAuthority(j["prompt"].toString(),editIntent(j));
            for(auto v:commands)if(!DerivedAudioAuthority::commandAllowed(ownerAudio,v.toObject(),doc)){
                const QString reason=QStringLiteral("本轮未授权新增音频或全片混音");
                j["lastValidatedPlanError"]=reason;stop(reason);return;
            }
        }
        if(!clear||(voiceGain&&(!SelectedVoiceGain::current(durable,db.get("chat/"+pid,j.value("messageId").toString()),
                doc,scope(),selection,clipSelection,selectedVoiceGainSelectionLease)||durable.value("scopeAtSend")!=exactBinding))||
            !ScopeEvidence::matches(exactBinding,pid,j["messageId"].toString(),j["prompt"].toString(),doc)||
            !PriorReference::scopedCurrent(db,j,doc)||
            !LegacyScoped::beforeMatches(exactBinding,doc,j["prompt"].toString())||commands.size()!=1||
            !LegacyScoped::candidateMatches(commands.first().toObject(),cmd,doc)){
            stop(QStringLiteral("片段方案与原要求不一致，未修改。"));return;
        }
        auto shadow=doc;
        try{
            const auto label=Edit::applyTimelineAction(shadow,cmd["type"].toString(),cmd);
            if(label.isEmpty())Edit::apply(shadow,cmd["type"].toString(),cmd);else Edit::updateFrameRate(shadow);
        }catch(const std::exception &){stop(QStringLiteral("片段范围无法核实。"));return;}
        const auto afterHash=LegacyScoped::resultHash(doc,shadow,cmd),beforeHash=ScopeEvidence::semanticHash(doc);
        if(afterHash.size()!=64||beforeHash.size()!=64||afterHash==beforeHash){
            stop(QStringLiteral("片段方案影响其他内容，未修改。"));return;
        }
        const auto step=newId();auto executable=cmd;executable["stepId"]=step;
        j["scopeBoundSteps"]=QJsonArray{QJsonObject{{"command",cmd},{"stepId",step},{"exactLegacy",true},
            {"beforeSemanticHash",beforeHash},{"exactResultHash",afterHash}}};
        j["commands"]=QJsonArray{executable};j["index"]=0;j["singleTargetOutcome"]=1;
        j["singleTargetRevision"]=doc["revision"];j["requiresTimelineEdit"]=true;j["wantsExport"]=false;
        j["expectedOutcomeEffects"]=QJsonArray{(cmd["type"]=="split"||cmd["type"]=="move")?"timeline":cmd["type"]=="volume"?"sound":cmd["type"]=="setFade"?"fade":cmd["type"]=="subtitle"?"caption":cmd["type"]=="remove"?"remove":"trim"};
        j["stage"]="execute";j["phase"]=QStringLiteral("准备执行");j["progress"]=0.42;
        j["sourceStudy"]=false;j["sceneNarration"]=false;j["autoName"]=false;j["adviceOnly"]=false;
        j["editGuardVersion"]=1;j["verifiedEditing"]=false; // exact native parity is the completion authority
        j.remove("reply");j.remove("planSummary");j.remove("suggestedProjectName");j.remove("exportPlan");
        QJsonArray deferred;
        if(pendingIndependentGuide){
            deferred=durable.value("guides").toArray();j["guides"]=QJsonArray{};
        }
        if(FiniteSourceFresh::required(j)||(FiniteSourceFresh::enabled()&&FiniteSourceFresh::candidate(exactBinding,doc))){
            const auto fresh=deferred.isEmpty()&&scope()==pid&&activeJobs.contains(id)?
                FiniteSourceFresh::claim(this,db,j,doc,executable):QJsonObject{};
            if(fresh.isEmpty()){
                j["outcomeNotVerified"]=true;j["outcomePartial"]=false;j["wantsExport"]=false;
                updateJob(j);if(canReport())failJob(id,"指定原片核对授权已变化，未执行。");return;
            }
            auto run=std::make_shared<DirectionalFreshRun>();run->binding=fresh;run->nonce=newId();run->epoch=epochs.value(id);run->finite=true;
            if(voiceGain)run->selectedVoiceGainLease=selectedVoiceGainSelectionLease;
            j["finiteSourceFreshBindingHash"]=ScopeEvidence::snapshotHash(fresh);
            cancelDirectionalFreshProof(id);directionalFreshRuns.insert(id,run);
        }
        updateJob(j,deferred);if(canReport())queueAdvance(id,40);return;
    }
    const bool creative=j.contains("creativeIntentKey");
    const auto basis=creative?creativeBasis(j):QJsonObject{};
    // Default/legacy product paths must uphold the same deterministic
    // no-addition constraints from the actual owner text, even when the
    // optional creative isolation pilot is OFF.
    auto frozenConstraints=creative?basis:
        CreativeAuthority::protection(editIntent(j),db.get("documents",j["projectId"].toString()));
    const bool boundWhole=ProviderWholeScope::pending(j);QJsonArray certifiedWholeCommands;
    if(boundWhole){
        const auto actual=db.get("documents",j.value("projectId").toString());
        auto wholeSpec=ProviderWholeScope::nativeConstraints(db,j,actual);
        if(wholeSpec.isEmpty()){failJob(id,"整片要求或实际原片待核对。");return;}
        if(wholeSpec.value("semanticReview").toBool()&&j.value("providerWholeTextReview").toBool()){
            wholeSpec["requireFactSamples"]=true;
            wholeSpec["factSamples"]=ProviderRequest::wholeFactSamples(db,j,wholeSpec.value("observedRanges").toObject());
        }
        if(WholePurpose::measuredToneSlots(wholeSpec)){
            wholeSpec["requireNativeSlotTones"]=true;
            wholeSpec["nativeSlotToneFacts"]=ProviderRequest::wholeNativeSlotTones(db,j,wholeSpec.value("observedRanges").toObject());
        }
        const auto flags=WholePurpose::flags(wholeSpec);
        for(auto it=flags.constBegin();it!=flags.constEnd();++it)frozenConstraints[it.key()]=it.value();
        frozenConstraints["wholePurpose"]=wholeSpec;
        if(wholeSpec.value("noExport").toBool())j["wantsExport"]=false;
    }
    if(creative)for(auto v:j["creativeGuideProtections"].toArray()){
        const auto p=v.toObject()["protection"].toObject();
        for(auto key:{"forbidNewMusic","forbidNewCaption","forbidNewVoice","forbidNewTransition","sourceGainUnchanged"})
            if(p[key].toBool())frozenConstraints[key]=true;
    }
    const auto creativeCommandsAllowed=[&](const QJsonArray&list){
        for(auto v:list){
            const auto cmd=v.toObject();
            if(!CreativeAuthority::allowedCommand(cmd["type"].toString(),basis["exportAllowed"].toBool()&&!j["creativeExportSuppressed"].toBool()))return false;
            if(!cmd["projectId"].toString().isEmpty()&&cmd["projectId"]!=j["projectId"])return false;
            for(auto field:{"path","sourcePath","filePath","directory","outputPath","projectIds"})
                if(!cmd[field].isUndefined()&&!cmd[field].isNull())return false;
        }
        return true;
    };
    if(creative&&(!creativeStillCurrent(j)||!creativeCommandsAllowed(commands))){
        stopCreativeDraft(j,"剪辑方案超出当前项目范围，原草稿未改动。");return;
    }
    if(creative&&basis["studyOnly"].toBool()){
        // The send-time owner speech act and the model's reply disposition
        // are independent. Source understanding grants observation only;
        // even a syntactically valid edit proposal cannot change a question
        // into edit authority. The parser's own raw envelope prevents a
        // sanitized-away action from being reported as a plain answer.
        const auto disposition=reply["readOnlyDisposition"].toString();
        const auto raw=reply["creativeReadRawCommands"];
        const auto providerText=reply["reply"].toString().trimmed();
        const bool ownerRead=(j.value("sourceScopeCertificate").isObject()&&creativeStillCurrent(j))||
            TypedIntent::readOnlyRequest(j["prompt"].toString());
        const bool structuredRaw=raw.isArray();
        const bool pureText=commands.isEmpty()&&
            (structuredRaw?raw.toArray().isEmpty():
                reply["usage"].toObject()["provider"]=="local");
        const bool explicitComplete=containsAny(providerText,{"已经删除","已删除","已修改草稿","已导出","剪辑已完成","已保存修改","已替你剪好"});
        if(ownerRead){
            if(!pureText||providerText.isEmpty()||explicitComplete||
                (j["readEvidenceScope"].isObject()&&reply["readEvidenceRejected"].toBool())){
                stopCreativeDraft(j,"只读请求未执行剪辑。");return;
            }
            j["creativeEvidenceRead"]=true;j["wantsExport"]=false;
            if(j["readEvidenceScope"].isObject()){
                const auto catalog=j["readEvidenceCatalog"].toObject(),scope=j["readEvidenceScope"].toObject();
                const auto current=db.get("documents",j["projectId"].toString());
                const auto ranges=scope["ranges"].toObject();
                QSet<QString> verified;QJsonArray actualReadRefs;
                bool valid=catalog["version"]==1&&catalog["turnId"]==j["messageId"]&&catalog["projectId"]==current["id"]&&
                    catalog["revision"]==current["revision"]&&catalog["scopeHash"]==ScopeEvidence::snapshotHash(scope)&&
                    basis["readEvidenceScope"]==scope;
                for(auto v:catalog["proofs"].toArray()){
                    const auto p=v.toObject(),asset=ReadEvidence::findAsset(current,p["assetId"].toString());
                    const auto aid=p["assetId"].toString();
                    const auto data=db.get(SourceAnalysis::dataSpace,p["ref"].toString());
                    const auto sealed=basis["sourceProof"].toObject().value(aid).toObject();
                    if(verified.contains(aid)||!ranges.contains(aid)||p["sourceRanges"]!=ranges.value(aid)||data.isEmpty()||
                        sealed["sha256"].toString().size()!=64||p["sourceDigest"]!=sealed["sha256"]||p["signature"]!=sealed["signature"]||
                        p["signature"]!=analysisFileSignature(asset["path"].toString())||
                        p["recordHash"]!=ScopeEvidence::snapshotHash(data)){valid=false;break;}
                    verified.insert(aid);
                    actualReadRefs.append(QJsonObject{{"assetId",aid},{"ref",p["ref"]},{"signature",p["signature"]},
                        {"contentId",p["sourceDigest"]},{"sourceRanges",p["sourceRanges"]},{"analysis",data}});
                }
                // Rebuild the actual observation rows from the immutable
                // current source records. A malformed/stale persisted
                // catalog cannot lend a genuine hash to an invented literal.
                valid=valid&&ReadEvidence::catalog(scope,actualReadRefs,current,j["messageId"].toString())==catalog;
                if(!valid||verified.size()!=ranges.size()){
                    completeDialogue(j,"原片证据已变化，请重新核对。",true);return;
                }
                const bool localRead=scope.value("strict").toBool()&&!guiding&&
                    j.value("sourceScopeCertificate").toObject().value("kind")=="read"&&
                    connectionConfig(j.value("connectionId").toString()).value("kind")=="local";
                auto checked=localRead?ReadEvidence::localAnswer(catalog,j.value("prompt").toString()):ReadEvidence::answer(catalog,reply);
                if(reply.contains("editorialSuggestion")){
                    auto selected=reply;const auto finding=selected.take("editorialSuggestion").toObject();
                    if(!EditorialAdvice::enabled()||localRead||guiding||!EditorialAdvice::ownerGoal(j.value("prompt").toString())){
                        stopCreativeDraft(j,"建议范围待核对，原草稿未改动。");return;
                    }
                    checked=EditorialAdvice::renderCandidate(j.value("prompt").toString(),scope,catalog,selected,finding);
                    if(checked.isEmpty()){
                        completeDialogue(j,"建议证据待核对，原草稿未改动。",true);return;
                    }
                }
                // A model response can arrive after a source file was
                // replaced without changing its size/mtime. Rehash only
                // authorized sources on a cancellable worker, then verify
                // public snapshot and current job before publishing text.
                const auto id=j["id"].toString(),key="creative/read/"+id;
                if(pendingProposalProofs.contains(key))return;
                const auto epoch=epochs.value(id);const auto monitor=std::make_shared<ProposalSourceProof::Monitor>();
                pendingProposalProofs.insert(key,monitor);
                j["stage"]="read_evidence_proof";j["phase"]="正在核对证据";updateJob(j);
                auto *watch=new QFutureWatcher<QJsonObject>(this);
                connect(watch,&QFutureWatcherBase::finished,this,[this,watch,monitor,id,key,epoch,basis,checked,localRead]{
                    const auto result=watch->result();watch->deleteLater();
                    const bool owns=pendingProposalProofs.value(key)==monitor;
                    if(owns)pendingProposalProofs.remove(key);
                    if(!owns||monitor->cancelled.load()||epochs.value(id)!=epoch||!activeJobs.contains(id))return;
                    auto job=db.get("jobs",id);
                    if(job["status"]!="running"||job["stage"]!="read_evidence_proof")return;
                    if(!result["ok"].toBool()||creativeBasis(job)!=basis||!creativeStillCurrent(job)||
                        !CreativeAuthority::proofMatches(basis["sourceProof"].toObject(),result["proof"].toObject())){
                        stopCreativeDraft(job,"原片证据已变化，请重新核对。");return;
                    }
                    try{
                        job["readEvidenceHostAnswer"]=true;if(localRead)job["localReadEvidenceAnswer"]=true;job.remove("readEvidenceCatalog");
                        completeDialogue(job,checked["reply"].toString(),checked["needsInput"].toBool());
                    }catch(const std::exception&){
                        stopCreativeDraft(db.get("jobs",id),"证据答复未保存，请重新核对。");
                    }
                });
                const auto descriptors=basis["sourceDescriptors"].toObject();
                watch->setFuture(QtConcurrent::run([descriptors,monitor]{
                    return ProposalSourceProof::hash(descriptors,monitor,CreativeAuthority::sourceHashBudget);
                }));
                return;
            }
            if(TypedIntent::readNeedsVisualText(j["prompt"].toString())){
                // Old/incomplete jobs cannot manufacture a high-confidence
                // answer simply by omitting the host-owned evidence record.
                if(!j["visualTextGuardedAnswer"].isObject()){
                    completeDialogue(j,QStringLiteral("未能可靠识别画面文字。请核对清晰截图。"),true);return;
                }
                const auto guarded=j["visualTextGuardedAnswer"].toObject();
                if(!guarded["reply"].toString().isEmpty()){
                    completeDialogue(j,guarded["reply"].toString(),guarded["needsInput"].toBool());return;
                }
            }
            const bool asks=disposition=="clarify"||(disposition.isEmpty()&&
                containsAny(providerText,{"？","?"})&&containsAny(providerText,{"请确认","请问","请选择","需要确认","请提供"}));
            completeDialogue(j,providerText,asks);return;
        }
        if(disposition=="clarify"&&pureText&&!providerText.isEmpty()&&!explicitComplete){
            j["creativeEvidenceRead"]=true;j["wantsExport"]=false;
            completeDialogue(j,providerText,true);return;
        }
        if(disposition=="answer"&&!pureText){
            stopCreativeDraft(j,"只读答复包含编辑操作，草稿未修改。");return;
        }
        if(disposition!="answer"&&offerCreativeBoundedPreview(j,basis,commands))return;
        // Source understanding is read-only. No raw or derived command may
        // turn a broad, unbound suggestion into automatic edit authority.
        QStringList ideas;
        for(auto v:commands){const auto label=commandLabel(v.toObject());if(!label.isEmpty()&&!ideas.contains(label))ideas.append(label);if(ideas.size()==5)break;}
        const auto summary=ManagerContext::safeText(reply["planSummary"].toString(reply["reply"].toString()),300);
        j["creativeStudyProposal"]=QJsonObject{{"summary",summary},{"operations",QJsonArray::fromStringList(ideas)}};
        j["wantsExport"]=false;j["reply"]="草稿未修改，待确认整体剪辑范围。";
        completeDialogue(j,QStringLiteral("素材已分析。")+summary.left(90)+
            (ideas.isEmpty()?QString():QStringLiteral(" 建议：")+ideas.join("、")+QStringLiteral("。"))+
            QStringLiteral(" 请确认整片重剪还是只调整指定片段？"),true);return;
    }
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
    const bool advice = j["adviceOnly"].toBool();
    // A project recycle question must not teach the user to delete a timeline clip.
    QString projectHelp;
    if (advice && localProvider && connectionConfig(j["connectionId"].toString())["kind"]=="local" && !guiding) {
        static const QRegularExpression askProject(QStringLiteral(
            "^(?:请问)?(?:怎么|如何)(.+?)[?？。]*$"));
        const auto m=askProject.match(j["prompt"].toString().trimmed());
        if (m.hasMatch()) {
            const auto object=LocalProjectIntent::parse(m.captured(1));
            if (object.matched) projectHelp=object.trash ? QStringLiteral("在项目列表打开该项目的菜单，选「移到最近删除」。") :
                QStringLiteral("在「最近删除」中打开项目菜单，选「恢复项目」。");
        }
    }
    if (!advice && !j["manager"].toBool() && !j["projectId"].toString().isEmpty() &&
        !j["manualTechnical"].toBool() && !j["requiresTimelineEdit"].toBool() &&
        std::any_of(commands.cbegin(), commands.cend(), [](const auto &entry) {
            const auto type = entry.toObject()["type"].toString();
            return type == "remove" || type == "removeClips";
        })) {
        failJob(id, QStringLiteral("删除意图不明确，已拦截删除"));
        return;
    }
    if (advice && std::any_of(commands.cbegin(), commands.cend(), [&](const auto &entry) {
        const auto type = entry.toObject()["type"].toString();
        return !EditRequest::observation(type) && !(j["exportOnlyIntent"].toBool() && type == "export");
    })) {
        // Never run an inferred edit (or an export) in response to a how-to.
        // Do not repeat a local deterministic reply or display a false "done".
        if (localProvider && containsAny(editIntent(j), {"删除", "删掉", "移除"}) &&
            containsAny(editIntent(j), {"怎么", "如何", "步骤", "教程"})) {
            auto explanation = reply;
            explanation["commands"] = QJsonArray{};
            explanation["reply"] = projectHelp.isEmpty() ? QStringLiteral("在时间线上选中目标片段，按 Delete 或退格键。草稿未改动。") : projectHelp;
            explanation.remove("planSummary");
            explanation.remove("targetResolution");
            acceptCommands(j, explanation, guiding);
        } else if (localProvider || j["adviceCorrection"].toBool()) {
            failJob(id, QStringLiteral("仅咨询，已拦截修改指令"));
        } else {
            j["adviceCorrection"] = true;
            j["planFeedback"] = QStringLiteral("仅回答用户的问题，不要操作、导出或声称已修改。");
            updateJob(j);
            queueAdvance(id, 30);
        }
        return;
    }
    const bool localManagement=j.contains("localProjectCommand");
    if (localManagement) {
        const auto expected=j["localProjectCommand"].toObject();
        auto received=commands.size()==1 ? commands.first().toObject() : QJsonObject{};
        // Project context expansion materializes three missing optional fields as null.
        for (const auto *field : {"clipIds","replaceVoiceClipIds","sourceVoice"})
            if (received.value(field).isNull()) received.remove(field);
        if (!localProvider || connectionConfig(j["connectionId"].toString())["kind"]!="local" ||
            !localProjectStillAuthorized(db,j,scope()) || workerCommandCount!=1 || received!=expected ||
            reply.contains("targetResolution") || recovering || resumingAfterEdit || guiding ||
            j["reviewRevision"].isObject() || j["checkingCompletion"].toBool()) {
            failJob(id,QStringLiteral("项目目标未确认或已变化，未操作。"));
            return;
        }
        j["requiresTimelineEdit"]=false;
        j["wantsExport"]=false;
    }
    const auto targetDecision=reply["targetResolution"].toObject();
    const bool terminalTarget = !targetDecision.isEmpty() && j["targetPilotEligible"].toBool() &&
        localProvider && connectionConfig(j["connectionId"].toString())["kind"]=="local" &&
        !recovering && !resumingAfterEdit && !guiding && !j["reviewRevision"].isObject() && !j["manager"].toBool();
    QString targetReply;
    // A precise existing-object edit that missed the typed grammar must
    // not fall through to a model/local helper's guessed replacement,
    // e.g. appending a new subtitle instead of editing the existing row.
    // This scope check *reduces* authority; it does not generate commands.
    ScopeEvidence::Request scoped;
    QJsonObject scopedSnapshot;
    QString scopedPrompt;
    const auto scopePid=j["projectId"].toString();
    QSet<QString> scopedTargets,scopedProtected;
    QList<ScopeEvidence::LegacyAllowance> scopedAllowances;
    const bool selectedStyleTurn=SelectedStyleComposition::requested(j);
    if(!selectedStyleTurn&&!creative&&!localManagement&&!j.contains("localProjectAtSend")&&!j["manager"].toBool()&&!j["manualTechnical"].toBool()&&!j["analysisOnly"].toBool()&&
        !j["nameFromContent"].toBool()&&!j["exportOnlyIntent"].toBool()&&j["exportSliceCount"].toInt()<2&&!scopePid.isEmpty()){
        QString scopeText=j["prompt"].toString();
        const auto guides=guiding?j["handling"].toArray():j["acceptedGuides"].toArray();
        if(!guides.isEmpty())scopeText=guides.last().toObject()["text"].toString();
        scoped=ScopeEvidence::inspect(scopeText,true);
        if(scoped.scoped){
            scopedSnapshot=db.get("documents",scopePid);scopedPrompt=scopeText;
            scoped=ScopeEvidence::inspect(scopeText,!scopedSnapshot["clips"].toArray().isEmpty());
            scopedTargets=ScopeEvidence::targets(scopedSnapshot,scoped,false);
            scopedProtected=ScopeEvidence::targets(scopedSnapshot,scoped,true);
            const auto reference=j["scopeAtSend"].toObject()["referenceTarget"].toString();
            if(scopedTargets.isEmpty()&&!reference.isEmpty()&&(scoped.historical||scoped.currentObject))
                scopedTargets.insert(reference);
            scopedAllowances=ScopeEvidence::legacyAllowances(scopedSnapshot,scopedPrompt,reference);
        }
    }
    auto scopeStop=[&](const QString&why){
        bool saved=false;
        for(auto v:j["commands"].toArray()){
            const auto command=v.toObject();const auto sid=command["stepId"].toString();
            if(!sid.isEmpty()&&EditPlan::timelineCommand(command["type"].toString())&&
                db.applied("delta/"+scopePid+"/"+id+"/"+sid))saved=true;
        }
        j["outcomeNotVerified"]=true;j["outcomePartial"]=saved;
        j["reply"]=saved?QStringLiteral("此前修改已保存，本轮未修改。"):QStringLiteral("现有片段待核对，未修改。");
        updateJob(j);failJob(id,why);
    };
    if(selectedStyleTurn){
        // The protected peer hold clauses are not an independent single-row
        // write. Only the selected-style native proof owns this route.
        const auto actual=db.get("documents",scopePid);
        const auto proof=SelectedStyleComposition::current(db,j,actual);
        if(proof.isEmpty()||!SelectedStyleComposition::recordsCurrent(db,j,proof)){
            scopeStop(QStringLiteral("所选风格或主画面已变化，未修改。"));return;
        }
    }
    const auto mutating=[&](const QJsonArray&list){
        return std::any_of(list.cbegin(),list.cend(),[&](const auto &v){
            const auto type=v.toObject()["type"].toString();
            return !EditRequest::observation(type)&&type!="export";
        });
    };
    if(scoped.scoped&&!scoped.explicitNew){
        const auto reference=j["scopeAtSend"].toObject()["referenceTarget"].toString();
        if(scoped.historical&&scoped.action&&!advice&&
            (reference.isEmpty()||(!scopedTargets.isEmpty()&&!scopedTargets.contains(reference)))){
            scopeStop(QStringLiteral("上轮片段未核实，未修改。"));return;
        }
        if((scoped.action||mutating(commands))&&!advice&&
            !ScopeEvidence::matches(j["scopeAtSend"].toObject(),scopePid,j["messageId"].toString(),scopedPrompt,scopedSnapshot)){
            scopeStop(QStringLiteral("原目标或草稿已变化，未修改。"));return;
        }
        // The exact scoped planner guard intentionally rejects commandless
        // writes. Preserve a genuine missing property question only before
        // this zero-write refusal, with independent current owner evidence
        // and no earlier plan rejection/step. Never bypass scope validation.
        if(!terminalTarget&&!advice&&!guiding&&!recovering&&!resumingAfterEdit&&old.isEmpty()&&commands.isEmpty()&&
           workerCommandCount==0&&reply.value("commands").isArray()&&reply.value("commands").toArray().isEmpty()&&
           j.value("scope")==scopePid&&!j.value("reviewRevision").isObject()&&!j.value("checkingCompletion").toBool()&&
           !j.value("planFeedback").isString()&&j.value("planValidationAttempts").toInt()==0&&
           !j.value("retryBinding").isObject()&&j.value("guides").toArray().isEmpty()&&j.value("acceptedGuides").toArray().isEmpty()&&
           reply.value("usage").toObject().value("remoteRequests")==QJsonValue(1)&&
           ownerMissingPropertyInput(db,j,reply.value("reply").toString().trimmed())){
            completeDialogue(j,reply.value("reply").toString().trimmed(),true);return;
        }
        if(!terminalTarget&&((scoped.requiresBound&&scopedAllowances.isEmpty()&&(scoped.action||mutating(commands)))||
            (scoped.readOnly&&mutating(commands))||(scoped.action&&commands.isEmpty()&&scopedAllowances.isEmpty()))){
            scopeStop(QStringLiteral("请明确现有片段的修改范围。"));return;
        }
        if(terminalTarget&&targetDecision["code"]!=1&&scoped.action){
            scopeStop(QStringLiteral("未核实目标片段，未修改。"));return;
        }
        if(terminalTarget&&targetDecision["code"]==1&&!scoped.mentions.isEmpty()){
            const auto target=targetDecision["clipId"].toString();
            const auto type=commands.isEmpty()?QString():commands.first().toObject()["type"].toString();
            bool operationMatches=true;
            for(const auto &family:scoped.effects)operationMatches&=EditOutcome::satisfies(family,type);
            if(scopedTargets.size()!=1||!scopedTargets.contains(target)||scopedProtected.contains(target)||!operationMatches){
                scopeStop(QStringLiteral("片段目标与原要求不一致。"));return;
            }
        }
    }
    if (terminalTarget) {
        // The local resolver selected one object; do not append suggestions or derive a second operation.
        const auto code=targetDecision["code"].toInt();
        const auto expected=targetDecision["clipId"].toString();
        const auto cmd=commands.isEmpty() ? QJsonObject{} : commands.first().toObject();
        static const QSet<QString> singleOps{"remove","trim","split","move","volume","setFade","setAudioFade","setTransform"};
        if (targetDecision["version"].toInt()!=1 || code<1 || code>8 ||
            (code==1 ? commands.size()!=1 || expected.isEmpty() || cmd["clipId"]!=expected ||
                !singleOps.contains(cmd["type"].toString()) : !commands.isEmpty())) {
            failJob(id,"片段方案无效，未修改。");
            return;
        }
        // Persist the terminal outcome before any subsequent validation can fail.
        // failJob must not repair, auto-title or claim a write for this single-target plan.
        j["singleTargetOutcome"]=code;
        updateJob(j);
        if (code!=1 && code!=6) {
            failJob(id,reply["reply"].toString("请指定目标片段。"));
            return;
        }
        if (code==6) {
            const auto q=j["prompt"].toString();
            if (containsAny(q,{"怎么","如何","能否","可以","？","?"}) && !containsAny(q,{"不要","不用","先别","不能"})) {
                if (containsAny(q,{"删除","移除"}) && !containsAny(q,{"秒","原声","声音","字幕内容"}))
                    targetReply="选中目标片段，按 Delete 或退格键。可撤销。";
                else if (containsAny(q,{"切开","分割"}))
                    targetReply="把播放头移到切点，再点「分割」。";
                else if (containsAny(q,{"剪成","保留","裁成","截取"}))
                    targetReply="拖动时间线片段两端，可调整保留范围。";
                else if (containsAny(q,{"音量","静音"}))
                    targetReply="选中有声片段，在音频属性里调整音量。";
            }
        }
        if (!commands.isEmpty()) {
            try {
                const auto doc=db.get("documents",j["projectId"].toString());
                require(j["targetSnapshotRevision"].isDouble() && doc["revision"]==j["targetSnapshotRevision"],"时间线已变更，未修改。");
                j["singleTargetRevision"]=j.value("targetSnapshotRevision");
                const auto prepared=EditPlan::prepare(doc,commands,QString(),false,j["playheadMs"].toInteger(),false,false);
                require(prepared==commands,"片段方案已变化，未修改。");
                // Even a simple instruction not caught by the broad classifier must
                // prove its one selected edit was actually saved before completion.
                j["requiresTimelineEdit"]=true;
            } catch (const std::exception &e) {
                failJob(id,QString::fromUtf8(e.what())); return;
            }
        }
        j["wantsExport"]=false;
    }
    if (!localManagement && !terminalTarget && localProvider && !resumingAfterEdit && !advice) {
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
            int actualAdded=0;
            for(const auto&value:sounds){
                const auto c=value.toObject();
                if(frozenConstraints["forbidNewMusic"].toBool()&&c["type"]=="addLibraryAudio"&&c["kind"]=="music")continue;
                if((frozenConstraints["sourceGainUnchanged"].toBool()||frozenConstraints["sourceSignalUnchanged"].toBool())&&c["type"]=="autoMixAudio")continue;
                commands.append(value);++actualAdded;
            }
            plannedLibraryAudio=actualAdded>0;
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
        const auto proposed = j.contains("singleVisionAtSend")?command.value("name").toString().trimmed():command["name"].toString().trimmed();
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
    const bool needsFilm = (j["sourceStudy"].toBool()||boundWhole) && !guiding && !resumingAfterEdit && !recovering && !j["reviewRevision"].isObject();
    const bool terminalOnlyEdit=terminalOnlyOwnerEdit(db,j);
    const bool certifiedCommandlessEdit=commands.isEmpty()&&!guiding&&!resumingAfterEdit&&!recovering&&!j["reviewRevision"].isObject()&&
       !j["manager"].toBool()&&!j["batch"].toBool()&&j["scope"]!="home"&&
       (TurnExecutionContract::presentEdit(j.value("turnExecutionContract").toObject())||terminalOnlyEdit)&&
       !j["exportOnlyIntent"].toBool()&&j["exportSliceCount"].toInt()<2&&!j["analysisOnly"].toBool()&&!j["nameFromContent"].toBool()&&
       // Do not read either optional authority through a mutable QJsonValueRef.
       // A commandless ordinary edit must not persist phantom null project keys
       // that would bypass scoped plan compilation on its bounded replan.
       !j.contains("localProjectAtSend")&&!j.contains("localProjectCommand")&&!j["manualTechnical"].toBool();
    if(certifiedCommandlessEdit){
        const auto disposition=reply.value("readOnlyDisposition").toString();
        const auto text=message.trimmed();
        // A genuine input request can be shown verbatim only if the
        // whole returned text is a bounded question/imperative to clarify;
        // do not trust a provider's self-declared disposition or echo a
        // purported result bundled with a question.
        static const QRegularExpression requestHead(QStringLiteral(
            R"rx(^(?:请(?:你|您)?(?:确认|问|选择|指定|提供|说明|告诉我)|需要(?:你|您)?(?:确认|提供|指定)|(?:你|您)?(?:想|希望|要)?(?:调整|修改|剪短|删除|设置|使用|选择|添加)?(?:哪(?:一)?(?:个|段|条|首|种)|多少|多长)|(?:please\s+)?(?:specify|choose|confirm|provide|which\s+(?:clip|shot|track|title)|what\s+(?:duration|title|value))))rx"),
            QRegularExpression::CaseInsensitiveOption);
        static const QRegularExpression completionClaim(QStringLiteral(
            R"((?:已经|已然|已|成功|完成|搞定|好了|done|finished|completed|saved|exported|generated))"),
            QRegularExpression::CaseInsensitiveOption);
        static const QRegularExpression inputSubject(QStringLiteral(
            R"((?:哪|多少|多长|是否|吗|还是|范围|目标|片段|镜头|视频|音轨|字幕|标题|名称|时长|秒|音量|数值|风格|样片|文件|素材|颜色|位置|内容|文案|文本|音乐|旁白|which|what|clip|track|duration|title|value|input|style|file|source))"),
            QRegularExpression::CaseInsensitiveOption);
        static const QRegularExpression sentenceBoundary(QStringLiteral("[。；;！!？?\n\r].+"));
        // Fail closed rather than invoking a malformed pattern.
        const bool patternsValid=requestHead.isValid()&&completionClaim.isValid()&&inputSubject.isValid()&&sentenceBoundary.isValid();
        const bool oneRequest=patternsValid&&!text.isEmpty()&&text.size()<=200&&
            !text.contains(sentenceBoundary) &&
            requestHead.match(text).hasMatch()&&inputSubject.match(text).hasMatch()&&!completionClaim.match(text).hasMatch();
        const bool singleInput=oneRequest&&(disposition=="clarify"||text.startsWith("请")||text.startsWith("需要")||
            text.endsWith("？")||text.endsWith("?"));
        // A broad current edit can leave more than one independent owner
        // slot unresolved. Admit multiple questions only when the host's
        // own current-turn/document evidence leaves those distinct slots
        // missing. A planner's question, by itself, never reopens an
        // independently bound exact target or supplies write authority.
        const auto multipleInput=[&]{
            if(!patternsValid||text.isEmpty()||text.size()>200||completionClaim.match(text).hasMatch())return false;
            const auto currentDoc=db.get("documents",j.value("projectId").toString());
            const auto ownerPrompt=j.value("prompt").toString();
            const auto ownerSpeech=TurnExecutionContract::inspect(ownerPrompt);
            if(ownerSpeech.kind!=TurnExecutionContract::Kind::Edit||currentDoc.value("id")!=j.value("scope"))return false;
            const auto ownerRow=db.get("chat/"+j.value("scope").toString(),j.value("messageId").toString());
            const auto certificate=j.value("turnExecutionContract").toObject();
            if(!TurnExecutionContract::identity(certificate,j,ownerRow)||!TurnExecutionContract::documentCurrent(certificate,currentDoc)||
               db.hasRoundEdits(j.value("scope").toString(),id))return false;
            const bool material=!currentDoc.value("clips").toArray().isEmpty();
            const auto ownScope=ScopeEvidence::inspect(ownerPrompt,material);
            const auto effects=EditOutcome::expected(ownerSpeech.currentActions,material);
            const auto targets=ScopeEvidence::targets(currentDoc,ownScope,false);
            const auto binding=j.value("scopeAtSend").toObject();
            if(binding.value("exactLegacyPlan").isObject())return false;
            const auto prior=binding.value("referenceTarget").toString();
            const bool targetMissing=targets.isEmpty()&&(prior.isEmpty()||ScopeEvidence::referenceRow(currentDoc,prior).isEmpty());
            const bool operationMissing=effects.isEmpty()||effects==QSet<QString>{"timeline"};
            static const QRegularExpression givenValue(QStringLiteral(
                R"rx((?:[0-9０-９]+(?:[.．][0-9０-９]+)?|[零〇一二两三四五六七八九十百半]+)(?:毫秒|秒|分钟|帧|%|％|倍|个百分点)|一半|减半|半段|[「『“"].+?[」』”"])rx"));
            const bool parameterMissing=givenValue.isValid()&&!givenValue.match(ownerPrompt).hasMatch();
            // Slot interrogatives, not merely an editing noun anywhere in
            // model prose. Each bounded sentence must be a question under
            // the same independent speech-act classifier, and must ask
            // exactly one missing slot. Repeated/contradictory questions
            // or a declarative sentence cannot pass as clarification.
            static const QRegularExpression targetQuestion(QStringLiteral(
                R"rx((?:哪(?:一)?(?:个|段|条|首|行|些|部分)?|什么|哪些)(?:的)?(?:片段|镜头|视频|画面|字幕|音轨|素材|部分|位置|内容|对象|目标)|(?:哪个|哪段|哪条|哪一段|哪一个)(?:[？?]|呢[？?])$|(?:which|what)\s+(?:(?:specific|exact)\s+)?(?:clip|shot|track|video|caption|source|part|target|section))rx"),
                QRegularExpression::CaseInsensitiveOption);
            static const QRegularExpression operationQuestion(QStringLiteral(
                R"rx((?:怎么|如何|怎样|什么样的|哪种|哪些|哪方面的?)(?:具体|进行|做|来)?(?:修改|改动|调整|编辑|处理|剪辑|剪|改|调|操作)|(?:做|进行|想要|希望|需要|要)?什么(?:样的)?(?:修改|改动|调整|编辑|处理|剪辑|操作)|(?:做|改|剪|处理)什么[呢吗]?[？?]$|(?:剪|改|调整|处理)(?:成|到)(?:什么样(?:子|的(?:效果|风格))?|怎样|如何)|(?:what|which)\s+(?:(?:specific|exact)\s+)?(?:change|edit|operation|adjustment)|how\s+(?:would\s+you\s+like\s+to\s+|should\s+i\s+|to\s+)?(?:edit|change|adjust|trim))rx"),
                QRegularExpression::CaseInsensitiveOption);
            static const QRegularExpression parameterQuestion(QStringLiteral(
                R"rx(多少|多长|几(?:秒|毫秒|分钟|帧|成|倍)|(?:什么|哪个)(?:具体)?(?:数值|时长|音量|比例|速度|参数)|(?:how\s+(?:long|much|many)|(?:what|which)\s+(?:duration|value|amount|volume|speed|parameter)))rx"),
                QRegularExpression::CaseInsensitiveOption);
            if(!targetQuestion.isValid()||!operationQuestion.isValid()||!parameterQuestion.isValid())return false;
            const auto clauses=ClauseCertificate::classify(text);
            if(!clauses.complete||clauses.spans.size()<2||clauses.spans.size()>3)return false;
            QSet<QString> asked;qsizetype cursor=0;
            for(const auto&span:clauses.spans){
                if(span.act!=ClauseCertificate::Act::QueryNow||span.start<cursor||
                   !text.mid(cursor,span.start-cursor).trimmed().isEmpty())return false;
                const auto pos=span.start+span.length;
                // No comma-joined assertion, rhetorical exclamation or
                // implicit provider disposition: each sentence independently
                // ends in a literal question mark.
                qsizetype end=pos;while(end<text.size()&&text.at(end).isSpace())++end;
                if(end>=text.size()||(text.at(end)!=u'？'&&text.at(end)!=u'?'))return false;
                cursor=end+1;
                const auto clause=ClauseCertificate::masked(text,span).trimmed()+text.at(end);
                if(clause.size()>100||completionClaim.match(clause).hasMatch())return false;
                QStringList questionSlots;
                if(targetQuestion.match(clause).hasMatch())questionSlots.append("target");
                if(operationQuestion.match(clause).hasMatch())questionSlots.append("operation");
                if(parameterQuestion.match(clause).hasMatch())questionSlots.append("parameter");
                if(questionSlots.size()!=1||asked.contains(questionSlots.first()))return false;
                const auto slot=questionSlots.first();
                if((slot=="target"&&!targetMissing)||(slot=="operation"&&!operationMissing)||
                    (slot=="parameter"&&!parameterMissing))return false;
                asked.insert(slot);
            }
            return text.mid(cursor).trimmed().isEmpty()&&asked.size()==clauses.spans.size()&&asked.size()>=2;
        };
        const bool rawCommandless=workerCommandCount==0&&reply.value("commands").isArray()&&reply.value("commands").toArray().isEmpty();
        // A fresh owner retry carries the prior job's validated feedback
        // as context. That is NOT a failed candidate in the new owner's
        // round. The exception is only a durably bound, unchanged,
        // selected-whole retry before any new validation attempt/write.
        const auto retry=j.value("retryBinding").toObject();
        const auto retryFeedback=retry.value("feedback").toString();
        bool cleanFirstRemote=reply.value("usage").toObject().value("remoteRequests")==QJsonValue(1);
        const auto checks=reply.value("planChecks").toArray();
        cleanFirstRemote&=checks.size()<=1;
        for(auto v:checks){
            const auto check=v.toObject();
            cleanFirstRemote&=!check.value("retry").toBool()&&check.value("reason").toString().isEmpty()&&
                (!check.value("rawCommandCount").isDouble()||check.value("rawCommandCount").toInt(-1)==0);
        }
        const bool freshWholeRetry=rawCommandless&&cleanFirstRemote&&ProviderWholeScope::selectedVisual(j)&&
            !retryFeedback.isEmpty()&&j.value("planFeedback")==retry.value("feedback")&&
            j.value("planValidationAttempts").isDouble()&&j.value("planValidationAttempts").toInt(-1)==0&&
            j.value("repairCount").toInt()==0&&!j.value("lastValidatedPlanError").isString()&&
            !j.value("transitionCorrectionRequested").toBool()&&!j.value("savedTimelineEdit").toBool()&&
            old.isEmpty()&&j.value("index").toInt()==0&&j.value("verifiedSteps").toArray().isEmpty()&&
            reply.value("managerLookups").toArray().isEmpty()&&reply.value("completionCheck").toObject().isEmpty()&&
            !db.hasRoundEdits(j.value("projectId").toString(),id)&&db.get("wholeStyleRounds",id).isEmpty()&&
            RetryBinding::valid(db,j)&&!ProviderWholeScope::current(db,j,db.get("documents",j.value("projectId").toString())).isEmpty();
        // A whole-film planner may ask which current visual subject or
        // theme should drive selection. Only one complete present question
        // with a current-film object and a bounded interrogative slot is
        // admitted; no arbitrary prose, result claims or external source.
        static const QRegularExpression wholeThemeQuestion(QStringLiteral(
            R"rx(^(?:你|您)?(?:想|希望|更希望|倾向于)\s*(?:让|把)?(?:这(?:条|部|个|段|批)|当前|本)(?:素材|原片|视频|短片|影片|成片|作品)\s*(?:突出|侧重|围绕|强调|展现|展示|表现)\s*(?:哪(?:一)?(?:个|种|类|些)|什么)(?:(?:画面|视频|叙事|故事|内容|视觉)?(?:主题|重点|主体|内容|场景|方向)|(?:画面|镜头|情节|人物))\s*[？?]$)rx"));
        const auto question=ClauseCertificate::classify(text);
        const bool wholeThemeInput=freshWholeRetry&&patternsValid&&text.size()<=100&&
            wholeThemeQuestion.isValid()&&wholeThemeQuestion.match(text).hasMatch()&&
            !completionClaim.match(text).hasMatch()&&question.complete&&question.spans.size()==1&&
            question.spans.first().act==ClauseCertificate::Act::QueryNow;
        const bool actualInput=rawCommandless&&!terminalOnlyEdit&&(singleInput||multipleInput()||wholeThemeInput);
        // An empty correction after a rejected command in this same
        // owner round is still not a new ambiguity. Preserve diagnostics.
        const bool priorRejection=(j.value("planFeedback").isString()&&!freshWholeRetry)||
            j.value("planValidationAttempts").toInt()>0;
        if(!priorRejection&&actualInput){
            completeDialogue(j,text,true);return;
        }
        // Distinguish an unsupported *focused* request from a broad edit
        // that actually needs a candidate plan. A commandless generic
        // answer is neither evidence of completion nor a new clarification.
        // Only the original owner and the unchanged, send-time snapshot may
        // establish one unique existing target. Absence of a recognized
        // executable effect grants no write authority, and does not prove
        // that this effect is unavailable in every possible workflow.
        const auto unsupportedFocused=[&]{
            if(!rawCommandless||priorRejection||actualInput||!patternsValid||
               completionClaim.match(text).hasMatch()||j.value("repairCount").toInt()>0||
               j.value("lastValidatedPlanError").isString()||!old.isEmpty()||
               j.value("savedTimelineEdit").toBool()||!j.value("scopeBoundSteps").toArray().isEmpty()||
               j.value("timelineRebuildTarget").isString()||j.contains("creativeIntentKey")||
               j.value("providerWholeScopeAtSend").isObject()||j.value("retryBinding").isObject()||
               !j.value("guides").toArray().isEmpty()||!j.value("handling").toArray().isEmpty()||
               reply.value("usage").toObject().value("remoteRequests")!=QJsonValue(1))return false;
            // A helper-side corrected response is not the original raw reply.
            // Windows retains check records; the remote request count also
            // detects Swift's validation re-POST without exposed diagnostics.
            const auto checks=reply.value("planChecks").toArray();
            if(checks.size()>1)return false;
            for(auto v:checks)if(v.toObject().value("retry").toBool()||
               !v.toObject().value("reason").toString().isEmpty())return false;
            const auto pid=j.value("projectId").toString();
            if(pid.isEmpty()||pid!=s)return false;
            const auto currentDoc=db.get("documents",pid);
            const auto ownerPrompt=j.value("prompt").toString();
            const auto ownerSpeech=TurnExecutionContract::inspect(ownerPrompt);
            const auto ownerRow=db.get("chat/"+s,j.value("messageId").toString());
            const auto certificate=j.value("turnExecutionContract").toObject();
            const auto binding=j.value("scopeAtSend").toObject();
            if(ownerSpeech.kind!=TurnExecutionContract::Kind::Edit||ownerSpeech.currentActions.trimmed().isEmpty()||
               !TurnExecutionContract::identity(certificate,j,ownerRow)||
               !TurnExecutionContract::documentCurrent(certificate,currentDoc)||
               ownerRow.value("scopeAtSend")!=binding||
               !ScopeEvidence::matches(binding,pid,j.value("messageId").toString(),ownerPrompt,currentDoc)||
               binding.value("exactLegacyRequired").toBool()||binding.value("exactLegacyPlan").isObject()||
               binding.value("ownerLocatorRefusal").toBool()||binding.value("referenceTarget").isString()||
               db.hasRoundEdits(pid,id))return false;
            const bool material=!currentDoc.value("clips").toArray().isEmpty();
            const auto request=ScopeEvidence::inspect(ownerPrompt,material);
            if(!material||!request.scoped||request.action||request.readOnly||request.explicitNew||
               request.historical||request.currentObject||request.mentions.size()!=1||
               request.mentions.first().protectedTarget||!request.effects.isEmpty()||
               !EditOutcome::expected(ownerSpeech.currentActions,material).isEmpty()||
               !LegacyScoped::compile(currentDoc,ownerPrompt).isEmpty())return false;
            const auto target=ScopeEvidence::resolve(currentDoc,request.mentions.first());
            return !target.isEmpty()&&!ScopeEvidence::referenceRow(currentDoc,target).isEmpty();
        };
        if(terminalOnlyEdit&&rawCommandless&&!priorRejection&&!actualInput){
            j.remove("outcomeVerified");j["outcomeNotVerified"]=true;
            j["outcomePartial"]=db.hasRoundEdits(j.value("projectId").toString(),id);j["wantsExport"]=false;
            j["reply"]=j["outcomePartial"].toBool()?QStringLiteral("已有保存，结果待核对。"):QStringLiteral("未找到可执行操作，草稿未修改。");
            updateJob(j);failJob(id,j.value("reply").toString());return;
        }
        if(unsupportedFocused()){
            j["outcomeNotVerified"]=true;j["outcomePartial"]=false;j["wantsExport"]=false;
            j["reply"]=QStringLiteral("未找到可执行的指定片段操作，草稿未修改。");
            updateJob(j);failJob(id,j["reply"].toString());return;
        }
        if(advice){
            failJob(id,QStringLiteral("未返回可执行的剪辑指令，草稿未改动。"));return;
        }
        // A certified present edit still needs an actual plan even if the
        // older style/intent heuristic did not recognize its action.
        j["requiresTimelineEdit"]=true;
    }
    const bool needsTimelineEdit = j["requiresTimelineEdit"].toBool() && !guiding &&
        !resumingAfterEdit && !recovering && !j["reviewRevision"].isObject();
    const bool asksForTarget=!certifiedCommandlessEdit&&commands.isEmpty()&&!guiding&&(message.contains("？")||message.contains("?"))&&
        (message.trimmed().endsWith("？")||message.trimmed().endsWith("?")||
         containsAny(message,{"请确认","请问","哪一个","哪个","哪段","哪一段","多长","多少秒","还是","which clip","which shot"}));
    if (needsTimelineEdit && asksForTarget) {
        if(!j["batch"].toBool()&&!j["manager"].toBool()&&j["scope"]!="home")
            completeDialogue(j,message,true);
        else failJob(id,QStringLiteral("等待补充：")+ManagerContext::safeText(message,200));
        return;
    }
    const bool clarification = !certifiedCommandlessEdit && !needsTimelineEdit && commands.isEmpty() && containsAny(message, {"？", "?"}) &&
        (!needsFilm || containsAny(message, {"请确认", "请提供", "需要确认"})) &&
        !containsAny(message, {"没有可用的音乐", "没有找到配乐", "等你提供音乐", "先提供一段音乐", "没有音乐素材"});
    if(clarification&&!j["batch"].toBool()&&!j["manager"].toBool()&&j["scope"]!="home"){
        // A real commandless request for information is a conversational
        // terminal state. Do not invent an execution/verification round
        // merely because the question uses a different phrasing.
        completeDialogue(j,message,true);return;
    }
    auto planLog = planLogFields(j, guiding);
    planLog["workerCommandCount"] = workerCommandCount;
    if (!localManagement && !terminalTarget && !clarification && !advice && !j["manager"].toBool() && !j["projectId"].toString().isEmpty()) {
        int omittedNarration = 0;
        QString newOmissionHash;
        try {
            auto instruction=editIntent(j);
            const auto document=db.get("documents",j["projectId"].toString());
            const auto publicProject=j["timelineRebuildTarget"].toString(j["projectId"].toString());
            auto musicAuthority=j["importedMusicAuthority"].toObject();
            if(musicAuthority.isEmpty()){
                musicAuthority=MusicPlacement::authority(instruction,db.get("documents",publicProject));
                if(musicAuthority["state"]=="invalid"){
                    completeDialogue(j,musicAuthority["reason"].toString(),true);return;
                }
                if(musicAuthority["state"]=="known")j["importedMusicAuthority"]=musicAuthority;
            }
            if(musicAuthority["state"]=="known")
                require(musicAuthority["projectId"]==publicProject&&musicAuthority["ownerHash"]==ScopeEvidence::promptHash(instruction),
                    "原配乐要求已变化，请重新指定");
            const auto ownerText=j["prompt"].toString();
            const auto ownerAudio=DerivedAudioAuthority::ownerAuthority(ownerText,instruction);
            frozenConstraints["derivedAudioOwner"]=ownerText;
            frozenConstraints["exactImportedAudioAuthority"]=musicAuthority["state"]=="known";
            bool alreadyDelivered=false;
            for(auto v:j["libraryAudioDelivered"].toArray())alreadyDelivered|=v.toObject()["kind"]=="music";
            frozenConstraints["musicDeliveredThisTurn"]=alreadyDelivered;
            const auto raw=reply["commands"].toArray();
            const bool chosenStyle=SelectedStyleComposition::requested(j);
            const auto chosenProof=chosenStyle?SelectedStyleComposition::current(db,j,document):QJsonObject{};
            auto validateRaw=[&](const QJsonObject&c){
                const auto type=c["type"].toString();
                require(DerivedAudioAuthority::commandAllowed(ownerAudio,c,document,musicAuthority["state"]=="known"),
                    "本轮未授权新增音频或全片混音");
                require(!(frozenConstraints["forbidNewMusic"].toBool()&&type=="addLibraryAudio"&&c["kind"]=="music"),
                    "用户明确禁止新配乐，请保留原声和其他剪辑目标");
                require(!(frozenConstraints["forbidNewVoice"].toBool()&&(type=="narrate"||type=="readClip")),"用户明确禁止新增旁白");
                require(!(frozenConstraints["forbidNewCaption"].toBool()&&type=="subtitle"&&c["clipId"].toString().isEmpty()),"用户明确禁止新增字幕");
                require(!(frozenConstraints["forbidNewTransition"].toBool()&&type=="setTransition"&&c["transitionId"]!="none"),"用户明确禁止新增转场");
                require(!(frozenConstraints["sourceGainUnchanged"].toBool()&&type=="autoMixAudio"),"用户要求原声音量不变，请勿自动混音修改原声");
            };
            // Validate unrelated raw commands first. No optional candidate
            // can hide an unauthorized library addition, mix or other write.
            const bool boundRetry=j["retryBinding"].isObject();
            for(auto v:raw){const auto c=v.toObject();const auto type=c["type"].toString();
                if(!boundRetry||(type!="narrate"&&type!="readClip"))validateRaw(c);}
            if(chosenStyle){
                require(!chosenProof.isEmpty()&&SelectedStyleComposition::recordsCurrent(db,j,chosenProof),
                    "所选风格或主画面已变化。");
                require(SelectedStyleComposition::audioSpanCompatible(chosenProof,document,raw),
                    "本轮要求完整保留原声时间，只能安全缩短确无原声的画面。");
                require(SelectedStyleComposition::trimPlan(chosenProof,document,raw),
                    "主画面须在原位置安全缩短，不增加画面间隙或截断其他片段。");
            }
            const auto priorOmissionHash=j["optionalVoicePeerHash"].toString();
            if(!priorOmissionHash.isEmpty()){
                require(OptionalVoiceAuthority::samePeers(document,priorOmissionHash)&&RetryBinding::valid(db,j),
                    "可选旁白保护范围已变化，请重新指定");
                for(auto v:raw)require(!QStringList{"narrate","readClip","subtitle"}.contains(v.toObject()["type"].toString()),
                    "本轮可选旁白已省略，不修改既有声音或字幕");
                frozenConstraints["optionalVoicePeerHash"]=priorOmissionHash;
            }
            const auto omitted=priorOmissionHash.isEmpty()&&!guiding&&!resumingAfterEdit&&!recovering?
                optionalRetryPair(db,j,document,raw,frozenConstraints):QSet<qsizetype>{};
            for(qsizetype i=0;i<raw.size();++i){
                const auto c=raw.at(i).toObject();const auto type=c["type"].toString();
                if(boundRetry&&(type=="narrate"||type=="readClip")&&!omitted.contains(i))validateRaw(c);
            }
            if(!omitted.isEmpty()){
                // The already resolved worker candidate and normalized plan
                // must contain exactly the same unique pair. Never remove a
                // different row, host-derived audio command or existing clip.
                QJsonArray filtered=commands;
                for(const auto index:omitted){
                    const auto candidate=optionalComparable(raw.at(index).toObject());qsizetype found=-1;
                    for(qsizetype k=0;k<filtered.size();++k)if(optionalComparable(filtered.at(k).toObject())==candidate){
                        require(found<0,"可选旁白和字幕对应关系不明确");found=k;
                    }
                    require(found>=0,"可选旁白候选已变化，请重新核对");
                    filtered.removeAt(found);
                }
                newOmissionHash=OptionalVoiceAuthority::peerHash(document);
                require(newOmissionHash.size()==64,"现有声音或字幕范围无法核对");
                frozenConstraints["optionalVoicePeerHash"]=newOmissionHash;
                commands=filtered;omittedNarration=1;
            }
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
            if(!j.contains("singleVisionAtSend"))commands = prepareVoiceParagraphs(document, commands, containsAny(instruction,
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
            if(chosenStyle){
                // The dedicated native shadow above is more constrained
                // than generic film preparation. Do not let a sound hold
                // become whole-video preservation or derive unrelated
                // music, narration, gap-closing or styling commands.
                require(SelectedStyleComposition::trimPlan(chosenProof,document,commands),
                    "所选风格方案包含非主画面修改。");
            }else if (j["sourceStudy"].toBool() || cloneRequested) {
                int legacyOmitted=0;
                // Keep direct current-owner behavior. A retry may withhold the
                // optional pair only through the authenticated strict path.
                commands = validatedNarration(db, j, commands, instruction, legacyOmitted,!j["retryBinding"].isObject());
                omittedNarration+=legacyOmitted;
            }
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
            const auto chosen=!ownerAudio.music||frozenConstraints["forbidNewMusic"].toBool()||frozenConstraints["exactImportedAudioAuthority"].toBool()?QJsonObject{}:
                EditPlan::namedMusic(ownerText,audioCatalog->cached());
            if(chosenStyle){
                // This independent native trim proof already verifies the
                // exact raw/normalized plan, protected peers, actual source
                // audio span evidence and geometry. The generic preparer
                // treats every video row as an audio row under holdAll,
                // including proven silent media, and may derive unrelated
                // edits. Never send this sealed plan through that route.
                require(!j.value("reviewRevision").isObject()&&
                    SelectedStyleComposition::trimPlan(chosenProof,document,commands),
                    "所选风格方案包含非主画面修改。");
            } else if (j["reviewRevision"].isObject()) {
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
                                             (j["sourceStudy"].toBool()||boundWhole) ? j["analysisRanges"].toObject() : QJsonObject{},frozenConstraints);
                if(boundWhole)certifiedWholeCommands=commands;
                if (j.value("measuredBeatAlignment").isObject()) {
                    const auto clips = document["clips"].toArray();
                    bool revisesCuts = false, checksBeats = false;
                    for (const auto &entry : commands) {
                        const auto command = entry.toObject();
                        checksBeats |= command["type"] == "alignMusicBeats";
                        revisesCuts |= command["type"] != "setTransform" && EditPlan::pictureCommand(command, clips);
                    }
                    // Automatic review must not reintroduce a dynamic beat
                    // operation after strict original-audio validation.
                    if (revisesCuts && !checksBeats&&!frozenConstraints["sourceGainUnchanged"].toBool()&&
                        !frozenConstraints["sourceSignalUnchanged"].toBool()&&!frozenConstraints["sourceRateUnchanged"].toBool()&&
                        !frozenConstraints["sourceSpanUnchanged"].toBool()&&!frozenConstraints["sourcePositionUnchanged"].toBool()&&
                        !frozenConstraints["sourceTimelineDurationUnchanged"].toBool()&&!frozenConstraints["speechCoverage"].toBool())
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
                                             {}, needsFilm ? j["analysisRanges"].toObject() : QJsonObject{},frozenConstraints);
                if(boundWhole)certifiedWholeCommands=commands;
                if (rebuild) checkRebuildNarrationSchedule(document, commands);
            }
            if (j["exportSliceCount"].toInt() >= 2 && !guiding && !recovering && !resumingAfterEdit) {
                QSet<QPair<qint64,qint64>> ranges;
                bool explicitRanges = false;
                qsizetype outputs = 0;
                for (const auto &entry : commands) {
                    const auto c = entry.toObject();
                    if (c["type"] != "export") continue;
                    ++outputs;
                    if (c.contains("startMs") || c.contains("inMs") || c.contains("endMs") || c.contains("outMs")) {
                        explicitRanges = true;
                        const auto start = c["startMs"].toInteger(c["inMs"].toInteger(0));
                        const auto end = c["endMs"].toInteger(c["outMs"].toInteger(Edit::filmEnd(document)));
                        require(start >= 0 && end > start, "导出区间无效");
                        ranges.insert({start,end});
                    }
                }
                // prepareExportJob generates equal ranges when the provider
                // supplied zero/one export without explicit times.
                require(explicitRanges ? ranges.size() == j["exportSliceCount"].toInt() && ranges.size() == outputs
                                       : outputs <= 1, "输出区间与请求的数量不一致");
            }
            if(boundWhole)require(commands==certifiedWholeCommands,"整片派生命令未经完整预检");
            if(chosenStyle)require(SelectedStyleComposition::trimPlan(chosenProof,document,commands),
                "所选风格方案包含非主画面修改。");
            for(auto v:commands){
                const auto c=v.toObject();
                require(!frozenConstraints["optionalVoicePeerHash"].isString()||
                    !QStringList{"narrate","readClip","subtitle"}.contains(c["type"].toString()),
                    "可选旁白已省略，不能生成新的声音或字幕");
                require(DerivedAudioAuthority::commandAllowed(ownerAudio,c,document,musicAuthority["state"]=="known"),
                    "派生音频操作超出本轮授权");
                require(!alreadyDelivered||c["type"]!="addLibraryAudio"||c["kind"]!="music","本轮配乐已添加；不重复新增");
            }
            if(musicAuthority["state"]=="known")
                MusicPlacement::validatePlan(musicAuthority,commands,document,MusicPlacement::actualProof(db,j,musicAuthority,document));
            const bool waitingForSource = j["verifiedEditing"].toBool() && commands.isEmpty() &&
                document["clips"].toArray().isEmpty() && document["assets"].toArray().isEmpty() &&
                j["analysis"].toArray().isEmpty();
            if (needsTimelineEdit && !waitingForSource) {
                require(std::any_of(commands.cbegin(), commands.cend(), [](const auto &value) {
                    return EditPlan::timelineCommand(value.toObject()["type"].toString());
                }), "模型未返回可执行的时间线剪辑指令。请按用户要求和当前素材、风格或片段，返回能实际修改草稿的 commands。");
            }
        } catch (const std::exception &exception) {
            const auto reason = QString::fromUtf8(exception.what());
            const auto validationAttempts = j["planValidationAttempts"].toInt(j["planFeedback"].isString() ? 1 : 0);
            const int validationLimit = j["timelineRebuildTarget"].isString() ? 3 : 1;
            const bool transitionGeometry=reason.startsWith(QStringLiteral("转场需要两个相邻、启用的主轨画面"));
            // Distinct new transition geometry failure deserves one precise
            // post-edit cut correction even when an earlier unrelated
            // validation failure consumed the ordinary retry. Never loop on
            // the same impossible cut or expand the requested edit.
            const bool transitionCorrection=transitionGeometry&&!j["transitionCorrectionRequested"].toBool()&&
                validationAttempts<qMax(2,validationLimit)&&j["requiresTimelineEdit"].toBool();
            const bool retry=!j.contains("singleVisionAtSend")&&!localProvider&&(validationAttempts<validationLimit||transitionCorrection);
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
                if(transitionGeometry)j["transitionCorrectionRequested"]=true;
                j["phase"] = "正在校正未执行的剪辑方案";
                updateJob(j);
                queueAdvance(id, 30);
            } else {
                // Protocol instructions belong in bounded corrections, never in
                // the public job error, retained-review summary or conversation.
                const bool emptyPlan = planLog.value("reason") == "empty_timeline_plan";
                const auto notice = emptyPlan ? Diagnostics::emptyPlanNotice() : reason;
                if (keepReviewedDraft(j, notice)) return;
                const auto publicProject=j["timelineRebuildTarget"].toString(j["projectId"].toString());
                j["outcomeNotVerified"]=true;
                j["outcomePartial"]=db.hasRoundEdits(publicProject,id);
                j["lastValidatedPlanError"]=ManagerContext::safeText(reason,400);
                updateJob(j);
                failJob(id, emptyPlan ? notice : QStringLiteral("方案校验未通过 · ") + notice);
            }
            return;
        }
        if (omittedNarration > 0) {
            if(!newOmissionHash.isEmpty())j["optionalVoicePeerHash"]=newOmissionHash;
            const auto notice = QStringLiteral("没找到素材中的单人原声参考，已保留现场原声。");
            auto notices = j["audioNotices"].toArray();
            if (!notices.contains(notice)) notices.append(notice);
            j["audioNotices"] = notices;
            Diagnostics::record("source_study.voice_skipped", {{"jobId", Diagnostics::id(id)},
                {"reason", "unclear_voice_reference"}, {"narrationCount", omittedNarration}}, Diagnostics::Level::Warning);
        }
    }
    if(creative&&!creativeCommandsAllowed(commands)){
        stopCreativeDraft(j,"剪辑方案包含未授权操作，原草稿未改动。");return;
    }
    if (j["paragraphTargets"].toArray().isEmpty()) {
        QJsonArray targets;
        for (const auto &entry : commands)
            if (!entry.toObject()["replaceVoiceClipIds"].toArray().isEmpty()) targets.append(entry);
        if (!targets.isEmpty()) j["paragraphTargets"] = targets;
    }
    // Existing-object legacy candidates need an independently derived bounded
    // authority for each distinct requested target. The model may choose a
    // source subrange only when the user fixed the duration but not the edge.
    bool scopedBound=false;
    QJsonArray scopedPlan;
    if(scoped.scoped&&!scoped.explicitNew&&!advice&&mutating(commands)){
        QJsonArray actualWrites;
        for(auto v:commands){const auto type=v.toObject()["type"].toString();
            if(!EditRequest::observation(type)&&type!="export")actualWrites.append(v);
        }
        if(actualWrites.isEmpty()||(terminalTarget?actualWrites.size()!=1:actualWrites.size()!=scopedAllowances.size())||
            guiding||recovering||resumingAfterEdit||j["reviewRevision"].isObject()||
            j["wantsExport"].toBool()||std::any_of(commands.cbegin(),commands.cend(),[](const auto &v){return v.toObject()["type"]=="export";})||
            !ScopeEvidence::matches(j["scopeAtSend"].toObject(),scopePid,j["messageId"].toString(),scopedPrompt,db.get("documents",scopePid))){
            scopeStop(QStringLiteral("精确片段操作需单独核对。"));return;
        }
        auto shadow=scopedSnapshot;
        for(qsizetype i=0;i<actualWrites.size();++i){
            const auto cmd=actualWrites.at(i).toObject();const auto type=cmd.value("type").toString();
            QJsonObject entry{{"command",cmd},{"beforeSemanticHash",ScopeEvidence::semanticHash(shadow)}};
            if(!terminalTarget){
                const auto allowance=scopedAllowances.at(i);
                const auto target=cmd.value("clipId").toString();
                if(allowance.type!=type||allowance.clipId!=target||!scopedTargets.contains(target)||scopedProtected.contains(target)){
                    scopeStop(QStringLiteral("片段目标与原要求不一致。"));return;
                }
                auto exactKeys=[&](const QSet<QString>&keys){
                    static const QSet<QString> nativeNullDefaults{"clipIds","name","replaceVoiceClipIds","sourceVoice"};
                    for(auto it=cmd.constBegin();it!=cmd.constEnd();++it){
                        if(keys.contains(it.key())||(it.value().isNull()&&nativeNullDefaults.contains(it.key())))continue;
                        return false;
                    }
                    return true;
                };
                const auto rows=shadow.value("clips").toArray();const auto idx=indexOfId(rows,target);
                if(idx<0){scopeStop(QStringLiteral("片段目标不存在。"));return;}
                const auto row=rows.at(idx).toObject();bool valid=false;
                if(type=="remove"){
                    valid=(!cmd.contains("ripple")||cmd.value("ripple")==false)&&exactKeys({"type","clipId","ripple"});
                }else if(type=="volume"){
                    valid=cmd["volume"].isDouble()&&cmd["volume"].toDouble()==0&&exactKeys({"type","clipId","volume"});
                }else if(type=="trim"){
                    const auto start=row["inMs"].toInteger(-1),length=row["durationMs"].toInteger(-1);
                    const auto in=cmd["inMs"].toInteger(-1),dur=cmd["durationMs"].toInteger(-1);
                    valid=start>=0&&length>0&&start<=2147483647LL&&length<=2147483647LL&&
                        row["speed"].toDouble(1)==1&&row["sourceDurationMs"].toInteger(length)==length&&
                        !row["audioDetached"].toBool()&&
                        (allowance.duration>0?dur==allowance.duration:dur>=qMin<qint64>(250,length-1))&&
                        dur>0&&dur<length&&in>=start&&
                        in<=start+length&&dur<=start+length-in&&exactKeys({"type","clipId","inMs","durationMs"});
                }
                if(!valid){scopeStop(QStringLiteral("片段方案超出原要求。"));return;}
                auto nextDoc=shadow;
                try{
                    auto label=Edit::applyTimelineAction(nextDoc,type,cmd);
                    if(label.isEmpty())Edit::apply(nextDoc,type,cmd);else Edit::updateFrameRate(nextDoc);
                }catch(const std::exception &){scopeStop(QStringLiteral("片段范围无法核实。"));return;}
                const auto nextRows=nextDoc.value("clips").toArray();
                // No surprise linked edits or ripple. The targeted row may
                // change only the authorized fields (including derived source duration).
                bool parity=nextRows.size()==rows.size()-(type=="remove"?1:0)&&
                    shadow["assets"]==nextDoc["assets"];
                for(auto v:rows){
                    const auto before=v.toObject();const auto cid=before.value("id").toString();
                    const auto pos=indexOfId(nextRows,cid);
                    if(cid!=target) {parity&=pos>=0&&nextRows.at(pos).toObject()==before;continue;}
                    if(type=="remove"){parity&=pos<0;continue;}
                    if(pos<0){parity=false;continue;}
                    const auto after=nextRows.at(pos).toObject();auto expected=before;
                    if(type=="volume"){expected["volume"]=0;
                        // Edit::apply's legacy non-const QJson lookup inserts
                        // this exact missing inactive value; it does not change
                        // audio routing. Other added/changed fields still fail.
                        if(!before.contains("audioDetached")&&after.contains("audioDetached")&&after["audioDetached"].isNull())
                            expected["audioDetached"]=QJsonValue::Null;
                    }
                    else{expected["inMs"]=cmd["inMs"];expected["durationMs"]=cmd["durationMs"];
                        expected["sourceDurationMs"]=after["sourceDurationMs"];
                        parity&=after["sourceDurationMs"].toInteger(-1)==cmd["durationMs"].toInteger(-2);
                        if(!before.contains("speed")&&after["speed"].isNull())expected["speed"]=QJsonValue::Null;
                    }
                    parity&=expected==after;
                }
                if(!parity){scopeStop(QStringLiteral("片段方案影响其他内容。"));return;}
                shadow=nextDoc;entry["afterSemanticHash"]=ScopeEvidence::semanticHash(shadow);
                if(entry["afterSemanticHash"]==entry["beforeSemanticHash"]){
                    scopeStop(QStringLiteral("片段没有实际变更。"));return;
                }
            }
            if(entry["beforeSemanticHash"].toString().size()!=64||
                (!terminalTarget&&entry["afterSemanticHash"].toString().size()!=64)){
                scopeStop(QStringLiteral("草稿范围过大，需核对。"));return;
            }
            scopedPlan.append(entry);
        }
        commands=actualWrites;scopedBound=true;
        j["scopeBoundSteps"]=scopedPlan;
        j["singleTargetOutcome"]=1;
        if(scopedPlan.size()==1)j["singleTargetRevision"]=scopedSnapshot["revision"];
        else j.remove("singleTargetRevision");
        j["requiresTimelineEdit"]=true;j["wantsExport"]=false;
    }
    j.remove("planFeedback");
    j.remove("planValidationAttempts");
    j.remove("outcomeNotVerified");
    j.remove("outcomePartial");
    j.remove("outcomeMissing");
    if (!terminalTarget && !guiding && commands.isEmpty() && j["sceneNarration"].toBool() && !j["analysis"].toArray().isEmpty()) {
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
    const bool draftOnly = homeDraftOnly||(boundWhole&&frozenConstraints.value("wholePurpose").toObject().value("noExport").toBool())||
        localManagement || terminalTarget || scopedBound || (advice && !j["exportOnlyIntent"].toBool()) || suppressExport(exportInstruction) || rangeOnly;
    if (draftOnly)
        j["wantsExport"] = false;
    auto exportPlan = preserveProgress && !draftOnly ? j["exportPlan"].toArray() : QJsonArray{};
    QJsonArray newExports;
    if (localManagement) commands=QJsonArray{j.value("localProjectCommand")};
    if(j["reviewRevision"].isObject()&&j["providerReviewScope"].isObject()){
        const auto current=db.get("documents",j["projectId"].toString());
        const auto ids=ProviderRequest::reviewReceiptTargets(j["providerReviewScope"].toObject(),j,current);
        const auto expected=j["providerReviewExpectedCommand"].toObject();
        auto normalized=commands.size()==1?commands.first().toObject():QJsonObject{};
        // Only these known, host-created absent reads are harmless. They
        // were not present in the already-validated transport command.
        for(auto k:{"name","clipIds","replaceVoiceClipIds","sourceVoice"})
            if(!expected.contains(k)&&normalized.value(k).isNull())normalized.remove(k);
        if(commands.size()!=1||expected.isEmpty()||normalized!=expected||
           !ProviderRequest::confirmationRepairCommand(expected,current,ids,j["providerReviewScope"].toObject())){
            failJob(id,QStringLiteral("返修方案已变化，请重新指定。"));return;
        }
        commands=QJsonArray{expected};
        j["providerReviewRepairIndex"]=index;
        j["wantsExport"]=false;exportPlan={};
    }
    if(j.contains("singleVisionAtSend")){
        if(!boundWhole||commands!=reply.value("commands").toArray()||j.value("wantsExport").toBool()||
           !exportPlan.isEmpty()||!next.isEmpty()||index!=0){
            failJob(id,QStringLiteral("本轮画面方案出现额外变化，未写入。"));return;
        }
        j["wantsExport"]=false;
    }
    if(boundWhole&&commands!=certifiedWholeCommands){
        failJob(id,QStringLiteral("整片方案在预检后发生变化。"));return;
    }
    if(SelectedStyleComposition::requested(j)){
        const auto current=db.get("documents",j.value("projectId").toString());
        const auto proof=SelectedStyleComposition::current(db,j,current);
        if(proof.isEmpty()||!SelectedStyleComposition::recordsCurrent(db,j,proof)||!SelectedStyleComposition::trimPlan(proof,current,commands)){
            j["outcomeNotVerified"]=true;j["outcomePartial"]=db.hasRoundEdits(j.value("projectId").toString(),id);
            j["wantsExport"]=false;updateJob(j);failJob(id,"所选风格方案超出主画面范围。");return;
        }
        j["wantsExport"]=false;exportPlan={};
    }
    if(HomeBatchStyle::requested(j)){
        if(!HomeBatchStyle::plan(db,j,commands)){
            failJob(id,"批量剪辑方案或字幕证据待核对。");return;
        }
        j["wantsExport"]=false;exportPlan=QJsonArray{};
    }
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
    if(scopedBound){
        require(index==0&&next.size()==scopedPlan.size(),"精确片段操作已变化。");
        for(qsizetype i=0;i<next.size();++i){
            auto entry=scopedPlan.at(i).toObject();const auto command=next.at(i).toObject();
            require(without(command,{"stepId"})==entry["command"].toObject(),"精确片段操作已变化。");
            entry["stepId"]=command["stepId"];scopedPlan.replace(i,entry);
        }
        j["scopeBoundSteps"]=scopedPlan;
    }
    if(j["retryBinding"].isObject()){
        const auto current=db.get("documents",j["projectId"].toString());
        j["retryExecutionHash"]=ScopeEvidence::snapshotHash(current);
        require(j["retryExecutionHash"].toString().size()==64,"重试草稿无法核对");
    }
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
    if(!localManagement&&projectHelp.isEmpty()&&advice&&localProvider&&commands.isEmpty()&&
        (targetReply.isEmpty()||targetReply=="未修改时间线。")&&
        (reply["reply"].toString().contains("未找到可执行")||reply["reply"]=="未修改时间线。"||reply["reply"].toString().isEmpty()||
         (reply["reply"]=="请指定要编辑的片段和操作，或在模型连接中选择 API 模型。" &&
          metadataOnlyTimelineRequest(j,db.get("documents",j["projectId"].toString()))))){
        const auto how=EditOutcome::localHowTo(editIntent(j));
        if(!how.isEmpty())targetReply=how;
    }
    if (!targetReply.isEmpty()) j["reply"]=targetReply;
    if (!projectHelp.isEmpty()) {
        j["reply"]=projectHelp;
        j.remove("planSummary");
    }
    if (localManagement) {
        j.remove("suggestedProjectName");
        j.remove("planSummary");
        j.remove("reply"); // Only a matching durable save receipt can write completion text.
    }
    if(scopedBound) {j.remove("reply");j.remove("planSummary");j.remove("suggestedProjectName");}
    if(creative){j["reply"]="正在处理隔离草稿，尚未应用。";j.remove("suggestedProjectName");}
#ifdef Q_OS_MACOS
    if (j.contains("singleVisionAtSend") && !flashOriginRequired(j))
        j["editReview"]=QJsonObject{{"preflightIndex",-1},{"done",false},{"continuous",true}};
#endif
    if (!j.contains("singleVisionAtSend") && !localManagement && !terminalTarget && !scopedBound) configureEditReview(j, next, index);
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
        say(s,creative?QStringLiteral("已记录引导，继续处理隔离草稿。"):reply["reply"].toString("已采纳引导，继续处理剩余步骤。"),j);
    }
    // A valid admitted A plan is not cancelled merely because the user
    // attached an additional guide. Preserve its original native scope.
    // A guide sealed against the pre-A snapshot cannot silently rebind to
    // post-A geometry or inherit this accepted plan's owner authority.
    QJsonArray deferred;
    if(!guiding&&!commands.isEmpty()){
        const auto durable=db.get("jobs",id);
        if(GuidanceLifecycle::plainUnwritten(db,durable)){
            const auto actual=db.get("documents",durable.value("projectId").toString());
            if(!GuidanceLifecycle::originalCurrent(db,durable,actual)){
                completeDialogue(durable,QStringLiteral("草稿或引导范围已变化，请重新发起。"),true,{},true);return;
            }
            deferred=durable.value("guides").toArray();j["guides"]=QJsonArray{};
        }
    }
    // The ordinary guidance transfer above excludes directional turns.
    // Preserve the independent one-shot-byte guard before the same native
    // plan queue, while retaining atomic deferred-guide status for valid A.
    if(DirectionalFreshProof::enabled()&&DirectionalFreshProof::directional(j)&&!j.value("commands").toArray().isEmpty()){
        // This is the sole admission path: only a newly accepted, independently
        // scoped concrete write gets an in-memory permit. Cold execute/retry
        // cannot manufacture one from the durable marker or a provider reply.
        j["directionalFreshRequired"]=true;
        const auto command=j.value("commands").toArray().first().toObject();
        const auto binding=DirectionalFreshProof::bind(db,j,db.get("documents",j.value("projectId").toString()),command);
        if(binding.isEmpty()||scope()!=j.value("projectId").toString()||!activeJobs.contains(id)){
            j["outcomeNotVerified"]=true;j["outcomePartial"]=false;j["wantsExport"]=false;
            updateJob(j);failJob(id,QStringLiteral("原片字节核对范围不可用，未执行。"));return;
        }
        auto run=std::make_shared<DirectionalFreshRun>();
        run->binding=binding;run->nonce=newId();run->epoch=epochs.value(id);
        j["directionalFreshBindingHash"]=ScopeEvidence::snapshotHash(binding);
        cancelDirectionalFreshProof(id);directionalFreshRuns.insert(id,run);
    }
    updateJob(j,deferred);
    queueAdvance(id, 40);
}
bool Studio::finishUnwrittenGuidance(QJsonObject job) {
    // Never reassign a failed locked turn to the currently selected route.
    if(job.contains("singleVisionAtSend"))return false;
    const auto pid=job.value("scope").toString(),id=job.value("id").toString();
    if(!activeJobs.contains(id)||!GuidanceLifecycle::plainUnwritten(db,job))return false;
    // Re-read the actual durable owner/project; never choose a connection
    // from some other currently visible project.
    const auto doc=db.get("documents",pid);
    QJsonArray requeue;QSet<QString> seen;
    if(scope()==pid&&GuidanceLifecycle::originalCurrent(db,job,doc)){
        const auto route=activeConnectionId();
        const auto config=connectionConfig(route);
        if(!route.isEmpty()&&config.value("id")==route&&!config.value("kind").toString().isEmpty()){
            for(auto value:job.value("guides").toArray()){
                const auto guide=value.toObject();const auto mid=guide.value("id").toString();
                const auto owner=db.get("chat/"+pid,mid);
                if(requeue.size()>=16||mid==job.value("messageId")||seen.contains(mid)||ProviderRequest::privateText(guide.value("text").toString())||
                   !GuidanceLifecycle::independentGuide(db,guide,owner,doc,pid))continue;
                seen.insert(mid);
                auto next=owner;next["status"]="queued";next["connectionId"]=route;
                next["requestedModel"]=chatModel(route,false);
                next["detachedGuidance"]=QJsonObject{{"version",1},{"originJob",id},{"projectId",pid},{"guideId",mid},
                    {"ownerHash",ScopeEvidence::promptHash(owner.value("text").toString())},{"connectionId",route},
                    {"snapshotHash",ScopeEvidence::snapshotHash(doc)},{"revision",doc.value("revision")}};
                requeue.append(QJsonObject{{"before",owner},{"after",next}});
            }
        }
    }
    const auto message=requeue.isEmpty()?QStringLiteral("引导范围待核对，请重新发起。"):
        GuidanceLifecycle::emptyMaterial(doc)?QStringLiteral("当前没有素材，请先导入。"):
        QStringLiteral("原要求未修改草稿，请按新的明确要求继续。");
    completeDialogue(job,message,true,requeue,true);
    return true;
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
namespace {
bool sourceFreshRequired(const QJsonObject&job){return DirectionalFreshProof::required(job)||FiniteSourceFresh::required(job);}
bool sourceFreshReceipt(const Store&db,const QJsonObject&job,const QJsonObject&cmd,const QJsonObject&native){
    if(FiniteSourceFresh::required(job))return !DirectionalFreshProof::required(job)&&FiniteSourceFresh::receiptMatches(db,job,cmd,native);
    return DirectionalFreshProof::receiptMatches(job,cmd,native);
}
}
void Studio::invalidateBinGeometryProofs(bool reschedule){
    QSet<QString> ids;
    for(const auto&key:pendingProposalProofs.keys())if(key.startsWith("geometry/")){
        ids.insert(key.mid(9));cancelPendingProposalProof(key);
    }
    for(const auto&id:BinGeometryProof::live(this).keys())ids.insert(id);
    BinGeometryProof::clear(this);
    if(reschedule){
        // Also revoke a genuine geometry job whose loopback planner has
        // not replied. Leaving and returning cannot revive that epoch.
        if(BinGeometryOwner::enabled())for(const auto&id:activeJobs)if(BinGeometryProof::requested(db.get("jobs",id)))ids.insert(id);
        for(const auto&id:ids)if(activeJobs.contains(id))stopJob(id,false,true);
    }
}
void Studio::cancelDirectionalFreshProof(const QString&id){
    if(const auto run=directionalFreshRuns.take(id);run&&run->monitor)
        run->monitor->cancelled.store(true,std::memory_order_relaxed);
}
void Studio::invalidateDirectionalFreshProofs(bool reschedule){
    FiniteSourceFresh::revokeForStudio(this);
    const auto ids=directionalFreshRuns.keys();
    for(const auto&id:ids){
        cancelDirectionalFreshProof(id);
        if(reschedule&&activeJobs.contains(id))queueAdvance(id);
    }
}
bool Studio::directionalFreshCurrent(const QString&id,const std::shared_ptr<DirectionalFreshRun>&run,
                                    const QJsonObject&job,const QJsonObject&doc,const QJsonObject&cmd) const{
    return run&&!shuttingDown&&activeJobs.contains(id)&&epochs.value(id)==run->epoch&&directionalFreshRuns.value(id)==run&&
        scope()==run->binding.value("projectId").toString()&&job.value("id")==id&&
        job.value(run->finite?"finiteSourceFreshBindingHash":"directionalFreshBindingHash")==ScopeEvidence::snapshotHash(run->binding)&&
        (!run->monitor||!run->monitor->cancelled.load(std::memory_order_relaxed))&&
        ((!SelectedVoiceGain::marked(job)&&run->selectedVoiceGainLease.isEmpty())||
         (!run->selectedVoiceGainLease.isEmpty()&&run->selectedVoiceGainLease==selectedVoiceGainSelectionLease&&
          activeConnectionId()==job.value("connectionId").toString()&&
          !db.get("paused",doc.value("id").toString()).value("value").toBool()&&
          SelectedVoiceGain::current(job,db.get("chat/"+scope(),job.value("messageId").toString()),doc,
                                     scope(),selection,clipSelection,selectedVoiceGainSelectionLease)))&&
        (run->finite?FiniteSourceFresh::bind(db,job,doc,cmd):DirectionalFreshProof::bind(db,job,doc,cmd))==run->binding&&
        (!run->finite||!run->ready||ProposalSourceProof::nativeFileCurrent(run->held,
            FiniteSourceFresh::descriptor(run->binding).value("path").toString(),FiniteSourceFresh::descriptor(run->binding).value("objectStamp").toString()));
}
bool Studio::prepareDirectionalFreshStep(const QJsonObject&job,const QJsonObject&doc,const QJsonObject&cmd){
    const auto id=job.value("id").toString(),pid=job.value("projectId").toString();
    const auto run=directionalFreshRuns.value(id);
    const auto entryEpoch=epochs.value(id);
    const bool voiceGain=SelectedVoiceGain::marked(job);
    const auto fail=[&]{
        if(voiceGain&&(shuttingDown||epochs.value(id)!=entryEpoch||!activeJobs.contains(id)))return;
        auto currentJob=db.get("jobs",id);
        if(!voiceGain||directionalFreshRuns.value(id)==run)cancelDirectionalFreshProof(id);
        if(!activeJobs.contains(id)||currentJob.value("status")!="running")return;
        currentJob["outcomeNotVerified"]=true;currentJob["outcomePartial"]=db.hasRoundEdits(pid,id);
        currentJob["wantsExport"]=false;updateJob(currentJob);
        if(activeJobs.contains(id)&&(!voiceGain||epochs.value(id)==entryEpoch)&&db.get("jobs",id).value("status")=="running")
            failJob(id,QStringLiteral("原片完整字节待重新核对，未执行。"));
    };
    if(!directionalFreshCurrent(id,run,db.get("jobs",id),doc,cmd)){fail();return false;}
    if(run->ready){
        if(run->executing||run->consumed)return false;
        run->executing=true;
        return true;
    }
    if(run->monitor)return false; // already reading; no second worker
    const auto monitor=std::make_shared<ProposalSourceProof::Monitor>();
    run->monitor=monitor;
    const auto descriptor=run->finite?FiniteSourceFresh::descriptor(run->binding):run->binding;
    const auto event=run->finite?QStringLiteral("source.finite_fresh"):QStringLiteral("source.directional_fresh");
    const auto phase=run->finite?QStringLiteral("finite_source_fresh_proof"):QStringLiteral("directional_fresh_proof");
    auto pending=db.get("jobs",id);pending["stage"]=phase;pending["phase"]="正在核对原片字节";
    updateJob(pending);
    // updateJob may synchronously notify cancellation/scope change.
    if(!directionalFreshCurrent(id,run,db.get("jobs",id),db.get("documents",pid),cmd)){fail();return false;}
    Diagnostics::record(event,{{"jobId",Diagnostics::id(id)},{"state","started"},
        {"sourceCount",1},{"expectedBytes",descriptor.value("bytes")}});
    auto watch=new QFutureWatcher<ProposalSourceProof::HeldHash>(this);
    // A sparse diagnostic sample reflects real worker progress; one local
    // timer, no DB/provider activity, no source paths or contents in logs.
    auto sample=new QTimer(watch);sample->setInterval(25);
    connect(sample,&QTimer::timeout,this,[this,sample,id,run,monitor,descriptor,event]{
        try{
            if(directionalFreshRuns.value(id)!=run||monitor->cancelled.load(std::memory_order_relaxed)){sample->stop();return;}
            const auto bytes=monitor->bytesRead.load(std::memory_order_relaxed),total=descriptor.value("bytes").toInteger(-1);
            if(bytes>0&&bytes<total){
                sample->stop();Diagnostics::record(event,{{"jobId",Diagnostics::id(id)},
                    {"state","reading"},{"sourceCount",1},{"expectedBytes",total},{"bytesRead",bytes}});
            }
        }catch(...){sample->stop();}
    });
    sample->start();
    connect(watch,&QFutureWatcherBase::finished,this,[this,watch,sample,id,pid,cmd,run,monitor,descriptor,event,phase]{
        sample->stop();
        const bool ownedAtEntry=directionalFreshRuns.value(id)==run&&activeJobs.contains(id)&&!shuttingDown&&epochs.value(id)==run->epoch;
        watch->deleteLater();
        // Every operation in the Qt completion callback is inside the
        // failure boundary, including Store/bind and terminal writes.
        // Invalidate the one-shot before attempting any durable failure.
        const auto callbackFailure=[&]{
            if(directionalFreshRuns.value(id)==run)cancelDirectionalFreshProof(id);
            if(!ownedAtEntry||shuttingDown||epochs.value(id)!=run->epoch)return;
            try{
                Diagnostics::record(event,{{"jobId",Diagnostics::id(id)},
                    {"state","callback_error"},{"sourceCount",1},{"expectedBytes",descriptor.value("bytes")},
                    {"bytesRead",monitor->bytesRead.load(std::memory_order_relaxed)}},Diagnostics::Level::Warning);
                auto live=db.get("jobs",id);
                if(live.value("status")!="running")return;
                if(activeJobs.contains(id)){
                    live.remove("outcomeVerified");live["outcomeNotVerified"]=true;
                    live["outcomePartial"]=db.hasRoundEdits(pid,id);live["wantsExport"]=false;
                    updateJob(live);
                    if(activeJobs.contains(id)&&epochs.value(id)==run->epoch&&db.get("jobs",id).value("status")=="running")
                        failJob(id,QStringLiteral("原片核对状态异常，请重新发起。"));
                    return;
                }
            }catch(...){/* SQLite may still be unavailable; do not claim saved or unsaved. */}
            if(shuttingDown||epochs.value(id)!=run->epoch)return;
            // No durable terminal state can be proved. Fence this active
            // epoch, leave its persisted required marker intact for cold
            // fail-closed recovery, and surface a storage error. No retry.
            activeJobs.remove(id);++epochs[id];persisted=false;
            try{releaseSourceAnalysis(id);}catch(...){}
            try{failure(QStringLiteral("核对状态异常，请重新打开草稿"));}catch(...){}
        };
        try{
            const auto hashed=watch->result();
            const auto bytes=monitor->bytesRead.load(std::memory_order_relaxed);
            const bool owns=directionalFreshRuns.value(id)==run&&activeJobs.contains(id)&&!shuttingDown&&epochs.value(id)==run->epoch;
            const auto liveJob=owns?db.get("jobs",id):QJsonObject{};
            const bool valid=owns&&liveJob.value("stage")==phase&&
                directionalFreshCurrent(id,run,liveJob,db.get("documents",pid),cmd)&&
                (run->finite?FiniteSourceFresh::matchesWorker(run->binding,hashed,bytes):DirectionalFreshProof::matchesWorker(run->binding,hashed.result,bytes));
            Diagnostics::record(event,{{"jobId",Diagnostics::id(id)},
                {"state",valid?"verified":owns?"rejected":"discarded"},{"sourceCount",1},
                {"expectedBytes",descriptor.value("bytes")},{"bytesRead",bytes}});
            if(!owns)return;
            auto live=liveJob;
            if(!valid){
                cancelDirectionalFreshProof(id);
                if(live.value("status")!="running")return;
                live["outcomeNotVerified"]=true;live["outcomePartial"]=db.hasRoundEdits(pid,id);live["wantsExport"]=false;
                updateJob(live);
                if(activeJobs.contains(id)&&(run->selectedVoiceGainLease.isEmpty()||epochs.value(id)==run->epoch)&&
                   db.get("jobs",id).value("status")=="running")
                    failJob(id,QStringLiteral("原片完整字节待重新核对，未执行。"));
                return;
            }
            if(run->finite)run->held=hashed.file;
            run->ready=true;
            live["stage"]="execute";live["phase"]="准备执行";updateJob(live);
            if(directionalFreshRuns.value(id)==run&&activeJobs.contains(id)&&epochs.value(id)==run->epoch)queueAdvance(id);
        }catch(...){
            // No C++ exception may cross this Qt event delivery.
            try{callbackFailure();}catch(...){if(directionalFreshRuns.value(id)==run)cancelDirectionalFreshProof(id);}
        }
    });
    const auto descriptors=run->finite?descriptor:DirectionalFreshProof::descriptor(run->binding);
    const auto total=descriptor.value("bytes");
    watch->setFuture(QtConcurrent::run([descriptors,monitor,id,total,event,finite=run->finite]{
        const auto result=finite?ProposalSourceProof::hashHeld(descriptors,monitor,FiniteSourceFresh::byteBudget):
            ProposalSourceProof::HeldHash{ProposalSourceProof::hash(descriptors,monitor,DirectionalFreshProof::byteBudget,true),{}};
        if(result.result.value("cancelled")==true||monitor->cancelled.load(std::memory_order_relaxed)){
            // This event is emitted by the worker itself even when the
            // owning Studio/watcher has already been destroyed.
            try{Diagnostics::record(event,{{"jobId",Diagnostics::id(id)},
                {"state","worker_cancelled"},{"sourceCount",1},{"expectedBytes",total},
                {"bytesRead",monitor->bytesRead.load(std::memory_order_relaxed)}});}catch(...){}
        }
        return result;
    }));
    return false;
}
void Studio::executeCommand(QJsonObject j, QJsonObject cmd) {
    if(SourceUnderstandingCatalog::selectedJobReserved(db,j.value("id").toString(),j)){
        stopSelectedRecognition(j.value("messageId").toString(),j.value("id").toString());return;
    }
    if(FiniteTiming::requested(j)){failJob(j.value("id").toString(),"仅接受本机片段步骤。");return;}
    if(FiniteArtifact::requested(j)){failJob(j.value("id").toString(),"标签仅接受本机原生步骤。");return;}
    const QString id = j["id"].toString(), pid = j["projectId"].toString(), scopeId = j["scope"].toString(),
                  type = cmd["type"].toString(), step = id + "/" + cmd["stepId"].toString();
    const bool voiceGain=SelectedVoiceGain::marked(j);
    const auto executeEpoch=epochs.value(id);
    const auto voiceTurnLive=[this,id,executeEpoch,voiceGain,binding=j.value("scopeAtSend"),commands=j.value("commands"),
                             index=j.value("index")](const QJsonObject &live, bool advanced=false){
        return !voiceGain||(!shuttingDown&&activeJobs.contains(id)&&epochs.value(id)==executeEpoch&&
            live.value("status")=="running"&&live.value("stage")=="execute"&&live.value("scopeAtSend")==binding&&
            live.value("commands")==commands&&live.value("index").toInt(-1)==index.toInt(-2)+(advanced?1:0));
    };
    if(voiceGain&&!voiceTurnLive(db.get("jobs",id)))return;
    const bool needsFresh=sourceFreshRequired(j);
    if(needsFresh){
        if(const auto run=directionalFreshRuns.value(id);run&&run->executing)return;
    }
    if(malformedLocalProjectAuthority(j,true)){
        j["outcomeNotVerified"]=true;j["outcomePartial"]=db.hasRoundEdits(scopeId,id);
        j["wantsExport"]=false;updateJob(j);failJob(id,QStringLiteral("项目授权待核对，未操作。"));return;
    }
    if(!ProjectRoute::jobValid(db,j)){updateJob(ProjectRoute::invalidated(db,j));failJob(id,QStringLiteral("目标项目已变化，未执行。"));return;}
    if(j.value("ownerProjectRoute").toObject().value("switched").toBool()){
        static const QSet<QString> managementOnly{"newProject","addFolder","openProject","moveProject","favorite","trashProject","restoreProject","setAppearance",
            "setOutputDirectory","setAutoMemory","selectConnection","addSource","removeSource","saveStyle","deleteMemory"};
        if(managementOnly.contains(type)||(!cmd.value("projectId").toString().isEmpty()&&cmd.value("projectId")!=pid)||cmd.value("projectIds").isArray()){
            updateJob(ProjectRoute::invalidated(db,j));failJob(id,QStringLiteral("命令超出指定项目，未执行。"));return;
        }
    }
    if(j.value("sourceScopeCertificate").toObject().value("kind")=="read"||
       TurnExecutionContract::dialogue(j.value("turnExecutionContract").toObject())||
       j.value("turnExecutionContract").toObject().value("kind")=="source_read"){
        j["outcomeNotVerified"]=true;j["outcomePartial"]=db.hasRoundEdits(scopeId,id);
        j["wantsExport"]=false;updateJob(j);failJob(id,QStringLiteral("只读任务不得执行修改。"));return;
    }
    const bool confirmationRepair=j["providerReviewExpectedCommand"].isObject();
    if(confirmationRepair){
        const auto actual=db.get("documents",pid);
        const auto ids=ProviderRequest::reviewReceiptTargets(j["providerReviewScope"].toObject(),j,actual);
        const auto command=without(cmd,{"stepId"});
        if(j["index"]!=j["providerReviewRepairIndex"]||command!=j["providerReviewExpectedCommand"]||
           !ProviderRequest::confirmationRepairCommand(command,actual,ids,j["providerReviewScope"].toObject())){
            failJob(id,QStringLiteral("返修目标已变化，未执行。"));return;
        }
    }
    const bool flashStep=flashOriginRequired(j);
    const auto flashBefore=flashStep?db.get("jobs",id):QJsonObject{};
    const auto flashRun=flashStep?flashOriginRun:nullptr;
    auto done = [this, id, pid, type, cmd, step, voiceGain, voiceTurnLive,flashStep,executeEpoch,
                 flashPin=j.value("singleVisionAtSend"),flashOwner=j.value("messageId")] {
        auto job = db.get("jobs", id);
        QJsonObject flashCommittedStep,flashJobBeforeVerify;
        if(flashStep){
            // Completion only. Never use this branch to admit or change a command.
            if(shuttingDown || !activeJobs.contains(id) || epochs.value(id)!=executeEpoch ||
               job.value("status")!="running" || job.value("stage")!="execute" ||
               job.value("projectId")!=pid || job.value("messageId")!=flashOwner ||
               job.value("singleVisionAtSend")!=flashPin || job.value("index").toInteger(-1)!=0 ||
               job.value("commands").toArray()!=QJsonArray{cmd})return;
            flashCommittedStep=flashOriginStepReceipt(job,0);
            if(flashCommittedStep.isEmpty()){
                failJob(id,QStringLiteral("草稿保存待核对，未重发。"));return;
            }
            flashJobBeforeVerify=job;
            job["stepStartRevision"]=flashCommittedStep.value("basis").toObject().value("beforeRevision");
        }
        // A Stop delivered by post-commit refresh wins. Its stored status
        // describes any actual receipt; this callback must not advance it.
        if(!voiceTurnLive(job))return;
        if((HomeDirectoryBatch::requested(job)||BinGeometryProof::requested(job)||SourceUnderstandingPlanProof::marked(db,job))&&
            (!activeJobs.contains(id)||job.value("status")!="running"))return;
        if(ProviderWholeScope::guardedVisual(db,job)){
            const auto pid=job.value("projectId").toString();const auto snapshot=db.get("documents",pid);
            const auto receipt=db.get("wholeStyleWriteReceipts",step),roundMarker=db.get("wholeStyleRounds",id);
            const auto index=job.value("index").toInt(-1);const auto commands=job.value("commands").toArray();
            bool valid=index>=0&&index<commands.size()&&roundMarker.value("version")==1&&roundMarker.value("jobId")==id&&
                roundMarker.value("projectId")==pid&&roundMarker.value("proofHash")==receipt.value("proofHash")&&receipt.value("version")==1&&receipt.value("jobId")==id&&receipt.value("projectId")==pid&&
                receipt.value("index")==index&&receipt.value("afterHash")==ScopeEvidence::snapshotHash(snapshot)&&
                receipt.value("afterRevision")==snapshot.value("revision")&&
                receipt.value("proofHash")==ScopeEvidence::snapshotHash(job.value("providerWholeScopeAtSend").toObject())&&
                receipt.value("commandHash")==ScopeEvidence::snapshotHash(without(cmd,{"stepId"}))&&
                db.applied("delta/"+pid+"/"+step)&&db.applied(step);
            if(valid&&index>0){
                const auto priorCmd=commands.at(index-1).toObject();
                const auto prior=db.get("wholeStyleWriteReceipts",id+"/"+priorCmd.value("stepId").toString());
                valid&=!prior.isEmpty()&&prior.value("jobId")==id&&prior.value("projectId")==pid&&
                    receipt.value("beforeHash")==prior.value("afterHash")&&receipt.value("beforeRevision")==prior.value("afterRevision");
            }
            if(!valid){job["outcomeNotVerified"]=true;job["outcomePartial"]=!receipt.isEmpty();
                job["wantsExport"]=false;updateJob(job);failJob(id,QStringLiteral("主画面保存记录待核对。"));return;}
        }
        if(sourceFreshRequired(job)){
            cancelDirectionalFreshProof(id);
            if(!activeJobs.contains(id)||job.value("status")!="running")return;
        }
        if (flashStep || job["verifiedEditing"].toBool() || (job["requiresTimelineEdit"].toBool() && EditPlan::timelineCommand(type))) {
            const auto problem = verifyEditStep(job, cmd, step);
            bool flashMismatch=false;
            if(flashStep){
                if(shuttingDown || !activeJobs.contains(id) || epochs.value(id)!=executeEpoch ||
                   db.get("jobs",id)!=flashJobBeforeVerify)return;
                const auto verified=job.value("verifiedSteps").toArray();
                const auto written=verified.size()==1?verified.first().toObject():QJsonObject{};
                flashMismatch=!flashOriginCommitCurrent(flashJobBeforeVerify) ||
                    job.value("savedTimelineEdit")!=true || written.value("result")!="saved" ||
                    written.value("revision")!=flashCommittedStep.value("afterRevision");
            }
            if (!problem.isEmpty() || flashMismatch) {
                failJob(id, flashStep ? QStringLiteral("草稿保存待核对，未重发。") : problem);
                return;
            }
        }
        if(job.value("scopeBoundSteps").isArray()){
            const auto receipt=db.get("scopedWriteReceipts",step);
            const auto snapshot=db.get("documents",job["projectId"].toString());
            if(receipt.isEmpty()||(sourceFreshRequired(job)&&!sourceFreshReceipt(db,job,cmd,receipt))||
                receipt["afterHash"].toString()!=ScopeEvidence::snapshotHash(snapshot)||
                receipt["afterRevision"]!=snapshot["revision"]||!db.applied("delta/"+job["projectId"].toString()+"/"+step)){
                job["outcomeNotVerified"]=true;job["outcomePartial"]=!receipt.isEmpty();
                updateJob(job);
                if(!voiceGain||voiceTurnLive(db.get("jobs",id)))failJob(id,QStringLiteral("片段修改尚未核实。"));
                return;
            }
            const auto plan=job["scopeBoundSteps"].toArray();
            const auto index=job["index"].toInt(-1);
            if(index>=0&&index<plan.size()&&plan.at(index).toObject()["exactLegacy"].toBool()){
                const auto entry=plan.at(index).toObject(),cmd=entry["command"].toObject();
                const auto expected=receipt["exactResultRows"].toArray();
                const auto clips=snapshot["clips"].toArray();const auto head=indexOfId(clips,cmd["clipId"].toString());
                bool checked=receipt["exactOwnerTurn"]==job["messageId"]&&receipt["exactPromptHash"]==ScopeEvidence::promptHash(job["prompt"].toString())&&
                    receipt["exactResultHash"]==entry["exactResultHash"];
                if(cmd.value("type")=="remove")
                    checked&=LegacyScoped::removalResultCurrent(job.value("scopeAtSend").toObject(),entry,receipt,snapshot);
                else checked&=expected.size()==(cmd["type"]=="split"?2:1)&&head>=0&&head+expected.size()<=clips.size();
                if(checked&&cmd.value("type")!="remove")for(qsizetype i=0;i<expected.size();++i){
                    const auto row=clips.at(head+i).toObject(),r=expected.at(i).toObject();
                    checked&=r["id"]==row["id"]&&r["rowHash"]==ScopeEvidence::snapshotHash(row);
                }
                if(!checked){job["outcomeNotVerified"]=true;job["outcomePartial"]=true;updateJob(job);
                    if(!voiceGain||voiceTurnLive(db.get("jobs",id)))failJob(id,QStringLiteral("片段已保存，结果记录待核对。"));
                    return;}
            }
            if(job["index"].toInt()+1==plan.size())job["reply"]=QStringLiteral("已修改指定片段。");
        }
        if(job.value("retryBinding").isObject()){
            const auto actual=db.get("documents",job["projectId"].toString());
            job["retryExecutionHash"]=ScopeEvidence::snapshotHash(actual);
        }
        if(job["providerReviewExpectedCommand"].isObject()){
            job.remove("providerReviewExpectedCommand");job.remove("providerReviewRepairIndex");
        }
        if(job.value("filmVersion")==1) {
            if(!activeJobs.contains(id)||epochs.value(id)!=executeEpoch||job["status"]!="running")return;
            job["filmRevision"]=db.get("documents",job["projectId"].toString())["revision"];
            job.remove("filmFit");
            if(type=="assembleVideo"){job["filmPreserve"]=true;job["filmFromBin"]=false;}
        }
        job["index"] = job["index"].toInt() + 1;
        job.remove("activityStepId");
        job["progress"] = qMax(job["progress"].toDouble(), 0.42 + 0.43 * job["index"].toInt() / qMax(1, int(job["commands"].toArray().size())));
        updateJob(job);
        if(flashStep){
            // A synchronous Stop owns its terminal state. Never enqueue its new epoch.
            if(shuttingDown || !activeJobs.contains(id) || epochs.value(id)!=executeEpoch)return;
            if(!flashOriginCommitCurrent(job)){
                failJob(id,QStringLiteral("草稿已保存，待核对。"));return;
            }
        }
        if(voiceGain&&!voiceTurnLive(db.get("jobs",id),true))return;
        const bool visible = !job["projectId"].toString().isEmpty() && current.value("id") == job["projectId"];
        const bool structural = type == "move" || type == "remove" || type == "removeClips" || type == "addClip" || type == "assembleVideo" || type == "addLibraryAudio" ||
                                type == "split" || type == "splitAll" || type.startsWith("trim");
        queueAdvance(id, !visible ? 0 : structural && !reducedMotion ? 420 : 180);
    };
    auto doc = db.get("documents", pid);
    const bool localDirectory=HomeDirectoryBatch::requested(j);
    if(localDirectory){
        const auto command=j.value("commands").toArray();
        const auto actual=j.value("homeDirectoryInput").toObject().value("intent").toObject();
        const bool already=db.applied(step);
        if(!HomeScope::childCurrent(db,j)||!j.value("guides").toArray().isEmpty()||!j.value("handling").toArray().isEmpty()||
           command.size()!=1||command.first()!=cmd||j.value("index").toInt(-1)!=0||step!=HomeDirectoryBatch::speechStep(j)||
           type!="narrate"||cmd.value("text")!=actual.value("speech")||cmd.value("caption")!=actual.value("caption")||
           (already?!HomeDirectoryBatch::receiptCurrent(db,j,doc,step):
            (HomeDirectoryBatch::planned(j,doc)!=cmd||!HomeDirectoryBatch::receiptCurrent(db,j,doc,HomeDirectoryBatch::sourceStep(j))))){
            j["outcomeNotVerified"]=true;updateJob(j);failJob(id,"目录原片或旁白保存记录待核对。");return;
        }
    }
    if(HomeBatchStyle::requested(j)&&!db.applied(step)&&!HomeBatchStyle::plan(db,j,QJsonArray{cmd})){
        failJob(id,"批量剪辑源或操作范围已变化。");return;
    }
    const bool selectedStyleStep=SelectedStyleComposition::requested(j);
    const bool wholeStyleStep=ProviderWholeScope::guardedVisual(db,j);
    if(BinGeometryProof::requested(j)&&!db.applied(step)&&
       (!BinGeometryOwner::enabled()||scope()!=pid||current.value("id")!=pid||!BinGeometryProof::live(this).contains(id))){
        j["outcomeNotVerified"]=true;j["outcomePartial"]=db.hasRoundEdits(pid,id);j["wantsExport"]=false;
        updateJob(j);failJob(id,QStringLiteral("画布核对已中断，请重新发起。"));return;
    }
    if(wholeStyleStep&&!db.applied(step)){
        const auto whole=ProviderWholeScope::nativeConstraints(db,j,doc);
        if(whole.isEmpty()||!WholePurpose::selectedStyleCommand(whole,cmd)){
            j["outcomeNotVerified"]=true;j["outcomePartial"]=db.hasRoundEdits(pid,id);j["wantsExport"]=false;
            updateJob(j);failJob(id,QStringLiteral("主画面或整片授权已变化，未执行。"));return;
        }
    }
    if(selectedStyleStep&&!db.applied("delta/"+pid+"/"+step)){
        const auto proof=SelectedStyleComposition::current(db,j,doc);
        if(proof.isEmpty()||!SelectedStyleComposition::recordsCurrent(db,j,proof)||!SelectedStyleComposition::trimPlan(proof,doc,QJsonArray{cmd})){
            j["outcomeNotVerified"]=true;j["outcomePartial"]=db.hasRoundEdits(pid,id);j["wantsExport"]=false;
            updateJob(j);failJob(id,"主画面或所选风格已变化。");return;
        }
    }
    if(TurnExecutionContract::inspect(j.value("prompt").toString()).directionalShorten&&
       !db.applied("delta/"+pid+"/"+step)){
        if(type!="trim"||cmd.value("clipId")!=j.value("sourceScopeCertificate").toObject().value("rowId")||
           !directionalEvidenceCurrent(db,j,doc)){
            j["outcomeNotVerified"]=true;j["outcomePartial"]=db.hasRoundEdits(pid,id);j["wantsExport"]=false;
            updateJob(j);failJob(id,"片段或原片观察已变化，未执行。");return;
        }
    }
    if(j["optionalVoicePeerHash"].isString()&&(!OptionalVoiceAuthority::samePeers(doc,j["optionalVoicePeerHash"].toString())||
        !RetryBinding::valid(db,j)||QStringList{"narrate","readClip","subtitle"}.contains(type))){
        failJob(id,"可选旁白保护范围已变化，未继续修改");return;
    }
    if(!localDirectory&&!j["manualTechnical"].toBool()&&!j["manager"].toBool()){
        const auto ownerAudio=DerivedAudioAuthority::ownerAuthority(j["prompt"].toString(),editIntent(j));
        if(!DerivedAudioAuthority::commandAllowed(ownerAudio,cmd,doc,j["importedMusicAuthority"].toObject()["state"]=="known")){
            failJob(id,"本轮未授权新增音频或全片混音，未继续修改");return;
        }
    }
    if(j.value("retryBinding").isObject()&&(!RetryBinding::valid(db,j)||j["retryExecutionHash"].toString().size()!=64||
        j["retryExecutionHash"]!=ScopeEvidence::snapshotHash(doc))){
        j["outcomeNotVerified"]=true;j["outcomePartial"]=db.hasRoundEdits(j["scope"].toString(),id);
        updateJob(j);failJob(id,QStringLiteral("重试期间草稿已变化，未执行剩余步骤。"));return;
    }
    if(j.contains("creativeIntentKey")){
        const auto basis=creativeBasis(j);
        bool allowed=creativeStillCurrent(j)&&doc["internalTimelineDraft"].toBool()&&
            CreativeAuthority::allowedCommand(type,basis["exportAllowed"].toBool()&&!j["creativeExportSuppressed"].toBool())&&
            (cmd["projectId"].toString().isEmpty()||cmd["projectId"]==pid);
        for(auto field:{"path","sourcePath","filePath","directory","outputPath","projectIds"})
            allowed&=cmd[field].isUndefined()||cmd[field].isNull();
        if(!allowed){stopCreativeDraft(j,"隔离剪辑授权已失效，原草稿未改动。");return;}
    }
    if (j["adviceOnly"].toBool() && !EditRequest::observation(type)) {
        failJob(id, QStringLiteral("仅咨询，已拦截修改指令"));
        return;
    }
    if ((j["verifiedEditing"].toBool() || (j["requiresTimelineEdit"].toBool() && EditPlan::timelineCommand(type))) &&
        j["activityStepId"] != cmd["stepId"]) {
        j["activityStepId"] = cmd["stepId"];
        j["stepStartRevision"] = doc["revision"];
        // Flash has one progress write; its notification can synchronously Stop.
        if(!flashStep)updateJob(j);
        if(voiceGain){
            // jobsChanged can synchronously attach a guide to this same
            // running turn. Never replace it with our pre-notification copy.
            const auto live=db.get("jobs",id);
            if(!voiceTurnLive(live))return; // stopped or no longer our step
            if(!SelectedVoiceGain::witnessed(live,selectedVoiceGainSelectionLease)||
               !SelectedVoiceGain::noGuides(live)){
                retireSelectedVoiceGainAndContinue(id);return;
            }
        }
        if(needsFresh&&(!activeJobs.contains(id)||db.get("jobs",id).value("status")!="running"))return;
    }
    const bool boundScope=j.value("scopeBoundSteps").isArray();
    // This route has its own project, source and revision proof in filmStep
    // and commit. Only admit the exact generated effect at this index.
    const int effectIndex=j.value("index").toInt(-1);
    const auto effectList=j.value("commands").toArray();
    const bool directedEffect=j.value("filmVersion")==1 && j.value("effectsDone").toBool() &&
        j.value("filmRevision")==doc.value("revision") && j.value("scope")==pid &&
        effectIndex>=j.value("effectStart").toInt(INT_MAX) && effectIndex>=0 && effectIndex<effectList.size() &&
        effectList.at(effectIndex)==cmd && (type=="setTransition"||type=="addSticker"||type=="setSticker");
    if(!directedEffect&&!localDirectory&&!selectedStyleStep&&!wholeStyleStep&&!boundScope&&!j.contains("creativeIntentKey")&&!j.contains("localProjectCommand")&&EditPlan::timelineCommand(type)){
        const auto oldScope=ScopeEvidence::inspect(editIntent(j),!doc["clips"].toArray().isEmpty());
        if(oldScope.scoped&&oldScope.action&&!oldScope.explicitNew){
            j["outcomeNotVerified"]=true;j["outcomePartial"]=false;
            updateJob(j);failJob(id,QStringLiteral("缺少原片段授权，未修改。"));return;
        }
    }
    if(boundScope){
        const auto binding=j["scopeAtSend"].toObject();const auto scoped=j["scopeBoundSteps"].toArray();
        const int at=j["index"].toInt(-1);
        const auto entry=at>=0&&at<scoped.size()?scoped.at(at).toObject():QJsonObject{};
        QJsonObject prior;
        if(at>0&&at<scoped.size()){
            const auto priorStep=id+"/"+scoped.at(at-1).toObject()["stepId"].toString();
            if(db.applied("delta/"+pid+"/"+priorStep))prior=db.get("scopedWriteReceipts",priorStep);
        }
        const bool commandMatches=pid==scopeId&&!entry.isEmpty()&&cmd.value("stepId")==entry["stepId"]&&
            without(cmd,{"stepId"})==entry["command"].toObject();
        if(db.applied(step)){
            const auto receipt=db.get("scopedWriteReceipts",step);
            const auto expectedBefore=at==0?binding.value("snapshotHash"):prior.value("afterHash");
            const bool saved=commandMatches&&!receipt.isEmpty()&&receipt["projectId"]==pid&&
                receipt["stepId"]==cmd["stepId"]&&receipt["beforeHash"]==expectedBefore&&
                receipt["beforeRevision"].toInteger(-1)==binding["revision"].toInteger(-1)+at&&
                db.applied("delta/"+pid+"/"+step);
            if(!saved||(needsFresh&&!sourceFreshReceipt(db,j,cmd,receipt))||
               receipt["afterRevision"]!=doc["revision"]||receipt["afterHash"].toString()!=ScopeEvidence::snapshotHash(doc)){
                j["outcomeNotVerified"]=true;j["outcomePartial"]=saved||!prior.isEmpty();updateJob(j);
                failJob(id,saved?QStringLiteral("修改已保存，草稿随后变更。"):QStringLiteral("旧操作缺少实际保存记录，未重做。"));return;
            }
        }else if(!commandMatches||!ScopeEvidence::planBeforeMatches(j,entry,at,doc,prior)||
            (binding["exactLegacyRequired"].toBool()&&(!entry["exactLegacy"].toBool()||at!=0||scoped.size()!=1||
                !LegacyScoped::beforeMatches(binding,doc,j["prompt"].toString())||
                entry["command"]!=binding["exactLegacyPlan"].toObject()["command"]))){
            j["outcomeNotVerified"]=true;j["outcomePartial"]=!prior.isEmpty();updateJob(j);
            failJob(id,QStringLiteral("原目标或草稿已变化，未修改。"));return;
        }
    }
    if (db.applied(step)) {
        done();
        return;
    }
    if (j.contains("localProjectCommand") &&
        (!localProjectStillAuthorized(db,j,scope()) || without(cmd,{"stepId"})!=j["localProjectCommand"].toObject() ||
         connectionConfig(j["connectionId"].toString())["kind"]!="local")) {
        failJob(id,QStringLiteral("项目目标已变化，未操作。"));
        return;
    }
    // Replays of a committed step return above. A fresh step cannot act on a revised snapshot.
    if (j["singleTargetRevision"].isDouble() && doc["revision"]!=j["singleTargetRevision"]) {
        failJob(id,"时间线已变更，未修改。");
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
    if((needsFresh||(DirectionalFreshProof::enabled()&&DirectionalFreshProof::directional(j))||
        (FiniteSourceFresh::enabled()&&FiniteSourceFresh::candidate(j.value("scopeAtSend").toObject(),doc)))&&!db.applied(step)){
        // Unmarked recovered jobs from before the pilot cannot mint a permit.
        if(!needsFresh||!boundScope){
            j["outcomeNotVerified"]=true;j["outcomePartial"]=db.hasRoundEdits(pid,id);
            j["wantsExport"]=false;updateJob(j);failJob(id,QStringLiteral("请重新发起原片核对。"));return;
        }
        if(!prepareDirectionalFreshStep(j,doc,cmd))return;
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
        if (cmd.contains("clipId")&&!voiceGain)
            setSelectedClipId(cmd["clipId"].toString());
        if (cmd.contains("startMs"))
            media->seek(cmd["startMs"].toInteger());
        else if (cmd.contains("atMs"))
            media->seek(cmd["atMs"].toInteger());
    }
    if(voiceGain&&!voiceTurnLive(db.get("jobs",id)))return;
    if(needsFresh&&!directionalFreshCurrent(id,directionalFreshRuns.value(id),db.get("jobs",id),db.get("documents",pid),cmd)){
        auto live=db.get("jobs",id);cancelDirectionalFreshProof(id);
        if(activeJobs.contains(id)&&live.value("status")=="running"){
            live["outcomeNotVerified"]=true;live["outcomePartial"]=db.hasRoundEdits(pid,id);live["wantsExport"]=false;
            updateJob(live);
            if(activeJobs.contains(id)&&(!voiceGain||voiceTurnLive(db.get("jobs",id)))&&db.get("jobs",id).value("status")=="running")
                failJob(id,QStringLiteral("原片核对授权已变化，未执行。"));
        }
        return;
    }
    const auto index = j["index"].toInt();
    j["phase"] = type == "readClip" ? cmd["sourceVoice"].isObject() ? QStringLiteral("正在用原片音色重配旁白")
                                                                  : QStringLiteral("正在朗读已有片段")
                 : type == "narrate" ? QString("生成旁白 · %1 / %2").arg(index + 1).arg(j["commands"].toArray().size())
                                     : commandLabel(cmd);
    j["activityStepId"] = cmd["stepId"];
    j["activeClipId"] = cmd.value("clipId");
    const auto flashStepCurrent=[&](const QJsonObject &expected,bool notified){
        if(!flashStep)return true;
        if(shuttingDown || !activeJobs.contains(id) || epochs.value(id)!=executeEpoch)return false;
        const auto live=db.get("jobs",id);
        // Leave Stop or another native step's progress untouched.
        if(live.value("status")!="running" || live.value("id")!=id || live.value("projectId")!=pid ||
           live.value("scope")!=pid || live.value("messageId")!=j.value("messageId") ||
           live.value("stage")!="execute" || live.value("index").toInteger(-1)!=0)return false;
        const bool same=notified?without(live,{"updatedAt"})==without(expected,{"updatedAt"}):live==expected;
        if(same && flashRun && flashOriginRun==flashRun && !flashRun->consumed && !changingHistorySession &&
           flashRun->session==selectedHistorySession && flashRun->epoch==executeEpoch &&
           flashRun->basis.value("jobId")==id && flashRun->basis.value("projectId")==pid &&
           flashRun->basis.value("ownerId")==live.value("messageId") && scope()==pid && current.value("id")==pid &&
           live.value("singleVisionAtSend")==j.value("singleVisionAtSend") &&
           live.value("connectionId")==flashRun->basis.value("connectionId") && live.value("connectionId")==activeConnectionId() &&
           live.value("commands").toArray()==QJsonArray{cmd} && live.value("guides").toArray().isEmpty() &&
           live.value("handling").toArray().isEmpty() && live.value("acceptedGuides").toArray().isEmpty() &&
           db.get("chat/"+pid,live.value("messageId").toString()).value("status")=="running" &&
           !db.get("paused",pid).value("value").toBool() &&
           db.get("documents",pid).value("revision")==flashRun->basis.value("beforeRevision"))return true;
        failJob(id,db.hasRoundEdits(pid,id)?QStringLiteral("草稿已保存，待核对。"):
            QStringLiteral("本轮画面或草稿已变化，未操作。"));
        return false;
    };
    if(!flashStepCurrent(flashBefore,false))return;
    updateJob(j);
    if(!flashStepCurrent(j,true))return;
    if(voiceGain&&!voiceTurnLive(db.get("jobs",id)))return;
    if(needsFresh&&(!activeJobs.contains(id)||db.get("jobs",id).value("status")!="running"))return;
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
        if (edit(pid, type, wholeStyleStep?cmd:QJsonObject{}, "AI", id, step, {}, wholeStyleStep?j:QJsonObject{})) {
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
            if(currentJob.value("filmVersion")==1 && (currentJob["filmRevision"]!=db.get("documents",pid)["revision"] ||
                currentJob.value("filmReplan").toBool())){QFile::remove(path);queueAdvance(id);return;}
            if(HomeDirectoryBatch::requested(currentJob)){
                if(!HomeScope::childCurrent(db,currentJob)||!HomeDirectoryBatch::receiptCurrent(db,currentJob,db.get("documents",pid),HomeDirectoryBatch::sourceStep(currentJob))){
                    failJob(id,"原片或旁白目标已变化。");return;
                }
                const auto sig=analysisFileSignature(path),stamp=ProposalSourceProof::nativeFileStamp(path);
                const auto digest=QFileInfo(path).size()<=20*1024*1024?SourceAnalysis::fileDigest(path,sig):QString{};
                if(stamp.isEmpty()||digest.isEmpty()||stamp!=ProposalSourceProof::nativeFileStamp(path)){
                    failJob(id,"本机旁白文件待核对。");return;
                }
                a["contentId"]=digest;a["contentSignature"]=sig;a["homeVoiceObjectStamp"]=stamp;args["asset"]=a;
            }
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
            if(HomeDirectoryBatch::requested(currentJob))args["speechChoice"]="system";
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
                if(HomeDirectoryBatch::requested(job)&&(!activeJobs.contains(id)||epochs.value(id)!=epoch))return;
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
            const auto film=db.get("jobs",id);
            if(film.value("filmVersion")==1&&error.isEmpty()){
                if(film.value("filmRevision")!=db.get("documents",film.value("projectId").toString())["revision"]||
                   film.value("filmReplan").toBool()){QFile::remove(path);queueAdvance(id);return;}
                const auto duration=MediaEngine::probe(path)["durationMs"].toInteger();
                if(duration>cmd.value("durationMs").toInteger()){
                    QFile::remove(path);fitFilmVoice(film,duration);return;
                }
            }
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
        if(localDirectory&&QFileInfo::exists(path)){
            require(QFileInfo(path).isFile()&&!QFileInfo(path).isSymLink()&&QFile::remove(path),"未提交旁白文件无法重新生成。");
        }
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
        if(localDirectory)style=HomeDirectoryBatch::style();
        else applyLearnedVoice(style);
        auto cc = localDirectory?QJsonObject{{"id","local"},{"kind","local"}}:speechConnection(style);
        if (cc["kind"] == "fish")
            style["voicePreset"] = "reference";
        launchWorker(id,
                     {{"op", "speak"}, {"cacheDir", directory + "/analysis"},
                      {"text", cmd["text"]},
                      {"output", path},
                      {"style", style},
                      {"connection", cc},
                      {"rateWPM", cmd["rateWPM"]},
                      {"paragraphSpeech", !lines.isEmpty() || j.value("filmVersion")==1},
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
        if (j.contains("localProjectCommand")) {
            const auto saved=db.get("documents",cmd["projectId"].toString());
            require(!saved.isEmpty() && db.applied("delta/" + cmd["projectId"].toString() + "/" + step) &&
                    (type=="restoreProject")==saved["trashedAt"].toString().isEmpty(),
                    "项目操作未保存");
        }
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
            struct Measured {
                qint64 sum = 0, recorded = 0;
                void add(const QJsonValue &value) {
                    const auto n = value.toInteger(-1);
                    if (n < 0) return;
                    sum += n;
                    ++recorded;
                }
                QString label(qsizetype total, const QString &unit) const {
                    if (!recorded) return QStringLiteral("未记录");
                    const auto amount = QString::number(sum) + " " + unit;
                    return recorded == total ? amount :
                        QStringLiteral("%1（记录 %2/%3 条）").arg(amount).arg(recorded).arg(total);
                }
            };
            Measured input, output, cached, local;
            qsizetype unconfirmedDispatch = 0, unconfirmedDelivery = 0;
            for (auto r : list) {
                const auto u = r.toObject();
                if (SelectedPlanUsage::unresolved(u)) {
                    if (u.value("selectedPlanState") == "approved") ++unconfirmedDispatch;
                    else ++unconfirmedDelivery;
                    continue;
                }
                input.add(u.value("input"));
                output.add(u.value("output"));
                cached.add(u.value("cached"));
                local.add(u.value("localHits"));
            }
            if (!list.isEmpty())
                lines << QStringLiteral("输入 %1、输出 %2、缓存输入 %3；本地素材复用 %4。")
                             .arg(input.label(list.size(), "Token"), output.label(list.size(), "Token"),
                                  cached.label(list.size(), "Token"), local.label(list.size(), "次"));
            if (unconfirmedDispatch)
                lines << QStringLiteral("编排派发未确认：%1 条。").arg(unconfirmedDispatch);
            if (unconfirmedDelivery)
                lines << QStringLiteral("编排送达未确认：%1 条。").arg(unconfirmedDelivery);
        } else
            for (auto v : list) {
                const auto r = v.toObject();
                if (!r["trashedAt"].toString().isEmpty())
                    continue;
                lines << r.value("name").toString(r.value("text").toString(r.value("label").toString()));
                if (lines.size() >= 25)
                    break;
            }
        const auto reply=lines.isEmpty() ? QStringLiteral("当前没有相关记录。") : lines.join('\n');
        if(j["manager"].toBool()){
            j["reply"]=reply;
            updateJob(j);
        }else say(scopeId,reply);
        mark();
        return;
    }
    if (type == "newProject") {
        QString created;
        db.transaction([&] {
            created = createDocument(cmd["name"].toString());
            if (j["manager"].toBool()) {
                auto state=db.get("jobs",id);
                state["reply"]="已新建「" + db.get("projects",created)["name"].toString() + "」。";
                db.put("jobs",id,state);
            }
            if (pid.isEmpty() && !j["manager"].toBool()) {
                auto next = db.get("jobs", id);
                next["projectId"] = created;
                db.put("jobs", id, next);
                db.put("jobHeads", id, jobSummary(next));
            }
            db.markApplied(step);
        });
        emit libraryChanged();
        if (!j["manager"].toBool()) say(scopeId, "已新建「" + db.get("projects", created)["name"].toString() + "」。");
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
#ifdef Q_OS_MACOS
        const ManualSavedOutputMutationGuard snapshotBoundary(this, this->current.value("id") == pid);
#endif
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
    if(j.contains("singleVisionAtSend")){
        const auto live=db.get("jobs",id);
        require(!shuttingDown&&activeJobs.contains(id)&&epochs.value(id)==executeEpoch&&
                scope()==pid&&current.value("id")==pid&&live.value("status")=="running"&&
                live.value("stage")=="execute"&&live.value("index").toInt(-1)==0&&
                live.value("commands").toArray()==QJsonArray{cmd}&&!cmd.value("stepId").toString().isEmpty()&&
                live.value("singleVisionAtSend")==j.value("singleVisionAtSend")&&
                live.value("singleVisionAtSend").toObject().value("connectionId")==activeConnectionId()&&
                !db.hasRoundEdits(pid,id)&&singlePictureDraft(db,live,db.get("documents",pid),QJsonArray{without(cmd,{"stepId"})}),
                "本轮画面或草稿已变化，未操作。");
    }
    edit(pid, type, args, "AI", id, step, {}, (boundScope||selectedStyleStep||wholeStyleStep)?j:QJsonObject{});
    done();
}
void Studio::exportJob(QJsonObject j) {
    if(SourceUnderstandingCatalog::selectedJobReserved(db,j.value("id").toString(),j)){
        stopSelectedRecognition(j.value("messageId").toString(),j.value("id").toString());return;
    }
    const QString id = j["id"].toString(), pid = j["projectId"].toString();
    const bool localDirectory=HomeDirectoryBatch::requested(j);
    if(localDirectory){
        if(sourceAudioCancels.contains(id))return; // single in-flight native output proof
        require(!j.value("homeDirectoryPublishAmbiguous").toBool(),"成片移动后待人工核对。");
        require(HomeScope::childCurrent(db,j)&&HomeDirectoryBatch::outputLocationCurrent(j)&&
            HomeDirectoryBatch::receiptCurrent(db,j,db.get("documents",pid),HomeDirectoryBatch::speechStep(j))&&
            j.value("homeDirectoryInput").toObject().value("intent").toObject().value("export").toBool()&&
            j.value("exportPart").toObject().value("directory")==j.value("homeDirectoryInput").toObject().value("outputDirectory")&&
            ScopeEvidence::semanticHash(j.value("exportDocument").toObject())==ScopeEvidence::semanticHash(db.get("documents",pid)),
            "目录成片或授权已变化，未导出。");
        const auto output=j.value("outputPath").toString(),staged=j.value("stageFile").toString();
        require((output.isEmpty()&&staged.isEmpty()&&!j.contains(HomePrivateStage::key()))||
            (HomePrivateStage::destinationNamespace(j,output)&&HomePrivateStage::stageNamespace(j,staged)),
            "目录成片路径已变化。");
    }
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
        auto name=part["name"].toString(doc["name"].toString());
        if(localDirectory){
            // New Home automatic names use a visible default. A persisted
            // outputPath, explicit export name, or custom naming pattern
            // retains its established spelling (including a leading dot).
            const auto instruction=j.value("exportInstruction").toString(j.value("prompt").toString());
            const auto pattern=prefs.value("exportNamePattern").toString();
            const bool defaultNaming=pattern.isEmpty()||pattern==QStringLiteral("{项目名}")||pattern==QStringLiteral("{项目名} - {片段}");
            const bool explicitName=j.value("exportOptions").toObject().contains("name")||
                ExportSelection::options({},instruction).contains("name");
            if(defaultNaming&&!explicitName)name=HomePrivateStage::visibleAutomaticStem(name);
        }
        dest = freeExportPath(dir,name);
        j["outputPath"] = dest;
        if(localDirectory)require(HomePrivateStage::allocate(j,!QFileInfo(dest).fileName().startsWith('.')),"无法建立私有成片暂存目录。");
        else j["stageFile"] = QDir(dir).filePath(".ant-" + id + ".mp4");
        j["exportDocument"] = doc;
    }
    // A leftover staging file without a successful native renderer receipt
    // is not an output. Reserve a different unique path; do not overwrite
    // or publish an unproved file possibly left by a crash.
    if(localDirectory&&j.value("homeDirectoryRenderProof").toObject().isEmpty()&&
        (!j.contains(HomePrivateStage::key())||QFileInfo::exists(j.value("stageFile").toString())))
        require(HomePrivateStage::allocate(j,j.contains(HomePrivateStage::key())?HomePrivateStage::visibilityRequired(j):!QFileInfo(dest).fileName().startsWith('.')),
            "无法建立私有成片暂存目录。");
    const QString staged = j["stageFile"].toString();
    j["phase"] = "导出成片";
    j["progress"] = .88;
    updateJob(j);
    if (!localDirectory&&QFileInfo::exists(dest) && !j["fingerprint"].toString().isEmpty() &&
        fingerprint(dest) == j["fingerprint"].toString()) {
        finishJob(j);
        return;
    }
    auto publish = [this, id, dest, staged, localDirectory, dispatch = epochs.value(id)](bool renderedNow = false) {
        if (!activeJobs.contains(id) || epochs.value(id) != dispatch) return;
        auto job = db.get("jobs", id);
        require(localDirectory == HomeDirectoryBatch::requested(job) && job.value("stageFile") == staged &&
                !QFileInfo(staged).isSymLink(), "暂存成片已变化");
        const auto binding = localDirectory ? QString{} : stagedTagBinding(id, staged);
        if (!localDirectory) {
            // No legacy stage is silently promoted by probing its duration.
            // New exports still work on volumes without stable native stamps,
            // but those stages cannot be resumed after interruption.
            require(renderedNow || (!binding.isEmpty() && job.value("stagedTagBinding") == binding),
                    "旧暂存未核验，请重新导出");
            if (binding.isEmpty()) job.remove("stagedTagBinding");
            else job["stagedTagBinding"] = binding;
        } else {
            const auto pid=job.value("projectId").toString();
            const auto seal=job.value("homeDirectoryRenderProof").toObject();
            require(seal.value("renderedTagPolicy") == renderedTagPolicy, "旧暂存未核验，请重新导出");
            require(seal.value("stageFile")==staged&&seal.value("sha256").toString().size()==64&&
                seal.value("stageOwner")==HomePrivateStage::sealIdentity(job)&&
                seal.value("objectStamp")==ProposalSourceProof::nativeFileStamp(staged)&&seal.value("fileIdentity")==fingerprint(staged),
                "待发布成片字节证明已变化。");
            require(HomeScope::childCurrent(db,job)&&HomeDirectoryBatch::outputLocationCurrent(job)&&HomeDirectoryBatch::receiptCurrent(db,job,db.get("documents",pid),HomeDirectoryBatch::speechStep(job))&&
                job.value("homeDirectoryInput").toObject().value("intent").toObject().value("export").toBool()&&
                HomePrivateStage::destinationNamespace(job,dest)&&HomePrivateStage::stageNamespace(job,staged),
                "目录成片或原片已变化，未发布。");
        }
        auto info = MediaEngine::probe(staged);
        require(info["durationMs"].toInteger() > 0, "导出文件校验失败");
        job["fingerprint"] = fingerprint(staged);
        require(!job["fingerprint"].toString().isEmpty(), "无法读取导出文件");
        QString output = dest;
        if (QFileInfo::exists(output) || (HomeDirectoryBatch::requested(job)&&QFileInfo(output).isSymLink()))
            output = freeExportPath(QFileInfo(dest).absolutePath(), QFileInfo(dest).completeBaseName());
        job["outputPath"] = output;
        updateJob(job);
        // A jobsChanged observer may synchronously pause/cancel this run.
        if (!activeJobs.contains(id) || epochs.value(id) != dispatch) return;
        if(localDirectory){
            const auto durable=db.get("jobs",id),seal=durable.value("homeDirectoryRenderProof").toObject();
            require(seal.value("renderedTagPolicy") == renderedTagPolicy &&
                activeJobs.contains(id)&&durable.value("status")=="running"&&HomeScope::childCurrent(db,durable)&&
                HomeDirectoryBatch::outputLocationCurrent(durable)&&
                seal.value("stageOwner")==HomePrivateStage::sealIdentity(durable)&&
                seal.value("objectStamp")==ProposalSourceProof::nativeFileStamp(staged)&&!QFileInfo(output).exists(),
                "成片移动前授权或文件已变化。");
            const auto moved=HomePrivateStage::publishNoClobber(durable,staged,output,seal.value("objectStamp").toString());
            if(moved==HomePrivateStage::PublishResult::MovedUnverified){
                // Native rename returned success but identity/visibility
                // postcondition failed. An output leaf may already exist.
                // Keep the exact attempted path and bytes, never delete or
                // silently repeat a second export from this ambiguous state.
                auto ambiguous=durable;ambiguous["homeDirectoryPublishAmbiguous"]=true;updateJob(ambiguous);
                if(activeJobs.contains(id))failJob(id,"成片移动后待人工核对。");return;
            }
            require(moved==HomePrivateStage::PublishResult::MovedVerifiedIdentity,"成片移动失败，可重试此步骤");
            queueAdvance(id);return; // verify renamed actual bytes, then terminal
        }
        const auto durable = db.get("jobs", id);
        require(activeJobs.contains(id) && durable.value("status") == "running" &&
                durable.value("stageFile") == staged && durable.value("outputPath") == output &&
                !QFileInfo(staged).isSymLink() && job.value("fingerprint") == fingerprint(staged) &&
                (binding.isEmpty() ? renderedNow : (durable.value("stagedTagBinding") == binding &&
                                                    stagedTagBinding(id, staged) == binding)),
                "暂存成片已变化");
        require(QFile::rename(staged, output), "成片移动失败，可重试此步骤");
        finishJob(job);
    };
    const auto hashOutput=[this,id,pid,publish](const QString&path,bool produced,bool renamed){
        const auto job=db.get("jobs",id),seal=job.value("homeDirectoryRenderProof").toObject();
        const auto docHash=ScopeEvidence::semanticHash(job.value("exportDocument").toObject());
        const auto inputHash=ScopeEvidence::snapshotHash(job.value("homeDirectoryInput").toObject());
        const QFileInfo file(path);
        require(!docHash.isEmpty()&&!inputHash.isEmpty()&&file.isFile()&&!file.isSymLink()&&
            HomePrivateStage::stageNamespace(job,job.value("stageFile").toString())&&
            (renamed?HomePrivateStage::finalNamespace(job,path):HomePrivateStage::stageNamespace(job,path))&&
            path==(renamed?job.value("outputPath").toString():job.value("stageFile").toString()),"成片核对范围已变化。");
        const auto signature=analysisFileSignature(path),stamp=ProposalSourceProof::nativeFileStamp(path),identity=fingerprint(path);
        const auto bytes=file.size();
        const QJsonObject descriptor{{"path",path},{"signature",signature},{"objectStamp",stamp},{"bytes",bytes}};
        require(!signature.isEmpty()&&!stamp.isEmpty()&&!identity.isEmpty()&&bytes>0,"成片文件待核对。");
        if(produced)require(seal.isEmpty()&&!renamed,"重复成片证明。");
        else require(seal.value("version")==1&&seal.value("jobId")==id&&seal.value("projectId")==pid&&
            seal.value("stageFile")==job.value("stageFile")&&seal.value("stageOwner")==HomePrivateStage::sealIdentity(job)&&
            seal.value("documentHash")==docHash&&seal.value("inputHash")==inputHash&&
            seal.value("bytes").toInteger(-1)==bytes&&seal.value("fileIdentity")==identity&&seal.value("sha256").toString().size()==64&&
            (renamed||seal.value("objectStamp")==stamp),"成片记录与实际文件不符。");
        auto monitor=std::make_shared<ProposalSourceProof::Monitor>();
        auto token=std::shared_ptr<std::atomic_bool>(monitor,&monitor->cancelled);
        const auto epoch=epochs.value(id);
        const auto stageOwner=job.value(HomePrivateStage::key());
        sourceAudioCancels.insert(id,token);
        auto *w=new QFutureWatcher<QJsonObject>(this);
        connect(w,&QFutureWatcherBase::finished,this,[this,id,pid,epoch,w,token,descriptor,docHash,inputHash,seal,produced,renamed,identity,publish,stageOwner]{
            const auto result=w->result();w->deleteLater();
            const auto currentToken=sourceAudioCancels.value(id)==token;
            if(currentToken)sourceAudioCancels.remove(id);
            if(!currentToken||epochs.value(id)!=epoch||!activeJobs.contains(id))return;
            try{
                auto job=db.get("jobs",id);
                const auto proof=result.value("proof").toObject().value("output").toObject();
                const auto path=descriptor.value("path").toString();
                require(result.value("ok").toBool()&&HomeDirectoryBatch::proofMatches(QJsonObject{{path,descriptor}},QJsonObject{{path,proof}})&&
                    job.value("status")=="running"&&job.value("stage")=="export"&&HomeScope::childCurrent(db,job)&&
                    HomeDirectoryBatch::outputLocationCurrent(job)&&HomeDirectoryBatch::receiptCurrent(db,job,db.get("documents",pid),HomeDirectoryBatch::speechStep(job))&&
                    docHash==ScopeEvidence::semanticHash(job.value("exportDocument").toObject())&&inputHash==ScopeEvidence::snapshotHash(job.value("homeDirectoryInput").toObject())&&
                    job.value("homeDirectoryRenderProof").toObject()==seal&&job.value(HomePrivateStage::key())==stageOwner&&
                    HomePrivateStage::stageNamespace(job,job.value("stageFile").toString())&&
                    (renamed?HomePrivateStage::finalNamespace(job,path):HomePrivateStage::stageNamespace(job,path))&&fingerprint(path)==identity&&
                    path==(renamed?job.value("outputPath").toString():job.value("stageFile").toString()),"成片完整字节或授权已变化。");
                if(produced){
                    const auto info=MediaEngine::probe(path);
                    require(info.value("durationMs").toInteger()>0,"已渲染成片不可读。");
                    job["homeDirectoryRenderProof"]=QJsonObject{{"version",1},{"renderedTagPolicy",renderedTagPolicy},
                        {"jobId",id},{"projectId",pid},{"stageFile",path},
                        {"documentHash",docHash},{"inputHash",inputHash},{"sha256",proof.value("sha256")},{"bytes",proof.value("bytes")},
                        {"fileIdentity",identity},{"objectStamp",proof.value("objectStamp")}};
                    if(job.contains(HomePrivateStage::key())) {
                        auto renderSeal=job.value("homeDirectoryRenderProof").toObject();
                        renderSeal["stageOwner"]=HomePrivateStage::sealIdentity(job);
                        job["homeDirectoryRenderProof"]=renderSeal;
                    }
                    updateJob(job);
                    if(!activeJobs.contains(id)||epochs.value(id)!=epoch)return;
                }else require(seal.value("sha256")==proof.value("sha256"),"成片完整字节与已渲染记录不符。");
                if(renamed){
                    job["homeDirectoryFinalProof"]=QJsonObject{{"path",path},{"sha256",proof.value("sha256")},{"objectStamp",proof.value("objectStamp")},{"bytes",proof.value("bytes")}};
                    finishJob(job);
                }else publish();
            }catch(const std::exception&e){if(activeJobs.contains(id)&&epochs.value(id)==epoch)failJob(id,QString::fromUtf8(e.what()));}
        });
        w->setFuture(QtConcurrent::run([descriptor,monitor]{
            return ProposalSourceProof::hash(QJsonObject{{"output",descriptor}},monitor,4LL*1024*1024*1024,true);
        }));
    };
    const auto seal=j.value("homeDirectoryRenderProof").toObject();
    if(localDirectory&&!seal.isEmpty()){
        if(HomePrivateStage::finalNamespace(j,dest)&&fingerprint(dest)==seal.value("fileIdentity").toString())hashOutput(dest,false,true);
        else if(QFileInfo::exists(staged)){
            require(seal.value("renderedTagPolicy") == renderedTagPolicy, "旧暂存未核验，请重新导出");
            hashOutput(staged,false,false);
        }
        else require(false,"已渲染成片找不到，停止自动重做。");
        return;
    }
    if (QFileInfo::exists(staged)) {
        if(localDirectory)require(false,"成片临时路径已被占用。");
        publish();
        return;
    }
    // On Windows hold local native directory handles against replacement
    // through the actual encoder/inner stage. POSIX path checks before and
    // after remain mandatory; this is not a same-user ACL.
    const auto stageLease=localDirectory?HomePrivateStage::rendererLease(j):std::shared_ptr<HomePrivateStage::RendererLease>{};
    require(!localDirectory||bool(stageLease),"成片暂存目录已变化。");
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
            [this, id, epoch, renderer, publish, localDirectory, hashOutput, staged, stageLease](const QString &rendered, const QString &err) {
                // Keep lease alive until the native renderer has finished.
                (void)stageLease;
                if (renderers.value(id) == renderer)
                    renderers.remove(id);
                renderer->deleteLater();
                if (epochs.value(id) != epoch || !activeJobs.contains(id))
                    return;
                try {
                    if (!err.isEmpty())
                        throw std::runtime_error(err.toStdString());
                    require(rendered == QFileInfo(staged).absoluteFilePath(), "暂存成片已变化");
                    if(localDirectory)hashOutput(staged,true,false);
                    else publish(true);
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
    const bool creative=job.contains("creativeIntentKey");
    const auto basis=creative?creativeBasis(job):QJsonObject{};
    const auto publication=creative?db.get("creativePublicationProofs",id):QJsonObject{};
    const auto beforeHash=ScopeEvidence::snapshotHash(original),scratchHash=ScopeEvidence::snapshotHash(draft);
    const auto pendingJob=job,storedPending=creative?QJsonObject{}:db.get("jobs",id);
    const auto legacyBasis=creative?QJsonObject{}:db.get(LegacyPublication::basisSpace,id);
    const auto epoch=epochs.value(id);
    if(!creative){
        require(activeJobs.contains(id)&&!shuttingDown&&storedPending["status"]=="running"&&
            storedPending["stage"]=="execute"&&storedPending["projectId"]==draftId&&
            storedPending["timelineRebuildTarget"]==target&&storedPending["scope"]==job["scope"]&&
            storedPending["messageId"]==job["messageId"]&&storedPending["prompt"]==job["prompt"]&&
            storedPending["legacyPublicationBasisHash"]==job["legacyPublicationBasisHash"]&&
            LegacyPublication::commandsHash(storedPending)==LegacyPublication::commandsHash(job)&&
            LegacyPublication::basisIdentity(job,legacyBasis),"重剪授权或步骤已变化，原草稿未改动");
    }
    // A clear/rebuild scratch may have deleted an existing role before
    // plan preparation. Check the owner's original public peers again
    // immediately before the publication transaction.
    DerivedAudioAuthority::verifyProtectedRows(DerivedAudioAuthority::ownerAuthority(job["prompt"].toString(),editIntent(job)),original,draft);
    if(creative){
        require(creativeStillCurrent(job),"原草稿授权已变化");
        require(publication["baseHash"]==basis["snapshotHash"],"原草稿核对记录不匹配");
        require(publication["draftHash"].toString().size()==64&&publication["draftHash"].toString()==scratchHash,"隔离草稿核对记录不匹配");
        require(CreativeAuthority::proofMatches(basis["sourceProof"].toObject(),publication["proof"].toObject()),"原片字节核对不匹配");
        require(CreativeAuthority::metadataCurrent(publication["descriptors"].toObject()),"原片状态已变化");
        require(publication["descriptors"].toObject()==CreativeAuthority::publicationDescriptors(basis,original,draft,directory),
            "最终草稿素材身份不匹配");
    }
    if(creative){
        require(CreativeAuthority::speechStudyCurrent(db,basis)&&publication["speechContractHash"]==basis["speechContractHash"],
            "发言观察记录已变，原草稿未改动");
        CreativeAuthority::verifyProtected(basis,original,draft);
        for(auto v:job["creativeGuideProtections"].toArray()){
            const auto record=v.toObject();
            const auto owner=db.get("chat/"+target,record["turnId"].toString());
            require(owner["role"]=="user"&&record["promptHash"]==ScopeEvidence::promptHash(owner["text"].toString()),
                "引导记录已变化");
            CreativeAuthority::verifyProtected(record["protection"].toObject(),record["base"].toObject(),draft);
        }
    }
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
        else if(!creative)assets.replace(index, value);
    }
    result["clips"] = clips;
    result["assets"] = assets;
    for (const auto *key : {"width", "height", "fps", "fpsAutomatic", "formatManual", "markers", "workRange", "exportSegments"}) {
        if (draft.contains(key)) result[key] = draft[key];
    }
    Edit::updateFrameRate(result);
    const auto patch = Edit::diff(original, result);
    require(!patch.isEmpty(),"草稿没有实际修改");
    result["revision"] = original["revision"].toInteger() + 1;
    result["updatedAt"] = nowISO();
    job["projectId"] = target;
    job.remove("timelineRebuildTarget");
    job["timelineRebuildPublished"] = true;
    if(creative){
        job["stage"]="creative_published";job["phase"]="草稿已核对";
        job["wantsExport"]=basis["exportAllowed"].toBool()&&job["wantsExport"].toBool()&&!job["creativeExportSuppressed"].toBool();job["outcomeVerified"]=true;
    }else{
        job["stage"]="legacy_published";job["phase"]="草稿待核对";
        // Only the durable public publication receipt may establish final
        // completion. The scratch's own verification remains private.
        job.remove("outcomeVerified");
    }
    // Step receipts were written in the isolated draft. Seal the actual
    // newly published text in the original project's publication transaction,
    // rather than pretending draft step receipts belong to the final project.
    const auto publishedText = job["sourceStudy"].toBool() ? SpeechEvidence::textWriteReceipt(patch) : QJsonObject{};
    if(!publishedText.isEmpty())job["factTextReceiptSource"]=draftId;
    job["verifiedRevision"] = result["revision"];
    job["updatedAt"] = nowISO();
#ifdef Q_OS_MACOS
    const ManualSavedOutputMutationGuard snapshotBoundary(this, this->current.value("id") == target);
#endif
    db.transaction([&] {
        const auto nowOriginal=db.get("documents",target),nowDraft=db.get("documents",draftId);
        require(nowOriginal["revision"]==original["revision"]&&nowDraft["revision"]==draft["revision"]&&
            ScopeEvidence::snapshotHash(nowOriginal)==beforeHash&&ScopeEvidence::snapshotHash(nowDraft)==scratchHash,
            "原草稿或隔离草稿在保存前发生变化");
        QJsonObject scratchProof;
        if(!creative){
            require(activeJobs.contains(id)&&!shuttingDown&&epochs.value(id)==epoch&&
                db.get("jobs",id)==storedPending,"重剪已取消或步骤发生变化");
            scratchProof=LegacyPublication::scratchProof(db,pendingJob,nowDraft,legacyBasis);
            require(!scratchProof.isEmpty(),"隔离草稿实际写入记录待核对，原草稿未改动");
        }
        if(creative){
            require(beforeHash.size()==64&&scratchHash.size()==64&&!db.applied("creative/publish/"+id)&&
                CreativeAuthority::matches(basis,nowOriginal,job["messageId"].toString(),job["prompt"].toString())&&
                db.get("creativePublicationProofs",id)==publication&&
                db.get("projects",target)["trashedAt"].toString().isEmpty()&&
                CreativeAuthority::metadataCurrent(publication["descriptors"].toObject()),"原片或原草稿授权已失效");
            db.put("creativePublicationReceipts",id,QJsonObject{{"version",1},{"jobId",id},{"projectId",target},
                {"key",job["creativeIntentKey"]},{"beforeHash",beforeHash},{"afterHash",ScopeEvidence::snapshotHash(result)},
                {"baseRevision",original["revision"]},{"afterRevision",result["revision"]},{"scratchHash",scratchHash},
                {"sourceProof",publication["proof"]},{"exportAllowed",basis["exportAllowed"]},{"speechContractHash",basis["speechContractHash"]}});
            db.markApplied("creative/publish/"+id);
            db.erase("creativePublicationProofs",id);
            auto compact=basis;compact.remove("sourceDescriptors");compact.remove("sourceProof");compact["state"]="published";
            db.put("creativeIntentBases",job["creativeIntentKey"].toString(),compact);
            job.remove("creativeGuideProtections");
        }
        db.saveDocument(result);
        db.record(target, "AI", QStringLiteral("用原片重剪时间线"), id, patch);
        if(!creative){
            const auto receipt=LegacyPublication::receipt(db,pendingJob,legacyBasis,scratchProof,original,result,patch);
            require(!receipt.isEmpty(),"重剪保存记录待核对，原草稿未改动");
            db.put(LegacyPublication::receiptSpace,id,receipt);
            db.markApplied(LegacyPublication::appliedKey(id));
        }
        if(!publishedText.isEmpty())db.put("factTextPublications",target+"/"+id,publishedText);
        db.discardTimelineDraft(draftId);
        db.put("jobs", id, job);
        db.put("jobHeads", id, jobSummary(job));
        // Recheck actual saved history/doc/source stamps in this transaction
        // before COMMIT. Any mismatch rolls back both public save and
        // receipt, including the deletion of the isolated draft.
        if(!creative)require(activeJobs.contains(id)&&!shuttingDown&&epochs.value(id)==epoch&&
            LegacyPublication::current(db,job),"重剪结果或原片在保存前发生变化");
    });
    persisted = true;
    refreshProject(target, true, result);
    Diagnostics::record("timeline_rebuild.published", {{"jobId", Diagnostics::id(id)}, {"projectId", Diagnostics::id(target)},
        {"revision", result["revision"]}, {"pictureEndMs", Edit::filmEnd(result)}, {"shotCount", pictures}, {"narrationCount", narration}});
}

bool Studio::verifyRequestedOutcome(QJsonObject &j) {
    const auto id=j["id"].toString(),pid=j["projectId"].toString();
    const auto ownerAuthority=db.get("chat/"+j.value("scope").toString(),j.value("messageId").toString());
    const auto exclusive=OwnerAuthorityExclusive::family(j,ownerAuthority);
    using Family=OwnerAuthorityExclusive::Family;
    if(exclusive==Family::Conflict||
       (exclusive==Family::RoleComposition&&(!j.value("roleCompositionV2OwnerGrant").isObject()||j.value("roleCompositionV2OwnerGrant")!=ownerAuthority.value("roleCompositionV2OwnerGrant")))||
       (exclusive==Family::MixedComposition&&(j.value("mixedCompositionVersion")!=1||ownerAuthority.value("mixedCompositionVersion")!=1))){
        j.remove("outcomeVerified");j["outcomeNotVerified"]=true;j["outcomePartial"]=db.hasRoundEdits(pid,id);
        j["wantsExport"]=false;updateJob(j);failJob(id,"本轮授权冲突或未完成。");return false;
    }
    if(exclusive==Family::Compound){
        const auto monitor=pendingProposalProofs.value("compound/"+id);
        if(monitor&&!monitor->cancelled.load()&&scope()==pid&&activeJobs.contains(id)&&
           (LegacyCompoundCommit::standardMarked(j,ownerAuthority)?monitor->ownerAdmissionHash==
               ScopeEvidence::snapshotHash(j.value(LegacyCompoundCommit::standardKey).toObject()):monitor->ownerAdmissionHash.isEmpty())&&
           LegacyCompoundCommit::committed(db,j)){
            j["outcomeVerified"]=true;j.remove("outcomeNotVerified");j.remove("outcomePartial");j["wantsExport"]=false;return true;
        }
        j.remove("outcomeVerified");j["outcomeNotVerified"]=true;j["outcomePartial"]=db.hasRoundEdits(pid,id);
        j["wantsExport"]=false;updateJob(j);failJob(id,"多片段保存结果待核对。");return false;
    }
    if(exclusive==Family::RoleComposition){
        if(roleCompositionV2Committed(j)){
            j["outcomeVerified"]=true;j.remove("outcomeNotVerified");j.remove("outcomePartial");
            j["wantsExport"]=false;j["verifiedEditing"]=true;j["verifiedRevision"]=db.get("documents",pid).value("revision");return true;
        }
        j.remove("outcomeVerified");j["outcomeNotVerified"]=true;j["outcomePartial"]=db.hasRoundEdits(pid,id);
        j["wantsExport"]=false;updateJob(j);failJob(id,"素材编排结果待核对。");return false;
    }
    if(exclusive==Family::MixedComposition){
        if(selectedPlanReserved(id)?selectedPlanCommitted(j):mixedCompositionCommitted(j)){
            j["outcomeVerified"]=true;j.remove("outcomeNotVerified");j.remove("outcomePartial");
            j["wantsExport"]=false;return true;
        }
        j.remove("outcomeVerified");j["outcomeNotVerified"]=true;j["outcomePartial"]=db.hasRoundEdits(pid,id);
        j["wantsExport"]=false;updateJob(j);failJob(id,"素材编排结果待核对。");return false;
    }
    if(FiniteTiming::requested(j)){
        if(j.value("index")==1&&FiniteTiming::committed(db,j)){
            j["outcomeVerified"]=true;j.remove("outcomeNotVerified");j.remove("outcomePartial");j["wantsExport"]=false;return true;
        }
        j.remove("outcomeVerified");j["outcomeNotVerified"]=true;j["outcomePartial"]=db.hasRoundEdits(pid,id);j["wantsExport"]=false;updateJob(j);failJob(id,"片段保存记录待核对。");return false;
    }
    if(FiniteArtifact::requested(j)){
        if(j.value("index")==1&&FiniteArtifact::committed(db,j)){
            j["outcomeVerified"]=true;j.remove("outcomeNotVerified");j.remove("outcomePartial");j["wantsExport"]=false;return true;
        }
        j.remove("outcomeVerified");j["outcomeNotVerified"]=true;j["outcomePartial"]=db.hasRoundEdits(pid,id);
        j["wantsExport"]=false;updateJob(j);failJob(id,"标签保存记录待核对。");return false;
    }
    if(HomeDirectoryBatch::requested(j)){
        const auto doc=db.get("documents",pid);
        if(HomeScope::childCurrent(db,j)&&j.value("index").toInt(-1)==1&&j.value("commands").toArray().size()==1&&
           HomeDirectoryBatch::receiptCurrent(db,j,doc,HomeDirectoryBatch::speechStep(j))){
            j["outcomeVerified"]=true;j.remove("outcomeNotVerified");j.remove("outcomePartial");return true;
        }
        j["outcomeNotVerified"]=true;j["outcomePartial"]=db.hasRoundEdits(pid,id);updateJob(j);
        failJob(id,"目录批量实际保存待核对，未继续导出。");return false;
    }

    if(sourceFreshRequired(j)){
        const auto commands=j.value("commands").toArray();
        const auto cmd=commands.size()==1?commands.first().toObject():QJsonObject{};
        const auto step=id+"/"+cmd.value("stepId").toString();
        const auto proof=db.get("scopedWriteReceipts",step),actual=db.get("documents",pid);
        if(commands.size()!=1||j.value("index")!=1||!sourceFreshReceipt(db,j,cmd,proof)||
           !db.applied(step)||!db.applied("delta/"+pid+"/"+step)||!db.hasRoundEdits(pid,id)||
           proof.value("afterHash")!=ScopeEvidence::snapshotHash(actual)||proof.value("afterRevision")!=actual.value("revision")){
            j.remove("outcomeVerified");j["outcomeNotVerified"]=true;j["outcomePartial"]=db.hasRoundEdits(pid,id);
            j["wantsExport"]=false;updateJob(j);failJob(id,QStringLiteral("原片核对保存记录待核实。"));return false;
        }
    }
    if(SelectedStyleComposition::requested(j)&&
       !SelectedStyleComposition::reviewCurrent(db,j,db.get("documents",pid))){
        j.remove("outcomeVerified");j["outcomeNotVerified"]=true;j["outcomePartial"]=db.hasRoundEdits(pid,id);
        j["wantsExport"]=false;updateJob(j);failJob(id,"主画面缩短结果待核对。");return false;
    }
    if(malformedLocalProjectAuthority(j,true)){
        j.remove("outcomeVerified");j["outcomeNotVerified"]=true;j["outcomePartial"]=db.hasRoundEdits(j.value("scope").toString(),id);
        j["wantsExport"]=false;updateJob(j);failJob(id,QStringLiteral("项目授权待核对，无法确认完成。"));return false;
    }
    if(LegacyPublication::published(j)){
        // A scratch step does not become a public delta. Verify the one
        // actual public history transaction, including native inverse and
        // forward replay, before any generic optimistic outcome shortcut.
        if(LegacyPublication::current(db,j)){
            j["outcomeVerified"]=true;j.remove("outcomeNotVerified");j.remove("outcomePartial");j.remove("outcomeMissing");return true;
        }
        j.remove("outcomeVerified");j["outcomeNotVerified"]=true;
        const bool saved=!pid.isEmpty()&&pid==j["scope"]&&db.hasRoundEdits(pid,id);
        j["outcomePartial"]=saved;j["wantsExport"]=false;
        j["reply"]=saved?QStringLiteral("本轮已保存，当前结果待核对。"):QStringLiteral("本轮重剪未核实。");
        updateJob(j);failJob(id,saved?QStringLiteral("本轮已有保存，待核对。"):QStringLiteral("重剪保存记录待核对，不重复应用。"));return false;
    }
    if(ProviderWholeScope::pending(j)||ProviderWholeScope::guardedVisual(db,j)){
        const auto actual=db.get("documents",pid);
        const auto proof=ProviderWholeScope::current(db,j,actual);
        auto spec=ProviderWholeScope::nativeConstraints(db,j,actual);
        if(spec.value("semanticReview").toBool()&&j.value("providerWholeTextReview").toBool()){
            spec["requireFactSamples"]=true;
            spec["factSamples"]=ProviderRequest::wholeFactSamples(db,j,spec.value("observedRanges").toObject());
        }
        if(WholePurpose::measuredToneSlots(spec)){
            spec["requireNativeSlotTones"]=true;
            spec["nativeSlotToneFacts"]=ProviderRequest::wholeNativeSlotTones(db,j,spec.value("observedRanges").toObject());
        }
        QJsonObject initial;
        QString error;
        try{
            require(!proof.isEmpty()&&!spec.isEmpty()&&ProviderWholeScope::nativeRoundCurrent(db,j,actual,proof,&initial)&&
                j.value("savedTimelineEdit").toBool()&&db.hasRoundEdits(pid,id)&&
                ProviderWholeScope::pictureHash(actual)!=proof.value("pictureHash").toString(),"没有核对到实际保存的成片");
            WholePurpose::verifyPicture(spec,initial,actual);
            if(j.contains("singleVisionAtSend")){
                const auto list=j.value("commands").toArray(),rows=actual.value("clips").toArray();
                require(list.size()==1&&j.value("index").toInt(-1)==1&&initial.value("assets")==actual.value("assets")&&
                        initial.value("name")==actual.value("name")&&initial.value("clips").toArray().isEmpty(),
                        "本轮画面保存记录待核对");
                const auto planned=list.first().toObject().value("segments").toArray();
                require(rows.size()==planned.size()&&!rows.isEmpty(),"本轮画面数量待核对");
                qint64 at=0;
                for(qsizetype i=0;i<rows.size();++i){
                    const auto c=rows.at(i).toObject(),a=planned.at(i).toObject();
                    require(c.value("assetId")==a.value("assetId")&&c.value("inMs")==a.value("inMs")&&
                            c.value("durationMs")==a.value("durationMs")&&c.value("startMs").toInteger(-1)==at&&
                            c.value("track")=="video"&&c.value("videoLane").toString().isEmpty()&&
                            c.value("speed").toDouble(1)==1&&c.value("volume").toDouble(1)==1&&
                            !c.value("disabled").toBool()&&!c.value("audioDetached").toBool()&&!c.contains("transition"),
                            "本轮画面时码或声音待核对");
                    at+=c.value("durationMs").toInteger();
                }
            }
            if(spec.value("emptyCreativeV2")==true){
                const auto commands=j.value("commands").toArray();
                const auto cmd=commands.size()==1?commands.first().toObject():QJsonObject{};
                const auto step=id+"/"+cmd.value("stepId").toString();const auto receipt=db.get("wholeStyleWriteReceipts",step);
                const auto round=db.get("wholeStyleRounds",id);
                require(commands.size()==1&&j.value("index").toInt()==1&&!cmd.value("stepId").toString().isEmpty()&&
                    receipt.value("afterHash")==ScopeEvidence::snapshotHash(actual)&&receipt.value("afterRevision")==actual.value("revision")&&
                    receipt.value("beforeHash")==proof.value("emptyCreativeBeforeHash")&&receipt.value("beforeRevision")==proof.value("revision")&&
                    receipt.value("commandHash")==ScopeEvidence::snapshotHash(without(cmd,{"stepId"}))&&receipt.value("projectId")==pid&&receipt.value("jobId")==id&&
                    round.value("proofHash")==receipt.value("proofHash")&&receipt.value("proofHash")==ScopeEvidence::snapshotHash(proof)&&
                    db.applied(step)&&db.applied("delta/"+pid+"/"+step)&&WholePurpose::emptyCreativeResult(spec,initial,actual,cmd),
                    "本轮实际编排保存记录待核对");
                if(SourceUnderstandingPlanProof::marked(db,j))
                    require(receipt.value("sourceUnderstandingPlanSeal")==spec.value("sourceUnderstandingPlanSeal")&&
                        sourceUnderstandingPlanPostVerified(j,actual),"已保存草稿，原片或结果待核对。");
                if(spec.contains("binGeometry")){
                    auto initialHashDoc=initial;initialHashDoc["revision"]=proof.value("revision");
                    const auto descriptors=BinGeometryProof::descriptors(proof,actual);
                    require(receipt.value("binGeometry")==spec.value("binGeometry")&&
                        receipt.value("geometryBeforeHash")==TypedIntent::fingerprint(initialHashDoc)&&
                        receipt.value("geometryAfterHash")==TypedIntent::fingerprint(actual)&&
                        BinGeometryProof::matches(descriptors,receipt.value("geometrySourceProof").toObject()),
                        "画布或原片保存记录待核对");
                }
                j["outcomeVerified"]=true;j["wantsExport"]=false;
                j["reply"]=QStringLiteral("已保存主画面草稿，共 %1 个镜头。").arg(actual.value("clips").toArray().size());
                const auto owner=db.get("chat/"+pid,j.value("messageId").toString());
                if(owner.contains("recognizedCreativeOwner")){
                    j["creativeGoalVerified"]=false;
                    j["reply"]="已保存草稿，选材经模型复检，效果待确认。";
                }
                if(owner.contains("recognizedWholeVisualAtSend")){
                    // Actual native edit/receipt is verified; artistic
                    // suitability and inferred factual meaning are not.
                    j["creativeGoalVerified"]=false;
                    if(spec.value("creativeGoalOnly")==true)
                        j["reply"]="已保存主画面草稿，选材效果待确认。";
                }
                return true;
            }
            if(spec.value("semanticReview").toBool()){
                const auto receipt=j.value("providerWholeReviewReceipt").toObject();
                require(receipt.value("version")==1&&receipt.value("jobId")==id&&receipt.value("projectId")==pid&&
                    receipt.value("ownerHash")==proof.value("ownerHash")&&receipt.value("revision")==actual.value("revision")&&
                    receipt.value("snapshotHash")==ScopeEvidence::snapshotHash(actual)&&receipt.value("evidenceHash").toString().size()==64&&
                    (receipt.value("mode")=="facts"||receipt.value("mode")=="visual"),"成片的选材或顺序尚未实际复检");
                if(spec.value("semanticSlots").isArray())require(
                    WholePurpose::verifySlotAssignments(spec,actual,receipt.value("slotAssignments").toArray()),
                    "成片语义选段的独立实际顺序证明不足");
            }
            if(spec.value("noExport").toBool())j["wantsExport"]=false;
        }catch(const std::exception&e){error=QString::fromUtf8(e.what());}
        if(!error.isEmpty()){
            j["outcomeNotVerified"]=true;j["outcomePartial"]=db.hasRoundEdits(pid,id);j["wantsExport"]=false;
            updateJob(j);failJob(id,error);return false;
        }
    }
    // A current owner imperative missed by the routing grammar must not
    // finish solely because a provider returned prose or an optimistic
    // flag. Require durable active AI edit history plus actual native
    // per-step delta markers; do not broaden native command admission.
    if(terminalOnlyOwnerEdit(db,j)&&!j.contains("typedIntentKey")&&!j.contains("localProjectAtSend")&&
       !j.contains("localProjectCommand")&&!j["analysisOnly"].toBool()&&!j["manualTechnical"].toBool()&&
       !j["nameFromContent"].toBool()&&!j["exportOnlyIntent"].toBool()&&j["exportSliceCount"].toInt()<2){
        QSet<QString> actualSteps;
        const auto excluded=j.value("outcomeExcludedSteps").toArray();
        for(const auto &entry:j.value("commands").toArray()){
            const auto c=entry.toObject();const auto sid=c.value("stepId").toString();
            if(sid.isEmpty()||excluded.contains(sid)||!EditPlan::timelineCommand(c.value("type").toString()))continue;
            const auto step=id+"/"+sid;
            if(db.applied(step)&&db.applied("delta/"+pid+"/"+step))actualSteps.insert(sid);
        }
        if(!db.hasActiveAIRoundEdits(pid,id,actualSteps.size())){
            j.remove("outcomeVerified");j["outcomeNotVerified"]=true;j["outcomePartial"]=db.hasRoundEdits(pid,id);j["wantsExport"]=false;
            j["reply"]=j["outcomePartial"].toBool()?QStringLiteral("已有保存，结果待核对。"):QStringLiteral("本轮未执行剪辑。");
            updateJob(j);failJob(id,j.value("reply").toString());return false;
        }
    }
    // Typed intent has its own exact verified postconditions and no-op path.
    // Management, media observations, file exports and technical tasks own
    // distinct artifact/result contracts; no timeline delta is mandatory.
    if(j.contains("typedIntentKey")||j.contains("localProjectAtSend")||j.contains("localProjectCommand")||
        pid.isEmpty()||j["manager"].toBool()||j["analysisOnly"].toBool()||
        j["manualTechnical"].toBool()||j["nameFromContent"].toBool()||j["exportOnlyIntent"].toBool()||
        j["exportSliceCount"].toInt()>1||j["outcomeVerified"].toBool())return true;
    // The exact grammar consumed the complete owner turn. Its durable
    // native transaction receipt, not a broad mention of preservation in
    // the prompt, establishes completion of this particular command.
    if(j.value("scopeAtSend").toObject().value("exactLegacyRequired").toBool()){
        const auto binding=j.value("scopeAtSend").toObject();const auto steps=j.value("scopeBoundSteps").toArray();
        const auto actual=db.get("documents",pid),owner=db.get("chat/"+pid,j.value("messageId").toString());
        bool valid=steps.size()==1&&j.value("commands").toArray().size()==1&&j.value("index").toInt()==1&&
            j.value("scope")==pid&&owner.value("role")=="user"&&owner.value("id")==j.value("messageId")&&owner.value("text")==j.value("prompt")&&
            binding.value("projectId")==pid&&binding.value("messageId")==j.value("messageId")&&
            binding.value("promptHash")==ScopeEvidence::promptHash(j.value("prompt").toString())&&db.hasRoundEdits(pid,id);
        if(valid){
            const auto step=steps.first().toObject(),command=step.value("command").toObject();const auto sid=step.value("stepId").toString();
            const auto receipt=db.get("scopedWriteReceipts",id+"/"+sid);
            const auto nativeCmd=j.value("commands").toArray().first().toObject();
            const auto row=ScopeEvidence::referenceRow(actual,command.value("clipId").toString());
            const auto history=db.history(pid,1,false);
            valid=step.value("exactLegacy").toBool()&&!sid.isEmpty()&&nativeCmd.value("stepId")==sid&&
                without(nativeCmd,{"stepId"})==command&&binding.value("exactLegacyPlan").toObject().value("command")==command&&
                db.applied(id+"/"+sid)&&db.applied("delta/"+pid+"/"+id+"/"+sid)&&receipt.value("projectId")==pid&&receipt.value("stepId")==sid&&
                receipt.value("beforeRevision")==binding.value("revision")&&receipt.value("beforeHash")==binding.value("snapshotHash")&&
                receipt.value("afterRevision").toInteger(-1)==receipt.value("beforeRevision").toInteger(-3)+1&&
                receipt.value("afterRevision")==actual.value("revision")&&receipt.value("afterHash")==ScopeEvidence::snapshotHash(actual)&&
                receipt.value("exactOwnerTurn")==j.value("messageId")&&receipt.value("exactPromptHash")==binding.value("promptHash")&&
                receipt.value("exactResultHash")==step.value("exactResultHash")&&step.value("exactResultHash").toString().size()==64&&
                receipt.value("sourceIdentity")==binding.value("exactLegacyPlan").toObject().value("sourceIdentity")&&
                receipt.value("sourceIdentity").toString().size()==64&&
                (command.value("type")=="remove"||receipt.value("sourceIdentity")==LegacyScoped::sourceIdentity(actual,row))&&
                history.size()==1&&history.first().toObject().value("roundId")==id&&history.first().toObject().value("actor")=="AI"&&
                !history.first().toObject().value("undone").toBool();
            const auto rows=receipt.value("exactResultRows").toArray(),clips=actual.value("clips").toArray();
            const auto at=indexOfId(clips,command.value("clipId").toString());
            if(command.value("type")=="remove")valid&=LegacyScoped::removalResultCurrent(binding,step,receipt,actual);
            else valid&=rows.size()==(command.value("type")=="split"?2:1)&&at>=0&&at+rows.size()<=clips.size();
            if(valid&&command.value("type")!="remove")for(qsizetype i=0;i<rows.size();++i){
                const auto expected=rows.at(i).toObject(),r=clips.at(at+i).toObject();
                valid&=expected.value("id")==r.value("id")&&expected.value("rowHash")==ScopeEvidence::snapshotHash(r);
            }
        }
        if(valid){j["outcomeVerified"]=true;j.remove("outcomeNotVerified");j.remove("outcomePartial");return true;}
        j["outcomeNotVerified"]=true;j["outcomePartial"]=db.hasRoundEdits(pid,id);j["wantsExport"]=false;
        updateJob(j);failJob(id,QStringLiteral("片段保存结果待核对。"));return false;
    }
    if(j["filmVersion"]==1 && j["effectsOnly"].toBool() && j["effectReviewedNoChange"].toBool() &&
       j["commands"].toArray().isEmpty() && j["filmScanned"].toBool() && ownerAuthority["filmJob"]==id &&
       j["filmRevision"]==db.get("documents",pid)["revision"] && !db.hasRoundEdits(pid,id)){
        j["outcomeVerified"]=true;
        return true;
    }
    QJsonArray expected=j["expectedOutcomeEffects"].toArray();
    if(!j["expectedOutcomeEffects"].isArray()){
        // Older jobs never inherit a fabricated planner result. Reconstruct
        // expectation from actual owner request, not the reply text.
        const auto doc=db.get("documents",pid);
        const auto e=EditOutcome::expected(editIntent(j),!doc["clips"].toArray().isEmpty());
        for(const auto &v:e)expected.append(v);
    }
    const auto publicProject=j["timelineRebuildTarget"].toString(pid);
    auto musicAuthority=j["importedMusicAuthority"].toObject();
    // Old persisted plans may have delta markers but no authenticated
    // imported-audio receipt. Reconstruct indication of the owner goal,
    // never retroactively recognize an arbitrary audio row as its result.
    if(musicAuthority.isEmpty())musicAuthority=MusicPlacement::authority(editIntent(j),db.get("documents",publicProject));
    const bool exactMusic=!musicAuthority.isEmpty();
    if(exactMusic&&!expected.contains("sound"))expected.append("sound");
    if(expected.isEmpty()){
        // An honestly commandless clarification is not a completed owner
        // edit. Older lexical effect classification can miss an unsupported
        // present predicate. Independent clause structure requires actual
        // native delta evidence in an explicitly focused edit; it grants no
        // new permission to plan or write. Pure consultations still finish.
        const auto prompt=editIntent(j);
        const auto doc=db.get("documents",publicProject);
        const auto route=OwnerRoute::inspect(prompt);
        using A=ClauseCertificate::Act;
        const bool currentEdit=route.turn.complete&&std::any_of(route.turn.spans.cbegin(),route.turn.spans.cend(),
            [](const auto &span){return span.act==A::EditNow;});
        const auto scope=ScopeEvidence::inspect(prompt,!doc["clips"].toArray().isEmpty());
        const bool focused=scope.scoped||route.kind==OwnerRoute::Kind::Finite||route.kind==OwnerRoute::Kind::WholeCandidate||
            LegacyGrammar::candidate(prompt);
        const bool certified=TurnExecutionContract::presentEdit(j.value("turnExecutionContract").toObject());
        if(!certified&&(!currentEdit||!focused||doc["clips"].toArray().isEmpty()))return true;
        bool actual=false;
        const auto excluded=j["outcomeExcludedSteps"].toArray();
        for(const auto &value:j["commands"].toArray()){
            const auto cmd=value.toObject();const auto sid=cmd["stepId"].toString();
            if(sid.isEmpty()||excluded.contains(sid)||!EditPlan::timelineCommand(cmd["type"].toString()))continue;
            const auto step=id+"/"+sid;
            actual|=db.applied(step)&&db.applied("delta/"+pid+"/"+step);
        }
        if(actual)return true;
        j["outcomeNotVerified"]=true;j["outcomePartial"]=db.hasRoundEdits(publicProject,id);
        j["reply"]=QStringLiteral("本轮未完成剪辑，请明确操作范围。");
        updateJob(j);failJob(id,QStringLiteral("现有片段待核对，未修改。"));return false;
    }
    QSet<QString> satisfied;
    if(exactMusic&&j["importedMusicAuthority"].toObject()==musicAuthority&&
        musicAuthority["ownerHash"]==ScopeEvidence::promptHash(editIntent(j))&&musicAuthority["projectId"]==publicProject&&
        MusicPlacement::actualProof(db,j,musicAuthority,db.get("documents",pid)))satisfied.insert("sound");
    // A whole-film duration goal can legitimately be met by removing a
    // shot, assembling, trimming, or combining them. Prove the actual
    // picture length and a picture delta rather than demand a particular
    // operation spelling. Precise individual clip contracts remain strict.
    bool creativeDurationMet=false;QJsonArray originalPictures;
    if(j.contains("creativeIntentKey")&&!j["timelineRebuildPublished"].toBool()&&j["timelineRebuildTarget"].isString()){
        const auto before=db.get("documents",j["timelineRebuildTarget"].toString());
        const auto after=db.get("documents",pid);
        const auto pictures=[](const QJsonObject&doc){QJsonArray rows;for(auto v:doc["clips"].toArray())
            if(v.toObject()["track"]=="video")rows.append(v);return rows;};
        originalPictures=pictures(before);
        const auto goal=CreativeAuthority::durationGoal(editIntent(j));
        const auto measured=Edit::filmEnd(after);
        creativeDurationMet=goal.second>0&&measured>=goal.first&&measured<=goal.second&&originalPictures!=pictures(after);
    }
    const auto excluded=j["outcomeExcludedSteps"].toArray();
    for(const auto &entry:j["commands"].toArray()){
        const auto cmd=entry.toObject();const auto sid=cmd["stepId"].toString(),type=cmd["type"].toString();
        if(sid.isEmpty()||excluded.contains(sid)||!EditPlan::timelineCommand(type))continue;
        const auto step=id+"/"+sid;
        if(!db.applied(step)||!db.applied("delta/"+pid+"/"+step))continue;
        for(const auto &want:expected){
            const auto family=want.toString();
            if(family=="sound"&&exactMusic)continue;
            if(EditOutcome::satisfies(family,type)||(family=="trim"&&creativeDurationMet&&EditPlan::pictureCommand(cmd,originalPictures)))
                satisfied.insert(family);
        }
    }
    QJsonArray missing;
    for(const auto &want:expected)if(!satisfied.contains(want.toString()))missing.append(want);
    if(missing.isEmpty()){
        j["outcomeVerified"]=true;
        return true;
    }
    // Any actual partial saved change is reported as such; no unverified
    // plan reply, unrelated rename, cached analysis or stale prior step can
    // mark this request complete, or automatically export its unchanged draft.
    j["outcomeNotVerified"]=true;j["outcomeMissing"]=missing;
    // A native scratch delta is not a visible project save. The public
    // project/round history is the only partial-success authority here.
    const bool publicSaved=db.hasRoundEdits(publicProject,id);
    j["outcomePartial"]=publicSaved;
    j["reply"]=publicSaved?QStringLiteral("已有修改，要求尚未完成。"):QStringLiteral("本轮未完成剪辑。");
    updateJob(j);
    failJob(id,publicSaved?QStringLiteral("已有修改保存，请核对未完成要求。"):
        exactMusic?QStringLiteral("指定配乐尚未核实，请核对要求。"):QStringLiteral("本轮未完成剪辑，请明确操作范围。"));
    return false;
}

void Studio::finishJob(QJsonObject j) {
    const auto voiceId=j.value("id").toString();
    // A reserved native plan finishes only from its reviewed apply frame.
    // A generic or stale job cannot complete or abort that other owner.
    if (j.contains("ordinarySelectedPlanVersion") ||
        (j.value("stage") == "multirole_native_committed" && selectedPlanReserved(voiceId))) return;
    const bool voiceGain=SelectedVoiceGain::marked(j);
    const auto voiceEpoch=epochs.value(voiceId);
    const auto canFinishVoice=[&]{
        if(!voiceGain)return true;
        const auto live=db.get("jobs",voiceId);
        return !shuttingDown&&activeJobs.contains(voiceId)&&epochs.value(voiceId)==voiceEpoch&&
            live.value("status")=="running"&&live.value("stage")=="execute"&&live.value("index")==1&&
            live.value("scopeAtSend")==j.value("scopeAtSend")&&live.value("commands")==j.value("commands");
    };
    if(!canFinishVoice())return;
    if(SourceUnderstandingCatalog::selectedJobReserved(db,j.value("id").toString(),j)){
        stopSelectedRecognition(j.value("messageId").toString(),j.value("id").toString());return;
    }
    if(SelectionIntentProposal::marked(db,j)){failJob(j.value("id").toString(),"只读规划不执行剪辑。");return;}
    if(j["optionalVoicePeerHash"].isString()&&(!RetryBinding::valid(db,j)||
        !OptionalVoiceAuthority::samePeers(db.get("documents",j["projectId"].toString()),j["optionalVoicePeerHash"].toString()))){
        j["outcomeNotVerified"]=true;j["outcomePartial"]=db.hasRoundEdits(j["scope"].toString(),j["id"].toString());
        updateJob(j);failJob(j["id"].toString(),"可选旁白保护范围未核实，草稿待核对");return;
    }
    const bool flashTerminal=flashOriginRequired(j);
    const auto flashWitness=flashTerminal?flashOriginRun:nullptr;
    QJsonObject flashLive,flashCommitted;
    if(flashTerminal){
        flashLive=db.get("jobs",voiceId);
        if(shuttingDown || !activeJobs.contains(voiceId) || flashLive.value("status")!="running" ||
           flashLive.value("messageId")!=j.value("messageId") || flashLive.value("projectId")!=j.value("projectId") ||
           flashLive.value("singleVisionAtSend")!=j.value("singleVisionAtSend") ||
           flashLive.value("commands")!=j.value("commands"))return;
        flashCommitted=flashOriginStepReceipt(flashLive,1);
        if(flashCommitted.isEmpty()){
            failJob(voiceId,QStringLiteral("草稿保存待核对，未重发。"));return;
        }
        j=flashLive;
    }
    if(!verifyRequestedOutcome(j)||!canFinishVoice())return;
    if(flashTerminal){
        if(shuttingDown || !activeJobs.contains(voiceId) || db.get("jobs",voiceId)!=flashLive)return;
        if(flashOriginRun!=flashWitness || flashOriginStepReceipt(flashLive,1)!=flashCommitted){
            failJob(voiceId,QStringLiteral("草稿保存待核对，未重发。"));return;
        }
        // Only after whole-purpose native verification, not merely a zero
        // generic effect set nor the worker's own answer.
        j["outcomeVerified"]=true;
    }
    const auto id = j["id"].toString(), s = j["scope"].toString(), mid = j["messageId"].toString();
    if(sourceComposeContinuation.value("job")==id&&sourceComposeContinuation.value("entered")==true)sourceComposeContinuation={};
    typedPlanSessions.remove(id);
    cancelPendingProposalProof("compound/"+id);
    cancelDirectionalFreshProof(id);
    if(!flashTerminal){activeJobs.remove(id);releaseSourceAnalysis(id);}
    if (!voiceGain&&!HomeDirectoryBatch::requested(j)&&!j.contains("roleCompositionV2OwnerGrant")&&!j.contains("mixedCompositionVersion")&&!j.contains(LegacyCompoundCommit::grantKey)&&!j["adviceOnly"].toBool() && !j.contains("singleTargetOutcome") && !j.contains("typedIntentKey") &&
        !j.contains("localProjectCommand") && !j.contains("localProjectAtSend")&&!j.contains("creativeIntentKey")&&!ProviderWholeScope::emptyCreative(j)&&!LegacyPublication::published(j))
        if(!j.contains("singleVisionAtSend"))safe([&] { suggestProjectTitle(j, true); });
    j["status"] = "completed";
    setGuideStatus(j, "queued");
    const auto review = j["editReview"].toObject();
    j["phase"] = j["typedReadOnlyAnswer"].toBool() ? "已答复" : j["typedAlreadySatisfied"].toBool() ? "无需修改" : j["analysisOnly"].toBool() ? "画面分析已保存"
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
    if (j.value("filmVersion")!=1 && j["sourceStudy"].toBool() && !j["commands"].toArray().isEmpty() && !j["projectId"].toString().isEmpty()) {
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
        QJsonArray sourceAudio;
        for (const auto &entry : j["analysis"].toArray()) {
            const auto sound = db.get(SourceAnalysis::dataSpace, entry.toObject()["ref"].toString())["audio"].toObject();
            if (sound["status"] == "unavailable") ++unavailable;
            sourceAudio.append(sound);
        }
        if (unavailable) outcome += QStringLiteral("%1 条原片的原声转录未完成。").arg(unavailable);
        // A command index or a matching string in another subtitle is not
        // evidence that this step produced the current text. Require its
        // actual project-specific delta, exact text receipt and active ID.
        QJsonArray completed;
        QSet<QString> seenText;
        const auto performed=j["commands"].toArray();
        const auto projectId=j["projectId"].toString();
        const auto draftSource=j["timelineRebuildPublished"].toBool() ? j["factTextReceiptSource"].toString() : QString{};
        const auto proofProject=draftSource.isEmpty()?projectId:draftSource;
        const auto publication=draftSource.isEmpty()?QJsonObject{}:db.get("factTextPublications",projectId+"/"+id);
        const auto activeText=SpeechEvidence::activeTextIndex(clips);
        for(int i=0;i<qMin<int>(performed.size(),j["index"].toInt());++i) {
            const auto command=performed[i].toObject();
            const auto sid=command.value("stepId").toString();
            if(sid.isEmpty()||(command.value("type")!="subtitle"&&command.value("type")!="narrate"))continue;
            const auto key=proofProject+"/"+id+"/"+sid;
            if(!db.applied("delta/"+key))continue;
            auto receipt=db.get("factTextReceipts",key);
            if(!draftSource.isEmpty()) {
                QJsonObject sealed;
                for(auto it=receipt.constBegin();it!=receipt.constEnd();++it)
                    if(publication.value(it.key())==it.value())sealed.insert(it.key(),it.value());
                receipt=sealed;
            }
            for(const auto &value:SpeechEvidence::committedTextOutputs(receipt,command,activeText)) {
                const auto actual=value.toObject();
                const auto text=actual.value("text").toString();
                if(seenText.contains(text))continue;
                seenText.insert(text);completed.append(actual);
            }
        }
        const auto pendingFactFields=SpeechEvidence::outputReviewCount(sourceAudio,completed,editIntent(j));
        j["factReviewOutputCount"]=pendingFactFields;
        if(pendingFactFields)outcome += QStringLiteral("有事实文案待核对。");
        j["reply"] = outcome;
        j["planSummary"] = outcome;
    }
    if (j.value("exportDocument").isObject())
        j["expectedStillRanges"] = FinishAnalysis::stillRanges(j.value("exportDocument").toObject());
    j.remove("exportDocument");
    if(j["scopeBoundSteps"].toArray().size()==1){
        const auto scoped=j["scopeBoundSteps"].toArray().first().toObject();
        const auto pid=j["projectId"].toString(),sid=scoped["stepId"].toString();
        const auto proof=db.get("scopedWriteReceipts",id+"/"+sid);
        const auto actual=db.get("documents",pid);
        const auto cmd=scoped["command"].toObject();
        const auto target=cmd["clipId"].toString();
        const auto row=ScopeEvidence::referenceRow(actual,target);
        if(cmd["type"]!="split"&&cmd["type"]!="remove"&&!row.isEmpty()&&proof["projectId"]==pid&&proof["stepId"]==sid&&
            proof["afterRevision"]==actual["revision"]&&proof["afterHash"]==ScopeEvidence::snapshotHash(actual)&&
            db.applied("delta/"+pid+"/"+id+"/"+sid)){
            auto anchor=QJsonObject{{"targetId",target},{"rowHash",ScopeEvidence::snapshotHash(row)},
                {"projectId",pid},{"turnId",j["messageId"]},{"track",row["track"]},
                {"assetHash",ScopeEvidence::referenceAssetHash(actual,row)}};
            const auto strong=LegacyScoped::receiptTarget(j,scoped,actual);
            if(!strong.isEmpty()&&proof["version"]==2&&proof["targetId"]==target&&
                proof["ownerTurn"]==strong["ownerTurn"]&&proof["ownerPromptHash"]==strong["ownerPromptHash"]&&
                proof["targetRowHash"]==strong["targetRowHash"]&&proof["targetSourceIdentity"]==strong["targetSourceIdentity"]){
                anchor["version"]=2;anchor["sourceIdentity"]=strong["targetSourceIdentity"];
            }
            j["scopeReferenceAnchor"]=anchor;
        }
    }
    updateJob(j);
    if(flashTerminal){activeJobs.remove(id);releaseSourceAnalysis(id);}
    if(j.contains("typedIntentKey")){
        // Retention cleanup is best effort, never change a verified result
        // into a failed edit just because deleting the redundant snapshot failed.
        try{
            auto basis=typedBasis(j);
            // Persist only a genuine committed, single-target reference.
            // No-op, incomplete, missing/legacy receipts cannot become a
            // historical object chosen by a subsequent generative turn.
            const auto pid=j["projectId"].toString();
            const auto actual=db.get("documents",pid);
            const auto anchor=TypedIntent::verifiedReferenceAnchor(j,basis,typedJournal(j),actual);
            basis.remove("referenceAnchor");
            if(!anchor.isEmpty())basis["referenceAnchor"]=anchor;
            basis.remove("document");basis.remove("guard");basis.remove("intent");basis.remove("acceptedIntent");basis.remove("priorTarget");
            basis["state"]="verified";
            db.put("typedIntentBases",j["typedIntentKey"].toString(),basis);
        }catch(const std::exception&){
            Diagnostics::record("typed.snapshot_retained",{{"jobId",Diagnostics::id(id)}},Diagnostics::Level::Warning);
        }
    }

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
        if ((c["status"] == "failed"||(HomeDirectoryBatch::requested(j)&&c["status"]=="cancelled")) && !c["analysisOnly"].toBool())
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
        if(grouped&&failed&&selectedHomeBatchMember(db,j)){
            const auto result=selectedHomeBatchResult(db,j);
            if(!result.pending&&result.incomplete>0)msg=selectedHomeBatchSummary(result);
        }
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
    if(j.contains("sourceUnderstandingQueue"))sourceComposeRecognitionFinished(j);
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
    const bool localVoiceGain=SelectedVoiceGain::marked(j);
    const auto voiceEpoch=epochs.value(id);
    if(localVoiceGain&&(!activeJobs.contains(id)||j.value("status")!="running"||shuttingDown))return;
    const auto voiceWrite=localVoiceGain?SelectedVoiceGain::writeEvidence(db,j):SelectedVoiceGain::WriteEvidence::None;
    if(localVoiceGain){
        j["outcomeNotVerified"]=true;
        j["outcomePartial"]=voiceWrite!=SelectedVoiceGain::WriteEvidence::None;
        j["wantsExport"]=false;
        j.remove("outcomeVerified");
    }
    if(SourceUnderstandingCatalog::selectedJobReserved(db,id,j)||SourceUnderstandingCatalog::selectedJobReserved(db,id,db.get("jobHeads",id))){
        stopSelectedRecognition(j.value("messageId").toString(),id);return;
    }
    cancelPendingProposalProof("compound/"+id);
    cancelDirectionalFreshProof(id);
    if (j.isEmpty())
        return;
    // An invalidated owner cannot leave its actual HTTP source worker
    // alive while failure state is persisted. Preserve late-receipt
    // rejection; this does not undo a send already in flight.
    if (auto p = workers.value(id); p && p->property("nativeRemoteAnalysis").toBool()) {
        epochs[id]++;
        activeJobs.remove(id);
        workers.remove(id);
        p->kill();
    }
    if(sourceComposeContinuation.value("job")==id&&sourceComposeContinuation.value("entered")==true)sourceComposeContinuation={};
    else if(!sourceComposeContinuation.isEmpty()&&j.value("messageId")==sourceComposeContinuation.value("child")&&
       j.value("sourceUnderstandingQueue")==sourceComposeContinuation.value("queue"))cancelSourceCompose(false);
    if(j.contains("sourceUnderstandingQueue"))pauseSourceUnderstandingQueue(j,false);
    if(SelectionIntentProposal::marked(db,j)){
        j["outcomeNotVerified"]=true;j["wantsExport"]=false;j.remove("outcomeVerified");
        if(!db.get("normalDraftRoleHandoff/v1",id).isEmpty())j["outcomePartial"]=db.hasRoundEdits(j.value("projectId").toString(),id);
    }
    const bool mixed=j.contains("mixedCompositionVersion")||db.get("chat/"+j.value("scope").toString(),j.value("messageId").toString()).contains("mixedCompositionVersion");
    if(LegacyCompoundCommit::standardMarked(j,db.get("chat/"+j.value("scope").toString(),j.value("messageId").toString()))||
       j.value("authorityMode")=="standard_local_exact_compound"){
        j["outcomeNotVerified"]=true;j["outcomePartial"]=db.hasRoundEdits(j.value("projectId").toString(),id);
        j["wantsExport"]=false;j.remove("outcomeVerified");
    }
    if(mixed){
        j["outcomeNotVerified"]=true;j["outcomePartial"]=db.hasRoundEdits(j.value("projectId").toString(),id);
        j["wantsExport"]=false;j.remove("outcomeVerified");
    }
    const bool singleTarget = j.contains("singleTargetOutcome") || j.contains("typedIntentKey");
    if(HomeDirectoryBatch::requested(j)){j["outcomeNotVerified"]=true;j["outcomePartial"]=db.hasRoundEdits(j.value("projectId").toString(),id);}

    const bool localManagement = j.contains("localProjectCommand") || j.contains("localProjectAtSend");
    if (!mixed && !HomeDirectoryBatch::requested(j) && !singleTarget && !localManagement && !j.contains("creativeIntentKey") && !j["legacyUnconfirmedStep"].toBool() &&
        !j["outcomeNotVerified"].toBool() && !j.contains("sourceUnderstandingQueue") &&
        !j.contains("singleVisionAtSend")&&!SourceUnderstandingPlanProof::marked(db,j) && repairEditStep(j, reason)) return;
    bool targetSaved = singleTarget && j["savedTimelineEdit"].toBool();
    const auto typedProof = j.contains("typedIntentKey")?typedJournal(j):QJsonObject{};
    bool typedUncertain=!typedProof["legacy_applied"].toArray().isEmpty();
    if(j.contains("typedIntentKey")){
        targetSaved=false;
        if(!typedProof["verified"].toArray().isEmpty()){
            const auto basis=typedBasis(j);const auto intent=basis["acceptedIntent"].toObject();
            const auto actual=db.get("documents",j["projectId"].toString());
            const auto checked=typedAcceptedRequest(j,basis,intent,{{"kind","next"},{"actual",actual},{"journal",typedProof},{"cancelled",false}});
            const auto partial=typedAcceptedRequest(j,basis,intent,{{"kind","partial"},{"actual",actual},{"journal",typedProof},{"reason","interrupted"}});
            // Only a verified historical prefix or a fully matching plan may
            // be described as saved. Unknown/missing proof stays pending.
            targetSaved=checked["ok"].toBool()||partial["ok"].toBool();
            typedUncertain|=!targetSaved;
        }
    }
    if (singleTarget && !targetSaved && !j.contains("typedIntentKey")) {
        const auto pid = j["projectId"].toString();
        for (const auto &entry : j["commands"].toArray()) {
            const auto step = entry.toObject()["stepId"].toString();
            if (!step.isEmpty() && db.applied("delta/" + pid + "/" + id + "/" + step)) {
                targetSaved = true;
                break;
            }
        }
    }
    typedPlanSessions.remove(id);
    Diagnostics::record("job.failed", {{"jobId", Diagnostics::id(j.value("id"))}, {"projectId", Diagnostics::id(jobSummary(j).value("projectId"))},
                        {"stage", j.value("stage")}, {"commandIndex", j.value("index").toInt()},
                        {"reason", Diagnostics::errorCode(reason)}}, Diagnostics::Level::Error, where);
    activeJobs.remove(id);
    releaseSourceAnalysis(id);
    if (!mixed && !singleTarget && !localManagement && !j["legacyUnconfirmedStep"].toBool() && !j["adviceOnly"].toBool() && !j["timelineRebuildTarget"].isString() && !j["outcomeNotVerified"].toBool())
        if(!j.contains("singleVisionAtSend"))safe([&] { suggestProjectTitle(j, false); });
    if(j.contains("creativeIntentKey")&&!j["timelineRebuildPublished"].toBool()){
        j["outcomeNotVerified"]=true;j["outcomePartial"]=false;
        j["reply"]="隔离剪辑未应用，原草稿未改动。";
    }
    j["status"] = "failed";
    setGuideStatus(j, "error");
    j["error"] = reason;
    j["phase"] = j["outcomeNotVerified"].toBool() ? (j["outcomePartial"].toBool()?"部分已保存":"未执行") :
        typedUncertain ? "写入待核对" : singleTarget ? (targetSaved ? "草稿已保存" : "未修改") : "需要重试";
    if(localVoiceGain){
        if(epochs.value(id)!=voiceEpoch||db.get("jobs",id).value("status")!="running")return;
        if(voiceWrite==SelectedVoiceGain::WriteEvidence::Receipt)j["phase"]="草稿已保存，待核对";
        else if(voiceWrite==SelectedVoiceGain::WriteEvidence::Unverified)j["phase"]="写入结果待核对";
    }
    const bool savedFilm=j.value("filmVersion")==1 && j.value("stage")=="filmCheck" &&
        j.value("savedTimelineEdit").toBool() && db.hasRoundEdits(j.value("projectId").toString(),id);
    if(savedFilm)j["phase"]="剪辑已保存，检查未通过";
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
        const bool selectedBatch=selectedHomeBatchMember(db,j);
        const bool remainingAuthorized=selectedBatch&&selectedHomeBatchSiblingPending(db,j);
        if((!HomeDirectoryBatch::requested(j)||!HomeDirectoryBatch::siblingPending(db,j))&&!remainingAuthorized)
            setMessageStatus(s, j["messageId"].toString(), "error");
        if(savedFilm){
            say(s,QStringLiteral("剪辑已保存，成片检查未通过。")+reason,j);
        }else if(j.contains("creativeIntentKey")&&!j["timelineRebuildPublished"].toBool()){
            say(s,QStringLiteral("原草稿未改动。")+ManagerContext::safeText(reason,400),j);
        } else if (singleTarget) {
            say(s, typedUncertain ? QStringLiteral("写入记录待核对，已停止。") :
                targetSaved ? QStringLiteral("草稿已保存，核验未完成。") + reason : reason, j);
        } else if (j["verifiedEditing"].toBool()) {
            const auto prefix=j["timelineRebuildTarget"].isString()?QStringLiteral("原时间线仍在。"):
                db.hasRoundEdits(j["projectId"].toString(),id)?QStringLiteral("本轮有已保存修改，后续核对未完成。"):
                    QStringLiteral("本轮尚未写入修改。");
            const auto list = j["commands"].toArray();
            const auto index = j["index"].toInt(-1);
            const auto action = j["stage"] == "execute" && index >= 0 && index < list.size()
                ? commandLabel(list.at(index).toObject()) : j["checkingCompletion"].toBool()
                    ? QStringLiteral("核对原剪辑要求") : QStringLiteral("整理剩余操作");
            say(s, prefix + action + QStringLiteral("未能完成。") + ManagerContext::safeText(reason, 400), j);
        } else say(s, j["name"].toString() + " · " + reason, j);
        if(selectedBatch&&!remainingAuthorized){
            const auto result=selectedHomeBatchResult(db,j);
            if(!result.pending&&result.saved>0&&result.incomplete>0)
                say(s,selectedHomeBatchSummary(result),{{"messageId",j.value("messageId")}});
        }
    }
    emit jobsChanged();
    QTimer::singleShot(0, this, [this, s] {
        safe([&] {
            pump();
            dispatchNext(s);
        });
    });
}
namespace {
// A selected-plan marker is a permanent replay veto, not authority to
// cancel a job or its owner. Only a complete, matching admission can close.
const QString planSealSpace = QStringLiteral("ordinarySelectedPlan/v1/reservations");
struct PlanExitRows {
    QString id, project, message;
    QJsonObject head, job, owner, seal;
};
bool planTerminal(const QJsonObject &head) {
    const auto status = head.value("status");
    return status == "completed" || status == "cancelled" || status == "failed";
}
std::optional<PlanExitRows> planExitRows(const Store &db, const QString &id, const QJsonObject &head,
                                        bool allowTerminal = false) {
    namespace C = SourceUnderstandingCatalog;
    if (!C::id(id) || head.value("id") != id ||
        (!(allowTerminal && planTerminal(head)) &&
         !QStringList{"pending","queued","running","paused","awaiting_input","awaiting_confirmation"}
             .contains(head.value("status").toString())))
        return {};
    const auto seal = db.get(planSealSpace, "job/" + id);
    const auto pid = seal.value("project").toString(), mid = seal.value("owner").toString();
    const auto identity = seal.value("identity").toString();
    if (seal.size() != 5 || seal.value("version") != 1 || seal.value("job") != id ||
        !C::id(pid) || pid == "home" || pid == "export" || !C::id(mid) || mid == id ||
        !C::fingerprint(identity) || db.get(planSealSpace, "owner/" + mid) != seal)
        return {};
    const auto original = db.get("chat/" + pid, mid);
    if (original.value("id") != mid || original.value("status") != "running") return {};
    const auto job = db.get("jobs", id);
    const auto grant = job.value("sourceUnderstandingMultiRoleGrant").toObject();
    const auto consent = job.value("sourceUnderstandingMultiRoleCommitGrant").toObject();
    const auto route = job.value("sourceUnderstandingMultiRoleRoute").toObject();
    if (job.value("id") != id || job.value("scope") != pid || job.value("projectId") != pid ||
        job.value("messageId") != mid || job.contains("timelineRebuildTarget") || jobSummary(job) != head ||
        job.value("ordinarySelectedPlanVersion") != 1 || job.value("mixedCompositionVersion") != 1 ||
        job.value("localEvidenceOnly") != true || grant.value("project") != pid || grant.value("owner") != mid ||
        grant.value("job") != id || grant.value("ordinary") != 1 ||
        !C::fingerprint(grant.value("ordinaryBatch").toString()) || C::hash(grant) != identity ||
        consent.value("authorityHash") != identity || route.isEmpty() ||
        job.value("createdAt").toString().isEmpty() || job.value("connectionId").toString().isEmpty() ||
        job.value("requestedModel").toString().isEmpty() || job.value("prompt") != grant.value("goal") ||
        job.value("prompt").toString().isEmpty())
        return {};
    // Compare the original running owner, including its selection. Use the
    // persisted identity verbatim for both legacy subtitle and WAV-only plans.
    const QJsonObject owner{{"id",mid},{"role","user"},{"status","running"},{"text",job.value("prompt")},
        {"createdAt",job.value("createdAt")},{"connectionId",job.value("connectionId")},
        {"requestedModel",job.value("requestedModel")},{"localEvidenceOnly",true},
        {"ordinarySelectedPlanVersion",1},{"mixedCompositionVersion",1},
        {"sourceUnderstandingMultiRoleSelection",without(grant,{"job","epoch"})},
        {"sourceUnderstandingMultiRoleGrant",grant},{"sourceUnderstandingMultiRoleCommitGrant",consent},
        {"sourceUnderstandingMultiRoleRoute",route}};
    if (original != owner ||
        !OwnerAuthorityExclusive::only(OwnerAuthorityExclusive::Family::MixedComposition, job, owner))
        return {};
    return PlanExitRows{id,pid,mid,head,job,owner,seal};
}

bool planExitRowsCurrent(const Store &db, const PlanExitRows &r) {
    return db.get("jobHeads", r.id) == r.head && db.get("jobs", r.id) == r.job &&
        db.get(planSealSpace, "job/" + r.id) == r.seal &&
        db.get(planSealSpace, "owner/" + r.message) == r.seal &&
        db.get("chat/" + r.project, r.message) == r.owner;
}

// Read immutable, content-keyed records pinned by the original caption grant.
QJsonArray selectedPlanHistoricCues(const Store &db, const QJsonObject &caption, const QJsonValue &project,
                                   const QString &captionId, const QString &rowHash, const QString &sourceSHA,
                                   qsizetype count, qint64 length) {
    namespace C = SourceUnderstandingCatalog;
    const auto ledgerId = caption.value("queueReceipt").toString();
    if (!C::fingerprint(ledgerId)) return {};
    const auto ledger = db.get(C::localReceiptSpace, ledgerId);
    const auto binding = ledger.value("binding").toObject(), plan = binding.value("plan").toObject();
    const auto producerId = ledger.value("producerReceiptId").toString();
    if (!C::fingerprint(producerId) || binding.value("version") != C::localVersion ||
        binding.value("project") != project || binding.value("asset") != captionId ||
        !C::id(binding.value("owner").toString()) || binding.value("rowHash") != rowHash ||
        plan.value("kind") != "subtitle_srt" || plan.value("digest") != sourceSHA ||
        ledger.value("modality") != "subtitle_srt" || ledger.value("status") != "complete" ||
        ledger.value("coverageBasis") != "authored_cue_union_only" ||
        ledger.value("cues").toInteger(-1) != count || C::hash(ledger) != ledgerId)
        return {};

    const auto producer = db.get(AuthoredTimedTextStore::receiptSpace, producerId);
    const auto recognized = producer.value("recognitionGrant").toObject(), evidence = producer.value("evidence").toObject();
    const auto cues = evidence.value("cues").toArray();
    const auto end = evidence.value("maxCueEndMs").toInteger(-1);
    const auto schema = AuthoredTimedText::Receipt::schema();
    if (producer.size() != 2 || recognized.value("mode") != "recognize" ||
        recognized.value("schema") != schema || recognized.value("project") != project ||
        recognized.value("asset") != captionId || recognized.value("rowHash") != rowHash ||
        recognized.value("owner") != binding.value("owner") || evidence.value("schema") != schema ||
        evidence.value("project") != project || evidence.value("asset") != captionId ||
        evidence.value("rowHash") != rowHash || evidence.value("sourceSha256") != sourceSHA ||
        end <= 0 || end > length || ledger.value("authoredClockEndMs") != end ||
        cues.size() != count || C::hash(producer) != producerId)
        return {};
    return cues;
}

// The receipt hash binds its bytes, but does not independently establish caption
// authority. Cross-check the persisted native selection and the actual inserts.
// This is a read-only historical check; never rebuild a grant or read source files.
bool selectedPlanTerminalAssociationsMatch(const Store &db, const QJsonObject &grant, const QJsonObject &consent,
                                            const QJsonObject &receipt, const QJsonObject &doc,
                                            const QJsonArray &patch) {
    namespace C = SourceUnderstandingCatalog;
    const auto profile = grant.value("trackProfile");
    const auto associationsValue = receipt.value("authoredAssociations");
    if (!associationsValue.isObject()) return false;
    const auto associations = associationsValue.toObject();
    const bool wavOnly = profile == "wav_only_v1";
    const auto audio = grant.value("audio").toObject(), caption = grant.value("caption").toObject();
    const auto audioId = audio.value("asset").toString(), captionId = caption.value("asset").toString();
    const auto track = consent.value("audioTrack");
    const auto length = consent.value("durationMs").toInteger(-1);
    if (!C::id(audioId) || audio.value("role") != "external_audio" ||
        consent.value("audioAssetId") != audioId || (track != "voice" && track != "audio") ||
        length <= 0 || audio.value("durationMs") != length)
        return false;
    if (wavOnly) {
        if (consent.value("trackProfile") != profile || grant.contains("caption") ||
            consent.contains("captionAssetId") || consent.contains("captionSourceStartMs") ||
            consent.contains("offsetMs") || !associations.isEmpty()) return false;
    } else if (!profile.isUndefined() || consent.contains("trackProfile") || !C::id(captionId) ||
               captionId == audioId || caption.value("role") != "authored_caption" ||
               caption.value("durationMs") != length || consent.value("captionAssetId") != captionId ||
               consent.value("captionSourceStartMs") != 0 || consent.value("offsetMs") != 0 ||
               associations.isEmpty() || associations.size() > 1000) {
        return false;
    }
    const auto clips = doc.value("clips").toArray();
    if (!doc.value("clips").isArray() || clips.size() < 3 || clips.size() > 1121 ||
        patch.size() < clips.size() || patch.size() > clips.size() + 1) return false;
    // Native composition starts from a Store-normalized empty timeline and
    // never changes the asset rows. Reproduce only the canonical edit diff
    // (not a save); don't take the previous FPS from the patch itself.
    auto normalized = doc;
    Edit::updateFrameRate(normalized);
    if (normalized != doc) return false;
    auto before = doc;
    before["clips"] = QJsonArray{};
    Edit::updateFrameRate(before);
    if (Edit::diff(before, doc) != patch) return false;

    const auto captionAsset = wavOnly ? QJsonObject{} : C::assetRow(doc, captionId);
    const auto captionSHA = captionAsset.value("contentId").toString();
    const auto captionRowHash = wavOnly ? QString{} : C::hash(captionAsset);
    if (!wavOnly && (captionAsset.value("kind") != "subtitle" || !C::fingerprint(captionSHA))) return false;
    const auto cues = wavOnly ? QJsonArray{} :
        selectedPlanHistoricCues(db, caption, grant.value("project"), captionId, captionRowHash,
                                  captionSHA, associations.size(), length);
    if (!wavOnly && cues.isEmpty()) return false;
    QSet<QString> selectedPictures, seen, usedPictures;
    const auto videos = grant.value("videos").toArray();
    if (videos.size() != 2) return false;
    for (const auto &video : videos) {
        const auto id = video.toObject().value("asset").toString();
        if (!C::id(id) || id == audioId || id == captionId || selectedPictures.contains(id)) return false;
        selectedPictures.insert(id);
    }
    qsizetype subtitles = 0, pictures = 0;
    qint64 lastAuthoredIndex = 0, lastByte = 0;
    bool audioSeen = false;
    for (const auto &entry : clips) {
        const auto clip = entry.toObject();
        const auto id = clip.value("id").toString(), asset = clip.value("assetId").toString();
        if (!C::id(id) || seen.contains(id)) return false;
        seen.insert(id);
        if (clip.value("track") == "video") {
            if (audioSeen || asset.isEmpty() || !selectedPictures.contains(asset)) return false;
            usedPictures.insert(asset);
            ++pictures;
        } else if (clip.value("track") == track) {
            if (audioSeen || pictures < 2 || asset != audioId || clip.value("startMs") != 0 ||
                clip.value("inMs") != 0 || clip.value("durationMs") != length) return false;
            audioSeen = true;
        } else if (!wavOnly && audioSeen && clip.value("track") == "subtitle") {
            const auto associated = associations.value(id).toObject();
            const auto start = clip.value("startMs").toInteger(-1), duration = clip.value("durationMs").toInteger(-1);
            if (subtitles >= cues.size()) return false;
            const auto cue = cues.at(subtitles).toObject();
            const auto authoredIndex = cue.value("authoredIndex").toInteger(-1);
            const auto byteBegin = cue.value("byteBegin").toInteger(-1), byteEnd = cue.value("byteEnd").toInteger(-1);
            if (clip.value("assetId") != "" || clip.value("inMs") != 0 ||
                start < 0 || start >= length || duration <= 0 || duration > length - start ||
                !C::exactKeys(associated, {"assetId","sha256","rowHash","ordinal","authoredIndex",
                                           "startMs","endMs","pairedAudioAssetId","offsetMs"}) ||
                associated.value("assetId") != captionId || associated.value("sha256") != captionSHA ||
                associated.value("rowHash") != captionRowHash || associated.value("pairedAudioAssetId") != audioId ||
                associated.value("offsetMs") != 0 || associated.value("startMs") != start ||
                associated.value("endMs") != start + duration ||
                cue.value("ordinal").toInteger(-1) != subtitles + 1 ||
                associated.value("ordinal") != cue.value("ordinal") ||
                associated.value("authoredIndex") != cue.value("authoredIndex") ||
                authoredIndex <= lastAuthoredIndex || authoredIndex > 999999999 ||
                cue.value("startMs") != start || cue.value("endMs") != start + duration ||
                !cue.value("literal").isString() || cue.value("literal").toString().isEmpty() ||
                cue.value("literal") != clip.value("text") || byteBegin < lastByte || byteEnd <= byteBegin ||
                byteEnd > captionAsset.value("size").toInteger(-1))
                return false;
            ++subtitles;
            lastAuthoredIndex = authoredIndex;
            lastByte = byteEnd;
        } else {
            return false;
        }
    }
    return audioSeen && subtitles == associations.size() && usedPictures == selectedPictures;
}

// A prior process may have committed a terminal job/head before closing the
// exact owner row. This repairs only that owner, without re-running finish,
// writing an assistant reply, or promoting any new timeline authority.
bool recoverSelectedPlanTerminalOwner(Store &db, const PlanExitRows &r) {
    namespace C = SourceUnderstandingCatalog;
    const auto status = r.job.value("status").toString(), phase = r.job.value("phase").toString();
    const bool completed = status == "completed";
    const bool saved = completed || r.job.value("outcomePartial") == true;
    if (r.job.value("wantsExport") != false || r.job.value("exportOnly") == true ||
        r.job.value("manager") != false || r.job.value("adviceOnly") != false ||
        r.job.value("analysisOnly") == true || r.job.value("batch") == true ||
        r.job.value("requiresTimelineEdit") != true ||
        !r.job.value("commands").isArray() || !r.job.value("commands").toArray().isEmpty())
        return false;
    if (completed) {
        if (r.job.value("outcomeVerified") != true || r.job.contains("outcomeNotVerified") ||
            r.job.contains("outcomePartial") || r.job.value("progress") != 1) return false;
    } else {
        if (r.job.contains("outcomeVerified") || r.job.value("outcomeNotVerified") != true ||
            !r.job.value("outcomePartial").isBool()) return false;
        if (status == "cancelled") {
            if (saved ? (phase != "草稿已保存，待核对" && phase != "已停止，草稿已保存待核对") :
                        (phase != "请重新发起本批编排" && phase != "已取消")) return false;
        } else if (status == "failed") {
            const auto error = r.job.value("error").toString();
            const bool countedRefusal = !saved && phase == "编排结果无效" && error == phase;
            const bool unverified = phase == (saved ? "部分已保存" : "未执行") &&
                (error == "素材编排结果待核对。" || error == "本轮授权冲突或未完成。");
            if (!countedRefusal && !unverified) return false;
        } else return false;
    }

    bool changed = false, captionsUnconfirmed = false;
    db.transaction([&] {
        if (!planExitRowsCurrent(db, r) || db.jobsForMessages({r.message}) != QJsonArray{r.head}) return;
        const auto receipt = db.get("sourceUnderstandingMultiRole/v1/nativeReceipts", r.id);
        const auto applied = db.applied("sourceUnderstandingMultiRole/native/" + r.id);
        const auto stage = r.job.value("stage").toString();
        if (!saved) {
            if (stage != "plan" || !receipt.isEmpty() || applied || db.hasRoundEdits(r.project, r.id) ||
                r.job.value("savedTimelineEdit") == true || r.job.value("verifiedEditing") != false ||
                r.job.contains("sourceUnderstandingMultiRoleNativeReceipt")) return;
        } else {
            const auto identity = r.seal.value("identity");
            const auto grant = r.job.value("sourceUnderstandingMultiRoleGrant").toObject();
            const auto consent = r.job.value("sourceUnderstandingMultiRoleCommitGrant").toObject();
            const auto doc = db.get("documents", r.project);
            const auto revision = receipt.value("afterRevision").toInteger(-1);
            if (stage != "multirole_native_committed" || r.job.value("savedTimelineEdit") != true ||
                r.job.value("verifiedEditing") != true || receipt.value("version") != 1 ||
                receipt.value("projectId") != r.project || receipt.value("jobId") != r.id ||
                receipt.value("ownerId") != r.message || receipt.value("authorityHash") != identity ||
                receipt.value("nativeConsentHash") != C::hash(consent) ||
                !C::fingerprint(receipt.value("sourceGuardHash").toString()) ||
                !C::fingerprint(receipt.value("ordinaryReviewHash").toString()) ||
                receipt.value("beforeHash") != grant.value("documentHash") ||
                !C::fingerprint(receipt.value("beforeHash").toString()) ||
                receipt.value("beforeRevision") != grant.value("revision") ||
                revision <= 0 || receipt.value("beforeRevision").toInteger(-1) != revision - 1 ||
                receipt.value("afterRevision") != r.job.value("verifiedRevision") ||
                doc.value("id") != r.project || doc.value("revision") != receipt.value("afterRevision") ||
                !C::fingerprint(receipt.value("afterHash").toString()) ||
                receipt.value("afterHash") != ScopeEvidence::snapshotHash(doc) ||
                r.job.value("sourceUnderstandingMultiRoleNativeReceipt") != C::hash(receipt) ||
                !applied || !db.hasSingleActiveAIRoundEdit(r.project, r.id)) return;
            // Read the exact, unredacted patch only from the matching active
            // round. A recent history label or a receipt hash alone isn't proof.
            const auto history = db.history(r.project, 1, false);
            const auto latest = history.isEmpty() ? QJsonObject{} : history.first().toObject();
            if (latest.value("actor") != "AI" || latest.value("roundId") != r.id || latest.value("undone") != false)
                return;
            const auto edits = db.undoEntries(r.project, false, true);
            const auto edit = edits.size() == 1 ? edits.first().toObject() : QJsonObject{};
            const auto patch = edit.value("patch").toArray();
            if (edit.value("seq") != latest.value("seq") || patch.isEmpty() ||
                receipt.value("patchHash") != C::hash(QJsonObject{{"patch",patch}})) return;
            if (!selectedPlanTerminalAssociationsMatch(db, grant, consent, receipt, doc, patch)) {
                captionsUnconfirmed = true;
                return;
            }
        }
        auto owner = r.owner;
        owner["status"] = completed ? "done" : status == "failed" ? "error" : "stopped";
        db.put("chat/" + r.project, r.message, owner);
        changed = true;
    });
    static std::atomic_bool warned{false};
    if (captionsUnconfirmed && !warned.exchange(true, std::memory_order_relaxed))
        Diagnostics::record("edit.selected_plan_cold", {{"reason","historical_edit_evidence_unconfirmed"}},
                            Diagnostics::Level::Warning);
    return changed;
}

enum class PlanExitKind { Cold, Stop, CountedRefusal };
bool closeSelectedPlanRows(Store &db, const PlanExitRows &r, PlanExitKind kind, bool pauseScope = false) {
    bool changed = false;
    db.transaction([&] {
        // Recheck after any synchronous retirement callbacks. Do not emit a
        // signal or traverse guidance between the job and owner writes.
        if (!planExitRowsCurrent(db, r)) return;
        const bool saved = db.hasRoundEdits(r.project, r.id);
        const bool refused = kind == PlanExitKind::CountedRefusal && !saved && r.job.value("status") == "running" &&
            r.job.value("stage") == "plan" && !r.job.contains("sourceUnderstandingMultiRoleNativeReceipt");
        auto job = r.job, owner = r.owner;
        job["status"] = refused ? "failed" : "cancelled";
        job["outcomeNotVerified"] = true;
        job["outcomePartial"] = saved;
        job["wantsExport"] = false;
        job.remove("outcomeVerified");
        if (kind == PlanExitKind::Cold) {
            job["phase"] = saved ? "草稿已保存，待核对" : "请重新发起本批编排";
        } else {
            job["interruptedRevision"] = db.get("documents", r.project).value("revision");
            job["phase"] = saved ? "已停止，草稿已保存待核对" : "已取消";
            if (refused) {
                job["phase"] = "编排结果无效";
                job["error"] = "编排结果无效";
            }
        }
        job["updatedAt"] = nowISO();
        owner["status"] = refused ? "error" : "stopped";
        db.put("jobs", r.id, job);
        db.put("jobHeads", r.id, jobSummary(job));
        db.put("chat/" + r.project, r.message, owner);
        if (pauseScope) db.put("paused", r.project, {{"value", true}});
        changed = true;
    });
    return changed;
}
} // namespace

QJsonObject Studio::inspectSelectedPlanParent(const QString &expectedProject,qint64 expectedRevision,
        const QStringList &expectedSelection,const QString &expectedPrimary) const {
    if (QThread::currentThread()!=thread()) return {};
    try {
        const auto session=selectedHistorySession;
        const auto live=[&] {
            return !shuttingDown && !changingHistorySession && !selectedPlanRun && !db.writeTransactionActive() &&
                selectedHistorySession==session && SourceUnderstandingCatalog::id(expectedProject) &&
                expectedProject!="home" && expectedProject!="export" && scope()==expectedProject &&
                projectId()==expectedProject && expectedRevision>=0 &&
                current.value("revision").toInteger(-1)==expectedRevision &&
                clipSelection==expectedSelection && selection==expectedPrimary;
        };
        if (!live()) return {};
        const auto result=db.readSelectedPlanTail(expectedProject,[&](const QJsonObject &doc,
                const QJsonArray &rows,bool capped)->QJsonObject {
            if (!live()) return {};
            auto display=current;
            const auto visible=display.value("assets").toArray();
            if (visible.size()!=savedAssetRows.size()) return {};
            for (qsizetype i=0;i<visible.size();++i) {
                const auto plain=[](const QJsonValue &v) {
                    return without(v.toObject(),{"proxyState","proxyPath","proxyError"});
                };
                if (plain(visible.at(i))!=plain(savedAssetRows.at(i))) return {};
            }
            display["assets"]=savedAssetRows; // replace only transient preview proxy fields
            const auto head=db.get("projects",expectedProject);
            if (display!=doc || !SourceUnderstandingPlan::falseOrUnset(doc.value("internalTimelineDraft")) ||
                !doc.value("trashedAt").toString().isEmpty() || !head.value("trashedAt").toString().isEmpty() ||
                head.value("id")!=expectedProject || head.value("revision")!=expectedRevision ||
                head.value("updatedAt")!=doc.value("updatedAt")) return {};
            return SelectedPlanHistory::projectHistory(db,doc,rows,capped,expectedSelection,expectedPrimary,
                selectedPlanTerminalAssociationsMatch,[&](const QJsonObject &job) {
                    const auto id=job.value("id").toString(), owner=job.value("messageId").toString();
                    const auto reply=db.selectedPlanTerminalReply(expectedProject,id,owner);
                    const auto replyId=reply.value("id").toString();
                    const auto profile=job.value("sourceUnderstandingMultiRoleGrant").toObject().value("trackProfile");
                    const auto text=profile=="wav_only_v1" ? QStringLiteral("草稿已保存，未加外挂字幕。")
                                                           : QStringLiteral("草稿已保存，字幕暂未启用。");
                    if (!SourceUnderstandingCatalog::id(replyId) || replyId==owner || replyId==id ||
                        job.value("updatedAt").toString().isEmpty() || job.value("reply")!=text) return false;
                    QJsonObject expected{{"id",replyId},{"createdAt",job.value("updatedAt")},{"role","assistant"},
                        {"text",text},{"status","done"},{"localEvidenceOnly",true},{"replyTo",owner},{"jobId",id}};
                    const auto execution=assistantExecution(job);
                    if (!execution.isEmpty()) expected["execution"]=execution;
                    return reply==expected;
                },[&](const QJsonObject &receipt)
                    ->std::optional<SelectedPlanHistory::ReplayClock> {
                    // Called only after native rows, exact delta, reply and
                    // associations match. Times are local history, not a permit.
                    const auto digest=SourceUnderstandingCatalog::hash(receipt);
                    const bool hasLive=selectedHistoryClock && selectedHistoryClock->receiptDigest==digest;
                    const auto raw=receipt.value("ordinaryReplayClock");
                    if (raw.isUndefined()) {
                        // A legacy receipt can have a live same-session pairing.
                        // Neither edit.created nor job.updatedAt proves this.
                        if (hasLive) return selectedHistoryClock;
                        return {};
                    }
                    // An explicit but malformed value, or disagreement with a
                    // verified in-memory pair, never falls back to the other one.
                    const auto obj=raw.toObject();
                    const auto canonical=[](const QJsonValue &v) {
                        if (!v.isString()) return false;
                        const auto s=v.toString();
                        if (s.size()!=24 || !s.endsWith(QLatin1Char('Z'))) return false;
                        const auto t=QDateTime::fromString(s,Qt::ISODateWithMs);
                        return t.isValid() && t.toUTC().toString(Qt::ISODateWithMs)==s;
                    };
                    if (obj.size()!=3 || obj.value("version")!=1 ||
                        !canonical(obj.value("before")) || !canonical(obj.value("after"))) return {};
                    SelectedPlanHistory::ReplayClock clock{digest,obj.value("before").toString(),
                        obj.value("after").toString()};
                    if (hasLive && (clock.before!=selectedHistoryClock->before ||
                        clock.after!=selectedHistoryClock->after)) return {};
                    return clock;
                });
        });
        return live() ? result : QJsonObject{};
    } catch (...) {
        return {}; // a failed observation never changes normal editing or recovery
    }
}

void Studio::stopJob(const QString &id, bool pauseScope, bool cancel, SelectedPlanExit planExit) {
    const auto stopProcess = [](auto process) {
        if (!process) return;
        process->terminate();
        QTimer::singleShot(500, process.data(), [process] {
            if (process)
                process->kill();
        });
    };
    if (selectedPlanReserved(id)) {
        const auto rows = planExitRows(db, id, db.get("jobHeads", id));
        const auto epoch = epochs.value(id);
        const bool counted = planExit == SelectedPlanExit::CountedRefusal && !pauseScope &&
            activeJobs.contains(id) && !workers.contains(id);
        retireSelectedPlanJob(id);
        if (epochs.value(id) != epoch) return;
        // Even corrupt rows must lose this job's live witness. Never use
        // their messageId to retire a different owner or dispatch a retry.
        if (activeJobs.remove(id)) ++epochs[id];
        if (const auto token = sourceAudioCancels.take(id)) token->store(true);
        stopProcess(workers.take(id));
        if (!rows || !closeSelectedPlanRows(db, *rows, counted ? PlanExitKind::CountedRefusal : PlanExitKind::Stop, pauseScope))
            return;
        if (pauseScope) { mixedPreviewBinding.clear(); mixedPreviewNonce.clear(); }
        emit jobsChanged();
        emit conversationChanged();
        return;
    }
    auto j = db.get("jobs", id);
    if (j.value("id") != id) return;
    if(SourceUnderstandingCatalog::selectedJobReserved(db,id,j)||SourceUnderstandingCatalog::selectedJobReserved(db,id,db.get("jobHeads",id))){
        stopSelectedRecognition(j.value("messageId").toString(),id);return;
    }
    if(!sourceComposeContinuation.isEmpty()&&sourceComposeContinuation.value("job")==id){cancelSourceCompose();return;}
    if(!sourceComposeContinuation.isEmpty()&&j.value("messageId")==sourceComposeContinuation.value("child")&&
       j.value("sourceUnderstandingQueue")==sourceComposeContinuation.value("queue"))cancelSourceCompose(false);
    if (j.isEmpty() || doneJob(j))
        return;
    if(j.value("manualSourceUnderstanding").toObject().contains("sourceClock16RuntimeFingerprint"))
        retireSourceClock16Owner(j.value("messageId").toString());
    // Read-only intent is one-shot: stop may never leave a resumable owner.
    if(SelectionIntentProposal::marked(db,j)){cancel=true;dropReadOnlyIntentProposal(id);}
    // Remote HTTP recognition is an owned, revocable source-data task.
    // In particular, QProcess::terminate() is not an immediate console
    // child kill on Windows. Retire the native epoch and remove the
    // worker before asking it to stop, ahead of Store/UI updates.
    bool sourceWorkerRevoked = false;
    if (auto p = workers.value(id); p && p->property("nativeRemoteAnalysis").toBool()) {
        epochs[id]++;
        activeJobs.remove(id);
        workers.remove(id);
        sourceWorkerRevoked = true;
        p->kill();
    }
    if(j.contains("sourceUnderstandingQueue"))pauseSourceUnderstandingQueue(j,cancel);
    cancelDirectionalFreshProof(id);
    cancelPendingProposalProof("prepare/"+id);
    cancelPendingProposalProof("compound/"+id);
    cancelPendingProposalProof("geometry/"+id);BinGeometryProof::live(this).remove(id);
    cancelPendingProposalProof("creative/prepare/"+id);cancelPendingProposalProof("creative/publish/"+id);cancelPendingProposalProof("creative/read/"+id);
    if (!sourceWorkerRevoked) {
        epochs[id]++;
        activeJobs.remove(id);
    }
    releaseSourceAnalysis(id);
    stopProcess(workers.take(id));
    stopProcess(cliWorkers.take(id));
    if (const auto rendering = motionRenders.take(id)) rendering->store(true);
    auto r = renderers.take(id);
    if (r)
        r->cancelExport();
    j["status"] = cancel ? "cancelled" : "paused";
    j["phase"] = cancel ? "已取消" : "已暂停";
    const auto voiceScope=j.value("scope").toString();
    const auto voiceOwner=db.get("chat/"+voiceScope,j.value("messageId").toString());
    const bool voiceGain=SelectedVoiceGain::reserved(db,voiceScope,j,voiceOwner);
    if(!db.get("normalDraftRoleHandoff/v1",id).isEmpty()){
        const bool saved=db.hasRoundEdits(j.value("projectId").toString(),id);
        j["wantsExport"]=false;j["outcomeNotVerified"]=true;j["outcomePartial"]=saved;j.remove("outcomeVerified");
        if(saved)j["phase"]="草稿已保存，待核对";
    }
    if(j.contains("typedIntentKey")){
        const auto journal=typedJournal(j);
        const auto count=journal["verified"].toArray().size();
        if(count>0||!journal["legacy_applied"].toArray().isEmpty()){
            const auto basis=typedBasis(j);const auto intent=basis["acceptedIntent"].toObject();
            const auto actual=db.get("documents",j["projectId"].toString());
            const auto checked=typedAcceptedRequest(j,basis,intent,{{"kind","next"},{"actual",actual},{"journal",journal},{"cancelled",true}});
            const auto result=checked["result"].toObject();
            const bool verified=checked["ok"].toBool()&&count>0&&
                ((result["kind"]=="partial"&&result["committed"].toInteger()==count)||
                 (result["kind"]=="verified"&&result["edits"].toInteger()==count));
            j["phase"]=verified?QStringLiteral("已保存 %1 步").arg(count):QStringLiteral("写入待核对");
        }
     }else if(LegacyCompoundCommit::standardMarked(j,db.get("chat/"+j.value("scope").toString(),j.value("messageId").toString()))||
             j.value("authorityMode")=="standard_local_exact_compound"){
        const auto pid=j.value("projectId").toString();
        auto throughReceipt=j;throughReceipt["status"]="running";
        const bool saved=db.hasRoundEdits(pid,id)||db.applied(LegacyCompoundCommit::appliedKey(id));
        const bool verified=LegacyCompoundCommit::committed(db,throughReceipt);
        j.remove("outcomeVerified");j["outcomeNotVerified"]=true;j["outcomePartial"]=saved;j["wantsExport"]=false;
        if(verified)j["phase"]=cancel?QStringLiteral("已取消，草稿已保存"):QStringLiteral("已暂停，草稿已保存");
        else if(saved)j["phase"]=QStringLiteral("已有写入，待核对");
    }else if(j.contains("mixedCompositionVersion")||SourceUnderstandingPlanProof::marked(db,j)){
        const bool saved=db.hasRoundEdits(j.value("projectId").toString(),id);
        j["outcomeNotVerified"]=true;j["outcomePartial"]=saved;j["wantsExport"]=false;j.remove("outcomeVerified");
        if(j.contains("recognizedCreativeOwner")){
            j["creativeGoalVerified"]=false;j["semanticReviewStatus"]="unverified";
        }
        if(saved)j["phase"]="已停止，草稿已保存待核对";
    }else if(BinGeometryProof::requested(j)){
        const auto pid=j.value("projectId").toString();
        const auto commands=j.value("commands").toArray();
        const auto cmd=commands.size()==1?commands.first().toObject():QJsonObject{};
        const auto sid=cmd.value("stepId").toString(),step=id+"/"+sid;
        const auto receipt=db.get("wholeStyleWriteReceipts",step),actual=db.get("documents",pid);
        const bool round=db.hasRoundEdits(pid,id),delta=!sid.isEmpty()&&db.applied("delta/"+pid+"/"+step);
        const bool verified=round&&delta&&db.applied(step)&&receipt.value("binGeometry").isObject()&&
            receipt.value("afterHash")==ScopeEvidence::snapshotHash(actual)&&receipt.value("afterRevision")==actual.value("revision")&&
            receipt.value("geometryAfterHash")==TypedIntent::fingerprint(actual);
        j.remove("outcomeVerified");j["outcomeNotVerified"]=true;j["outcomePartial"]=round||delta;j["wantsExport"]=false;
        if(verified)j["phase"]=cancel?QStringLiteral("已取消，草稿已保存"):QStringLiteral("已暂停，草稿已保存");
        else if(round||delta)j["phase"]=QStringLiteral("已有写入，待核对");
    } else if(sourceFreshRequired(j)){
        // Native commit precedes refreshProject/feedback signals. A user
        // may cancel reentrantly after the real SQLite write but before
        // executeCommand's done callback. Never pretend that save vanished,
        // never reopen the consumed permit, and never synthesize success.
        const auto pid=j.value("projectId").toString();
        const auto commands=j.value("commands").toArray();
        const auto command=commands.size()==1?commands.first().toObject():QJsonObject{};
        const auto sid=command.value("stepId").toString(),step=id+"/"+sid;
        const auto native=db.get("scopedWriteReceipts",step),actual=db.get("documents",pid);
        const bool round=!pid.isEmpty()&&db.hasRoundEdits(pid,id);
        const bool delta=!sid.isEmpty()&&db.applied("delta/"+pid+"/"+step);
        const bool verified=round&&delta&&db.applied(step)&&sourceFreshReceipt(db,j,command,native)&&
            native.value("afterRevision")==actual.value("revision")&&native.value("afterHash")==ScopeEvidence::snapshotHash(actual);
        j.remove("outcomeVerified");
        j["outcomeNotVerified"]=true;j["outcomePartial"]=round||delta;j["wantsExport"]=false;
        if(verified)j["phase"]=cancel?QStringLiteral("已取消，草稿已保存"):QStringLiteral("已暂停，草稿已保存");
        else if(round||delta||(!sid.isEmpty()&&db.applied(step)))j["phase"]=QStringLiteral("已有写入，待核对");
    } else if(LegacyPublication::published(j)&&j["projectId"]==j["scope"]&&db.hasRoundEdits(j["scope"].toString(),id)){
        // Cancellation after the atomic publication cannot undo the public
        // save or imply that it was never written.
        j["outcomePartial"]=true;
        j["phase"]=cancel?QStringLiteral("已取消，草稿已保存"):QStringLiteral("已暂停，草稿已保存");
    } else if (j.contains("localProjectCommand")) {
        const auto saved=LocalProjectReceipt::inspect(db,j);
        if (saved==LocalProjectReceipt::State::Saved || saved==LocalProjectReceipt::State::Changed)
            j["phase"]=cancel ? "已取消，项目操作已保存" : "已暂停，项目操作已保存";
    }
    if(voiceGain){
        const auto saved=SelectedVoiceGain::writeEvidence(db,j);
        j["outcomePartial"]=saved!=SelectedVoiceGain::WriteEvidence::None;
        j["outcomeNotVerified"]=true;j["wantsExport"]=false;j.remove("outcomeVerified");
        if(saved==SelectedVoiceGain::WriteEvidence::Receipt)j["phase"]="草稿已保存，待核对";
        else if(saved==SelectedVoiceGain::WriteEvidence::Unverified)j["phase"]="写入结果待核对";
    }
    typedPlanSessions.remove(id);
    setGuideStatus(j, "stopped");
    j["interruptedRevision"] = db.get("documents", j["projectId"].toString())["revision"];
    updateJob(j);
    QString s = j["scope"].toString();
    if(pauseScope){
        db.put("paused",s,{{"value",true}});
        mixedPreviewBinding.clear();mixedPreviewNonce.clear();
    }
    if(voiceGain&&!voiceOwner.isEmpty()){
        auto owner=db.get("chat/"+s,j.value("messageId").toString());
        if(owner.value("role")=="user"&&owner.value("id")==j.value("messageId")){
            owner["localEvidenceOnly"]=true;
            recordMessage(s,owner);
        }
    }
    if(!HomeDirectoryBatch::requested(j)||!cancel||!HomeDirectoryBatch::siblingPending(db,j))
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
void Studio::finishVerifiedSelectedPlan(const QJsonObject &requested) {
    // Only the native apply frame calls this helper. Failure propagates
    // to its existing saved-unverified guarded Stop, never generic finish.
    require(selectedPlanCommitted(requested), "草稿已保存，待核对");
    const auto id = requested.value("id").toString();
    const auto rows = planExitRows(db, id, db.get("jobHeads", id));
    require(rows && rows->job.value("status") == "running" &&
        rows->job.value("stage") == "multirole_native_committed" &&
        without(requested, {"reply"}) == rows->job,
        "草稿已保存，待核对");

    const auto &r = *rows;
    const auto profile = r.job.value("sourceUnderstandingMultiRoleGrant").toObject().value("trackProfile");
    const auto text = profile == "wav_only_v1" ? QStringLiteral("草稿已保存，未加外挂字幕。") :
        QStringLiteral("草稿已保存，字幕暂未启用。");
    require((profile.isUndefined() || profile == "wav_only_v1") && requested.value("reply") == text,
        "草稿已保存，待核对");

    auto completed = r.job, owner = r.owner;
    completed["reply"] = text;
    completed["status"] = "completed";
    completed["phase"] = "已完成";
    completed["progress"] = 1.0;
    completed["outcomeVerified"] = true;
    completed["wantsExport"] = false;
    completed.remove("outcomeNotVerified");
    completed.remove("outcomePartial");
    completed["updatedAt"] = nowISO();
    owner["status"] = "done";
    const auto head = jobSummary(completed);
    const auto chat = "chat/" + r.project;
    const auto replyId = newId();
    QJsonObject reply{{"id",replyId},{"createdAt",completed.value("updatedAt")},{"role","assistant"},
        {"text",text},{"status","done"},{"localEvidenceOnly",true},{"replyTo",r.message},{"jobId",id}};

    db.transaction([&] {
        // Retain the live native apply witness through SQLite's write lock.
        // No signal, generic finish/stop hook or assistant dispatch can run
        // between checking custody and closing these exact records.
        require(planExitRowsCurrent(db, r) && db.jobsForMessages({r.message}) == QJsonArray{r.head} &&
            db.get(chat, replyId).isEmpty() && selectedPlanCommitted(requested), "草稿已保存，待核对");
        const auto execution = assistantExecution(completed);
        if (!execution.isEmpty()) reply["execution"] = execution;
        db.put("jobs", id, completed);
        db.put("jobHeads", id, head);
        db.put(chat, r.message, owner);
        db.put(chat, replyId, reply);
        require(db.get("jobs", id) == completed && db.get("jobHeads", id) == head &&
            db.get(chat, r.message) == owner && db.get(chat, replyId) == reply, "草稿已保存，待核对");
    });

    activeJobs.remove(id);
    if (const auto token = sourceAudioCancels.take(id)) token->store(true);
    const auto pid = r.project;
    // Let the applying native frame finish its own draft CAS and retire its
    // review before observers can reenter, close chat, or press Stop.
    QTimer::singleShot(0, this, [this, id, pid] {
        if (shuttingDown) return;
        Diagnostics::record("job.state", {{"jobId",Diagnostics::id(id)},{"projectId",Diagnostics::id(pid)},
            {"stage","multirole_native_committed"},{"status","completed"},{"commandIndex",0},{"commandCount",0}});
        const QPointer<Studio> live(this);
        emit jobsChanged();
        if (!live || live->shuttingDown) return;
        emit conversationChanged();
        if (!live || live->shuttingDown) return;
        safe([&] {
            pump();
            if (live && !live->shuttingDown) live->dispatchNext(pid);
        });
    });
}

void Studio::stopTask() {
    safe([&] {
        ++flashOriginSendGeneration;
#ifdef Q_OS_MACOS
        // Also retire a still-open dialog, before any reentrant notifications.
        const ManualSavedOutputMutationGuard snapshotBoundary(this, true);
#endif
        QString s = scope();
        if(flashOriginRun && flashOriginRun->project==s && flashOriginRun->job.isEmpty())
            stopUnstartedFlashOwner(s,flashOriginRun->owner);
        // send() publishes this owner before dispatchNext() has a job
        // or dispatching entry. Stop retires its exact one-shot witness.
        if(s!="home"&&!selectedVoiceGainSelectionLease.isEmpty()){
            const auto lease=selectedVoiceGainSelectionLease;
            revokeSelectedVoiceGainLease();
            const auto waiting=db.activeMessages(s,false,1);
            const auto owner=waiting.isEmpty()?QJsonObject{}:waiting.first().toObject();
            if(owner.value("status")=="pending"&&SelectedVoiceGain::witnessed(owner,lease)&&
               owner.value("scopeAtSend").toObject().value("projectId")==s)
                setMessageStatus(s,owner.value("id").toString(),"stopped");
        }
        if(selectedRecognitionPreview.snapshot.value("project")==s||selectedRecognition.context.snapshot.value("project")==s)
            observeSelectedRecognition(true);
        if(sourceClock16Lease.project==s){const auto owner=sourceClock16Lease.owner;retireSourceClock16Owner(owner);
            setMessageStatus(s,owner,"stopped");}
        if(sourceComposeContinuation.value("project")==s)cancelSourceCompose();
        // Pending read-only candidate review is not a liveJob head. The
        // ordinary Stop action must retire the native v2 confirmation too.
        if(readonlyIntentUiPrepared.value("normal")==true&&readonlyIntentUiPrepared.value("project")==s)
            discardReadOnlyIntentProposalUi(0);
        for(const auto&id:readonlyIntentRuns.keys())
            if(auto j=db.get("jobs",id);j.value("scope")==s&&j.value("stage")=="readonly_intent_review")
                discardNormalDraftIntentReview(id);
        db.put("paused", s, {{"value", true}});
        mixedPreviewBinding.clear();mixedPreviewNonce.clear();
        for (auto j : db.activeJobHeads()) {
            auto r = j.toObject();
            if ((r["scope"] == s || r["projectId"] == s) && liveJob(r) &&
                db.get("jobHeads", r.value("id").toString()) == r)
                stopJob(r["id"].toString(), false);
        }
        const auto preparing = dispatching.take(s);
        if (!preparing.isEmpty()) {
            if(const auto token=sourceAudioCancels.take(preparing))token->store(true);
            retireLongSourceNativeOwner(s,db.get("chat/"+s,preparing));
            setMessageStatus(s, preparing, "stopped");
            if (auto worker = workers.value("reference/" + preparing)) worker->kill();
        }
        // A native confirmation may exist without a dispatched job (paused
        // queue). Explicit stop also retires that process-local authority.
        if(longSourceNativePreparedAuthority.project==s)discardLongSourceRecognitionPreview();
        for(const auto&mid:longSourceNativeOwnerConfigs.keys()){
            if(longSourceNativeOwnerConfigs.value(mid).project!=s)continue;
            retireLongSourceNativeOwner(s,db.get("chat/"+s,mid));setMessageStatus(s,mid,"stopped");
        }
        emit jobsChanged();
        emit conversationChanged();
        feedback("已停止本轮，草稿可继续手剪");
        pump();
    });
}
void Studio::resumeQueue() {
    if (scope()!="home"&&filmProgress().value("paused").toBool()) { filmFollowup("继续");return; }
    safe([&] {
        QString s = scope();
        const bool wasPaused=db.get("paused",s).value("value").toBool();
        db.erase("paused", s);
        for (auto v : db.activeJobHeads()) {
            auto j = v.toObject();
            if ((j["scope"] == s || j["projectId"] == s) && j["status"] == "paused") {
                const auto id = j.value("id").toString();
                if (id.isEmpty() || selectedPlanReserved(id) || db.get("jobHeads", id) != j) continue;
                j = db.get("jobs", id);
                if (j.value("id") != id || j.value("status") != "paused") continue;
                j["status"] = "cancelled";
                const auto voiceScope=j.value("scope").toString();
                if(!SelectedVoiceGain::reserved(db,voiceScope,j,db.get("chat/"+voiceScope,j.value("messageId").toString()))||
                   SelectedVoiceGain::writeEvidence(db,j)==SelectedVoiceGain::WriteEvidence::None)
                    j["phase"] = "已停止";
                updateJob(j);
            }
        }
        dispatchNext(s);
        pump();
        if(wasPaused&&s!="home"){emit conversationChanged();emit sourceRecognitionChanged();}
    });
}
void Studio::cancelJob(const QString &id) {
    safe([&] {
        const auto job=db.get("jobs",id);
        if (selectedPlanReserved(id)) { stopJob(id, false, true); pump(); return; }
        if(job.value("stage")=="readonly_intent_review"){discardNormalDraftIntentReview(id);return;}
        if(job["status"]=="awaiting_confirmation"&&job["typedPendingProposalId"].isString()){
            discardPendingProposal(job["typedPendingProposalId"].toString());return;
        }
        stopJob(id, false, true);
        pump();
    });
}
void Studio::retryJob(const QString &id) {
    safe([&] {
        require(!selectedPlanReserved(id),"请重新发起本批编排");
        auto j = db.get("jobs", id);
        if(j.value("filmVersion")==1 && j.value("stage")=="filmCheck" && j.value("status")=="failed"){
            require(!j.value("commands").toArray().isEmpty()||j.value("effectsOnly").toBool()||
                    db.hasRoundEdits(j.value("projectId").toString(),id),
                    "上次没有生成剪辑步骤，请调整保留镜头选项或补充文案后重新发起智能剪辑。");
            // A failed review already has a committed edit history. Never
            // replay it, request new media, or export on a review retry.
            const auto pid=j.value("projectId").toString(),mid=j.value("messageId").toString();
            const auto owner=db.get("chat/"+pid,mid),doc=db.get("documents",pid);
            require(!busy() && !activeJobs.contains(id) && !workers.contains(id) && !renderers.contains(id) &&
                    !pid.isEmpty() && scope()==pid && j.value("scope")==pid && j.value("id")==id &&
                    owner["role"]=="user" && owner["filmJob"]==id && owner["text"]==j.value("prompt") &&
                    ProjectRoute::jobValid(db,j) && !j.contains("ownerProjectRoute") && !j.value("manager").toBool() &&
                    !j.value("batch").toBool() && !j.value("filmReplan").toBool() &&
                    j.value("commands").isArray() && j.value("index")==j.value("commands").toArray().size(),
                    "请在原项目中重新检查已保存的剪辑");
            const auto messages=db.latestMessages(pid,32);
            QString latest;
            for(qsizetype i=messages.size();i>0;--i){
                const auto m=messages.at(i-1).toObject();
                if(m["role"]=="user"){latest=m["filmGuideFor"]==id?mid:m["id"].toString();break;}
            }
            require(latest==mid && doc["id"]==pid && doc["revision"].isDouble() &&
                    doc["revision"]==j.value("filmRevision") && doc["revision"]==j.value("interruptedRevision"),
                    "草稿或指令已变化，保留当前剪辑，请重新发起检查");
            for(auto key:{"error","interruptedRevision","outcomeNotVerified","outcomePartial","filmScanned","filmMissingAudio","filmIssues","reply"})
                j.remove(key);
            j["status"]="queued";j["phase"]="重新检查已保存的剪辑";
            j["filmCheckOnly"]=true;j["wantsExport"]=false;
            db.transaction([&]{
                db.erase("paused",pid);
                db.put("jobs",id,j);
                db.put("jobHeads",id,jobSummary(j));
                auto message=owner;message["status"]="running";db.put("chat/"+pid,mid,message);
            });
            Diagnostics::record("job.retry_checkpoint",{{"jobId",Diagnostics::id(id)},{"stage","filmCheck"}});
            emit conversationChanged();emit jobsChanged();pump();return;
        }
        const bool audit = j.value("stage")=="review" && j.value("auditSnapshot").isString();
        if ((j.contains("singleVisionAtSend") || audit) &&
            (j.value("status")=="failed" || j.value("status")=="paused")) {
            const auto pid=j.value("projectId").toString(),mid=j.value("messageId").toString();
            const auto doc=db.get("documents",pid), owner=db.get("chat/"+pid,mid);
            const auto cid=j.value("connectionId").toString();
            const auto model=j.value("requestedModel").toString();
            require(!flashOriginRequired(j) && !activeJobs.contains(id) && !workers.contains(id) &&
                    !pid.isEmpty() && scope()==pid && j.value("scope")==pid && !doc.isEmpty() &&
                    j.value("id")==id && owner.value("role")=="user" && owner.value("text")==j.value("prompt") &&
                    ProjectRoute::jobValid(db,j) && activeConnectionId()==cid &&
                    !model.isEmpty() && db.get("connections",cid).value("model")==model,
                    "请核对原项目和模型后重试");
            const auto messages=db.latestMessages(pid,32);
            QString latest;
            for(qsizetype i=messages.size();i>0;--i){
                const auto m=messages.at(i-1).toObject();
                if(m.value("role")=="user"){latest=m.value("id").toString();break;}
            }
            require(latest==mid,"已有更新指令，请基于当前稿继续");
            if(audit){
                require(!j.value("auditSnapshot").toString().isEmpty() &&
                    ScopeEvidence::snapshotHash(doc)==j.value("auditSnapshot") &&
                    j.value("reviewPass")=="final","草稿已变化，请重新复检");
            }else{
                require(!db.hasRoundEdits(pid,id) && doc.value("clips").toArray().isEmpty() &&
                    j.value("commands").toArray().isEmpty() && j.value("index").toInt()==0 &&
                    QStringList{"prepare","analyze","plan"}.contains(j.value("stage").toString()) &&
                    !ProviderWholeScope::current(db,j,doc).isEmpty() &&
                    owner.value("singleVisionAtSend")==j.value("singleVisionAtSend"),
                    "首剪内容已变化，请核对草稿");
            }
            j["status"]="queued";j["phase"]=audit?"继续在线复检":"继续上次剪辑";
            for(auto k:{"error","outcomeNotVerified","outcomePartial","transientPlanRetries","interruptedRevision"})j.remove(k);
            db.erase("paused",pid);
            setMessageStatus(pid,mid,"running");updateJob(j);
            Diagnostics::record("job.retry_checkpoint",{{"jobId",id},{"stage",j.value("stage")}});
            pump();return;
        }
        require(!j.contains("singleVisionAtSend"),"请重新发起画面剪辑。");
        const auto voiceScope=j.value("scope").toString();
        require(!SelectedVoiceGain::reserved(db,voiceScope,j,db.get("chat/"+voiceScope,j.value("messageId").toString())),
                "请重新选择配音并发起。");
        require(j["status"] == "failed" || j["status"] == "paused" || j["status"] == "cancelled",
                "这个任务无需重试");
        require(!SelectionIntentProposal::marked(db,j),"请重新发起素材规划。");
        require(!j.contains("sourceUnderstandingQueue")&&!SourceUnderstandingCatalog::selectedJobReserved(db,id,j)&&
            !SourceUnderstandingCatalog::selectedJobReserved(db,id,db.get("jobHeads",id)),"请重新授权素材识别。");
        require(!SourceUnderstandingPlanProof::marked(db,j),"请重新发起素材规划。");
        require(!j.contains("mixedCompositionVersion"),"请重新发起素材编排。");
        require(!LegacyCompoundCommit::standardMarked(j,db.get("chat/"+j.value("scope").toString(),j.value("messageId").toString()))&&
            j.value("authorityMode")!="standard_local_exact_compound","请重新发起各片段修改。");
        require(!j["legacyUnconfirmedStep"].toBool(), "旧任务的写入结果待核对，请查看草稿后发新指令");
        require(!sourceFreshRequired(j),"原片核对授权已结束，请重新发起具体指令");
        require(!FiniteArtifact::requested(j),"请重新指定标签和时段。");
        require(!FiniteTiming::requested(j),"请重新指定片段和时间。");
        if(LegacyPublication::published(j)){
            const auto stage=j["stage"].toString();
            require(scope()==j["projectId"]&&LegacyPublication::current(db,j)&&
                ((stage=="legacy_published"&&j["status"]=="paused")||(stage=="export"&&j["wantsExport"].toBool())),
                "已保存重剪，核对草稿后请发新指令");
            j["status"]="queued";j["phase"]="等待核对";j.remove("error");
            db.erase("paused",j["scope"].toString());
            setMessageStatus(j["scope"].toString(),j["messageId"].toString(),"running");updateJob(j);pump();return;
        }
        if(j.contains("creativeIntentKey")){
            require(CreativeAuthority::enabled()&&j["status"]=="paused","请重新发起整片剪辑");
            const auto stage=j["stage"].toString();
            require((stage=="creative_prepare_proof"&&creativeBasis(j)["state"]=="unsealed")||
                (stage=="creative_published"&&db.applied("creative/publish/"+id))||creativeStillCurrent(j),
                "原片或原草稿已变化，请发新指令");
            j["status"]="queued";j["phase"]="等待继续";j.remove("error");db.erase("paused",j["scope"].toString());
            setMessageStatus(j["scope"].toString(),j["messageId"].toString(),"running");updateJob(j);pump();return;
        }
        if(j.contains("typedIntentKey")){
            require(TypedIntent::enabled(),"请重新发起具体指令");
            const auto b=typedBasis(j);require(b["state"]=="bound","请重新发起具体指令");
            const auto intent=j["typedIntentAccepted"].toBool()?b["acceptedIntent"].toObject():TypedIntent::initialIntent(b);
            const auto check=TypedIntent::request(b,intent,{{"kind","next"},{"actual",db.get("documents",j["projectId"].toString())},
                {"journal",typedJournal(j)},{"cancelled",false}});
            require(check["ok"].toBool(),TypedIntent::reason(check));
            require(j["guides"].toArray().isEmpty()&&j["handling"].toArray().isEmpty(),"请重新发起具体指令");
            j["status"]="queued";j["stage"]=j["typedIntentAccepted"].toBool()?"execute":"plan";j["phase"]="等待核验";
            j.remove("error");db.erase("paused",j["scope"].toString());
            setMessageStatus(j["scope"].toString(),j["messageId"].toString(),"running");
            updateJob(j);pump();return;
        }

        const auto target=j["timelineRebuildTarget"].toString(j["projectId"].toString());
        if(QStringList{"failed","cancelled"}.contains(j["status"].toString())&&j["requiresTimelineEdit"].toBool()&&
            j["scope"]==target&&!j["manager"].toBool()&&!j["batch"].toBool()){
            require(scope()==target,"请打开原项目后重试");
            require(!RetryBinding::possiblePublicWrite(db,target,j),"已有修改或写入待核对，请明确剩余操作");
            const auto recent=db.latestMessages(target,32);QJsonObject owner;
            for(qsizetype i=recent.size();i>0;--i)if(recent.at(i-1).toObject()["role"]=="user"){owner=recent.at(i-1).toObject();break;}
            require(owner["id"]==j["messageId"],"请重新发起此剪辑要求");
            require(send(QStringLiteral("重试")),errorText);return;
        }
        const auto project = db.get("projects", target);
        require(project["trashedAt"].toString().isEmpty(), "请先从最近删除恢复项目");
        require(!j["timelineRebuildTarget"].isString() || project["revision"] == j["timelineRebuildBaseRevision"],
                "原时间线已更新，请发一条新的重剪指令");
        j["status"] = "queued";
        j["phase"] = "等待继续";
        j.remove("error");
        for (const auto field : {"repairCount", "stepRepairCount", "completionRepairs", "lastRepairedIndex",
                                 "transientPlanRetries", "planValidationAttempts", "transitionCorrectionRequested", "completionProtocolRepair", "expertRevisionCount",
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
        // list() discards the database key. Keep only self-keyed rows and
        // finish the cursor before recovery writes; replay in original order.
        QList<QJsonObject> heads;
        db.visitNewest("jobHeads", [&](const QString &key, const QJsonObject &head) {
            if (!key.isEmpty() && head.value("id") == key) heads.append(head);
            return true;
        });
        for (auto it = heads.crbegin(); it != heads.crend(); ++it) {
            auto job = *it;
            const auto id=job.value("id").toString();
            if (job.contains("ordinarySelectedPlanVersion") || selectedPlanReserved(id)) {
                if (activeJobs.contains(id)) continue;
                const auto rows = planExitRows(db, id, job, true);
                if (!rows) continue;
                if (planTerminal(job)) {
                    if (recoverSelectedPlanTerminalOwner(db, *rows)) emit conversationChanged();
                } else if (closeSelectedPlanRows(db, *rows, PlanExitKind::Cold)) {
                    emit jobsChanged();
                    emit conversationChanged();
                }
                continue;
            }
            if(QStringList{"pending","queued","running"}.contains(job.value("status").toString())){
                const auto voiceScope=job.value("scope").toString();
                const auto voiceOwner=db.get("chat/"+voiceScope,job.value("messageId").toString());
                if(SelectedVoiceGain::reserved(db,voiceScope,job,voiceOwner)){
                    if(!activeJobs.contains(id))stopJob(id,false,true);
                    continue;
                }
            }
            if(SourceUnderstandingCatalog::selectedJobReserved(db,id,job)||
               SourceUnderstandingCatalog::selectedJobReserved(db,id,db.get("jobs",id))){
                if(QStringList{"pending","queued","running","paused","awaiting_input","awaiting_confirmation"}.contains(job.value("status").toString()))
                    stopSelectedRecognition(job.value("messageId").toString(),id,false);
                continue;
            }
            if(SelectionIntentProposal::marked(db,job)&&
               (job.value("status")=="running"||job.value("status")=="queued"||job.value("status")=="paused"||
                (job.value("status")=="awaiting_input"&&job.value("stage")=="readonly_intent_review"))){
                job=db.get("jobs",job.value("id").toString());
                job["status"]="failed";job["phase"]="需重新发起规划";job["wantsExport"]=false;
                if(!db.get("normalDraftRoleHandoff/v1",job.value("id").toString()).isEmpty()){
                    job["outcomePartial"]=db.hasRoundEdits(job.value("projectId").toString(),job.value("id").toString());
                    if(job.value("outcomePartial")==true)job["phase"]="草稿已保存，待核对";
                }
                if(job.value("stage")=="readonly_intent_review")job["stage"]="readonly_intent_terminal";
                job["outcomeNotVerified"]=true;job.remove("outcomeVerified");
                updateJob(job);setMessageStatus(job.value("scope").toString(),job.value("messageId").toString(),"stopped");
            }
            if(job.value("sourceComposeContinuationVersion")==1&&job.value("stage")=="await_recognition"&&job.value("status")=="awaiting_input"){
                job=db.get("jobs",job.value("id").toString());job["status"]="cancelled";job["phase"]="需重新发起剪辑";
                updateJob(job);setMessageStatus(job.value("scope").toString(),job.value("messageId").toString(),"stopped");
            }
            if((job.value("status")=="running"||job.value("status")=="queued")&&
               (job.contains(LegacyCompoundCommit::standardKey)||job.value("authorityMode")=="standard_local_exact_compound"||
                db.get("chat/"+job.value("scope").toString(),job.value("messageId").toString()).contains(LegacyCompoundCommit::standardKey))){
                job=db.get("jobs",job.value("id").toString());
                const auto jid=job.value("id").toString(),pid=job.value("projectId").toString();
                const bool saved=db.hasRoundEdits(pid,jid)||db.applied(LegacyCompoundCommit::appliedKey(jid));
                job["status"]="failed";job["outcomeNotVerified"]=true;job["outcomePartial"]=saved;job["wantsExport"]=false;
                job.remove("outcomeVerified");job["phase"]=saved?QStringLiteral("草稿已保存，待核对"):QStringLiteral("请重新发起片段修改");
                updateJob(job);setMessageStatus(job.value("scope").toString(),job.value("messageId").toString(),"stopped");
            }
            // Online in-flight work needs an explicit retry after relaunch.
            // Keep the stage and the committed timeline, never replay an edit.
            if (job.value("stage")=="review" && job.value("auditSnapshot").isString() &&
                (job.value("status")=="running" || job.value("status")=="queued") && !activeJobs.contains(id)) {
                job=db.get("jobs",id);
                job["status"]="failed";job["phase"]="在线复检已中断";
                job["error"]="请重试复检";updateJob(job);
                setMessageStatus(job.value("scope").toString(),job.value("messageId").toString(),"error");
            }
            if((db.get("jobs",id).contains("singleVisionAtSend")&&QStringList{"pending","queued","running","paused","awaiting_input","awaiting_confirmation"}.contains(job.value("status").toString()))||
               ((job.contains("mixedCompositionVersion")||SourceUnderstandingPlanProof::marked(db,job))&&(job.value("status")=="running"||job.value("status")=="queued"))){
                job=db.get("jobs",job.value("id").toString());
                const bool saved=db.hasRoundEdits(job.value("projectId").toString(),job.value("id").toString());
                job["status"]="failed";job["outcomeNotVerified"]=true;job["outcomePartial"]=saved;job["wantsExport"]=false;
                job["phase"]=saved?"草稿已保存，待核对":"请重新发起素材规划";updateJob(job);
                setMessageStatus(job.value("scope").toString(),job.value("messageId").toString(),"stopped");
            }
            if(job.contains("sourceUnderstandingQueue")&&(job.value("status")=="running"||job.value("status")=="queued")){
                job=db.get("jobs",job.value("id").toString());
                pauseSourceUnderstandingQueue(job,false);
                job["status"]="cancelled";job["phase"]="等待重新授权";updateJob(job);
                setMessageStatus(job.value("scope").toString(),job.value("messageId").toString(),"stopped");
            }
            if((job["status"]=="running"||job["status"]=="queued")&&!activeJobs.contains(id)){
                auto interruptedJob=db.get("jobs",id);
                if(interruptedJob["id"]==id){
                    interruptedJob["status"]="paused";interruptedJob["phase"]="等待继续";
                    interruptedJob["interruptedRevision"]=db.get("documents",job["projectId"].toString())["revision"];
                    db.transaction([&]{
                        db.put("jobs",id,interruptedJob);
                        db.put("jobHeads",id,jobSummary(interruptedJob));
                        db.put("paused",job["scope"].toString(),{{"value",true}});
                    });
                    job=jobSummary(interruptedJob);
                    Diagnostics::record("job.recovery_paused",{{"jobId",Diagnostics::id(id)}});
                    emit jobsChanged();
                }
            }
            auto &state = indexed[job["messageId"].toString()];
            state.pending = state.pending || !doneJob(job);
            state.failed = state.failed || job["status"] == "failed";
            // Cold launches require an explicit Continue before any work.
        }
        QStringList scopes{"home"};
        for (const auto &entry : db.list("projects")) {
            const auto project = entry.toObject();
            if (project["trashedAt"].toString().isEmpty()) scopes << project["id"].toString();
        }
        bool flashOwnerStopped=false;
        for (const auto &scope : scopes) {
            bool dispatchPending = false;
            for (const auto &entry : db.activeMessages(scope)) {
                const auto message = entry.toObject();
                if (message["role"] != "user") continue;
                const auto mid = message.value("id").toString();
                // The atomic job path is the sole writer for this family.
                // Neither orphaned owners nor aliases permit a second stop.
                if (mid.isEmpty() || message.contains("ordinarySelectedPlanVersion") || selectedPlanReserved(mid) ||
                    message.value("sourceUnderstandingMultiRoleGrant").toObject().contains("ordinaryBatch") ||
                    message.value("sourceUnderstandingMultiRoleSelection").toObject().contains("ordinaryBatch") ||
                    db.get("chat/" + scope, mid) != message) continue;
                if(flashOriginRequired(message) && !flashOriginOwnerCurrent(scope,message) &&
                   stopUnstartedFlashOwner(scope,mid)){flashOwnerStopped=true;continue;}
                if(SelectedVoiceGain::reserved(db,scope,{},message)){
                    if(!SelectedVoiceGain::witnessed(message,selectedVoiceGainSelectionLease)){
                        db.transaction([&]{
                            auto owner=message;owner["localEvidenceOnly"]=true;
                            recordMessage(scope,owner);
                            setMessageStatus(scope,owner.value("id").toString(),"stopped");
                        });
                    }
                    continue;
                }
                if(SourceUnderstandingCatalog::selectedOwnerReserved(db,message.value("id").toString(),message)){
                    const auto owner=message.value("id").toString();
                    stopSelectedRecognition(owner,{},false);setMessageStatus(scope,owner,"stopped");continue;
                }
                if((SelectionIntentProposal::ownerMarked(db,message)||message.contains("mixedCompositionVersion")||message.contains("sourceUnderstandingPlanAtSend")||message.contains(LegacyCompoundCommit::standardKey))&&
                   (message.value("status")=="pending"||message.value("status")=="queued"||message.value("status")=="running")){
                    setMessageStatus(scope,message.value("id").toString(),"stopped");continue;
                }
                if(message.contains("sourceUnderstandingQueue")&&
                   (message.value("status")=="pending"||message.value("status")=="queued"||message.value("status")=="running")){
                    auto recovery=message;recovery["messageId"]=message.value("id");
                    pauseSourceUnderstandingQueue(recovery,false);
                    setMessageStatus(scope,message.value("id").toString(),"stopped");continue;
                }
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
            if (dispatchPending) db.put("paused",scope,{{"value",true}});
        }
        if(flashOwnerStopped)emit conversationChanged();
        restoreManualExport();
        pump();
    });
}
