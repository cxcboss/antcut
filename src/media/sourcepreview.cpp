#include "mediaengine.h"
#include <QCache>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QImageReader>
#include <QJsonArray>
#include <QPainter>
#include <QQmlEngine>
#include <QQuickPaintedItem>
#include <QTimer>
#include <QtConcurrentRun>

bool MediaEngine::openSource(const QVariantMap &asset) {
    auto playbackFields = asset;
    playbackFields.remove("filmstrip");
    playbackFields.remove("waveform");
    const auto source = QJsonObject::fromVariantMap(playbackFields);
    const auto kind = source["kind"].toString();
    const auto duration = source["durationMs"].toInteger();
    if ((kind != "video" && kind != "audio") || duration <= 0 ||
        !QFileInfo(source["path"].toString()).isFile()) {
        closeSource();
        return false;
    }
    const QJsonObject clip{{"id", "source-preview"}, {"assetId", source["id"]},
                           {"track", kind}, {"startMs", 0}, {"inMs", 0}, {"durationMs", duration}};
    setPreviewLimit(720);
    setTimeline({{"id", "source-preview"}, {"width", qMax(2, source["width"].toInt(640))},
                 {"height", qMax(2, source["height"].toInt(360))}, {"fps", source["fps"].toDouble(30)},
                 {"assets", QJsonArray{source}}, {"clips", QJsonArray{clip}}});
    return durationMs() > 0;
}

class SourceFrame : public QQuickPaintedItem {
    Q_OBJECT
    Q_PROPERTY(MediaEngine *player READ sourcePlayer CONSTANT)
    Q_PROPERTY(qint64 decodedPositionMs READ decodedPositionMs NOTIFY decodedChanged)
public:
    explicit SourceFrame(QQuickItem *parent = nullptr) : QQuickPaintedItem(parent) {
        timer.setSingleShot(true);
        timer.setInterval(32);
        connect(&timer, &QTimer::timeout, this, &SourceFrame::decode);
        connect(&watcher, &QFutureWatcherBase::finished, this, [this] {
            auto frame = watcher.result();
            decoding = false;
            if (!frame.isNull())
                cache.insert(inFlight.cacheKey, new QImage(frame), frame.sizeInBytes());
            // Draw arrivals for the active source, even while its requested time keeps moving.
            if (inFlight.sameSource(requested) && !frame.isNull() &&
                decodedPosition != requested.position) {
                showFrame(std::move(frame), inFlight.position);
            }
            if (requested.valid() && inFlight.cacheKey != requested.cacheKey) decode();
        });
    }
    Q_INVOKABLE void requestFrame(const QVariantMap &asset, qint64 at) {
        const auto id = asset.value("id").toString();
        const auto original = asset.value("path").toString();
        const bool still = asset.value("kind").toString() == "image";
        const auto proxy = still ? QString{} : asset.value("proxyPath").toString();
        Request next = requested;
        if (id != requested.asset || original != requested.original || proxy != requested.proxy || still != requested.image) {
            next.asset = id;
            next.original = original;
            next.proxy = proxy;
            next.image = still;
            if (!QFileInfo(original).isFile()) { clearFrame(); return; }
            next.path = !proxy.isEmpty() && QFileInfo(proxy).isFile() ? proxy : original;
            next.modified = QFileInfo(next.path).lastModified().toMSecsSinceEpoch();
        }
        const auto span = asset.value("durationMs").toLongLong();
        next.position = next.image ? 0 : qBound<qint64>(0, at / 40 * 40, qMax<qint64>(0, span - 1));
        const bool same = next.sameSource(requested);
        if (same && next.position == requested.position) return;
        if (!same && !image.isNull()) showFrame({}, -1);
        next.cacheKey = next.asset + QChar(0) + next.path + QChar(0) + QString::number(next.modified)
                      + QChar(0) + QString::number(next.position);
        requested = std::move(next);
        if (const auto *saved = cache.object(requested.cacheKey)) showFrame(*saved, requested.position);
        else if (!decoding && !timer.isActive()) timer.start();
    }
    Q_INVOKABLE void clearFrame() {
        requested = {};
        timer.stop();
        if (!image.isNull()) showFrame({}, -1);
    }
    MediaEngine *sourcePlayer() { return &player; }
    qint64 decodedPositionMs() const { return decodedPosition; }
    void paint(QPainter *painter) override {
        if (image.isNull()) return;
        const auto size = image.size().scaled(boundingRect().size().toSize(), Qt::KeepAspectRatio);
        const QRectF target(boundingRect().center() - QPointF(size.width() / 2.0, size.height() / 2.0), size);
        painter->setRenderHint(QPainter::SmoothPixmapTransform);
        painter->drawImage(target, image);
    }
signals:
    void decodedChanged();
private:
    struct Request {
        QString asset;
        QString original;
        QString proxy;
        QString path;
        QString cacheKey;
        qint64 modified = 0;
        qint64 position = 0;
        bool image = false;
        bool valid() const { return !path.isEmpty(); }
        bool sameSource(const Request &other) const {
            return asset == other.asset && path == other.path && modified == other.modified;
        }
    };
    void showFrame(QImage frame, qint64 at) {
        image = std::move(frame);
        decodedPosition = at;
        update();
        emit decodedChanged();
    }
    void decode() {
        if (!requested.valid() || decoding || decodedPosition == requested.position) return;
        if (const auto *saved = cache.object(requested.cacheKey)) {
            showFrame(*saved, requested.position);
            return;
        }
        inFlight = requested;
        decoding = true;
        watcher.setFuture(QtConcurrent::run([request = inFlight] {
            constexpr int edge = 640;
            if (!request.image) return MediaEngine::sourceVideoFrame(request.path, request.position, edge);
            QImageReader reader(request.path);
            reader.setAutoTransform(true);
            auto size = reader.size();
            if (qMax(size.width(), size.height()) > edge)
                reader.setScaledSize(size.scaled(QSize(edge, edge), Qt::KeepAspectRatio));
            return reader.read();
        }));
    }
    MediaEngine player;
    QFutureWatcher<QImage> watcher;
    bool decoding = false;
    QTimer timer;
    QCache<QString, QImage> cache{24 * 1024 * 1024};
    Request requested;
    Request inFlight;
    QImage image;
    qint64 decodedPosition = -1;
};

void registerSourcePreviewTypes() {
    qmlRegisterType<SourceFrame>("Ant.Media", 1, 0, "SourceFrame");
}
#include "sourcepreview.moc"
