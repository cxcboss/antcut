#include "media/mediaengine.h"
#include "core/edits.h"
#include "studio.h"
#include "sticker_media_fixture.h"

#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QMediaPlayer>
#include <QProcess>
#include <QStandardPaths>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QThread>
#include <QtEndian>
#include <cmath>
#include <stdexcept>

namespace {
void check(bool pass, const QString &message) {
    if (!pass) throw std::runtime_error(message.toUtf8().toStdString());
}

QByteArray run(const QString &program, const QStringList &args) {
    const auto executable = QStandardPaths::findExecutable(program);
    check(!executable.isEmpty(), "找不到 " + program);
    QProcess process;
    process.start(executable, args);
    check(process.waitForStarted() && process.waitForFinished(45000) &&
              process.exitStatus() == QProcess::NormalExit && process.exitCode() == 0,
          program + " 失败：" + QString::fromUtf8(process.readAllStandardError()));
    return process.readAllStandardOutput();
}

void waitFor(const QString &label, const std::function<bool()> &ready, int timeoutMs = 20000) {
    QElapsedTimer clock;
    clock.start();
    while (!ready() && clock.elapsed() < timeoutMs) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
        QThread::msleep(8);
    }
    check(ready(), "等待超时：" + label);
}

void verifyDetailAdjustments(const QString &directory) {
    QImage fixture(192, 128, QImage::Format_RGB32);
    for (int y = 0; y < fixture.height(); ++y) {
        for (int x = 0; x < fixture.width(); ++x) {
            const int gray = x < 48 ? 24 : x < 96 ? 70 : x < 144 ? 180 : 235;
            fixture.setPixelColor(x, y, QColor(gray, gray, gray));
        }
    }
    const auto path = directory + "/色阶.png";
    check(fixture.save(path), "无法生成调色样本");
    QJsonObject asset{{"id", "image"}, {"kind", "image"}, {"path", path}, {"width", 192}, {"height", 128}};
    QJsonObject doc{{"width", 192}, {"height", 128}, {"fps", 10}, {"assets", QJsonArray{asset}}};
    QJsonArray clips;
    QStringList fields{"neutral", "blacks", "shadows", "highlights", "whites", "sharpness", "vignette"};
    QList<qint64> times;
    for (const auto &field : fields) {
        const auto at = int(clips.size()) * 300;
        QJsonObject clip{{"id", field}, {"assetId", "image"}, {"track", "video"}, {"startMs", at}, {"durationMs", 300}};
        if (field != "neutral") clip[field] = 100;
        clips.append(clip);
        times << at + 100;
    }
    doc["clips"] = clips;
    const auto verify = [&](const QList<QImage> &frames, int margin) {
        check(frames.size() == fields.size() && !frames[0].isNull(), "调色测试缺帧");
        const auto delta = [&](int i, int x, int y) {
            check(!frames[i].isNull(), "调色测试缺帧 " + fields[i]);
            return qGray(frames[i].pixel(x, y)) - qGray(frames[0].pixel(x, y));
        };
        check(delta(1, 20, 64) > margin, "黑色色阶未提亮");
        check(delta(2, 65, 64) > margin, "阴影未提亮");
        check(delta(3, 125, 64) > margin, "高光未提亮");
        check(delta(4, 165, 64) > margin, "白色色阶未提亮");
        check(delta(5, 96, 64) > margin && delta(5, 95, 64) < -margin, "锐化没有增加边缘对比度");
        check(delta(6, 186, 3) < -35 && qAbs(delta(6, 98, 64)) < 8, "暗角没有保留中心亮度");
    };
    verify(MediaEngine::reviewFrames(doc, times, 192), 4);
    const auto out = directory + "/六项调色.mp4";
    MediaEngine media;
    QString error;
    bool done = false;
    QObject::connect(&media, &MediaEngine::exportFinished, &media, [&](QString, QString reason) {
        error = reason;
        done = true;
    });
    media.exportProject(doc, out);
    waitFor("导出六项画面调整", [&] { return done; });
    check(error.isEmpty(), error);
    QList<QImage> frames;
    for (auto ms : times) frames << MediaEngine::sourceVideoFrame(out, ms, 192);
    verify(frames, 3);
}

