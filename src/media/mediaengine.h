#pragma once
#include <functional>

#include <QObject>
#include <QJsonObject>
#include <QImage>
#include <QRectF>
#include <atomic>
#include <memory>
#ifdef Q_OS_MACOS
namespace ManualSavedOutputMac { class Capture; }
#endif

class MediaEngine final : public QObject {
    Q_OBJECT
    Q_PROPERTY(qint64 positionMs READ positionMs NOTIFY positionChanged)
    Q_PROPERTY(qint64 hoverPositionMs READ hoverPositionMs NOTIFY hoverPositionChanged)
#ifdef Q_OS_WIN
    Q_PROPERTY(qint64 pausedFramePositionMs READ pausedFramePositionMs NOTIFY pausedFramePositionChanged)
#endif
    Q_PROPERTY(bool playing READ playing NOTIFY playingChanged)
    Q_PROPERTY(bool scrubbing READ scrubbing NOTIFY scrubbingChanged)
    Q_PROPERTY(qint64 durationMs READ durationMs NOTIFY durationChanged)
    Q_PROPERTY(bool preparingTimeline READ preparingTimeline NOTIFY preparingTimelineChanged)
    Q_PROPERTY(bool hasPreviewFrame READ hasPreviewFrame NOTIFY frameChanged)
    Q_PROPERTY(bool exporting READ exporting NOTIFY exportChanged)
    Q_PROPERTY(double exportProgress READ exportProgress NOTIFY exportChanged)
  public:
    explicit MediaEngine(QObject *parent = nullptr);
    ~MediaEngine() override;
    qint64 positionMs() const;
    qint64 hoverPositionMs() const;
#ifdef Q_OS_WIN
    // Timeline time of the retained paused composite, not a source PTS or a swap receipt.
    // -1 for playback, invalidated, missing or fallback layers. May differ from positionMs().
    qint64 pausedFramePositionMs() const;
#endif
    bool playing() const;
    bool scrubbing() const { return scrubActive; }
    qint64 durationMs() const;
    bool preparingTimeline() const { return timelinePreparing; }
    bool hasPreviewFrame() const { return (!timelinePreparing || retainedTimelineFrame) && !previewSize().isEmpty(); }
    bool exporting() const;
    double exportProgress() const;
    Q_INVOKABLE void seek(qint64);
    Q_INVOKABLE void beginScrub();
    Q_INVOKABLE void scrubTo(qint64);
    Q_INVOKABLE void endScrub();
    Q_INVOKABLE void hoverPreview(qint64 timeMs);
    Q_INVOKABLE void clearHoverPreview();
    Q_INVOKABLE void playPause();
    Q_INVOKABLE void stop();
    Q_INVOKABLE void cancelExport();
    Q_INVOKABLE bool openSource(const QVariantMap &asset);
    Q_INVOKABLE void closeSource() { setTimeline({}); }
    void setPreviewLimit(int longEdge);
    void setTimeline(const QJsonObject &, bool preservePreviewFrame = false, bool prepareInBackground = false);
    void cancelTimelinePreparation();
    static QJsonObject probe(const QString &path);
    static QString proxyFilePath(const QString &path, const QString &cacheDir);
    static QString makeProxy(const QString &path, const QString &cacheDir,
                             const std::shared_ptr<std::atomic_bool> &cancel = {}, bool *sourceHasAudio = nullptr,
                             const std::function<void(int)> &progress = {});
    static QJsonObject timelineArtwork(const QString &path, const QString &cacheDir);
    static QList<QImage> reviewFrames(const QJsonObject &document, const QList<qint64> &times, int longEdge = 320);
    static bool thumbnail(const QString &path, const QString &destination);
    static QImage sourceVideoFrame(const QString &path, qint64 atMs, int edge);
    void exportProject(const QJsonObject &, const QString &outputPath);
    // CPU access is lazy. The Qt Quick Metal surface samples the native buffer directly.
    const QImage &previewFrame() const;
#ifdef Q_OS_MACOS
    const QImage &previewCaption(QRectF &rect) const;
#endif
    void *nativePreviewBuffer() const;
    QSize previewSize() const;
  signals:
    void positionChanged();
    void hoverPositionChanged();
#ifdef Q_OS_WIN
    void pausedFramePositionChanged();
#endif
    void playingChanged();
    void scrubbingChanged();
    void durationChanged();
    void preparingTimelineChanged();
    void exportChanged();
    void exportFinished(QString path, QString error);
    void mediaError(QString message);
    void frameChanged();
    void hoverFrameReady(qint64 timeMs);

  private:
    friend class Studio;
    // Private invocation completion; the public signal remains an observer.
    using ExportCompletion = std::function<void(const QString &, const QString &)>;
#ifdef Q_OS_MACOS
    void exportProjectImpl(const QJsonObject &, const QString &outputPath, ExportCompletion completion,
                           std::shared_ptr<ManualSavedOutputMac::Capture> capture = {});
    bool armManualSavedOutputStop(const std::shared_ptr<ManualSavedOutputMac::Capture> &capture) noexcept;
    void disarmManualSavedOutputStop(const std::shared_ptr<ManualSavedOutputMac::Capture> &capture) noexcept;
#else
    void exportProjectImpl(const QJsonObject &, const QString &outputPath, ExportCompletion completion);
#endif
    struct Impl;
    std::unique_ptr<Impl> d;
#ifdef Q_OS_MACOS
    struct PreparedTimeline;
    void installTimeline(const PreparedTimeline &, const QJsonObject &signature, const QJsonObject &content,
                         const QJsonArray &audioSettings, bool captionsChanged,
                         bool preservePreviewFrame);
    void setPreparingTimeline(bool value);
#endif
    bool timelinePreparing = false;
    bool retainedTimelineFrame = false;
    void tick();
    void decodeHover();
    void updateScrubPosition(qint64 position);
    void commitScrubPosition(qint64 position, bool resume);
    qint64 scrubTarget = -1;
    bool scrubActive = false;
    bool resumeAfterScrub = false;
};

void registerMediaTypes();
void registerSourcePreviewTypes();
