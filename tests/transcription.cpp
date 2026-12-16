#include "common.h"
#include "core/edits.h"
#include "core/diagnostics.h"
#include "media/audiotiming.h"
#include "media/mediaengine.h"
#include "studio.h"

#include <QDataStream>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QGuiApplication>
#include <QStandardPaths>
#include <QTimer>
#include <cstdio>
#ifdef Q_OS_MAC
#include <csignal>
#include <QScopeGuard>
#endif

namespace {
void writeTestAudio(const QString &path, bool silent = false) {
    QFile source(path);
    require(source.open(QIODevice::WriteOnly), "无法创建测试音频");
    QDataStream data(&source);
    data.setByteOrder(QDataStream::LittleEndian);
    constexpr quint32 bytes = 4 * 16000 * 2;
    data.writeRawData("RIFF", 4);
    data << quint32(36 + bytes);
    data.writeRawData("WAVEfmt ", 8);
    data << quint32(16) << quint16(1) << quint16(1) << quint32(16000) << quint32(32000)
         << quint16(2) << quint16(16);
    data.writeRawData("data", 4);
    data << bytes;
    for (int sample = 0; sample < 4 * 16000; ++sample) {
        const int value = sample < 12000 ? 1000 : sample < 44000 ? 6000 : 18000;
        data << qint16(silent ? 0 : sample % 2 == 0 ? value : -value);
    }
}

// Whisper runs in a child process. Keep actual FFmpeg extraction and Studio/Store edits on the test path.
int recognitionFixture(const QStringList &args, const QString &mode) {
    const bool shortSource = mode == "short-source" || mode == "short-mixed";
    if (shortSource && args.value(1).startsWith("--segmentation.")) {
        std::puts("0.030 -- 1.220 speaker_0");
        if (mode == "short-mixed") std::puts("0.100 -- 1.170 speaker_1");
        return 0;
    }
    const auto inputIndex = args.indexOf("-f");
    const auto outputIndex = args.indexOf("-of");
    if (inputIndex < 0 || outputIndex < 0 || !args.contains("-oj")) return 2;
    QFile wave(args.value(inputIndex + 1));
    if (!wave.open(QIODevice::ReadOnly)) return 3;
    const auto content = wave.readAll();
    const auto offset = content.indexOf("data");
    if (offset < 0 || content.size() != offset + 8 + (shortSource ? 39040 : 64000) ||
        content.mid(offset + 8, 4).toHex() != "701790e8" ||
        content.right(4).toHex() != "701790e8") return 4;
    if (mode == "failure") return 5;
    if (mode == "legacy-json" && args.contains("-ojf")) {
        std::fputs("error: unknown option -ojf\n", stderr);
        return 5;
    }
    if (mode == "cancel") {
        QFile handshake(qEnvironmentVariable("ANT_TRANSCRIPTION_TEST_HANDSHAKE"));
        if (!handshake.open(QIODevice::WriteOnly)) return 7;
        handshake.close();
        QThread::msleep(3000);
    }
    QThread::msleep(140);
    QFile output(args.value(outputIndex + 1) + ".json");
    if (!output.open(QIODevice::WriteOnly)) return 6;
    if (mode == "invalid-rich" && args.contains("-ojf")) {
        output.write(R"({"transcription":[)");
    } else if (mode == "silence") {
        output.write(R"({"transcription":[]})");
    } else if (mode == "malformed") {
        output.write(R"({"transcription":[{"offsets":{"from":"0","to":500},"text":"错误"}]})");
    } else if (mode == "review") {
        output.write(R"({"transcription":[{"offsets":{"from":50,"to":300},"text":"我要出发。"},{"offsets":{"from":330,"to":570},"text":"我要出发"},{"offsets":{"from":1450,"to":1630},"text":"嗯。"},{"offsets":{"from":1720,"to":1980},"text":"最后再说。"}]})");
    } else if (shortSource) {
        output.write(R"({"transcription":[{"offsets":{"from":0,"to":1200},"text":"等一会吧"}]})");
    } else if (mode == "source") {
        output.write(R"({"transcription":[{"offsets":{"from":0,"to":500},"text":" 开头 ","tokens":[{"text":")");
        output.write("\xe4", 1);
        output.write(R"(","p":0.9}]},{"offsets":{"from":500,"to":800},"text":"[音乐]"},{"offsets":{"from":1000,"to":2400},"text":" 结尾 "}]})");
    } else {
        output.write(R"({"transcription":[{"offsets":{"from":0,"to":500},"text":" 开头 "},{"offsets":{"from":500,"to":800},"text":"[音乐]"},{"offsets":{"from":1000,"to":2400},"text":" 结尾 "}]})");
    }
    return 0;
}

