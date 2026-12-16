#include "mediaengine.h"
#include "derivedimage.h"
#include "proxycache.h"
#include "audiomix.h"
#include "core/transitions.h"
#include "core/edits.h"
#include "audioeffects.h"
#include "portablecolor.h"
#include "stickers.h"

#include <QAudioOutput>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QFutureWatcher>
#include <QImageReader>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLockFile>
#include <QMediaMetaData>
#include <QMediaPlayer>
#include <QPainter>
#include <QPainterPath>
#include <QPointer>
#include <QProcess>
#include <QQuickItem>
#include <QQuickWindow>
#include <QSaveFile>
#include <QSGSimpleTextureNode>
#include <QSet>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTextLayout>
#include <QTimer>
#include <QUuid>
#include <QVideoFrame>
#include <QVideoSink>
#include <QtConcurrent>
#include <QtEndian>
#include <algorithm>
#include <climits>
#include <cmath>
#include <map>
#include <qqml.h>
#include <stdexcept>
#include <utility>

namespace {
QString executable(const QString &name) {
    static const QString bin = QCoreApplication::applicationDirPath();
#if defined(Q_OS_WIN)
    const QString suffix = ".exe";
#else
    const QString suffix;
#endif
    for (const auto &file : {bin + "/Helpers/" + name + suffix, bin + "/" + name + suffix})
        if (QFileInfo(file).isFile()) return file;
    return QStandardPaths::findExecutable(name);
}

struct Result {
    QByteArray output;
    QString error;
};

Result run(const QString &tool, const QStringList &args, int timeoutMs = 45000,
           const std::shared_ptr<std::atomic_bool> &cancel = {},
           const std::function<void(qint64)> &progress = {}) {
    const auto binary = executable(tool);
    if (binary.isEmpty()) return {{}, "找不到随应用提供的媒体工具 " + tool};
    QProcess p;
    p.start(binary, args);
    if (!p.waitForStarted())
        return {{}, p.errorString()};
    QElapsedTimer wait;
    wait.start();
    QByteArray pending;
    auto drainProgress = [&] {
        if (!progress) return;
        pending += p.readAllStandardOutput();
        qsizetype lineEnd;
        while ((lineEnd = pending.indexOf('\n')) >= 0) {
            const auto line = pending.left(lineEnd).trimmed();
            pending.remove(0, lineEnd + 1);
            if (line.startsWith("out_time_us="))
                progress(line.mid(12).toLongLong() / 1000);
        }
    };
    while (p.state() != QProcess::NotRunning) {
        p.waitForFinished(60);
        drainProgress();
        if ((cancel && cancel->load()) || (timeoutMs > 0 && wait.elapsed() >= timeoutMs)) {
            p.kill();
            p.waitForFinished();
            return {{}, cancel && cancel->load() ? QStringLiteral("操作已取消") : QStringLiteral("媒体工具处理超时")};
        }
    }
    drainProgress();
    if (p.exitStatus() != QProcess::NormalExit || p.exitCode()) {
        const auto detail = QString::fromUtf8(p.readAllStandardError()).trimmed().right(550);
        return {{}, detail.isEmpty() ? QStringLiteral("媒体工具处理失败") : detail};
    }
    return {p.readAllStandardOutput(), {}};
}

QString seconds(qint64 ms) { return QString::number(ms / 1000., 'f', 6); }
QString decimal(double value) { return QString::number(value, 'f', 6); }
QString uniqueName() { return QUuid::createUuid().toString(QUuid::WithoutBraces); }

QImage readImage(const QString &path) {
    QImageReader reader(path);
    reader.setAutoTransform(true);
    return reader.read();
}

QString scaledFilter(int edge) {
    return QString("scale='min(iw,%1)':'min(ih,%1)':force_original_aspect_ratio=decrease:force_divisible_by=2").arg(edge);
}

QImage readFrame(const QString &path, qint64 time, int edge,
                 const std::shared_ptr<std::atomic_bool> &cancel = {}, bool alpha = false) {
    const auto result = run("ffmpeg", {"-nostdin", "-v", "error", "-ss", seconds(time), "-i", path,
                                       "-map", "0:v:0", "-vf", scaledFilter(edge), "-frames:v", "1", "-threads", "1",
                                       "-c:v", alpha ? "png" : "bmp", "-pix_fmt", alpha ? "rgba" : "bgr24",
                                       "-f", "image2pipe", "pipe:1"}, 20000, cancel);
    return QImage::fromData(result.output, alpha ? "PNG" : "BMP");
}

QString identity(const QString &path) {
    const QFileInfo file(path);
    auto key = file.canonicalFilePath().toUtf8() + '\0' + QByteArray::number(file.size()) + '\0' +
               QByteArray::number(file.lastModified().toMSecsSinceEpoch());
    return QString::fromLatin1(QCryptographicHash::hash(key, QCryptographicHash::Sha256).toHex());
}

qint64 startOf(const QJsonObject &clip) { return qMax<qint64>(0, clip["startMs"].toInteger()); }
qint64 lengthOf(const QJsonObject &clip) { return qMax<qint64>(0, clip["durationMs"].toInteger()); }
qint64 endOf(const QJsonObject &clip) { return startOf(clip) + lengthOf(clip); }
bool active(const QJsonObject &clip, qint64 position) {
    return !clip["disabled"].toBool() && startOf(clip) <= position && position < endOf(clip);
}
double rateOf(const QJsonObject &clip) {
    return std::clamp(clip["sourceDurationMs"].toInteger(qRound64(lengthOf(clip) * clip["speed"].toDouble(1))) /
                          double(qMax<qint64>(1, lengthOf(clip))), .01, 100.);
}
qint64 sourceTime(const QJsonObject &clip, qint64 position) {
    return qMax<qint64>(0, clip["inMs"].toInteger()) + qRound64((position - startOf(clip)) * rateOf(clip));
}

struct Timeline {
    QSize size;
    int fps = 30;
    qint64 duration = 0;
    QHash<QString, QJsonObject> assets;
    QList<QJsonObject> clips;
    QList<Transition::Cut> cuts;

    explicit Timeline(const QJsonObject &doc = {}) {
        size = QSize(std::clamp(doc["width"].toInt(1920), 2, 8192) & ~1,
                     std::clamp(doc["height"].toInt(1080), 2, 8192) & ~1);
        fps = std::clamp(doc["fps"].toInt(30), 1, 120);
        for (const auto &entry : doc["assets"].toArray()) {
            const auto asset = entry.toObject();
            assets.insert(asset["id"].toString(), asset);
        }
        cuts = Transition::cuts(doc);
        for (const auto &entry : Transition::renderClips(doc, cuts)) {
            const auto clip = entry.toObject();
            duration = qMax(duration, endOf(clip));
            if (lengthOf(clip) && !clip["disabled"].toBool())
                clips.append(clip);
        }
        std::stable_sort(clips.begin(), clips.end(), [](const auto &a, const auto &b) {
            return a["videoLaneOrder"].toInt() < b["videoLaneOrder"].toInt();
        });
    }

