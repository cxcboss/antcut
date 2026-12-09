#include "shotanalysis.h"
#include "audiotiming.h"
#include "common.h"
#include "core/analysisinput.h"
#include "core/sourceanalysis.h"
#include "core/store.h"
#include <QElapsedTimer>
#include <QProcess>
#include <algorithm>
#include <cmath>

namespace {
QString normalized(const QString &text) {
    return text.normalized(QString::NormalizationForm_KC).toCaseFolded().simplified();
}

QString labelText(const QString &label) {
    // Preserve the classifier's actual label alongside its display translation.
    static const QHash<QString, QString> translations{
        {"outdoor", "户外"}, {"sky", "天空"}, {"tree", "树木"}, {"plant", "植物"}, {"water", "水面"},
        {"building", "建筑"}, {"vehicle", "车辆"}, {"car", "汽车"}, {"mountain", "山"}, {"road", "道路"},
        {"animal", "动物"}, {"dog", "狗"}, {"cat", "猫"}, {"food", "食物"}, {"flower", "花"},
        {"people", "人物"}, {"screen", "屏幕"}, {"screenshot", "屏幕截图"}, {"grass", "草地"},
        {"beach", "海滩"}, {"sunset", "日落"}, {"forest", "森林"}};
    const auto translated = translations.value(label.toLower());
    return translated.isEmpty() ? label : translated + " (" + label + ")";
}

struct Source {
    QJsonObject asset;
    QJsonArray ranges;
    QString signature;
    QSet<QString> refs;
    bool indexed = false;
};

bool match(const QStringList &terms, const QString &text) {
    const auto value = normalized(text);
    return !value.isEmpty() && std::all_of(terms.cbegin(), terms.cend(), [&](const QString &term) {
        return value.contains(term);
    });
}

void addObservation(Source &source, const QStringList &terms, const QJsonObject &segment,
                    QList<QJsonObject> &results, bool speech = false) {
    const qint64 from = segment["startMs"].toInteger(-1), to = segment["endMs"].toInteger(-1);
    const auto sample = segment["sampleMs"].toInteger(speech ? from : -1);
    if (from < 0 || to <= from || to > source.asset["durationMs"].toInteger() || sample < from || sample >= to) return;

    QList<QPair<QString,QString>> fields;
    const auto collect = [&](const QString &type, QString text) {
        text = text.simplified().left(600);
        if (!text.isEmpty()) fields.append({type, text});
    };
    if (speech) {
        collect(QStringLiteral("转写台词"), segment["text"].toString());
    } else {
        for (const auto &word : segment["ocr"].toArray()) collect(QStringLiteral("画面文字"), word.toString());
        collect(QStringLiteral("画面描述"), segment["description"].toString());
        QStringList tags;
        for (const auto &value : segment["labels"].toArray()) {
            const auto label = value.toObject()["label"].toString();
            if (!label.isEmpty()) tags.append(labelText(label));
        }
        if (!tags.isEmpty()) collect(QStringLiteral("画面标签"), tags.join(" · "));
    }
    if (fields.isEmpty()) return;

    for (const auto &value : source.ranges) {
        const auto range = value.toObject();
        const auto left = qMax(from, range["startMs"].toInteger());
        const auto right = qMin(to, range["endMs"].toInteger());
        // Do not claim a word or scene seen only in a discarded portion of the source.
        if (sample < left || sample >= right || (speech && (left != from || right != to))) continue;
        source.indexed = true;
        QStringList lines, kinds;
        for (const auto &[kind, text] : fields) {
            if (match(terms, text)) {
                lines.append(text);
                kinds.append(kind);
                if (terms.isEmpty()) break;
            }
        }
        if (lines.isEmpty()) {
            // Multiple words may match different observations of the same sampled frame.
            QStringList all;
            for (const auto &field : fields) all.append(field.second);
            if (!match(terms, all.join(' '))) continue;
            for (const auto &[kind, text] : fields) {
                if (std::any_of(terms.cbegin(), terms.cend(), [&](const QString &term) { return normalized(text).contains(term); })) {
                    lines.append(text);
                    kinds.append(kind);
                }
            }
        }
        lines.removeDuplicates();
        kinds.removeDuplicates();
        const auto start = speech ? left : qMax(left, sample - 2000);
        const auto end = speech ? right : qMin(right, sample + 2000);
        results.append({{"assetId", source.asset["id"]}, {"name", source.asset["name"]}, {"path", source.asset["path"]},
                        {"signature", source.signature}, {"inMs", start}, {"outMs", end}, {"sampleMs", sample},
                        {"kind", kinds.join(" / ")}, {"evidence", lines.join(" · ")}});
        return;
    }
}

// Legacy captions have timeline coordinates only. The generating revision and a source
// file older than that revision let us recover them without guessing after later edits.
QSet<QString> legacyCaptions(const Store &db, const QJsonObject &document, const QHash<QString, Source> &sources) {
    QSet<QString> result;
    const auto last = db.history(document["id"].toString(), 1, true);
    if (last.isEmpty()) return result;
    const auto edit = last.first().toObject();
    if (edit["undone"].toBool() || (edit["label"] != "生成字幕" && edit["label"] != "一键生成字幕")) return result;
    const auto when = QDateTime::fromString(edit["createdAt"].toString(), Qt::ISODateWithMs);
    const auto clips = document["clips"].toArray();
    for (const auto &item : edit["changes"].toArray()) {
        const auto change = item.toObject(), caption = change["after"].toObject();
        const auto id = caption["transcribedFrom"].toString();
        const auto index = indexOfId(clips, id);
        if (id.isEmpty() || index < 0 || change["space"] != "clips" || !when.isValid()) continue;
        const auto asset = sources.value(clips.at(index).toObject()["assetId"].toString()).asset;
        const QFileInfo file(asset["path"].toString());
        if (file.isFile() && file.lastModified() <= when && file.metadataChangeTime() <= when)
            result.insert(change["id"].toString());
    }
    return result;
}

QJsonObject legacySpeech(const QJsonObject &caption, const QJsonObject &clip) {
    const auto start = clip["startMs"].toInteger();
    const auto length = clip["durationMs"].toInteger();
    const auto span = clip["sourceDurationMs"].toInteger(qRound64(length * clip["speed"].toDouble(1)));
    const auto from = caption["startMs"].toInteger() - start, to = from + caption["durationMs"].toInteger();
    if (length <= 0 || span <= 0 || from < 0 || to > length || to <= from || clip["disabled"].toBool()) return {};
    const auto origin = clip["inMs"].toInteger();
    return {{"assetId", clip["assetId"]}, {"startMs", origin + qRound64(double(from) * span / length)},
        {"endMs", origin + qRound64(double(to) * span / length)}, {"text", caption["text"]}};
}
}

