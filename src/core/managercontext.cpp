#include "managercontext.h"
#include "analysisinput.h"
#include "common.h"
#include "edits.h"
#include "sourceanalysis.h"
#include <QJsonDocument>
#include <algorithm>

namespace {
using ManagerContext::safeText;

bool isRename(const QString &text) {
    return containsAny(text, {"命名", "改名", "更名", "取名", "起名", "起个名"});
}

bool byContent(const QString &text) {
    return isRename(text) && containsAny(text, {"视频的内容", "视频内容", "画面内容", "素材内容",
        "按视频", "根据视频", "看视频", "按画面", "根据画面", "看画面", "按内容", "根据内容", "按素材", "根据素材"});
}

bool asksAssistantToName(const QString &text) {
    return containsAny(text, {"帮我命名", "你来命名", "帮我起名", "你来起名", "自动命名", "帮我取名", "你来取名"});
}

bool beginsNewTask(const QString &text) {
    return containsAny(text, {"另一个项目", "换个项目", "新的任务", "新任务", "取消刚才", "前面的不用了"});
}

int projectOrdinal(const QString &value) {
    bool numeric = false;
    const auto number = value.toInt(&numeric);
    if (numeric) return number;
    const auto digit = [](QChar character) {
        if (character == u'两') return 2;
        return int(QStringLiteral("一二三四五六七八九").indexOf(character)) + 1;
    };
    if (value.size() == 1) return value.front() == u'十' ? 10 : digit(value.front());
    const auto tens = value.indexOf(u'十');
    if (tens < 0 || tens > 1 || value.size() > tens + 2) return 0;
    const auto prefix = tens == 0 ? 1 : digit(value.front());
    return prefix * 10 + (tens + 1 == value.size() ? 0 : digit(value.back()));
}

void addProject(QJsonArray &targets, const QJsonObject &project, bool includeTrashed, bool prepend = false) {
    const auto id = project["id"].toString();
    if (id.isEmpty() || (!includeTrashed && !project["trashedAt"].toString().isEmpty())) return;
    const QJsonObject row{{"id", id}, {"name", project["name"]}, {"folderId", project["folderId"]}};
    if (targets.contains(row)) return;
    if (prepend) targets.prepend(row);
    else targets.append(row);
}

QJsonArray attachedProjects(const QJsonArray &projects, const QJsonArray &items, bool includeTrashed) {
    QJsonArray targets;
    for (const auto &value : items) {
        const auto attachment = value.toObject();
        if (attachment["role"] == "reference") continue;
        for (const auto &entry : projects) {
            const auto row = entry.toObject();
            if ((attachment["kind"] == "project" && attachment["projectId"] == row["id"]) ||
                (attachment["kind"] == "folder" && !attachment["folderId"].toString().isEmpty() &&
                 attachment["folderId"] == row["folderId"]))
                addProject(targets, row, includeTrashed);
        }
    }
    return targets;
}

QJsonArray namedProjects(const QJsonArray &projects, QString prompt, const QJsonArray &conversation, bool includeTrashed) {
    // A destination or a proposed new title might already be another project's name.
    static const QRegularExpression changeDestination(QStringLiteral(R"(命名为|改名为|改成|改为|更名为)"));
    static const QRegularExpression titleDestination(QStringLiteral(R"(叫作|叫做|名称为)"));
    auto destination = changeDestination.match(prompt);
    if (!destination.hasMatch() && isRename(prompt)) destination = titleDestination.match(prompt);
    if (destination.hasMatch()) prompt.truncate(destination.capturedStart());
    const bool untitled = containsAny(prompt, {"未命名项目", "未命名的项目", "未命名草稿", "未命名的草稿"});
    QHash<QString, QStringList> aliases;
    for (const auto &message : conversation) {
        for (const auto &value : message.toObject()["attachments"].toArray()) {
            const auto row = value.toObject();
            if (row["kind"] == "project" && row["name"] != "未命名项目")
                aliases[row["projectId"].toString()].append(row["name"].toString());
        }
    }
    struct Match {
        QJsonObject project;
        qsizetype start, end;
        bool formerName;
    };
    QList<Match> matches;
    QJsonArray targets;
    for (const auto &entry : projects) {
        const auto row = entry.toObject();
        const auto name = row["name"].toString();
        const auto id = row["id"].toString();
        if (id.isEmpty() || (!includeTrashed && !row["trashedAt"].toString().isEmpty())) continue;
        if (prompt.contains(id) || (untitled && name == "未命名项目")) {
            addProject(targets, row, includeTrashed);
            continue;
        }
        auto names = aliases.value(id);
        names.prepend(name);
        names.removeDuplicates();
        for (const auto &candidate : names) {
            if (candidate.isEmpty() || candidate == "未命名项目") continue;
            if (candidate.size() == 1 && candidate != prompt && !prompt.contains("「" + candidate + "」") &&
                !prompt.contains("“" + candidate + "”")) continue;
            const auto start = prompt.indexOf(candidate, 0, Qt::CaseInsensitive);
            if (start >= 0) matches.append({row, start, start + candidate.size(), candidate != name});
        }
    }
    std::stable_sort(matches.begin(), matches.end(), [](const Match &a, const Match &b) { return a.start < b.start; });
    for (const auto &match : matches) {
        const bool superseded = std::any_of(matches.cbegin(), matches.cend(), [&](const Match &other) {
            return other.start <= match.start && other.end >= match.end &&
                   (other.end - other.start > match.end - match.start || (match.formerName && !other.formerName));
        });
        if (!superseded) addProject(targets, match.project, includeTrashed);
    }
    return targets;
}

QJsonObject messageSummary(const QJsonObject &message, int textLimit) {
    QJsonObject out{{"id", message["id"]}, {"role", message["role"]},
                    {"text", safeText(message["text"].toString(), textLimit)},
                    {"createdAt", message["createdAt"]}, {"status", message["status"]}};
    if (message["replyTo"].isString()) out["replyTo"] = message["replyTo"];
    if (message["jobId"].isString()) out["jobId"] = message["jobId"];
    const auto items = ManagerContext::attachments(message["attachments"].toArray());
    if (!items.isEmpty()) out["attachments"] = items;
    return out;
}

QJsonArray transcript(const QJsonArray &history, qsizetype before, int turnLimit) {
    QSet<QString> turns;
    qsizetype first = before;
    while (first > 0 && turns.size() < turnLimit) {
        const auto row = history.at(--first).toObject();
        if (row["role"] == "user" && !row["credentialSetup"].toBool() && row["localEvidenceOnly"]!=true)
            turns.insert(row["id"].toString());
    }
    QJsonArray messages;
    QString previous;
    for (qsizetype i = first; i < history.size(); ++i) {
        const auto row = history.at(i).toObject();
        if (row["localEvidenceOnly"]==true)continue;
        if (row["role"] == "user") {
            previous = i < before && !row["credentialSetup"].toBool() ? row["id"].toString() : QString();
            if (previous.isEmpty() || !turns.contains(previous)) continue;
        } else if (row["role"] == "assistant") {
            const auto replyTo = row["replyTo"].toString(i < before ? previous : QString());
            if (replyTo.isEmpty() || !turns.contains(replyTo)) continue;
        } else {
            continue;
        }
        messages.append(messageSummary(row, 740));
        if (messages.size() > turnLimit * 2) messages.removeFirst();
    }
    return messages;
}

QJsonObject recordedJob(const QJsonObject &job) {
    QJsonObject result{{"id", job["id"]}, {"projectId", job["projectId"]}, {"status", job["status"]},
                       {"phase", safeText(job["phase"].toString(), 100)}, {"createdAt", job["createdAt"]},
                       {"updatedAt", job["updatedAt"]}, {"name", safeText(job["name"].toString(), 120)},
                       {"request", safeText(job["prompt"].toString(), 350)},
                       {"reply", safeText(job["reply"].toString(), 350)},
                       {"error", safeText(job["error"].toString(), 160)},
                       {"analysisCount", job["analysis"].toArray().size()}};
    const auto commands = job["commands"].toArray();
    QJsonArray actions;
    for (const auto &entry : commands) {
        const auto command = entry.toObject();
        QJsonObject action;
        for (const auto *key : {"type", "startMs", "durationMs", "inMs", "endMs", "track", "clipId"})
            if (command.contains(key)) action[key] = command[key];
        if (command["text"].isString()) action["text"] = safeText(command["text"].toString(), 120);
        actions.append(action);
        if (actions.size() == 8) break;
    }
    result["actions"] = actions;
    result["actionCount"] = commands.size();
    return result;
}

QJsonObject memorySummary(const QJsonObject &item) {
    return {{"id", item["id"]}, {"scope", item["scope"]}, {"updatedAt", item["updatedAt"]},
            {"text", safeText(item["text"].toString(), 400)}};
}

QJsonObject editSummary(QJsonObject record) {
    static const QStringList fields{"id", "assetId", "track", "startMs", "inMs", "durationMs", "text", "name",
        "speed", "enabled", "videoLane", "volume", "transition", "transitionMs", "muted", "color"};
    QJsonArray changes;
    for (const auto &entry : record["changes"].toArray()) {
        const auto patch = entry.toObject();
        const auto field = patch["field"].toString();
        QJsonObject change{{"entity", patch["space"]}, {"id", patch["id"]}, {"field", field}};
        for (const auto *side : {"before", "after"}) {
            const auto value = patch[side];
            if (value.isObject()) {
                const auto entity = value.toObject();
                QJsonObject details;
                for (const auto &key : fields) {
                    const auto property = entity[key];
                    if (property.isString()) details[key] = safeText(property.toString(), 140);
                    else if (property.isDouble() || property.isBool()) details[key] = property;
                }
                if (!details.isEmpty()) change[side] = details;
            } else if (fields.contains(field)) {
                if (value.isString()) change[side] = safeText(value.toString(), 140);
                else if (!value.isUndefined() && !value.isArray()) change[side] = value;
            }
        }
        changes.append(change);
        if (changes.size() == 5) break;
    }
    record["changes"] = changes;
    record["label"] = safeText(record["label"].toString(), 140);
    return record;
}

QJsonObject clipSummary(const QJsonObject &clip) {
    QJsonObject result;
    for (const auto *key : {"id", "assetId", "track", "videoLane", "startMs", "inMs", "durationMs", "speed", "enabled",
                            "volume", "muted", "transition", "transitionMs", "rotation", "opacity", "positionX",
                            "positionY", "scaleX", "scaleY", "flipX", "text", "fontFamily", "fontSize", "color",
                            "bold", "outlineColor", "outlineWidth", "horizontalAlign", "verticalAlign", "rateWPM",
                            "brightness", "contrast", "saturation", "preset", "audioTimbre", "audioEffects"}) {
        const auto value = clip[key];
        if (value.isString()) result[key] = safeText(value.toString(), 220);
        else if (value.isDouble() || value.isBool()) result[key] = value;
        else if (value.isArray() && QString::fromLatin1(key) == "audioEffects") {
            QJsonArray effects;
            for (const auto &effect : value.toArray()) {
                if (effect.isString()) effects.append(safeText(effect.toString(), 60));
                if (effects.size() == 12) break;
            }
            result[key] = effects;
        }
    }
    return result;
}

struct Page {
    static constexpr int size = 5;
    int skip = 0;
    bool more = false;
    QJsonArray records;

