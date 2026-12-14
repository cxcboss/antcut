// Independent native hover qualification. No OS window activation, clipboard,
// user project or QML event synthesis: keyboard_flow retains its own oracle.
#include "media/mediaengine.h"
#include "studio.h"
#include <QCryptographicHash>
#include <QElapsedTimer>
#include <QFile>
#include <QGuiApplication>
#include <QProcess>
#include <QSettings>
#include <QTemporaryDir>
#include <QUrl>
#include <QDebug>
#include <QTimer>
#include <QtTest/QTest>
#include <memory>
#include <stdexcept>

namespace {
void check(bool ok, const char *reason) {
    if (!ok) throw std::runtime_error(reason);
}
QByteArray digest(const QString &path) {
    QFile f(path);
    check(f.open(QIODevice::ReadOnly), "read synthetic source");
    return QCryptographicHash::hash(f.readAll(), QCryptographicHash::Sha256);
}
struct Frames {
    QList<qint64> times;
    QList<qint64> arrivalMs;
    QElapsedTimer clock;
    void start() { times.clear(); arrivalMs.clear(); clock.restart(); }
    void record(qint64 ms) {
        times.append(ms); arrivalMs.append(clock.elapsed());
        qInfo() << "NATIVE_HOVER_FRAME" << ms << "elapsedMs" << arrivalMs.last();
    }
};
void waitForFrame(Frames &f) {
    while (f.times.isEmpty() && f.clock.elapsed() < 1000)
        QTest::qWait(10);
}
void exactHover(MediaEngine &m, const Frames &f, qint64 requested, qint64 parked) {
    check(!f.times.isEmpty() && f.arrivalMs.first() <= 1000, "native hover frame within original one-second gate");
    check(qAbs(f.times.last()-requested)<=40 && qAbs(m.hoverPositionMs()-requested)<=40,
          "actual native frame time matches request");
    check(m.positionMs()==parked && !m.playing() && m.hasPreviewFrame(), "hover preserves parked playhead and shows decoded frame");
}
}
int main(int argc, char **argv) {
    QGuiApplication app(argc, argv);
    QTemporaryDir sandbox;
    QCoreApplication::setOrganizationName("AntNativeHoverDeliveryTest");
    QCoreApplication::setApplicationName("native-hover-delivery");
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, sandbox.path());
    try {
        check(QGuiApplication::platformName()=="offscreen", "offscreen only");
        check(sandbox.isValid(), "isolated temporary test directory");
        const QString movie=sandbox.filePath("synthetic.mp4");
        check(QProcess::execute("ffmpeg", {"-v","error","-f","lavfi","-i",
            "testsrc2=size=192x108:rate=25:duration=2","-c:v","libx264",movie})==0,
            "synthetic two-second native source");
        const QByteArray sourceHash=digest(movie);
        MediaEngine studioMedia;
        Studio studio(sandbox.path(), &studioMedia);
        studio.newProject("Native hover synthetic");
        studio.importUrls({QUrl::fromLocalFile(movie)});
        for(int n=0;n<100 && studio.project().value("clips").toList().isEmpty();++n) QTest::qWait(40);
        check(studio.project().value("clips").toList().size()==1,"actual source imported");
        studio.perform("subtitle",{{"text","验收"},{"startMs",0},{"durationMs",1500}});
        const auto doc=QJsonObject::fromVariantMap(studio.project());
        // Freeze the actual imported document into an independent native
        // engine: asynchronous Studio proxy discovery cannot reinstall the
        // timeline during this hover delivery test.
        MediaEngine media;
        media.setTimeline(doc);
        check(media.durationMs()==2000 && !media.preparingTimeline(),"native timeline installed");
        media.seek(300);
        Frames frames;
        QObject::connect(&media,&MediaEngine::hoverFrameReady,&app,[&](qint64 ms){frames.record(ms);});
        frames.start(); media.hoverPreview(840); waitForFrame(frames);
        exactHover(media,frames,840,300);
        qInfo()<<"NATIVE_HOVER_PROCESS_EVENTS_PASS";

        // Independently exercise the real Qt application's event dispatcher.
        // Completion is still subject to the original 1s frame signal gate.
        media.clearHoverPreview(); frames.start();
        QTimer kickoff, deadline;
        kickoff.setSingleShot(true); deadline.setSingleShot(true);
        QObject::connect(&kickoff,&QTimer::timeout,&app,[&]{
            frames.start(); media.hoverPreview(1200);
        });
        QObject::connect(&deadline,&QTimer::timeout,&app,&QCoreApplication::quit);
        kickoff.start(0); deadline.start(1000);
        app.exec();
        exactHover(media,frames,1200,300);
        qInfo()<<"NATIVE_HOVER_EVENT_LOOP_PASS";

        // Repeated uncached native targets are cancelled before/after the
        // generator timer according to real scheduling. Never permit a
        // callback from an older generation after clear or seek.
        for (qint64 target : {qint64(1480),qint64(1600),qint64(1760)}) {
            media.clearHoverPreview(); frames.start();
            media.hoverPreview(target);
            QTest::qWait(25);
            media.clearHoverPreview();
            const auto before=frames.times.size();
            QTest::qWait(150);
            check(frames.times.size()==before && media.hoverPositionMs()==-1 && media.positionMs()==300,
                  "clear cancels late hover and preserves parked playhead");
        }
        frames.start(); media.hoverPreview(1000); QTest::qWait(25); media.seek(460);
        const auto afterSeek=frames.times.size();
        QTest::qWait(150);
        check(media.positionMs()==460 && media.hoverPositionMs()==-1 && frames.times.size()==afterSeek,
              "seek invalidates stale native hover");
        frames.start(); media.hoverPreview(1120); waitForFrame(frames);
        exactHover(media,frames,1120,460);
        media.clearHoverPreview(); frames.start();
        media.hoverPreview(680); QTest::qWait(25); media.playPause();
        check(media.playing() && media.hoverPositionMs()==-1,"play clears native hover");
        const auto playingCount=frames.times.size();
        media.hoverPreview(920); QTest::qWait(150);
        check(media.playing() && media.hoverPositionMs()==-1 && frames.times.size()==playingCount,
              "no hover publication during playback");
        media.playPause();
        check(!media.playing(),"pause stops playback");
        media.stop();
        check(!media.playing() && media.positionMs()==0 && media.hoverPositionMs()==-1,"stop clears and parks");
        qInfo()<<"NATIVE_HOVER_STALE_SEEK_PLAY_STOP_PASS";

        // Native receiver destruction while a hover is queued or in flight.
        // Runtime timing is not assumed; no signal may follow destruction.
        for(int n=0;n<3;++n) {
            auto fresh=std::make_unique<MediaEngine>();
            fresh->setTimeline(doc);
            check(fresh->durationMs()==2000,"fresh native engine timeline");
            int retired=0;
            QObject::connect(fresh.get(),&MediaEngine::hoverFrameReady,&app,[&](qint64 at){
                ++retired; qInfo()<<"NATIVE_HOVER_RETIRING_FRAME"<<at;
            });
            fresh->hoverPreview(900+n*120); QTest::qWait(n==0?0:25); fresh.reset();
            const int atDestroy=retired; QTest::qWait(150);
            check(retired==atDestroy,"retired engine must not publish native frames");
        }
        check(digest(movie)==sourceHash,"synthetic source SHA unchanged");
        qInfo()<<"NATIVE_HOVER_DESTROY_SOURCE_PASS";
        return 0;
    } catch(const std::exception &e) {
        qCritical()<<"Native hover delivery failed:"<<e.what(); return 1;
    }
}