QJsonObject ShotAnalysis::sourceRanges(const QJsonObject &doc, bool wholeSource) {
    auto ranges = Edit::videoSourceRanges(doc);
    QSet<QString> placed;
    for (auto value : doc["clips"].toArray()) {
        const auto clip = value.toObject();
        if (clip["track"] == "video") placed.insert(clip["assetId"].toString());
    }
    for (const auto &value : doc["assets"].toArray()) {
        const auto asset = value.toObject();
        const auto id = asset["id"].toString();
        if (asset["kind"] == "video" && (wholeSource || !placed.contains(id)) && asset["durationMs"].toInteger() > 0)
            ranges[id] = QJsonArray{QJsonObject{{"startMs", 0}, {"endMs", asset["durationMs"]}}};
    }
    return ranges;
}

QJsonObject ShotAnalysis::search(const QString &library, const QString &projectId, const QString &query, bool wholeSource) {
    Store db(library, Store::Access::ReadOnly);
    const auto doc = db.get("documents", projectId);
    require(!doc.isEmpty() && doc["trashedAt"].toString().isEmpty(), "请先打开草稿");
    const auto ranges = sourceRanges(doc, wholeSource);
    QHash<QString, Source> sources;
    QHash<QString, QStringList> paths;
    QStringList order;
    const auto terms = normalized(query).split(' ', Qt::SkipEmptyParts);
    for (const auto &entry : doc["assets"].toArray()) {
        const auto asset = entry.toObject();
        const auto id = asset["id"].toString();
        if (asset["kind"] != "video" || ranges[id].toArray().isEmpty()) continue;
        const QFileInfo file(asset["path"].toString());
        const auto signature = file.isAbsolute() && file.isReadable() ? analysisFileSignature(file.filePath()) : QString();
        order.append(id);
        sources.insert(id, {asset, ranges[id].toArray(), signature, {}});
        if (!signature.isEmpty()) paths[file.canonicalFilePath()].append(id);
    }
    QList<QJsonObject> matches;
    const auto read = [&](Source &source, const QJsonObject &link) {
        const auto ref = link["ref"].toString();
        if (ref.isEmpty() || source.signature.isEmpty() || source.refs.contains(ref) ||
            link["signature"] != source.signature) return;
        source.refs.insert(ref);
        const auto data = db.get(SourceAnalysis::dataSpace, ref);
        for (const auto &v : data["segments"].toArray())
            addObservation(source, terms, v.toObject(), matches);
    };
    QSet<QString> shared;
    for (auto &source : sources) {
        const auto digest = source.asset["contentId"].toString();
        if (digest.isEmpty() || source.signature.isEmpty() || source.asset["contentSignature"] != source.signature) continue;
        db.visitNewest(SourceAnalysis::indexSpace(digest), [&](const QString &, QJsonObject link) {
            shared.insert(source.asset["id"].toString());
            link["signature"] = source.signature;
            read(source, link);
            return true;
        });
    }
    if (!paths.isEmpty()) {
        db.visitNewest("jobHeads", [&](const QString &key, const QJsonObject &head) {
            if (head["projectId"] != projectId || head["manager"].toBool()) return true;
            for (const auto &v : db.get("jobs", key)["analysis"].toArray()) {
                const auto link = v.toObject();
                auto source = sources.find(link["assetId"].toString());
                if (!shared.contains(link["assetId"].toString()) && source != sources.end() && source->asset["path"] == link["path"]) read(*source, link);
            }
            return true;
        });
        db.visitNewest(SourceAnalysis::pathSpace, [&](const QString &key, const QJsonObject &link) {
            // The key starts with a canonical path and a separator. Paths can themselves contain '|'.
            for (auto pos = key.indexOf('|'); pos >= 0; pos = key.indexOf('|', pos + 1)) {
                const auto ids = paths.value(key.left(pos));
                for (const auto &id : ids)
                    if (!shared.contains(id) || key.sliced(pos + 1).startsWith("shot-search-v1|")) read(sources[id], link);
            }
            return true;
        });
    }
    const auto clips = doc["clips"].toArray();
    QSet<QString> legacy;
    bool readLegacy = false;
    for (const auto &entry : clips) {
        const auto caption = entry.toObject();
        const auto parent = caption["transcribedFrom"].toString();
        const auto original = caption["transcriptionOriginal"].toObject();
        if (parent.isEmpty() || caption["track"] != "subtitle" || caption["disabled"].toBool() ||
            caption["text"] != original["text"]) continue;
        auto cue = original["sourceEvidence"].toObject();
        if (cue.isEmpty()) {
            if (!readLegacy) { legacy = legacyCaptions(db, doc, sources); readLegacy = true; }
            const auto i = indexOfId(clips, parent);
            if (!legacy.contains(caption["id"].toString()) || i < 0) continue;
            cue = legacySpeech(original, clips.at(i).toObject());
        } else if (cue["signature"] != sources.value(cue["assetId"].toString()).signature || cue["text"] != original["text"]) {
            continue;
        }
        auto source = sources.find(cue["assetId"].toString());
        if (source != sources.end() && !source->signature.isEmpty())
            addObservation(*source, terms, cue, matches, true);
    }
    db.visitNewest("speechEvidence/" + projectId, [&](const QString &, const QJsonObject &record) {
        auto source = sources.find(record["assetId"].toString());
        if (source != sources.end() && !source->signature.isEmpty() && record["signature"] == source->signature) {
            for (const auto &v : record["segments"].toArray()) addObservation(*source, terms, v.toObject(), matches, true);
        }
        return true;
    });
    std::stable_sort(matches.begin(), matches.end(), [](const QJsonObject &a, const QJsonObject &b) {
        if (a["name"] != b["name"]) return a["name"].toString() < b["name"].toString();
        if (a["assetId"] != b["assetId"]) return a["assetId"].toString() < b["assetId"].toString();
        return a["inMs"].toInteger() < b["inMs"].toInteger();
    });
    QJsonArray rows, assets;
    QJsonObject last;
    int total = 0;
    for (auto hit : matches) {
        const auto from = hit["inMs"].toInteger(), to = hit["outMs"].toInteger();
        const auto prevFrom = last["inMs"].toInteger(), prevTo = last["outMs"].toInteger();
        if (last["assetId"] == hit["assetId"] &&
            (from == prevFrom && to == prevTo ||
             (last["evidence"] == hit["evidence"] && qMin(to, prevTo) - from >= qMin(to - from, prevTo - prevFrom) * 0.65)))
            continue;
        last = hit;
        ++total;
        if (rows.size() < 300) {
            hit["id"] = newId();
            rows.append(hit);
        }
    }
    for (const auto &id : order) {
        const auto &s = sources.constFind(id).value();
        assets.append(QJsonObject{{"id", id}, {"name", s.asset["name"].toString().replace('<', QChar(0x2039))}, {"available", !s.signature.isEmpty()},
                                  {"indexed", s.indexed}});
    }
    return {{"rows", rows}, {"assets", assets}, {"total", total}, {"revision", doc["revision"].toInteger()}};
}