    bool append(const QJsonObject &record) {
        if (skip > 0) {
            --skip;
        } else if (records.size() < size) {
            records.append(record);
        } else {
            more = true;
            return false;
        }
        return true;
    }
};

QJsonObject videoSummary(const QJsonObject &analysis, const QJsonObject &reference, const QJsonObject &request) {
    const auto title = analysis["title"].toString();
    const auto fileName = reference["fileName"].toString(analysis["fileName"].toString());
    const auto needle = request["query"].toString().trimmed();
    const auto segments = analysis["segments"].toArray();
    int segmentOffset = qMax(0, request["segmentOffset"].toInt());
    if (!needle.isEmpty() && !title.contains(needle, Qt::CaseInsensitive) &&
        !fileName.contains(needle, Qt::CaseInsensitive)) {
        int match = -1;
        for (int i = 0; i < segments.size(); ++i) {
            const auto source = segments.at(i).toObject();
            const auto content = source["description"].toString() +
                QString::fromUtf8(QJsonDocument(source["ocr"].toArray()).toJson(QJsonDocument::Compact));
            if (content.contains(needle, Qt::CaseInsensitive)) {
                match = i;
                break;
            }
        }
        if (match < 0) return {};
        if (!request.contains("segmentOffset")) segmentOffset = match;
    }
    const auto end = qMin<qsizetype>(segments.size(), qsizetype(segmentOffset) + 8);
    QJsonArray excerpts;
    for (qsizetype i = segmentOffset; i < end; ++i) {
        const auto part = segments.at(i).toObject();
        QJsonArray ocr;
        for (const auto &text : part["ocr"].toArray()) {
            if (text.isString()) ocr.append(safeText(text.toString(), 80));
            if (ocr.size() == 4) break;
        }
        excerpts.append(QJsonObject{{"startMs", part["startMs"]}, {"endMs", part["endMs"]},
            {"sampleMs", part["sampleMs"]}, {"description", safeText(part["description"].toString(), 220)}, {"ocr", ocr},
            {"tone", part["tone"]}, {"averageColor", part["averageColor"]}});
    }
    QJsonObject result{{"fileName", safeText(QFileInfo(fileName).fileName(), 180)},
        {"title", safeText(title, 160)}, {"durationMs", analysis["durationMs"]}, {"source", safeText(analysis["source"].toString(), 100)},
        {"assetId", reference["assetId"]}, {"jobId", reference["jobId"]}, {"sourceRanges", reference["sourceRanges"]},
        {"segments", excerpts}, {"segmentCount", segments.size()}, {"segmentOffset", segmentOffset}};
    if (end < segments.size()) result["nextSegmentOffset"] = end;
    const auto audio = analysis["audio"].toObject();
    if (!audio.isEmpty() && !excerpts.isEmpty()) {
        const auto from = excerpts.first().toObject()["startMs"].toInteger();
        const auto to = excerpts.last().toObject()["endMs"].toInteger();
        QJsonObject sound{{"status", audio["status"]}, {"speakerStatus", audio["speakerStatus"]}, {"speakerCount", audio["speakerCount"]}};
        sound["factEvidenceVersion"] = audio["factEvidenceVersion"];
        for (const auto *key : {"speech", "levels", "speakers", "unverifiedAudioRanges"}) {
            QJsonArray rows;
            for (const auto &entry : audio[key].toArray()) {
                auto row = entry.toObject();
                if (row["endMs"].toInteger() <= from || row["startMs"].toInteger() >= to) continue;
                if (row["text"].isString()) row["text"] = safeText(row["text"].toString(), 350);
                rows.append(row);
            }
            sound[key] = rows;
        }
        result["audio"] = sound;
    }
    return result;
}

void readVideos(const Store &store, const QJsonObject &request, const QJsonObject &document, Page &page) {
    const auto pid = request["projectId"].toString();
    const auto asset = request["assetId"].toString();
    const auto jobId = request["jobId"].toString();
    if (pid.isEmpty() && asset.isEmpty() && jobId.isEmpty()) {
        store.visitNewest(SourceAnalysis::dataSpace, [&](const QString &, const QJsonObject &analysis) {
            const auto record = videoSummary(analysis, {}, request);
            return record.isEmpty() || page.append(record);
        });
        return;
    }

    QSet<QString> seen;
    auto add = [&](QJsonObject reference) {
        const auto ref = reference["ref"].toString();
        if (ref.isEmpty() || seen.contains(ref)) return true;
        seen.insert(ref);
        const auto analysis = store.get(SourceAnalysis::dataSpace, ref);
        if (analysis.isEmpty()) return true;
        const auto record = videoSummary(analysis, reference, request);
        return record.isEmpty() || page.append(record);
    };
    QHash<QString, QJsonObject> sources;
    QSet<QString> shared;
    for (const auto &v : document["assets"].toArray()) {
        const auto row = v.toObject();
        const auto id = row["id"].toString();
        if (row["kind"] != "video" || (!asset.isEmpty() && asset != id)) continue;
        sources.insert(id, row);
        const auto digest = row["contentId"].toString();
        if (!jobId.isEmpty() || digest.isEmpty() || row["contentSignature"] != analysisFileSignature(row["path"].toString())) continue;
        store.visitNewest(SourceAnalysis::indexSpace(digest), [&](const QString &, const QJsonObject &link) {
            shared.insert(id);
            return add({{"ref", link["ref"]}, {"assetId", id}, {"sourceRanges", link["ranges"]},
                        {"fileName", row["name"]}});
        });
        if (page.more) return;
    }
    auto addJob = [&](const QJsonObject &job) {
        if (!pid.isEmpty() && job["projectId"] != pid) return true;
        for (const auto &entry : job["analysis"].toArray()) {
            auto reference = entry.toObject();
            if (!asset.isEmpty() && reference["assetId"] != asset) continue;
            if (jobId.isEmpty() && !document.isEmpty()) {
                const auto id = reference["assetId"].toString();
                const auto source = sources.value(id);
                const auto path = source["path"].toString();
                if (shared.contains(id) || source.isEmpty() || path != reference["path"] ||
                    reference["signature"] != analysisFileSignature(path)) continue;
            }
            reference["jobId"] = job["id"];
            if (!add(reference)) return false;
        }
        return true;
    };
    if (!jobId.isEmpty()) {
        addJob(store.get("jobs", jobId));
        return;
    }
    store.visitNewest("jobHeads", [&](const QString &id, const QJsonObject &head) {
        return (!pid.isEmpty() && head["projectId"] != pid) || head["manager"].toBool() ||
            addJob(store.get("jobs", id));
    });
    if (page.more || document.isEmpty()) return;

    // The source path index also covers projects whose original analysis job is gone.
    QList<QPair<QString, QString>> paths;
    for (const auto &entry : document["assets"].toArray()) {
        const auto row = entry.toObject();
        const auto id = row["id"].toString();
        if (row["kind"] != "video" || (!asset.isEmpty() && asset != id)) continue;
        const QFileInfo source(row["path"].toString());
        if (source.filePath().isEmpty()) continue;
        if (shared.contains(id)) continue;
        paths.append({source.absoluteFilePath() + "|", id});
        const auto canonical = source.canonicalFilePath();
        if (!canonical.isEmpty() && canonical != source.absoluteFilePath()) paths.append({canonical + "|", id});
    }
    if (paths.isEmpty()) return;
    store.visitNewest(SourceAnalysis::pathSpace, [&](const QString &key, const QJsonObject &index) {
        for (const auto &[path, id] : paths) {
            if (key.startsWith(path) && index["signature"] == analysisFileSignature(sources.value(id)["path"].toString()))
                return add({{"ref", index["ref"]}, {"assetId", id}});
        }
        return true;
    });
}
}

