#include "media/mediaengine.h"
#include "studio.h"

#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QProcess>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QThread>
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

void waitFor(const QString &label, const std::function<bool()> &ready) {
    QElapsedTimer clock;
    clock.start();
    while (!ready() && clock.elapsed() < 20000) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
        QThread::msleep(8);
    }
    check(ready(), "等待超时：" + label);
}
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
            media.playPause();
            waitFor("播放头随播放推进", [&] { return media.positionMs() >= 850; });
            media.playPause();
            check(!media.playing(), "预览未能暂停");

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
            check(QFileInfo(fixture).isFile(), "原片被移除");
        }
        {
            MediaEngine media;
            Studio reopened(library, &media);
            reopened.openProject(projectId);
            check(reopened.project().value("name") == "剪辑验收" && reopened.assets().size() == 1,
                  "重开应用未恢复草稿和素材");
        }
        qInfo("Unicode import, trim, caption, preview, H.264/AAC export, and draft reopen passed");
    } catch (const std::exception &error) {
        qCritical("%s", error.what());
        return 1;
    }
    return 0;
}
