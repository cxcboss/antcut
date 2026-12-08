#include "core/diagnostics.h"
#include "media/mediaengine.h"
#include "media/motiongraphics.h"
#include "studio.h"
#include "../reference_model_fixture.h"
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QImage>
#include <QInputMethodEvent>
#include <QJsonDocument>
#include <QKeyEvent>
#include <QNativeGestureEvent>
#include <QPointingDevice>
#include <QProcess>
#include <QPainter>
#include <QPainterPath>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QSettings>
#include <QTemporaryDir>
#include <QtQuickTest/quicktest.h>
#include <memory>

class InspectorTest final : public QObject {
    Q_OBJECT
    QTemporaryDir sandbox;
    std::unique_ptr<MediaEngine> media;
    std::unique_ptr<Studio> studio;
    std::unique_ptr<SampleEndpoint> styleCloud;
    std::unique_ptr<Diagnostics::Session> logSession;
    QUrl openedLogFolder;

    void ffmpeg(QStringList arguments) {
        arguments.prepend("-y");
        arguments.prepend("error");
        arguments.prepend("-v");
        if (QProcess::execute("ffmpeg", arguments) != 0)
            qFatal("Could not create the local 2.4-second inspector test fixture");
    }

    static bool yellowOnTop(const QImage &frame) {
        if (frame.isNull()) return false;
        int upper = 0, lower = 0, outline = 0;
        for (int y = 0; y < frame.height(); ++y) {
            for (int x = 0; x < frame.width(); ++x) {
                const QColor color = frame.pixelColor(x, y);
                if (y < frame.height() / 2 && color.red() > 150 && color.blue() > 150 &&
                    color.green() < qMin(color.red(), color.blue()) - 65)
                    ++outline;
                if (color.red() > 175 && color.green() > 145 && color.red() - color.blue() > 65) {
                    if (y < frame.height() / 2) ++upper;
                    else ++lower;
                }
            }
        }
        return upper > 35 && lower < 4 && outline > 45;
    }
    static QVariantMap portraitCaptionStats(const QImage &frame) {
        if (frame.isNull()) return {};
        QRect ink;
        int outline = 0;
        for (int y = 0; y < frame.height(); ++y) {
            for (int x = 0; x < frame.width(); ++x) {
                const auto pixel = frame.pixelColor(x, y);
                if (pixel.red() > 213 && pixel.green() > 177 && pixel.blue() < 141)
                    ink = ink.united(QRect(x, y, 1, 1));
                if (pixel.red() > 85 && pixel.red() < 160 && pixel.green() < 100 &&
                    pixel.blue() > 72 && pixel.blue() < 140)
                    ++outline;
            }
        }
        return {{"width", frame.width()}, {"height", frame.height()}, {"inkHeight", ink.height()},
                {"x", double(ink.center().x()) / frame.width()}, {"y", double(ink.center().y()) / frame.height()},
                {"outline", outline}};
    }

