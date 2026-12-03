#include "studio.h"
#include "common.h"
#include "core/edits.h"

#include <QCoreApplication>
#include <QFile>
#include <QStandardPaths>
#include <QTimer>
#include <algorithm>

namespace {
QString speechExecutable(const QString &name) {
    const auto dir = QDir(QCoreApplication::applicationDirPath());
    QStringList paths{dir.filePath("../Helpers"), dir.filePath("Helpers"), dir.absolutePath()};
#ifdef Q_OS_MACOS
    paths += {QDir::home().filePath(".local/bin"), "/opt/homebrew/bin", "/usr/local/bin", "/usr/bin"};
#endif
    auto found = QStandardPaths::findExecutable(name, paths);
    return found.isEmpty() ? QStandardPaths::findExecutable(name) : found;
}

QString speechModel() {
    const auto configured = qEnvironmentVariable("ANT_WHISPER_MODEL");
    if (!configured.isEmpty()) return configured;
    const auto data = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
    const QDir bin(QCoreApplication::applicationDirPath());
    for (const auto &path : {data + "/whisper.cpp/models/ggml-tiny.bin",
                             bin.filePath("../Resources/models/ggml-tiny.bin"),
                             bin.filePath("models/ggml-tiny.bin")}) {
        if (QFileInfo(path).isFile()) return path;
    }
    return {};
}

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
    require(!cues.isEmpty(), "片段内没有识别到语音");
    return cues;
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
    auto *process = new QProcess(this);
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
            indexOfId(current["clips"].toArray(), clipId) < 0) cancelCaptions(clipId);
    });
    QTimer::singleShot(0, process, [this, process, program, arguments] {
        if (transcriptionProcess == process) process->start(program, arguments);
    });
}

void Studio::generateCaptions(const QString &clipId) {
    if (!activeTranscriptionClip.isEmpty()) {
        if (activeTranscriptionClip != clipId) failure("另一片段正在本地识别字幕");
        return;
    }
    try {
        guardManual();
        const auto projectId = scope();
        const auto source = Edit::transcriptionSource(db.get("documents", projectId), clipId);
        const QFileInfo input(source["path"].toString());
        require(input.isAbsolute() && input.isFile() && input.isReadable(), "原始素材已失效，请先重新链接");
        const auto sourceSize = input.size();
        const auto sourceModified = input.lastModified();
        const auto ffmpeg = speechExecutable("ffmpeg");
        const auto configured = qEnvironmentVariable("ANT_WHISPER_CLI");
        const auto whisper = configured.isEmpty() ? speechExecutable("whisper-cli") : configured;
        const QFileInfo model(speechModel());
        require(QFileInfo(whisper).isAbsolute() && QFileInfo(whisper).isExecutable(),
                "缺少本地识别工具 whisper-cli，请安装后重试");
        require(model.isAbsolute() && model.isFile() && model.isReadable(),
                "缺少 whisper.cpp 本地识别模型 ggml-tiny.bin");
        require(!ffmpeg.isEmpty(), "缺少本地音频工具 FFmpeg");
        const auto temp = std::make_shared<QTemporaryDir>(QDir::temp().filePath("AntCut-Transcription-XXXXXX"));
        require(temp->isValid(), "无法创建本地识别临时目录");
        const auto wave = temp->filePath("speech.wav");
        const auto result = temp->filePath("captions");
        const auto length = source["sourceDurationMs"].toInteger();
        // Keep the audio's leading offset, even when its first packet starts after the video.
        const auto filter = QStringLiteral("aresample=16000:ochl=mono:async=1:first_pts=0,atrim=duration=%1,volumedetect")
                                .arg(seconds(length));
        const auto extract = QStringList{"-nostdin", "-hide_banner", "-nostats", "-v", "info",
                                         "-protocol_whitelist", "file", "-ss", seconds(source["inMs"].toInteger()),
                                         "-i", "file:" + input.absoluteFilePath(), "-map", "0:a:0", "-af", filter,
                                         "-t", seconds(length), "-ac", "1", "-ar", "16000", "-c:a", "pcm_s16le",
                                         "-f", "wav", wave};
        activeTranscriptionClip = clipId;
        launchTranscriptionProcess(projectId, clipId, ffmpeg, extract,
            [this, projectId, clipId, input, source, sourceSize, sourceModified, whisper, model, wave, result, temp, length]
            (const QString &error, const QByteArray &logs) {
                if (!error.isEmpty()) {
                    require(!logs.contains("matches no streams"), "片段没有音轨");
                    require(false, "无法提取片段原声，请检查原始素材");
                }
                static const QRegularExpression stats(QStringLiteral(
                    R"(\[Parsed_volumedetect_[^\r\n]+\] n_samples:\s*([1-9][0-9]*)\b[\s\S]*?\[Parsed_volumedetect_[^\r\n]+\] max_volume:\s*(-?[0-9.]+) dB)"));
                const auto level = stats.match(QString::fromUtf8(logs));
                require(level.hasMatch() && level.captured(2).toDouble() > -55 && QFileInfo(wave).size() > 0,
                        "片段没有可用的原声");
                const auto actualLength = qMin(length, (level.captured(1).toLongLong() + 15) / 16);
                require(actualLength > 0, "片段没有可用的原声");
                const auto threads = QString::number(qBound(1, QThread::idealThreadCount() / 2, 4));
                const auto recognize = QStringList{"-m", model.absoluteFilePath(), "-f", wave, "-l", "auto", "-oj",
                                                   "-of", result, "-t", threads, "-ng", "-sns", "-ml", "42", "-sow"};
                launchTranscriptionProcess(projectId, clipId, whisper, recognize,
                    [this, projectId, clipId, input, source, sourceSize, sourceModified, result, temp, actualLength]
                    (const QString &asrError, const QByteArray &) {
                        require(asrError.isEmpty(), "本地字幕识别失败，请检查 whisper-cli 和模型");
                        const auto cues = readCaptionCues(result + ".json", actualLength);
                        require(scope() == projectId, "草稿已切换，请重新生成字幕");
                        guardManual();
                        const QFileInfo latest(input.absoluteFilePath());
                        require(latest.isFile() && latest.size() == sourceSize && latest.lastModified() == sourceModified,
                                "原始素材已变化，请重新生成字幕");
                        const bool changed = edit(projectId, "transcribeCaptions", {{"clipId", clipId}, {"source", source}, {"cues", cues}});
                        finishTranscription(clipId, "succeeded", changed ? "已生成本地字幕" : "已保留手动编辑的字幕",
                                            int(cues.size()));
                    });
                updateTranscription(clipId, "running", "正在本地识别语音…");
            });
        updateTranscription(clipId, "running", "正在提取片段原声…");
        if (activeTranscriptionClip == clipId) feedback("正在本地生成字幕…");
    } catch (const std::exception &exception) {
        finishTranscription(clipId, "failed", QString::fromUtf8(exception.what()));
    }
}