    QJsonObject asset(const QJsonObject &clip) const { return assets.value(clip["assetId"].toString()); }
    QList<QJsonObject> picturesAt(qint64 position) const {
        QList<QJsonObject> pictures;
        for (const auto &clip : clips)
            if (clip["track"] == "video" && active(clip, position)) pictures.append(clip);
        return pictures;
    }
    QList<QJsonObject> captionsAt(qint64 position) const {
        QList<QJsonObject> captions;
        for (const auto &clip : clips)
            if (clip["track"] == "subtitle" && active(clip, position) && !clip["text"].toString().isEmpty())
                captions.append(clip);
        return captions;
    }
};

double fadeMultiplier(const QJsonObject &clip, qint64 position, bool audio) {
    const auto length = lengthOf(clip);
    const auto at = position - startOf(clip);
    const auto fadeIn = qBound<qint64>(0, audio ? clip["audioFadeInMs"].toInteger(clip["fadeInMs"].toInteger()) :
                                                  clip["fadeInMs"].toInteger(), length);
    const auto fadeOut = qBound<qint64>(0, audio ? clip["audioFadeOutMs"].toInteger(clip["fadeOutMs"].toInteger()) :
                                                   clip["fadeOutMs"].toInteger(), length - fadeIn);
    if (fadeIn && at < fadeIn) return std::clamp(at / double(fadeIn), 0., 1.);
    if (fadeOut && at > length - fadeOut) return std::clamp((length - at) / double(fadeOut), 0., 1.);
    return 1.;
}

struct ColorAdjustment {
    double saturation, contrast, brightness, red, green, blue;
    bool hasColorBalance() const { return red != 0 || green != 0 || blue != 0; }
    bool active() const { return saturation != 1 || contrast != 1 || brightness != 0 || hasColorBalance(); }
};
ColorAdjustment adjustment(const QJsonObject &clip) {
    const auto look = clip["look"].toObject();
    const auto preset = look["preset"].toString();
    const auto warmth = .002 * std::clamp(clip["temperature"].toDouble(), -100., 100.) +
        (preset == "warm" ? .08 : preset == "cool" ? -.08 : 0.);
    const auto tint = .0015 * std::clamp(clip["tint"].toDouble(), -100., 100.);
    return {std::clamp((look["preset"] == "mono" ? 0. : look["saturation"].toDouble(1)) *
                           (1 + clip["saturation"].toDouble() / 100.), 0., 3.),
            std::clamp(look["contrast"].toDouble(1) * (1 + .008 * clip["contrast"].toDouble()), .1, 3.),
            std::clamp(look["brightness"].toDouble() + .003 * clip["brightness"].toDouble(), -.9, .9),
            warmth + tint / 2, -tint, -warmth + tint / 2};
}
void applyColor(QImage &image, const ColorAdjustment &look) {
    if (!look.active()) return;
    image = image.convertToFormat(QImage::Format_ARGB32);
    auto channel = [&](int value, double gray, double balance) {
        return qBound(0, qRound((gray + (value - gray) * look.saturation - 128.) * look.contrast +
                                128. + (look.brightness + balance) * 255), 255);
    };
    for (int y = 0; y < image.height(); ++y) {
        auto *row = reinterpret_cast<QRgb *>(image.scanLine(y));
        for (int x = 0; x < image.width(); ++x) {
            const auto rgb = row[x];
            const double gray = .299 * qRed(rgb) + .587 * qGreen(rgb) + .114 * qBlue(rgb);
            row[x] = qRgba(channel(qRed(rgb), gray, look.red), channel(qGreen(rgb), gray, look.green),
                           channel(qBlue(rgb), gray, look.blue), qAlpha(rgb));
        }
    }
}

void drawCaptions(QPainter &painter, const QList<QJsonObject> &captions, QSize canvas, QSize project) {
    const QRectF safe(canvas.width() / 12., canvas.height() / 12., canvas.width() * 5 / 6., canvas.height() * 5 / 6.);
    const int shortEdge = qMin(canvas.width(), canvas.height());
    const double previewScale = shortEdge / double(qMin(project.width(), project.height()));
    double bottom = safe.bottom(), top = safe.top();
    painter.setRenderHint(QPainter::TextAntialiasing);
    painter.setRenderHint(QPainter::Antialiasing);
    for (const auto &caption : captions) {
        const auto text = caption["text"].toString();
        QFont font;
        const auto family = caption["fontFamily"].toString();
        if (!family.isEmpty() && family != "system") font.setFamily(family);
        const auto sizeRatio = caption["fontSizeRatio"].toDouble();
        const double pixels = sizeRatio > 0 ? shortEdge * sizeRatio :
            caption["fontSize"].toDouble(qMax(14., qMin(project.width(), project.height()) * .048)) * previewScale;
        font.setPixelSize(qMax(1, qRound(pixels)));
        font.setWeight(caption["bold"].toBool(true) ? QFont::DemiBold : QFont::Normal);
        font.setItalic(caption["italic"].toBool());
        font.setUnderline(caption["underline"].toBool());
        font.setLetterSpacing(QFont::AbsoluteSpacing, caption["letterSpacing"].toDouble() * previewScale);
        QString paragraph = text;
        paragraph.replace(QChar(u'\n'), QChar(QChar::LineSeparator));
        QTextLayout layout(paragraph, font);
        QTextOption option;
        option.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
        layout.setTextOption(option);
        layout.beginLayout();
        QRectF ink;
        double height = 0;
        const auto align = caption["horizontalAlign"].toString();
        while (true) {
            auto line = layout.createLine();
            if (!line.isValid()) break;
            line.setLineWidth(safe.width());
            const double width = line.naturalTextWidth();
            const double spare = safe.width() - width;
            const double x = safe.x() + (align == "left" ? 0 : align == "right" ? spare : spare / 2);
            line.setPosition(QPointF(x, height));
            ink = ink.united(QRectF(x, height, qMax(1., width), line.height()));
            height += line.height() + caption["lineSpacing"].toDouble() * previewScale;
        }
        layout.endLayout();
        const auto anchor = caption["verticalAlign"].toString();
        QPointF offset(0, anchor == "top" ? top :
                           anchor == "center" ? safe.center().y() - ink.center().y() : bottom - ink.height());
        if (caption["captionX"].isDouble()) offset.setX(caption["captionX"].toDouble() * canvas.width() - ink.center().x());
        if (caption["captionY"].isDouble()) offset.setY(caption["captionY"].toDouble() * canvas.height() - ink.center().y());
        if (anchor == "top") top += ink.height();
        else bottom -= ink.height();

        const double strokeRatio = caption["outlineWidthRatio"].toDouble();
        const double stroke = caption["outlineEnabled"].toBool() ?
            (strokeRatio > 0 ? shortEdge * strokeRatio : caption["outlineWidth"].toDouble(3) * previewScale) : 0;
        const double padding = std::max({2., pixels / 5, stroke + 1});
        if (caption["backplate"].toBool(true)) {
            QColor background(caption["backplateColor"].toString("#000000"));
            background.setAlphaF(std::clamp(caption["backplateOpacity"].toDouble(160. / 255), 0., 1.));
            painter.setPen(Qt::NoPen);
            painter.setBrush(background);
            painter.drawRoundedRect(ink.translated(offset).adjusted(-padding, -padding, padding, padding), padding, padding);
        }
        if (stroke > 0) {
            QPainterPath path;
            for (const auto &run : layout.glyphRuns()) {
                const auto glyphs = run.glyphIndexes();
                const auto positions = run.positions();
                const auto face = run.rawFont();
                for (qsizetype i = 0; i < qMin(glyphs.size(), positions.size()); ++i) {
                    auto shape = face.pathForGlyph(glyphs[i]);
                    shape.translate(positions[i] + offset);
                    path.addPath(shape);
                }
            }
            QPen outline(QColor(caption["outlineColor"].toString("#000000")), stroke * 2);
            const auto join = caption["outlineJoin"].toString();
            outline.setJoinStyle(join == "miter" ? Qt::MiterJoin : join == "bevel" ? Qt::BevelJoin : Qt::RoundJoin);
            painter.setPen(outline);
            painter.setBrush(Qt::NoBrush);
            painter.drawPath(path);
        }
        painter.setPen(QColor(caption["color"].toString("#ffffff")));
        layout.draw(&painter, offset);
    }
}

struct CaptionRaster {
    QList<QJsonObject> active;
    QImage image;
    QSize project;

