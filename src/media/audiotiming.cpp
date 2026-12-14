#include "audiotiming.h"
#include "speechevidence.h"
#include "sourceaudiocache.h"
#include "sourceaudioscheduler.h"
#include "sourcenativepcmclock.h"
#include "sourcenativepcmclock48.h"
#include "../core/sourceprofileprobe.h"
#include "../core/diagnostics.h"
#include "common.h"
#include <QCoreApplication>
#include <QDataStream>
#include <QElapsedTimer>
#include <QMap>
#include <QSysInfo>
#include <QProcess>
#include <QProcessEnvironment>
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

bool stopped(const std::function<bool()> &cancelled) { return cancelled && cancelled(); }

using Heartbeat = std::function<void(qint64)>;
struct AudioPhase {
    const SourceEvidenceOptions *options;
    QString name;
    int part,total;
    QElapsedTimer clock;
    qint64 last=0;
    bool finished=false;
    AudioPhase(const SourceEvidenceOptions *o,QString stage,int index=0,int count=0)
        :options(o),name(std::move(stage)),part(index),total(count) {clock.start();report("start",0);}
    void report(const QString &state,qint64 elapsed) const {
        if(!options)return;
        if(!options->diagnosticId.isEmpty())
            Diagnostics::record("source_audio.phase",{{"jobId",Diagnostics::id(options->diagnosticId)},
                {"assetId",Diagnostics::id(options->diagnosticAssetId)},{"phase",name},{"state",state},{"part",part},{"total",total},{"elapsedMs",elapsed}});
        if(options->progress)try {
            options->progress(state=="start"?name:state=="running"?name+"_running":name+"_done",part,total,elapsed);
        }catch(...){}
    }
    Heartbeat heartbeat() {return [this](qint64 elapsed){
        if(elapsed-last>=2000){last=elapsed;report("running",clock.elapsed());}
    };}
    void end(const QString &status="ok") {if(!finished){finished=true;report(status,clock.elapsed());}}
    ~AudioPhase(){end(options&&stopped(options->cancelled)?"cancelled":"incomplete");}
};