QString ManagerContext::safeText(QString text, int limit) {
    static const QRegularExpression sensitive(QStringLiteral(
        R"rx((?:bearer\s+|(?:api[ _-]?key|x-api-key|密钥|authorization|api[ _-]?token)\s*["']?\s*[:=：]\s*["']?)[^\s"'\x60。；，]+|\b(?:sk-|tp-|ttp-|AIza)[A-Za-z0-9._-]{12,}|(?:file://|/Users/|/home/|/Volumes/|/(?:private/)?var/folders/|[A-Z]:\\)[^\n"'\x60。；，]+)rx"),
        QRegularExpression::CaseInsensitiveOption);
    text.replace(sensitive, QStringLiteral("[已隐藏]"));
    return text.left(limit);
}

QString ManagerContext::explicitMemory(const QString &prompt) {
    static const QRegularExpression remember(QStringLiteral(
        R"(^\s*(?:请你|帮我|请|麻烦你)?(?:长期记住|记住|记下来|记一下)(?!\s*(?:了什么|了哪些|了吗|什么|哪些|多少))\s*[：:，,]?\s*(.{2,})$)"),
        QRegularExpression::DotMatchesEverythingOption);
    return safeText(remember.match(prompt).captured(1).trimmed(), 1000);
}

QString ManagerContext::preference(const QString &prompt) {
    const auto explicitText = explicitMemory(prompt);
    if (!explicitText.isEmpty()) return explicitText;
    static const QRegularExpression durable(QStringLiteral(
        R"(^\s*((?:我平时|我一般|我通常|我更|我一直|我)(?:习惯|喜欢|希望默认|不喜欢)[^。；;？！!?\n]{2,}|(?:今后|以后|之后|往后|从今以后)(?:默认|都|一律)[^。；;？！!?\n]{2,}))"));
    auto text = durable.match(prompt).captured(1).trimmed();
    const auto extra = text.indexOf(QRegularExpression(QStringLiteral(R"([，,]\s*(?:然后|同时|顺便|再帮我|另外))")));
    if (extra >= 0) text.truncate(extra);
    if (text.endsWith("吗") || text.endsWith("行吗")) return {};
    return safeText(text, 600);
}

