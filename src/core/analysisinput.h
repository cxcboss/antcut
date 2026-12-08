#pragma once
#include "edits.h"
#include <QDateTime>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSet>

inline QJsonObject analysisSampling(const QJsonArray &ranges, int sourceEdge, int threads, quint64 memoryBytes,
                                    bool libraryScan = false, bool titleScan = false, bool everySecond = false) {
    const bool constrained = threads <= 4 || (memoryBytes > 0 && memoryBytes <= (quint64(8) << 30));
    qint64 duration = 0;
    for (const auto &value : ranges) {
        const auto range = value.toObject();
        duration += qMax<qint64>(0, range["endMs"].toInteger() - range["startMs"].toInteger());
    }
    const bool shortClip = duration <= 12000, longClip = duration >= 120000;
    const int maxEdge = shortClip ? (constrained ? 640 : 768) : longClip ? (constrained ? 320 : 384)
                                                                          : (constrained ? 384 : 512);
    const int edge = sourceEdge > 0 ? qMin(sourceEdge, maxEdge) : maxEdge;
    if (everySecond) {
        QJsonArray samples;
        for (const auto &value : ranges) {
            const auto range = value.toObject();
            const auto end = range["endMs"].toInteger();
            for (auto at = range["startMs"].toInteger(); at < end; at += 1000)
                samples.append(QJsonObject{{"startMs", at}, {"endMs", qMin(end, at + 1000)}, {"sampleMs", at}});
        }
        return {{"samples", samples}, {"maxEdge", qMin(edge, 640)}, {"quality", 66},
                {"workers", 1}, {"decoderThreads", constrained ? 1 : 2}};
    }
    const int spacing = constrained ? 6000 : shortClip ? 2500 : 4000;
    const int budget = libraryScan ? (constrained ? 3 : 5) : (constrained ? 12 : 20);
    QList<int> counts(ranges.size(), 1);
    if (titleScan && ranges.size() == 1) {
        const auto range = ranges.first().toObject();
        const auto span = range["endMs"].toInteger() - range["startMs"].toInteger();
        counts[0] = span >= 1400 ? 3 : span >= 700 ? 2 : 1;
    }
    // Give every retained interval a frame, then distribute remaining samples over the largest gaps.
    for (auto total = titleScan && ranges.size() == 1 ? counts.first() : ranges.size(); total < budget; ++total) {
        qint64 widest = spacing;
        qsizetype which = -1;
        for (qsizetype i = 0; i < ranges.size(); ++i) {
            const auto range = ranges[i].toObject();
            const auto gap = (range["endMs"].toInteger() - range["startMs"].toInteger()) / counts[i];
            if (gap > widest) { widest = gap; which = i; }
        }
        if (which < 0) break;
        ++counts[which];
    }
    QJsonArray samples;
    for (qsizetype i = 0; i < ranges.size(); ++i) {
        const auto range = ranges[i].toObject();
        const auto start = range["startMs"].toInteger(), span = range["endMs"].toInteger() - start;
        for (int j = 0; span > 0 && j < counts[i]; ++j) {
            const auto left = start + span * j / counts[i], right = start + span * (j + 1) / counts[i];
            samples.append(QJsonObject{{"startMs", left}, {"endMs", right}, {"sampleMs", left + (right - left) / 2}});
        }
    }
    const int quality = shortClip ? 72 : longClip ? 52 : 62;
    return {{"samples", samples}, {"maxEdge", edge}, {"quality", quality},
            {"workers", constrained || samples.size() <= 4 ? 1 : 2}, {"decoderThreads", constrained ? 1 : 2}};
}

// Bind evidence to the particular contents at a path, including replacements and in-place edits.
inline QString analysisFileSignature(const QString &path) {
    const QFileInfo file(path);
    if (!file.isFile()) return {};
    return QString::number(file.size()) + "/" + QString::number(file.lastModified().toMSecsSinceEpoch())
        + "/" + QString::number(file.metadataChangeTime().toMSecsSinceEpoch());
}

// Names and library statistics are available even when an offline project cannot decode its media.
inline bool requestsProjectMetadata(const QJsonObject &job) {
    if (job["nameFromContent"].toBool() || job["analysisOnly"].toBool())
        return false;
    for (const auto *key : {"sourcePaths", "attachments", "handling", "acceptedGuides"})
        if (!job[key].toArray().isEmpty()) return false;
    static const QRegularExpression metadata(QStringLiteral(
        R"(^(?:请|帮我|麻烦|把|将|一下|这个|当前|本|的|项目|草稿|文件|\s)*)"
        R"((?:(?:更名|改名|命名|重命名|项目名改为|项目名改成)(?:(?!然后|同时|顺便|并|再把|再将)[^，。；、,;\n])*)"
        R"(|(?:查看|显示|列出|查询|统计|看看|打开)(?:一下)?(?:全部|所有|本次|当前|本机|项目|剪辑|的|\s)*)"
        R"((?:用量|消耗|历史|操作历史|编辑历史|修改记录|项目列表|全部项目|模型连接|连接列表|已有风格|风格列表|素材目录|记忆))[。！？!?]?$)"));
    return metadata.match(job["prompt"].toString().trimmed()).hasMatch();
}

bool usesSourceLibrary(const QJsonObject &job, bool hasTimelinePicture);
bool officialVisionModel(const QJsonObject &connection);

inline QSet<QString> placedAssets(const QJsonObject &document) {
    QSet<QString> ids;
    for (const auto &entry : document["clips"].toArray())
        ids.insert(entry.toObject()["assetId"].toString());
    return ids;
}

inline QJsonObject requiredVideoRanges(const QJsonObject &job, const QJsonObject &document) {
    // Keep the active source ranges for timeline clips and inspect whole, unused files
    // only when the request also involves the media bin.
    const bool explicitAnalysis = job["analysisOnly"].toBool();
    if (!explicitAnalysis && requestsProjectMetadata(job)) return {};
    if (job["sourceStudy"].toBool() && job["reviewRevision"].isObject() && !job["manualContinuation"].toBool()) {
        const auto studied = job["analysisRanges"].toObject();
        if (!studied.isEmpty()) return studied;
    }
    QJsonObject ranges;
    QSet<QString> placed;
    if (!explicitAnalysis) {
        ranges = Edit::videoSourceRanges(document);
        if (!usesSourceLibrary(job, !ranges.isEmpty())) return ranges;
        placed = placedAssets(document);
    }
    const auto selected = job["analysisRequest"].toObject()["assetId"].toString();
    const auto failed = job["failedLibraryAnalysis"].toArray();
    for (const auto &entry : document["assets"].toArray()) {
        const auto asset = entry.toObject();
        const auto id = asset["id"].toString();
        const bool image = asset["kind"] == "image" && (!explicitAnalysis || !selected.isEmpty());
        const auto duration = image ? 3000 : asset["durationMs"].toInteger();
        if ((!image && asset["kind"] != "video") || id.isEmpty() || duration <= 0 ||
            (!selected.isEmpty() && id != selected) || placed.contains(id) || failed.contains(id))
            continue;
        if (!QFileInfo(asset["path"].toString()).isFile()) continue;
        ranges[id] = QJsonArray{QJsonObject{{"startMs", 0}, {"endMs", duration}}};
    }
    return ranges;
}
