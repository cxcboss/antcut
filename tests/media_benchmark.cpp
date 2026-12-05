#include "mediaengine.h"

#include <QElapsedTimer>
#include <QFile>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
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
// Set ANT_BENCH_CAPTIONS to vary the number of captions on the same timeline (default: 1).
// Set ANT_BENCH_TIMELINE to a local project JSON covering the first 11 seconds of the benchmark.
// Reproduce the two 12-second inputs (use FPS/SIZE of 60/1920:1080 and 30/3840:2160):
// ffmpeg -f lavfi -i testsrc2=size=960x540:rate=FPS:duration=12 -vf scale=SIZE:flags=fast_bilinear
//        -c:v libx264 -preset ultrafast -g 240 -keyint_min 240 -sc_threshold 0 -threads 4 output.mp4
// A visible 960x540 Qt Quick surface exercises real scene graph submission.
namespace {
void check(bool ok, const QString &why) {
    if (!ok)
        throw std::runtime_error(why.toStdString());
}
qint64 until(const std::function<bool()> &condition, const QString &phase, int timeout = 18000) {
    QElapsedTimer clock;
    clock.start();
    while (!condition() && clock.elapsed() < timeout) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 3);
        QThread::msleep(1);
    }
    check(condition(), "timed out during " + phase);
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
        media.setPreviewLimit(qEnvironmentVariableIsSet("ANT_BENCH_LIMIT") ? qEnvironmentVariableIntValue("ANT_BENCH_LIMIT") : 1280);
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
        const auto captions = std::clamp(qEnvironmentVariableIntValue("ANT_BENCH_CAPTIONS", nullptr), 0, 200);
        const auto captionCount = qEnvironmentVariableIsSet("ANT_BENCH_CAPTIONS") ? captions : 1;
        QJsonArray clips{clip};
        for (int i = 0; i < captionCount; ++i) {
            const auto start = i * 11000 / captionCount;
            const auto length = (i + 1) * 11000 / captionCount - start;
            clips.append(QJsonObject{{"id", QString::number(i)}, {"track", "subtitle"},
                                     {"text", QStringLiteral("剪辑蚁 · 原生预览字幕 %1").arg(i + 1)},
                                     {"startMs", start}, {"durationMs", length},
                                     {"outlineEnabled", true}, {"outlineWidth", 3}});
        }
        QJsonObject doc{{"width", a["width"]},
                        {"height", a["height"]},
                        {"fps", fps},
                        {"assets", QJsonArray{a}},
                        {"clips", clips}};
        const auto timelineFile = qEnvironmentVariable("ANT_BENCH_TIMELINE");
        if (!timelineFile.isEmpty()) {
            QFile file(timelineFile);
            check(file.open(QIODevice::ReadOnly), "cannot open benchmark timeline");
            doc = QJsonDocument::fromJson(file.readAll()).object();
            check(doc["clips"].isArray() && doc["assets"].isArray(), "invalid benchmark timeline");
            fps = doc["fps"].toInt(fps);
        }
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
        QList<qint64> playbackGaps;
        QElapsedTimer swapClock;
        QObject::connect(&window, &QQuickWindow::frameSwapped, &app, [&] {
            ++swaps;
            if (swapClock.isValid()) playbackGaps.append(swapClock.restart());
        }, Qt::QueuedConnection);
        window.show();
        until([&] { return swaps > 0; }, "window presentation");
        int delivered = 0;
        QObject::connect(&media, &MediaEngine::frameChanged, [&] { ++delivered; });
        QString error;
        QObject::connect(&media, &MediaEngine::mediaError, [&](QString message) { error = message; });
        QElapsedTimer timer;
        timer.start();
        media.setTimeline(doc);
        const auto setup = timer.elapsed();
        // setTimeline first clears the old frame. The next signal carries the decoded frame.
        until([&] { return delivered >= 2 || !error.isEmpty(); }, "first video frame");
        check(error.isEmpty(), error);
        qint64 decoded = timer.elapsed();
        int lastSwap = swaps;
        until([&] { return swaps > lastSwap; }, "video presentation");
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
        swapClock.start();
        media.playPause();
        until([&] {
            peak = std::max(peak, footprintMiB());
            return media.positionMs() >= 4000;
        }, "playback clock");
        double wall = timer.elapsed() / 1000.0, cpu = (cpuSeconds() - initialCpu) / wall * 100;
        swapClock.invalidate();
        check(!playbackGaps.isEmpty(), "no window updates during playback");
        qInfo() << "playback frame gap P95/max ms" << percentile(playbackGaps, .95)
                << *std::max_element(playbackGaps.begin(), playbackGaps.end());
        int frames = delivered - firstFrame, presents = swaps - firstSwap;
        const bool metalDuringPlayback = surface->property("nativeTextureActive").toBool();
        media.playPause();
        QList<qint64> hover;
        qint64 hoverTime = -1;
        int hoverFrames = 0;
        QObject::connect(&media, &MediaEngine::hoverFrameReady, [&](qint64 at) {
            hoverTime = at;
            ++hoverFrames;
        });
        for (qint64 t : {5700, 1190, 7300, 3480, 6830, 2010}) {
            hoverTime = -1;
            timer.restart();
            media.hoverPreview(t);
            until([&] { return hoverTime >= 0; }, "hover preview");
            hover.append(timer.elapsed());
        }
        media.clearHoverPreview();
        QList<qint64> seeks, bursts;
        for (qint64 t : {9800, 1100, 6300, 2800, 8100, 3200, 4700, 700, 9000, 5500, 1500, 7400}) {
            firstFrame = delivered;
            timer.restart();
            media.seek(t);
            until([&] { return delivered > firstFrame; }, "seek presentation");
            seeks.append(timer.elapsed());
        }
        for (int i = 0; i < 6; ++i) {
            for (int j = 0; j < 12; ++j) {
                media.seek((i * 1913 + j * 719) % 10500);
                QElapsedTimer gap;
                gap.start();
                until([&] { return gap.elapsed() >= 8; }, "drag interval");
            }
            firstFrame = delivered;
            timer.restart();
            media.seek(500 + i * 1500);
            until([&] { return delivered > firstFrame; }, "seek presentation");
            bursts.append(timer.elapsed());
        }
        const int beforeScrub = hoverFrames;
        const int beforeScrubSwaps = swaps;
        media.beginScrub();
        for (int i = 0; i < 40; ++i) {
            const qint64 target = 500 + i * 243;
            media.scrubTo(target);
            check(media.positionMs() == target, "dragged playhead did not follow the pointer");
            QElapsedTimer gap;
            gap.start();
            until([&] { return gap.elapsed() >= 10; }, "continuous drag interval");
        }
        const int imagesDuringDrag = hoverFrames - beforeScrub;
        const int swapsDuringDrag = swaps - beforeScrubSwaps;
        check(imagesDuringDrag > 0, "no preview frames while scrubbing");
        media.endScrub();
        firstFrame = delivered;
        timer.restart();
        until([&] { return delivered > firstFrame; }, "precise frame after releasing drag");
        qInfo().noquote() << QString("continuous scrub: 40 moves @ 10 ms, %1 preview frames / %2 scene swaps, final frame %3 ms")
            .arg(imagesDuringDrag).arg(swapsDuringDrag).arg(timer.elapsed());
        if (timelineFile.isEmpty() && captionCount > 0) {
            auto edited = doc;
            auto parkedClips = clips;
            const qsizetype index = 1 + media.positionMs() * captionCount / 11000;
            auto caption = parkedClips.at(index).toObject();
            QList<qint64> edits;
            for (int i = 0; i < 12; ++i) {
                caption["text"] = QStringLiteral("更新当前字幕 %1").arg(i);
                parkedClips.replace(index, caption);
                edited["clips"] = parkedClips;
                const auto previous = delivered;
                timer.restart();
                media.setTimeline(edited, true);
                check(delivered == previous + 1, "edited caption was not published immediately");
                edits.append(timer.elapsed());
            }
            qInfo().noquote() << QString("caption edit P50/P95 %1/%2 ms (n=12)")
                .arg(percentile(edits, .5)).arg(percentile(edits, .95));
        } else if (!timelineFile.isEmpty()) {
            auto edited = doc;
            auto editedClips = doc["clips"].toArray();
            auto picture = editedClips.at(0).toObject();
            QList<qint64> edits, results;
            for (int i = 0; i < 5; ++i) {
                picture["brightness"] = 10 + i * 2;
                editedClips.replace(0, picture);
                edited["clips"] = editedClips;
                const int previous = delivered;
                timer.restart();
                media.setTimeline(edited, true);
                edits.append(timer.elapsed());
                until([&] { return delivered > previous; }, "adjustment preview");
                results.append(timer.elapsed());
            }
            qInfo() << "adjustment synchronous P50/P95 ms" << percentile(edits, .5) << percentile(edits, .95)
                    << "frame latency P50/P95 ms" << percentile(results, .5) << percentile(results, .95);
        }
        const auto finalClips = doc["clips"].toArray();
        qInfo().noquote() << QString("captions %1, timeline setup %2 ms, hover P50/P95 %3/%4 ms")
            .arg(std::count_if(finalClips.constBegin(), finalClips.constEnd(),
                              [](const auto &entry) { return entry.toObject()["track"] == "subtitle"; }))
            .arg(setup).arg(percentile(hover, .5)).arg(percentile(hover, .95));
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
                   .arg(metalDuringPlayback);
        surface->setParentItem(nullptr);
        surface.reset();
        window.close();
        return 0;
    } catch (const std::exception &e) {
        qCritical() << e.what();
        return 1;
    }
}
