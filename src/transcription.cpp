#include "studio.h"
#include "common.h"
#include "core/edits.h"
#include "media/audiotiming.h"
#include "media/mediaengine.h"

#ifdef Q_OS_WIN
#include "media/windowswhisper.h"
#endif

#include <QCoreApplication>
#include <QFile>
#include <QStandardPaths>
#include <QTimer>
#include <algorithm>

namespace {
QString seconds(qint64 ms) {
    return QString::number(double(ms) / 1000, 'f', 3);
}

QJsonArray readCaptionCues(const QString &path, qint64 length) {
    QFile file(path);
    constexpr qint64 maxBytes = 16 * 1024 * 1024;
    require(file.open(QIODevice::ReadOnly) && file.size() <= maxBytes, "无法读取本地识别结果");
    const auto json = QJsonDocument::fromJson(file.readAll()).object();
    require(json["transcription"].isArray(), "本地识别结果格式无效");
    static const QRegularExpression nonSpeech(QStringLiteral(R"(^\s*(?:(?:\[[^\]]*\]|\([^)]*\)|（[^）]*）|【[^】]*】)\s*)+$)"));
    static const QRegularExpression spokenCharacter(QStringLiteral(R"([\p{L}\p{N}])"));
    QList<QJsonObject> sorted;
    for (const auto &value : json["transcription"].toArray()) {
        const auto item = value.toObject();
        const auto times = item["offsets"].toObject();
        const auto from = times["from"].toInteger(-1);
        const auto end = times["to"].toInteger(-1);
        require(from >= 0 && end >= from && item["text"].isString(), "本地识别返回了无效的字幕时间码");
        const auto text = item["text"].toString().trimmed();
        const auto to = qMin(length, end);
        if (from < to && spokenCharacter.match(text).hasMatch() && !nonSpeech.match(text).hasMatch())
            sorted.append({{"text", text}, {"fromMs", from}, {"toMs", to}});
    }
    std::stable_sort(sorted.begin(), sorted.end(), [](const QJsonObject &a, const QJsonObject &b) {
        return a["fromMs"].toInteger() < b["fromMs"].toInteger();
    });
    QJsonArray cues;
    for (const auto &cue : sorted) cues.append(cue);
    return cues;
}
const QString timelineTask = QStringLiteral("@timeline");

QStringList captionSources(const QJsonObject &doc) {
    const auto clips = doc["clips"].toArray();
    QSet<QString> captionPairs;
    for (const auto &value : clips) {
        const auto clip = value.toObject();
        if (clip["track"] == "subtitle" && !clip["disabled"].toBool() && !clip["pairId"].toString().isEmpty())
            captionPairs.insert(clip["pairId"].toString());
    }
    QStringList ids;
    const auto assets = doc["assets"].toArray();
    for (const auto &value : clips) {
        const auto clip = value.toObject();
        const auto track = clip["track"].toString();
        if (track != "voice" && track != "video" && track != "audio") continue;
        if (clip["disabled"].toBool() || clip["audioDetached"].toBool() || clip["volume"].toDouble(1) <= 0 ||
            clip["audioStem"] == "backing" || !clip["libraryAudioKind"].toString().isEmpty() ||
            (track == "voice" && captionPairs.contains(clip["pairId"].toString()))) continue;
        const auto i = indexOfId(assets, clip["assetId"].toString());
        require(i >= 0, "找不到时间线片段的原始素材");
        const auto asset = assets.at(i).toObject();
        if (asset["kind"] != "image" && asset["hasAudio"].toBool(true))
            ids << clip["id"].toString();
    }
    return ids;
}
} // namespace

void Studio::updateTranscription(const QString &clipId, const QString &state, const QString &message, int count) {
    transcriptionStates.insert(clipId, QVariantMap{{"state", state}, {"message", message}, {"captionCount", count}});
    emit transcriptionTasksChanged();
}

void Studio::finishTranscription(const QString &clipId, const QString &state, const QString &message, int count) {
    if (activeTranscriptionClip == clipId) activeTranscriptionClip.clear();
    updateTranscription(clipId, state, message, count);
    if (state == "failed") failure(message);
    else feedback(message);
}

void Studio::cancelCaptions(const QString &clipId) {
    if (clipId.isEmpty() || clipId != activeTranscriptionClip) return;
    auto *process = transcriptionProcess.data();
    transcriptionProcess.clear();
    if (process) {
        process->kill();
        if (process->state() == QProcess::NotRunning) process->deleteLater();
    }
    finishTranscription(clipId, "cancelled", "已取消本地字幕识别");
}

