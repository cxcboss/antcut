#include "core/store.h"
#include "media/mediaengine.h"
#include "studio.h"
#include <QClipboard>
#include <QCryptographicHash>
#include <QDir>
#include <QDragEnterEvent>
#include <QFile>
#include <QGuiApplication>
#include <QMimeData>
#include <QProcess>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQmlExpression>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QSettings>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest/QTest>
#include <memory>
#include <cmath>
#include <functional>

#ifdef ANT_TEST_FOCUS_EVENTS
#include <qpa/qwindowsysteminterface.h>
#endif

#ifdef Q_OS_MACOS
#include <objc/message.h>
#include <objc/runtime.h>
#endif

namespace {
void check(bool ok, const char *why) {
    if (!ok)
        throw std::runtime_error(why);
}
QByteArray digest(const QString &path) {
    QFile file(path);
    check(file.open(QIODevice::ReadOnly), "read source");
    return QCryptographicHash::hash(file.readAll(), QCryptographicHash::Sha256);
}
struct ClipboardGuard {
    std::unique_ptr<QMimeData> before = std::make_unique<QMimeData>();
    ClipboardGuard() {
        if (const auto *original = QGuiApplication::clipboard()->mimeData())
            for (const auto &format : original->formats())
                before->setData(format, original->data(format));
    }
    ~ClipboardGuard() {
        auto board = QGuiApplication::clipboard();
        if (board->mimeData() && board->mimeData()->hasFormat("application/x-jianjiyi-timeline"))
            board->setMimeData(before.release());
    }
};
} // namespace
int main(int argc, char **argv) {
    QGuiApplication app(argc, argv);
    QTemporaryDir sandbox;
    QCoreApplication::setOrganizationName("AntKeyboardFlowTest");
    QCoreApplication::setApplicationName("keyboard-flow");
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, sandbox.path());
    QQuickStyle::setStyle("Basic");
    registerMediaTypes();
    try {
        check(sandbox.isValid(), "test directory");
        const QString movie = sandbox.filePath("short.mp4");
        check(QProcess::execute("ffmpeg",
                                {"-v", "error", "-f", "lavfi", "-i",
                                 "testsrc2=size=192x108:rate=25:duration=3", "-c:v", "libx264", movie}) == 0,
              "3s fixture");
        auto hash = digest(movie);
        MediaEngine media;
        Studio studio(sandbox.path(), &media);
        studio.newProject("键盘验收 A");
        QString project = studio.project()["id"].toString();
        studio.importUrls({QUrl::fromLocalFile(movie)});
        auto clips = [&] { return studio.project()["clips"].toList(); };
        for (int i = 0; i < 100 && clips().isEmpty(); ++i)
            QTest::qWait(40);
        check(clips().size() == 1, "fixture import");
        QString first = clips().first().toMap()["id"].toString();
        studio.perform("subtitle", {{"text", "验收"}, {"startMs", 0}, {"durationMs", 2500}});
        studio.setSelectedClipId(first);
        ClipboardGuard clipboard;
        QQmlApplicationEngine engine;
        engine.rootContext()->setContextProperty("studio", &studio);
        engine.rootContext()->setContextProperty("media", &media);
        engine.load(QUrl::fromLocalFile(QStringLiteral(ANT_UI_SOURCE_DIR "/Main.qml")));
        check(!engine.rootObjects().isEmpty(), "load Main.qml");
        auto win = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        check(win, "Qt Quick window");
        check(QTest::qWaitForWindowExposed(win), "native window exposure");
        for (int attempt = 0; attempt < 4 && !win->isActive(); ++attempt) {
#ifdef Q_OS_MACOS
            // A standalone CTest executable is launched behind the active Mac app.
            // Promote only this test process, then make its own Qt window key.
            auto sendObject = reinterpret_cast<id (*)(id, SEL)>(objc_msgSend);
            auto sendPolicy = reinterpret_cast<BOOL (*)(id, SEL, long)>(objc_msgSend);
            auto sendBool = reinterpret_cast<void (*)(id, SEL, BOOL)>(objc_msgSend);
            auto sendVoid = reinterpret_cast<void (*)(id, SEL)>(objc_msgSend);
            id application = sendObject(reinterpret_cast<id>(objc_getClass("NSApplication")),
                                        sel_registerName("sharedApplication"));
            sendPolicy(application, sel_registerName("setActivationPolicy:"), 0);
            sendBool(application, sel_registerName("activateIgnoringOtherApps:"), YES);
            id nativeView = reinterpret_cast<id>(win->winId());
            id nativeWindow = sendObject(nativeView, sel_registerName("window"));
            sendVoid(nativeWindow, sel_registerName("makeKeyWindow"));
#endif
            win->raise();
            win->requestActivate();
            if (QTest::qWaitForWindowActive(win, 750))
                break;
        }
#ifdef ANT_TEST_FOCUS_EVENTS
        // When macOS is locked the WindowServer keeps system focus. Give the
        // test's own Qt window keyboard focus for its synthetic input only.
        if (!win->isActive())
            QWindowSystemInterface::handleFocusWindowChanged<QWindowSystemInterface::SynchronousDelivery>(
                win, Qt::ActiveWindowFocusReason);
#endif
        check(win->isActive(), "test window focus");
        QQuickItem *editor = nullptr;
        for (int i = 0; !editor && i < 40; ++i) {
            editor = win->findChild<QQuickItem *>("editingWorkspace");
            QTest::qWait(20);
        }
        check(editor, "editor loaded");
        auto timeline = editor->property("timelineView").value<QQuickItem *>();
        check(timeline, "timeline loaded");
        auto checkTheme = [&](const QString &mode, const QString &page) {
            QQmlExpression appearance(qmlContext(win), win, QString("Theme.mode = '%1'").arg(mode));
            appearance.evaluate();
            check(!appearance.hasError(), "switch appearance");
            QTest::qWait(100);
            auto image = win->grabWindow();
            check(!image.isNull(), "capture appearance");
            if (page == "editor") {
                auto *button = win->findChild<QQuickItem *>("exportAction");
                // The user-approved brand changed from green to orange in UI Phase 2.
                // Check the active singleton token *and* the actual label, rather
                // than preserving an obsolete color snapshot as a test oracle.
                QQmlExpression accentExpr(qmlContext(win), win, QStringLiteral("Theme.accent"));
                QQmlExpression textExpr(qmlContext(win), win, QStringLiteral("Theme.accentText"));
                const QColor bg = accentExpr.evaluate().value<QColor>();
                const QColor fg = textExpr.evaluate().value<QColor>();
                check(!accentExpr.hasError() && !textExpr.hasError() && bg.isValid() && fg.isValid(), "resolve active theme tokens");
                if (mode == "light") check(bg == QColor("#E78815"), "light theme uses approved brand accent");
                check(button && button->property("primary").toBool() &&
                      button->property("primaryColor").value<QColor>() == bg &&
                      button->property("primaryTextColor").value<QColor>() == fg,
                      "export button must use the active brand tokens");
                const auto labelText = button->property("text").toString();
                std::function<QQuickItem *(QQuickItem *)> findLabel = [&](QQuickItem *item) -> QQuickItem * {
                    if (item != button && item->property("text").toString() == labelText &&
                        item->property("color").isValid()) return item;
                    for (auto child : item->childItems()) if (auto *label = findLabel(child)) return label;
                    return nullptr;
                };
                auto *label = findLabel(button);
                check(label && label->isVisible() && label->width() > 0 &&
                      label->property("color").value<QColor>() == fg,
                      "rendered export label must use the active theme foreground");
                const auto luminance = [](const QColor &c) {
                    const auto linear = [](double x) { return x <= 0.04045 ? x / 12.92 : std::pow((x + 0.055) / 1.055, 2.4); };
                    return .2126 * linear(c.redF()) + .7152 * linear(c.greenF()) + .0722 * linear(c.blueF());
                };
                const double a = luminance(bg), b = luminance(fg);
                const double contrast = (std::max(a,b) + .05) / (std::min(a,b) + .05);
                check(contrast >= 4.5, "export action normal text contrast must be at least 4.5:1");
                qInfo().noquote() << "active export theme" << mode << bg.name() << fg.name() << contrast;
            }
            auto folder = qEnvironmentVariable("ANT_KEYBOARD_CAPTURE_DIR");
            if (!folder.isEmpty()) {
                QDir().mkpath(folder);
                check(image.save(QDir(folder).filePath(mode + "-" + page + ".png")), "save appearance image");
            }
            return image;
        };
        auto light = checkTheme("light", "editor"), dark = checkTheme("dark", "editor");
        int lighter = 0, total = 0;
        const auto ratio = light.devicePixelRatio();
        const QRectF region = timeline->mapRectToScene(timeline->boundingRect());
        for (int y = region.top() * ratio; y < std::min(double(light.height()), region.bottom() * ratio);
             y += 8)
            for (int x = region.left() * ratio; x < std::min(double(light.width()), region.right() * ratio);
                 x += 8) {
                if (qGray(light.pixel(x, y)) - qGray(dark.pixel(x, y)) > 80)
                    ++lighter;
                ++total;
            }
        check(lighter > total / 4, "theme switch did not affect timeline pixels");
        auto tracks = win->findChild<QQuickItem *>("timelineTrackScroll");
        check(tracks, "timeline hover area");
        int hoverFrames = 0;
        qint64 hoverAt = -1;
        QObject::connect(&media, &MediaEngine::hoverFrameReady, [&](qint64 time) {
            ++hoverFrames;
            hoverAt = time;
        });
        const auto parkedAt = media.positionMs();
        QPoint hoverPoint =
            tracks->mapToScene(QPointF(timeline->property("scale").toDouble() * 840, 32)).toPoint();
        QTest::mouseMove(win, hoverPoint);
        QTest::mouseMove(win, hoverPoint + QPoint(1, 0));
        for (int i = 0; i < 50 && !hoverFrames; ++i)
            QTest::qWait(20);
        // Diagnosis only. QTest events in an offscreen QPA are synthetic,
        // and do not certify a physical WindowServer pointer. Retain the old
        // one-second wait, native frame tolerance and parked-playhead oracle.
        qInfo().noquote() << "POINTER_HOVER_EVIDENCE"
            << "qpa" << QGuiApplication::platformName()
            << "exposed" << win->isExposed() << "active" << win->isActive()
            << "syntheticEvent" << true
            << "targetScene" << hoverPoint
            << "targetViewport" << tracks->mapFromScene(hoverPoint)
            << "trackBounds" << tracks->mapRectToScene(tracks->boundingRect())
            << "contentX" << tracks->property("contentX")
            << "scale" << timeline->property("scale")
            << "hoverTimeMs" << timeline->property("hoverTimeMs")
            << "previewTimeMs" << timeline->property("previewTimeMs")
            << "interactionLocked" << timeline->property("interactionLocked")
            << "busy" << studio.busy() << "preparing" << media.preparingTimeline()
            << "playing" << media.playing() << "scrubbing" << media.scrubbing()
            << "durationMs" << media.durationMs()
            << "parkedMs" << parkedAt << "positionMs" << media.positionMs()
            << "frameReadyCount" << hoverFrames << "lastFrameMs" << hoverAt
            << "engineHoverMs" << media.hoverPositionMs();
        check(hoverFrames > 0 && qAbs(hoverAt - 840) <= 80 && media.positionMs() == parkedAt,
              "real pointer hover");
        timeline->forceActiveFocus();
        const auto immediateHover = tracks->mapToScene(QPointF(timeline->property("scale").toDouble() * 1700,
                                                               tracks->height() - 18)).toPoint();
        QTest::mouseMove(win, immediateHover);
        QTest::keyClick(win, Qt::Key_Space);
        check(media.playing() && qAbs(media.positionMs() - 1700) < 100,
              "space starts at the pointer over the voice lane before hover decoding completes");
        QTest::keyClick(win, Qt::Key_Space);
        check(!media.playing() && media.positionMs() >= 1600, "space pauses at the running playhead");
        QTest::mouseMove(win, hoverPoint);
        QTest::qWait(120);
        const int beforeDrag = hoverFrames;
        const double scale = timeline->property("scale").toDouble();
        QPoint rulerPoint = tracks->mapToScene(QPointF(scale * 1050, 12)).toPoint();
        QPoint dragPoint = rulerPoint + QPoint(qRound(scale * 250), 0);
        QTest::mousePress(win, Qt::LeftButton, Qt::NoModifier, rulerPoint);
        QTest::mouseMove(win, dragPoint);
        check(qAbs(media.positionMs() - 1300) < 25, "the playhead did not follow the pressed scrub");
        check(QTest::qWaitFor([&] { return hoverFrames > beforeDrag && qAbs(hoverAt - media.positionMs()) <= 80; }),
              "the preview did not follow the pressed scrub");
        QTest::mouseRelease(win, Qt::LeftButton, Qt::NoModifier, dragPoint);
        QTest::mouseMove(win, QPoint(1, 1));
        timeline->forceActiveFocus();
        auto key = [&](Qt::Key k, Qt::KeyboardModifiers mod = Qt::NoModifier) {
            QTest::keyClick(win, k, mod);
            QTest::qWait(35);
            if (!studio.error().isEmpty())
                throw std::runtime_error(studio.error().toStdString());
        };
        auto clip = [&](QString id) {
            for (auto v : clips())
                if (v.toMap()["id"] == id)
                    return v.toMap();
            return QVariantMap{};
        };
        auto seek = [&](int at) {
            media.seek(at);
            QTest::qWait(25);
        };
        const auto cmd = Qt::ControlModifier;
        const auto shifted = Qt::ControlModifier | Qt::ShiftModifier;
        seek(1000);
        key(Qt::Key_B, cmd);
        check(clips().size() == 3, "Cmd+B");
        key(Qt::Key_Z, cmd);
        check(clips().size() == 2, "Cmd+Z split");
        key(Qt::Key_B, shifted);
        check(clips().size() == 4, "Cmd+Shift+B");
        key(Qt::Key_Z, cmd);
        check(clips().size() == 2, "undo batch");
        key(Qt::Key_Right);
        check(media.positionMs() == 1040, "right frame");
        key(Qt::Key_Left);
        check(media.positionMs() == 1000, "left frame");
        key(Qt::Key_Down);
        check(media.positionMs() == 2500, "next cut");
        key(Qt::Key_Up);
        check(media.positionMs() == 0, "previous cut");
        seek(400);
        key(Qt::Key_I);
        seek(1800);
        key(Qt::Key_O);
        auto range = [&] { return studio.project()["workRange"].toMap(); };
        check(range()["inMs"] == 400 && range()["outMs"] == 1800, "I and O");
        const QString rangeOutput = sandbox.filePath("range.mp4");
        QSignalSpy exported(&media, &MediaEngine::exportFinished);
        studio.exportTo(QUrl::fromLocalFile(rangeOutput));
        check(!exported.isEmpty() || exported.wait(15000), "I/O export timeout");
        const auto completion = exported.takeFirst();
        check(completion[0].toString() == rangeOutput && completion[1].toString().isEmpty(),
              "I/O export failed");
        check(qAbs(MediaEngine::probe(rangeOutput)["durationMs"].toInteger() - 1400) < 40,
              "I/O export must contain only the selected time range");
        key(Qt::Key_X, Qt::ShiftModifier);
        check(range()["inMs"] == 0 && range()["outMs"] == 3000, "Shift+X");
        bool magnet = timeline->property("magnetic").toBool();
        bool snap = timeline->property("snapping").toBool();
        key(Qt::Key_P);
        check(timeline->property("magnetic").toBool() != magnet, "P");
        key(Qt::Key_N);
        check(timeline->property("snapping").toBool() != snap, "N");
        if (timeline->property("magnetic").toBool())
            key(Qt::Key_P);
        seek(800);
        key(Qt::Key_Q);
        check(clip(first)["startMs"] == 800 && clip(first)["inMs"] == 800, "Q trim");
        key(Qt::Key_Z, cmd);
        seek(2000);
        key(Qt::Key_W);
        check(clip(first)["durationMs"] == 2000, "W trim");
        key(Qt::Key_Z, cmd);
        seek(1200);
        key(Qt::Key_M);
        check(studio.project()["markers"].toList().size() == 1, "M mark");
        key(Qt::Key_V);
        check(clip(first)["disabled"].toBool(), "V disable");
        key(Qt::Key_V);
        check(!clip(first)["disabled"].toBool(), "V enable");
        key(Qt::Key_X, cmd);
        check(clips().size() == 1, "cut");
        key(Qt::Key_Z, cmd);
        check(clips().size() == 2, "undo cut");
        studio.setSelectedClipId(first);
        key(Qt::Key_C, cmd);
        studio.newProject("键盘验收 B");
        QTest::qWait(100);
        key(Qt::Key_V, cmd);
        check(clips().size() == 1 && studio.project()["assets"].toList().size() == 1, "cross-project paste");
        QString pasted = clips().first().toMap()["id"].toString();
        QString destination = studio.project()["id"].toString();
        studio.openProject(project);
        studio.setSelectedClipId(first);
        studio.perform("setTransform", {{"clipId", first}, {"rotation", 35}});
        key(Qt::Key_C, shifted);
        studio.openProject(destination);
        studio.setSelectedClipId(pasted);
        key(Qt::Key_V, shifted);
        check(clip(pasted)["rotation"] == 35 && clip(pasted)["durationMs"] == 3000, "paste attributes");
        studio.openProject(project);
        studio.setSelectedClipId(first);
        auto inputs = win->findChildren<QQuickItem *>();
        QQuickItem *draft = nullptr;
        for (auto *input : inputs)
            if (input->isVisible() && input->property("placeholderText").toString().contains("剪辑需求")) {
                draft = input;
                break;
            }
        check(draft, "chat input");
        draft->forceActiveFocus();
        QTest::qWait(25);
        auto count = clips().size();
        seek(1500);
        key(Qt::Key_B, cmd);
        key(Qt::Key_V);
        key(Qt::Key_Space);
        check(clips().size() == count && !clip(first)["disabled"].toBool() &&
                  draft->property("text").toString().contains("v ") && !media.playing(),
              "typing shield");
        const auto draftPoint = draft->mapToScene(draft->boundingRect().center()).toPoint();
        const auto unsent = draft->property("text");
        QTest::mouseMove(win, draftPoint);
        QTest::mouseMove(win, immediateHover);
        QTest::keyClick(win, Qt::Key_Space);
        check(media.playing() && !draft->hasActiveFocus(), "hover takes playback back without a click");
        key(Qt::Key_Space);
        check(!media.playing(), "pause after leaving chat");
        seek(1500);
        key(Qt::Key_B, cmd);
        check(clips().size() == count + 1, "split after leaving chat");
        key(Qt::Key_Z, cmd);
        check(clips().size() == count && draft->property("text") == unsent, "undo split leaves draft intact");
        studio.setSelectedClipId(first);
        key(Qt::Key_Backspace);
        check(clip(first).isEmpty() && draft->property("text") == unsent, "delete targets timeline");
        key(Qt::Key_Z, cmd);
        check(!clip(first).isEmpty() && clips().size() == count, "undo deletion");
        studio.setSelectedClipId(first);
        QTest::mouseMove(win, draftPoint);
        QTest::mouseClick(win, Qt::LeftButton, Qt::NoModifier, draftPoint);
        check(draft->hasActiveFocus() && draft->property("text") == unsent, "one click resumes draft");
        win->contentItem()->forceActiveFocus();
        Store database(sandbox.path());
        const auto *previewCanvas = win->findChild<QQuickItem *>("playerPreviewCanvas");
        check(previewCanvas, "main preview canvas");
        QTest::qWait(250); // Let the preceding text editor height animation finish.
        const auto originalPreviewBounds = previewCanvas->mapRectToScene(previewCanvas->boundingRect());
        const auto originalTimelineBounds = timeline->mapRectToScene(timeline->boundingRect());
        database.put("jobHeads", "key-test", {{"id", "key-test"}, {"projectId", project}, {"status", "running"},
                     {"phase", "准备剪辑"}, {"stage", "plan"}});
        studio.jobsChanged();
        QTest::qWait(20);
        check(studio.busy(), "busy fixture");
        key(Qt::Key_B, cmd);
        key(Qt::Key_V);
        key(Qt::Key_M);
        key(Qt::Key_Space);
        check(clips().size() == count && !clip(first)["disabled"].toBool() &&
                  studio.project()["markers"].toList().size() == 1 && !media.playing(),
              "busy shield");
        const auto *activity = win->findChild<QQuickItem *>("assistantEditStatus");
        const auto *stageTitle = win->findChild<QQuickItem *>("assistantStageTitle");
        const auto *player = win->findChild<QQuickItem *>("playerPane");
        check(activity && stageTitle && player && activity->isVisible(), "editing status is visible");
        database.put("jobHeads", "key-test", {{"id", "key-test"}, {"projectId", project}, {"status", "running"},
                     {"phase", "分析画面"}, {"stage", "analyze"}});
        const int framesBeforeAnalysis = hoverFrames;
        const auto positionBeforeAnalysis = media.positionMs();
        studio.jobsChanged();
        QTest::qWait(180);
        const auto hintBounds = activity->mapRectToScene(activity->boundingRect());
        const auto previewBounds = previewCanvas->mapRectToScene(previewCanvas->boundingRect());
        check(stageTitle->property("text").toString() == "正在分析画面" && !hintBounds.intersects(previewBounds) &&
                  previewBounds == originalPreviewBounds &&
                  timeline->mapRectToScene(timeline->boundingRect()) == originalTimelineBounds &&
                  hoverFrames == framesBeforeAnalysis && !media.playing() &&
                  media.positionMs() == positionBeforeAnalysis, "floating analysis status leaves the editing layout and playhead in place");
        if (const auto folder = qEnvironmentVariable("ANT_KEYBOARD_CAPTURE_DIR"); !folder.isEmpty()) {
            const auto preview = win->grabWindow();
            check(!preview.isNull() && preview.save(QDir(folder).filePath("visual-analysis.png")), "save analysis status appearance");
        }
        database.erase("jobHeads", "key-test");
        studio.jobsChanged();
        QTest::qWait(280);
        check(!activity->isVisible() && media.hoverPositionMs() < 0, "leaving analysis hides the status");
        check(digest(movie) == hash, "original changed");

        studio.newProject("拖放验收");
        QTest::qWait(180);
        auto *bin = win->findChild<QQuickItem *>("assetBin");
        check(bin && bin->isVisible(), "visible media bin");
        const auto picture = sandbox.filePath("still.png");
        QImage still(48, 32, QImage::Format_RGB32);
        still.fill(Qt::red);
        check(still.save(picture), "write image fixture");
        const auto captions = sandbox.filePath("cues.srt");
        QFile cues(captions);
        check(cues.open(QIODevice::WriteOnly), "open subtitle fixture");
        cues.write("1\n00:00:01,000 --> 00:00:01,500\nOne\n\n2\n00:00:02,500 --> 00:00:03,000\nTwo\n");
        cues.close();
        const auto tone = sandbox.filePath("tone.wav");
        check(QProcess::execute("ffmpeg", {"-v", "error", "-f", "lavfi", "-i",
                              "sine=frequency=200:duration=1", "-c:a", "pcm_s16le", tone}) == 0,
              "write audio fixture");
        auto dropFiles = [&](const QPoint &position, const QStringList &paths) {
            QMimeData mime;
            QList<QUrl> urls;
            for (const auto &path : paths) urls.append(QUrl::fromLocalFile(path));
            mime.setUrls(urls);
#if QT_VERSION >= QT_VERSION_CHECK(6, 11, 0)
            const QPointF dragPosition(position);
#else
            const QPoint dragPosition(position);
#endif
            QDragEnterEvent enter(dragPosition, Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
            QCoreApplication::sendEvent(win, &enter);
            QDragMoveEvent move(dragPosition, Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
            QCoreApplication::sendEvent(win, &move);
            QDropEvent drop(position, Qt::CopyAction, &mime, Qt::NoButton, Qt::NoModifier);
            QCoreApplication::sendEvent(win, &drop);
            check(drop.isAccepted(), "Qt Quick accepted file drop");
        };
        auto waitForAssets = [&](int expected) {
            for (int i = 0; i < 100 && studio.assets().size() < expected; ++i) QTest::qWait(30);
            check(studio.assets().size() == expected && studio.error().isEmpty(), "async drop saved assets");
        };
        dropFiles(bin->mapToScene(QPointF(bin->width() / 2, 12)).toPoint(), {picture, movie});
        waitForAssets(2);
        check(clips().isEmpty(), "bin drop imports without creating timeline clips");

        auto positionAt = [&](qint64 timestamp, int y) {
            const qreal x = timeline->property("scale").toDouble() * timestamp - tracks->property("contentX").toDouble();
            const auto point = tracks->mapToScene(QPointF(x, y)).toPoint();
            const auto actual = tracks->mapFromScene(point);
            return qMakePair(point, qRound64((actual.x() + tracks->property("contentX").toDouble()) /
                                            timeline->property("scale").toDouble()));
        };
        const auto firstPlacement = positionAt(1600, 12);
        dropFiles(firstPlacement.first, {movie});
        for (int i = 0; i < 90 && clips().isEmpty(); ++i) QTest::qWait(30);
        check(clips().size() == 1 && studio.assets().size() == 2 &&
                  clips().first().toMap()["startMs"].toLongLong() == firstPlacement.second,
              "dropping an existing source on the ruler deduplicates and places at release position");

        QTest::qWait(180);
        const auto secondPlacement = positionAt(2510, 34);
        auto findAsset = [&](const QString &kind) {
            for (const auto &value : studio.assets()) {
                const auto asset = value.toMap();
                if (asset["kind"].toString() == kind) return asset["id"].toString();
            }
            return QString{};
        };
        const auto pictureId = findAsset("image");
        const auto findTile = [&](auto &&self, QQuickItem *item) -> QQuickItem * {
            if (item->objectName() == "assetTile-" + pictureId) return item;
            for (auto *child : item->childItems())
                if (auto *match = self(self, child)) return match;
            return nullptr;
        };
        auto *tile = findTile(findTile, bin);
        check(tile && tile->isVisible(), "draggable image tile");
        const auto tilePoint = tile->mapToScene(QPointF(tile->width() / 2, 22)).toPoint();
        QTest::mousePress(win, Qt::LeftButton, Qt::NoModifier, tilePoint);
        QTest::mouseMove(win, tilePoint + QPoint(26, 3), 40);
        QTest::mouseMove(win, secondPlacement.first, 55);
        QTest::mouseRelease(win, Qt::LeftButton, Qt::NoModifier, secondPlacement.first, 40);
        QTest::qWait(80);
        check(clips().size() == 3, "internal image drop splits an occupied video slot");
        for (const auto &value : clips()) {
            const auto placed = value.toMap();
            if (placed["assetId"] == pictureId)
                check(placed["track"] == "video" && placed["startMs"].toLongLong() == secondPlacement.second,
                      "image drop uses release time and the video track");
        }

        timeline->setProperty("zoom", 3.0);
        tracks->setProperty("contentX", 80.0);
        QTest::qWait(65);
        const auto thirdPlacement = positionAt(3210, 29);
        dropFiles(thirdPlacement.first, {tone, captions});
        waitForAssets(4);
        check(clips().size() == 6, "audio and two subtitle cues appear");
        for (const auto &value : clips()) {
            const auto placed = value.toMap();
            const auto start = placed["startMs"].toLongLong();
            if (placed["track"] == "audio" || placed["text"] == "One")
                check(start == thirdPlacement.second, "audio and first subtitle honor scrolled, zoomed release position");
            if (placed["text"] == "Two")
                check(start == thirdPlacement.second + 1500, "subtitle drop preserves cue timing");
        }
        studio.undo();
        check(clips().size() == 3 && studio.assets().size() == 2, "one undo reverses the complete drop");
        const auto textPath = sandbox.filePath("notes.txt");
        QFile textFile(textPath);
        check(textFile.open(QIODevice::WriteOnly), "open text fixture");
        textFile.write("First paragraph.\n\nSecond paragraph.");
        textFile.close();
        const auto textPlacement = positionAt(3540, 33);
        dropFiles(textPlacement.first, {textPath});
        waitForAssets(3);
        check(clips().size() == 5, "plain text paragraphs create subtitle cues");
        QVariantMap firstParagraph, secondParagraph;
        for (const auto &value : clips()) {
            const auto placed = value.toMap();
            if (placed["text"] == "First paragraph.") firstParagraph = placed;
            if (placed["text"] == "Second paragraph.") secondParagraph = placed;
        }
        check(firstParagraph["track"] == "subtitle" && secondParagraph["track"] == "subtitle" &&
                  firstParagraph["startMs"].toLongLong() == textPlacement.second &&
                  secondParagraph["startMs"].toLongLong() == textPlacement.second + firstParagraph["durationMs"].toLongLong(),
              "paragraph timings use the release position and reading duration");
        if (qEnvironmentVariableIsSet("ANT_KEYBOARD_CAPTURE_DIR")) {
            studio.goHome();
            checkTheme("light", "library");
            checkTheme("dark", "library");
        }
        qInfo()
            << "Cocoa keyboard flow passed: 25fps, 3s, real shortcuts, isolation, source SHA256 unchanged";
        return 0;
    } catch (const std::exception &err) {
        qCritical() << err.what();
        return 1;
    }
}