QJsonObject ShotAnalysis::detectScenes(const QString &path, const QJsonArray &ranges,
                                       const std::shared_ptr<std::atomic_bool> &cancel) {
    const auto ffmpeg = AudioTiming::executable("ffmpeg");
    if (ffmpeg.isEmpty()) return {{"error", "ffmpeg_missing"}};
    QJsonArray scenes;
    const auto seconds = [](qint64 ms) { return QString::number(ms / 1000., 'f', 3); };
    QElapsedTimer elapsed;
    elapsed.start();
    for (const auto &v : ranges) {
        if (cancel->load()) return {{"error", "cancelled"}};
        const auto range = v.toObject();
        const auto start = range["startMs"].toInteger(), end = range["endMs"].toInteger();
        if (end <= start) continue;
        QProcess process;
        process.setStandardErrorFile(QProcess::nullDevice());
        process.setProgram(ffmpeg);
        process.setArguments({"-nostdin", "-hide_banner", "-loglevel", "error", "-protocol_whitelist", "file",
            "-format_whitelist", "mov,matroska,avi,mpeg,mpegts,asf,flv,ogg", "-ss", seconds(start),
            "-t", seconds(end - start), "-threads", "2", "-i", "file:" + path, "-map", "0:v:0", "-an", "-sn", "-dn",
            "-filter_threads", "1", "-vf", "setpts=PTS-STARTPTS,scale=160:160:force_original_aspect_ratio=decrease,"
            "scdet=threshold=8:sc_pass=1,metadata=mode=print:key=lavfi.scd.time:file=-", "-f", "null", "-"});
        process.start();
        if (!process.waitForStarted(5000)) return {{"error", "ffmpeg_start_failed"}};
        qint64 left = start;
        while (true) {
            process.waitForFinished(150);
            while (process.canReadLine()) {
                const auto line = process.readLine().trimmed();
                static const QByteArray field("lavfi.scd.time=");
                if (!line.startsWith(field)) continue;
                bool valid = false;
                const auto secondsFromStart = line.sliced(field.size()).toDouble(&valid);
                if (!valid || !std::isfinite(secondsFromStart) || secondsFromStart <= 0 ||
                    secondsFromStart >= (end - start) / 1000.) continue;
                const auto at = start + qRound64(secondsFromStart * 1000.);
                if (at <= left || at >= end) continue;
                scenes.append(QJsonObject{{"startMs", left}, {"endMs", at}});
                left = at;
            }
            if (cancel->load() || elapsed.elapsed() > 15 * 60000 || scenes.size() > 100000) {
                process.kill();
                process.waitForFinished(1500);
                return {{"error", cancel->load() ? "cancelled" : "scene_scan_limit"}};
            }
            if (process.state() == QProcess::NotRunning) break;
        }
        if (process.exitStatus() != QProcess::NormalExit || process.exitCode()) return {{"error", "scene_decode_failed"}};
        scenes.append(QJsonObject{{"startMs", left}, {"endMs", end}});
    }
    // Bound OCR work on long rushes. Selected ranges stay disjoint, and no observation
    // from a selected shot is attributed to the scenes skipped between samples.
    constexpr int budget = 64;
    QJsonArray selected;
    if (scenes.size() <= budget) selected = scenes;
    else for (int i = 0; i < budget; ++i) selected.append(scenes.at(i * (scenes.size() - 1) / (budget - 1)));
    return {{"ranges", selected}, {"totalScenes", scenes.size()}};
}
