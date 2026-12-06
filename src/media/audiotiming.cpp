#include "audiotiming.h"
#include "common.h"
#include <QCoreApplication>
#include <QDataStream>
#include <QProcess>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QtEndian>
#include <algorithm>
#include <cmath>

#ifdef Q_OS_WIN
#include "windowswhisper.h"
#endif

namespace AudioTiming {
namespace {
constexpr int rate = 16000;
constexpr int hopMs = 10;
QString decimal(qint64 ms) { return QString::number(ms / 1000., 'f', 3); }

QByteArray run(const QString &program, const QStringList &args, int timeout) {
    QProcess process;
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
}