QVariantMap clipById(const Studio &studio, const QString &id) {
    for (const auto &item : studio.project().value("clips").toList())
        if (item.toMap().value("id") == id) return item.toMap();
    return {};
}

QVariantList recognized(const Studio &studio, const QString &source) {
    QVariantList result;
    for (const auto &item : studio.project().value("clips").toList())
        if (item.toMap().value("transcribedFrom") == source) result.append(item);
    return result;
}

void pumpEvents() {
    QEventLoop events;
    QTimer::singleShot(10, &events, &QEventLoop::quit);
    events.exec();
}

QVariantMap waitForTask(Studio &studio, const QString &id, const QString &expected, int timeout = 5000) {
    QElapsedTimer elapsed;
    elapsed.start();
    for (;;) {
        const auto task = studio.property("transcriptionTasks").toMap().value(id).toMap();
        const auto state = task.value("state").toString();
        if (state == expected) return task;
        require(state.isEmpty() || state == "running", "意外识别结果：" + task.value("message").toString());
        require(elapsed.elapsed() < timeout, "等待识别超时：" + expected);
        pumpEvents();
    }
}

void invoke(Studio &studio, const char *method, const QString &id) {
    require(QMetaObject::invokeMethod(&studio, method, Q_ARG(QString, id)),
            "时间线识别入口不可用：" + QString::fromUtf8(method));
}

void checkRealRecognition(const QString &path) {
    QTemporaryDir workspace;
    require(workspace.isValid(), "无法创建本地识别测试草稿");
    MediaEngine media;
    Studio studio(workspace.path(), &media);
    studio.newProject("本机字幕识别验证");
    studio.importUrls({QUrl::fromLocalFile(path)});
    QElapsedTimer elapsed;
    elapsed.start();
    QVariantList clips;
    while ((clips = studio.project().value("clips").toList()).isEmpty()) {
        require(elapsed.elapsed() < 10000 && studio.error().isEmpty(), "导入测试素材失败：" + studio.error());
        pumpEvents();
    }
    const auto id = clips.first().toMap().value("id").toString();
    studio.perform("move", {{"clipId", id}, {"startMs", 3000}});
    studio.perform("trim", {{"clipId", id}, {"inMs", 250}, {"durationMs", 5000}});
    studio.perform("setSpeed", {{"clipId", id}, {"speed", 2.0}});
    const auto configured = clipById(studio, id);
    require(configured.value("startMs") == 3000 && configured.value("inMs") == 250 &&
            configured.value("durationMs") == 2500 && configured.value("sourceDurationMs") == 5000,
            "测试素材时间区间设置失败：" + studio.error());
    invoke(studio, "generateCaptions", id);
    waitForTask(studio, id, "succeeded", 60000);
    const auto captions = recognized(studio, id);
    require(!captions.isEmpty(), "本机模型没有生成字幕");
    for (const auto &entry : captions) {
        const auto caption = entry.toMap();
        const auto start = caption.value("startMs").toLongLong();
        require(start >= 3000 && start + caption.value("durationMs").toLongLong() <= 5500,
                "真实识别结果超出片段时间线区间");
        qInfo().noquote() << start << caption.value("durationMs").toLongLong() << caption.value("text").toString();
    }
}
} // namespace

