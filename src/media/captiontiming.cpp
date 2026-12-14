#include "captiontiming.h"
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QHash>
#include <QRegularExpression>
#include <QStringDecoder>
#include <QtEndian>
#include <algorithm>
#include <cmath>

namespace CaptionTiming {
namespace {
struct Gap { qint64 from, to; };
constexpr qint64 maxJson = 16 * 1024 * 1024;
constexpr qint64 frameMs = 20;
constexpr qint64 minQuietMs = 360;
constexpr qint64 maxAnchorError = 600;
constexpr qint64 edgePad = 100;
constexpr qint64 minCaptionMs = 900;
constexpr qsizetype maxSegmentBytes = 4096, maxSegmentTokens = 512;

bool stopped(const std::function<bool()> &cancelled) { return cancelled && cancelled(); }

bool bytes(const QJsonValue &value, bool latin1, QByteArray &out) {
    if (!value.isString()) return false;
    const auto s = value.toString();
    out = latin1 ? s.toLatin1() : s.toUtf8();
    return !latin1 || QString::fromLatin1(out) == s;
}
bool decoded(const QByteArray &bytes, QString &out) {
    QStringDecoder decoder(QStringDecoder::Utf8);
    out = decoder(bytes);
    return !decoder.hasError() && out.toUtf8() == bytes && !out.contains(QChar::ReplacementCharacter);
}
bool spoken(const QString &text) {
    static const QRegularExpression letters(QStringLiteral(R"([\p{L}\p{N}])"));
    static const QRegularExpression annotation(QStringLiteral(R"(^\s*(?:(?:\[[^\]]*\]|\([^)]*\)|（[^）]*）|【[^】]*】)\s*)+$)"));
    return letters.match(text).hasMatch() && !annotation.match(text).hasMatch();
}
int units(const QString &text) {
    // Approximate display width in half-CJK units; actual layout remains the renderer's job.
    int total = 0;
    for (const auto u : text.toUcs4()) total += u <= 0x7f ? 1 : 2;
    return total;
}
bool longCue(const QString &text, qint64 duration) { return duration > 5000 || units(text) > 56; }

QList<Gap> quietGaps(const QString &path, qint64 length, const std::function<bool()> &cancelled) {
    // Read the exact existing 16 kHz mono PCM extraction, never change the export audio.
    QFile wave(path);
    if (path.isEmpty() || !wave.open(QIODevice::ReadOnly)) return {};
    const auto head = wave.read(12);
    if (head.size() != 12 || head.left(4) != "RIFF" || head.mid(8) != "WAVE") return {};
    bool pcm = false;
    qint64 dataSize = 0, dataOffset = 0;
    while (wave.pos() <= wave.size() - 8 && !stopped(cancelled)) {
        const auto chunk = wave.read(8);
        if (chunk.size() != 8) return {};
        const auto n = qFromLittleEndian<quint32>(chunk.constData() + 4);
        const auto pos = wave.pos();
        if (qint64(n) > wave.size() - pos) return {};
        if (chunk.left(4) == "fmt " && n >= 16) {
            const auto fmt = wave.read(16);
            pcm = fmt.size() == 16 && qFromLittleEndian<quint16>(fmt.constData()) == 1 &&
                qFromLittleEndian<quint16>(fmt.constData() + 2) == 1 &&
                qFromLittleEndian<quint32>(fmt.constData() + 4) == 16000 &&
                qFromLittleEndian<quint16>(fmt.constData() + 12) == 2 &&
                qFromLittleEndian<quint16>(fmt.constData() + 14) == 16;
        } else if (chunk.left(4) == "data") {
            dataSize = n;
            dataOffset = pos;
            break;
        }
        if (!wave.seek(pos + qint64(n) + (n & 1))) return {};
    }
    if (!pcm || !dataSize || !wave.seek(dataOffset) || stopped(cancelled)) return {};
    // At most 30min of rich metadata; longer inputs stay on the established minimal path.
    if (length <= 0 || length > 30 * 60 * 1000) return {};
    constexpr int samplesPerFrame = 320;
    const qint64 sampleCount = qMin(dataSize / 2, length * 16);
    qint64 remaining = sampleCount;
    QList<double> power;
    power.reserve((remaining + samplesPerFrame - 1) / samplesPerFrame);
    while (remaining > 0 && !stopped(cancelled)) {
        const auto count = qMin<qint64>(remaining, 200 * samplesPerFrame);
        const auto chunk = wave.read(count * 2);
        if (chunk.size() != count * 2) return {};
        const char *p = chunk.constData();
        for (qint64 i = 0; i < count; i += samplesPerFrame) {
            const auto n = qMin<qint64>(samplesPerFrame, count - i);
            qint64 sum = 0;
            for (int j = 0; j < n; ++j) {
                const auto sample = qFromLittleEndian<qint16>(p);
                p += 2;
                sum += qint64(sample) * sample;
            }
            power.append(double(sum) / n);
        }
        remaining -= count;
    }
    if (power.size() < 10 || stopped(cancelled)) return {};
    auto sorted = power;
    const auto p10 = sorted.size() / 10, p85 = sorted.size() * 85 / 100;
    std::nth_element(sorted.begin(), sorted.begin() + p10, sorted.end());
    const double floor = sorted[p10];
    std::nth_element(sorted.begin(), sorted.begin() + p85, sorted.end());
    const double active = sorted[p85];
    // Demand separation from voiced energy. A sustained music/voice bed may yield no usable gaps.
    constexpr double absoluteFloor = 4275; // approximately -54 dBFS squared PCM
    const auto threshold = qMax(absoluteFloor, floor * 4);
    if (active < threshold * 16) return {};
    QList<Gap> gaps;
    qsizetype first = -1;
    for (qsizetype i = 0; i <= power.size(); ++i) {
        if (i < power.size() && power[i] <= threshold) {
            if (first < 0) first = i;
        } else if (first >= 0) {
            const auto end = qMin(sampleCount / 16, i * frameMs);
            if (end - first * frameMs >= minQuietMs) gaps.append({first * frameMs, end});
            first = -1;
        }
    }
    return gaps;
}

const Gap *nearestGap(const QList<Gap> &gaps, qint64 at, qint64 tolerance) {
    const auto it = std::lower_bound(gaps.begin(), gaps.end(), at - tolerance,
        [](const Gap &gap, qint64 t) { return gap.to < t; });
    const Gap *chosen = nullptr;
    qint64 best = tolerance + 1;
    for (auto p = it; p != gaps.end() && p->from <= at + tolerance; ++p) {
        const auto distance = qMax<qint64>(0, qMax(p->from - at, at - p->to));
        if (distance == best) chosen = nullptr; // a tie cannot establish an unambiguous boundary
        if (distance < best) { chosen = &*p; best = distance; }
    }
    return chosen;
}

bool punctuation(const QString &prefix, const QString &suffix) {
    if (prefix.trimmed().isEmpty() || suffix.trimmed().isEmpty() || prefix.back().isSpace()) return false;
    const QChar c = prefix.trimmed().back();
    if (!QStringLiteral("。！？；，,.!?;").contains(c)) return false;
    // Do not cut decimal, thousand separators, abbreviations or adjacent ASCII identifiers.
    const auto left = prefix.trimmed();
    if (left.size() >= 2 && c.unicode() < 128) {
        const auto before = left[left.size() - 2];
        const auto after = suffix.front();
        const auto asciiWord = [](QChar ch) { return ch.unicode() < 128 && ch.isLetterOrNumber(); };
        if (asciiWord(before) && asciiWord(after)) return false;
    }
    return true;
}
QJsonObject cue(const QString &text, qint64 from, qint64 to) {
    return {{"text", text.trimmed()}, {"fromMs", from}, {"toMs", to}};
}

QJsonArray split(const QJsonObject &item, const QByteArray &segmentBytes, const QString &text, bool latin1,
                 qint64 from, qint64 to, qint64 modelEnd, const QList<Gap> &gaps, const std::function<bool()> &cancelled) {
    const QJsonArray original{cue(text, from, to)};
    if (gaps.isEmpty() || to - from < minCaptionMs || !item["tokens"].isArray() ||
        segmentBytes.size() > maxSegmentBytes || item["tokens"].toArray().size() > maxSegmentTokens ||
        modelEnd < to || modelEnd - to > 30000) return original;
    struct Token { qsizetype end; qint64 first, last; };
    QList<Token> tokens;
    QByteArray joined;
    for (const auto &value : item["tokens"].toArray()) {
        if (stopped(cancelled)) return original;
        const auto token = value.toObject(), times = token["offsets"].toObject();
        QByteArray raw;
        if (!bytes(token["text"], latin1, raw)) return original;
        // Time/special token labels are not speech. The joined-byte equality below is mandatory.
        if (raw.startsWith("[_") && raw.endsWith(']')) continue;
        const auto a = times["from"].toInteger(-1), b = times["to"].toInteger(-1);
        if (a < from || b < a || b > modelEnd || (!tokens.isEmpty() && a < tokens.back().last)) return original;
        joined.append(raw);
        if (joined.size() > segmentBytes.size()) return original;
        tokens.append({joined.size(), a, b});
    }
    if (joined != segmentBytes || tokens.size() < 2) return original;
    // A cut is considered only at a complete Unicode punctuation boundary whose model
    // timestamp is corroborated by independently measured quiet audio. No even spacing.
    struct Cut { qsizetype byte; qint64 before, after; };
    QList<Cut> candidates, cuts;
    QHash<qint64,int> matchesPerGap;
    if (to - from >= 3000 || longCue(text.trimmed(), to - from)) {
        for (qsizetype i = 0; i + 1 < tokens.size(); ++i) {
            if (stopped(cancelled)) return original;
            const auto t = tokens[i];
            if (t.end <= 0 || t.end >= joined.size()) continue;
            // Punctuation must be the last *complete* code point of this token
            // prefix. Skip non-delimiters before decoding the bounded full strings.
            const auto lastByte = joined.at(t.end - 1);
            const auto lastThree = t.end >= 3 ? joined.mid(t.end - 3, 3) : QByteArray{};
            static const QList<QByteArray> cjk{QStringLiteral("。").toUtf8(),QStringLiteral("！").toUtf8(),
                QStringLiteral("？").toUtf8(),QStringLiteral("；").toUtf8(),QStringLiteral("，").toUtf8()};
            if (!QByteArray(".,!?;").contains(lastByte) && !cjk.contains(lastThree)) continue;
            QString left, right;
            if (!decoded(joined.left(t.end), left) || !decoded(joined.mid(t.end), right) ||
                !punctuation(left, right) || !spoken(left) || !spoken(right) ||
                units(left.trimmed()) < 8 || units(right.trimmed()) < 8)
                continue;
            const auto *pause = nearestGap(gaps, t.last, maxAnchorError);
            if (!pause || pause->from < from || pause->to > to) continue;
            const auto before = pause->from + edgePad, after = pause->to - edgePad;
            if (before - from < minCaptionMs || to - after < minCaptionMs) continue;
            candidates.append({t.end, before, after});
            ++matchesPerGap[before];
        }
        qsizetype lastByte = 0;
        qint64 lastTime = from;
        for (const auto &c : candidates) {
            // More than one punctuation can map to the same real silence. Do not
            // pretend to know which clause ended there; preserve that original span.
            if (stopped(cancelled)) return original;
            if (matchesPerGap[c.before] != 1) continue;
            QString left;
            if (c.byte <= lastByte || c.before - lastTime < minCaptionMs ||
                !decoded(joined.mid(lastByte, c.byte - lastByte), left) ||
                !spoken(left) || units(left.trimmed()) < 8) continue;
            cuts.append(c);
            lastByte = c.byte;
            lastTime = c.after;
        }
    }
    QJsonArray result;
    // Clamp outer edges inward to measured speech only when the model's original
    // edge already lies inside a corroborated quiet interval. Never stretch a
    // baseline cue or erase an independent short utterance.
    qint64 start = from, end = to;
    const auto firstLimit = cuts.isEmpty() ? to - minCaptionMs : cuts.first().before - minCaptionMs;
    const auto lastLimit = cuts.isEmpty() ? from + minCaptionMs : cuts.last().after + minCaptionMs;
    if (const auto *gap = nearestGap(gaps, from, 0); gap && gap->to - edgePad > from)
        start = qMin(firstLimit, gap->to - edgePad);
    if (const auto *gap = nearestGap(gaps, to, 0); gap && gap->from + edgePad < to)
        end = qMax(lastLimit, gap->from + edgePad);
    if (cuts.isEmpty()) {
        if (end - start < minCaptionMs) return original;
        return QJsonArray{cue(text, start, end)};
    }
    qsizetype position = 0;
    for (const auto &cut : cuts) {
        QString part;
        if (!decoded(joined.mid(position, cut.byte - position), part)) return original;
        result.append(cue(part, start, cut.before));
        position = cut.byte;
        start = cut.after;
    }
    QString part;
    if (!decoded(joined.mid(position), part)) return original;
    result.append(cue(part, start, end));
    return result;
}
}

Result read(const QString &jsonPath, const QString &wavePath, qint64 length,
            const std::function<bool()> &cancelled) {
    Result result;
    if (stopped(cancelled)) return result;
    QFile file(jsonPath);
    if (!file.open(QIODevice::ReadOnly) || file.size() > maxJson) {
        result.error = QStringLiteral("无法读取本地识别结果");
        return result;
    }
    const auto raw = file.readAll();
    QJsonParseError err;
    auto doc = QJsonDocument::fromJson(raw, &err);
    bool latin1 = false;
    if (err.error == QJsonParseError::IllegalUTF8String && !wavePath.isEmpty()) {
        // Certain distributed whisper builds serialize individual BPE byte fragments.
        // Parse JSON structure with a reversible one-byte mapping; validate *all* complete
        // segment strings as strict UTF-8. Never replace corrupt bytes or trust a token as text.
        doc = QJsonDocument::fromJson(QString::fromLatin1(raw).toUtf8(), &err);
        latin1 = true;
    }
    if (err.error != QJsonParseError::NoError || !doc.object()["transcription"].isArray()) {
        result.error = QStringLiteral("本地识别结果格式无效");
        return result;
    }
    struct Source { QJsonObject item; QByteArray raw; QString text; qint64 from, to, modelEnd; };
    QList<Source> sorted;
    bool needsGaps = false;
    for (const auto &value : doc.object()["transcription"].toArray()) {
        if (stopped(cancelled)) return {};
        const auto item = value.toObject(), times = item["offsets"].toObject();
        const auto from = times["from"].toInteger(-1), end = times["to"].toInteger(-1);
        QByteArray rawText;
        QString text;
        if (from < 0 || end < from || !bytes(item["text"], latin1, rawText) || !decoded(rawText, text)) {
            result.error = QStringLiteral("本地识别返回了无效的字幕时间码或文本");
            return result;
        }
        const auto to = qMin(length, end);
        if (from >= to || !spoken(text)) continue;
        needsGaps |= to - from >= minCaptionMs && item["tokens"].isArray();
        sorted.append({item, rawText, text, from, to, end});
    }
    std::stable_sort(sorted.begin(), sorted.end(), [](const Source &a, const Source &b) { return a.from < b.from; });
    // A clipped/very short continuation may hide a price or identifier for only
    // one frame. Merge only existing, adjacent accepted segments when the prior
    // phrase is unfinished; preserve original bytes, timing union and word order.
    // No extension into media that wasn't recognized, no inference or number edits.
    if (!wavePath.isEmpty()) {
        QList<Source> merged;
        for (const auto &s : sorted) {
            if (stopped(cancelled)) return {};
            if (!merged.isEmpty() && s.to - s.from < minCaptionMs) {
                auto &last = merged.back();
                const auto prior = last.text.trimmed();
                const bool boundedMerge = s.to - last.from <= 30000 &&
                    s.raw.size() <= maxSegmentBytes && last.raw.size() <= maxSegmentBytes - s.raw.size() &&
                    (!last.item["tokens"].isArray() || !s.item["tokens"].isArray() ||
                        last.item["tokens"].toArray().size() + s.item["tokens"].toArray().size() <= maxSegmentTokens);
                if (boundedMerge && s.from >= last.to && s.from - last.to <= 100 && !prior.isEmpty() &&
                    !QStringLiteral("。！？；.!?;").contains(prior.back())) {
                    if (last.item["tokens"].isArray() && s.item["tokens"].isArray()) {
                        auto tokens = last.item["tokens"].toArray();
                        for (const auto &v : s.item["tokens"].toArray()) tokens.append(v);
                        last.item["tokens"] = tokens;
                    } else last.item.remove("tokens");
                    last.raw += s.raw;
                    last.text += s.text;
                    last.to = s.to;
                    last.modelEnd = s.modelEnd;
                    needsGaps |= last.to - last.from >= minCaptionMs && last.item["tokens"].isArray();
                    continue;
                }
            }
            merged.append(s);
        }
        sorted = std::move(merged);
    }
    const auto gaps = needsGaps ? quietGaps(wavePath, length, cancelled) : QList<Gap>{};
    for (const auto &s : sorted) {
        if (stopped(cancelled)) return {};
        const auto parts = split(s.item, s.raw, s.text, latin1, s.from, s.to, s.modelEnd, gaps, cancelled);
        if (stopped(cancelled)) return {};
        for (const auto &part : parts) {
            result.cues.append(part);
        }
    }
    result.unresolvedLong = reviewCount(result.cues);
    return result;
}
int reviewCount(const QJsonArray &cues) {
    int count = 0;
    for (const auto &v : cues) {
        const auto c = v.toObject();
        const auto text = c["text"].toString();
        const auto duration = c["toMs"].toInteger() - c["fromMs"].toInteger();
        count += longCue(text, duration) || duration < minCaptionMs || text.contains(QChar::ReplacementCharacter);
    }
    return count;
}
}
