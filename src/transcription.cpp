#include "studio.h"
#include "common.h"
#include "core/analysisinput.h"
#include "core/diagnostics.h"
#include "core/edits.h"
#include "media/audiotiming.h"
#include "media/captiontiming.h"
#include "media/mediaengine.h"

#ifdef Q_OS_WIN
#include "media/windowswhisper.h"
#endif

#include <QCoreApplication>
#include <QFile>
#include <QFutureWatcher>
#include <QtConcurrent/QtConcurrentRun>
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

QString normalizedSpeech(QString text) {
    static const QRegularExpression separators(QStringLiteral(R"([\p{P}\p{Z}\s]+)"));
    return text.toCaseFolded().remove(separators);
}

QJsonArray speechReviewRows(const QJsonArray &cues, const QJsonObject &source) {
    const auto sourceIn = source["inMs"].toInteger();
    const double scale = double(source["durationMs"].toInteger()) / source["sourceDurationMs"].toInteger();
    static const QRegularExpression filler(QStringLiteral(R"(^(?:嗯|呃|额|啊|唔|uh|um|erm|hmm){1,4}$)"));
    QJsonArray rows;
    const auto add = [&](qint64 from, qint64 to, const QString &text, const QString &kind) {
        if (from >= to) return;
        rows.append(QJsonObject{{"fromMs", from}, {"toMs", to}, {"sourceInMs", sourceIn + from}, {"sourceOutMs", sourceIn + to},
            {"playInMs", qRound64(from * scale)}, {"playOutMs", qRound64(to * scale)}, {"text", text}, {"kind", kind}});
    };
    qint64 last = 0;
    for (qsizetype i = 0; i < cues.size(); ++i) {
        const auto cue = cues.at(i).toObject();
        const auto from = qMax(last, cue["fromMs"].toInteger()), to = cue["toMs"].toInteger();
        if (to <= from) continue;
        if (from - last >= 850 && i > 0) add(last + 120, from - 120, {}, "pause");
        const auto text = cue["text"].toString();
        const auto normalized = normalizedSpeech(text);
        QString kind = "speech";
        if (filler.match(normalized).hasMatch()) kind = "filler";
        else if (i + 1 < cues.size() && normalized.size() >= 3) {
            const auto next = cues.at(i + 1).toObject();
            if (next["fromMs"].toInteger() - to <= 1500 && normalized == normalizedSpeech(next["text"].toString()))
                kind = "repeat";
        }
        add(from, to, text, kind);
        last = to;
    }
    return rows;
}
} // namespace

void Studio::updateTranscription(const QString &clipId, const QString &state, const QString &message, int count) {
    if (speechReviewRunning(clipId)) {
        speechReviewData["message"] = message;
        emit speechReviewChanged();
        return;
    }
    transcriptionStates.insert(clipId, QVariantMap{{"state", state}, {"message", message}, {"captionCount", count}});
    emit transcriptionTasksChanged();
}

void Studio::finishTranscription(const QString &clipId, const QString &state, const QString &message, int count) {
    const bool review = speechReviewRunning(clipId);
    if (activeTranscriptionClip == clipId) activeTranscriptionClip.clear();
    if (review) {
        speechReviewData["state"] = state;
        speechReviewData["message"] = state == "cancelled" ? QStringLiteral("已取消口播识别") : message;
        Diagnostics::record("speech.review_finished", {{"projectId", Diagnostics::id(speechReviewProject)},
            {"clipId", Diagnostics::id(clipId)}, {"status", state}, {"cueCount", count},
            {"reason", state == "failed" ? Diagnostics::errorCode(message) : QString()}},
            state == "failed" ? Diagnostics::Level::Warning : Diagnostics::Level::Info);
        emit speechReviewChanged();
    } else updateTranscription(clipId, state, message, count);
    if (state == "failed") failure(message);
    else if (!review) feedback(message);
}

