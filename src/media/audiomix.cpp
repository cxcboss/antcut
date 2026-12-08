#include "audiomix.h"
#include "common.h"
#include <algorithm>
#include <cmath>

namespace AudioMix {
namespace {
double linear(double db) { return std::pow(10., db / 20.); }
double decibel(double gain) { return 20 * std::log10(qMax(.0001, gain)); }
Points points(const QJsonObject &clip) {
    Points out;
    for (const auto &entry : clip["mixEnvelope"].toArray()) {
        const auto knot = entry.toObject();
        if (knot["atMs"].isDouble() && knot["db"].isDouble())
            out.append({knot["atMs"].toInteger(), std::clamp(knot["db"].toDouble(), -24., 0.)});
    }
    return out;
}
double interpolate(const Points &curve, qint64 at) {
    if (curve.isEmpty()) return 0;
    if (at <= curve.first().first) return curve.first().second;
    for (qsizetype i = 1; i < curve.size(); ++i) {
        const auto &[a, from] = curve[i - 1];
        const auto &[b, to] = curve[i];
        if (at <= b && b > a) return from + (to - from) * (at - a) / (b - a);
    }
    return curve.last().second;
}
}

double gain(const QJsonObject &clip) {
    return std::clamp(clip["volume"].toDouble(1) * linear(std::clamp(clip["mixDb"].toDouble(), -24., 8.)), 0., 4.);
}

double duck(const QJsonObject &clip, qint64 at) { return linear(interpolate(points(clip), at)); }

Points curve(const QJsonObject &clip, bool includeFades) {
    const auto length = clip["durationMs"].toInteger();
    if (length <= 0) return {};
    const auto envelope = points(clip);
    QSet<qint64> events{0, length};
    for (const auto &knot : envelope) events.insert(qBound<qint64>(0, knot.first, length));
    const qint64 fadeIn = includeFades ? qBound<qint64>(0, clip["audioFadeInMs"].toInteger(clip["fadeInMs"].toInteger()), length) : 0;
    const qint64 fadeOut = includeFades ? qBound<qint64>(0, clip["audioFadeOutMs"].toInteger(clip["fadeOutMs"].toInteger()), length - fadeIn) : 0;
    if (fadeIn) events.insert(fadeIn);
    if (fadeOut) events.insert(length - fadeOut);
    auto at = events.values();
    std::sort(at.begin(), at.end());
    Points result;
    for (auto ms : at) {
        auto value = linear(interpolate(envelope, ms));
        if (fadeIn && ms < fadeIn) value *= double(ms) / fadeIn;
        if (fadeOut && ms > length - fadeOut) value *= double(length - ms) / fadeOut;
        result.append({ms, value});
    }
    return result;
}

QString expression(const QJsonObject &clip) {
    const auto values = curve(clip, false);
    if (values.size() < 2 || !clip["mixEnvelope"].isArray()) return QString::number(gain(clip), 'f', 7);
    auto text = QString::number(values.last().second, 'f', 6);
    for (qsizetype i = values.size() - 1; i > 0; --i) {
        const auto [a, from] = values[i - 1];
        const auto [b, to] = values[i];
        text = QString("if(lt(t,%1),%2+(%3)*(t-%4)/%5,%6)")
                    .arg(b / 1000., 0, 'f', 3).arg(from, 0, 'f', 6).arg(to - from, 0, 'f', 6)
                    .arg(a / 1000., 0, 'f', 3).arg((b - a) / 1000., 0, 'f', 3).arg(text);
    }
    return QString::number(gain(clip), 'f', 7) + "*(" + text + ")";
}

QJsonArray layout(const QJsonObject &document, const QJsonObject &measurements, bool useCameraDialogue) {
    const auto clips = document["clips"].toArray();
    const auto assets = document["assets"].toArray();
    QList<QPair<qint64, qint64>> speech, dialogue;
    bool hasMusic = false;
    for (const auto &entry : clips) {
        const auto clip = entry.toObject();
        if (clip["disabled"].toBool() || clip["volume"].toDouble(1) <= 0) continue;
        const auto from = clip["startMs"].toInteger();
        if (clip["track"] == "voice") speech.append({from, from + clip["durationMs"].toInteger()});
        if (useCameraDialogue && clip["track"] == "video" && clip["videoLane"].toString().isEmpty() &&
            measurements[clip["id"].toString()].toObject()["activeFraction"].toDouble() > .12)
            dialogue.append({from, from + clip["durationMs"].toInteger()});
        hasMusic |= clip["track"] == "audio" && clip["libraryAudioKind"] == "music";
    }
    const bool cameraForeground = speech.isEmpty() && !dialogue.isEmpty();
    if (cameraForeground) speech = dialogue;
    std::sort(speech.begin(), speech.end());
    QList<QPair<qint64, qint64>> regions;
    for (const auto &range : speech) {
        if (regions.isEmpty() || range.first > regions.last().second + 650) regions.append(range);
        else regions.last().second = qMax(regions.last().second, range.second);
    }
    QJsonArray changes;
    for (const auto &entry : clips) {
        const auto clip = entry.toObject();
        const auto track = clip["track"].toString(), id = clip["id"].toString();
        if (clip["disabled"].toBool() || (track != "video" && track != "voice" && track != "audio") ||
            clip["audioDetached"].toBool())
            continue;
        const auto index = indexOfId(assets, clip["assetId"].toString());
        if (index < 0 || assets.at(index).toObject()["kind"] == "image" ||
            !assets.at(index).toObject()["hasAudio"].toBool(true)) continue;
        const auto manual = clip["volume"].toDouble(1);
        if (manual <= 0.) continue;
        const bool narration = track == "voice" ||
            (cameraForeground && track == "video" && clip["videoLane"].toString().isEmpty() &&
             measurements[id].toObject()["activeFraction"].toDouble() > .12);
        const bool music = clip["libraryAudioKind"] == "music";
        const bool effect = clip["libraryAudioKind"] == "effect";
        const bool original = !narration && !music && !effect;
        const auto stats = measurements[id].toObject();
        double adjustment = 0;
        if (stats["rmsDb"].isDouble()) {
            const auto target = narration ? -17. : music ? -25. : effect ? -22. : hasMusic ? -24. : -20.5;
            const auto peakCap = narration ? -3.5 : music ? -9. : effect ? -9. : -6.;
            auto effective = qMin(target - stats["rmsDb"].toDouble(), peakCap - stats["peakDb"].toDouble());
            if (original && (hasMusic || !regions.isEmpty())) effective = qMin(effective, -2.5);
            // An existing quiet manual mix stays quiet unless it is the foreground narration.
            if (narration) {
                // Apply the fader after loudness normalization, with headroom for the final peak.
                adjustment = qMin(qMin(6., target - stats["rmsDb"].toDouble()),
                                  peakCap - stats["peakDb"].toDouble() - decibel(manual));
            } else adjustment = qMin(0., effective - decibel(manual));
        } else if ((music && manual > .35) || (original && (hasMusic || !regions.isEmpty()) && manual > .85)) {
            adjustment = music ? -8. : -3.;
        }
        adjustment = std::clamp(adjustment, -24., 6.);
        QJsonArray envelope;
        const auto start = clip["startMs"].toInteger(), length = clip["durationMs"].toInteger();
        const auto depth = music ? -8. : original ? -6. : effect ? -3. : 0.;
        if (depth != 0 && !regions.isEmpty() && length > 0) {
            QList<QPair<qint64, qint64>> hits;
            QSet<qint64> times{0, length};
            for (const auto &[a, b] : regions) {
                if (b + 390 <= start || a - 175 >= start + length) continue;
                hits.append({a - start, b - start});
                for (const auto t : {a - start - 175, a - start, b - start + 50, b - start + 390})
                    times.insert(qBound<qint64>(0, t, length));
            }
            auto timeline = times.values();
            std::sort(timeline.begin(), timeline.end());
            for (const auto t : timeline) {
                double value = 0;
                for (const auto &[a, b] : hits) {
                    const auto level = qBound(0., qMin((t - a + 175.) / 175., (b + 390. - t) / 340.), 1.);
                    value = qMin(value, depth * level);
                }
                envelope.append(QJsonObject{{"atMs", t}, {"db", value}});
            }
            if (hits.isEmpty()) envelope = {};
        }
        changes.append(QJsonObject{{"clipId", id}, {"mixDb", qRound(adjustment * 10) / 10.}, {"mixEnvelope", envelope},
                                   {"mixMeasures", stats}});
    }
    return changes;
}
}
