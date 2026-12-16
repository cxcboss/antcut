#include "core/diagnostics.h"
#include "media/mediaengine.h"
#include "studio.h"
#include "update.h"
#include "platform/titlebar.h"
#include <QCommandLineParser>
#include <QDir>
#include <QElapsedTimer>
#include <QGuiApplication>
#include <QLockFile>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QScopeGuard>
#include <QStandardPaths>
#include <QSysInfo>
#include <QTimer>
#include <cstdio>

int main(int argc, char **argv) {
    QGuiApplication::setOrganizationName("剪辑蚁");
    QGuiApplication::setApplicationName("剪辑蚁");
    QGuiApplication::setApplicationVersion(ANT_VERSION);
    QGuiApplication app(argc, argv);
    app.setQuitOnLastWindowClosed(true);
    QCommandLineParser args;
    args.addHelpOption();
    args.addVersionOption();
    args.addOption({"data-dir", "指定草稿与素材分析目录", "directory"});
    args.addOption({"open-project", "打开资料库中指定的项目", "id"});
    args.addOption({"open-media", "新建草稿并导入视频", "file"});
    args.addOption({"no-auto-update-check", "本次启动不自动检查更新"});
    args.process(app);
    QString dir = args.value("data-dir");
    Diagnostics::Session diagnostics(Diagnostics::logDirectory(dir));
    const QString launchTarget = args.isSet("open-project") ? "project" : args.isSet("open-media") ? "media" : "home";
    Diagnostics::record("app.started", {{"version", ANT_VERSION}, {"build", ANT_BUILD}, {"qt", qVersion()},
                         {"os", QSysInfo::productType()}, {"osVersion", QSysInfo::productVersion()},
                         {"arch", QSysInfo::currentCpuArchitecture()}, {"launchTarget", launchTarget}});
    int exitCode = 1;
    const auto logExit = qScopeGuard([&] { Diagnostics::record("app.stopped", {{"exitCode", exitCode}}); });
    QQuickStyle::setStyle("Basic");
    if (dir.isEmpty())
        dir = QDir(QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation)).filePath("剪辑蚁");
    if (!QDir().mkpath(dir)) {
        Diagnostics::record("app.start_failed", {{"reason", "library_directory_unavailable"}}, Diagnostics::Level::Error);
        qCritical("无法创建草稿目录");
        return exitCode;
    }
    QLockFile lock(QDir(dir).filePath("studio.lock"));
    lock.setStaleLockTime(0);
    if (!lock.tryLock(100)) {
        const auto reason = lock.error() == QLockFile::LockFailedError ? "library_locked" : "library_lock_unavailable";
        Diagnostics::record("app.start_failed", {{"reason", reason}}, Diagnostics::Level::Error);
        qCritical("这个资料库已在另一个剪辑蚁窗口使用");
        exitCode = 2;
        return exitCode;
    }
    // The library lock also prevents competing instances from cleaning up a session still writing here.
    diagnostics.pruneExpired();
    QTimer logCleanup;
    QObject::connect(&logCleanup, &QTimer::timeout, &app, [&] { diagnostics.pruneExpired(); });
    logCleanup.start(60 * 60 * 1000);
    QString startupStage = "studio";
    try {
        MediaEngine media;
        Studio studio(dir, &media);
        ReleaseUpdater updater(QStringLiteral(ANT_VERSION));
        registerMediaTypes();
        startupStage = "qml";
        QQmlApplicationEngine qml;
        qml.rootContext()->setContextProperty("studio", &studio);
        qml.rootContext()->setContextProperty("media", &media);
        qml.setInitialProperties({{"updateService", QVariant::fromValue(&updater)}});
        qml.load(QUrl("qrc:/ui/Main.qml"));
        if (qml.rootObjects().isEmpty()) {
            Diagnostics::record("app.start_failed", {{"reason", "qml_load_failed"}}, Diagnostics::Level::Error);
            return exitCode;
        }
        auto window = qobject_cast<QQuickWindow *>(qml.rootObjects().first());
        hideNativeTitle(window);
#ifdef Q_OS_MACOS
        studio.bindManualVideoSaveWindow(window);
#endif
        QMetaObject::Connection nextProjectFrame;
        const auto logViewFrame = [&](const QString &id, qint64 preparedMs, bool library) {
                QObject::disconnect(nextProjectFrame);
                QElapsedTimer sincePrepared;
                sincePrepared.start();
                nextProjectFrame = QObject::connect(window, &QQuickWindow::frameSwapped, &studio,
                    [&, id, preparedMs, sincePrepared, library] {
                        if (library ? studio.projectId().isEmpty() : studio.projectId() == id)
                            Diagnostics::record(library ? "project.library_frame_submitted" : "project.first_frame_submitted",
                                {{"projectId", Diagnostics::id(id)}, {"elapsedMs", preparedMs + sincePrepared.elapsed()}});
                    }, Qt::ConnectionType(Qt::QueuedConnection | Qt::SingleShotConnection));
                window->update();
        };
        if (window) {
            QObject::connect(&studio, &Studio::projectViewPrepared, window,
                             [&](const QString &id, qint64 elapsed) { logViewFrame(id, elapsed, false); });
            QObject::connect(&studio, &Studio::libraryViewPrepared, window,
                             [&](const QString &id, qint64 elapsed) { logViewFrame(id, elapsed, true); });
        }
        QTimer updateTimer;
        if (!args.isSet("no-auto-update-check")) {
            QTimer::singleShot(2500, &updater, &ReleaseUpdater::check);
            QObject::connect(&updateTimer, &QTimer::timeout, &updater, &ReleaseUpdater::check);
            updateTimer.start(6 * 60 * 60 * 1000);
        }
        QTimer trashCleanup;
        QObject::connect(&trashCleanup, &QTimer::timeout, &studio, &Studio::expireTrash);
        trashCleanup.start(60 * 1000);
        bool resumed = false;
        const auto restore = [&] {
            if (resumed) return;
            resumed = true;
            studio.resumeAfterOpen();
            studio.expireTrash();
        };
        if (window) QObject::connect(window, &QQuickWindow::frameSwapped, &studio, restore,
                                     Qt::ConnectionType(Qt::QueuedConnection | Qt::SingleShotConnection));
        QTimer::singleShot(500, &studio, restore);
        QTimer::singleShot(0, &studio, [&] {
            if (args.isSet("open-project"))
                studio.openProjectFromLibrary(args.value("open-project"));
            else if (args.isSet("open-media")) {
                const QString file = args.value("open-media");
                studio.newProject(QFileInfo(file).completeBaseName());
                studio.importUrls({QUrl::fromLocalFile(file)});
            }
        });
        Diagnostics::record("app.ready");
        startupStage = "event_loop";
        exitCode = app.exec();
        return exitCode;
    } catch (const std::exception &err) {
        Diagnostics::record("app.exception", {{"stage", startupStage},
                            {"reason", Diagnostics::errorCode(QString::fromUtf8(err.what()))}}, Diagnostics::Level::Error);
        qCritical("%s", err.what());
        return exitCode;
    }
}