void Studio::cancelCaptions(const QString &clipId) {
    if (clipId.isEmpty() || clipId != activeTranscriptionClip) return;
    auto *process = transcriptionProcess.data();
    transcriptionProcess.clear();
    if (auto *worker = transcriptionPostprocess.data()) {
        transcriptionPostprocess.clear();
        worker->cancel();
    }
    if (process) {
        process->kill();
#ifdef Q_OS_MAC
        if (!process->running()) process->deleteLater();
#else
        if (process->state() == QProcess::NotRunning) process->deleteLater();
#endif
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
    // macOS can lose Qt's process-wide SIGCHLD handler after other media work.
    // Use the same PID-based completion and cancellation as the assistant.
    auto *process = new AssistantProcess(this);
#ifndef Q_OS_MAC
    if (!workDir.isEmpty()) process->setWorkingDirectory(workDir);
    process->setStandardOutputFile(QProcess::nullDevice());
#endif
    transcriptionProcess = process;
    auto stderrTail = std::make_shared<QByteArray>();
    const auto readErrors = [process, stderrTail] {
        stderrTail->append(process->readAllStandardError());
        if (stderrTail->size() > 8192) stderrTail->remove(0, stderrTail->size() - 8192);
    };
    connect(process, &AssistantProcess::readyReadStandardError, this, readErrors);
    const auto done = [this, process, clipId, readErrors, stderrTail, completed = std::move(completed)](const QString &error) {
        process->deleteLater();
        if (transcriptionProcess != process) return;
        transcriptionProcess.clear();
        Diagnostics::record("caption.tool", {{"result", error.isEmpty() ? "completed" : "failed"},
            {"reason", error.isEmpty() ? QString() : Diagnostics::errorCode(error)}});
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
#ifdef Q_OS_MAC
    connect(process, &AssistantProcess::failedToStart, this, [done](const QString &) {
        done(QStringLiteral("无法启动本地工具"));
    });
#else
    connect(process, &QProcess::errorOccurred, this, [done](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) done(QStringLiteral("无法启动本地工具"));
    });
#endif
    connect(process, &AssistantProcess::finished, this, [done](int code, QProcess::ExitStatus status) {
        done(code == 0 && status == QProcess::NormalExit ? QString() : QStringLiteral("本地工具处理失败"));
    });
    connect(this, &Studio::projectChanged, process, [this, process, projectId, clipId] {
        if (transcriptionProcess != process) return;
        if (scope() != projectId || !current["trashedAt"].toString().isEmpty() ||
            (clipId != timelineTask && indexOfId(current["clips"].toArray(), clipId) < 0)) cancelCaptions(clipId);
    });
    QTimer::singleShot(0, process, [this, process, program, launchArgs] {
        if (transcriptionProcess != process) return;
#ifdef Q_OS_MAC
        process->start(program, QProcessEnvironment::systemEnvironment(), {}, launchArgs);
#else
        process->start(program, launchArgs);
#endif
    });
}

struct Studio::CaptionRun {
    struct Input { QString id; QJsonObject source; QFileInfo file; QString signature; };
    QString key, project, ffmpeg, whisper, model;
    QList<Input> inputs;
    QJsonArray parts;
    int next = 0, cueCount = 0, unresolvedLong = 0;
    bool wholeTimeline = false, review = false;
};

void Studio::generateCaptions(const QString &clipId) {
    if (!clipId.isEmpty() && clipId != timelineTask) startCaptions(clipId, false);
}

void Studio::generateTimelineCaptions() {
    startCaptions(timelineTask, true);
}

bool Studio::speechReviewRunning(const QString &clipId) const {
    return speechReviewData.value("state") == "running" && speechReviewData.value("clipId").toString() == clipId;
}

void Studio::prepareSpeechReview(const QString &clipId) {
    if (!activeTranscriptionClip.isEmpty()) {
        failure("已有本地识别任务正在进行");
        return;
    }
    clearSpeechReview();
    speechReviewProject = scope();
    speechReviewData = {{"state", "running"}, {"clipId", clipId}};
    emit speechReviewChanged();
    Diagnostics::record("speech.review_started", {{"projectId", Diagnostics::id(speechReviewProject)}, {"clipId", Diagnostics::id(clipId)}});
    startCaptions(clipId, false, true);
}

void Studio::clearSpeechReview() {
    const auto clip = speechReviewData.value("clipId").toString();
    if (speechReviewRunning(clip)) cancelCaptions(clip);
    speechReviewData = {};
    speechReviewSource = {};
    speechReviewProject.clear();
    speechReviewSignature.clear();
    emit speechReviewChanged();
}

QJsonObject Studio::checkedSpeechReview() const {
    require(speechReviewData.value("state") == "succeeded" && scope() == speechReviewProject, "请在当前草稿先生成口播文稿");
    const auto doc = db.get("documents", speechReviewProject);
    const auto clip = speechReviewData.value("clipId").toString();
    require(Edit::transcriptionSource(doc, clip) == speechReviewSource &&
            analysisFileSignature(speechReviewSource.value("path").toString()) == speechReviewSignature,
            "口播片段或原片已变化，请重新识别");
    return doc;
}

bool Studio::loadSpeechReviewPreview(QObject *engine) {
    bool loaded = false;
    safe([&] {
        const auto preview = qobject_cast<MediaEngine *>(engine);
        require(preview && preview != media, "口播预览播放器不可用");
        auto doc = checkedSpeechReview();
        const auto clips = doc.value("clips").toArray();
        const auto clipId = speechReviewData.value("clipId").toString();
        auto clip = clips.at(indexOfId(clips, clipId)).toObject();
        clip["startMs"] = 0;
        clip.remove("transition");
        const auto assets = doc.value("assets").toArray();
        const auto assetId = speechReviewSource.value("assetId").toString();
        doc["clips"] = QJsonArray{clip};
        doc["assets"] = QJsonArray{assets.at(indexOfId(assets, assetId))};
        preview->setTimeline(doc);
        loaded = true;
    });
    return loaded;
}

bool Studio::applySpeechReview(const QVariantList &selectedRows) {
    bool saved = false;
    safe([&] {
        guardManual();
        checkedSpeechReview();
        const auto rows = speechReviewData.value("rows").toArray();
        QSet<int> chosen;
        for (const auto &row : selectedRows) {
            bool ok = false;
            const int index = row.toInt(&ok);
            require(ok && index >= 0 && index < rows.size(), "选中的口播区间已失效");
            chosen.insert(index);
        }
        require(!chosen.isEmpty(), "请勾选要剪去的区间");
        QJsonArray ranges;
        for (int i = 0; i < rows.size(); ++i) {
            if (!chosen.contains(i)) continue;
            const auto row = rows.at(i).toObject();
            const auto from = row["fromMs"].toInteger(), to = row["toMs"].toInteger();
            if (!ranges.isEmpty() && ranges.last().toObject()["toMs"].toInteger() >= from) {
                auto previous = ranges.last().toObject();
                previous["toMs"] = to;
                ranges[ranges.size() - 1] = previous;
            } else ranges.append(QJsonObject{{"fromMs", from}, {"toMs", to}});
        }
        const auto clipId = speechReviewData.value("clipId").toString();
        saved = edit(speechReviewProject, "cleanSpeechRanges", {{"clipId", clipId}, {"source", speechReviewSource}, {"ranges", ranges}});
        if (saved) {
            Diagnostics::record("speech.review_applied", {{"projectId", Diagnostics::id(speechReviewProject)},
                {"clipId", Diagnostics::id(clipId)}, {"removedRangeCount", ranges.size()}});
            clearSpeechReview();
        }
    });
    return saved;
}

void Studio::startCaptions(const QString &key, bool wholeTimeline, bool review) {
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
        run->review = review;
        const auto doc = db.get("documents", run->project);
        const auto ids = wholeTimeline ? captionSources(doc) : QStringList{key};
        require(!ids.isEmpty(), "当前时间线没有需要识别的原声或口播片段");
        for (const auto &id : ids) {
            const auto source = Edit::transcriptionSource(doc, id);
            if (review) {
                const auto clips = doc["clips"].toArray();
                const auto clip = clips.at(indexOfId(clips, id)).toObject();
                require(clip["track"] != "video" || clip["videoLane"].toString().isEmpty(), "请选择主轨口播或独立口播音频");
                require(clip["pairId"].toString().isEmpty(), "字幕配音可通过修改文案后重新朗读");
            }
            const QFileInfo file(source["path"].toString());
            require(file.isAbsolute() && file.isFile() && file.isReadable(), "原始素材已失效，请先重新链接：" + file.fileName());
            run->inputs.append({id, source, file, analysisFileSignature(file.absoluteFilePath())});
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
        if (activeTranscriptionClip == key && !review) feedback("正在本地生成字幕…");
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
            require(!input.signature.isEmpty() && analysisFileSignature(input.file.absoluteFilePath()) == input.signature,
                    "原始素材已变化，请重新识别");
            require(Edit::transcriptionSource(doc, input.id) == input.source, "片段的源区间已变化，请重新生成字幕");
        }
        if (run->wholeTimeline)
            require(captionSources(doc) == ids, "时间线的声音片段已变化，请重新生成字幕");
        require(!run->parts.isEmpty(), "片段内没有识别到语音");
        if (run->review) {
            const auto input = run->inputs.first();
            const auto cues = run->parts.first().toObject()["cues"].toArray();
            const auto rows = speechReviewRows(cues, input.source);
            require(!rows.isEmpty(), "片段内没有可剪辑的语音区间");
            speechReviewSource = input.source;
            speechReviewSignature = input.signature;
            speechReviewData["rows"] = rows;
            speechReviewData["track"] = input.source["track"];
            QJsonArray evidence;
            for (const auto &item : rows) {
                const auto row = item.toObject();
                if (row["kind"] != "pause") evidence.append(QJsonObject{{"startMs", row["sourceInMs"]},
                    {"endMs", row["sourceOutMs"]}, {"text", row["text"]}});
            }
            try {
                db.put("speechEvidence/" + run->project, input.id,
                       {{"assetId", input.source["assetId"]}, {"signature", input.signature}, {"segments", evidence}});
            } catch (const StoreError &) {
                Diagnostics::record("speech.search_evidence_failed", {{"reason", "store_error"}}, Diagnostics::Level::Warning);
            }
            finishTranscription(run->key, "succeeded", "勾选要剪去的区间，可先试听", run->cueCount);
            return;
        }
        bool changed;
        if (run->wholeTimeline)
            changed = edit(run->project, "transcribeTimelineCaptions", {{"parts", run->parts}});
        else
            changed = edit(run->project, "transcribeCaptions", run->parts.first().toObject());
        const auto message = changed
            ? (run->unresolvedLong ? QStringLiteral("已生成字幕，请核对分段") : QStringLiteral("已生成本地字幕"))
            : QStringLiteral("已保留手动编辑的字幕");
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
            const auto applyCues = [this, run, source, id](const QJsonArray &cues, int unresolved = 0) {
                if (!cues.isEmpty()) {
                    run->parts.append(QJsonObject{{"clipId", id}, {"source", source}, {"cues", cues}});
                    run->cueCount += int(cues.size());
                    run->unresolvedLong += unresolved;
                }
                recognizeNextCaptionClip(run);
            };
            const auto minimalDone = [temp, result, actualLength, applyCues, run](const QString &asrError, const QByteArray &) {
                require(asrError.isEmpty(), "本地字幕识别失败，请检查 whisper-cli 和模型");
                // Keep original speech-review boundaries for its destructive cut proposals.
                const auto cues = readCaptionCues(result + ".json", actualLength);
                applyCues(cues, run->review ? 0 : CaptionTiming::reviewCount(cues));
            };
            const auto minimal = [this, run, recognize, result, minimalDone] {
                QFile::remove(result + ".json");
                launchTranscriptionProcess(run->project, run->key, run->whisper, recognize, minimalDone);
            };
            // Full token metadata is optional and doesn't change the decoding parameters.
            // Keep the established path for very long intervals and speech-review cuts.
            if (run->review || actualLength > 30 * 60 * 1000) minimal();
            else {
                auto richArgs = recognize;
                richArgs << "-ojf";
                launchTranscriptionProcess(run->project, run->key, run->whisper, richArgs,
                    [this, run, temp, wave, result, actualLength, progress, applyCues, minimal](const QString &error, const QByteArray &logs) {
                        if (!error.isEmpty()) {
                            const auto lower = logs.toLower();
                            if (lower.contains("-ojf") && (lower.contains("unknown") || lower.contains("unrecognized") ||
                                                         lower.contains("invalid option") || lower.contains("invalid argument") ||
                                                         lower.contains("unsupported"))) {
                                minimal();
                                return;
                            }
                            require(false, "本地字幕识别失败，请检查 whisper-cli 和模型");
                        }
                        auto *worker = new QFutureWatcher<CaptionTiming::Result>(this);
                        transcriptionPostprocess = worker;
                        // A separate task identity rejects late results after cancel + same-clip retry.
                        // The temporary WAV lives until the worker completes, even if Studio closes.
                        connect(worker, &QFutureWatcher<CaptionTiming::Result>::finished, this,
                            [this, run, worker, applyCues, minimal] {
                                worker->deleteLater();
                                if (transcriptionPostprocess != worker) return;
                                transcriptionPostprocess.clear();
                                if (activeTranscriptionClip != run->key) return;
                                try {
                                    const auto decoded = worker->result();
                                    if (!decoded.error.isEmpty()) { minimal(); return; }
                                    applyCues(decoded.cues, decoded.unresolvedLong);
                                } catch (const StoreError &storeError) {
                                    persisted = false;
                                    finishTranscription(run->key, "failed", "保存字幕失败 · " + QString::fromUtf8(storeError.what()));
                                } catch (const std::exception &e) {
                                    finishTranscription(run->key, "failed", QString::fromUtf8(e.what()));
                                }
                            });
                        connect(this, &Studio::projectChanged, worker, [this, worker, run] {
                            if (transcriptionPostprocess != worker) return;
                            if (scope() != run->project || !current["trashedAt"].toString().isEmpty() ||
                                (run->key != timelineTask && indexOfId(current["clips"].toArray(), run->key) < 0))
                                cancelCaptions(run->key);
                        });
                        worker->setFuture(QtConcurrent::run([temp, wave, result, actualLength](QPromise<CaptionTiming::Result> &promise) {
                            const auto decoded = CaptionTiming::read(result + ".json", wave, actualLength,
                                [&promise] { return promise.isCanceled(); });
                            if (!promise.isCanceled()) promise.addResult(decoded);
                        }));
                        updateTranscription(run->key, "running", progress + "正在整理字幕…");
                    });
            }
            updateTranscription(run->key, "running", progress + "正在本地识别语音…");
        });
    updateTranscription(run->key, "running", progress + "正在提取片段原声…");
}