void Studio::launchTranscriptionProcess(const QString &projectId, const QString &clipId, const QString &program,
                                        const QStringList &arguments,
                                        std::function<void(const QString &, const QByteArray &)> completed) {
#ifdef Q_OS_WIN
    auto launchArgs = arguments;
    QString workDir;
    if (arguments.contains("-oj")) {
        const auto work = QFileInfo(arguments.value(arguments.indexOf("-of") + 1)).absoluteDir();
        launchArgs = WindowsWhisper::relativeArguments(arguments, work);
        workDir = work.path();
    }
#else
    const auto &launchArgs = arguments;
#endif
    auto *process = new QProcess(this);
#ifdef Q_OS_WIN
    if (!workDir.isEmpty()) process->setWorkingDirectory(workDir);
#endif
    transcriptionProcess = process;
    process->setStandardOutputFile(QProcess::nullDevice());
    auto stderrTail = std::make_shared<QByteArray>();
    const auto readErrors = [process, stderrTail] {
        stderrTail->append(process->readAllStandardError());
        if (stderrTail->size() > 8192) stderrTail->remove(0, stderrTail->size() - 8192);
    };
    connect(process, &QProcess::readyReadStandardError, this, readErrors);
    const auto done = [this, process, clipId, readErrors, stderrTail, completed = std::move(completed)](const QString &error) {
        process->deleteLater();
        if (transcriptionProcess != process) return;
        transcriptionProcess.clear();
        readErrors();
        try {
            completed(error, *stderrTail);
        } catch (const StoreError &storeError) {
            persisted = false;
            finishTranscription(clipId, "failed", "保存字幕失败 · " + QString::fromUtf8(storeError.what()));
        } catch (const std::exception &exception) {
            finishTranscription(clipId, "failed", QString::fromUtf8(exception.what()));
        }
    };
    connect(process, &QProcess::errorOccurred, this, [done](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) done(QStringLiteral("无法启动本地工具"));
    });
    connect(process, &QProcess::finished, this, [done](int code, QProcess::ExitStatus status) {
        done(code == 0 && status == QProcess::NormalExit ? QString() : QStringLiteral("本地工具处理失败"));
    });
    connect(this, &Studio::projectChanged, process, [this, process, projectId, clipId] {
        if (transcriptionProcess != process) return;
        if (scope() != projectId || !current["trashedAt"].toString().isEmpty() ||
            (clipId != timelineTask && indexOfId(current["clips"].toArray(), clipId) < 0)) cancelCaptions(clipId);
    });
    QTimer::singleShot(0, process, [this, process, program, launchArgs] {
        if (transcriptionProcess == process) process->start(program, launchArgs);
    });
}

struct Studio::CaptionRun {
    struct Input { QString id; QJsonObject source; QFileInfo file; qint64 size; QDateTime modified; };
    QString key, project, ffmpeg, whisper, model;
    QList<Input> inputs;
    QJsonArray parts;
    int next = 0, cueCount = 0;
    bool wholeTimeline = false;
};

void Studio::generateCaptions(const QString &clipId) {
    if (!clipId.isEmpty() && clipId != timelineTask) startCaptions(clipId, false);
}

void Studio::generateTimelineCaptions() {
    startCaptions(timelineTask, true);
}

void Studio::startCaptions(const QString &key, bool wholeTimeline) {
    if (!activeTranscriptionClip.isEmpty()) {
        if (activeTranscriptionClip != key) feedback("已有字幕识别任务正在进行");
        return;
    }
    try {
        guardManual();
        auto run = std::make_shared<CaptionRun>();
        run->key = key;
        run->project = scope();
        run->wholeTimeline = wholeTimeline;
        const auto doc = db.get("documents", run->project);
        const auto ids = wholeTimeline ? captionSources(doc) : QStringList{key};
        require(!ids.isEmpty(), "当前时间线没有需要识别的原声或口播片段");
        for (const auto &id : ids) {
            const auto source = Edit::transcriptionSource(doc, id);
            const QFileInfo file(source["path"].toString());
            require(file.isAbsolute() && file.isFile() && file.isReadable(), "原始素材已失效，请先重新链接：" + file.fileName());
            run->inputs.append({id, source, file, file.size(), file.lastModified()});
        }
        run->ffmpeg = AudioTiming::executable("ffmpeg");
        run->whisper = qEnvironmentVariable("ANT_WHISPER_CLI");
        if (run->whisper.isEmpty()) run->whisper = AudioTiming::executable("whisper-cli");
        run->model = AudioTiming::whisperModel();
        require(QFileInfo(run->whisper).isAbsolute() && QFileInfo(run->whisper).isExecutable(),
                "缺少本地识别工具 whisper-cli，请安装后重试");
        require(QFileInfo(run->model).isAbsolute() && QFileInfo(run->model).isReadable(),
                "缺少 whisper.cpp 本地识别模型 ggml-tiny.bin");
        require(!run->ffmpeg.isEmpty(), "缺少本地音频工具 FFmpeg");
        activeTranscriptionClip = key;
        recognizeNextCaptionClip(run);
        if (activeTranscriptionClip == key) feedback("正在本地生成字幕…");
    } catch (const std::exception &error) {
        finishTranscription(key, "failed", QString::fromUtf8(error.what()));
    }
}

