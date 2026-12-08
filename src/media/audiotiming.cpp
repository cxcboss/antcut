#include "audiotiming.h"
#include "common.h"
#include <QCoreApplication>
#include <QDataStream>
#include <QProcess>
#include <QSet>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QtEndian>
#include <algorithm>
#include <cmath>
#include <optional>

#ifdef Q_OS_WIN
#include "windowswhisper.h"
#endif

namespace AudioTiming {
namespace {
constexpr int rate = 16000;
constexpr int hopMs = 10;
QString decimal(qint64 ms) { return QString::number(ms / 1000., 'f', 3); }

QByteArray run(const QString &program, const QStringList &args, int timeout, const QString &workingDirectory = {}) {
    QProcess process;
    process.setWorkingDirectory(workingDirectory);
    process.start(program, args, QIODevice::ReadOnly);
    if (!process.waitForStarted(4000)) return {};
    if (!process.waitForFinished(timeout)) {
        process.kill();
        process.waitForFinished(2000);
        return {};
    }
    return process.exitStatus() == QProcess::NormalExit && process.exitCode() == 0 ? process.readAllStandardOutput() : QByteArray{};
}
QByteArray decode(const QString &path, qint64 start, qint64 length) {
    const auto ffmpeg = executable("ffmpeg");
    require(!ffmpeg.isEmpty() && QFileInfo(path).isFile(), "无法读取音轨或找不到 FFmpeg");
    for (const auto *stream : {"0:a:0", "0:a:1", "0:a:2"}) {
        auto pcm = run(ffmpeg, {"-nostdin", "-v", "error", "-protocol_whitelist", "file,pipe", "-ss", decimal(start),
                                "-i", "file:" + path, "-map", stream, "-af", "aresample=16000:ochl=mono:async=1:first_pts=0",
                                "-t", decimal(length), "-f", "s16le", "-c:a", "pcm_s16le", "pipe:1"}, 28000);
        if (pcm.size() >= 2 * rate / 8) return pcm;
    }
    throw std::runtime_error("没有可分析的音轨，或当前系统无法解码该音频");
}

struct Energy {
    QList<double> full, bass;
};
Energy energy(const QByteArray &pcm) {
    Energy levels;
    constexpr int size = rate * hopMs / 1000;
    double low = 0;
    for (qsizetype offset = 0; offset + size * 2 <= pcm.size(); offset += size * 2) {
        double power = 0, bass = 0;
        for (int i = 0; i < size; ++i) {
            const double sample = qFromLittleEndian<qint16>(pcm.constData() + offset + i * 2) / 32768.;
            low += .055 * (sample - low);
            power += sample * sample;
            bass += low * low;
        }
        levels.full.append(std::sqrt(power / size));
        levels.bass.append(std::sqrt(bass / size));
    }
    return levels;
}
void wave(const QByteArray &pcm, const QString &path) {
    QFile file(path);
    require(file.open(QIODevice::WriteOnly), "无法创建语音分析文件");
    QDataStream out(&file);
    out.setByteOrder(QDataStream::LittleEndian);
    out.writeRawData("RIFF", 4); out << quint32(36 + pcm.size());
    out.writeRawData("WAVEfmt ", 8);
    out << quint32(16) << quint16(1) << quint16(1) << quint32(rate) << quint32(rate * 2) << quint16(2) << quint16(16);
    out.writeRawData("data", 4); out << quint32(pcm.size());
    require(out.writeRawData(pcm.constData(), int(pcm.size())) == pcm.size(), "无法保存语音分析输入");
}

double db(double amplitude) { return qRound(200 * std::log10(qMax(0.000001, amplitude))) / 10.; }

QJsonArray sourceLevels(const QByteArray &pcm, qint64 sourceStart) {
    QJsonArray result;
    for (qsizetype offset = 0; offset + 1 < pcm.size(); offset += 2 * rate) {
        const auto count = qMin<qsizetype>(rate, (pcm.size() - offset) / 2);
        double sum = 0, peak = 0;
        for (qsizetype i = 0; i < count; ++i) {
            const auto value = qFromLittleEndian<qint16>(pcm.constData() + offset + i * 2) / 32768.;
            sum += value * value;
            peak = qMax(peak, qAbs(value));
        }
        const auto start = sourceStart + offset * 500 / rate;
        result.append(QJsonObject{{"startMs", start}, {"endMs", start + qMax<qint64>(1, count * 1000 / rate)},
            {"rmsDbfs", db(std::sqrt(sum / count))}, {"peakDbfs", db(peak)}});
    }
    return result;
}

QString sourceWhisperModel() {
    const auto configured = qEnvironmentVariable("ANT_SOURCE_WHISPER_MODEL");
    if (!configured.isEmpty()) return configured;
    if (qEnvironmentVariableIsSet("ANT_WHISPER_MODEL")) return whisperModel();
    const QDir bin(QCoreApplication::applicationDirPath());
    for (const auto &path : {bin.filePath("../Resources/models/ggml-small-q5_1.bin"), bin.filePath("models/ggml-small-q5_1.bin")})
        if (QFileInfo(path).isFile()) return path;
    return whisperModel();
}

std::optional<QJsonArray> recognizedSource(const QDir &work, const QString &input, qint64 start, qint64 end,
                                           const QString &model, bool captionTiming = false) {
    const auto whisper = qEnvironmentVariable("ANT_WHISPER_CLI", executable("whisper-cli"));
    if (!QFileInfo(whisper).isExecutable() || !QFileInfo(model).isFile()) return std::nullopt;
    const auto output = work.filePath("transcript");
    QFile::remove(output + ".json");
    QStringList args{"-m", model, "-f", input, "-l", "auto", "-ng", "-sns", "-oj", "-ojf", "-of", output, "-t", "4"};
    if (captionTiming) args << "-ml" << "4" << "-sow";
    QProcess process;
    process.setWorkingDirectory(work.path());
    process.setStandardOutputFile(QProcess::nullDevice());
    process.setStandardErrorFile(QProcess::nullDevice());
#ifdef Q_OS_WIN
    args = WindowsWhisper::relativeArguments(args, work);
#endif
    process.start(whisper, args);
    if (!process.waitForFinished(150000)) {
        process.kill();
        process.waitForFinished(2000);
        return std::nullopt;
    }
    QFile file(output + ".json");
    if (process.exitStatus() != QProcess::NormalExit || process.exitCode() || !file.open(QIODevice::ReadOnly) ||
        file.size() > 16 * 1024 * 1024) return std::nullopt;
    const auto raw = file.readAll();
    QJsonParseError error;
    auto json = QJsonDocument::fromJson(raw, &error);
    // Full Whisper JSON can contain a UTF-8 fragment in an individual tokenizer token.
    // The actual sentence is a separate field and can still be used as typed evidence.
    if (error.error == QJsonParseError::IllegalUTF8String)
        json = QJsonDocument::fromJson(QString::fromUtf8(raw).toUtf8());
    const auto record = json.object();
    if (!record["transcription"].isArray()) return std::nullopt;
    static const QRegularExpression spoken(QStringLiteral(R"([\p{L}\p{N}])"));
    static const QRegularExpression annotation(QStringLiteral(R"(^(?:\[[^\]]*\]|\([^)]*\)|（[^）]*）|【[^】]*】)$)"));
    QJsonArray cues;
    for (const auto &entry : record["transcription"].toArray()) {
        const auto cue = entry.toObject(), times = cue["offsets"].toObject();
        const auto from = times["from"].toInteger(-1), to = qMin(end, start + times["to"].toInteger(-1));
        const auto content = cue["text"].toString().trimmed();
        if (from < 0 || start + from >= to || !spoken.match(content).hasMatch() || annotation.match(content).hasMatch()) continue;
        QJsonObject result{{"startMs", start + from}, {"endMs", to}, {"text", content}};
        double probability = 0;
        int tokens = 0;
        for (const auto &entry : cue["tokens"].toArray()) {
            const auto token = entry.toObject();
            if (!spoken.match(token["text"].toString()).hasMatch() || token["text"].toString().startsWith("[_") ||
                !token["p"].isDouble()) continue;
            probability += token["p"].toDouble();
            ++tokens;
        }
        if ((tokens && probability / tokens < .58) || content.contains(QChar::ReplacementCharacter)) result["uncertain"] = true;
        cues.append(result);
    }
    return cues;
}

std::optional<QJsonArray> speakerTurns(const QString &input, qint64 start, qint64 end, int part) {
    const QDir bin(QCoreApplication::applicationDirPath());
#ifdef Q_OS_WIN
    const QDir tools(bin.filePath("Helpers/StemSeparation")), models(bin.filePath("models"));
    const auto name = QStringLiteral("sherpa-onnx-offline-speaker-diarization.exe");
#else
    const QDir tools(bin.filePath("../Helpers/SpeakerDiarization/bin")), models(bin.filePath("../Resources/models"));
    const auto name = QStringLiteral("sherpa-onnx-offline-speaker-diarization");
#endif
    const auto program = qEnvironmentVariable("ANT_SPEAKER_DIARIZER", tools.filePath(name));
    const auto segmentation = qEnvironmentVariable("ANT_SPEAKER_SEGMENTATION", models.filePath("pyannote-speakers.onnx"));
    const auto embedding = qEnvironmentVariable("ANT_SPEAKER_EMBEDDING", models.filePath("3dspeaker.onnx"));
    if (!QFileInfo(program).isExecutable() || !QFileInfo(segmentation).isFile() || !QFileInfo(embedding).isFile()) return std::nullopt;
    const QDir work(QFileInfo(input).absolutePath());
    QString seg = segmentation, embed = embedding;
#ifdef Q_OS_WIN
    seg = WindowsWhisper::compatibleModel(segmentation, work, "diarization-segmentation.onnx");
    embed = WindowsWhisper::compatibleModel(embedding, work, "diarization-embedding.onnx");
#endif
    const auto output = run(program, {"--segmentation.pyannote-model=" + seg, "--embedding.model=" + embed,
        "--segmentation.num-threads=2", "--embedding.num-threads=2", "--min-duration-on=0.16",
        "--clustering.cluster-threshold=0.8", QFileInfo(input).fileName()}, 60000, work.path());
    if (output.isEmpty()) return std::nullopt;
    static const QRegularExpression turn(QStringLiteral(R"((\d+(?:\.\d+)?)\s*--\s*(\d+(?:\.\d+)?)\s+speaker_?(\d+))"),
        QRegularExpression::CaseInsensitiveOption);
    auto found = turn.globalMatch(QString::fromUtf8(output));
    QJsonArray speakers;
    QHash<int, int> names;
    while (found.hasNext()) {
        const auto next = found.next();
        const auto from = start + qRound64(1000 * next.captured(1).toDouble());
        const auto to = qMin(end, start + qRound64(1000 * next.captured(2).toDouble()));
        if (from >= to) continue;
        const auto index = next.captured(3).toInt();
        if (!names.contains(index)) names.insert(index, names.size() + 1);
        speakers.append(QJsonObject{{"startMs", from}, {"endMs", to},
            {"speaker", QStringLiteral("%1-%2").arg(part + 1).arg(names.value(index))}});
    }
    return speakers;
}

qint64 overlap(qint64 from, qint64 to, const QJsonObject &span) {
    return qMax<qint64>(0, qMin(to, span["endMs"].toInteger()) - qMax(from, span["startMs"].toInteger()));
}

QString words(QString line) {
    static const QRegularExpression separators(QStringLiteral(R"([\p{P}\p{Z}\s]+)"));
    return line.toCaseFolded().remove(separators);
}
}

QString executable(const QString &name) {
    const auto dir = QDir(QCoreApplication::applicationDirPath());
    QStringList paths{dir.filePath("../Helpers"), dir.filePath("Helpers"), dir.absolutePath()};
#ifdef Q_OS_MACOS
    paths += {QDir::home().filePath(".local/bin"), "/opt/homebrew/bin", "/usr/local/bin", "/usr/bin"};
#endif
    auto found = QStandardPaths::findExecutable(name, paths);
    return found.isEmpty() ? QStandardPaths::findExecutable(name) : found;
}

QString whisperModel() {
    const auto configured = qEnvironmentVariable("ANT_WHISPER_MODEL");
    if (!configured.isEmpty()) return configured;
    const auto data = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
    const QDir bin(QCoreApplication::applicationDirPath());
    for (const auto &path : {bin.filePath("../Resources/models/ggml-tiny.bin"),
                             bin.filePath("models/ggml-tiny.bin"),
                             data + "/whisper.cpp/models/ggml-tiny.bin"}) {
        if (QFileInfo(path).isFile()) return path;
    }
    return {};
}

QJsonObject beats(const QString &path, qint64 sourceIn, qint64 length) {
    const auto levels = energy(decode(path, sourceIn, qMin<qint64>(length, 180000)));
    const auto count = levels.full.size();
    if (count < 400) return {};
    QList<double> onset(count, 0);
    for (qsizetype i = 2; i < count; ++i) {
        const auto rise = [&](const QList<double> &amplitude) {
            return qMax(0., std::log1p(70 * amplitude[i]) - std::log1p(70 * amplitude[i - 2]));
        };
        onset[i] = rise(levels.full) + 1.6 * rise(levels.bass);
    }
    double mean = 0;
    for (double value : onset) mean += value;
    mean /= count;
    if (mean < .003) return {};
    double variance = 0;
    for (double value : onset) variance += (value - mean) * (value - mean);
    if (variance <= 0) return {};
    int period = 0;
    double regularity = 0;
    for (int lag = 33; lag <= 86; ++lag) {
        double score = 0;
        for (qsizetype i = lag; i < count; ++i) score += (onset[i] - mean) * (onset[i - lag] - mean);
        score /= variance;
        if (score > regularity) { regularity = score; period = lag; }
    }
    if (period == 0 || regularity < .19) return {};
    const auto valueNear = [&](double frame) {
        const auto index = qBound<qsizetype>(0, qRound64(frame), count - 1);
        return onset[index];
    };
    double bestScore = 0, beatPeriod = period, phase = 0;
    for (double step = period - 1.3; step <= period + 1.31; step += .05) {
        for (int offset = 0; offset < step; ++offset) {
            double score = 0;
            int samples = 0;
            for (double at = offset; at < count - 1; at += step) {
                score += valueNear(at) + .45 * (valueNear(at - 1) + valueNear(at + 1));
                ++samples;
            }
            if (samples > 0 && score / samples > bestScore) {
                bestScore = score / samples;
                beatPeriod = step;
                phase = offset;
            }
        }
    }
    if (bestScore < 2.5 * mean) return {};
    QJsonArray ticks;
    for (double at = phase; at < count - 1; at += beatPeriod) {
        auto nearest = at;
        for (int adjust = -2; adjust <= 2; ++adjust)
            if (valueNear(at + adjust) > valueNear(nearest)) nearest = at + adjust;
        ticks.append(qMax<qint64>(0, qRound64(nearest * hopMs)));
    }
    return {{"beatsMs", ticks}, {"bpm", 6000 / beatPeriod}};
}

QJsonObject measure(const QJsonObject &source) {
    const auto length = source["sourceDurationMs"].toInteger();
    if (length < 70) return {};
    const auto window = qMin<qint64>(length, 12000);
    const auto start = source["inMs"].toInteger() + (length - window) / 2;
    const auto pcm = decode(source["path"].toString(), start, window);
    const auto levels = energy(pcm).full;
    double maximum = 0, sum = 0;
    qint64 audible = 0;
    for (qsizetype i = 0; i + 1 < pcm.size(); i += 2)
        maximum = qMax(maximum, qAbs(qFromLittleEndian<qint16>(pcm.constData() + i) / 32768.));
    const auto threshold = std::clamp(maximum * .055, .007, .08);
    for (const auto level : levels) if (level > threshold) { sum += level * level; ++audible; }
    if (!audible || levels.isEmpty()) return {};
    const double rms = 10 * std::log10(sum / double(audible));
    const double peak = 20 * std::log10(qMax(.000001, maximum));
    return {{"rmsDb", qRound(rms * 10) / 10.}, {"peakDb", qRound(peak * 10) / 10.},
            {"activeFraction", qRound(100. * audible / levels.size()) / 100.}};
}

QJsonObject speech(const QJsonObject &source, bool fillers) {
    const auto duration = source["sourceDurationMs"].toInteger();
    require(duration > 200 && duration <= 15 * 60 * 1000, "每次可清理 15 分钟以内的一段口播");
    const auto pcm = decode(source["path"].toString(), source["inMs"].toInteger(), duration);
    const auto levels = energy(pcm).full;
    auto ranked = levels;
    std::sort(ranked.begin(), ranked.end());
    require(!ranked.isEmpty() && ranked.last() > .012, "片段内没有足够清晰的语音信号");
    const double peak = ranked.at(ranked.size() * 97 / 100);
    const auto threshold = std::clamp(peak * .083, .0035, .021);
    QList<QPair<qint64, qint64>> remove;
    qsizetype quiet = -1;
    for (qsizetype i = 0; i <= levels.size(); ++i) {
        if (i < levels.size() && levels[i] < threshold) { if (quiet < 0) quiet = i; continue; }
        if (quiet >= 0 && (i - quiet) * hopMs >= 440) {
            const auto from = quiet == 0 ? 0 : quiet * hopMs + 115;
            const auto to = i == levels.size() ? qMin(duration, i * hopMs) : i * hopMs - 115;
            if (to - from > 175) remove.append({from, to});
        }
        quiet = -1;
    }

    const auto configured = qEnvironmentVariable("ANT_WHISPER_CLI");
    const auto whisper = configured.isEmpty() ? executable("whisper-cli") : configured;
    const auto model = whisperModel();
    bool transcript = false;
    if (fillers && QFileInfo(whisper).isExecutable() && QFileInfo(model).isFile()) {
        QTemporaryDir work;
        const auto input = work.filePath("speech.wav"), output = work.filePath("words");
        wave(pcm, input);
        QProcess process;
        process.setStandardOutputFile(QProcess::nullDevice());
        process.setStandardErrorFile(QProcess::nullDevice());
        QStringList args{"-m", model, "-f", input, "-l", "auto", "-ng", "-oj", "-of", output};
#ifdef Q_OS_WIN
        process.setWorkingDirectory(work.path());
        args = WindowsWhisper::relativeArguments(args, QDir(work.path()));
#endif
        process.start(whisper, args);
        if (!process.waitForFinished(50000)) { process.kill(); process.waitForFinished(2000); }
        QFile file(output + ".json");
        if (process.exitCode() == 0 && file.open(QIODevice::ReadOnly) && file.size() < 16 * 1024 * 1024) {
            const auto json = QJsonDocument::fromJson(file.readAll()).object();
            transcript = json["transcription"].isArray();
            static const QRegularExpression filler(QStringLiteral(R"(^\s*(?:[嗯呃额唔啊]|\b(?:um|uh|erm)\b|[\p{P}\p{Z}])+\s*$)"),
                                                   QRegularExpression::CaseInsensitiveOption);
            for (const auto &entry : json["transcription"].toArray()) {
                const auto cue = entry.toObject();
                const auto content = cue["text"].toString().trimmed();
                const auto timing = cue["offsets"].toObject();
                const auto from = timing["from"].toInteger(-1), to = timing["to"].toInteger(-1);
                if (!content.isEmpty() && filler.match(content).hasMatch() && from >= 0 && to > from && to - from <= 1400 &&
                    to <= duration) remove.append({from, to});
            }
        }
    }
    std::sort(remove.begin(), remove.end());
    QList<QPair<qint64, qint64>> merged;
    for (const auto &part : remove) {
        if (merged.isEmpty() || part.first > merged.last().second + 70) merged.append(part);
        else merged.last().second = qMax(merged.last().second, part.second);
    }
    QJsonArray spans;
    for (const auto &part : std::as_const(merged)) spans.append(QJsonObject{{"fromMs", part.first}, {"toMs", part.second}});
    return {{"ranges", spans}, {"fillersChecked", transcript}};
}

QJsonObject sourceEvidence(const QString &path, const QJsonArray &ranges) {
    QJsonArray levels, cues, turns;
    QSet<QString> speakers;
    int part = 0;
    bool audible = false, audioRead = true, transcribed = true, diarized = true;
    QTemporaryDir temp;
    const QDir work(temp.path());
    const auto input = work.filePath("audio.wav");
    const auto model = sourceWhisperModel();
    const auto comparisonModel = whisperModel();
    for (const auto &entry : ranges) {
        const auto range = entry.toObject();
        const auto end = range["endMs"].toInteger();
        for (auto at = range["startMs"].toInteger(); at < end; ++part) {
            const auto next = qMin(end, at + 60000);
            try {
                const auto pcm = decode(path, at, next - at);
                const auto window = sourceLevels(pcm, at);
                for (const auto &level : window) levels.append(level);
                const bool heard = std::any_of(window.begin(), window.end(), [](const QJsonValue &level) {
                    return level.toObject()["peakDbfs"].toDouble(-120) > -55;
                });
                if (heard) {
                    audible = true;
                    require(temp.isValid(), "无法准备素材声音分析");
                    wave(pcm, input);
                    const auto recognized = recognizedSource(work, input, at, next, model);
                    const auto detected = speakerTurns(input, at, next, part);
                    transcribed &= recognized.has_value();
                    diarized &= detected.has_value();
                    for (const auto &turn : detected.value_or(QJsonArray{})) {
                        turns.append(turn);
                        speakers.insert(turn.toObject()["speaker"].toString());
                    }
                    std::optional<QJsonArray> comparison;
                    if (recognized && !recognized->isEmpty() && next - at <= 6000 && model != comparisonModel)
                        comparison = recognizedSource(work, input, at, next, comparisonModel);
                    for (const auto &entry : recognized.value_or(QJsonArray{})) {
                        auto cue = entry.toObject();
                        QSet<QString> matching;
                        const auto from = cue["startMs"].toInteger(), to = cue["endMs"].toInteger();
                        qint64 covered = 0;
                        if (detected) for (const auto &turn : *detected) {
                            const auto span = turn.toObject();
                            const auto amount = overlap(from, to, span);
                            if (amount > 0) matching.insert(span["speaker"].toString());
                            covered = qMax(covered, amount);
                        }
                        if (matching.size() == 1 && covered * 2 >= to - from) cue["speaker"] = *matching.begin();
                        if (detected && covered == 0) cue["uncertain"] = true;
                        if (comparison) {
                            const auto text = words(cue["text"].toString());
                            const bool agrees = std::any_of(comparison->begin(), comparison->end(), [&](const QJsonValue &value) {
                                const auto alternate = value.toObject();
                                const auto line = words(alternate["text"].toString());
                                return overlap(from, to, alternate) > 0 && (line == text ||
                                    (qMin(line.size(), text.size()) >= 4 && (line.contains(text) || text.contains(line))));
                            });
                            if (!agrees) cue["uncertain"] = true;
                        }
                        cues.append(cue);
                    }
                }
            } catch (const std::exception &) {
                audioRead = false;
            }
            at = next;
        }
    }
    // Separated turns that collapse to one label are insufficient to confirm one person.
    const bool ambiguous = speakers.size() == 1 && turns.size() > 1;
    const bool counted = audioRead && (!audible || (diarized && part == 1 && !ambiguous && (!speakers.isEmpty() || cues.isEmpty())));
    const auto status = !audioRead || !transcribed ? "unavailable" : !audible ? "silence" : cues.isEmpty() ? "no_clear_words" : "transcribed";
    QJsonObject evidence{{"status", status}, {"speech", cues}, {"levels", levels}, {"speakers", turns},
        {"speakerCount", counted ? QJsonValue(int(speakers.size())) : QJsonValue(QJsonValue::Null)},
        {"speakerStatus", counted ? (audible ? "estimated" : "silence") : diarized && part > 1 ? "separate_windows" : "uncertain"}};
    evidence["voiceReferences"] = voiceReferences(evidence);
    return evidence;
}

QJsonArray voiceReferences(const QJsonObject &evidence) {
    const auto speakers = evidence["speakers"].toArray();
    if (evidence["status"] != "transcribed" || evidence["speakerCount"].toInt() != 1 || speakers.size() != 1)
        return {};
    const auto speaker = speakers.first().toObject();
    QJsonArray withText, audioOnly;
    for (const auto &entry : evidence["speech"].toArray()) {
        const auto cue = entry.toObject();
        if (!cue["speaker"].isString() || cue["speaker"] != speaker["speaker"]) continue;
        const auto start = cue["startMs"].toInteger(), end = cue["endMs"].toInteger();
        const auto length = end - start;
        const auto count = words(cue["text"].toString()).size();
        if (!cue["uncertain"].toBool() && length >= 1400 && length <= 16000 && count >= 4) {
            withText.append(cue);
            continue;
        }
        const auto first = qMax(start, speaker["startMs"].toInteger());
        const auto last = qMin(end, speaker["endMs"].toInteger());
        const auto voiced = last - first;
        // The speaker encoder works without a transcript. Require agreement on the
        // time occupied by one voice, even when the recognized words are uncertain.
        if (voiced >= 1000 && voiced <= 16000 && voiced * 5 >= length * 4 && count >= 3)
            audioOnly.append(QJsonObject{{"startMs", first}, {"endMs", last}, {"audioOnly", true}});
    }
    return withText.isEmpty() ? audioOnly : withText;
}

void writeVoiceReference(const QString &path, qint64 start, qint64 length, const QString &output) {
    require(start >= 0 && length >= 1000 && length <= 16000, "参考人声需要 1 至 16 秒");
    wave(decode(path, start, length), output);
}

QString spokenText(const QString &text) {
    QString result;
    for (const auto ch : text.toCaseFolded())
        if (ch.isLetterOrNumber()) result += ch;
    return result;
}

QJsonArray alignCaptionLines(const QString &path, qint64 duration, const QJsonArray &lines) {
    require(duration >= lines.size() * 180 && duration <= 33000, "整段旁白录音时长不适合逐句显示");
    const auto pcm = decode(path, 0, duration);
    QTemporaryDir temp;
    require(temp.isValid(), "无法创建字幕对齐临时目录");
    const auto input = temp.filePath("paragraph.wav");
    wave(pcm, input);
    const auto recognized = recognizedSource(QDir(temp.path()), input, 0, duration, sourceWhisperModel(), true);
    QString script, actual;
    QList<qint64> times;
    for (const auto &line : lines) script += spokenText(line.toString());
    for (const auto &entry : recognized.value_or(QJsonArray{})) {
        const auto cue = entry.toObject();
        const auto text = spokenText(cue["text"].toString());
        const auto at = cue["startMs"].toInteger(), length = cue["endMs"].toInteger() - at;
        for (qsizetype i = 0; i < text.size() && actual.size() < 700; ++i) {
            actual += text.at(i);
            times.append(at + length * i / text.size());
        }
    }
    // Align the spoken transcript with the supplied script, keeping the user's exact caption text.
    const int m = int(script.size()), n = int(actual.size());
    require(m > 0 && m <= 576, "字幕文案缺少可朗读的文字或整段过长");
    QList<quint16> lengths((m + 1) * (n + 1), 0);
    const auto cell = [&](int i, int j) -> quint16 & { return lengths[i * (n + 1) + j]; };
    for (int i = m - 1; i >= 0; --i)
        for (int j = n - 1; j >= 0; --j)
            cell(i, j) = script.at(i) == actual.at(j) ? cell(i + 1, j + 1) + 1
                                                     : qMax(cell(i + 1, j), cell(i, j + 1));
    QList<qint64> matched(m, -1);
    if (cell(0, 0) >= m * .55) {
        int i = 0, j = 0;
        while (i < m && j < n) {
            if (script.at(i) == actual.at(j)) matched[i++] = times.at(j++);
            else if (cell(i + 1, j) >= cell(i, j + 1)) ++i;
            else ++j;
        }
    }
    const auto levels = energy(pcm).full;
    require(!levels.isEmpty(), "找不到可对齐的旁白声音");
    QList<qint64> boundaries{0};
    int offset = 0;
    for (qsizetype i = 1; i < lines.size(); ++i) {
        offset += int(spokenText(lines.at(i - 1).toString()).size());
        const auto target = duration * offset / m;
        auto estimate = target;
        bool anchored = false;
        for (int j = offset; j < qMin(m, offset + 4); ++j) {
            if (matched.at(j) < 0) continue;
            estimate = matched.at(j) - (j - offset) * duration / m;
            anchored = true;
            break;
        }
        const auto low = boundaries.last() + 180;
        const auto high = duration - (lines.size() - i) * 180;
        estimate = qBound(low, estimate, high);
        double best = 1e6;
        auto boundary = estimate;
        const auto window = anchored ? 175 : 440;
        for (auto ms = qMax(low, estimate - window); ms <= qMin(high, estimate + window); ms += hopMs) {
            const auto frame = ms / hopMs;
            if (frame <= 3 || frame + 2 >= levels.size()) continue;
            double level = 0;
            for (auto k = frame - 3; k <= frame + 2; ++k) level += levels.at(k);
            const auto cost = level + .00004 * qAbs(ms - estimate);
            if (cost < best) {
                best = cost;
                boundary = ms;
            }
        }
        boundaries.append(boundary);
    }
    boundaries.append(duration);
    QJsonArray result;
    for (qsizetype i = 0; i < lines.size(); ++i)
        result.append(QJsonObject{{"text", lines.at(i)}, {"startMs", boundaries.at(i)}, {"endMs", boundaries.at(i + 1)}});
    return result;
}
}