void verifyAudioPreview(const QString &directory) {
    const auto source = directory + "/预听原声.wav";
    const auto makeTone = [&](int hz) {
        run("ffmpeg", {"-nostdin", "-v", "error", "-y", "-f", "lavfi", "-i",
            QString("sine=f=%1:sample_rate=48000:duration=3").arg(hz), source});
    };
    const auto level = [&](const QString &path) {
        const auto samples = run("ffmpeg", {"-nostdin", "-v", "error", "-ss", "0.3", "-i", path,
            "-t", "0.1", "-vn", "-ac", "1", "-f", "s16le", "pipe:1"});
        double sum = 0;
        for (qsizetype i = 0; i + 1 < samples.size(); i += 2)
            sum += qAbs(int(qFromLittleEndian<qint16>(samples.constData() + i)));
        return sum / qMax<qsizetype>(1, samples.size() / 2);
    };
    makeTone(5000);
    auto doc = Edit::newDocument("声音预听");
    auto asset = MediaEngine::probe(source);
    asset["id"] = "tone";
    Edit::apply(doc, "importAssets", {{"assets", QJsonArray{asset}}});
    auto clip = doc["clips"].toArray().first().toObject();
    const auto id = clip["id"].toString();
    const auto reference = level(source);
    Edit::apply(doc, "volume", {{"clipId", id}, {"volumeDb", 6}});
    MediaEngine media;
    media.setTimeline(doc);
    media.playPause();
    const auto currentPreview = [&](const QString &previous = QString()) {
        QString path;
        waitFor("播放器使用当前片段的预听音频", [&] {
            for (auto *player : media.findChildren<QMediaPlayer *>()) {
                path = player->source().toLocalFile();
                if (path.endsWith("clip.flac") && path != previous && QFileInfo(path).size() > 0) return true;
            }
            return false;
        });
        return path;
    };
    const auto boosted = currentPreview();
    check(level(boosted) > reference * 1.85, "播放预听没有应用正增益");
    Edit::apply(doc, "setAudioEffects", {{"clipId", id}, {"audioEffects", QJsonArray{"underwater"}}});
    media.setTimeline(doc);
    const auto filtered = currentPreview(boosted);
    check(level(filtered) < reference * .2, "新滤镜没有替换播放器的旧预听");
    // The file path and project data are unchanged when an external editor replaces the sound.
    makeTone(150);
    const auto replaced = currentPreview(filtered);
    check(level(replaced) > reference, "原片已替换，播放器仍在使用旧的缓存");
    media.stop();
}

