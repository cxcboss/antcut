#include "mediaengine.h"

#include <QElapsedTimer>
#include <QGuiApplication>
#include <QJsonArray>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QThread>
#include <algorithm>
#include <cmath>
#include <functional>
#include <mach/mach.h>
#include <sys/resource.h>

// Run each input in a fresh process: media_benchmark source.mp4 [screenshot.png].
// Set ANT_BENCH_PROXY_CACHE to an app-owned directory to measure the all-intra proxy.
// Reproduce the two 12-second inputs (use FPS/SIZE of 60/1920:1080 and 30/3840:2160):
// ffmpeg -f lavfi -i testsrc2=size=960x540:rate=FPS:duration=12 -vf scale=SIZE:flags=fast_bilinear
//        -c:v libx264 -preset ultrafast -g 240 -keyint_min 240 -sc_threshold 0 -threads 4 output.mp4
// A visible 960x540 Qt Quick surface exercises real scene graph submission.
namespace {
void check(bool ok, const QString &why) {
    if (!ok)
        throw std::runtime_error(why.toStdString());
}
qint64 until(const std::function<bool()> &condition, int timeout = 18000) {
    QElapsedTimer clock;
    clock.start();
    while (!condition() && clock.elapsed() < timeout) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 3);
        QThread::msleep(1);
    }
    check(condition(), "timed out while waiting for video");
    return clock.elapsed();
}
double cpuSeconds() {
    rusage r{};
    getrusage(RUSAGE_SELF, &r);
    return r.ru_utime.tv_sec + r.ru_stime.tv_sec + (r.ru_utime.tv_usec + r.ru_stime.tv_usec) / 1e6;
}
double footprintMiB() {
    task_vm_info_data_t info{};
    mach_msg_type_number_t n = TASK_VM_INFO_COUNT;
    if (task_info(mach_task_self(), TASK_VM_INFO, reinterpret_cast<task_info_t>(&info), &n) != KERN_SUCCESS)
        return 0;
    return info.phys_footprint / (1024.0 * 1024.0);
}
qint64 percentile(QList<qint64> samples, double fraction) {
    std::sort(samples.begin(), samples.end());
    return samples[std::clamp(int(std::ceil(samples.size() * fraction)) - 1, 0, int(samples.size() - 1))];
}
} // namespace

