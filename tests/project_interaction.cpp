// Measures the normal editor window on a disposable library. An optional JSON
// fixture supplies a real project's document. Source media is only read.
#include "core/edits.h"
#include "media/mediaengine.h"
#include "studio.h"
#include <QElapsedTimer>
#include <QFile>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QSettings>
#include <QTemporaryDir>
#include <QTest>

static QQuickItem *itemNamed(QQuickItem *parent, const QString &name) {
    if (parent->objectName() == name) return parent;
    for (auto child : parent->childItems())
        if (auto found = itemNamed(child, name)) return found;
    return nullptr;
}

static void present(QQuickWindow *window) {
    // Grabbing the window synchronizes pending layout, bindings and rendering.
    QCoreApplication::processEvents(QEventLoop::AllEvents, 1);
    if (window->grabWindow().isNull()) throw std::runtime_error("editor frame unavailable");
}

int main(int argc, char **argv) {
    QGuiApplication app(argc, argv);
    QTemporaryDir sandbox;
    if (!sandbox.isValid()) return 1;
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, sandbox.path());
    QGuiApplication::setOrganizationName("AntCut-test");
    QGuiApplication::setApplicationName("project-interaction");
    QQuickStyle::setStyle("Basic");
    registerMediaTypes();
    try {
        auto doc = Edit::newDocument("响应测试");
        if (argc > 1 && !QString::fromLocal8Bit(argv[1]).toInt()) {
            QFile f(QString::fromLocal8Bit(argv[1]));
            if (!f.open(QIODevice::ReadOnly)) return 1;
            doc = QJsonDocument::fromJson(f.readAll()).object();
            if (doc.value("id").toString().isEmpty()) return 1;
        } else {
            const int count = argc > 1 ? QString::fromLocal8Bit(argv[1]).toInt() : 1000;
            QJsonArray assets;
            for (int i = 0; i < count; ++i)
                assets.append(QJsonObject{{"id", QString::number(i)}, {"kind", "text"},
                                         {"name", QString("素材 %1").arg(i)}, {"durationMs", 2000}});
            doc["assets"] = assets;
            Edit::apply(doc, "subtitle", {{"text", "测试"}, {"startMs", 0}, {"durationMs", 1000}});
        }
        Store seed(sandbox.path());
        seed.saveDocument(doc);
        const int completedJobs = qBound(0, qEnvironmentVariableIntValue("ANT_BENCH_COMPLETED_JOBS"), 20000);
        seed.transaction([&] {
            for (int i = 0; i < completedJobs; ++i) {
                const auto id = QString("old-job-%1").arg(i);
                const QJsonObject row{{"id", id}, {"status", "completed"}, {"projectId", doc.value("id")},
                                      {"scope", doc.value("id")}, {"createdAt", "2025-01-02T00:00:00Z"}};
                seed.put("jobs", id, row);
                seed.put("jobHeads", id, row);
            }
        });
        MediaEngine media;
        Studio studio(sandbox.path(), &media);
        QQmlApplicationEngine qml;
        qml.rootContext()->setContextProperty("studio", &studio);
        qml.rootContext()->setContextProperty("media", &media);
        qml.load(QUrl::fromLocalFile(QStringLiteral(ANT_UI_SOURCE_DIR "/Main.qml")));
        if (qml.rootObjects().isEmpty()) return 1;
        auto window = qobject_cast<QQuickWindow *>(qml.rootObjects().first());
        if (!window || !QTest::qWaitForWindowExposed(window)) return 1;
        present(window);
        QElapsedTimer timer;
        timer.start();
        studio.openProject(doc.value("id").toString());
        present(window);
        const auto openMs = timer.restart();
        auto tab = itemNamed(window->contentItem(), "binTab-转场");
        if (!tab) throw std::runtime_error("missing transition tab");
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
                          tab->mapToScene(tab->boundingRect().center()).toPoint());
        present(window);
        const auto tabMs = timer.restart();
        if (studio.panel() != "转场") throw std::runtime_error("editor tab failed");
        const int catalogBeforeEdit = studio.assetCatalogRevision();
        studio.perform("addMarker", {{"atMs", 0}, {"name", "性能验收"}});
        present(window);
        const auto editMs = timer.elapsed();
        if (studio.project().value("revision").toLongLong() != doc.value("revision").toInteger() + 1)
            throw std::runtime_error("marker did not commit");
        if (studio.assetCatalogRevision() != catalogBeforeEdit)
            throw std::runtime_error("marker invalidated the media catalogue");
        timer.restart();
        studio.undo();
        present(window);
        const auto undoMs = timer.restart();
        studio.redo();
        present(window);
        const auto redoMs = timer.elapsed();
        if (studio.project().value("markers").toList().isEmpty()) throw std::runtime_error("redo lost marker");
        qInfo() << "completedJobs" << completedJobs << "assets" << doc.value("assets").toArray().size() << "clips" << doc.value("clips").toArray().size()
                << "openFrameMs" << openMs << "tabFrameMs" << tabMs << "savedEditFrameMs" << editMs
                << "undoFrameMs" << undoMs << "redoFrameMs" << redoMs;
        return 0;
    } catch (const std::exception &e) {
        qCritical() << e.what();
        return 1;
    }
}
