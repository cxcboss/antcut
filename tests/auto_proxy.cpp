#include "core/store.h"
#include "media/mediaengine.h"
#include "studio.h"
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QGuiApplication>
#include <QProcess>
#include <QTemporaryDir>
#include <QThread>
#include <QUrl>
#include <cstdlib>
#include <functional>
#include <sys/file.h>

namespace {
void check(bool ok, const QString &detail) {
    if (!ok)
        throw std::runtime_error(detail.toStdString());
}
QByteArray run(QString name, QStringList args) {
    QProcess process;
    process.start(name, args);
    check(process.waitForFinished(60000) && process.exitCode() == 0,
          name + " " + QString::fromUtf8(process.readAllStandardError()));
    return process.readAllStandardOutput();
}
void waitFor(const QString &label, const std::function<bool()> &predicate) {
    QElapsedTimer timer;
    timer.start();
    while (!predicate()) {
        check(timer.elapsed() < 60000, label);
        QCoreApplication::processEvents(QEventLoop::AllEvents, 15);
        QThread::msleep(3);
    }
}
QVariantMap firstAsset(const Studio &studio) {
    auto assets = studio.project()["assets"].toList();
    return assets.isEmpty() ? QVariantMap{} : assets.first().toMap();
}
QString ready(const Studio &studio) {
    waitFor("automatic proxy never became ready", [&] {
        auto asset = firstAsset(studio);
        check(asset["proxyState"] != "failed", asset["proxyError"].toString());
        return asset["proxyState"] == "ready";
    });
    return firstAsset(studio)["proxyPath"].toString();
}
QByteArray digest(const QString &name) {
    QFile f(name);
    check(f.open(QIODevice::ReadOnly), name);
    return QCryptographicHash::hash(f.readAll(), QCryptographicHash::Sha256);
}
QByteArray pixels(const QString &path) {
    return run("ffmpeg", {"-v", "error", "-ss", "0.8", "-i", path, "-vf",
                          "scale=2160:3840,crop=128:128:1000:1800,format=gray", "-frames:v", "1", "-f",
                          "rawvideo", "-"});
}
double error(const QByteArray &a, const QByteArray &b) {
    check(a.size() == 128 * 128 && b.size() == a.size(), "reference patch shape");
    double sum = 0;
    for (qsizetype i = 0; i < a.size(); ++i)
        sum += std::abs(int(uchar(a[i])) - int(uchar(b[i])));
    return sum / a.size();
}
} // namespace
int main(int argc, char **argv) {
    QGuiApplication app(argc, argv);
    try {
        if (argc == 4 && app.arguments()[1] == "--abrupt") {
            const QString library = app.arguments()[2], source = app.arguments()[3];
            MediaEngine media;
            Studio studio(library, &media);
            Store db(library);
            studio.newProject("进程中断测试");
            studio.importUrls({QUrl::fromLocalFile(source)});
            waitFor("child never entered encoding", [&] {
                return firstAsset(studio)["proxyState"] == "encoding" &&
                       db.count("pendingPreviewProxies") == 1;
            });
            // Exit without destructors, exactly as an externally terminated app does.
            std::_Exit(79);
        }
        QTemporaryDir temp;
        check(temp.isValid(), "temporary directory");
        QString movie = temp.filePath("4k.mp4"), source = temp.filePath("portrait.mp4");
        run("ffmpeg", {"-v",        "error",
                       "-f",        "lavfi",
                       "-i",        "color=black:size=3840x2160:rate=15:duration=2.4",
                       "-f",        "lavfi",
                       "-i",        "sine=frequency=330:duration=2.4",
                       "-vf",       "drawgrid=w=4:h=4096:t=2:c=white",
                       "-c:v",      "libx264",
                       "-preset",   "ultrafast",
                       "-c:a",      "aac",
                       "-shortest", movie});
        run("ffmpeg", {"-v", "error", "-display_rotation", "90", "-i", movie, "-c", "copy", source});
        const auto originalHash = digest(source);
        const auto library = temp.filePath("library");
        QString project, target;
        QDateTime mtime;
        {
            MediaEngine media;
            Studio studio(library, &media);
            Store db(library);
            studio.newProject("A");
            project = studio.project()["id"].toString();
            target = MediaEngine::proxyFilePath(source, library + "/proxies");
            // Delay this specific job at its file lock, so the first paused seek
            // is guaranteed to occur before the preview swaps to its proxy.
            QDir().mkpath(QFileInfo(target).absolutePath());
            QFile lock(target + ".lock");
            check(lock.open(QIODevice::ReadWrite) && ::flock(lock.handle(), LOCK_EX) == 0, "hold encoder");
            studio.importUrls({QUrl::fromLocalFile(source)});
            waitFor("no queued automatic encode",
                    [&] { return firstAsset(studio)["proxyState"] == "encoding"; });
            auto history = studio.history();
            check(history.size() == 1 && db.count("pendingPreviewProxies") == 1, "history/pending at import");
            media.seek(800);
            ::flock(lock.handle(), LOCK_UN);
            check(ready(studio) == target, "unexpected cache location");
            check(media.positionMs() == 800 && !media.playing(), "proxy activation moved paused playhead");
            check(studio.history() == history && db.count("pendingPreviewProxies") == 0,
                  "background encoding entered history or failed to dequeue");
            mtime = QFileInfo(target).lastModified();
            auto proxy = MediaEngine::probe(target);
            check(proxy["width"] == 720 && proxy["height"] == 1280,
                  "4K rotated proxy failed 1280 long-edge limit");
            QString out = temp.filePath("finished.mp4"), exportError;
            bool done = false;
            QObject::connect(&media, &MediaEngine::exportFinished, [&](QString, QString e) {
                done = true;
                exportError = e;
            });
            studio.exportTo(QUrl::fromLocalFile(out));
            waitFor("original export timeout", [&] { return done; });
            check(exportError.isEmpty(), exportError);
            auto info = MediaEngine::probe(out);
            check(info["width"] == 2160 && info["height"] == 3840 && info["hasAudio"].toBool(),
                  "UHD orientation or original audio lost");
            const auto src = pixels(source), finished = pixels(out), low = pixels(target);
            double originalError = error(src, finished), proxyError = error(src, low);
            qInfo() << "portrait export 2160x3840; proxy 720x1280; UHD fine-detail MAE export/proxy"
                    << originalError << proxyError;
            check(originalError < proxyError * .4 && proxyError > 30, "export appears upscaled from proxy");
            studio.newProject("B");
            studio.importUrls({QUrl::fromLocalFile(source)});
            check(ready(studio) == target && QFileInfo(target).lastModified() == mtime,
                  "cross-project proxy reencoded");
            studio.undo();
            check(studio.project()["assets"].toList().isEmpty(), "background work consumed undo");
            studio.redo();
            check(ready(studio) == target, "redo failed to reuse proxy");
        }
        {
            MediaEngine media;
            Studio studio(library, &media);
            Store db(library);
            studio.resumeAfterOpen();
            studio.openProject(project);
            check(ready(studio) == target && QFileInfo(target).lastModified() == mtime,
                  "reopen reencoded proxy");
            check(db.count("pendingPreviewProxies") == 0, "pending queue on reopen");
        }
        const auto crashLib = temp.filePath("crash-library");
        const auto crashTarget = MediaEngine::proxyFilePath(source, crashLib + "/proxies");
        QDir().mkpath(QFileInfo(crashTarget).absolutePath());
        QFile crashLock(crashTarget + ".lock");
        check(crashLock.open(QIODevice::ReadWrite) && ::flock(crashLock.handle(), LOCK_EX) == 0,
              "crash fixture lock");
        QProcess child;
        child.start(app.applicationFilePath(), {"--abrupt", crashLib, source});
        check(child.waitForFinished(60000) && child.exitCode() == 79,
              "crash fixture failed: " + QString::fromUtf8(child.readAllStandardError()));
        ::flock(crashLock.handle(), LOCK_UN);
        Store recovered(crashLib);
        check(recovered.count("pendingPreviewProxies") == 1, "interrupted work missing from durable queue");
        MediaEngine media;
        Studio studio(crashLib, &media);
        studio.resumeAfterOpen();
        waitFor("interrupted proxy not recovered", [&] {
            return recovered.count("pendingPreviewProxies") == 0 && QFileInfo::exists(crashTarget);
        });
        {
            const auto retryLibrary = temp.filePath("retry-library");
            MediaEngine retryMedia;
            Studio retry(retryLibrary, &retryMedia);
            // A regular file at the cache directory simulates a recoverable
            // storage error without depending on user permissions.
            QFile blocked(retryLibrary + "/proxies");
            check(blocked.open(QIODevice::WriteOnly), "create cache obstruction");
            blocked.close();
            retry.newProject("重试");
            retry.importUrls({QUrl::fromLocalFile(source)});
            waitFor("missing failed proxy state",
                    [&] { return firstAsset(retry)["proxyState"] == "failed"; });
            check(!firstAsset(retry)["proxyError"].toString().isEmpty(), "empty failure reason");
            check(blocked.remove(), "remove cache obstruction");
            retryMedia.seek(100);
            retryMedia.playPause();
            waitFor("source playback before retry", [&] { return retryMedia.positionMs() > 230; });
            auto playingAt = retryMedia.positionMs();
            retry.retryProxy(firstAsset(retry)["id"].toString());
            check(QFileInfo::exists(ready(retry)), "retry did not regenerate preview");
            check(retryMedia.playing() && retryMedia.positionMs() >= playingAt,
                  "proxy completion interrupted active source playback");
            retryMedia.playPause();
            auto pausedAt = retryMedia.positionMs();
            waitFor("no paused proxy frame after playback", [&] { return !retryMedia.previewFrame().isNull(); });
            check(!retryMedia.playing() && retryMedia.positionMs()==pausedAt,"switch on pause moved playhead");
            check(retry.history().size() == 1, "retry created undo entry");
        }
        check(digest(source) == originalHash, "input file was modified");
        qInfo() << "automatic proxy: import, history, cross-project cache, paused playhead, restart, abrupt "
                   "exit and original export passed";
    } catch (const std::exception &e) {
        qCritical() << e.what();
        return 1;
    }
}