int main(int argc, char **argv) {
    const QString mode = qEnvironmentVariable("ANT_TRANSCRIPTION_TEST_MODE");
    if (!mode.isEmpty()) {
        QCoreApplication app(argc, argv);
        return recognitionFixture(app.arguments(), mode);
    }
    QGuiApplication app(argc, argv);
    if (QStandardPaths::findExecutable("ffmpeg").isEmpty()) return 77;
    try {
        const auto args = app.arguments();
        const auto fixtureIndex = args.indexOf("--real-source");
        if (fixtureIndex >= 0) {
            checkRealRecognition(args.value(fixtureIndex + 1));
            return 0;
        }
        QTemporaryDir temp;
        require(temp.isValid(), "无法创建测试目录");
        Diagnostics::Session logs(temp.filePath("logs"));
        const auto path = temp.filePath("测 试音频.wav");
        writeTestAudio(path);
        const auto silentPath = temp.filePath("静音.wav");
        writeTestAudio(silentPath, true);
        // Keep environment-variable values representable in Windows' locale.
        // The media path still exercises Unicode arguments and filenames.
        const auto fakeModelPath = temp.filePath("fixture-model.bin");
        QFile fakeModel(fakeModelPath);
        require(fakeModel.open(QIODevice::WriteOnly) && fakeModel.write("fixture") == 7, "无法创建模型占位");
        fakeModel.close();
        qputenv("ANT_WHISPER_CLI", QCoreApplication::applicationFilePath().toUtf8());
        qputenv("ANT_WHISPER_MODEL", fakeModelPath.toUtf8());
        qputenv("ANT_TRANSCRIPTION_TEST_MODE", "source");
        const QJsonArray window{QJsonObject{{"startMs", 750}, {"endMs", 2750}}};
        const auto sourceStudy = AudioTiming::sourceEvidence(path, window);
        const auto originalWords = sourceStudy["speech"].toArray();
        const auto audioLevels = sourceStudy["levels"].toArray();
        require(sourceStudy["status"] == "transcribed" && originalWords.size() == 2 && audioLevels.size() == 2 &&
                originalWords.first().toObject()["text"] == "开头" && originalWords.first().toObject()["startMs"] == 750 &&
                originalWords.last().toObject()["endMs"] == 2750 && audioLevels.last().toObject()["endMs"] == 2750,
                "素材音频应保留原话、源时间和各秒电平，忽略非口播注释");
        const auto quiet = AudioTiming::sourceEvidence(silentPath, window);
        require(quiet["status"] == "silence" && quiet["speech"].toArray().isEmpty() && quiet["speakerCount"] == 0,
                "静音素材不应产生虚假的台词或说话人");
        qputenv("ANT_SPEAKER_DIARIZER", QCoreApplication::applicationFilePath().toUtf8());
        qputenv("ANT_SPEAKER_SEGMENTATION", fakeModelPath.toUtf8());
        qputenv("ANT_SPEAKER_EMBEDDING", fakeModelPath.toUtf8());
        const QJsonArray shortWindow{QJsonObject{{"startMs", 750}, {"endMs", 1970}}};
        qputenv("ANT_TRANSCRIPTION_TEST_MODE", "short-source");
        const auto shortVoice = AudioTiming::sourceEvidence(path, shortWindow)["voiceReferences"].toArray();
        require(shortVoice.size() == 1 && shortVoice.first().toObject()["startMs"] == 780 &&
                shortVoice.first().toObject()["endMs"] == 1950 && shortVoice.first().toObject()["audioOnly"] == true &&
                !shortVoice.first().toObject().contains("text"),
                "1 秒以上、有单人证据的短口播应能仅提取音色");
        qputenv("ANT_TRANSCRIPTION_TEST_MODE", "short-mixed");
        require(AudioTiming::sourceEvidence(path, shortWindow)["voiceReferences"].toArray().isEmpty(),
                "重叠的不同说话人不能作为短口播音色");
        qunsetenv("ANT_SPEAKER_DIARIZER");
        qunsetenv("ANT_SPEAKER_SEGMENTATION");
        qunsetenv("ANT_SPEAKER_EMBEDDING");
        qunsetenv("ANT_TRANSCRIPTION_TEST_MODE");
        const auto storePath = temp.filePath("studio");
        const QString source = "source", other = "other", noTrack = "noTrack", silent = "silent";
        auto doc = Edit::newDocument("字幕识别测试");
        doc["assets"] = QJsonArray{
            QJsonObject{{"id", "asset"}, {"path", path}, {"kind", "audio"}, {"hasAudio", true}},
            QJsonObject{{"id", "videoAsset"}, {"path", path}, {"kind", "video"}, {"hasAudio", false}},
            QJsonObject{{"id", "silentAsset"}, {"path", silentPath}, {"kind", "audio"}, {"hasAudio", true}}};
        doc["clips"] = QJsonArray{
            QJsonObject{{"id", source}, {"track", "audio"}, {"assetId", "asset"}, {"startMs", 2000},
                        {"inMs", 750}, {"durationMs", 1000}, {"sourceDurationMs", 2000}, {"speed", 2.0}},
            QJsonObject{{"id", other}, {"track", "voice"}, {"assetId", "asset"}, {"startMs", 6000},
                        {"inMs", 750}, {"durationMs", 1000}, {"sourceDurationMs", 2000}, {"speed", 2.0}},
            QJsonObject{{"id", noTrack}, {"track", "video"}, {"assetId", "videoAsset"},
                        {"startMs", 0}, {"inMs", 0}, {"durationMs", 3000}},
            QJsonObject{{"id", silent}, {"track", "audio"}, {"assetId", "silentAsset"},
                        {"startMs", 0}, {"inMs", 0}, {"durationMs", 3000}},
            QJsonObject{{"id", "manual"}, {"track", "subtitle"}, {"startMs", 4500}, {"durationMs", 500},
                        {"text", "原有字幕"}}};
        auto clips = doc["clips"].toArray();
        for (const auto &flags : QList<QJsonObject>{{{"disabled", true}}, {{"volume", 0}},
                {{"audioStem", "backing"}}, {{"libraryAudioKind", "music"}}, {{"pairId", "existing"}}}) {
            auto copy = clips[1].toObject();
            copy["id"] = flags.keys().first();
            copy[flags.keys().first()] = flags.begin().value();
            clips.append(copy);
        }
        auto manual = clips[4].toObject();
        manual["pairId"] = "existing";
        clips[4] = manual;
        doc["clips"] = clips;
        { Store store(storePath); store.saveDocument(doc); }
        MediaEngine media;
        Studio studio(storePath, &media);
        studio.openProject(doc["id"].toString());

        const auto originalClips = studio.project().value("clips");
        qputenv("ANT_TRANSCRIPTION_TEST_MODE", "review");
        studio.prepareSpeechReview(source);
        QElapsedTimer reviewTimer;
        reviewTimer.start();
        while (studio.speechReview().value("state") == "running") {
            require(reviewTimer.elapsed() < 5000, "等待口播文稿超时");
            pumpEvents();
        }
        const auto speech = studio.speechReview();
        const auto rows = speech.value("rows").toList();
        require(speech.value("state") == "succeeded" && rows.size() == 5 &&
                rows[0].toMap().value("kind") == "repeat" && rows[2].toMap().value("kind") == "pause" &&
                rows[3].toMap().value("kind") == "filler", "口播候选识别错误 · " + speech.value("message").toString());
        require(studio.project().value("clips") == originalClips && rows[0].toMap().value("sourceInMs") == 800 &&
                rows[0].toMap().value("playInMs") == 25, "文稿预览改动草稿或源时间映射错误");
        {
            Store reader(storePath);
            const auto evidence = reader.get("speechEvidence/" + doc["id"].toString(), source);
            require(evidence["assetId"] == "asset" && evidence["segments"].toArray().size() == 4 &&
                    !evidence["signature"].toString().isEmpty(), "口播文稿没有加入可溯源的素材搜索证据");
        }
        MediaEngine speechPreview;
        require(studio.loadSpeechReviewPreview(&speechPreview) && speechPreview.durationMs() == 1000, "口播试听应隔离所选片段");
        require(!studio.applySpeechReview({99}) && studio.project().value("clips") == originalClips, "失效选区不应写入剪辑");
        studio.clearError();
        require(studio.applySpeechReview({2, 3}), "未剪去勾选的口播范围 · " + studio.error());
        qint64 remainingSpeech = 0;
        for (const auto &entry : studio.project().value("clips").toList()) {
            const auto clip = entry.toMap();
            if (clip.value("track") == "audio" && clip.value("assetId") == "asset" &&
                clip.value("startMs").toLongLong() >= 2000 && clip.value("startMs").toLongLong() < 3000)
                remainingSpeech += clip.value("durationMs").toLongLong();
        }
        require(remainingSpeech == 590 && clipById(studio, other).value("startMs") == 6000,
                "口播剪去范围超出勾选或修改了无关片段");
        studio.undo();
        require(studio.project().value("clips") == originalClips, "口播文稿编辑应一次撤销");

        qputenv("ANT_TRANSCRIPTION_TEST_MODE", "success");
        {
#ifdef Q_OS_MAC
            // Another loaded framework may have replaced the Qt child signal handler.
            struct sigaction prior{}, reset{};
            reset.sa_handler = SIG_DFL;
            sigemptyset(&reset.sa_mask);
            require(sigaction(SIGCHLD, &reset, &prior) == 0, "无法模拟子进程信号被接管");
            const auto restore = qScopeGuard([&] { sigaction(SIGCHLD, &prior, nullptr); });
#endif
            studio.generateTimelineCaptions();
            require(waitForTask(studio, "@timeline", "succeeded").value("captionCount") == 4,
                    "全片应仅识别两个有效声音片段");
        }
        require(recognized(studio, source).size() == 2 && recognized(studio, other).size() == 2 &&
                recognized(studio, other).first().toMap().value("startMs") == 6000, "全片口播字幕定位错误");
        studio.undo();
        require(studio.project().value("clips") == originalClips, "全片生成字幕应能一次撤销");
        studio.generateTimelineCaptions();
        studio.cancelCaptions("@timeline");
        waitForTask(studio, "@timeline", "cancelled");
        require(studio.project().value("clips") == originalClips, "取消全片识别应保留原字幕");
        invoke(studio, "generateCaptions", source);
        waitForTask(studio, source, "running");
        studio.perform("move", {{"clipId", source}, {"startMs", 4000}});
        const auto before = studio.project().value("clips");
        require(waitForTask(studio, source, "succeeded").value("captionCount") == 2, "应生成两条有效字幕");
        const auto generated = recognized(studio, source);
        require(generated.size() == 2, "应有两条与所选片段关联的字幕");
        require(generated[0].toMap().value("startMs") == 4000 && generated[0].toMap().value("durationMs") == 250 &&
                generated[0].toMap().value("text") == "开头", "前一条字幕时间映射错误");
        require(generated[1].toMap().value("startMs") == 4500 && generated[1].toMap().value("durationMs") == 500 &&
                generated[1].toMap().value("text") == "结尾", "后一条字幕应限制在选中片段范围内");
        require(clipById(studio, "manual").value("text") == "原有字幕", "手动字幕应保留");
        studio.undo();
        require(studio.project().value("clips") == before, "一次撤销必须恢复所有新增字幕");
        studio.redo();
        require(recognized(studio, source) == generated, "重做必须恢复相同的字幕");
        studio.goHome();
        studio.openProject(doc["id"].toString());
        require(recognized(studio, source) == generated, "重新打开草稿后字幕必须保留");

        invoke(studio, "generateCaptions", other);
        waitForTask(studio, other, "succeeded");
        const auto previousOther = recognized(studio, other);
        const auto editedId = generated[0].toMap().value("id").toString();
        studio.perform("subtitle", {{"clipId", editedId}, {"text", "人工校对"}, {"color", "#abcdef"}});
        const auto editedCaption = clipById(studio, editedId);
        invoke(studio, "generateCaptions", source);
        waitForTask(studio, source, "succeeded");
        const auto regenerated = recognized(studio, source);
        require(regenerated.size() == 2 && recognized(studio, other) == previousOther &&
                clipById(studio, "manual").value("text") == "原有字幕" && clipById(studio, editedId) == editedCaption,
                "重生成仅可替换同片段未经手工修改的识别结果");

        for (const auto &failure : {"failure", "malformed", "silence"}) {
            qputenv("ANT_TRANSCRIPTION_TEST_MODE", failure);
            invoke(studio, "generateCaptions", source);
            waitForTask(studio, source, "failed");
            require(recognized(studio, source) == regenerated, "识别未得可用结果时必须保留旧字幕");
            studio.clearError();
        }
        bool loggedSuccess = false, loggedFailure = false;
        const QDir logDirectory(Diagnostics::activeDirectory());
        for (const auto &name : logDirectory.entryList({"AntCut-*.log"}, QDir::Files)) {
            QFile file(logDirectory.filePath(name));
            require(file.open(QIODevice::ReadOnly), "无法打开字幕日志");
            while (!file.atEnd()) {
                const auto row = QJsonDocument::fromJson(file.readLine()).object();
                if (row.value("event") != "caption.tool") continue;
                const auto data = row.value("data").toObject();
                loggedSuccess |= data.value("result") == "completed";
                loggedFailure |= data.value("result") == "failed" && !data.value("reason").toString().isEmpty();
            }
        }
        require(loggedSuccess && loggedFailure, "缺少字幕工具完成或失败记录");
        invoke(studio, "generateCaptions", noTrack);
        waitForTask(studio, noTrack, "failed");
        require(recognized(studio, noTrack).isEmpty(), "无音轨片段不得添加字幕");
        studio.clearError();
        qputenv("ANT_TRANSCRIPTION_TEST_MODE", "success");
        invoke(studio, "generateCaptions", silent);
        const auto silenceTask = waitForTask(studio, silent, "failed");
        require(silenceTask.value("message").toString().contains("原声") && recognized(studio, silent).isEmpty(),
                "全静音音轨需在调用语音模型前过滤");
        studio.clearError();

        qputenv("ANT_TRANSCRIPTION_TEST_MODE", "cancel");
        const auto handshake = temp.filePath("started");
        qputenv("ANT_TRANSCRIPTION_TEST_HANDSHAKE", handshake.toUtf8());
        invoke(studio, "generateCaptions", source);
        QElapsedTimer elapsed;
        elapsed.start();
        while (!QFileInfo::exists(handshake)) {
            require(elapsed.elapsed() < 5000, "识别进程没有开始");
            pumpEvents();
        }
        invoke(studio, "cancelCaptions", source);
        waitForTask(studio, source, "cancelled");
        require(recognized(studio, source) == regenerated, "取消时必须保留旧字幕");
        qputenv("ANT_TRANSCRIPTION_TEST_MODE", "success");
        invoke(studio, "generateCaptions", source);
        studio.perform("setSpeed", {{"clipId", source}, {"speed", 1.0}});
        waitForTask(studio, source, "failed");
        require(recognized(studio, source) == regenerated, "源区间改变后的过期字幕不得提交");
        studio.undo();
        studio.clearError();

        invoke(studio, "generateCaptions", source);
        studio.newProject("新项目");
        waitForTask(studio, source, "cancelled");
        studio.openProject(doc["id"].toString());
        require(recognized(studio, source) == regenerated, "切换项目后旧识别任务不得写入");
        for (const auto &compat : {"legacy-json", "invalid-rich"}) {
            qputenv("ANT_TRANSCRIPTION_TEST_MODE", compat);
            invoke(studio, "generateCaptions", source);
            require(waitForTask(studio, source, "succeeded").value("captionCount") == 2 &&
                    recognized(studio, source).size() == 2 && clipById(studio, editedId) == editedCaption,
                    "可选完整JSON不兼容时应一次回退，保留手工字幕");
        }
        const auto beforePostprocess = recognized(studio, source);
        bool reachedPostprocess = false;
        qputenv("ANT_TRANSCRIPTION_TEST_MODE", "success");
        const auto connection = QObject::connect(&studio, &Studio::transcriptionTasksChanged, &studio, [&] {
            const auto task = studio.transcriptionTasks().value(source).toMap();
            if (reachedPostprocess || !task.value("message").toString().contains("整理字幕")) return;
            reachedPostprocess = true;
            studio.cancelCaptions(source);
            require(recognized(studio, source) == beforePostprocess, "取消后台整理不可提交部分字幕");
        });
        invoke(studio, "generateCaptions", source);
        waitForTask(studio, source, "cancelled");
        require(reachedPostprocess, "后台整理取消入口未运行");
        QObject::disconnect(connection);
        invoke(studio, "generateCaptions", source);
        require(waitForTask(studio, source, "succeeded").value("captionCount") == 2 &&
                recognized(studio, source).size() == 2 && clipById(studio, editedId) == editedCaption,
                "同片段重试不可写入已取消任务结果");

    } catch (const std::exception &error) {
        std::fprintf(stderr, "%s\n", error.what());
        return 1;
    }
    return 0;
}