void Studio::recognizeNextCaptionClip(const std::shared_ptr<CaptionRun> &run) {
    if (activeTranscriptionClip != run->key) return;
    if (run->next == run->inputs.size()) {
        require(scope() == run->project, "草稿已切换，请重新生成字幕");
        guardManual();
        const auto doc = db.get("documents", run->project);
        QStringList ids;
        for (const auto &input : run->inputs) {
            ids << input.id;
            const QFileInfo latest(input.file.absoluteFilePath());
            require(latest.isFile() && latest.size() == input.size && latest.lastModified() == input.modified,
                    "原始素材已变化，请重新生成字幕");
            require(Edit::transcriptionSource(doc, input.id) == input.source, "片段的源区间已变化，请重新生成字幕");
        }
        if (run->wholeTimeline)
            require(captionSources(doc) == ids, "时间线的声音片段已变化，请重新生成字幕");
        require(!run->parts.isEmpty(), "片段内没有识别到语音");
        bool changed;
        if (run->wholeTimeline)
            changed = edit(run->project, "transcribeTimelineCaptions", {{"parts", run->parts}});
        else
            changed = edit(run->project, "transcribeCaptions", run->parts.first().toObject());
        const auto message = changed ? QStringLiteral("已生成本地字幕") : QStringLiteral("已保留手动编辑的字幕");
        finishTranscription(run->key, "succeeded", message, run->cueCount);
        return;
    }
    const auto &input = run->inputs.at(run->next++);
    const auto temp = std::make_shared<QTemporaryDir>(QDir::temp().filePath("AntCut-Transcription-XXXXXX"));
    require(temp->isValid(), "无法创建本地识别临时目录");
    const auto wave = temp->filePath("speech.wav"), result = temp->filePath("captions");
    const auto length = input.source["sourceDurationMs"].toInteger();
    const auto filter = QStringLiteral("aresample=16000:ochl=mono:async=1:first_pts=0,atrim=duration=%1,volumedetect").arg(seconds(length));
    const auto index = input.source["audioStream"].toInt(-1);
    const auto path = input.file.absoluteFilePath();
    const auto ordinal = index >= 0 ? index : MediaEngine::probe(path)["audioStream"].toInt(0);
    const QStringList extract{"-nostdin", "-hide_banner", "-nostats", "-v", "info", "-protocol_whitelist", "file",
                              "-ss", seconds(input.source["inMs"].toInteger()), "-i", "file:" + path,
                              "-map", "0:a:" + QString::number(qMax(0, ordinal)), "-af", filter, "-t", seconds(length),
                              "-ac", "1", "-ar", "16000", "-c:a", "pcm_s16le", "-f", "wav", wave};
    const auto progress = run->wholeTimeline ? QString("%1/%2 · ").arg(run->next).arg(run->inputs.size()) : QString();
    launchTranscriptionProcess(run->project, run->key, run->ffmpeg, extract,
        [this, run, temp, wave, result, length, progress, source=input.source, id=input.id](const QString &error, const QByteArray &logs) {
            if (!error.isEmpty()) {
                require(!logs.contains("matches no streams"), "片段没有音轨");
                require(false, "无法提取片段原声，请检查原始素材");
            }
            static const QRegularExpression stats(QStringLiteral(
                    R"(\[Parsed_volumedetect_[^\r\n]+\] n_samples:\s*([1-9][0-9]*)\b[\s\S]*?\[Parsed_volumedetect_[^\r\n]+\] max_volume:\s*(-?[0-9.]+) dB)"));
            const auto level = stats.match(QString::fromUtf8(logs));
            require(level.hasMatch(), "无法读取片段音量");
            if (level.captured(2).toDouble() <= -55 || !QFileInfo(wave).size()) {
                require(run->wholeTimeline, "片段没有可用的原声");
                recognizeNextCaptionClip(run);
                return;
            }
            const auto actualLength = qMin(length, (level.captured(1).toLongLong() + 15) / 16);
            const auto threads = QString::number(qBound(1, QThread::idealThreadCount() / 2, 4));
            const QStringList recognize{"-m", run->model, "-f", wave, "-l", "auto", "-oj", "-of", result,
                                        "-t", threads, "-ng", "-sns", "-ml", "42", "-sow"};
            launchTranscriptionProcess(run->project, run->key, run->whisper, recognize,
                [this, run, temp, result, actualLength, source, id](const QString &asrError, const QByteArray &) {
                    require(asrError.isEmpty(), "本地字幕识别失败，请检查 whisper-cli 和模型");
                    const auto cues = readCaptionCues(result + ".json", actualLength);
                    if (!cues.isEmpty()) {
                        run->parts.append(QJsonObject{{"clipId", id}, {"source", source}, {"cues", cues}});
                        run->cueCount += int(cues.size());
                    }
                    recognizeNextCaptionClip(run);
                });
            updateTranscription(run->key, "running", progress + "正在本地识别语音…");
        });
    updateTranscription(run->key, "running", progress + "正在提取片段原声…");
}