int main(int argc, char **argv) {
    QGuiApplication app(argc, argv);
    try {
        check(argc >= 2, "pass a local video with a duration of at least 11 seconds");
        registerMediaTypes();
        MediaEngine media;
        QString path = QString::fromLocal8Bit(argv[1]);
        auto a = MediaEngine::probe(path);
        check(a["kind"] == "video" && a["durationMs"].toInteger() >= 11000, "short or invalid video");
        a["id"] = "v";
        if (qEnvironmentVariableIsSet("ANT_BENCH_PROXY_CACHE")) {
            QElapsedTimer encoding;
            encoding.start();
            QString proxy = MediaEngine::makeProxy(path, qEnvironmentVariable("ANT_BENCH_PROXY_CACHE"));
            qInfo() << "proxy available in ms" << encoding.elapsed() << "file" << proxy;
            a["proxyPath"] = proxy;
        }
        int fps = qRound(a["fps"].toDouble(30));
        QJsonObject clip{{"id", "c"},    {"track", "video"}, {"assetId", "v"},
                         {"startMs", 0}, {"inMs", 0},        {"durationMs", 11000}};
        QJsonObject caption{{"id", "s"},
                            {"track", "subtitle"},
                            {"text", "剪辑蚁原生预览 · 实际播放性能"},
                            {"startMs", 0},
                            {"durationMs", 11000}};
        QJsonObject doc{{"width", a["width"]},
                        {"height", a["height"]},
                        {"fps", fps},
                        {"assets", QJsonArray{a}},
                        {"clips", QJsonArray{clip, caption}}};
        QQmlEngine qml;
        qml.rootContext()->setContextProperty("backend", &media);
        QQmlComponent component(&qml);
        component.setData(
            "import QtQuick\nimport Ant.Media 1.0\nPreviewSurface { width:960; height:540; engine:backend }",
            QUrl("qrc:/bench.qml"));
        auto surface = std::unique_ptr<QQuickItem>(qobject_cast<QQuickItem *>(component.create()));
        check(bool(surface), component.errorString());
        QQuickWindow window;
        window.setTitle("剪辑蚁 · 媒体基准");
        window.resize(960, 540);
        window.setColor(Qt::black);
        surface->setParentItem(window.contentItem());
        int swaps = 0;
        QObject::connect(&window, &QQuickWindow::frameSwapped, &app, [&] { ++swaps; }, Qt::QueuedConnection);
        window.show();
        until([&] { return swaps > 0; });
        int delivered = 0;
        QObject::connect(&media, &MediaEngine::frameChanged, [&] { ++delivered; });
        QString error;
        QObject::connect(&media, &MediaEngine::mediaError, [&](QString message) { error = message; });
        QElapsedTimer timer;
        timer.start();
        media.setTimeline(doc);
        // setTimeline first clears the old frame. The next signal carries the decoded frame.
        until([&] { return delivered >= 2 || !error.isEmpty(); });
        check(error.isEmpty(), error);
        qint64 decoded = timer.elapsed();
        int lastSwap = swaps;
        until([&] { return swaps > lastSwap; });
        qint64 presented = timer.elapsed();
        QImage screenshot = window.grabWindow();
        check(!screenshot.isNull(), "scene graph screenshot unavailable");
        int brightness = 0;
        for (int y = 0; y < screenshot.height(); y += 16)
            for (int x = 0; x < screenshot.width(); x += 16)
                brightness += qGray(screenshot.pixel(x, y));
        check(brightness > 1000, "video surface did not draw");
        if (argc >= 3)
            screenshot.save(QString::fromLocal8Bit(argv[2]));
        double memoryStart = footprintMiB(), peak = memoryStart;
        const double initialCpu = cpuSeconds();
        int firstFrame = delivered, firstSwap = swaps;
        timer.restart();
        media.playPause();
        until([&] {
            peak = std::max(peak, footprintMiB());
            return media.positionMs() >= 4000;
        });
        double wall = timer.elapsed() / 1000.0, cpu = (cpuSeconds() - initialCpu) / wall * 100;
        int frames = delivered - firstFrame, presents = swaps - firstSwap;
        media.playPause();
        QList<qint64> seeks, bursts;
        for (qint64 t : {9800, 1100, 6300, 2800, 8100, 3200, 4700, 700, 9000, 5500, 1500, 7400}) {
            firstFrame = delivered;
            timer.restart();
            media.seek(t);
            until([&] { return delivered > firstFrame; });
            seeks.append(timer.elapsed());
        }
        for (int i = 0; i < 6; ++i) {
            for (int j = 0; j < 12; ++j) {
                media.seek((i * 1913 + j * 719) % 10500);
                QElapsedTimer gap;
                gap.start();
                until([&] { return gap.elapsed() >= 8; });
            }
            firstFrame = delivered;
            timer.restart();
            media.seek(500 + i * 1500);
            until([&] { return delivered > firstFrame; });
            bursts.append(timer.elapsed());
        }
        qInfo().noquote()
            << QString(
                   "input %1×%2 @%3, first decoded/present ms %4/%5, playback %6 delivered / %7 scene swaps "
                   "in %8 s (%9 source seconds), process CPU %10% (one core=100%), process footprint "
                   "before/peak playback %11/%12 MiB, paused seek P50/P95 %13/%14 ms (n=12), drag release "
                   "P50/P95 %15/%16 ms (n=6 bursts of 12 updates @8ms), native Metal texture %17")
                   .arg(a["width"].toInt())
                   .arg(a["height"].toInt())
                   .arg(fps)
                   .arg(decoded)
                   .arg(presented)
                   .arg(frames)
                   .arg(presents)
                   .arg(wall, 0, 'f', 3)
                   .arg(4)
                   .arg(cpu, 0, 'f', 1)
                   .arg(memoryStart, 0, 'f', 0)
                   .arg(peak, 0, 'f', 0)
                   .arg(percentile(seeks, .5))
                   .arg(percentile(seeks, .95))
                   .arg(percentile(bursts, .5))
                   .arg(percentile(bursts, .95))
                   .arg(surface->property("nativeTextureActive").toBool());
        surface->setParentItem(nullptr);
        surface.reset();
        window.close();
        return 0;
    } catch (const std::exception &e) {
        qCritical() << e.what();
        return 1;
    }
}