    const QImage &forFrame(const QList<QJsonObject> &captions, QSize size, QSize projectSize) {
        if (captions == active && (captions.isEmpty() || (image.size() == size && project == projectSize))) return image;
        active = captions;
        project = projectSize;
        image = {};
        if (!active.isEmpty()) {
            image = QImage(size, QImage::Format_ARGB32_Premultiplied);
            image.fill(Qt::transparent);
            QPainter painter(&image);
            drawCaptions(painter, active, size, project);
        }
        return image;
    }
};

QImage compose(const QHash<QString, QImage> &frames, const Timeline &timeline, QSize size, qint64 position,
               CaptionRaster *captionRaster = nullptr) {
    QImage canvas(size, QImage::Format_RGB32);
    canvas.fill(Qt::black);
    QPainter painter(&canvas);
    for (const auto &clip : timeline.picturesAt(position)) {
        auto frame = frames.value(clip["id"].toString());
        if (frame.isNull()) continue;
        const auto fit = frame.size().scaled(size, Qt::KeepAspectRatio);
        const auto look = adjustment(clip);
        const PortableColor::Detail detail(clip);
        if (look.active() || detail.active()) {
            if (fit != frame.size()) frame = frame.scaled(fit, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
            applyColor(frame, look);
            detail.apply(frame);
        }
        painter.setRenderHint(QPainter::SmoothPixmapTransform);
        painter.save();
        painter.translate((.5 + clip["positionX"].toDouble() / timeline.size.width()) * size.width(),
                          (.5 + clip["positionY"].toDouble() / timeline.size.height()) * size.height());
        painter.rotate(clip["rotation"].toDouble());
        painter.scale(clip["scaleX"].toDouble(1) * (clip["flipX"].toBool() ? -1 : 1), clip["scaleY"].toDouble(1));
        painter.setOpacity(std::clamp(clip["opacity"].toDouble(1) * fadeMultiplier(clip, position, false), 0., 1.));
        painter.drawImage(QRectF(-fit.width() / 2., -fit.height() / 2., fit.width(), fit.height()), frame);
        painter.restore();
    }
    for (const auto &cut : timeline.cuts) {
        if (cut.kind == Transition::Kind::None || cut.kind == Transition::Kind::Dissolve ||
            position < cut.at - cut.before() || position >= cut.at + cut.after()) continue;
        const auto effect = Transition::frame(cut, position);
        if (effect.zoom != 1) {
            painter.end();
            const auto picture = canvas.copy();
            painter.begin(&canvas);
            painter.setRenderHint(QPainter::SmoothPixmapTransform);
            painter.drawImage(QRectF((1 - effect.zoom) * size.width() / 2 + effect.x * size.width(),
                                     (1 - effect.zoom) * size.height() / 2 + effect.y * size.height(),
                                     size.width() * effect.zoom, size.height() * effect.zoom), picture);
        }
        if (effect.matte > 0) {
            QColor matte(effect.white ? Qt::white : Qt::black);
            matte.setAlphaF(effect.matte);
            painter.fillRect(canvas.rect(), matte);
        }
        break;
    }
    for (const auto &sticker : timeline.clips)
        if (sticker["track"] == "sticker" && active(sticker, position))
            Sticker::paint(painter, sticker, size, position);
    const auto captions = timeline.captionsAt(position);
    if (captionRaster) {
        const auto &image = captionRaster->forFrame(captions, size, timeline.size);
        if (!image.isNull()) painter.drawImage(QPoint(), image);
    } else {
        drawCaptions(painter, captions, size, timeline.size);
    }
    return canvas;
}

QString imagePath(const QJsonObject &asset, bool allowProxy) {
    const auto proxy = asset["proxyPath"].toString();
    if (allowProxy && !asset["alpha"].toBool() && QFileInfo(proxy).isFile()) return proxy;
    return asset["path"].toString();
}
QImage decode(const Timeline &timeline, QSize size, qint64 position, bool allowProxy,
              const std::shared_ptr<std::atomic_bool> &cancel, bool *complete = nullptr) {
    if (cancel->load()) return {};
    QHash<QString, QImage> frames;
    for (const auto &clip : timeline.picturesAt(position)) {
        const auto asset = timeline.asset(clip);
        QImage source;
        if (asset["kind"] == "image") {
            const auto path = asset["path"].toString();
            source = readImage(path);
            if (source.isNull()) source = readFrame(path, 0, qMax(size.width(), size.height()), cancel);
        } else {
            const auto path = imagePath(asset, allowProxy);
            const auto time = qMin(sourceTime(clip, position), qMax<qint64>(0, asset["durationMs"].toInteger(LLONG_MAX) - 1));
            const bool alpha = asset["alpha"].toBool();
            source = readFrame(path, time, qMax(size.width(), size.height()), cancel, alpha);
            // Containers with variable frame times can end before their advertised duration.
            if (source.isNull() && time > 0 && !cancel->load()) {
                if (complete) *complete = false;
                source = readFrame(path, qMax<qint64>(0, time - 100), qMax(size.width(), size.height()), cancel, alpha);
            }
        }
        if (cancel->load()) return {};
        if (source.isNull() && complete) *complete = false;
        frames.insert(clip["id"].toString(), source);
    }
    return compose(frames, timeline, size, position);
}

// Mapping the rendered tracks alone does not disable FFmpeg's automatic
// first-input tags, stream dictionaries or chapters. Keep codec parameters,
// display transforms, colour and the rendered timeline separate from them.
QStringList renderedOutputOptions() {
    return {"-map_metadata:g", "-1", "-map_metadata:s", "-1", "-map_chapters", "-1"};
}

QStringList videoEncoder(QSize size, int fps, bool proxy = false) {
    const int bitrate = qBound(650, qRound(size.width() * double(size.height()) * fps / 5500.), 40000);
#if defined(Q_OS_WIN)
    return {"-c:v", "libopenh264", "-b:v", QString::number(bitrate) + "k", "-g", proxy ? "1" : QString::number(fps * 2)};
#else
    if (proxy) return {"-c:v", "libx264", "-preset", "ultrafast", "-crf", "20", "-g", "1"};
    return {"-c:v", "libx264", "-preset", "veryfast", "-crf", "16"};
#endif
}

QString rangeExpression(qint64 start, qint64 end) {
    return QString("gte(t,%1)*lt(t,%2)").arg(seconds(start), seconds(end));
}

// Timeline samples are n/fps. For [startMs, endMs) both boundaries round up.
// Splitting whole seconds keeps the arithmetic exact for nonnegative qint64
// milliseconds at all supported frame rates (1..120).
constexpr qint64 firstFrameAtOrAfter(qint64 ms, int fps) {
    return ms / 1000 * fps + (ms % 1000 * fps + 999) / 1000;
}

QString tempo(double rate) {
    QStringList parts;
    while (rate > 2) { parts << "atempo=2"; rate /= 2; }
    while (rate < .5) { parts << "atempo=0.5"; rate *= 2; }
    parts << "atempo=" + decimal(rate);
    return parts.join(',');
}

void audioEffects(QStringList &filters, const QJsonObject &clip) {
    const auto timbre = clip["audioTimbre"].toString();
    if (timbre == "deep" || timbre == "chipmunk") {
        const double shift = timbre == "deep" ? std::exp2(-4. / 12) : std::exp2(6. / 12);
        filters << "aresample=48000" << "asetrate=" + QString::number(qRound(48000 * shift))
                << "aresample=48000" << tempo(1 / shift);
    } else if (timbre == "robot") {
        filters << "tremolo=f=42:d=0.8";
    }
    for (const auto &entry : clip["audioEffects"].toArray()) {
        const auto effect = entry.toString();
        if (effect == "echo") filters << "aecho=0.8:0.9:215:0.34";
        else if (effect == "room") filters << "aecho=0.8:0.9:30|37|41|44:0.12|0.12|0.12|0.12";
        else if (effect == "phone") filters << "highpass=f=420" << "lowpass=f=2550";
        else if (effect == "tremolo") filters << "tremolo=f=5.5:d=0.36";
        else if (effect == "underwater") filters << "lowpass=f=550:p=2";
    }
}

struct ExportInputs {
    QStringList args{"-nostdin", "-hide_banner", "-v", "error", "-y", "-progress", "pipe:1",
                     "-filter_complex_threads", "2"};
    QHash<QString, int> files;
    int count = 0;

    int input(const QString &path) {
        if (files.contains(path)) return files.value(path);
        args << "-i" << path;
        files.insert(path, count);
        return count++;
    }
    int concat(const QString &path) {
        args << "-f" << "concat" << "-safe" << "0" << "-i" << path;
        return count++;
    }
    int stickerFrames(QString pattern, int fps, bool repeat) {
        if (repeat) args << "-stream_loop" << "-1";
        args << "-f" << "image2" << "-framerate" << QString::number(fps) << "-start_number" << "0"
             << "-i" << pattern;
        return count++;
    }
};

// Image2 loops a single animation cycle from disk instead of keeping an RGBA frame
// for each project frame in memory. The crop stays fixed so the overlaid position
// is identical across the cycle, including when a rotated sticker touches an edge.
bool addSticker(QStringList &graph, QString &picture, ExportInputs &inputs, const QTemporaryDir &work,
                const Timeline &timeline, const QJsonObject &clip,
                const std::shared_ptr<std::atomic_bool> &cancel) {
    QRect crop = Sticker::bounds(clip, timeline.size);
    if (crop.isEmpty()) return true;
    // The overlay filter positions in luma pixels but rounds 4:2:0 chroma origins.
    crop.setLeft(crop.x() & ~1);
    crop.setTop(crop.y() & ~1);
    const int fps = timeline.fps;
    const auto firstFrame = firstFrameAtOrAfter(startOf(clip), fps);
    const auto endFrame = firstFrameAtOrAfter(endOf(clip), fps);
    if (firstFrame >= endFrame) return true;
    const int period = Sticker::periodMs(clip);
    // Non-looping entrances hold the last frame via overlay repeatlast.
    const int cycleFrames = clip["stickerExit"].toBool() || clip["stickerId"]=="__cut" ? int(endFrame-firstFrame) : clip.value("stickerMotion").toInt()>=2
        ? 2 + qBound(100,clip.value("stickerMotionMs").toInt(600),3000)*fps/1000 : qMax(1, period * fps / 1000);
    const int count = int(qMin<qint64>(endFrame - firstFrame, cycleFrames));
    const auto prefix = "sticker-" + QString::number(inputs.count) + "-";
    QImage frame(crop.size(), QImage::Format_ARGB32_Premultiplied);
    if (frame.isNull()) throw std::runtime_error("无法分配贴纸缓存");
    for (int index = 0; index < count; ++index) {
        if (cancel->load()) return false;
        frame.fill(Qt::transparent);
        QPainter painter(&frame);
        painter.translate(-crop.topLeft());
        Sticker::paint(painter, clip, timeline.size, (firstFrame + index) * 1000 / fps);
        painter.end();
        if (!frame.save(work.filePath(prefix + QString::number(index) + ".png"), "PNG"))
            throw std::runtime_error("无法保存贴纸缓存");
    }
    const auto pattern = work.filePath(prefix).replace('%', "%%") + "%d.png";
    const int input = inputs.stickerFrames(pattern, fps, period > 0 && endFrame - firstFrame > count);
    const auto overlay = "sticker" + QString::number(input);
    graph << QString("[%1:v:0]trim=end_frame=%2,settb=expr=1/%3,setpts=N+%4[%5]")
                 .arg(input).arg(endFrame - firstFrame).arg(fps).arg(firstFrame).arg(overlay);
    const auto next = "picture" + QString::number(graph.size());
    graph << QString("[%1][%2]overlay=x=%3:y=%4:enable='gte(n,%5)*lt(n,%6)'[%7]")
                 .arg(picture, overlay).arg(crop.x()).arg(crop.y()).arg(firstFrame).arg(endFrame).arg(next);
    picture = next;
    return true;
}

QString buildCaptionSequence(const Timeline &timeline, const QTemporaryDir &work) {
    // Render the sparse sequence at the first actual sample of each state.
    // The floor of n*1000/fps preserves comparisons to integer clip times.
    // Subtract absolute positions (never sum rounded per-caption lengths);
    // concat then rescales to 1/fps with <1ms error before rounding.
    const auto sampleMs = [fps = timeline.fps](qint64 ms) {
        return firstFrameAtOrAfter(ms, fps) * 1000 / fps;
    };
    QList<qint64> boundaries{0, sampleMs(timeline.duration)};
    for (const auto &clip : timeline.clips) {
        if (clip["track"] != "subtitle" || clip["text"].toString().isEmpty()) continue;
        const auto from = sampleMs(startOf(clip)), until = sampleMs(endOf(clip));
        if (from < until) boundaries << from << until;
    }
    if (boundaries.size() == 2) return {};
    std::sort(boundaries.begin(), boundaries.end());
    boundaries.erase(std::unique(boundaries.begin(), boundaries.end()), boundaries.end());
    QByteArray manifest("ffconcat version 1.0\n");
    const auto rate = "\noption framerate " + QByteArray::number(timeline.fps) + '\n';
    QString frame;
    for (qsizetype i = 1; i < boundaries.size(); ++i) {
        QImage image(timeline.size, QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::transparent);
        QPainter painter(&image);
        drawCaptions(painter, timeline.captionsAt(boundaries[i - 1]), timeline.size, timeline.size);
        painter.end();
        frame = QString("caption-%1.png").arg(i);
        if (!image.save(work.filePath(frame), "PNG")) throw std::runtime_error("无法保存字幕缓存");
        manifest += "file " + frame.toUtf8() + rate + "duration " +
                    seconds(boundaries[i] - boundaries[i - 1]).toUtf8() + '\n';
    }
    manifest += "file " + frame.toUtf8() + rate;
    const auto path = work.filePath("caption.ffconcat");
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(manifest) != manifest.size())
        throw std::runtime_error("无法写入字幕缓存");
    return path;
}

void addVideo(QStringList &graph, QString &picture, const QJsonObject &clip, const QJsonObject &asset,
              QSize canvas, int fps, int input) {
    const auto firstFrame = firstFrameAtOrAfter(startOf(clip), fps);
    const auto endFrame = firstFrameAtOrAfter(endOf(clip), fps);
    if (firstFrame >= endFrame) return; // No picture sample; the caller still mixes audio.
    const auto length = lengthOf(clip);
    const bool still = asset["kind"] == "image";
    const auto rate = rateOf(clip);
    const auto source = qMax<qint64>(0, clip["inMs"].toInteger());
    QStringList filters;
    if (still) {
        filters << "tpad=stop_mode=clone:stop_duration=" + seconds(length) << QString("fps=%1").arg(fps)
                << QString("trim=end_frame=%1").arg(endFrame - firstFrame) << "setpts=PTS-STARTPTS";
    } else {
        if (clip["transitionHold"].toBool()) {
            filters << QString("trim=start=%1:duration=%2").arg(seconds(source), seconds(clip["sourceDurationMs"].toInteger()))
                    << "setpts=PTS-STARTPTS" << QString("fps=%1").arg(fps)
                    << "tpad=stop_mode=clone:stop_duration=" + seconds(length)
                    << QString("trim=end_frame=%1").arg(endFrame - firstFrame);
        } else {
            filters << QString("trim=start=%1:duration=%2").arg(seconds(source), seconds(qRound64(length * rate)))
                    << "setpts=(PTS-STARTPTS)/" + decimal(rate) << QString("fps=%1").arg(fps);
        }
    }
    QString inputLabel = QString("[%1:v:0]").arg(input);
    const auto look = adjustment(clip);
    const PortableColor::Detail detail(clip);
    const bool preserveAlpha = detail.active() && (asset["alpha"].toBool() || still);
    const auto branch = QString::number(graph.size());
    if (preserveAlpha) {
        graph << inputLabel + filters.join(',') + ",format=rgba,split[color" + branch + "][rgba" + branch + "]";
        graph << "[rgba" + branch + "]alphaextract[alpha" + branch + "]";
        filters.clear();
        inputLabel = "[color" + branch + "]";
    }
    if (look.saturation != 1 || look.brightness != 0 || look.contrast != 1)
        filters << QString("eq=saturation=%1:brightness=%2:contrast=%3")
                       .arg(decimal(look.saturation), decimal(look.brightness), decimal(look.contrast));
    if (look.hasColorBalance())
        filters << QString("lutrgb=r='clip(val+(%1)*maxval,0,maxval)':g='clip(val+(%2)*maxval,0,maxval)':"
                           "b='clip(val+(%3)*maxval,0,maxval)'")
                       .arg(decimal(look.red), decimal(look.green), decimal(look.blue));
    if (detail.active()) {
        filters += detail.filters();
        if (preserveAlpha) {
            graph << inputLabel + filters.join(',') + "[graded" + branch + "]";
            graph << "[graded" + branch + "][alpha" + branch + "]alphamerge[restored" + branch + "]";
            filters.clear();
            inputLabel = "[restored" + branch + "]";
        }
    }
    filters << QString("scale=%1:%2:force_original_aspect_ratio=decrease:force_divisible_by=2")
                   .arg(canvas.width()).arg(canvas.height()) << "setsar=1";
    const double sx = std::clamp(clip["scaleX"].toDouble(1), .01, 10.);
    const double sy = std::clamp(clip["scaleY"].toDouble(1), .01, 10.);
    if (sx != 1 || sy != 1) filters << QString("scale='max(2,trunc(iw*%1/2)*2)':'max(2,trunc(ih*%2/2)*2)'")
                                         .arg(decimal(sx), decimal(sy));
    if (clip["flipX"].toBool()) filters << "hflip";
    filters << "format=rgba";
    const double angle = clip["rotation"].toDouble();
    if (angle) filters << QString("rotate=%1*PI/180:ow=rotw(%1*PI/180):oh=roth(%1*PI/180):c=none").arg(decimal(angle));
    const double opacity = std::clamp(clip["opacity"].toDouble(1), 0., 1.);
    if (opacity < 1.) filters << "colorchannelmixer=aa=" + decimal(opacity);
    const auto fadeIn = qBound<qint64>(0, clip["fadeInMs"].toInteger(), length);
    const auto fadeOut = qBound<qint64>(0, clip["fadeOutMs"].toInteger(), length - fadeIn);
    if (fadeIn) filters << "fade=in:st=0:d=" + seconds(fadeIn) + ":alpha=1";
    if (fadeOut) filters << "fade=out:st=" + seconds(length - fadeOut) + ":d=" + seconds(fadeOut) + ":alpha=1";
    // Shift the existing fps output by integral ticks. A fractional-second
    // offset can round down in framesync and discard the first source frame.
    filters << QString("settb=expr=1/%1").arg(fps) << QString("setpts=PTS+%1").arg(firstFrame);
    const auto overlay = "video" + QString::number(graph.size());
    graph << inputLabel + filters.join(',') + "[" + overlay + "]";
    const auto next = "picture" + QString::number(graph.size());
    const auto x = decimal(clip["positionX"].toDouble());
    const auto y = decimal(clip["positionY"].toDouble());
    graph << QString("[%1][%2]overlay=x='(W-w)/2+(%3)':y='(H-h)/2+(%4)':eof_action=pass:"
                     "enable='gte(n,%5)*lt(n,%6)'[%7]")
                 .arg(picture, overlay, x, y).arg(firstFrame).arg(endFrame).arg(next);
    picture = next;
}

void applyTransitions(QStringList &graph, QString &picture, const Timeline &timeline) {
    QStringList zoom, x, y;
    const auto extend = [](QStringList &parts, double amount, const QString &eased) {
        if (amount != 0) parts << decimal(amount) + "*" + eased;
    };
    auto addFilter = [&](const QString &filter) {
        const auto next = "transition" + QString::number(graph.size());
        graph << QString("[%1]%2[%3]").arg(picture, filter, next);
        picture = next;
    };
    for (const auto &cut : timeline.cuts) {
        if (cut.kind == Transition::Kind::None || cut.kind == Transition::Kind::Dissolve) continue;
        const auto cutTime = seconds(cut.at);
        for (const bool outgoing : {true, false}) {
            const auto from = seconds(outgoing ? cut.at - cut.before() : cut.at);
            const auto until = seconds(outgoing ? cut.at : cut.at + cut.after());
            const auto span = seconds(outgoing ? cut.before() : cut.after());
            if (cut.kind == Transition::Kind::BlackDip || cut.kind == Transition::Kind::WhiteFlash) {
                const auto color = cut.kind == Transition::Kind::WhiteFlash ? "white" : "black";
                addFilter(QString("fade=t=%1:st=%2:d=%3:color=%4:enable='%5'")
                              .arg(outgoing ? "out" : "in", from, span, color,
                                   rangeExpression(outgoing ? cut.at - cut.before() : cut.at,
                                                   outgoing ? cut.at : cut.at + cut.after())));
                continue;
            }
            const auto phase = QString("clip(1-abs(it-%1)/%2,0,1)").arg(cutTime, span);
            const auto eased = QString("if(gte(it,%1)*lt(it,%2),%3*%3*(3-2*%3),0)").arg(from, until, phase);
            const auto motion = Transition::motion(cut, outgoing);
            extend(zoom, motion.zoom, eased);
            extend(x, motion.x, eased);
            extend(y, motion.y, eased);
        }
    }
    if (!zoom.isEmpty()) {
        const auto dx = x.isEmpty() ? QString("0") : x.join("+");
        const auto dy = y.isEmpty() ? QString("0") : y.join("+");
        addFilter(QString("zoompan=z='1+%1':x='(iw-iw/zoom)/2-(%2)*iw/zoom':y='(ih-ih/zoom)/2-(%3)*ih/zoom':"
                          "d=1:s=%4x%5:fps=%6")
                      .arg(zoom.join("+"), dx, dy).arg(timeline.size.width()).arg(timeline.size.height()).arg(timeline.fps));
    }
}

QStringList clipAudioFilters(const QJsonObject &clip) {
    const auto length = lengthOf(clip);
    const auto source = qMax<qint64>(0, clip["inMs"].toInteger());
    const auto rate = rateOf(clip);
    QStringList filters{
        QString("atrim=start=%1:duration=%2").arg(seconds(source), seconds(qRound64(length * rate))),
        "asetpts=PTS-STARTPTS"};
    if (rate != 1) filters << tempo(rate);
    audioEffects(filters, clip);
    filters << "volume='" + AudioMix::expression(clip) + "':eval=frame"
            << "atrim=duration=" + seconds(length);
    const auto fadeIn = qBound<qint64>(0, clip["audioFadeInMs"].toInteger(clip["fadeInMs"].toInteger()), length);
    const auto fadeOut = qBound<qint64>(0, clip["audioFadeOutMs"].toInteger(clip["fadeOutMs"].toInteger()), length - fadeIn);
    if (fadeIn) filters << "afade=in:st=0:d=" + seconds(fadeIn);
    if (fadeOut) filters << "afade=out:st=" + seconds(length - fadeOut) + ":d=" + seconds(fadeOut);
    return filters;
}

QString addAudio(QStringList &graph, const QJsonObject &clip, int input, int stream) {
    auto filters = clipAudioFilters(clip);
    filters << "adelay=" + QString::number(startOf(clip)) + ":all=1" << "aresample=48000";
    const auto output = "audio" + QString::number(graph.size());
    graph << QString("[%1:a:%2]%3[%4]").arg(input).arg(stream).arg(filters.join(','), output);
    return "[" + output + "]";
}

QString encode(const Timeline &timeline, const QJsonObject &doc, const QString &destination,
               const std::shared_ptr<std::atomic_bool> &cancel, const std::function<void(qint64)> &progress) {
    const auto range = doc["exportRange"].toObject();
    const auto first = qBound<qint64>(0, range["inMs"].toInteger(), timeline.duration);
    const auto last = qBound<qint64>(0, range["outMs"].toInteger(timeline.duration), timeline.duration);
    if (last <= first) return QStringLiteral("时间线选区为空，请调整入点或出点");
    const auto firstFrame = firstFrameAtOrAfter(first, timeline.fps);
    const auto endFrame = firstFrameAtOrAfter(last, timeline.fps);
    if (firstFrame >= endFrame) return QStringLiteral("选区内没有画面采样点");
    QTemporaryDir work;
    if (!work.isValid()) return QStringLiteral("无法创建媒体导出缓存");
    ExportInputs inputs;
    QStringList graph;
    graph << QString("color=c=black:s=%1x%2:r=%3:d=%4[base]")
                 .arg(timeline.size.width()).arg(timeline.size.height()).arg(timeline.fps).arg(seconds(timeline.duration));
    QString picture = "base";
    QStringList audio;
    QHash<QString, int> audioStreams;
    for (const auto &clip : timeline.clips) {
        if (cancel->load()) return QStringLiteral("导出已取消");
        const auto track = clip["track"].toString();
        if (track != "video" && track != "audio" && track != "voice") continue;
        const auto asset = timeline.asset(clip);
        const auto path = asset["path"].toString();
        if (!QFileInfo(path).isFile()) return "找不到素材文件：" + path;
        const int input = inputs.input(path);
        if (track == "video") addVideo(graph, picture, clip, asset, timeline.size, timeline.fps, input);
        if (asset["kind"] != "image" && (track != "video" || !clip["audioDetached"].toBool())) {
            if (!audioStreams.contains(path)) {
                if (asset["hasAudio"].isBool() && !asset["hasAudio"].toBool()) audioStreams.insert(path, -1);
                else audioStreams.insert(path, MediaEngine::probe(path)["audioStream"].toInt(-1));
            }
            if (audioStreams.value(path) >= 0) audio << addAudio(graph, clip, input, audioStreams.value(path));
        }
    }
    applyTransitions(graph, picture, timeline);
    for (const auto &clip : timeline.clips) {
        if (clip["track"] == "sticker" && startOf(clip) < last && endOf(clip) > first &&
            !addSticker(graph, picture, inputs, work, timeline, clip, cancel))
            return QStringLiteral("导出已取消");
    }
    const auto manifest = buildCaptionSequence(timeline, work);
    if (!manifest.isEmpty()) {
        const int input = inputs.concat(manifest);
        graph << QString("[%1][%2:v:0]overlay=eof_action=pass[captioned]").arg(picture).arg(input);
        picture = "captioned";
    }
    // Restrict the completed picture to project samples, but retain the
    // requested millisecond endpoints for the independent audio cut below.
    graph << QString("[%1]trim=start_frame=%2:end_frame=%3,setpts=PTS-STARTPTS,format=yuv420p[output]")
                 .arg(picture).arg(firstFrame).arg(endFrame);
    if (!audio.isEmpty()) {
        graph << QString("%1amix=inputs=%2:duration=longest:normalize=0,apad=whole_dur=%4,atrim=start=%3:end=%4,"
                         "asetpts=PTS-STARTPTS[sound]").arg(audio.join("")).arg(audio.size()).arg(seconds(first), seconds(last));
    }
    const auto filterFile = work.filePath("timeline.filter");
    QFile filter(filterFile);
    if (!filter.open(QIODevice::WriteOnly)) return QStringLiteral("无法创建媒体导出命令");
    const auto bytes = graph.join(";\n").toUtf8();
    if (filter.write(bytes) != bytes.size()) return QStringLiteral("无法保存媒体导出命令");
    filter.close();
    inputs.args << "-/filter_complex" << filterFile << "-map" << "[output]";
    if (!audio.isEmpty()) inputs.args << "-map" << "[sound]" << "-c:a" << "aac" << "-b:a" << "192k";
    inputs.args += renderedOutputOptions();
    inputs.args += videoEncoder(timeline.size, timeline.fps);
    inputs.args << "-movflags" << "+faststart" << "-f" << "mp4" << destination;
    return run("ffmpeg", inputs.args, 0, cancel, progress).error;
}
}