void verifyFinishing(const QString &directory) {
    const auto mediaPath = [&](const QString &color) {
        const auto path = directory + "/" + color + ".mp4";
        run("ffmpeg", {"-nostdin", "-v", "error", "-f", "lavfi", "-i",
            "color=" + color + ":s=320x180:r=25:d=2", "-f", "lavfi", "-i",
            "sine=f=500:sample_rate=48000:duration=2", "-c:v", "mpeg4", "-c:a", "aac", path});
        return path;
    };
    auto doc = Edit::newDocument("Finishing");
    auto red = MediaEngine::probe(mediaPath("red")), blue = MediaEngine::probe(mediaPath("blue"));
    red["id"] = "red";
    blue["id"] = "blue";
    Edit::apply(doc, "importAssets", {{"assets", QJsonArray{red, blue}}});
    const auto secondId = doc["clips"].toArray().at(1).toObject()["id"].toString();
    Edit::apply(doc, "setAdjustments", {{"clipId", secondId}, {"temperature", 55}});
    Edit::apply(doc, "setTransition", {{"atMs", 2000}, {"transitionId", "dissolve"}, {"durationMs", 500}});
    Edit::apply(doc, "addClip", {{"assetId", "red"}, {"startMs", 4000}});
    Edit::apply(doc, "setTransition", {{"atMs", 4000}, {"transitionId", "camera-move"}, {"durationMs", 320},
        {"motion", QJsonObject{{"zoom", .25}, {"x", -.09}, {"y", -.06}}}});
    Edit::apply(doc, "createGraphic", {{"startMs", 3100}, {"durationMs", 600}, {"graphic",
        QJsonObject{{"kind", "bar"}, {"title", "Test"}, {"data", QJsonArray{
            QJsonObject{{"label", "A"}, {"value", 8}}, QJsonObject{{"label", "B"}, {"value", 6}}}}}}});
    auto clips = doc["clips"].toArray();
    auto first = clips.first().toObject();
    first["mixDb"] = 0;
    QJsonArray curve;
    for (const auto &[at, db] : {qMakePair(0, 0), qMakePair(500, 0), qMakePair(700, -12),
                                 qMakePair(1300, -12), qMakePair(1650, 0), qMakePair(2000, 0)})
        curve.append(QJsonObject{{"atMs", at}, {"db", db}});
    first["mixEnvelope"] = curve;
    clips[0] = first;
    doc["clips"] = clips;
    MediaEngine engine;
    bool done = false;
    QString problem;
    const auto destination = directory + "/finished.mp4";
    QObject::connect(&engine, &MediaEngine::exportFinished, &engine, [&](const QString &, const QString &error) {
        problem = error;
        done = true;
    });
    engine.exportProject(doc, destination);
    waitFor("导出带转场、图表和混音的时间线", [&] { return done; });
    check(problem.isEmpty(), problem);
    const auto frame = [&](const QString &at) {
        return QImage::fromData(run("ffmpeg", {"-nostdin", "-v", "error", "-ss", at, "-i", destination,
                     "-frames:v", "1", "-c:v", "png", "-f", "image2pipe", "pipe:1"}), "PNG");
    };
    const auto transition = frame("2.24");
    check(!transition.isNull() && qRed(transition.pixel(160, 90)) > 65 && qBlue(transition.pixel(160, 90)) > 65,
          "叠化没有混合切点两侧的画面");
    const auto withChart = frame("3.4"), beforeChart = frame("3.02");
    check(!withChart.isNull() && !beforeChart.isNull() && withChart != beforeChart, "导出缺少图表画面");
    check(qRed(beforeChart.pixel(160, 90)) > 15 && qBlue(beforeChart.pixel(160, 90)) > 185,
          "导出没有应用色温调整");
    const auto moving = frame("4.04");
    check(!moving.isNull() && qRed(moving.pixel(160, 90)) > 180, "导出自定义运镜时出现黑场");
    const auto amplitude = [&](const QString &at) {
        const auto samples = run("ffmpeg", {"-nostdin", "-v", "error", "-ss", at, "-i", destination,
            "-t", "0.1", "-vn", "-ac", "1", "-f", "s16le", "pipe:1"});
        double sum = 0;
        for (qsizetype i = 0; i + 1 < samples.size(); i += 2)
            sum += qAbs(int(qFromLittleEndian<qint16>(samples.constData() + i)));
        return sum / qMax<qsizetype>(1, samples.size() / 2);
    };
    check(amplitude("0.25") > 500 && amplitude("0.9") < amplitude("0.25") * .45,
          "导出的混音没有按时间线压低声音");
}

#ifdef Q_OS_WIN
class SampleEndpoint {
public:
    QTcpServer server;
    QList<QJsonObject> captionRequests, studyRequests;

    SampleEndpoint() {
        check(server.listen(QHostAddress::LocalHost), server.errorString());
        QObject::connect(&server, &QTcpServer::newConnection, &server, [this] {
            auto *socket = server.nextPendingConnection();
            QObject::connect(socket, &QTcpSocket::readyRead, socket, [this, socket, bytes = QByteArray()]() mutable {
                bytes += socket->readAll();
                const auto end = bytes.indexOf("\r\n\r\n");
                if (end < 0) return;
                int length = 0;
                for (const auto &line : bytes.left(end).split('\n'))
                    if (line.toLower().startsWith("content-length:")) length = line.mid(15).trimmed().toInt();
                if (bytes.size() < end + 4 + length || length <= 0) return;
                const auto payload = QJsonDocument::fromJson(bytes.mid(end + 4, length)).object();
                const auto message = payload["messages"].toArray().last().toObject().value("content");
                const auto parts = message.toArray();
                const auto input = parts.isEmpty() ? message.toString() : parts.first().toObject()["text"].toString();
                const bool studying = input.contains("referenceText");
                (studying ? studyRequests : captionRequests).append(payload);
                QJsonArray captions;
                for (int i = 0; i < 3; ++i) {
                    captions.append(QJsonObject{
                        {"frame", i}, {"text", QStringLiteral("小纸船出发 %1").arg(i + 1)}, {"lineCount", 1},
                        {"box", QJsonObject{{"left", .47}, {"right", .85}, {"top", .73}, {"bottom", .81}}},
                        {"color", "#ffe063"}, {"outlineColor", "#783566"}, {"outlineEnabled", true},
                        {"outlineWidthRatio", .012}});
                }
                const QJsonObject answer = studying ? QJsonObject{{"summary", "固定构图的手工演示"},
                    {"writingRules", QJsonArray{"先说操作再展示结果"}},
                    {"editingRules", QJsonArray{"保持展示画面的可读性"}},
                    {"examples", QJsonArray{QJsonObject{{"frame", 0}, {"scene", "固定下方文字"}, {"reason", "文字避开画面主体"}}}}}
                    : QJsonObject{{"captions", captions}};
                const auto content = QString::fromUtf8(QJsonDocument(answer).toJson(QJsonDocument::Compact));
                const auto response = QJsonDocument(QJsonObject{
                    {"choices", QJsonArray{QJsonObject{{"message", QJsonObject{{"content", content}}}}}},
                    {"usage", QJsonObject{{"prompt_tokens", 29}, {"completion_tokens", 10}}}})
                                          .toJson(QJsonDocument::Compact);
                socket->write("HTTP/1.1 200 OK\r\nConnection: close\r\nContent-Type: application/json\r\nContent-Length: " +
                              QByteArray::number(response.size()) + "\r\n\r\n" + response);
                socket->disconnectFromHost();
            });
        });
    }
};

