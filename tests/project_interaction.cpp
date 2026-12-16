// Measures the normal editor window on a disposable library. An optional JSON
// fixture supplies a real project's document. Source media is only read.
#include "core/edits.h"
#include "core/diagnostics.h"
#include "media/mediaengine.h"
#include "studio.h"
#include <QDir>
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

static void check(bool condition, const char *message) {
    if (!condition) throw std::runtime_error(message);
}

static QPoint itemCenter(QQuickWindow *window, const QString &name) {
    const auto item = itemNamed(window->contentItem(), name);
    check(item && item->isVisible() && item->isEnabled(), "navigation control not available");
    return item->mapToScene({item->width() / 2, item->height() / 2}).toPoint();
}

struct NavigationTiming {
    double handlerMs;
    double acknowledgedMs;
    double controlsMs;
    double previewMs;
};

static NavigationTiming navigate(QQuickWindow *window, MediaEngine &media,
                                 const std::function<void()> &click, const std::function<bool()> &acknowledged,
                                 const std::function<bool()> &ready,
                                 bool expectPreview) {
    QElapsedTimer timer;
    double acknowledgement = -1, presented = -1, decoded = -1;
    const auto markPreview = [&] {
        if (decoded < 0 && media.hasPreviewFrame())
            decoded = timer.nsecsElapsed() / 1e6;
    };
    const auto frame = QObject::connect(window, &QQuickWindow::frameSwapped, window, [&] {
        const double elapsed = timer.nsecsElapsed() / 1e6;
        if (acknowledgement < 0 && acknowledged()) acknowledgement = elapsed;
        if (presented < 0 && ready()) presented = elapsed;
        if (expectPreview) markPreview();
    }, Qt::QueuedConnection);
    const auto preview = QObject::connect(&media, &MediaEngine::frameChanged, window, markPreview);
    timer.start();
    click();
    const double handler = timer.nsecsElapsed() / 1e6;
    if (expectPreview) markPreview();
    window->update();
    const bool success = QTest::qWaitFor([&] { return presented >= 0 && (!expectPreview || decoded >= 0); }, 10000);
    QObject::disconnect(frame);
    QObject::disconnect(preview);
    check(success, "navigation frame or media preview not ready");
    return {handler, acknowledgement, presented, expectPreview ? decoded : -1};
}