bool AudioEffects::validTimbre(const QString &id) {
    return QStringList{"original", "deep", "chipmunk", "robot"}.contains(id);
}
bool AudioEffects::validEffect(const QString &id) {
    return QStringList{"echo", "room", "phone", "tremolo", "underwater"}.contains(id);
}

QJsonObject MediaEngine::probe(const QString &path) {
    const QFileInfo file(path);
    QString kind = "other";
    QSize size;
    qint64 duration = 0;
    double fps = 0;
    bool hasAudio = false;
    int selectedAudioStream = -1;
    const auto suffix = file.suffix().toLower();
    const QStringList stillTypes{"jpg", "jpeg", "png", "webp", "bmp", "tiff", "tif", "heic", "heif", "avif", "gif"};
    if (QStringList{"srt", "vtt", "ass", "ssa"}.contains(suffix)) kind = "subtitle";
    else if (QStringList{"txt", "md"}.contains(suffix)) kind = "text";
    else if (file.isFile()) {
        if (stillTypes.contains(suffix)) {
            const auto image = readImage(path);
            if (!image.isNull()) { kind = "image"; size = image.size(); }
        }
        if (kind != "image") {
            // Only request the geometry, timing and stream selection fields used below.
            const auto result = run("ffprobe", {"-v", "error", "-show_entries",
                "stream=codec_type,codec_name,duration,width,height,avg_frame_rate:"
                "stream_disposition=attached_pic:stream_side_data=rotation:format=duration",
                "-of", "json", path}, 15000);
            const auto info = QJsonDocument::fromJson(result.output).object();
            QJsonObject video;
            int audioStream = 0;
            for (const auto &item : info["streams"].toArray()) {
                const auto stream = item.toObject();
                if (stream["codec_type"] == "audio") {
                    const auto codec = stream["codec_name"].toString();
                    if (selectedAudioStream < 0 && !codec.isEmpty() && codec != "unknown" && codec != "none" &&
                        codec != "apac") {
                        selectedAudioStream = audioStream;
                        hasAudio = true;
                    }
                    ++audioStream;
                }
                if (stream["codec_type"] == "video" && video.isEmpty() &&
                    stream["disposition"].toObject()["attached_pic"].toInt() == 0)
                    video = stream;
                duration = qMax(duration, qRound64(stream["duration"].toString().toDouble() * 1000));
            }
            duration = qMax(duration, qRound64(info["format"].toObject()["duration"].toString().toDouble() * 1000));
            if (!video.isEmpty()) {
                kind = stillTypes.contains(suffix) ? "image" : "video";
                size = QSize(video["width"].toInt(), video["height"].toInt());
                const auto ratio = video["avg_frame_rate"].toString().split('/');
                if (ratio.size() == 2 && ratio[1].toDouble() > 0) fps = ratio[0].toDouble() / ratio[1].toDouble();
                for (const auto &data : video["side_data_list"].toArray()) {
                    const auto angle = std::abs(data.toObject()["rotation"].toInt()) % 180;
                    if (angle > 45 && angle < 135) { size.transpose(); break; }
                }
            } else if (hasAudio) {
                kind = "audio";
            }
        }
    }
    return {{"name", file.fileName()}, {"path", file.absoluteFilePath()}, {"kind", kind}, {"hasAudio", hasAudio},
            {"durationMs", duration}, {"audioStream", selectedAudioStream}, {"fps", fps}, {"width", qMax(0, size.width())}, {"height", qMax(0, size.height())}};
}