QJsonArray ManagerContext::attachments(const QJsonArray &items) {
    QJsonArray output;
    for (const auto &value : items) {
        const auto item = value.toObject();
        QJsonObject row{{"kind", item["kind"]}, {"name", safeText(item["name"].toString(), 160)}};
        for (const auto *key : {"role", "projectId", "folderId"})
            if (item[key].isString()) row[key] = item[key];
        output.append(row);
        if (output.size() == 32) break;
    }
    return output;
}

ManagerContext::Dialogue ManagerContext::dialogue(const Store &store, const QJsonObject &job,
                                                   const QJsonArray &projects) {
    Dialogue result;
    const auto prompt = job["prompt"].toString().trimmed();
    const auto items = job["attachments"].toArray();
    const bool includeTrashed = containsAny(prompt, {"恢复", "最近删除", "回收站"});
    const auto compact = prompt.simplified().remove(QRegularExpression(QStringLiteral("[\\s。！!？?，,]+")));
    const bool confirms = QStringList{"全部", "都要", "全都", "都", "这些都要", "全部都要", "是", "是的", "好", "好的",
                                     "可以", "就这些", "照做", "就这么做", "继续", "按这个做"}.contains(compact);
    static const QRegularExpression ordinal(QStringLiteral(R"(第\s*([0-9一二三四五六七八九十两]+)\s*[个条项])"));
    const bool refersBack = confirms || containsAny(prompt, {"这个", "这些", "那个", "那些", "这几个", "那几个", "它", "该项目",
        "这段", "那段", "这份", "那份", "这批", "那批", "这组", "那组", "刚拖",
        "前面", "前一个", "后一个", "最后一个", "刚才", "刚刚", "上面", "之前", "上一", "同样", "继续"}) || ordinal.match(prompt).hasMatch() ||
        (isRename(prompt) && compact.size() <= 24);
    const bool handoff = refersBack && !beginsNewTask(prompt) && job["sourcePaths"].toArray().isEmpty();

    qsizetype current = 0;
    const auto mid = job["messageId"].toString();
    const auto history = mid.isEmpty() ? QJsonArray{} : store.chatContext("home", mid, {}, 10, current);
    result.messages = transcript(history, current, 10);
    result.projects = attachedProjects(projects, items, includeTrashed);
    if (result.projects.isEmpty()) result.projects = namedProjects(projects, prompt, result.messages, includeTrashed);
    const bool explicitlySelected = !result.projects.isEmpty();

    QSet<QString> turnIds;
    for (const auto &value : result.messages)
        if (value.toObject()["role"] == "user") turnIds.insert(value.toObject()["id"].toString());
    QHash<QString, QJsonArray> savedFocus, producedProjects;
    QSet<QString> groundedTurns;
    const auto relatedJobs = store.jobsForMessages(turnIds.values());
    for (qsizetype i = relatedJobs.size(); i-- > 0;) {
        const auto head = relatedJobs.at(i).toObject();
        const auto id = head["id"].toString();
        const auto turn = head["messageId"].toString();
        if (head["scope"] != "home") continue;
        if (head["manager"].toBool()) {
            if (savedFocus.contains(turn)) continue;
            const auto historical = store.get("jobs", id).value("focusProjects");
            if (historical.isArray()) {
                const auto saved = historical.toArray();
                if (!saved.isEmpty()) groundedTurns.insert(turn);
                auto &targets = savedFocus[turn];
                for (const auto &value : saved) {
                    const auto projectId = value.toObject()["id"].toString();
                    addProject(targets, store.get("projects", projectId), includeTrashed);
                }
            }
        } else if (!head["analysisOnly"].toBool() && !head["exportOnly"].toBool() &&
                   head["projectId"].isString()) {
            const auto project = store.get("projects", head["projectId"].toString());
            addProject(producedProjects[turn], project, includeTrashed, true);
        }
    }
    auto previousProjects = [&](const QJsonObject &prior) {
        const auto turn = prior["id"].toString();
        if (savedFocus.contains(turn))
            return groundedTurns.contains(turn) ? savedFocus.value(turn) : producedProjects.value(turn);
        auto targets = attachedProjects(projects, prior["attachments"].toArray(), includeTrashed);
        if (targets.isEmpty()) targets = namedProjects(projects, prior["text"].toString(), {}, includeTrashed);
        if (targets.isEmpty()) targets = producedProjects.value(turn);
        return targets;
    };

    qsizetype first = current;
    bool priorRename = false, priorContent = false, carryIntent = handoff;
    bool inheritsSelection = handoff && result.projects.isEmpty() && items.isEmpty();
    for (int previousUsers = 0; first > 0 && previousUsers < 10;) {
        --first;
        const auto prior = history.at(first).toObject();
        if (prior["role"] != "user" || prior["credentialSetup"].toBool()) continue;
        ++previousUsers;
        const auto previousText = prior["text"].toString();
        if (inheritsSelection) {
            result.projects = previousProjects(prior);
            inheritsSelection = result.projects.isEmpty() && prior["attachments"].toArray().isEmpty() &&
                !groundedTurns.contains(prior["id"].toString()) && !beginsNewTask(previousText);
        }
        if (!carryIntent) continue;
        // Stop carrying action intent across a distinct user request. The past text
        // remains available for the model to answer questions about it.
        if (beginsNewTask(previousText) || (!isRename(previousText) &&
            containsAny(previousText, {"导出", "学习风格", "删除", "剪辑", "新建", "查看", "查一下"}))) {
            carryIntent = false;
            continue;
        }
        priorRename |= isRename(previousText);
        priorContent |= byContent(previousText) || asksAssistantToName(previousText);
    }

    QString latestAnswer;
    for (qsizetype i = 0; i < result.messages.size(); ++i) {
        auto message = result.messages.at(i).toObject();
        if (message["role"] == "assistant") {
            latestAnswer = message["text"].toString();
        } else {
            const auto targets = previousProjects(message);
            if (!targets.isEmpty()) {
                message["focusProjects"] = targets;
                result.messages.replace(i, message);
            }
        }
    }

    auto positions = ordinal.globalMatch(prompt);
    if (positions.hasNext()) {
        QJsonArray selected;
        while (positions.hasNext()) {
            const int order = projectOrdinal(positions.next().captured(1));
            if (order <= 0 || order > result.projects.size()) {
                selected = {};
                break;
            }
            const auto project = result.projects.at(order - 1);
            if (!selected.contains(project)) selected.append(project);
        }
        result.projects = selected;
    } else if (containsAny(prompt, {"前一个", "后一个", "最后一个"})) {
        if (result.projects.size() == 2 || (prompt.contains("最后一个") && !result.projects.isEmpty())) {
            const auto target = prompt.contains("前一个") ? result.projects.first() : result.projects.last();
            result.projects = {target};
        } else result.projects = {};
    } else if (handoff && !explicitlySelected && result.projects.size() > 1 &&
               containsAny(prompt, {"这个项目", "那个项目", "该项目", "这一个", "那一个"}) &&
               !containsAny(prompt, {"这些", "那些", "它们", "两个", "全部"})) {
        result.projects = {};
    }
    static const QRegularExpression decline(QStringLiteral(
        R"((?:不要|不需要|不用|别|先不|取消|停止|禁止)[^，。；！？,;!?]{0,16}(?:命名|改名|更名|取名|起名))"));
    result.renameDeclined = decline.match(prompt).hasMatch();
    result.renameRequested = !result.renameDeclined && (isRename(prompt) || (handoff && priorRename));
    const bool literalName = containsAny(prompt, {"命名为", "改名为", "改成", "改为", "更名为", "叫作", "叫做", "名称为"});
    result.titleFromContent = !literalName && !result.renameDeclined && (byContent(prompt) || asksAssistantToName(prompt) ||
        (confirms && handoff && priorRename && !latestAnswer.startsWith("已按视频内容命名") &&
         (priorContent || byContent(latestAnswer))));
    return result;
}