static bool logged(const QString &directory, const QString &name, const QString &projectId, const QString &reason) {
    const QDir logs(directory);
    for (const auto &path : logs.entryList({"AntCut-*.log"}, QDir::Files)) {
        QFile file(logs.filePath(path));
        if (!file.open(QIODevice::ReadOnly)) continue;
        while (!file.atEnd()) {
            const auto entry = QJsonDocument::fromJson(file.readLine()).object();
            const auto data = entry["data"].toObject();
            if (entry["event"] == name && data["projectId"].toString() == projectId && data["reason"].toString() == reason) return true;
        }
    }
    return false;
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
        const auto videoPath = qEnvironmentVariable("ANT_BENCH_VIDEO");
        if (argc > 1 && !QString::fromLocal8Bit(argv[1]).toInt()) {
            QFile f(QString::fromLocal8Bit(argv[1]));
            if (!f.open(QIODevice::ReadOnly)) return 1;
            doc = QJsonDocument::fromJson(f.readAll()).object();
            if (doc.value("id").toString().isEmpty()) return 1;
        } else {
            const int count = argc > 1 ? QString::fromLocal8Bit(argv[1]).toInt() : 1000;
            QJsonArray assets;
            const auto source = videoPath.isEmpty() ? QJsonObject{} : MediaEngine::probe(videoPath);
            const auto videoCount = source.isEmpty() ? 0 : qMin(count, 22);
            for (int i = 0; i < count; ++i) {
                auto asset = i < videoCount ? source : QJsonObject{{"kind", "text"}, {"durationMs", 2000}};
                asset["id"] = QString::number(i);
                asset["name"] = QString("素材 %1").arg(i);
                if (i < videoCount) {
                    const auto path = sandbox.filePath(QString("source-%1.mp4").arg(i));
                    check(QFile::copy(videoPath, path), "copy video fixture");
                    asset["path"] = path;
                }
                assets.append(asset);
            }
            doc["assets"] = assets;
            for (int i = 0; i < videoCount; ++i)
                Edit::apply(doc, "addClip", {{"assetId", QString::number(i)}, {"startMs", i * 1000}, {"durationMs", 1000}});
            if (videoCount == 0)
                Edit::apply(doc, "subtitle", {{"text", "测试"}, {"startMs", 0}, {"durationMs", 1000}});
        }
        const auto id = doc.value("id").toString();
        auto alternate = Edit::newDocument("响应测试备用项目");
        Edit::apply(alternate, "subtitle", {{"text", "另一个时间线"}, {"startMs", 0}, {"durationMs", 713}});
        const auto otherId = alternate.value("id").toString();
        auto offline = Edit::newDocument("原片待重连");
        const auto offlineId = offline.value("id").toString();
        offline["assets"] = QJsonArray{QJsonObject{{"id", "offline"}, {"kind", "image"}, {"durationMs", 3000},
                                                    {"path", sandbox.filePath("not-mounted.png")}}};
        Edit::apply(offline, "addClip", {{"assetId", "offline"}, {"durationMs", 1100}});
        const auto logDir = sandbox.filePath("logs");
        Diagnostics::Session diagnostics(logDir);
        Store seed(sandbox.path());
        seed.saveDocument(doc);
        seed.saveDocument(alternate);
        seed.saveDocument(offline);
        const int completedJobs = qBound(1, qEnvironmentVariableIntValue("ANT_BENCH_COMPLETED_JOBS"), 20000);
        const bool libraryTest = qEnvironmentVariableIsSet("ANT_LIBRARY_TEST");
        if (libraryTest) {
            for (int i=0; i<120; ++i) {
                auto key=QString("style-%1").arg(i);
                seed.put("styles",key,{{"id",key},{"name",key},{"writing","简洁自然"},{"pace","快节奏"}});
            }
        }
        seed.transaction([&] {
            for (int i = 0; i < completedJobs; ++i) {
                const auto id = QString("old-job-%1").arg(i);
                const QJsonObject row{{"id", id}, {"status", "completed"}, {"projectId", doc.value("id")},
                                      {"scope", doc.value("id")}, {"createdAt", "2025-01-02T00:00:00Z"}};
                auto job=row;
                if (libraryTest) job["batchId"]=QString("batch-%1").arg(i/10);
                seed.put("jobs", id, job);
                seed.put("jobHeads", id, job);
            }
            const QJsonObject manager{{"id", "manager-job"}, {"status", "paused"}, {"manager", true}, {"projectId", id},
                                      {"scope", "home"}, {"createdAt", "2026-01-02T00:00:00Z"}};
            seed.put("jobs", "manager-job", manager);
            seed.put("jobHeads", "manager-job", manager);
        });
        if (libraryTest) {
            seed.put("exports","old",{{"id","old"},{"status","completed"}});
            auto old = Edit::newDocument("expired");
            old["trashedAt"] = "2020-01-01T00:00:00.000Z";
            old["assets"] = QJsonArray{QJsonObject{{"path",sandbox.filePath("original.mp4")},{"kind","video"}}};
            QFile source(sandbox.filePath("original.mp4"));
            check(source.open(QIODevice::WriteOnly),"fixture source");
            source.write("original"); source.close();
            seed.saveDocument(old);
        }
        MediaEngine media;
        Studio studio(sandbox.path(), &media);
        if (libraryTest) {
            check(studio.sessionBatches().isEmpty() && studio.sessionExports().isEmpty(),"prior session leaked");
            studio.expireTrash();
            check(seed.count("projects")==3 && QFileInfo::exists(sandbox.filePath("original.mp4")),"expiry or source retention");
            check(!studio.changeLibraryProjects("trashProject",{id,"missing"}) &&
                  seed.get("projects",id)["trashedAt"].toString().isEmpty(),"partial deletion");
            studio.clearError();
        }
        QQmlApplicationEngine qml;
        qml.rootContext()->setContextProperty("studio", &studio);
        qml.rootContext()->setContextProperty("media", &media);
        qml.load(QUrl::fromLocalFile(QStringLiteral(ANT_UI_SOURCE_DIR "/Main.qml")));
        if (qml.rootObjects().isEmpty()) return 1;
        auto window = qobject_cast<QQuickWindow *>(qml.rootObjects().first());
        if (!window || !QTest::qWaitForWindowExposed(window)) return 1;
        present(window);
        const auto badge = itemNamed(window->contentItem(), "libraryProjectStatus-" + id);
        check(badge && badge->property("text").toString() == "已完成", "project badge included a manager job");
        QTest::qWait(qEnvironmentVariableIntValue("ANT_BENCH_IDLE_MS"));
        const auto clickControl = [&](const QString &name) {
            QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, itemCenter(window, name), 0);
        };
        if (libraryTest) {
            auto measure=[&](QString key,auto action){
                QElapsedTimer timer;
                timer.start();
                action();
                const auto handler=timer.nsecsElapsed()/1e6;
                present(window);
                qInfo()<<key<<handler<<timer.nsecsElapsed()/1e6;
            };
            auto library=itemNamed(window->contentItem(),"projectLibrary");
            auto picked=[&] {return library->property("pickedIds").value<QJSValue>().toVariant().toStringList();};
            auto center=itemCenter(window,"libraryProject-"+id);
            measure("menu",[&]{QTest::mouseClick(window,Qt::RightButton,Qt::NoModifier,center,0);});
            check(itemNamed(window->contentItem(),"trashSelection"),"project menu missing");
            QTest::keyClick(window,Qt::Key_Escape);
            present(window);
            measure("batch",[&]{clickControl("libraryNav-批量任务");});
            check(itemNamed(window->contentItem(),"sessionBatchList")->property("count").toInt()==0,"batch history visible");
            clickControl("libraryNav-导出");
            present(window);
            auto exports=itemNamed(window->contentItem(),"libraryExportList");
            check(exports && exports->property("count").toInt()==0,"export history visible");
            clickControl("libraryNav-全部项目");
            present(window);
            auto view=itemNamed(window->contentItem(),"libraryProjectList");
            const auto start=view->mapToScene(QPointF(-12,1)).toPoint();
            QTest::mousePress(window,Qt::LeftButton,Qt::NoModifier,start,0);
            QTest::mouseMove(window,start+QPoint(120,100),10);
            QTest::mouseRelease(window,Qt::LeftButton,Qt::NoModifier,start+QPoint(120,100),0);
            present(window);
            check(picked().size()==2,"marquee selection");
            QTest::mouseClick(window,Qt::LeftButton,Qt::NoModifier,start,0);
            QTest::mouseClick(window,Qt::LeftButton,Qt::ControlModifier,center,0);
            auto other=itemCenter(window,"libraryProject-"+otherId);
            QTest::mouseClick(window,Qt::LeftButton,Qt::ControlModifier,other,0);
            present(window);

            check(picked().size()==2,"modifier selection failed");
            measure("multi-menu",[&]{QTest::mouseClick(window,Qt::RightButton,Qt::NoModifier,center,0);});
            clickControl("favoriteSelection");
            present(window);
            check(seed.get("projects",id)["favorite"].toBool() && seed.get("projects",otherId)["favorite"].toBool(),
                  "group favorite");
            const auto menu=[&]{
                QTest::mouseClick(window,Qt::RightButton,Qt::NoModifier,itemCenter(window,"libraryProject-"+id),0);
                present(window);
            };
            menu();
            clickControl("attachSelection");
            present(window);
            check(studio.attachments().size()==2,"group attachment");
            auto search=itemNamed(window->contentItem(),"libraryProjectSearch");
            search->forceActiveFocus();
            search->setProperty("text","响应");
            QTest::keyClick(window,Qt::Key_A,Qt::ControlModifier);
            QTest::keyClick(window,Qt::Key_Backspace);
            present(window);
            check(search->property("text").toString().isEmpty() && picked().size()==2 &&
                  seed.get("projects",id)["trashedAt"].toString().isEmpty(),"search shortcuts leaked");
            menu();
            clickControl("trashSelection");
            present(window);
            check(!seed.get("projects",id)["trashedAt"].toString().isEmpty() &&
                  !seed.get("projects",otherId)["trashedAt"].toString().isEmpty() &&
                  seed.get("projects",offlineId)["trashedAt"].toString().isEmpty(),"wrong trash targets");
            clickControl("libraryNav-最近删除");
            present(window);
            QTest::keyClick(window,Qt::Key_A,Qt::ControlModifier);
            present(window);
            check(picked().size()==2,"select all trash");
            QTest::mouseClick(window,Qt::RightButton,Qt::NoModifier,itemCenter(window,"libraryProject-"+id),0);
            present(window);
            auto restore=window->findChild<QObject*>("libraryRestoreMenu");
            check(restore && restore->property("height").toReal()<=44,"restore menu has blank rows");
            clickControl("restoreSelection");
            present(window);
            check(seed.get("projects",id)["trashedAt"].toString().isEmpty() &&
                  seed.get("projects",otherId)["trashedAt"].toString().isEmpty(),"group restore");
            clickControl("libraryNav-全部项目");
            present(window);
            clickControl("projectViewToggle");
            present(window);
            QTest::keyClick(window,Qt::Key_A,Qt::ControlModifier);
            present(window);
            check(picked().size()==3,"select all grid");
            QTest::keyClick(window,Qt::Key_Delete);
            present(window);
            check(!seed.get("projects",offlineId)["trashedAt"].toString().isEmpty(),"delete shortcut");
            clickControl("libraryNav-最近删除");
            present(window);
            QTest::keyClick(window, Qt::Key_A, Qt::ControlModifier);
#ifdef Q_OS_MACOS
            QTest::keyClick(window, Qt::Key_Backspace);
#else
            QTest::keyClick(window, Qt::Key_Delete);
#endif
            present(window);
            auto cancel=window->findChild<QObject*>("confirmPurge");
            check(cancel && cancel->property("visible").toBool(),"Mac delete shortcut");
            QMetaObject::invokeMethod(cancel,"reject");
            present(window);
            check(seed.count("projects")==3,"cancel must preserve all projects");
            clickControl("clearTrash");
            present(window);
            auto dialog=window->findChild<QObject*>("confirmPurge");
            check(dialog && dialog->property("visible").toBool(),"purge dialog missing");
            QMetaObject::invokeMethod(dialog,"accept");
            present(window);
            check(seed.count("projects")==0 && seed.count("documents")==0 && studio.attachments().isEmpty() &&
                  seed.history(id).isEmpty() && seed.count("exports")==1,"purge scope");
            check(logged(logDir,"library.projects_changed","","") && logged(logDir,"library.change_failed","","selection_unavailable"),
                  "missing selection diagnostics");

            measure("styles",[&]{clickControl("libraryNav-剪辑风格");});
            QTest::qWait(100);
            present(window);
            auto list=itemNamed(window->contentItem(),"managerList");
            check(list && list->property("count").toInt()>=120,"style list missing");
            list->setProperty("contentY",1420.);
            present(window);
            const auto offset=list->property("contentY").toDouble();
            check(offset>1000,"style list offset");
            const auto editStyle=[&]{clickControl("edit_style-22");};
            measure("edit",editStyle);
            auto editor=window->findChild<QObject*>("managerEditor");
            check(editor && editor->property("visible").toBool(),"style editor missing");
            auto name=itemNamed(window->contentItem(),"managerName");
            check(name,"style field missing");
            name->setProperty("text","更新后");
            measure("save",[&]{QMetaObject::invokeMethod(editor,"accept");});
            check(seed.get("styles","style-22")["name"]=="更新后" &&
                qAbs(list->property("contentY").toDouble()-offset)<2,"style save position");
            editStyle();
            present(window);
            clickControl("deleteStyle");
            present(window);
            auto confirm=window->findChild<QObject*>("confirmManagerDelete");
            check(confirm && confirm->property("visible").toBool(),"delete dialog missing");
            measure("delete",[&]{QMetaObject::invokeMethod(confirm,"accept");});
            check(seed.get("styles","style-22").isEmpty() &&
                qAbs(list->property("contentY").toDouble()-offset)<2,"style delete position");
            check(logged(logDir,"style.saved","","") && logged(logDir,"style.deleted","",""),"missing style diagnostics");
            return 0;
        }
        const auto pick = [&](const QString &projectId) {
            QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
                               itemCenter(window, "libraryProject-" + projectId), 0);
        };
        const auto open = [&](const QString &projectId, bool withPreview) {
            return navigate(window, media, [&] { pick(projectId); }, [&] {
                const auto back = itemNamed(window->contentItem(), "backToProjectLibrary");
                return back && back->isVisible() && studio.project().value("id") == projectId;
            }, [&] {
                const auto editor = itemNamed(window->contentItem(), "editingWorkspace");
                const auto tab = itemNamed(window->contentItem(), "binTab-转场");
                return editor && editor->isVisible() && tab && tab->isEnabled() && studio.project().value("id") == projectId;
            }, withPreview);
        };
        const auto home = [&] {
            const auto ready = [&] {
                const auto library = itemNamed(window->contentItem(), "projectLibrary");
                return library && library->isVisible() && library->isEnabled() && studio.project().isEmpty();
            };
            return navigate(window, media, [&] { clickControl("backToProjectLibrary"); }, ready, ready, false);
        };
        const auto first = open(id, !videoPath.isEmpty());
        const auto back = home();
        const auto reopened = open(id, !videoPath.isEmpty());
        qInfo() << "navigationAssets" << doc.value("assets").toArray().size() << "navigationClips" << doc.value("clips").toArray().size()
                << "firstClickMs" << first.handlerMs << "firstAcknowledgedFrameMs" << first.acknowledgedMs
                << "firstControlsFrameMs" << first.controlsMs << "firstVideoFrameMs" << first.previewMs
                << "backClickMs" << back.handlerMs << "backFrameMs" << back.controlsMs
                << "reopenClickMs" << reopened.handlerMs << "reopenAcknowledgedFrameMs" << reopened.acknowledgedMs
                << "reopenControlsFrameMs" << reopened.controlsMs << "reopenVideoFrameMs" << reopened.previewMs;
        if (qEnvironmentVariableIsSet("ANT_BENCH_ONLY_NAV")) return 0;
        check(studio.timelineClips().size() == doc.value("clips").toArray().size(), "reopen lost the timeline");
        QElapsedTimer timer;
        timer.start();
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
        home();
        studio.setDraft("目录里的草稿");
        open(otherId, false);
        check(studio.draft().isEmpty() && studio.timelineClips().size() == 1 &&
              studio.timelineClips().first().toMap().value("text") == "另一个时间线", "previous project leaked into the new session");
        studio.setDraft("另一个项目里的草稿");
        home();
        check(studio.draft() == "目录里的草稿", "project draft replaced the home draft");
        open(id, false);
        check(studio.draft().isEmpty() && !studio.project().value("markers").toList().isEmpty(), "reopen lost committed edits");
        home();
        open(otherId, false);
        check(studio.draft() == "另一个项目里的草稿", "switching projects lost an unsent draft");
        check(QTest::qWaitFor([&] { return media.durationMs() == 713; }), "wrong media installed after project switch");
        home();
        open(offlineId, false);
        check(QTest::qWaitFor([&] { return logged(logDir, "project.preview_prepared", offlineId, "source_missing"); }),
              "offline project did not log the preview failure");
        check(!studio.error().isEmpty(), "offline project did not surface its preview failure");
        studio.clearError();
        home();
        const auto invokeOpen = [&](const QString &projectId) {
            check(QMetaObject::invokeMethod(&studio, "openProjectFromLibrary", Q_ARG(QString, projectId)),
                  "open request failed");
        };
        invokeOpen(id);
        studio.goHome();
        invokeOpen(otherId);
        check(QTest::qWaitFor([&] {
            return media.durationMs() == 713 && logged(logDir, "project.preview_cancelled", id, "navigation_changed");
        }), "obsolete preview build replaced a later project");
        const auto missing = newId();
        invokeOpen(missing);
        check(studio.project().value("id") == otherId && logged(logDir, "project.open_failed", missing, "project_missing"),
              "opening a removed project discarded the current project");
        check(seed.get("documents", id).value("markers").toArray().size() == 1, "marker absent from saved document");
        qInfo() << "completedJobs" << completedJobs << "assets" << doc.value("assets").toArray().size() << "clips" << doc.value("clips").toArray().size()
                << "tabFrameMs" << tabMs << "savedEditFrameMs" << editMs
                << "undoFrameMs" << undoMs << "redoFrameMs" << redoMs;
        return 0;
    } catch (const std::exception &e) {
        qCritical() << e.what();
        return 1;
    }
}
