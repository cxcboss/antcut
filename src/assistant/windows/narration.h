#pragma once
#include <QJsonArray>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSet>
#include <algorithm>

namespace WindowsNarration {
inline QJsonArray shots(const QJsonObject &request) {
    QJsonArray ordered;
    qint64 cursor = 0;
    for (const auto &part : request["localLibraryCut"].toArray()) {
        auto shot = part.toObject();
        shot["startMs"] = cursor;
        cursor += shot["durationMs"].toInteger();
        ordered.append(shot);
    }
    if (!ordered.isEmpty()) return ordered;
    QList<QJsonObject> clips;
    for (const auto &entry : request["project"].toObject()["clips"].toArray()) {
        const auto clip = entry.toObject();
        if (clip["track"] == "video" && !clip["disabled"].toBool()) clips.append(clip);
    }
    std::stable_sort(clips.begin(), clips.end(), [](const auto &a, const auto &b) {
        return a["startMs"].toInteger() < b["startMs"].toInteger();
    });
    for (const auto &clip : clips) ordered.append(clip);
    return ordered;
}

inline QJsonArray cues(const QJsonObject &request, const QString &prompt) {
    if(request.value("suppressDerivedNarration").toBool()||request.value("dialogueContract").isObject())return {};
    const bool narrate = request["sceneNarration"].toBool() ||
        prompt.contains(QRegularExpression("旁白|解说|配音|讲解|剪辑成片|剪成短片|剪成片|智能剪辑|按.{0,20}风格.{0,8}剪"));
    const bool voice = narrate && !prompt.contains(QRegularExpression("只.{0,4}字幕|仅.{0,4}字幕|(?:不要|不加|不做|无需).{0,4}(?:旁白|配音|解说)"));
    const bool captions = (narrate || prompt.contains("字幕")) &&
        !prompt.contains(QRegularExpression("纯配音|只.{0,4}配音|(?:不要|不加|无需).{0,4}字幕"));
    QJsonArray cues;
    if (!voice && !captions) return cues;
    const auto style = request["style"].toObject();
    const auto writing = style["writing"].toString();
    QHash<QString, QJsonArray> evidence;
    for (const auto &entry : request["analysis"].toArray()) {
        const auto record = entry.toObject();
        evidence.insert(record["assetId"].toString(), record["analysis"].toObject()["segments"].toArray());
    }
    QString preset;
    for (const auto &entry : request["library"].toObject()["voices"].toArray()) {
        const auto option = entry.toObject();
        const auto name = option["name"].toString();
        if (!name.isEmpty() && prompt.contains(name)) { preset = option["id"].toString(); break; }
    }
    QSet<QString> used;
    qint64 previousEnd = 0;
    for (const auto &value : shots(request)) {
        const auto clip = value.toObject();
        const auto start = clip["startMs"].toInteger(), duration = clip["durationMs"].toInteger();
        const auto in = clip["inMs"].toInteger();
        const auto span = clip["sourceDurationMs"].toInteger(qRound64(duration * clip["speed"].toDouble(1)));
        if (span <= 0 || duration <= 0) continue;
        for (const auto &item : evidence.value(clip["assetId"].toString())) {
            const auto segment = item.toObject();
            const auto from = segment["startMs"].toInteger(), end = segment["endMs"].toInteger();
            const auto sample = segment["sampleMs"].toInteger((from + end) / 2);
            if (sample < in || sample >= in + span || end <= in || from >= in + span) continue;
            const auto at = qMax(previousEnd, start + qRound64(double(qMax(in, from) - in) * duration / span));
            const auto until = start + qRound64(double(qMin(in + span, end) - in) * duration / span);
            if (until - at < 450) continue;
            QString line = segment["description"].toString().simplified();
            if (line.isEmpty())
                for (const auto &word : segment["ocr"].toArray()) {
                    line = word.toString().simplified();
                    if (!line.isEmpty()) break;
                }
            if (line.isEmpty() || used.contains(line)) continue;
            used.insert(line);
            if (writing.contains("第一人称")) line.prepend("我看到，");
            if (style["features"].toObject()["questionStyle"].toBool() && cues.isEmpty())
                line.prepend("你注意到了吗？");
            const auto length = qMin<qint64>(12000, until - at);
            const int budget = qBound(4, int(length * 5 / 1000), 55);
            if (line.size() > budget) {
                const auto cut = line.left(budget).lastIndexOf(QRegularExpression("[，。！？；,;!?]"));
                line = line.left(cut > 1 ? cut : budget - 1) + "。";
            }
            QJsonObject cue{{"type", voice ? "narrate" : "subtitle"}, {"text", line}, {"caption", captions},
                            {"startMs", at}, {"durationMs", length}};
            if (voice && !preset.isEmpty()) cue["voicePreset"] = preset;
            cues.append(cue);
            previousEnd = at + length;
        }
    }
    return cues;
}
} // namespace WindowsNarration