  public:
    Q_INVOKABLE void startLogFolderCheck() {
        openedLogFolder = QUrl{};
        logSession = std::make_unique<Diagnostics::Session>(Diagnostics::logDirectory(sandbox.path()));
        QDesktopServices::setUrlHandler("file", this, "captureLogFolder");
    }
    Q_INVOKABLE bool logFolderWasOpened() const {
        return openedLogFolder == QUrl::fromLocalFile(Diagnostics::logDirectory(sandbox.path()));
    }
    Q_INVOKABLE bool projectLogContains(const QString &event, const QString &field, const QString &value) const {
        const QDir dir(Diagnostics::activeDirectory());
        for (const auto &name : dir.entryList({"AntCut-*.log"}, QDir::Files)) {
            QFile file(dir.filePath(name));
            if (!file.open(QIODevice::ReadOnly)) continue;
            while (!file.atEnd()) {
                const auto entry = QJsonDocument::fromJson(file.readLine()).object();
                const auto data = entry["data"].toObject();
                if (entry["event"] == event && data[field] == value &&
                    data["projectId"].toString() == studio->project().value("id").toString()) return true;
            }
        }
        return false;
    }
    Q_INVOKABLE void stopLogFolderCheck() {
        QDesktopServices::unsetUrlHandler("file");
        logSession.reset();
    }
    Q_INVOKABLE void setEditJobStatus(const QString &jobId, const QString &projectId, const QString &status,
                                      double progress = 0, const QString &stage = QStringLiteral("plan")) {
        Store store(sandbox.path());
        if (status.isEmpty()) {
            store.erase("jobHeads", jobId);
            store.erase("jobs", jobId);
        } else {
            auto job = store.get("jobHeads", jobId);
            if (job.isEmpty()) {
                job = {{"id", jobId}, {"projectId", projectId}, {"scope", projectId},
                       {"name", "剪辑状态验收"}, {"prompt", "编辑当前草稿"},
                       {"stage", "plan"},
                       {"createdAt", QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs)}};
            }
            job["status"] = status;
            job["progress"] = progress;
            job["stage"] = stage;
            job["phase"] = status != "running" ? QString() : stage == "analyze" ? QStringLiteral("正在读取素材画面")
                : stage == "expertReview" ? QStringLiteral("检查成片质量") : QStringLiteral("等待模型生成剪辑计划");
            job["error"] = status == "failed" ? "模型响应超时" : QString();
            store.put("jobs", jobId, job);
            store.put("jobHeads", jobId, job);
        }
        emit studio->jobsChanged();
    }
    Q_INVOKABLE void seedChatStartupHistory(int count, const QString &scope = QStringLiteral("home")) {
        Store store(sandbox.path());
        store.transaction([&] {
            for (int i = 0; i < count; ++i) {
                const auto id = QString("startup-message-%1").arg(i);
                const bool fromUser = i % 2 == 0;
                const auto text = i % 3 == 0 ? QStringLiteral("请查看这段素材。").repeated(18)
                                             : QStringLiteral("已整理项目。").repeated(i % 5 + 1);
                store.put("chat/" + scope, id, {{"id", id}, {"role", fromUser ? "user" : "assistant"},
                                           {"status", "completed"}, {"text", text}});
            }
        });
        emit studio->conversationChanged();
    }
    Q_INVOKABLE void removeChatStartupHistory(int count) {
        Store store(sandbox.path());
        store.transaction([&] {
            for (int i = 0; i < count; ++i)
                store.erase("chat/home", QString("startup-message-%1").arg(i));
        });
    }
    Q_INVOKABLE QString configureStyleCloud() {
        styleCloud = std::make_unique<SampleEndpoint>();
        styleCloud->outlineRatio = 4. / 540;
        styleCloud->example = "Now paint the leaf。我们在公园散步。";
        const QString id = "sample-style-cloud";
        const auto endpoint = QString("http://127.0.0.1:%1/v1").arg(styleCloud->server.serverPort());
        if (!studio->saveConnection({{"id", id}, {"name", "风格测试服务"}, {"kind", "api"}, {"model", "style"},
                                     {"visionModel", "style"}, {"visionAuto", false}, {"endpoint", endpoint}}))
            qFatal("Could not configure reference model fixture");
        return id;
    }
    Q_INVOKABLE QUrl captionedVideo() {
        const QString result = sandbox.filePath("风格样片.mp4");
        if (QFileInfo::exists(result)) return QUrl::fromLocalFile(result);
        const QStringList captions{"First cut the paper", "Now paint the leaf", "Then add a green stem",
                                   "Show the finished craft"};
        for (qsizetype i = 0; i < captions.size(); ++i) {
            QImage frame(960, 540, QImage::Format_RGB32);
            frame.fill(QColor("#292b45"));
            QPainter painter(&frame);
            painter.setRenderHint(QPainter::Antialiasing);
            QFont font("Arial");
            font.setBold(true);
            font.setPixelSize(51);
            painter.setFont(font);
            QPainterPath text;
            text.addText(0, 0, font, captions[i]);
            const QRectF bounds = text.boundingRect();
            text.translate(frame.width() * .66 - bounds.center().x(), frame.height() * .77 - bounds.center().y());
            painter.setPen(QPen(QColor("#783566"), 8, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            painter.drawPath(text);
            painter.setPen(Qt::NoPen);
            painter.setBrush(QColor("#ffe063"));
            painter.drawPath(text);
            painter.end();
            if (!frame.save(sandbox.filePath(QString("style%1.png").arg(i))))
                qFatal("Could not write reference-video frame");
        }
        ffmpeg({"-framerate", "1/2", "-i", sandbox.filePath("style%d.png"), "-vf", "fps=24",
                "-c:v", "libx264", "-pix_fmt", "yuv420p", result});
        return QUrl::fromLocalFile(result);
    }
    Q_INVOKABLE QVariantList binImages(int count) {
        QVariantList urls;
        for (int i = 0; i < count; ++i) {
            const auto path = sandbox.filePath(QString("批量素材-%1.png").arg(i, 2, 10, QChar('0')));
            if (!QFileInfo::exists(path) && !QFile::copy(sandbox.filePath("图片.png"), path))
                qFatal("Could not build the batch import fixture");
            urls.append(QUrl::fromLocalFile(path));
        }
        return urls;
    }
    Q_INVOKABLE QUrl referenceFixture(bool voice) const {
        const QString line = QStringLiteral("今天天气很好，我们在公园散步，听见了树上的鸟叫。");
        const auto text = sandbox.filePath("参考录音.txt");
        QFile transcript(text);
        if (!transcript.open(QIODevice::WriteOnly) || transcript.write(line.toUtf8()) < 0)
            qFatal("Could not write reference transcript");
        transcript.close();
        if (!voice) return QUrl::fromLocalFile(text);
        const auto audio = sandbox.filePath("参考录音.aiff");
        if (!QFileInfo::exists(audio) && QProcess::execute("/usr/bin/say", {"-v","Tingting","-o", audio, line}) != 0)
            qFatal("Could not create spoken reference fixture");
        return QUrl::fromLocalFile(audio);
    }
    Q_INVOKABLE int previewWidth() const { return media->previewSize().width(); }
    Q_INVOKABLE void pinch(QQuickItem *viewport, double magnification) {
        const QPointF scene = viewport->mapToScene(QPointF(viewport->width() * .6, viewport->height() / 2));
        const QPointF global = viewport->window()->mapToGlobal(scene.toPoint());
        static const QPointingDevice pad("Pinch fixture", 372, QInputDevice::DeviceType::TouchPad,
                                         QPointingDevice::PointerType::Finger,
                                         QInputDevice::Capability::Position, 2, 0);
        for (const auto type : {Qt::BeginNativeGesture, Qt::ZoomNativeGesture, Qt::EndNativeGesture}) {
            QNativeGestureEvent event(type, &pad, 2, scene, scene, global,
                                      type == Qt::ZoomNativeGesture ? magnification : 0, {});
            QCoreApplication::sendEvent(viewport->window(), &event);
        }
    }
    Q_INVOKABLE bool previewHasTopCaption() const { return yellowOnTop(media->previewFrame()); }
    Q_INVOKABLE QVariantMap learnedPreviewStats() const { return portraitCaptionStats(media->previewFrame()); }
    Q_INVOKABLE QUrl learnedPortraitOutput() const { return QUrl::fromLocalFile(sandbox.filePath("竖屏风格验收.mp4")); }
    Q_INVOKABLE QVariantMap learnedExportStats() const {
        QProcess decoder;
        decoder.start("ffmpeg", {"-v","error","-ss","0.5","-i",learnedPortraitOutput().toLocalFile(),
                                 "-frames:v","1","-f","image2pipe","-vcodec","png","-"});
        if (!decoder.waitForFinished(10000) || decoder.exitCode() != 0) return {};
        return portraitCaptionStats(QImage::fromData(decoder.readAllStandardOutput(), "PNG"));
    }
    Q_INVOKABLE void insertMotionFixture(int index) {
        const auto doc = QJsonObject::fromVariantMap(studio->project());
        const QString title = QStringLiteral("卡片 %1").arg(index);
        const QJsonObject command{{"atMs", 0}, {"durationMs",1200},
            {"motion", QJsonObject{{"mode","insert"},{"kind","bars"},{"title",title},
                                   {"unit","分"},{"items",QJsonArray{QJsonObject{{"label","A"},{"value",index}},
                                                                    QJsonObject{{"label",title},{"value",index+2}}}},{"theme",index == 1 ? "playful" : "technical"}}}};
        auto asset = MotionGraphics::placeholder(doc, MotionGraphics::plan(doc, command), QStringLiteral("test-motion-%1").arg(index));
        const auto path = sandbox.filePath(QStringLiteral("motion-%1.mp4").arg(index));
        if (!QFile::copy(sandbox.filePath("无声.mp4"), path)) qFatal("Cannot copy motion fixture");
        asset["path"] = path;
        studio->perform("placeMotionClip", QVariantMap{{"command",command.toVariantMap()},{"asset",asset.toVariantMap()}});
    }
    Q_INVOKABLE QUrl outputFile() const { return QUrl::fromLocalFile(sandbox.filePath("字幕验收.mp4")); }
    Q_INVOKABLE bool exportHasTopCaption() const {
        QProcess decoder;
        decoder.start("ffmpeg", {"-v","error","-ss","0.5","-i",outputFile().toLocalFile(),
                                 "-frames:v","1","-f","image2pipe","-vcodec","png","-"});
        if (!decoder.waitForFinished(10000) || decoder.exitCode() != 0) return false;
        return yellowOnTop(QImage::fromData(decoder.readAllStandardOutput(), "PNG"));
    }
    Q_INVOKABLE void enterText(QQuickItem *input, const QString &text) {
        QInputMethodEvent event;
        event.setCommitString(text);
        QCoreApplication::sendEvent(input, &event);
    }
    Q_INVOKABLE void confirm(QQuickItem *input, int modifiers = Qt::NoModifier) {
        const auto keys = Qt::KeyboardModifiers::fromInt(modifiers);
        QKeyEvent press(QEvent::KeyPress, Qt::Key_Return, keys, "\r");
        QKeyEvent release(QEvent::KeyRelease, Qt::Key_Return, keys, "\r");
        QCoreApplication::sendEvent(input->window(), &press);
        QCoreApplication::sendEvent(input->window(), &release);
    }

  public slots:
    void captureLogFolder(const QUrl &url) { openedLogFolder = url; }

    void applicationAvailable() {
        QCoreApplication::setOrganizationName("AntInspectorFlowTest");
        QCoreApplication::setApplicationName("inspector-ui");
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, sandbox.path());
        QQuickStyle::setStyle("Basic");
        registerMediaTypes();
    }

    void qmlEngineAvailable(QQmlEngine *engine) {
        if (!sandbox.isValid()) qFatal("Temporary inspector library is unavailable");
        const QString video = sandbox.filePath("有声.mp4");
        const QString silent = sandbox.filePath("无声.mp4");
        const QString still = sandbox.filePath("图片.png");
        const QString audio = sandbox.filePath("音频.wav");
        const QString portrait = sandbox.filePath("竖屏预览.mp4");
        const auto codec = QStringLiteral("mpeg4");
        ffmpeg({"-f","lavfi","-i","testsrc2=size=192x108:rate=25:duration=2.4",
                "-f","lavfi","-i","sine=frequency=440:duration=2.4",
                "-c:v",codec,"-c:a","aac","-shortest", video});
        ffmpeg({"-i", video, "-an","-c:v","copy", silent});
        ffmpeg({"-i", video, "-vn","-t","2.4","-c:a","pcm_s16le", audio});
        ffmpeg({"-f","lavfi","-i","testsrc2=size=144x256:rate=25:duration=2.4",
                "-c:v",codec,"-pix_fmt","yuv420p",portrait});
        QImage image(192, 108, QImage::Format_RGB32);
        image.fill(QColor("#408DA6"));
        if (!image.save(still)) qFatal("Could not write the local test image");
        QVariantList urls;
        for (const auto &file : {video, silent, still, audio})
            urls << QUrl::fromLocalFile(file);

        media = std::make_unique<MediaEngine>();
        studio = std::make_unique<Studio>(sandbox.path(), media.get());
        auto context = engine->rootContext();
        context->setContextProperty("media", media.get());
        context->setContextProperty("studio", studio.get());
        context->setContextProperty("nativePlaybackAvailable", QGuiApplication::platformName() == "cocoa");
        context->setContextProperty("fixtureFiles", urls);
        context->setContextProperty("motionRuntimeAvailable", !qEnvironmentVariableIsEmpty("ANT_MOTION_RUNTIME"));
        context->setContextProperty("portraitPreviewFixture", QUrl::fromLocalFile(portrait));
        context->setContextProperty("asrPreviewFixture", qEnvironmentVariableIsEmpty("ANTCUT_ASR_UI_SAMPLE")
            ? QUrl{} : QUrl::fromLocalFile(qEnvironmentVariable("ANTCUT_ASR_UI_SAMPLE")));
        QUrl spokenVideo;
        const auto sample = qEnvironmentVariable("ANTCUT_ASR_UI_SAMPLE");
        if (!sample.isEmpty()) {
            const auto path = sandbox.filePath("视频原声.mp4");
            ffmpeg({"-f", "lavfi", "-i", "color=size=192x108:rate=25", "-i", sample,
                    "-c:v", codec, "-c:a", "aac", "-shortest", path});
            spokenVideo = QUrl::fromLocalFile(path);
        }
        context->setContextProperty("spokenVideoFixture", spokenVideo);
        context->setContextProperty("inspectorFixture", this);
        context->setContextProperty("captureDirectory", qEnvironmentVariable("ANTCUT_INSPECTOR_SCREENSHOTS"));
    }
};
QUICK_TEST_MAIN_WITH_SETUP(inspector_ui, InspectorTest)
#include "driver.moc"