void verifyPackagedAudio(const QString &library, const QString &reference) {
    QString project, voice;
    {
        MediaEngine media;
        Studio studio(library, &media);
        studio.newProject("声音克隆");
        project = studio.project()["id"].toString();
        studio.importVoiceReference("plain", QUrl::fromLocalFile(reference));
        waitFor("导入参考音色", [&] { return studio.referenceTasks()["plain"].toMap()["status"] != "running"; });
        for (const auto &entry : studio.voiceOptions()) {
            const auto option = entry.toMap();
            if (option["backend"] == "learned") voice = option["id"].toString();
        }
        check(voice.startsWith("learned:"), "参考录音未注册成独立音色：" + studio.error());
        check(studio.addCaption("今天我们一起出发。", 0), studio.error());
        studio.readClip(studio.selectedClipId(), voice);
        waitFor("生成已学习音色的旁白", [&] { return studio.speakingClipIds().isEmpty(); }, 180000);
        check(studio.error().isEmpty(), studio.error());
    }
    MediaEngine media;
    Studio studio(library, &media);
    studio.openProject(project);
    QString clipId;
    for (const auto &entry : studio.project()["clips"].toList()) {
        const auto clip = entry.toMap();
        if (clip["speechChoice"] == voice && clip["speechSource"] == "本地 Qwen3-TTS")
            clipId = clip["id"].toString();
    }
    check(!clipId.isEmpty(), "重开后未恢复本地克隆旁白");
    check(studio.stemModelReady(), "缺少随包人声分离组件");
    studio.separateVocals(clipId, "both");
    waitFor("分离克隆旁白", [&] { return studio.stemTasks()[clipId].toMap()["status"] != "running"; }, 90000);
    check(studio.stemTasks()[clipId].toMap()["status"] == "saved", studio.error());
    check(studio.project()["clips"].toList().size() == 3, "双轨分离数量错误");
    studio.undo();
    check(studio.project()["clips"].toList().size() == 2, "无法撤销人声分离");
    qInfo("Restored locally cloned narration and split/undid both stems through Studio.");
}