QJsonArray ManagerContext::projectConversation(const Store &store, const QString &editingId, const QJsonObject &job) {
    const auto projectId = job["timelineRebuildTarget"].toString(editingId);
    if (projectId.isEmpty()) return {};
    const bool direct = job["scope"] == projectId;
    const auto mid = direct ? job["messageId"].toString() : QString();
    if (direct && mid.isEmpty()) return {};
    qsizetype before = 0;
    const auto history = store.chatContext(projectId, mid, job["createdAt"].toString(), 7, before);
    return transcript(history, before, 7);
}

QJsonArray ManagerContext::memories(const Store &store, const QJsonArray &projects) {
    QSet<QString> selected{"global"};
    for (const auto &entry : projects) selected.insert(entry.toObject()["id"].toString());
    QList<QJsonObject> entries;
    for (const auto &value : store.list("memory")) {
        const auto row = value.toObject();
        if (selected.contains(row["scope"].toString("global"))) entries.append(row);
    }
    std::sort(entries.begin(), entries.end(), [](const QJsonObject &a, const QJsonObject &b) {
        return a["updatedAt"].toString() > b["updatedAt"].toString();
    });
    QJsonArray output;
    for (const auto &row : entries) {
        output.append(memorySummary(row));
        if (output.size() == 8) break;
    }
    return output;
}