bool waitLocal(QProcess &process, int timeout, const std::function<bool()> &cancelled,
               const Heartbeat &heartbeat = {}) {
    QElapsedTimer clock;clock.start();
    // The original tools run in a worker thread. Poll at a short interval so
    // stopping an AI job kills/reaps its real local child; the GUI never waits.
    while (process.state() != QProcess::NotRunning && clock.elapsed() < timeout && !stopped(cancelled)) {
        process.waitForFinished(qMax(1,qMin(50,timeout-int(clock.elapsed()))));
        if(heartbeat)heartbeat(clock.elapsed());
    }
    if (process.state() != QProcess::NotRunning) {
        process.kill();
        process.waitForFinished(2000);
        return false;
    }
    return !stopped(cancelled) && process.error() != QProcess::FailedToStart &&
           process.exitStatus() == QProcess::NormalExit && process.exitCode() == 0;
}
QByteArray run(const QString &program, const QStringList &args, int timeout,
               const QString &workingDirectory = {}, const std::function<bool()> &cancelled = {},
               const Heartbeat &heartbeat = {}) {
    if(stopped(cancelled))return {};
    QProcess process;
    process.setWorkingDirectory(workingDirectory);
    process.start(program,args,QIODevice::ReadOnly);
    return waitLocal(process,timeout,cancelled,heartbeat)?process.readAllStandardOutput():QByteArray{};
}
QByteArray decode(const QString &path, qint64 start, qint64 length, const std::function<bool()> &cancelled = {},
                  const QString &forcedFfmpeg = {}, const Heartbeat &heartbeat = {}) {
    const auto ffmpeg=forcedFfmpeg.isEmpty()?executable("ffmpeg"):forcedFfmpeg;
    require(!ffmpeg.isEmpty()&&QFileInfo(path).isFile(),"无法读取音轨或找不到 FFmpeg");
    for(const auto *stream:{"0:a:0","0:a:1","0:a:2"}) {
        if(stopped(cancelled))break;
        auto pcm=run(ffmpeg,{"-nostdin","-v","error","-protocol_whitelist","file,pipe","-ss",decimal(start),
          "-i","file:"+path,"-map",stream,"-af","aresample=16000:ochl=mono:async=1:first_pts=0",
          "-t",decimal(length),"-f","s16le","-c:a","pcm_s16le","pipe:1"},28000,{},cancelled,heartbeat);
        if(pcm.size()>=2*rate/8)return pcm;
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
                                           const QString &model, bool captionTiming = false,
                                           const std::function<bool()> &cancelled = {},
                                           const QString &forcedCli = {}, const Heartbeat &heartbeat = {}) {
    const auto whisper=forcedCli.isEmpty()?qEnvironmentVariable("ANT_WHISPER_CLI",executable("whisper-cli")):forcedCli;
    if(stopped(cancelled)||!QFileInfo(whisper).isExecutable()||!QFileInfo(model).isFile())return std::nullopt;
    const auto output=work.filePath("transcript");
    QFile::remove(output+".json");
    QStringList args{"-m",model,"-f",input,"-l","auto","-ng","-sns","-oj","-ojf","-of",output,"-t","4"};
    if(captionTiming)args<<"-ml"<<"4"<<"-sow";
    QProcess process;process.setWorkingDirectory(work.path());
    process.setStandardOutputFile(QProcess::nullDevice());process.setStandardErrorFile(QProcess::nullDevice());
#ifdef Q_OS_WIN
    args=WindowsWhisper::relativeArguments(args,work);
#endif
    process.start(whisper,args);
    if(!waitLocal(process,150000,cancelled,heartbeat))return std::nullopt;
    QFile file(output+".json");
    if(!file.open(QIODevice::ReadOnly)||file.size()>16*1024*1024)return std::nullopt;
    const auto cues=SpeechEvidence::readWhisper(file.readAll(),start,end);
    if(!captionTiming||!cues)return cues;
    // Caption alignment previously ignored non-speech annotations; do not
    // use ambiguous bare sound labels to align a narration.
    QJsonArray spoken;
    for(const auto &v:*cues)if(!v.toObject()["soundLabel"].toBool())spoken.append(v);
    return spoken;
}

struct SpeakerRuntime {
    QString program,segmentation,embedding;
    bool available() const {
        return QFileInfo(program).isExecutable()&&QFileInfo(segmentation).isFile()&&QFileInfo(embedding).isFile();
    }
};
SpeakerRuntime speakerRuntime() {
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
    return {program,segmentation,embedding};
}
std::optional<QJsonArray> speakerTurns(const QString &input, qint64 start, qint64 end, int part,
                                         const std::function<bool()> &cancelled = {},
                                         const SpeakerRuntime *forced = nullptr, const Heartbeat &heartbeat = {}) {
    const auto runtime=forced?*forced:speakerRuntime();
    const auto program=runtime.program,segmentation=runtime.segmentation,embedding=runtime.embedding;
    if (stopped(cancelled) || !runtime.available()) return std::nullopt;
    const QDir work(QFileInfo(input).absolutePath());
    QString seg = segmentation, embed = embedding;
#ifdef Q_OS_WIN
    seg = WindowsWhisper::compatibleModel(segmentation, work, "diarization-segmentation.onnx");
    embed = WindowsWhisper::compatibleModel(embedding, work, "diarization-embedding.onnx");
#endif
    const auto output = run(program, {"--segmentation.pyannote-model=" + seg, "--embedding.model=" + embed,
        "--segmentation.num-threads=2", "--embedding.num-threads=2", "--min-duration-on=0.16",
        "--clustering.cluster-threshold=0.8", QFileInfo(input).fileName()}, 60000, work.path(), cancelled, heartbeat);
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

namespace {
struct SpeechRuntime {
    QString ffmpeg,cli,primary,comparison;
    SpeakerRuntime speaker;
};
SpeechRuntime speechRuntime() {
    return {executable("ffmpeg"),qEnvironmentVariable("ANT_WHISPER_CLI",executable("whisper-cli")),
        sourceWhisperModel(),whisperModel(),speakerRuntime()};
}
QMap<QString,QString> runtimeFiles(const SpeechRuntime &r,bool nativePcm=false) {
    QMap<QString,QString> files{{"decoder",r.ffmpeg},{"asr",r.cli},{"primary",r.primary},{"comparison",r.comparison},
        {"speaker",r.speaker.program},{"segmentation",r.speaker.segmentation},{"embedding",r.speaker.embedding}};
    if(nativePcm)files.remove("decoder");
#ifdef Q_OS_MACOS
    const QDir bin(QCoreApplication::applicationDirPath());
    const auto packaged=QDir::cleanPath(bin.absoluteFilePath("../Helpers/SpeakerDiarization/bin/sherpa-onnx-offline-speaker-diarization"));
    if(QDir::cleanPath(r.speaker.program)==packaged){
        // The signed helper resolves its ONNX runtime in a sibling
        // directory. Include that exact library in stat and byte receipts.
        files["speaker-runtime-onnx"]=QDir::cleanPath(
            bin.absoluteFilePath("../Helpers/SpeakerDiarization/lib/libonnxruntime.dylib"));
    }
#endif
    // The shipped helpers use adjacent shared libraries. Bind their content
    // too, rather than treating an unchanged loader executable as sufficient.
    for(const auto &role:{"decoder","asr","speaker"}) {
        if(!files.contains(role))continue;
        const QFileInfo binary(files.value(role));
        if(!binary.isFile())continue;
        const QDir folder(binary.canonicalPath());
        for(const auto &lib:folder.entryInfoList({"*.dll","*.dylib","*.so","*.so.*"},QDir::Files,QDir::Name))
            files[QString(role)+"/"+lib.fileName()]=lib.absoluteFilePath();
    }
    return files;
}
QString executionEnvironment() {
    QJsonObject selected;
    const auto env=QProcessEnvironment::systemEnvironment();
    for(const auto &name:env.keys())
        if(name=="PATH"||name.startsWith("GGML_")||name.startsWith("WHISPER_")||name.startsWith("OMP_")||
           name.startsWith("MKL_")||name.startsWith("OPENBLAS_")||name.startsWith("DYLD_")||name.startsWith("LD_"))
            selected[name]=env.value(name);
    return SourceAudioCache::hash(selected); // No raw environment is retained.
}
QString runtimeStat(const SpeechRuntime &r,bool nativePcm=false) {
    QJsonObject files{{"environment",executionEnvironment()}};
    const auto resolved=runtimeFiles(r,nativePcm);
    for(auto it=resolved.cbegin();it!=resolved.cend();++it) {
        const QFileInfo f(it.value());
        files[it.key()]=QJsonArray{it.value(),f.canonicalFilePath(),SourceAudioCache::signature(it.value()),SourceAudioCache::strongFileStamp(it.value())};
    }
    return SourceAudioCache::hash(files);
}
QJsonObject runtimeIdentity(const SpeechRuntime &r,const std::function<bool()> &cancelled,bool &complete,bool nativePcm=false) {
    QJsonObject files;
    QMap<QString,QString> digests;
    const auto resolved=runtimeFiles(r,nativePcm);
    complete=true;
    for(auto it=resolved.cbegin();it!=resolved.cend();++it) {
        if(stopped(cancelled)){complete=false;return {};}
        const QFileInfo file(it.value());
        if(!file.isFile()) {
            files[it.key()]="missing";
            if(it.key()=="decoder"||it.key()=="asr"||it.key()=="primary"||it.key()=="comparison")complete=false;
            continue;
        }
        const auto path=file.canonicalFilePath();
        if(SourceAudioCache::strongFileStamp(path).isEmpty())complete=false;
        if(!digests.contains(path))digests[path]=SourceAudioCache::stableRuntimeDigest(path,cancelled);
        if(digests[path].isEmpty()){complete=false;return {};}
        files[it.key()]=digests[path];
    }
    if((!nativePcm&&!QFileInfo(r.ffmpeg).isExecutable())||!QFileInfo(r.cli).isExecutable())complete=false;
    // Configuration/version changes miss the old key by construction.
    return {{"pipeline",nativePcm?"native-riff-pcm16-exact-window60s-threads4-v1":"local-16k-mono-window60s-threads4-v1"},{"factVersion",SpeechEvidence::version},
        {"platform",QSysInfo::kernelType()},{"architecture",QSysInfo::currentCpuArchitecture()},
        {"os",QSysInfo::productVersion()},{"environment",executionEnvironment()},{"files",files},{"diarizerAvailable",r.speaker.available()}};
}
int windowCount(const QJsonArray &ranges) {
    qint64 count=0;
    for(const auto &v:ranges){
        const auto r=v.toObject();
        const auto from=r["startMs"].toInteger(-1),to=r["endMs"].toInteger(-1);
        if(from>=0&&to>from)count=qMin<qint64>(INT_MAX,count+(to-from-1)/60000+1);
    }
    return int(count);
}
QJsonObject discardedEvidence(const QString &status) {
    return {{"status",status},{"factEvidenceVersion",SpeechEvidence::version},
        {"speech",QJsonArray{}},{"reviewCandidates",QJsonArray{}},{"unverifiedAudioRanges",QJsonArray{}}};
}
bool validCacheEvidence(const QJsonObject &evidence,const QJsonArray &ranges) {
    if(!SourceAudioCache::validRanges(ranges)||evidence["factEvidenceVersion"]!=SpeechEvidence::version)return false;
    const auto status=evidence["status"].toString();
    if(status!="transcribed"&&status!="no_clear_words"&&status!="silence")return false;
    const auto inside=[&](const QJsonObject &row){
        const auto first=row["startMs"].toInteger(-1),last=row["endMs"].toInteger(-1);
        return first>=0&&last>first&&std::any_of(ranges.cbegin(),ranges.cend(),[&](const QJsonValue &v){
            const auto r=v.toObject();return first>=r["startMs"].toInteger()&&last<=r["endMs"].toInteger();
        });
    };
    for(const auto *key:{"speech","levels","speakers","reviewCandidates","unverifiedAudioRanges","voiceReferences"}) {
        if(!evidence[key].isArray())return false;
        for(const auto &v:evidence[key].toArray())if(!v.isObject()||!inside(v.toObject()))return false;
    }
    const auto levels=evidence["levels"].toArray();
    qsizetype row=0;
    for(const auto &v:ranges){
        const auto range=v.toObject();
        auto at=range["startMs"].toInteger();const auto end=range["endMs"].toInteger();
        while(at<end){
            if(row>=levels.size())return false;
            const auto level=levels.at(row++).toObject();
            if(level["startMs"].toInteger(-1)!=at||level["endMs"].toInteger(-1)>end||
               !level["rmsDbfs"].isDouble()||!level["peakDbfs"].isDouble())return false;
            at=level["endMs"].toInteger();
        }
    }
    return row==levels.size()&&(status=="transcribed"?!evidence["speech"].toArray().isEmpty():evidence["speech"].toArray().isEmpty());
}

QJsonObject sourceEvidenceImpl(const QString &path,const QJsonArray &ranges,const std::function<bool()> &cancelled,
                              const SpeechRuntime &runtime,const QJsonObject &identity,bool &complete,
                              const SourceEvidenceOptions *options,
                              const std::function<QByteArray(qint64,qint64)> &exactWindow = {},bool *exactInputIntact = nullptr) {
    QJsonArray levels,cues,turns,reviewCandidates,unverified;
    QSet<QString> speakers;
    int part=0,longReviewWindows=0;
    qint64 longReviewMs=0;
    bool audible=false,audioRead=true,transcribed=true,diarized=true;
    QTemporaryDir temp;const QDir work(temp.path());
    const auto input=work.filePath("audio.wav");const auto model=runtime.primary,comparisonModel=runtime.comparison;
    const auto discarded=[] {return discardedEvidence("cancelled");};
    // Distinct path strings do not establish independent model evidence.
    // Use the actual model bytes even when the performance opt-in is off.
    bool distinctModels=false;
    if(model!=comparisonModel&&QFileInfo(model).isFile()&&QFileInfo(comparisonModel).isFile()) {
        AudioPhase phase(options,"model_identity");
        const auto files=identity["files"].toObject();
        const auto first=files["primary"].isString()?files["primary"].toString():SourceAudioCache::stableRuntimeDigest(model,cancelled);
        const auto second=files["comparison"].isString()?files["comparison"].toString():SourceAudioCache::stableRuntimeDigest(comparisonModel,cancelled);
        if(stopped(cancelled))return discarded();
        distinctModels=SourceAudioCache::digestValid(first)&&SourceAudioCache::digestValid(second)&&first!=second;
        phase.end();
    }
    const int total=windowCount(ranges);
    for(const auto &entry:ranges) {
        if(stopped(cancelled))return discarded();
        const auto range=entry.toObject();const auto first=range["startMs"].toInteger(-1),end=range["endMs"].toInteger(-1);
        if(first<0||end<=first){audioRead=false;complete=false;continue;}
        for(auto at=first;at<end;++part) {
            if(stopped(cancelled))return discarded();
            const auto next=at+qMin<qint64>(end-at,60000);
            try {
                AudioPhase decoding(options,"decode",part+1,total);
                const auto pcm=exactWindow?exactWindow(at,next):decode(path,at,next-at,cancelled,runtime.ffmpeg,decoding.heartbeat());
                if(exactWindow && pcm.size()!=(next-at)*rate*2/1000)
                    throw std::runtime_error("exact PCM window unavailable");
                decoding.end(stopped(cancelled)?"cancelled":"ok");
                if(stopped(cancelled))return discarded();
                // Bound every evidence span by the actually decoded samples,
                // not a nominal clip length or Whisper's padded 30s window.
                const auto decodedMs=qMin<qint64>(next-at,pcm.size()/2*1000/rate),actualEnd=at+decodedMs;
                if(decodedMs!=next-at)complete=false;
                const auto window=sourceLevels(pcm,at);
                for(const auto &level:window)levels.append(level);
                const bool heard=std::any_of(window.begin(),window.end(),[](const auto &v){
                    return v.toObject()["peakDbfs"].toDouble(-120)>-55;
                });
                if(heard&&decodedMs>0) {
                    audible=true;require(temp.isValid(),"无法准备素材声音分析");
                    wave(pcm,input);
                    // Verify the exact WAV handed to real local children.
                    // A changed/malformed temporary input invalidates the
                    // native candidate altogether, not just its transcript.
                    const auto inputCurrent=[&]{
                        if(!exactWindow)return true;
                        QFile file(input);
                        if(!file.open(QIODevice::ReadOnly)||file.size()!=44+pcm.size())return false;
                        const auto header=file.read(44);
                        return header.size()==44&&header.left(4)=="RIFF"&&header.mid(8,8)=="WAVEfmt "&&
                            qFromLittleEndian<quint32>(header.constData()+4)==36+pcm.size()&&
                            qFromLittleEndian<quint32>(header.constData()+16)==16&&
                            qFromLittleEndian<quint16>(header.constData()+20)==1&&
                            qFromLittleEndian<quint16>(header.constData()+22)==1&&
                            qFromLittleEndian<quint32>(header.constData()+24)==rate&&
                            qFromLittleEndian<quint32>(header.constData()+28)==rate*2&&
                            qFromLittleEndian<quint16>(header.constData()+32)==2&&
                            qFromLittleEndian<quint16>(header.constData()+34)==16&&
                            header.mid(36,4)=="data"&&
                            qFromLittleEndian<quint32>(header.constData()+40)==pcm.size()&&file.readAll()==pcm;
                    };
                    const auto requireExactInput=[&] {
                        if(inputCurrent())return;
                        if(exactInputIntact)*exactInputIntact=false;
                        throw std::runtime_error("local ASR exact input changed");
                    };
                    AudioPhase primaryPhase(options,"primary",part+1,total);
                    requireExactInput();
                    auto recognized=recognizedSource(work,input,at,actualEnd,model,false,cancelled,runtime.cli,primaryPhase.heartbeat());
                    requireExactInput();
                    primaryPhase.end(stopped(cancelled)?"cancelled":recognized?"ok":"unavailable");
                    if(stopped(cancelled))return discarded();
                    AudioPhase speakerPhase(options,"diarizer",part+1,total);
                    requireExactInput();
                    const auto detected=speakerTurns(input,at,actualEnd,part,cancelled,&runtime.speaker,speakerPhase.heartbeat());
                    requireExactInput();
                    speakerPhase.end(stopped(cancelled)?"cancelled":detected?"ok":"unavailable");
                    if(stopped(cancelled))return discarded();
                    if(!recognized||(runtime.speaker.available()&&!detected))complete=false;
                    transcribed&=recognized.has_value();diarized&=detected.has_value();
                    for(const auto &turn:detected.value_or(QJsonArray{})) {
                        turns.append(turn);speakers.insert(turn.toObject()["speaker"].toString());
                    }
                    QJsonArray primary;
                    for(const auto &entry:recognized.value_or(QJsonArray{})) {
                        auto cue=entry.toObject();
                        if(cue["soundLabel"].toBool()) {
                            // A bare "BEEP"/music label is not a proved spoken
                            // sentence. Preserve it separately for human review.
                            if(reviewCandidates.size()<SpeechEvidence::maxReviewRows)
                                reviewCandidates.append(QJsonObject{{"startMs",cue["startMs"]},{"endMs",cue["endMs"]},
                                    {"text",cue["text"]},{"reason","ambiguous_sound_label"},{"origin","local_asr"},
                                    {"pendingReview",true},{"uncertain",true}});
                            continue;
                        }
                        primary.append(cue);
                    }
                    const auto gaps=SpeechEvidence::activityWithoutTranscript(pcm,at,actualEnd,primary);
                    for(const auto &g:gaps)if(unverified.size()<SpeechEvidence::maxActivityRows)unverified.append(g);
                    std::optional<QJsonArray> comparison;
                    // Preserve short-window verification and bound extra local
                    // tiny passes on longer, fact-sensitive or uncovered audio.
                    if(distinctModels&&SpeechEvidence::shouldCompare(primary,gaps,decodedMs,longReviewWindows,longReviewMs)) {
                        if(decodedMs>6000){++longReviewWindows;longReviewMs+=decodedMs;}
                        AudioPhase comparisonPhase(options,"comparison",part+1,total);
                        requireExactInput();
                        comparison=recognizedSource(work,input,at,actualEnd,comparisonModel,false,cancelled,runtime.cli,comparisonPhase.heartbeat());
                        requireExactInput();
                        comparisonPhase.end(stopped(cancelled)?"cancelled":comparison?"ok":"unavailable");
                        if(stopped(cancelled))return discarded();
                        if(!comparison)complete=false;
                    }
                    for(const auto &entry:primary) {
                        auto cue=entry.toObject();
                        QSet<QString> matching;const auto from=cue["startMs"].toInteger(),to=cue["endMs"].toInteger();
                        qint64 covered=0;
                        if(detected)for(const auto &turn:*detected) {
                            const auto span=turn.toObject();const auto amount=overlap(from,to,span);
                            if(amount>0)matching.insert(span["speaker"].toString());covered=qMax(covered,amount);
                        }
                        if(matching.size()==1&&covered*2>=to-from)cue["speaker"]=*matching.begin();
                        if(detected&&covered==0)SpeechEvidence::markUncertain(cue,"speaker_not_confirmed");
                        SpeechEvidence::compare(cue,comparison,reviewCandidates);
                        cues.append(cue);
                    }
                    if(comparison)SpeechEvidence::addUncoveredCandidates(gaps,*comparison,reviewCandidates);
                }
            }catch(const std::exception &) {
                if(stopped(cancelled))return discarded();
                audioRead=false;complete=false;
            }
            at=next;
        }
    }
    if(stopped(cancelled))return discarded();
    // Separated turns that collapse to one label are insufficient to confirm one person.
    const bool ambiguous=speakers.size()==1&&turns.size()>1;
    const bool counted=audioRead&&(!audible||(diarized&&part==1&&!ambiguous&&(!speakers.isEmpty()||cues.isEmpty())));
    const auto status=!audioRead||!transcribed?"unavailable":!audible?"silence":cues.isEmpty()?"no_clear_words":"transcribed";
    QJsonObject evidence{{"status",status},{"factEvidenceVersion",SpeechEvidence::version},
        {"speech",cues},{"levels",levels},{"speakers",turns},{"reviewCandidates",reviewCandidates},
        {"unverifiedAudioRanges",unverified},{"longComparisonWindows",longReviewWindows},{"longComparisonMs",longReviewMs},
        {"speakerCount",counted?QJsonValue(int(speakers.size())):QJsonValue(QJsonValue::Null)},
        {"speakerStatus",counted?(audible?"estimated":"silence"):diarized&&part>1?"separate_windows":"uncertain"}};
    evidence["voiceReferences"]=voiceReferences(evidence);
    return evidence;
}

} // namespace

QJsonObject sourceEvidence(const QString &path,const QJsonArray &ranges,const std::function<bool()> &cancelled) {
    bool complete=true;
    return sourceEvidenceImpl(path,ranges,cancelled,speechRuntime(),{},complete,nullptr);
}
QJsonObject canonicalSourceEvidence(const QString &path,const QJsonArray &ranges,
                                    const CanonicalSourceOptions &options) {
    // Separate result and lifecycle from the legacy cache and editor pipeline.
    const auto reject=[](const QString &status){
        return QJsonObject{{"status",status},{"evidence",QJsonObject{}},{"clock",QJsonObject{}},{"windows",QJsonArray{}}};
    };
    const auto active=[&]{
        try {return !stopped(options.cancelled)&&options.current&&options.current();}
        catch(...) {return false;}
    };
    const auto cancelled=[&]{return !active();};
    if(!active())return reject("cancelled");
    if(options.streamIndex!=0||!SourceAudioCache::validRanges(ranges)||ranges.size()>600||
       !SourceAudioCache::digestValid(options.digest))return reject("unsupported");
    auto clock=SourceNativePcmClock::observe(path,options.digest,active);
    if(!clock)return reject(active()?"source_unqualified":"cancelled");
    const auto stamp=SourceAudioCache::strongFileStamp(path);
    const auto fresh=[&]{
        return active()&&!stamp.isEmpty()&&SourceAudioCache::strongFileStamp(path)==stamp&&
            SourceAudioCache::fileDigest(path,cancelled)==options.digest&&
            SourceAudioCache::strongFileStamp(path)==stamp&&active();
    };
    qint64 last=-1;
    for(const auto &v:ranges) {
        const auto range=v.toObject();
        const auto from=range["startMs"].toInteger(),to=range["endMs"].toInteger();
        if(from<last||to>clock->durationMs())return reject("unsupported_range");
        last=to;
    }
    SourceProfileProbe::Options probe;
    probe.ffprobe=options.ffprobe;probe.ffprobeSha256=options.ffprobeSha256;
    probe.sourceSha256=options.digest;probe.current=fresh;probe.cancelled=cancelled;
    const auto raw=SourceProfileProbe::inspect(path,probe,
        {SourceProfileProbe::SelectionMode::NoStream,-1},{SourceProfileProbe::SelectionMode::AbsoluteIndex,options.streamIndex});
    const auto corroborated=clock->corroborate(raw,options.editorNominalMs);
    if(!fresh())return reject(active()?"source_changed":"cancelled");
    if(corroborated.isEmpty())return reject("source_unqualified");
    QJsonArray windows;
    const auto exactWindow=[&](qint64 from,qint64 to){
        const auto pcm=clock->window(from,to,active);
        const auto count=(to-from)*SourceNativePcmClock::samplesPerMs;
        if(pcm.size()!=count*2)return QByteArray{};
        windows.append(QJsonObject{{"startMs",from},{"endMs",to},
            {"firstSample",from*SourceNativePcmClock::samplesPerMs},{"sampleCount",count},
            {"byteCount",pcm.size()},{"pcmSha256",QString::fromLatin1(QCryptographicHash::hash(pcm,QCryptographicHash::Sha256).toHex())}});
        return pcm;
    };
    SourceEvidenceOptions trace;
    trace.cancelled=cancelled;trace.progress=options.progress;
    const auto runtime=speechRuntime();
    const auto stat=runtimeStat(runtime,true);
    bool identityComplete=true;
    const auto identity=runtimeIdentity(runtime,cancelled,identityComplete,true);
    if(!active())return reject("cancelled");
    bool complete=true,exactInputIntact=true;
    const auto evidence=sourceEvidenceImpl(path,ranges,cancelled,runtime,identity,complete,&trace,exactWindow,&exactInputIntact);
    if(!fresh())return reject(active()?"source_changed":"cancelled");
    bool afterComplete=true;
    const auto after=runtimeIdentity(speechRuntime(),cancelled,afterComplete,true);
    if(!fresh())return reject(active()?"source_changed":"cancelled");
    if(identity!=after||stat!=runtimeStat(speechRuntime(),true))return reject("runtime_changed");
    if(!fresh())return reject(active()?"source_changed":"cancelled");
    if(evidence["status"]=="cancelled")return reject("cancelled");
    if(windows.size()!=windowCount(ranges)||!exactInputIntact)return reject("source_unqualified");
    // Independently verify full native metric coverage. A successful byte
    // extraction alone cannot make failed/missing analysis an observation.
    const auto levels=evidence["levels"].toArray();
    qsizetype row=0;
    for(const auto &v:ranges) {
        const auto r=v.toObject();const auto end=r["endMs"].toInteger();
        for(auto at=r["startMs"].toInteger();at<end;) {
            if(row>=levels.size())return reject("analysis_unavailable");
            const auto level=levels.at(row++).toObject();
            const auto next=at+qMin<qint64>(1000,end-at);
            if(level["startMs"]!=at||level["endMs"]!=next||
               !level["rmsDbfs"].isDouble()||!level["peakDbfs"].isDouble()||
               !std::isfinite(level["rmsDbfs"].toDouble())||!std::isfinite(level["peakDbfs"].toDouble()))
                return reject("analysis_unavailable");
            at=next;
        }
    }
    if(row!=levels.size())return reject("analysis_unavailable");
    // ASR/diarizer unavailable remains an explicit per-modality failure.
    // Preserve verified metrics, never fabricate text, coverage or a receipt.
    const bool modalitiesComplete=complete&&identityComplete&&afterComplete&&validCacheEvidence(evidence,ranges)&&
        (evidence["status"]=="silence"||(runtime.speaker.available()&&evidence["speakerStatus"]!="uncertain"));
    return {{"status","observed"},{"clock",corroborated},{"windows",windows},{"evidence",evidence},
        {"localRuntimeIdentity",identity},{"localAnalysisComplete",modalitiesComplete}};
}

QJsonObject canonicalSource48RuntimeIdentity(const QString &ffmpeg,const std::function<bool()> &cancelled){
    auto runtime=speechRuntime();runtime.ffmpeg=ffmpeg;
    bool complete=true;
    auto identity=runtimeIdentity(runtime,cancelled,complete,false);
    if(identity.isEmpty())return {};
    identity["pipeline"]="native-wav48-whole-swr16-then-exact-window60s-threads4-v2";
    return identity;
}
QString canonicalSource48RuntimeStamp(const QString &ffmpeg){
    auto runtime=speechRuntime();runtime.ffmpeg=ffmpeg;
    return runtimeStat(runtime,false);
}
QJsonObject canonicalSourceEvidence48(const QString &path,const QJsonArray &ranges,
                                        const CanonicalSource48Options &options) {
    // Separate experimental schema. Never consume as a 16k canonical result.
    const auto reject=[](const QString &status){
        return QJsonObject{{"version",2},{"kind","native_wav48_analysis_pilot_v2"},{"status",status},
            {"evidence",QJsonObject{}},{"nativeClock48",QJsonObject{}},{"windows48",QJsonArray{}},
            {"queueQualified",false}};
    };
    const auto active=[&]{
        try{return !stopped(options.cancelled)&&options.current&&options.current();}
        catch(...){return false;}
    };
    const auto cancelled=[&]{return !active();};
    if(!active())return reject("cancelled");
    if(options.streamIndex!=0||!SourceAudioCache::validRanges(ranges)||ranges.size()>600||
       !SourceAudioCache::digestValid(options.digest))return reject("unsupported");
    auto clock=SourceNativePcmClock48::observe(path,options.digest,active);
    if(!clock)return reject(active()?"source_unqualified":"cancelled");
    const auto fresh=[&]{return clock->fresh(active);};
    qint64 last=-1;
    for(const auto &v:ranges){
        const auto r=v.toObject();const auto from=r["startMs"].toInteger(),to=r["endMs"].toInteger();
        if(from<last||to>clock->durationMs())return reject("unsupported_range");
        last=to;
    }
    // Strict finite per-file pinned runtime inventory. This verifies the
    // caller's inventory, not independent loader completeness or OS libraries.
    // No unpinned binary or empty dynamic inventory can enter this producer.
    if(options.ffmpegDependencySha256.isEmpty()||options.ffmpegDependencySha256.size()>256||
       !SourceAudioCache::digestValid(options.dependencyInventoryFingerprint)||
       !SourceAudioCache::digestValid(options.ffmpegSha256))return reject("runtime_unqualified");
    QMap<QString,QString> pinned=options.ffmpegDependencySha256;
    QJsonObject inventory;
    for(auto it=pinned.cbegin();it!=pinned.cend();++it)inventory[it.key()]=it.value();
    if(SourceAudioCache::hash(inventory)!=options.dependencyInventoryFingerprint||
       pinned.contains(options.ffmpeg))return reject("runtime_unqualified");
    pinned[options.ffmpeg]=options.ffmpegSha256;
    QMap<QString,QString> stamps;
    QJsonObject dependencyIdentity;
    for(auto it=pinned.cbegin();it!=pinned.cend();++it){
        const QFileInfo info(it.key());
        if(!info.isAbsolute()||!info.isFile()||info.isSymLink()||info.canonicalFilePath()!=it.key()||
           !SourceAudioCache::digestValid(it.value()))return reject("runtime_unqualified");
        const auto stamp=SourceAudioCache::strongFileStamp(it.key());
        if(stamp.isEmpty())return reject("runtime_unqualified");
        stamps[it.key()]=stamp;
        dependencyIdentity[SourceAudioCache::hash(it.key().toUtf8())]=it.value();
    }
    const auto pinsCurrent=[&]{
        for(auto it=pinned.cbegin();it!=pinned.cend();++it){
            if(!active()||SourceAudioCache::strongFileStamp(it.key())!=stamps[it.key()]||
               SourceAudioCache::fileDigest(it.key(),cancelled)!=it.value()||
               SourceAudioCache::strongFileStamp(it.key())!=stamps[it.key()])return false;
        }
        return active();
    };
    if(!pinsCurrent())return reject(active()?"runtime_unqualified":"cancelled");
    SourceProfileProbe::Options probe;
    probe.ffprobe=options.ffprobe;probe.ffprobeSha256=options.ffprobeSha256;
    probe.sourceSha256=options.digest;probe.current=fresh;probe.cancelled=cancelled;
    const auto raw=SourceProfileProbe::inspect(path,probe,{SourceProfileProbe::SelectionMode::NoStream,-1},
        {SourceProfileProbe::SelectionMode::AbsoluteIndex,options.streamIndex});
    const auto corroborated=clock->corroborate(raw,options.editorNominalMs);
    if(!fresh())return reject(active()?"source_changed":"cancelled");
    if(corroborated.isEmpty())return reject("source_unqualified");
    if(!pinsCurrent())return reject(active()?"runtime_changed":"cancelled");
    const auto conversion=clock->derive(options.ffmpeg,options.ffmpegSha256,raw,options.editorNominalMs,active);
    if(!fresh())return reject(active()?"source_changed":"cancelled");
    if(!pinsCurrent())return reject(active()?"runtime_changed":"cancelled");
    if(!conversion||conversion->asrPcm.size()!=clock->frames()/3*2)return reject("resample_unqualified");
    QJsonArray windows;
    const auto exactWindow=[&](qint64 from,qint64 to){
        if(!active()||from<0||to<=from||to>clock->durationMs())return QByteArray{};
        const auto native=clock->window(from,to,active);
        const auto count=(to-from)*SourceNativePcmClock48::samplesPerMs;
        const auto derived=conversion->asrPcm.mid(from*16*2,(to-from)*16*2);
        if(native.size()!=count*2||derived.size()!=count/3*2)return QByteArray{};
        windows.append(QJsonObject{{"startMs",from},{"endMs",to},
            {"nativeFirstFrame",from*48},{"nativeFrameCount",count},{"nativeByteCount",native.size()},
            {"nativePcmSha256",SourceAudioCache::hash(native)},
            {"asrFirstSample",from*16},{"asrSampleCount",count/3},{"asrByteCount",derived.size()},
            {"asrPcmSha256",SourceAudioCache::hash(derived)}});
        return derived;
    };
    SourceEvidenceOptions trace;
    trace.cancelled=cancelled;trace.progress=options.progress;
    auto runtime=speechRuntime();runtime.ffmpeg=options.ffmpeg;
    const auto stat=runtimeStat(runtime,false);
    bool identityComplete=true;
    auto identity=runtimeIdentity(runtime,cancelled,identityComplete,false);
    identity["pipeline"]="native-wav48-whole-swr16-then-exact-window60s-threads4-v2";
    if(!active())return reject("cancelled");
    if(identity["files"].toObject()["decoder"]!=options.ffmpegSha256)return reject("runtime_unqualified");
    bool complete=true,exactInputIntact=true;
    const auto evidence=sourceEvidenceImpl(path,ranges,cancelled,runtime,identity,complete,&trace,exactWindow,&exactInputIntact);
    if(!fresh())return reject(active()?"source_changed":"cancelled");
    if(!pinsCurrent())return reject(active()?"runtime_changed":"cancelled");
    auto afterRuntime=speechRuntime();afterRuntime.ffmpeg=options.ffmpeg;
    bool afterComplete=true;
    auto after=runtimeIdentity(afterRuntime,cancelled,afterComplete,false);
    after["pipeline"]=identity["pipeline"];
    if(!active())return reject("cancelled");
    if(identity!=after||stat!=runtimeStat(afterRuntime,false))return reject("runtime_changed");
    if(!fresh())return reject(active()?"source_changed":"cancelled");
    if(evidence["status"]=="cancelled")return reject("cancelled");
    if(windows.size()!=windowCount(ranges)||!exactInputIntact)return reject("source_unqualified");
    const auto levels=evidence["levels"].toArray();
    qsizetype row=0;
    for(const auto &v:ranges){
        const auto r=v.toObject();const auto end=r["endMs"].toInteger();
        for(auto at=r["startMs"].toInteger();at<end;){
            if(row>=levels.size())return reject("analysis_unavailable");
            const auto level=levels.at(row++).toObject();
            const auto next=at+qMin<qint64>(1000,end-at);
            if(level["startMs"]!=at||level["endMs"]!=next||
               !level["rmsDbfs"].isDouble()||!level["peakDbfs"].isDouble()||
               !std::isfinite(level["rmsDbfs"].toDouble())||!std::isfinite(level["peakDbfs"].toDouble()))
                return reject("analysis_unavailable");
            at=next;
        }
    }
    if(row!=levels.size())return reject("analysis_unavailable");
    const bool modalitiesComplete=complete&&identityComplete&&afterComplete&&validCacheEvidence(evidence,ranges)&&
        (evidence["status"]=="silence"||(runtime.speaker.available()&&evidence["speakerStatus"]!="uncertain"));
    // Byte-bound local observation only. No seal, publication authority,
    // claim of measured phase, or equality between derived and source waveforms.
    const QJsonObject localReceipt{{"version",2},{"kind","wav48_derived_audio_local_observation_v2"},
        {"coverageBasis","decoded_pcm_interval_only"},{"nativeClock48",corroborated},
        {"conversion",conversion->evidence},{"windows48",windows},
        {"metricsClock","derived_asr_pcm16k"},{"speechTiming","asr_estimate_on_derived_logical_grid"},
        {"dependencyInventoryFingerprint",options.dependencyInventoryFingerprint},
        {"pinnedFileSha256",dependencyIdentity},{"dependencyStatus","caller_inventory_bytes_verified_loader_completeness_unverified"},
        {"localRuntimeIdentity",identity},{"evidenceSha256",SourceAudioCache::hash(evidence)},
        {"requestedRanges",ranges},{"queueQualified",false}};
    if(!fresh())return reject(active()?"source_changed":"cancelled");
    if(!pinsCurrent()||runtimeStat(afterRuntime,false)!=stat)return reject(active()?"runtime_changed":"cancelled");
    return {{"version",2},{"kind","native_wav48_analysis_pilot_v2"},{"status","observed"},
        {"nativeClock48",corroborated},{"windows48",windows},{"evidence",evidence},
        {"localReceipt48",localReceipt},{"analysisCandidateComplete",modalitiesComplete},{"queueQualified",false}};
}

QJsonObject sourceEvidenceRuntimeIdentity(const std::function<bool()> &cancelled) {
    bool complete=true;
    return runtimeIdentity(speechRuntime(),cancelled,complete);
}
QString sourceEvidenceRuntimeStamp(){return runtimeStat(speechRuntime());}

bool sourceEvidenceCacheEnabled() {return qEnvironmentVariableIntValue("ANTCUT_SOURCE_AUDIO_CACHE_ENABLE")==1;}

namespace {
// The ordinary entry must never pick up an ambient PATH decoder, an
// overridden diarizer or an unrelated model from the user data directory.
// This checks installation layout only; byte identities and freshness are
// checked again by each producer and by the owner before a receipt is used.
bool installedSelectionFiles(const SpeechRuntime &r,const QString &helper) {
    const QDir bin(QFileInfo(QCoreApplication::applicationDirPath()).canonicalFilePath());
    if(!bin.isAbsolute()||bin.path().isEmpty())return false;
#ifdef Q_OS_WIN
    const QString ext=".exe",assistant="AntAssistant.exe",speaker="Helpers/StemSeparation/sherpa-onnx-offline-speaker-diarization.exe";
    const QString tools="Helpers/",models="models/";
    const auto mode=Qt::CaseInsensitive;
#else
    const QString ext,assistant="../Helpers/AntAssistant",speaker="../Helpers/SpeakerDiarization/bin/sherpa-onnx-offline-speaker-diarization";
    const QString tools="../Helpers/",models="../Resources/models/";
    const auto mode=Qt::CaseSensitive;
#endif
    const auto matches=[&](const QString &path,const QString &relative,bool executableFile=true){
        const auto target=QDir::cleanPath(bin.absoluteFilePath(relative));
        const QFileInfo f(path);
        return !path.isEmpty()&&f.isAbsolute()&&f.isFile()&&!f.isSymLink()&&f.isReadable()&&
            (!executableFile||f.isExecutable())&&f.canonicalFilePath().compare(target,mode)==0&&
            QDir::cleanPath(f.absoluteFilePath()).compare(target,mode)==0;
    };
#ifdef Q_OS_MACOS
    const QString onnx="../Helpers/SpeakerDiarization/lib/libonnxruntime.dylib";
    const QFileInfo shadow(bin.absoluteFilePath("../Helpers/SpeakerDiarization/bin/libonnxruntime.dylib"));
    if(!matches(bin.absoluteFilePath(onnx),onnx,false)||shadow.exists()||shadow.isSymLink())return false;
    for(const auto *variable:{"DYLD_LIBRARY_PATH","DYLD_INSERT_LIBRARIES","DYLD_FALLBACK_LIBRARY_PATH","DYLD_ROOT_PATH"})
        if(qEnvironmentVariableIsSet(variable))return false;
#endif
    return matches(helper,assistant)&&matches(executable("ffprobe"),tools+"ffprobe"+ext)&&
        matches(r.ffmpeg,tools+"ffmpeg"+ext)&&matches(r.cli,tools+"whisper-cli"+ext)&&
        matches(r.primary,models+"ggml-small-q5_1.bin",false)&&matches(r.comparison,models+"ggml-tiny.bin",false)&&
        matches(r.speaker.program,speaker)&&matches(r.speaker.segmentation,models+"pyannote-speakers.onnx",false)&&
        matches(r.speaker.embedding,models+"3dspeaker.onnx",false);
}
}
bool installedSelectionRuntime(const QString &helper) {
    return installedSelectionFiles(speechRuntime(),helper);
}

static QJsonObject sourceEvidenceCandidateImpl(const QString &path,const QJsonArray &ranges,const SourceEvidenceOptions &options,
                                               const QString &selectionHelper) {
    const auto result=[](const QJsonObject &audio,const QJsonObject &receipt={},bool hit=false){
        return QJsonObject{{"evidence",audio},{"receipt",receipt},{"cacheHit",hit}};
    };
    const auto &cancelled=options.cancelled;
    const bool selected=!selectionHelper.isEmpty();
    const bool useCache=!selected&&sourceEvidenceCacheEnabled();
    const bool schedule=qEnvironmentVariableIntValue("ANTCUT_SOURCE_AUDIO_SCHEDULER_ENABLE")==1;
    const auto *trace=useCache||schedule||qEnvironmentVariableIntValue("ANTCUT_SOURCE_AUDIO_PHASE_ENABLE")==1?&options:nullptr;
    AudioPhase waiting(trace,"queued");
    SourceAudioScheduler::Admission admission(schedule,cancelled);
    waiting.end(admission.allowed(schedule)?"ok":"cancelled");
    if(stopped(cancelled)||!admission.allowed(schedule))return result(discardedEvidence("cancelled"));
    auto runtime=speechRuntime();
    if(selected&&!installedSelectionFiles(runtime,selectionHelper))return {};
    bool complete=true;
    if(!useCache&&!selected) {
        AudioPhase work(trace,"analyze");
        const auto evidence=sourceEvidenceImpl(path,ranges,cancelled,runtime,{},complete,trace);
        work.end(evidence["status"].toString());return result(evidence);
    }

    AudioPhase identifying(trace,"identity");
    const auto signature=SourceAudioCache::signature(path),sourceStamp=SourceAudioCache::strongFileStamp(path);
    if(signature.isEmpty()||signature!=options.signature||!SourceAudioCache::validRanges(ranges)||
       !SourceAudioCache::digestValid(options.digest)||SourceAudioCache::fileDigest(path,cancelled)!=options.digest) {
        identifying.end(stopped(cancelled)?"cancelled":"source_changed");
        return result(discardedEvidence(stopped(cancelled)?"cancelled":"source_changed"));
    }
    const auto stat=runtimeStat(runtime);
    bool runtimeComplete=true;
    const auto identity=runtimeIdentity(runtime,cancelled,runtimeComplete);
    const auto key=SourceAudioCache::identity(options.digest,ranges,identity);
    if(stopped(cancelled)){identifying.end("cancelled");return result(discardedEvidence("cancelled"));}
    if(runtimeStat(speechRuntime())!=stat||SourceAudioCache::signature(path)!=signature||SourceAudioCache::strongFileStamp(path)!=sourceStamp) {
        identifying.end("source_changed");return result(discardedEvidence("source_changed"));
    }
    identifying.end(runtimeComplete?"ok":"unavailable");
    const auto receipt=[&](const QJsonObject &audio,bool cacheable){
        // The source path is only in the private receipt, never in the cache
        // key, diagnostic event or provider-visible evidence.
        return SourceAudioCache::seal(QJsonObject{{"identity",key},{"evidenceHash",SourceAudioCache::hash(audio)},
            {"stat",stat},{"sourcePath",path},{"signature",signature},{"sourceStamp",sourceStamp},{"digest",options.digest},{"ranges",ranges},
            {"library",selected?QString{}:SourceAudioCache::hash(QDir(options.cacheDirectory).absolutePath().toUtf8())},{"cacheable",cacheable}});
    };

    if(useCache&&!options.refresh&&runtimeComplete&&!key.isEmpty()) {
        const auto cached=sourceStamp.isEmpty()?QJsonObject{}:SourceAudioCache::read(options.cacheDirectory,key);
        if(validCacheEvidence(cached,ranges)&&!stopped(cancelled)&&SourceAudioCache::signature(path)==signature&&
           runtimeStat(speechRuntime())==stat&&SourceAudioCache::strongFileStamp(path)==sourceStamp) {
            AudioPhase hit(trace,"cache_hit");hit.end();return result(cached,receipt(cached,true),true);
        }
    }
    AudioPhase work(trace,"analyze");
    const auto evidence=sourceEvidenceImpl(path,ranges,cancelled,runtime,identity,complete,trace);
    if(stopped(cancelled)||evidence["status"]=="cancelled") {
        work.end("cancelled");return result(discardedEvidence("cancelled"));
    }
    // Reject replacements or changes during decoding/inference, even when
    // path, size and original requested range happen to match.
    bool afterComplete=true;
    const auto after=runtimeIdentity(speechRuntime(),cancelled,afterComplete);
    if(stopped(cancelled)) {work.end("cancelled");return result(discardedEvidence("cancelled"));}
    if(stat!=runtimeStat(speechRuntime())||identity!=after||SourceAudioCache::signature(path)!=signature||
       SourceAudioCache::strongFileStamp(path)!=sourceStamp||SourceAudioCache::fileDigest(path,cancelled)!=options.digest) {
        const auto status=stopped(cancelled)?QStringLiteral("cancelled"):QStringLiteral("source_changed");
        work.end(status);return result(discardedEvidence(status));
    }
    const bool cacheable=useCache&&runtimeComplete&&afterComplete&&complete&&!sourceStamp.isEmpty()&&!key.isEmpty()&&validCacheEvidence(evidence,ranges);
    work.end(evidence["status"].toString());return result(evidence,receipt(evidence,cacheable));
}

QJsonObject sourceEvidenceCandidate(const QString &path,const QJsonArray &ranges,const SourceEvidenceOptions &options) {
    return sourceEvidenceCandidateImpl(path,ranges,options,{});
}
QJsonObject freshSourceEvidenceForSelection(const QString &path,const QJsonArray &ranges,
                                            const SourceEvidenceOptions &options,const QString &helper) {
    if(helper.isEmpty()||!options.refresh||!options.cancelled||!options.cacheDirectory.isEmpty())return {};
    return sourceEvidenceCandidateImpl(path,ranges,options,helper);
}

bool sourceEvidenceReceiptCurrent(const QJsonObject &receipt,const QJsonObject &evidence,
                                  const QString &path,const QJsonArray &ranges,const QString &digest,const QString &signature) {
    return SourceAudioCache::validReceipt(receipt)&&receipt["sourcePath"]==path&&receipt["digest"]==digest&&receipt["ranges"]==ranges&&
        receipt["signature"]==signature&&receipt["evidenceHash"]==SourceAudioCache::hash(evidence)&&
        receipt["stat"]==runtimeStat(speechRuntime())&&SourceAudioCache::signature(path)==signature&&
        receipt["sourceStamp"]==SourceAudioCache::strongFileStamp(path)&&
        evidence["status"]!="cancelled"&&evidence["status"]!="source_changed";
}
bool publishSourceEvidence(const QJsonObject &candidate,const SourceEvidenceOptions &options) {
    if(!sourceEvidenceCacheEnabled()||stopped(options.cancelled))return false;
    const auto receipt=candidate["receipt"].toObject(),evidence=candidate["evidence"].toObject();
    if(!receipt["cacheable"].toBool()||receipt["library"]!=SourceAudioCache::hash(QDir(options.cacheDirectory).absolutePath().toUtf8())||
       !sourceEvidenceReceiptCurrent(receipt,evidence,receipt["sourcePath"].toString(),receipt["ranges"].toArray(),options.digest,options.signature)||
       !validCacheEvidence(evidence,receipt["ranges"].toArray()))return false;
    if(candidate["cacheHit"].toBool())return true; // No rewriting on cache hits.
    return SourceAudioCache::write(options.cacheDirectory,receipt["identity"].toObject(),evidence,options.cancelled);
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