void verifyReference(Studio &studio, const QString &sample) {
    run("ffmpeg", {"-nostdin", "-v", "error", "-f", "lavfi", "-i", "color=black:s=320x180:r=25:d=3",
                   "-vf", "drawbox=x=150:y=131:w=124:h=16:color=0x783566:t=fill,"
                          "drawbox=x=155:y=134:w=114:h=10:color=0xffe063:t=fill", "-c:v", "mpeg4", sample});
    SampleEndpoint endpoint;
    QVariantMap config{{"id", "fixture-model"}, {"name", "本地测试服务"}, {"kind", "api"},
                       {"model", "plan-model"}, {"visionModel", "caption-model"}, {"visionAuto", false},
                       {"endpoint", QString("http://127.0.0.1:%1/v1").arg(endpoint.server.serverPort())}};
    check(studio.saveConnection(config), studio.error());
    studio.setActiveConnectionId("fixture-model");
    const auto url = QUrl::fromLocalFile(sample);
    const auto status = [&studio](const auto &id) {
        return studio.referenceTasks().value(id).toMap();
    };
    const auto learned = studio.learnNewStyle("参考字幕", url, {"caption", "writing"});
    check(!learned.isEmpty(), "无法创建参考风格");
    waitFor("完成模型识别参考字幕", [&] {
        const auto state = status(learned).value("status");
        return state == "saved" || state == "failed";
    });
    check(status(learned).value("status") == "saved", status(learned).value("phase").toString());
    check(endpoint.captionRequests.size() == 1 && endpoint.studyRequests.size() == 1 &&
              endpoint.captionRequests.first()["model"] == "caption-model" &&
              endpoint.studyRequests.first()["model"] == "caption-model",
          "字幕识别和风格分析未按各自用途发送到指定的视觉模型");
    const auto messages = endpoint.captionRequests.first()["messages"].toArray();
    const auto parts = messages.last().toObject()["content"].toArray();
    check(parts.size() >= 4 && parts[1].toObject()["image_url"].toObject()["url"].toString().startsWith("data:image/jpeg;"),
          "未发送足够的参考抽帧");
    for (const auto &entry : studio.styles()) {
        const auto found = entry.toMap();
        if (found.value("id") != learned) continue;
        const auto style = found.value("captionStyle").toMap();
        check(std::abs(style.value("captionX").toDouble() - .66) < .01 &&
                  std::abs(style.value("captionY").toDouble() - .77) < .01 &&
                  std::abs(style.value("fontSizeRatio").toDouble() - .096) < .01 &&
                  std::abs(style.value("outlineWidthRatio").toDouble() - .012) < .002 &&
                  style.value("outlineEnabled").toBool() && QColor(style.value("color").toString()).isValid() &&
                  QColor(style.value("outlineColor").toString()).isValid() &&
                  found.value("learnedWritingExample").toString().contains("小纸船出发") &&
                  found.value("referenceStudy").toMap()["summary"] == "固定构图的手工演示",
              "模型返回的数据未生成可用的字幕外观、文案和剪辑风格");
        return;
    }
    check(false, "找不到保存的参考风格");
}
#endif
}