QList<QImage> MediaEngine::reviewFrames(const QJsonObject &document, const QList<qint64> &times, int longEdge) {
    const Timeline timeline(document);
    const auto size = timeline.size.scaled(QSize(longEdge, longEdge), Qt::KeepAspectRatio);
    QList<QImage> frames;
    auto cancel = std::make_shared<std::atomic_bool>(false);
    for (const auto at : times) frames.append(decode(timeline, size, at, true, cancel));
    return frames;
}
QImage MediaEngine::sourceVideoFrame(const QString &path, qint64 atMs, int edge) {
    auto frame = readFrame(path, atMs, edge);
    if (frame.isNull() && atMs > 0)
        frame = readFrame(path, qMax<qint64>(0, atMs - 100), edge);
    return frame;
}
bool MediaEngine::thumbnail(const QString &path, const QString &destination) {
    auto image = readImage(path);
    if (image.isNull()) image = readFrame(path, 0, 480);
    else if (qMax(image.width(), image.height()) > 480)
        image = image.scaled(480, 480, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    if (image.isNull()) return false;
    QSaveFile output(destination);
    return output.open(QIODevice::WriteOnly) && DerivedImage::previewPixels(image).save(&output, "PNG") && output.commit();
}

QString MediaEngine::proxyFilePath(const QString &path, const QString &cacheDir) {
    return WindowsPreviewCache::target(cacheDir, identity(path));
}

QString MediaEngine::makeProxy(const QString &path, const QString &cacheDir,
                               const std::shared_ptr<std::atomic_bool> &cancel, bool *sourceHasAudio,
                               const std::function<void(int)> &progress) {
    const auto target = proxyFilePath(path, cacheDir);
    if (!QFileInfo(path).isFile() || cacheDir.isEmpty() || !QDir().mkpath(QFileInfo(target).absolutePath()))
        throw std::runtime_error("无法创建预览代理目录");
    QLockFile lock(target + ".lock");
    lock.setStaleLockTime(0);
    while (!lock.tryLock(100)) {
        if (cancel && cancel->load()) throw std::runtime_error("代理任务已暂停");
        if (lock.error() != QLockFile::LockFailedError) throw std::runtime_error("无法锁定预览代理文件");
    }
    const auto source = probe(path);
    if (sourceHasAudio) *sourceHasAudio = source["hasAudio"].toBool();
    if (source["kind"] != "video") throw std::runtime_error("找不到素材画面");
    if (completeProxyContainer(target)) {
        const auto existing = probe(target);
        if (existing["kind"] == "video" && existing["durationMs"].toInteger() > 0) return target;
    }
    const auto staging = target + "." + uniqueName() + ".mp4";
    QStringList args{"-nostdin", "-v", "error", "-y", "-progress", "pipe:1", "-i", path, "-map", "0:v:0",
                     "-vf", scaledFilter(1280), "-fps_mode", "passthrough", "-an", "-pix_fmt", "yuv420p"};
    QSize bounds(source["width"].toInt(), source["height"].toInt());
    bounds.scale(1280, 1280, Qt::KeepAspectRatio);
    args += renderedOutputOptions();
    args += videoEncoder(bounds, qMax(1, source["fps"].toInt(30)), true);
    args << "-movflags" << "+faststart" << staging;
    const auto length = qMax<qint64>(1, source["durationMs"].toInteger());
    const auto result = run("ffmpeg", args, 0, cancel, [&](qint64 done) {
        if (progress) progress(qBound(0, int(done * 100 / length), 100));
    });
    if (!result.error.isEmpty() || (cancel && cancel->load()) || !completeProxyContainer(staging) ||
        (QFileInfo::exists(target) && !QFile::remove(target)) || !QFile::rename(staging, target)) {
        QFile::remove(staging);
        throw std::runtime_error(result.error.isEmpty() ? "无法保存预览代理" : result.error.toUtf8().toStdString());
    }
    if (progress) progress(100);
    return target;
}

QJsonObject MediaEngine::timelineArtwork(const QString &path, const QString &cacheDir) {
    if (cacheDir.isEmpty() || !QFileInfo(path).isFile()) return {};
    QDir folder(QDir(cacheDir).filePath("timeline-windows-v1/" + identity(path)));
    if (!folder.mkpath(".")) return {};
    const auto manifest = folder.filePath("art.json");
    QFile stored(manifest);
    if (stored.open(QIODevice::ReadOnly)) {
        const auto cached = QJsonDocument::fromJson(stored.readAll()).object();
        bool valid = cached["waveform"].isArray() && cached["filmstrip"].isArray();
        for (const auto &entry : cached["filmstrip"].toArray())
            valid &= QFileInfo::exists(QUrl(entry.toString()).toLocalFile());
        if (valid) return cached;
    }
    const auto media = probe(path);
    const auto duration = media["durationMs"].toInteger();
    if (duration <= 0) return {};
    QJsonArray wave, strip;
    if (media["hasAudio"].toBool()) {
        const int rate = duration <= 30000 ? 4000 : 1200;
        const auto sound = run("ffmpeg", {"-nostdin", "-v", "error", "-i", path, "-map",
                                              "0:a:" + QString::number(qMax(0, media["audioStream"].toInt())),
                        "-t", "600", "-ac", "1", "-ar", QString::number(rate), "-f", "s16le", "pipe:1"}, 25000);
        const int count = duration <= 30000 ? qBound(12, int((duration + 62) / 63), 200) : 64;
        const auto samples = sound.output.size() / 2;
        for (int i = 0; i < count && samples > 0; ++i) {
            const auto begin = samples * i / count;
            const auto end = samples * (i + 1) / count;
            int peak = 0;
            for (auto s = begin; s < end; ++s)
                peak = qMax(peak, std::abs(int(qFromLittleEndian<qint16>(sound.output.constData() + s * 2))));
            wave.append(peak / 32768.);
        }
    }
    if (media["kind"] == "video") {
        const auto count = std::clamp<qint64>((duration + 999) / 1000, 2, 8);
        for (int i = 0; i < count; ++i) {
            const auto image = readFrame(path, (2 * i + 1) * duration / (2 * count), 192);
            const auto file = folder.filePath(QString("frame-%1.jpg").arg(i));
            QSaveFile output(file);
            if (!image.isNull() && output.open(QIODevice::WriteOnly) &&
                DerivedImage::previewPixels(image).save(&output, "JPEG", 78) && output.commit())
                strip.append(QUrl::fromLocalFile(file).toString(QUrl::FullyEncoded));
        }
    }
    QJsonObject result{{"waveform", wave}, {"filmstrip", strip}};
    QSaveFile output(manifest);
    if (output.open(QIODevice::WriteOnly)) {
        const auto bytes = QJsonDocument(result).toJson(QJsonDocument::Compact);
        if (output.write(bytes) == bytes.size()) output.commit();
    }
    return result;
}

struct MediaEngine::Impl {
    struct Audio {
        std::shared_ptr<QTemporaryDir> previewFolder;
        QAudioOutput output;
        QMediaPlayer player;
        Audio() { player.setAudioOutput(&output); }
    };

    struct PreparedAudio {
        struct Result {
            std::shared_ptr<QTemporaryDir> folder;
            QString error;
        };
        QString source;
        QFuture<Result> render;
        std::shared_ptr<std::atomic_bool> cancel = std::make_shared<std::atomic_bool>(false);
        ~PreparedAudio() { cancel->store(true); }
    };

    struct Picture {
        QVideoSink sink;
        QMediaPlayer player;
        QImage frame;
        QFutureWatcher<QImage> transparentFrame;
        std::shared_ptr<std::atomic_bool> cancel = std::make_shared<std::atomic_bool>(false);
        bool nativeAlpha = false;
        Picture() { player.setVideoSink(&sink); }
        ~Picture() { cancel->store(true); }
    };

    QJsonObject document;
    Timeline timeline;
    int limit = 1280;
    qint64 position = 0, hovered = -1;
    qint64 hoverShown = -1;
    qint64 anchor = 0, previousDecode = -1;
    bool playing = false, exporting = false;
    bool pending = false, decoderBusy = false;
    quint64 renderGeneration = 0;
    struct PreviewKey {
        quint64 generation = 0;
        qint64 position = -1;
        QSize size;
        bool allowProxy = false;
        bool operator==(const PreviewKey &) const = default;
    };
    struct Decoded { QImage image; bool complete = true; };
    PreviewKey flight, parked, skim;
    bool flightHover = false;
    PreviewKey previewKey(qint64 at, bool hoverRequest) const {
        auto canvas = size();
        if (hoverRequest && qMax(canvas.width(), canvas.height()) > 960)
            canvas.scale(960, 960, Qt::KeepAspectRatio);
        return {renderGeneration, qBound<qint64>(0, at, qMax<qint64>(0, timeline.duration - 1)),
                canvas, hoverRequest || limit > 0};
    }
    QElapsedTimer clock;
    QTimer timer;
    QImage frame, hover;
    std::map<QString, std::unique_ptr<Picture>> pictures;
    QFutureWatcher<Decoded> decoder;
    QFutureWatcher<QImage> painter;
    bool painterBusy = false;
    qint64 lastPlaybackFrame = -1;
    const std::shared_ptr<CaptionRaster> captions = std::make_shared<CaptionRaster>();
    QFutureWatcher<QString> encoder;
    std::shared_ptr<std::atomic_bool> stopDecode = std::make_shared<std::atomic_bool>(false);
    std::shared_ptr<std::atomic_bool> cancel;
    std::map<QString, std::unique_ptr<Audio>> audio;
    std::map<QString, std::unique_ptr<PreparedAudio>> preparedAudio;
    QFileSystemWatcher audioSources;
    bool waitingForAudio = false;
    double progress = 0;

    void prepareAudio(qint64 at) {
        QSet<QString> nearby;
        QSet<QString> paths;
        for (const auto &clip : timeline.clips) {
            if (endOf(clip) <= at || startOf(clip) > at + 2000) continue;
            const auto asset = timeline.asset(clip);
            const auto lane = clip["track"].toString();
            if ((lane != "audio" && lane != "voice" && lane != "video") || clip["audioDetached"].toBool()
                || asset["kind"] == "image" || !asset["hasAudio"].toBool(true)) continue;
            const auto timbre = clip["audioTimbre"].toString();
            if ((timbre.isEmpty() || timbre == "original") && clip["audioEffects"].toArray().isEmpty()
                && AudioMix::gain(clip) <= 1) continue;
            const auto id = clip["id"].toString();
            const auto source = asset["path"].toString();
            nearby.insert(id);
            paths.insert(source);
            if (preparedAudio.contains(id)) continue;
            auto &preview = preparedAudio[id];
            preview = std::make_unique<PreparedAudio>();
            preview->source = source;
            const auto cancel = preview->cancel;
            preview->render = QtConcurrent::run([source, asset, clip, cancel]() -> PreparedAudio::Result {
                if (cancel->load()) return {{}, "操作已取消"};
                const auto folder = std::make_shared<QTemporaryDir>();
                if (!folder->isValid()) return {{}, "无法创建预听缓存"};
                const auto original = identity(source);
                const auto stream = asset["audioStream"].isDouble() ? asset["audioStream"].toInt()
                    : MediaEngine::probe(source)["audioStream"].toInt();
                // Decode at the source in-point, then use the same clip-relative filters as export.
                auto relative = clip;
                relative["inMs"] = 0;
                QStringList args{"-nostdin", "-v", "error", "-ss", seconds(clip["inMs"].toInteger()),
                    "-i", source, "-map", "0:a:" + QString::number(qMax(0, stream)), "-vn", "-af",
                    clipAudioFilters(relative).join(','), "-ar", "48000", "-c:a", "flac", "-compression_level", "0"};
                args += renderedOutputOptions();
                args << folder->filePath("clip.flac");
                const auto result = run("ffmpeg", args, 0, cancel);
                if (!result.error.isEmpty()) return {{}, result.error};
                if (original != identity(source)) return {{}, "原片已更新，请重新播放"};
                return {folder, {}};
            });
        }
        std::erase_if(preparedAudio, [&](const auto &entry) { return !nearby.contains(entry.first); });
        for (const auto &path : audioSources.files()) {
            if (!paths.remove(path)) audioSources.removePath(path);
        }
        if (!paths.isEmpty()) audioSources.addPaths(paths.values());
    }

    QSize size() const {
        auto available = timeline.size;
        if (limit > 0 && qMax(available.width(), available.height()) > limit)
            available.scale(limit, limit, Qt::KeepAspectRatio);
        return available;
    }
};

MediaEngine::MediaEngine(QObject *parent) : QObject(parent), d(std::make_unique<Impl>()) {
    d->timer.setTimerType(Qt::PreciseTimer);
    d->timer.setInterval(33);
    connect(&d->timer, &QTimer::timeout, this, &MediaEngine::tick);
    connect(this, &MediaEngine::frameChanged, this, [this] {
        if (!d->playing) emit pausedFramePositionChanged();
    });
    connect(this, &MediaEngine::playingChanged, this, &MediaEngine::pausedFramePositionChanged);
    connect(&d->audioSources, &QFileSystemWatcher::fileChanged, this, [this](const QString &source) {
        d->audio.clear();
        std::erase_if(d->preparedAudio, [&](const auto &entry) { return entry.second->source == source; });
        d->prepareAudio(d->position);
    });

}

MediaEngine::~MediaEngine() {
    d->preparedAudio.clear();
    d->stopDecode->store(true);
    if (d->cancel) d->cancel->store(true);
    // The render worker can still enqueue progress until its subprocess has stopped.
    if (d->encoder.isRunning()) d->encoder.waitForFinished();
    if (d->decoder.isRunning()) d->decoder.waitForFinished();
    if (d->painter.isRunning()) d->painter.waitForFinished();
}

qint64 MediaEngine::positionMs() const { return d->position; }
qint64 MediaEngine::hoverPositionMs() const { return d->hoverShown; }
qint64 MediaEngine::pausedFramePositionMs() const {
    if (d->playing || previewFrame().isNull()) return -1;
    const auto &key = d->hover.isNull() ? d->parked : d->skim;
    return key.generation == d->renderGeneration ? key.position : -1;
}
qint64 MediaEngine::durationMs() const { return d->timeline.duration; }
bool MediaEngine::playing() const { return d->playing; }
bool MediaEngine::exporting() const { return d->exporting; }
double MediaEngine::exportProgress() const { return d->progress; }
const QImage &MediaEngine::previewFrame() const { return d->hover.isNull() ? d->frame : d->hover; }
QSize MediaEngine::previewSize() const { return previewFrame().size(); }
void *MediaEngine::nativePreviewBuffer() const { return nullptr; }

void MediaEngine::setPreviewLimit(int longEdge) {
    if (d->limit == longEdge) return;
    d->limit = longEdge;
    ++d->renderGeneration;
    emit pausedFramePositionChanged();
    if (!d->playing && d->timeline.duration) decodeHover();
}

void MediaEngine::cancelTimelinePreparation() {}

void MediaEngine::setTimeline(const QJsonObject &doc, bool preservePreviewFrame, bool) {
    QJsonArray sources;
    for (const auto &entry : doc["assets"].toArray()) {
        const auto asset = entry.toObject();
        sources.append(QJsonObject{{"id", asset["id"]}, {"path", asset["path"]}, {"proxyPath", asset["proxyPath"]},
                                   {"hasAudio", asset["hasAudio"]}, {"audioStream", asset["audioStream"]}, {"kind", asset["kind"]}, {"alpha", asset["alpha"]},
                                   {"durationMs", asset["durationMs"]}});
    }
    QJsonArray mediaClips, captions;
    qint64 duration = 0;
    for (const auto &entry : doc["clips"].toArray()) {
        const auto clip = entry.toObject();
        duration = qMax(duration, endOf(clip));
        if (clip["track"] == "subtitle") captions.append(clip);
        else mediaClips.append(clip);
    }
    const QJsonObject signature{{"id", doc["id"]}, {"width", doc["width"]}, {"height", doc["height"]},
                                {"fps", doc["fps"]}, {"assets", sources}, {"duration", duration},
                                {"clips", mediaClips}, {"captions", captions}};
    if (signature == d->document) return;
    auto before = d->document, after = signature;
    before.remove("captions");
    after.remove("captions");
    if (before == after) {
        d->document = signature;
        d->timeline = Timeline(doc);
        ++d->renderGeneration;
        emit pausedFramePositionChanged();
        if (d->playing) tick();
        else decodeHover();
        return;
    }
    const bool newProject = d->document["id"] != signature["id"];
    const auto oldLength = d->timeline.duration;
    const auto oldPosition = d->position;
    const bool resume = d->playing && !newProject;
    if (d->playing) playPause();
    d->document = signature;
    ++d->renderGeneration;
    d->timeline = Timeline(doc);
    d->timer.setInterval(std::clamp(1000 / d->timeline.fps, 8, 33));
    d->position = newProject ? 0 : qMin(d->position, d->timeline.duration);
    d->pictures.clear();
    d->audio.clear();
    d->preparedAudio.clear();
    d->prepareAudio(d->position);
    if (!preservePreviewFrame || !d->timeline.duration || newProject) d->frame = {};
    if (d->hovered >= 0) {
        d->hovered = -1;
        d->hoverShown = -1;
        d->hover = {};
        emit hoverPositionChanged();
    }
    if (oldPosition != d->position) emit positionChanged();
    if (oldLength != d->timeline.duration) emit durationChanged();
    emit frameChanged();
    if (resume && d->timeline.duration) playPause();
    else decodeHover();
}

void MediaEngine::decodeHover() {
    const bool hover = d->hovered >= 0;
    const auto key = d->previewKey(hover ? d->hovered : d->position, hover);
    if (hover && !d->hover.isNull() && d->skim == key) {
        // The pointer returned to the visible frame. Do not let a detour overwrite it.
        d->pending = false;
        d->stopDecode->store(true);
        return;
    }
    if (d->decoderBusy) {
        // An identical in-flight request can change owner (hover -> paused or back).
        const bool same = d->flight == key && !d->stopDecode->load();
        d->pending = !same && d->timeline.duration > 0;
        if (same) d->flightHover = hover;
        else if (!hover || !d->flightHover || key.generation != d->flight.generation)
            d->stopDecode->store(true);
        return;
    }
    if (!d->timeline.duration) return;
    d->decoderBusy = true;
    d->flight = key;
    d->flightHover = hover;
    const auto cancel = d->stopDecode = std::make_shared<std::atomic_bool>(false);
    connect(&d->decoder, &QFutureWatcher<Impl::Decoded>::finished, this, [this, key, cancel] {
        d->decoder.disconnect(this);
        d->decoderBusy = false;
        const bool pending = std::exchange(d->pending, false);
        const bool hovering = d->hovered >= 0;
        const auto position = key.position;
        // During uninterrupted motion only, allow intermediate progress towards the pointer.
        // Leave/seek/commit cancels an unequal flight even if another hover starts immediately.
        const bool progress = d->flightHover && hovering && (d->hoverShown < 0 ||
            (d->hoverShown <= position && position <= d->hovered) ||
            (d->hoverShown >= position && position >= d->hovered));
        const bool current = d->playing || key == d->previewKey(hovering ? d->hovered : d->position, hovering);
        if (!cancel->load() && key.generation == d->renderGeneration && (current || (pending && progress))) {
            auto result = d->decoder.result();
            const auto stamp = result.complete ? key : Impl::PreviewKey{};
            if (!result.image.isNull() && hovering) {
                d->hover = std::move(result.image);
                d->skim = stamp;
                d->hoverShown = stamp.position;
                emit hoverPositionChanged();
                if (result.complete && d->hovered >= 0 && d->skim == key && !d->hover.isNull())
                    emit hoverFrameReady(position);
                emit frameChanged();
            } else if (!result.image.isNull() && (!d->playing || d->lastPlaybackFrame < position)) {
                d->frame = std::move(result.image);
                d->parked = stamp;
                if (d->playing) d->lastPlaybackFrame = position;
                emit frameChanged();
            }
        }
        if (pending && !d->decoderBusy) decodeHover();
    }, Qt::SingleShotConnection);
    d->decoder.setFuture(QtConcurrent::run([timeline = d->timeline, key, cancel] {
        Impl::Decoded result;
        result.image = decode(timeline, key.size, key.position, key.allowProxy, cancel, &result.complete);
        return result;
    }));
}

void MediaEngine::seek(qint64 position) {
    const auto next = qBound<qint64>(0, position, d->timeline.duration);
    const auto generation = d->renderGeneration;
    const auto currentSeek = [this, generation, next] {
        return generation == d->renderGeneration && d->position == next;
    };
    const bool hadHover = !d->hover.isNull();
    const bool adopt = hadHover && !d->playing && d->skim == d->previewKey(next, false);
    if (adopt) {
        d->pending = false;
        d->stopDecode->store(true);
        d->frame = d->hover;
        d->parked = d->skim;
    }
    if (d->hovered >= 0) {
        d->hovered = -1;
        d->hoverShown = -1;
        d->hover = {};
        emit hoverPositionChanged();
    }
    if (d->position != next) {
        d->position = next;
        emit positionChanged();
    }
    if (hadHover) emit frameChanged();
    if (!currentSeek()) return;
    d->prepareAudio(next);
    if (d->playing) {
        d->waitingForAudio = false;
        d->anchor = next;
        d->clock.restart();
        d->pictures.clear();
        d->audio.clear();
        ++d->renderGeneration;
        d->lastPlaybackFrame = -1;
        d->previousDecode = -1;
        tick();
    } else if (!adopt) decodeHover();
}

void MediaEngine::hoverPreview(qint64 time) {
    if (!d->timeline.duration || d->playing) return;
    time = qBound<qint64>(0, time, d->timeline.duration);
    // Ruler release can immediately restore pointer hover at the same raw time.
    // Do not replace an exact seek with the preceding quantized hover across a cut.
    if (!scrubbing() && d->hovered < 0 && time == d->position) return;
    time = qRound64(double(time * d->timeline.fps / 1000) * 1000 / d->timeline.fps);
    if (time == d->hovered) return;
    d->hovered = time;
    decodeHover();
}

void MediaEngine::clearHoverPreview() {
    if (d->hovered < 0) return;
    d->hovered = -1;
    d->hoverShown = -1;
    d->hover = {};
    emit hoverPositionChanged();
    emit frameChanged();
    if (!d->playing) decodeHover();
}

void MediaEngine::updateScrubPosition(qint64 position) {
    if (d->position != position) {
        d->position = position;
        emit positionChanged();
    }
}

void MediaEngine::commitScrubPosition(qint64 position, bool resume) {
    seek(position);
    if (resume && !playing()) playPause();
}

void MediaEngine::playPause() {
    ++d->renderGeneration;
    if (d->playing) {
        d->playing = false;
        d->timer.stop();
        d->pictures.clear();
        d->audio.clear();
        emit playingChanged();
        decodeHover();
        return;
    }
    if (!d->timeline.duration) return;
    clearHoverPreview();
    if (d->position == d->timeline.duration) seek(0);
    d->playing = true;
    d->waitingForAudio = false;
    d->anchor = d->position;
    d->clock.start();
    d->pictures.clear();
    d->previousDecode = -1;
    d->lastPlaybackFrame = -1;
    const auto generation = d->renderGeneration;
    emit playingChanged();
    if (!d->playing) return;
    if (!d->timer.isActive()) d->timer.start();
    if (generation == d->renderGeneration) tick();
}

void MediaEngine::stop() {
    if (d->playing) playPause();
    seek(0);
}

void MediaEngine::tick() {
    if (!d->playing) return;
    const auto generation = d->renderGeneration;
    const auto position = d->waitingForAudio ? d->anchor : qMin(d->timeline.duration, d->anchor + d->clock.elapsed());
    const auto currentTick = [this, generation, position] {
        return d->playing && d->renderGeneration == generation && d->position == position;
    };
    // Keep audio preparation before the readiness gate so a newly active
    // processed clip cannot advance the clock before its preview is ready.
    d->prepareAudio(position);
    for (const auto &clip : d->timeline.clips) {
        if (!active(clip, position)) continue;
        const auto it = d->preparedAudio.find(clip["id"].toString());
        if (it == d->preparedAudio.end()) continue;
        auto &render = it->second->render;
        if (!render.isFinished()) {
            if (!d->waitingForAudio) {
                d->anchor = qMax(d->position, startOf(clip));
                d->waitingForAudio = true;
                d->audio.clear();
                d->pictures.clear();
                ++d->renderGeneration;
            }
            return;
        }
        const auto error = render.result().error;
        if (!error.isEmpty()) {
            // Erase before pause: its observers may replace the timeline.
            d->preparedAudio.erase(it);
            playPause();
            if (!d->playing && d->renderGeneration == generation + 1)
                emit mediaError(QStringLiteral("无法预听片段音效：") + error);
            return;
        }
    }
    if (d->waitingForAudio) {
        d->waitingForAudio = false;
        d->clock.restart();
    }
    if (position != d->position) {
        d->position = position;
        emit positionChanged();
    }
    // Position observers can pause, seek or install a different timeline
    // synchronously. Never give work for the prior position the new generation.
    if (!currentTick()) return;
    if (position >= d->timeline.duration) { playPause(); return; }

    QHash<QString, QImage> frames;
    QSet<QString> activePictures;
    bool waiting = false;
    for (const auto &clip : d->timeline.picturesAt(position)) {
        const auto id = clip["id"].toString();
        const auto asset = d->timeline.asset(clip);
        const bool alpha = asset["alpha"].toBool();
        activePictures.insert(id);
        auto &picture = d->pictures[id];
        if (!picture) {
            if (!currentTick()) return;
            picture = std::make_unique<Impl::Picture>();
            auto *stream = picture.get();
            if (asset["kind"] == "image") {
                stream->frame = readImage(asset["path"].toString());
            } else {
                connect(&stream->sink, &QVideoSink::videoFrameChanged, &stream->player, [stream, alpha](const QVideoFrame &frame) {
                    if (!frame.isValid()) return;
                    const auto image = frame.toImage();
                    // Some Qt video backends decode ProRes without its alpha plane.
                    if (alpha && (!image.hasAlphaChannel() ||
                        (qAlpha(image.pixel(0,0)) == 255 && qAlpha(image.pixel(image.width()-1,0)) == 255))) return;
                    stream->nativeAlpha = alpha;
                    stream->frame = image;
                });
                if (alpha) {
                    connect(&stream->transparentFrame, &QFutureWatcher<QImage>::finished, &stream->player, [stream] {
                        const auto image = stream->transparentFrame.result();
                        if (!stream->nativeAlpha && !image.isNull()) stream->frame = image;
                    });
                }
                connect(&stream->player, &QMediaPlayer::mediaStatusChanged, &stream->player,
                        [this, stream, clip](auto status) {
                    if (status == QMediaPlayer::LoadedMedia && d->playing && active(clip, d->position))
                        stream->player.setPosition(sourceTime(clip, d->position));
                });
                stream->player.setSource(QUrl::fromLocalFile(imagePath(asset, d->limit > 0)));
                stream->player.setPlaybackRate(rateOf(clip));
                stream->player.setPosition(sourceTime(clip, position));
                if (!currentTick()) return;
                stream->player.play();
            }
        }
        if (!currentTick()) return;
        if (alpha && !picture->nativeAlpha && !picture->transparentFrame.isRunning()) {
            const auto path = asset["path"].toString();
            const auto time = sourceTime(clip,position);
            const auto cancel = picture->cancel;
            picture->transparentFrame.setFuture(QtConcurrent::run([path,time,cancel] {
                return readFrame(path,time,640,cancel,true);
            }));
        }
        if (picture->frame.isNull()) waiting |= !alpha;
        else frames.insert(id, picture->frame);
    }
    if (!currentTick()) return;
    std::erase_if(d->pictures, [&](const auto &entry) { return !activePictures.contains(entry.first); });
    if (!currentTick()) return;
    if (!waiting && !d->painterBusy) {
        d->painterBusy = true;
        connect(&d->painter, &QFutureWatcher<QImage>::finished, this, [this, generation, position] {
            d->painterBusy = false;
            if (!d->playing || generation != d->renderGeneration || position < d->lastPlaybackFrame) return;
            d->frame = d->painter.result();
            d->lastPlaybackFrame = position;
            emit frameChanged();
        }, Qt::SingleShotConnection);
        d->painter.setFuture(QtConcurrent::run([frames = std::move(frames), timeline = d->timeline, size = d->size(),
                                                position, captions = d->captions] {
            return compose(frames, timeline, size, position, captions.get());
        }));
    } else if (waiting && !d->decoderBusy && (d->previousDecode < 0 || position - d->previousDecode >= 220)) {
        d->previousDecode = position;
        decodeHover();
    }

    if (!currentTick()) return;
    QSet<QString> activeAudio;
    for (const auto &sound : d->timeline.clips) {
        if (!currentTick()) return;
        const auto lane = sound["track"].toString();
        if (!active(sound, position) || (lane != "video" && lane != "audio" && lane != "voice")) continue;
        if (lane == "video" && sound["audioDetached"].toBool()) continue;
        const auto source = d->timeline.asset(sound);
        if (source["kind"] == "image" || (source["hasAudio"].isBool() && !source["hasAudio"].toBool())) continue;
        const auto id = sound["id"].toString();
        activeAudio.insert(id);
        const auto preview = d->preparedAudio.find(id);
        const bool processed = preview != d->preparedAudio.end();
        auto &stream = d->audio[id];
        if (!stream) {
            stream = std::make_unique<Impl::Audio>();
            auto *player = &stream->player;
            player->setParent(this);
            const int ordinal = processed ? 0 : source["audioStream"].toInt(-1);
            const auto playbackTime = [sound, processed](qint64 at) {
                return processed ? at - startOf(sound) : sourceTime(sound, at);
            };
            connect(player, &QMediaPlayer::mediaStatusChanged, player, [this, player, sound, ordinal, playbackTime](auto status) {
                if (status != QMediaPlayer::LoadedMedia || !d->playing || !active(sound, d->position)) return;
                if (ordinal > 0) {
                    QTimer::singleShot(0, player, [this, player, sound, ordinal, playbackTime] {
                        if (!d->playing || !active(sound, d->position)) return;
                        if (ordinal < player->audioTracks().size() && player->activeAudioTrack() != ordinal)
                            player->setActiveAudioTrack(ordinal);
                        player->setPosition(playbackTime(d->position));
                    });
                } else {
                    player->setPosition(playbackTime(d->position));
                }
            });
            if (processed) stream->previewFolder = preview->second->render.result().folder;
            const auto playbackPath = processed ? stream->previewFolder->filePath("clip.flac") : source["path"].toString();
            player->setSource(QUrl::fromLocalFile(playbackPath));
            player->setPlaybackRate(processed ? 1 : rateOf(sound));
            player->setPosition(playbackTime(position));
            if (!currentTick()) return;
            player->play();
        }
        if (!currentTick()) return;
        stream->output.setVolume(processed ? 1.f : float(std::clamp(AudioMix::gain(sound) * AudioMix::duck(sound, position - startOf(sound)) * fadeMultiplier(sound, position, true), 0., 1.)));
    }
    if (currentTick())
        std::erase_if(d->audio, [&](const auto &entry) { return !activeAudio.contains(entry.first); });
}

void MediaEngine::exportProject(const QJsonObject &doc, const QString &path) {
    exportProjectImpl(doc, path, {});
}

void MediaEngine::exportProjectImpl(const QJsonObject &doc, const QString &path, ExportCompletion completion) {
    if (d->exporting) {
        const auto error = QStringLiteral("已有视频正在导出");
        if (completion)
            completion({}, error);
        else
            emit mediaError(error);
        return;
    }
    const QPointer<MediaEngine> guard(this);
    const auto complete = [guard, completion = std::move(completion)](const QString &output, const QString &error) {
        if (!guard)
            return;
        if (completion)
            completion(output, error);
        if (guard)
            emit guard->exportFinished(output, error);
    };
    const QFileInfo target(path);
    if (path.isEmpty() || target.exists() || !target.dir().exists()) {
        complete({}, "请选择有效的空闲输出文件名");
        return;
    }
    // trimFilmTail itself adds signed timeline endpoints. Reject only overflow
    // here; an otherwise valid long audio tail may still be cropped below.
    for (const auto &entry : doc["clips"].toArray()) {
        const auto clip = entry.toObject();
        const auto start = clip["startMs"].toInteger(), length = clip["durationMs"].toInteger();
        if ((length > 0 && start > LLONG_MAX - length) || (length < 0 && start < LLONG_MIN - length)) {
            complete({}, "片段时间超出范围");
            return;
        }
    }
    auto bounded = doc;
    Edit::trimFilmTail(bounded);
    const Timeline timeline(bounded);
    // Match the exact millisecond range accepted by export snapshot recovery.
    if (timeline.duration > (qint64(1) << 53) - 1) { complete({}, "时间线时长超出范围"); return; }
    const auto duration = Edit::filmEnd(bounded);
    if (duration <= 0) { complete({}, "请先添加时间线片段"); return; }
    const auto range = bounded["exportRange"].toObject();
    const auto first = qBound<qint64>(0, range["inMs"].toInteger(), duration);
    const auto last = qBound<qint64>(0, range["outMs"].toInteger(duration), duration);
    const auto cancel = std::make_shared<std::atomic_bool>(false);
    d->cancel = cancel;
    d->progress = 0;
    d->exporting = true;
    emit exportChanged();
    if (!guard)
        return;
    const auto stage = target.dir().filePath(".ant-" + uniqueName() + ".mp4");
    const auto destination = target.absoluteFilePath();
    connect(&d->encoder, &QFutureWatcher<QString>::finished, this, [this, destination, complete, cancel] {
        if (d->cancel != cancel)
            return;
        const auto error = d->encoder.result();
        d->cancel.reset();
        d->progress = error.isEmpty() ? 1 : 0;
        d->exporting = false;
        emit exportChanged();
        complete(error.isEmpty() ? destination : QString{}, error);
    }, Qt::SingleShotConnection);
    d->encoder.setFuture(QtConcurrent::run([this, timeline, doc = std::move(bounded), stage, destination, cancel, first, last] {
        QString error;
        try {
            error = encode(timeline, doc, stage, cancel, [this, cancel, first, last](qint64 at) {
                const double value = std::clamp(at / double(qMax<qint64>(1, last - first)), 0., .99);
                QMetaObject::invokeMethod(this, [this, cancel, value] {
                    if (d->cancel != cancel) return;
                    d->progress = value;
                    emit exportChanged();
                }, Qt::QueuedConnection);
            });
        } catch (const std::exception &problem) {
            error = QString::fromUtf8(problem.what());
        }
        if (cancel->load()) error = QStringLiteral("导出已取消");
        if (error.isEmpty() && !QFile::rename(stage, destination))
            error = QStringLiteral("保存导出文件失败，请检查目标位置");
        QFile::remove(stage);
        return error;
    }));
}

void MediaEngine::cancelExport() {
    if (d->cancel) d->cancel->store(true);
}

class PortablePreviewSurface : public QQuickItem {
    Q_OBJECT
    Q_PROPERTY(MediaEngine *engine READ engine WRITE setEngine NOTIFY engineChanged)
    Q_PROPERTY(bool nativeTextureActive READ nativeTextureActive CONSTANT)
public:
    explicit PortablePreviewSurface(QQuickItem *parent = nullptr) : QQuickItem(parent) { setFlag(ItemHasContents); }
    MediaEngine *engine() const { return source; }
    bool nativeTextureActive() const { return false; }
    void setEngine(MediaEngine *engine) {
        if (source == engine) return;
        if (source) disconnect(source, nullptr, this, nullptr);
        source = engine;
        if (source) connect(source, &MediaEngine::frameChanged, this, [this] { update(); });
        update();
        emit engineChanged();
    }
signals:
    void engineChanged();
protected:
    QSGNode *updatePaintNode(QSGNode *old, UpdatePaintNodeData *) override {
        auto *node = static_cast<ImageNode *>(old);
        if (!source || source->previewFrame().isNull()) { delete node; return nullptr; }
        const auto &image = source->previewFrame();
        if (!node || node->key != image.cacheKey()) {
            delete node;
            node = new ImageNode;
            auto *texture = window()->createTextureFromImage(image);
            if (!texture) { delete node; return nullptr; }
            node->setTexture(texture);
            node->setOwnsTexture(true);
            node->setFiltering(QSGTexture::Linear);
            node->key = image.cacheKey();
        }
        const QSizeF fitted = QSizeF(image.size()).scaled(boundingRect().size(), Qt::KeepAspectRatio);
        QRectF rect(QPointF{}, fitted);
        rect.moveCenter(boundingRect().center());
        node->setRect(rect);
        return node;
    }
    void geometryChange(const QRectF &next, const QRectF &old) override {
        QQuickItem::geometryChange(next, old);
        if (next.size() != old.size()) update();
    }
private:
    struct ImageNode : QSGSimpleTextureNode { qint64 key = 0; };
    QPointer<MediaEngine> source;
};

void registerMediaTypes() {
    Sticker::registerTypes();
    registerSourcePreviewTypes();
    qmlRegisterAnonymousType<MediaEngine>("Ant.Media", 1);
    qmlRegisterType<PortablePreviewSurface>("Ant.Media", 1, 0, "PreviewSurface");
}

#include "mediaengine_portable.moc"
