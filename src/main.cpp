#include "media/mediaengine.h"
#include "studio.h"
#include "update.h"
#include "platform/titlebar.h"
#include <QCommandLineParser>
#include <QDir>
#include <QGuiApplication>
#include <QLockFile>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QStandardPaths>
#include <QTimer>
#include <cstdio>

int main(int argc, char **argv) {
    QGuiApplication::setOrganizationName("剪辑蚁");
    QGuiApplication::setApplicationName("剪辑蚁");
    QGuiApplication::setApplicationVersion(ANT_VERSION);
    QGuiApplication app(argc, argv);
    QQuickStyle::setStyle("Basic");
    QCommandLineParser args;
    args.addHelpOption();
    args.addVersionOption();
    args.addOption({"data-dir", "指定草稿与素材分析目录", "directory"});
    args.addOption({"open-project", "打开资料库中指定的项目", "id"});
    args.addOption({"open-media", "新建草稿并导入视频", "file"});
    args.process(app);
    QString dir = args.value("data-dir");
    if (dir.isEmpty())
        dir = QDir(QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation)).filePath("剪辑蚁");
    QDir().mkpath(dir);
    QLockFile lock(QDir(dir).filePath("studio.lock"));
    lock.setStaleLockTime(0);
    if (!lock.tryLock(100)) {
        qCritical("这个资料库已在另一个剪辑蚁窗口使用");
        return 2;
    }
    try {
        MediaEngine media;
        Studio studio(dir, &media);
        ReleaseUpdater updater(QStringLiteral(ANT_VERSION));
        registerMediaTypes();
        QQmlApplicationEngine qml;
        qml.rootContext()->setContextProperty("studio", &studio);
        qml.rootContext()->setContextProperty("media", &media);
        qml.setInitialProperties({{"updateService", QVariant::fromValue(&updater)}});
        qml.load(QUrl("qrc:/ui/Main.qml"));
        if (qml.rootObjects().isEmpty())
            return 1;
        auto window = qobject_cast<QQuickWindow *>(qml.rootObjects().first());
        hideNativeTitle(window);
        QTimer::singleShot(2500, &updater, &ReleaseUpdater::check);
        QTimer updateTimer;
        QObject::connect(&updateTimer, &QTimer::timeout, &updater, &ReleaseUpdater::check);
        updateTimer.start(6 * 60 * 60 * 1000);
        bool resumed = false;
        const auto restore = [&] {
            if (resumed) return;
            resumed = true;
            studio.resumeAfterOpen();
        };
        if (window) QObject::connect(window, &QQuickWindow::frameSwapped, &studio, restore,
                                     Qt::ConnectionType(Qt::QueuedConnection | Qt::SingleShotConnection));
        QTimer::singleShot(500, &studio, restore);
        QTimer::singleShot(0, &studio, [&] {
            if (args.isSet("open-project"))
                studio.openProject(args.value("open-project"));
            else if (args.isSet("open-media")) {
                const QString file = args.value("open-media");
                studio.newProject(QFileInfo(file).completeBaseName());
                studio.importUrls({QUrl::fromLocalFile(file)});
            }
        });
        return app.exec();
    } catch (const std::exception &err) {
        qCritical("%s", err.what());
        return 1;
    }
}