int main(int argc, char **argv) {
    QGuiApplication app(argc, argv);
    try {
        QTemporaryDir temp;
        check(temp.isValid(), "无法创建测试目录");
        check(QDir().mkpath(temp.filePath("带空格的 测试目录")), "无法创建测试子目录");
        const auto directory = temp.filePath("带空格的 测试目录");
        const auto fixture = directory + "/示例输入.mp4";
        const auto exportPath = directory + "/剪辑导出.mp4";
        const auto library = directory + "/资料库";
#ifdef Q_OS_WIN
        if (app.arguments().size() == 3 && app.arguments()[1] == "--packaged-audio") {
            verifyPackagedAudio(library, app.arguments()[2]);
            return 0;
        }
#endif
        verifyStickerFrames(directory + "/贴纸输出.mp4", check,
                            [](const auto &ready) { waitFor("贴纸预览或导出", ready); },
                            [](const auto &path, double position) {
            return QImage::fromData(run("ffmpeg", {"-nostdin", "-v", "error", "-ss", QString::number(position),
                "-i", path, "-frames:v", "1", "-c:v", "png", "-f", "image2pipe", "pipe:1"}), "PNG");
        });
        run("ffmpeg", {"-nostdin", "-v", "error", "-f", "lavfi", "-i",
                       "testsrc2=size=320x180:rate=25:duration=3", "-f", "lavfi", "-i",
                       "sine=f=440:sample_rate=48000:duration=3", "-c:v", "mpeg4", "-c:a", "aac", fixture});
        QString projectId;
        {
            MediaEngine media;
            Studio studio(library, &media);
            studio.newProject("剪辑验收");
            projectId = studio.project().value("id").toString();
            check(!projectId.isEmpty(), "新项目未创建");
            studio.importUrls({QUrl::fromLocalFile(fixture)});
            waitFor("导入 Unicode 路径的音视频", [&] { return !studio.assets().isEmpty(); });
            check(studio.error().isEmpty(), studio.error());
            const auto video = studio.project().value("clips").toList().first().toMap();
            const auto clip = video.value("id").toString();
            check(video.value("track") == "video" && MediaEngine::probe(fixture)["hasAudio"].toBool(),
                  "素材丢失视频或音频");
            studio.perform("trim", {{"clipId", clip}, {"inMs", 300}, {"durationMs", 1800}});
            check(studio.error().isEmpty(), studio.error());
            check(studio.addCaption("Sample caption", 200), "无法添加字幕");
            media.seek(550);
            waitFor("生成时间线预览", [&] { return !media.previewFrame().isNull() && media.positionMs() == 550; });
            const auto frame = media.previewFrame().copy();
            check(frame.size() == QSize(320, 180) && frame.pixelColor(90, 60) != QColor(Qt::black),
                  "预览缺少原始视频画面");
            qInfo("Imported, trimmed and previewed the fixture");
            media.playPause();
            waitFor("播放头随播放推进", [&] { return media.positionMs() >= 850; });
            media.playPause();
            check(!media.playing(), "预览未能暂停");
            qInfo("Played and paused the fixture");
            qint64 scrubPreview = -1;
            QObject::connect(&media, &MediaEngine::hoverFrameReady, &media,
                             [&](qint64 position) { scrubPreview = position; });
            media.beginScrub();
            media.scrubTo(320);
            media.scrubTo(720);
            check(media.positionMs() == 720, "拖动未立即更新播放头");
            waitFor("拖动过程中刷新画面", [&] { return scrubPreview == 720; });
            media.scrubTo(1120);
            media.endScrub();
            check(media.positionMs() == 1120 && media.hoverPositionMs() < 0 && !media.playing(),
                  "松开拖动未提交最终播放位置");
            qInfo("Scrubbed and committed the playhead");

            bool complete = false;
            QString error;
            QObject::connect(&media, &MediaEngine::exportFinished, [&](const QString &, const QString &reason) {
                error = reason;
                complete = true;
            });
            studio.exportTo(QUrl::fromLocalFile(exportPath));
            waitFor("导出 H.264 MP4", [&] { return complete; });
            check(error.isEmpty() && QFileInfo(exportPath).size() > 1000, "导出失败：" + error);
            const auto response = run("ffprobe", {"-v", "error", "-show_streams", "-show_format", "-of", "json", exportPath});
            const auto output = QJsonDocument::fromJson(response).object();
            bool videoOk = false, audioOk = false;
            for (const auto &entry : output["streams"].toArray()) {
                const auto stream = entry.toObject();
                videoOk |= stream["codec_name"] == "h264" && stream["width"] == 320 && stream["height"] == 180;
                audioOk |= stream["codec_name"] == "aac";
            }
            check(videoOk && audioOk, "成片缺少 H.264 视频或 AAC 音轨：" + QString::fromUtf8(response));
            const auto captioned = QImage::fromData(run("ffmpeg", {"-nostdin", "-v", "error", "-ss", "0.6", "-i", exportPath,
                                       "-frames:v", "1", "-c:v", "png", "-f", "image2pipe", "pipe:1"}), "PNG");
            const auto original = QImage::fromData(run("ffmpeg", {"-nostdin", "-v", "error", "-ss", "0.9", "-i", fixture,
                                       "-frames:v", "1", "-c:v", "png", "-f", "image2pipe", "pipe:1"}), "PNG");
            check(!captioned.isNull() && captioned.size() == original.size(), "成片无法解码");
            int overlaid = 0;
            for (int y = 130; y < 175; ++y)
                for (int x = 85; x < 235; ++x)
                    overlaid += qGray(captioned.pixel(x, y)) > 230 && qGray(original.pixel(x, y)) < 190;
            check(overlaid > 10, "成片中没有找到叠加的字幕字形");
            qInfo("Decoded the exported H.264/AAC video and verified burned-in captions");
            check(QFileInfo(fixture).isFile(), "原片被移除");
#ifdef Q_OS_WIN
            verifyReference(studio, directory + "/字幕参考.mp4");
#endif
        }
        {
            MediaEngine media;
            Studio reopened(library, &media);
            reopened.resumeAfterOpen();
            check(reopened.project().isEmpty() && reopened.exportTasks().size() == 1 &&
                  reopened.exportTasks().first().toMap()["status"] == "completed",
                  "启动时应显示项目管理并恢复导出记录");
            reopened.openProject(projectId);
            check(reopened.project().value("name") == "剪辑验收" && reopened.assets().size() == 1,
                  "重开应用未恢复草稿和素材");
        }
        qInfo("Verifying editing effects, shot color and timed audio gain");
        verifyFinishing(directory);
        verifyAudioPreview(directory);
        verifyDetailAdjustments(directory);
        qInfo("Unicode import, trim, caption, preview, H.264/AAC export, and draft reopen passed");
    } catch (const std::exception &error) {
        qCritical("%s", error.what());
        return 1;
    }
    return 0;
}