QJsonObject ManagerContext::recordRequest(const QJsonObject &input) {
    static const QSet<QString> kinds{"jobs", "edits", "videoAssets", "videoAnalysis", "messages", "memories", "project"};
    const auto kind = input["kind"].toString();
    if (!kinds.contains(kind)) return {};
    QJsonObject request{{"kind", kind}};
    for (const auto *key : {"projectId", "jobId", "assetId", "clipId", "query"}) {
        const auto value = safeText(input[key].toString().trimmed(), 180);
        if (!value.isEmpty()) request[key] = value;
    }
    for (const auto *key : {"offset", "segmentOffset"}) {
        const auto value = input[key].toInt();
        if (value > 0) request[key] = value;
    }
    return request;
}

QJsonObject ManagerContext::lookup(const Store &store, const QJsonObject &request) {
    const auto kind = request["kind"].toString();
    const auto pid = request["projectId"].toString();
    const auto jobId = request["jobId"].toString();
    const auto offset = qMax(0, request["offset"].toInt());
    const auto needle = request["query"].toString().trimmed();
    Page page{offset};
    auto append = [&](const QJsonObject &row) {
        return (!needle.isEmpty() &&
                !QString::fromUtf8(QJsonDocument(row).toJson(QJsonDocument::Compact)).contains(needle, Qt::CaseInsensitive)) ||
               page.append(row);
    };
    const auto document = pid.isEmpty() ? QJsonObject{} : store.get("documents", pid);
    QJsonObject projectInfo;
    if (kind == "jobs") {
        auto job = [&](const QJsonObject &value) {
            return value.isEmpty() || value["manager"].toBool() || value["localEvidenceOnly"]==true ||
                (!pid.isEmpty() && value["projectId"] != pid) ||
                append(recordedJob(value));
        };
        if (!jobId.isEmpty())
            job(store.get("jobs", jobId));
        else
            store.visitNewest("jobHeads", [&](const QString &id, const QJsonObject &head) {
                return head["manager"].toBool() || (!pid.isEmpty() && head["projectId"] != pid) ||
                    job(store.get("jobs", id));
            });
    } else if (kind == "edits") {
        if (pid.isEmpty()) return {{"request", request}, {"error", "读取编辑流水需要指定项目 ID"}};
        for (const auto &entry : store.history(pid, Page::size + 1, true, "AI", offset))
            page.records.append(editSummary(entry.toObject()));
        page.more = page.records.size() > Page::size;
        if (page.more) page.records.removeLast();
    } else if (kind == "project") {
        if (document.isEmpty()) return {{"request", request}, {"error", "读取项目详情需要指定现有项目 ID"}};
        for (const auto *key : {"id", "name", "folderId", "width", "height", "fps", "revision", "createdAt", "updatedAt",
                                "workRange", "writingStyleId", "paceStyleId", "voiceStyleId"})
            if (document.contains(key)) projectInfo[key] = document[key];
        const auto clips = document["clips"].toArray();
        projectInfo["clipCount"] = clips.size();
        projectInfo["assetCount"] = document["assets"].toArray().size();
        const auto requestedClip = request["clipId"].toString();
        for (const auto &entry : clips) {
            const auto clip = entry.toObject();
            if ((!requestedClip.isEmpty() && clip["id"] != requestedClip)) continue;
            if (!append(clipSummary(clip))) break;
        }
    } else if (kind == "videoAssets") {
        if (document.isEmpty()) return {{"request", request}, {"error", "读取视频列表需要指定现有项目 ID"}};
        const auto ranges = Edit::videoSourceRanges(document);
        for (const auto &entry : document["assets"].toArray()) {
            const auto asset = entry.toObject();
            if (asset["kind"] != "video") continue;
            if (!append({{"assetId", asset["id"]}, {"name", safeText(asset["name"].toString(), 160)},
                         {"durationMs", asset["durationMs"]}, {"activeRanges", ranges[asset["id"].toString()]}}))
                break;
        }
    } else if (kind == "videoAnalysis") {
        readVideos(store, request, document, page);
    } else if (kind == "messages") {
        if (!pid.isEmpty() && document.isEmpty())
            return {{"request", request}, {"error", "找不到这个项目的对话"}};
        store.visitNewest("chat/" + (pid.isEmpty() ? QStringLiteral("home") : pid),
            [&](const QString &, const QJsonObject &row) {
                return row["credentialSetup"].toBool() || row["localEvidenceOnly"]==true || append(messageSummary(row, 500));
            });
    } else if (kind == "memories") {
        store.visitNewest("memory", [&](const QString &, const QJsonObject &item) {
            return (!pid.isEmpty() && item["scope"] != pid && item["scope"] != "global") || append(memorySummary(item));
        });
    } else {
        return {{"request", request}, {"error", "不支持的记录查询"}};
    }
    QJsonObject output{{"request", request}, {"records", page.records}};
    if (!projectInfo.isEmpty()) output["project"] = projectInfo;
    if (page.more) output["nextOffset"] = qint64(offset) + Page::size;
    return output;
}
