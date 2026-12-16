#include "mediaengine.h"
#include "derivedimage.h"
#include "manualsavedoutputmac.h"
#include "audioeffects.h"
#include "audiomix.h"
#include "stickers.h"
#include "core/diagnostics.h"
#include "core/edits.h"
#include "core/transitions.h"

#include <QGlyphRun>
#include <QPainterPath>
#include <QRawFont>

#include <QCoreApplication>
#include <QCache>
#include <QCryptographicHash>
#include <QSaveFile>
#include <QSet>
#include <QUrl>
#include <QElapsedTimer>
#include <QTemporaryDir>
#include <limits>
#include <QScopeGuard>
#include <QThread>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QJsonArray>
#include <QJsonDocument>
#include <QTextLayout>
#include <memory>
#include <QGuiApplication>
#include <QImageReader>
#include <QPainter>
#include <QPointer>
#include <QQuickItem>
#include <QQuickWindow>
#include <QSGImageNode>
#include <QSGRendererInterface>
#include <QSGTexture>
#include <QtQuick/qsgtexture_platform.h>
#include <atomic>
#include <QTimer>
#include <QUuid>
#include <QtQml/qqml.h>
#include <QtConcurrent>
#include <algorithm>
#include <cmath>
#include <vector>
#include <unistd.h>
#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <cerrno>
#include <cstring>
#include <mutex>

#import <AppKit/AppKit.h>
#import <AVFoundation/AVFoundation.h>
#import <AudioToolbox/AudioToolbox.h>
#import <CoreImage/CoreImage.h>
#import <CoreMedia/CoreMedia.h>
#import <CoreVideo/CoreVideo.h>
#import <Metal/Metal.h>
#import <QuartzCore/QuartzCore.h>

static CMTime ms(qint64 value) { return CMTimeMake(value, 1000); }
static qint64 milliseconds(CMTime value) {
    return CMTIME_IS_NUMERIC(value) ? qRound64(CMTimeGetSeconds(value) * 1000.0) : 0;
}
static AVAssetTrack *preferredAudio(AVAsset *asset, int *index = nullptr) {
    NSArray<AVAssetTrack *> *tracks = [asset tracksWithMediaType:AVMediaTypeAudio];
    if (index) *index = tracks.count ? 0 : -1;
    const auto subtype = [](AVAssetTrack *track) {
        CMFormatDescriptionRef format = (__bridge CMFormatDescriptionRef)track.formatDescriptions.firstObject;
        return format ? CMFormatDescriptionGetMediaSubType(format) : FourCharCode(0);
    };
    constexpr FourCharCode spatialAudio = 0x61706163; // Apple Positional Audio, 'apac'.
    constexpr FourCharCode aac = 0x6d703461; // 'mp4a'.
    if (tracks.count > 1 && subtype(tracks.firstObject) == spatialAudio) {
        for (NSUInteger i = 1; i < tracks.count; ++i) {
            if (subtype(tracks[i]) == aac) {
                if (index) *index = int(i);
                return tracks[i];
            }
        }
    }
    return tracks.firstObject;
}
static NSURL *fileURL(const QString &path) { return [NSURL fileURLWithPath:path.toNSString()]; }
static QString errorText(NSError *error) {
    return error ? QString::fromNSString(error.localizedDescription) : QString();
}

static CIImage *stickerImage(const QJsonObject &clip, QSize canvas, qint64 time) {
    const QRect crop = Sticker::bounds(clip, canvas);
    if (crop.isEmpty())
        return nil;
    QImage overlay(crop.size(), QImage::Format_ARGB32_Premultiplied);
    if (overlay.isNull())
        return nil;
    overlay.fill(Qt::transparent);
    QPainter painter(&overlay);
    painter.translate(-crop.topLeft());
    Sticker::paint(painter, clip, canvas, time);
    painter.end();
    CGImageRef image = overlay.toCGImage();
    if (!image)
        return nil;
    CIImage *layer = [[CIImage imageWithCGImage:image]
        imageByApplyingTransform:CGAffineTransformMakeTranslation(crop.x(),
                                                                   canvas.height() - crop.y() - crop.height())];
    CGImageRelease(image);
    return layer;
}

@interface AntStickerLayer : NSObject {
@public
    QJsonObject clip;
    QSize settledSize;
}
@property(nonatomic, strong) CIImage *still;
@property(nonatomic) BOOL animated;
@end
@implementation AntStickerLayer
// Cache only the settled frame of one-shot entrances. Keep the exact render
// dimensions so scrubbing or changing preview scale never resamples text.
- (CIImage *)animatedImageAt:(qint64)time canvas:(QSize)size {
    const auto elapsed = time - clip.value("startMs").toInteger();
    if (clip["stickerExit"].toBool() || clip.value("stickerMotion").toInt()<2 ||
        elapsed + clip.value("inMs").toInteger() < clip.value("stickerMotionMs").toInt(600))
        return stickerImage(clip,size,time);
    if (elapsed < 0 || elapsed >= clip.value("durationMs").toInteger()) return nil;
    @synchronized(self) {
        if (!self.still || size!=settledSize) {
            self.still=stickerImage(clip,size,time);
            settledSize=size;
        }
        return self.still;
    }
}
@end

// All instruction data is immutable by the time AVFoundation hands it to the compositor.
@interface AntPictureLayer : NSObject
@property(nonatomic) CGSize projectSize;
@property(nonatomic) double clipStart, clipEnd, fadeIn, fadeOut;
@property(nonatomic, strong) NSDictionary *controls;
@property(nonatomic) double temperature, tint, sharpness, vignette, opacity, scaleX, scaleY, x, y, angle;
@property(nonatomic, strong) NSDictionary *curve;
@property(nonatomic) CMPersistentTrackID picture;
@property(nonatomic) CGAffineTransform orientation;
@property(nonatomic, strong) CIImage *still;
@end
@implementation AntPictureLayer
@end

@interface AntFrameInstruction : NSObject <AVVideoCompositionInstruction> {
@public
    Transition::Cut cut;
}
@property(nonatomic) CMTimeRange timeRange;
@property(nonatomic) CGSize projectSize;
@property(nonatomic, copy) NSArray<AntPictureLayer *> *pictures;
@property(nonatomic, copy) NSArray<AntStickerLayer *> *stickers;
@property(nonatomic) BOOL animatedStickers;
@property(nonatomic, strong) CIImage *caption;
@property(nonatomic, strong) NSArray<NSValue *> *requiredSourceTrackIDs;
@end
@implementation AntFrameInstruction
- (BOOL)enablePostProcessing {
    return NO;
}
- (BOOL)containsTweening {
    if (self.animatedStickers || self.pictures.count == 0 || cut.kind != Transition::Kind::None) return YES;
    for (AntPictureLayer *layer in self.pictures)
        if (layer.picture == kCMPersistentTrackID_Invalid || layer.fadeIn > 0 || layer.fadeOut > 0) return YES;
    return NO;
}
- (CMPersistentTrackID)passthroughTrackID {
    return kCMPersistentTrackID_Invalid;
}
@end

@interface AntVideoCompositor : NSObject <AVVideoCompositing>
@end
@implementation AntVideoCompositor {
    CIContext *_context;
    CGColorSpaceRef _renderSpace;
}
- (instancetype)init {
    self = [super init];
    if (self) {
        _context = [CIContext contextWithOptions:@{kCIContextCacheIntermediates : @NO}];
        _renderSpace = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    }
    return self;
}
- (void)dealloc {
    if (_renderSpace)
        CGColorSpaceRelease(_renderSpace);
}
- (NSDictionary *)sourcePixelBufferAttributes {
    return @{
        (id)kCVPixelBufferPixelFormatTypeKey : @[
            @(kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange),
            @(kCVPixelFormatType_420YpCbCr8BiPlanarFullRange), @(kCVPixelFormatType_32BGRA)
        ]
    };
}
- (NSDictionary *)requiredPixelBufferAttributesForRenderContext {
    return @{
        (id)kCVPixelBufferPixelFormatTypeKey : @(kCVPixelFormatType_32BGRA),
        (id)kCVPixelBufferIOSurfacePropertiesKey : @{}
    };
}
- (void)renderContextChanged:(AVVideoCompositionRenderContext *)newRenderContext {
    (void)newRenderContext;
}
- (void)startVideoCompositionRequest:(AVAsynchronousVideoCompositionRequest *)request {
    @autoreleasepool {
        AntFrameInstruction *instruction = (AntFrameInstruction *)request.videoCompositionInstruction;
        CVPixelBufferRef output = [request.renderContext newPixelBuffer];
        if (!output) {
            [request finishWithError:[NSError errorWithDomain:@"AntMedia"
                                                         code:1
                                                     userInfo:@{
                                                         NSLocalizedDescriptionKey : @"无法分配视频画面缓冲区"
                                                     }]];
            return;
        }
        CGRect canvas = CGRectMake(0, 0, CVPixelBufferGetWidth(output), CVPixelBufferGetHeight(output));
        CIImage *result = [[CIImage imageWithColor:CIColor.blackColor] imageByCroppingToRect:canvas];
        for (AntPictureLayer *layer in instruction.pictures) {
            CIImage *picture = layer.still;
            if (layer.picture != kCMPersistentTrackID_Invalid) {
                CVPixelBufferRef pixels = [request sourceFrameByTrackID:layer.picture];
                if (pixels) {
                    picture = [CIImage imageWithCVPixelBuffer:pixels];
                    // AV track matrices use downward Y. Core Image uses upward Y.
                    CGAffineTransform t = layer.orientation;
                    t.b = -t.b;
                    t.c = -t.c;
                    t.tx = 0;
                    t.ty = 0;
                    picture = [picture imageByApplyingTransform:t];
                }
            }
            if (picture && !CGRectIsEmpty(picture.extent)) {
                if (layer.controls)
                    picture = [picture imageByApplyingFilter:@"CIColorControls"
                                         withInputParameters:layer.controls];
                double warmth = layer.temperature;
                if (warmth != 0)
                    picture = [picture imageByApplyingFilter:@"CIColorMatrix"
                                         withInputParameters:@{
                                             @"inputRVector" : [CIVector vectorWithX:1 + warmth Y:0 Z:0 W:0],
                                             @"inputBVector" : [CIVector vectorWithX:0 Y:0 Z:1 - warmth W:0],
                                             @"inputBiasVector" : [CIVector vectorWithX:warmth * 0.014
                                                                                      Y:0
                                                                                      Z:-warmth * 0.014
                                                                                      W:0]
                                         }];
                if (layer.tint) {
                    double t = layer.tint;
                    picture = [picture imageByApplyingFilter:@"CIColorMatrix"
                                         withInputParameters:@{
                                             @"inputGVector" : [CIVector vectorWithX:0 Y:1 - t * .20 Z:0 W:0],
                                             @"inputBiasVector" : [CIVector vectorWithX:t * .018
                                                                                      Y:0
                                                                                      Z:t * .018
                                                                                      W:0]
                                         }];
                }
                if (layer.curve)
                    picture = [picture imageByApplyingFilter:@"CIToneCurve"
                                         withInputParameters:layer.curve];
                if (layer.sharpness)
                    picture = [picture imageByApplyingFilter:@"CISharpenLuminance"
                                         withInputParameters:@{@"inputSharpness" : @(layer.sharpness)}];
                if (layer.vignette)
                    picture = [picture imageByApplyingFilter:@"CIVignette"
                                         withInputParameters:@{
                                             @"inputIntensity" : @(layer.vignette * 2),
                                             @"inputRadius" : @1
                                         }];
                double opacity = 1;
                double now = CMTimeGetSeconds(request.compositionTime) * 1000;
                if (layer.fadeIn > 0)
                    opacity = std::min(opacity, (now - layer.clipStart) / layer.fadeIn);
                if (layer.fadeOut > 0)
                    opacity = std::min(opacity, (layer.clipEnd - now) / layer.fadeOut);
                opacity *= layer.opacity;
                if (opacity < 1) {
                    double gain = std::clamp(opacity, 0.0, 1.0);
                    picture = [picture imageByApplyingFilter:@"CIColorMatrix"
                                         withInputParameters:@{
                                             @"inputRVector" : [CIVector vectorWithX:gain Y:0 Z:0 W:0],
                                             @"inputGVector" : [CIVector vectorWithX:0 Y:gain Z:0 W:0],
                                             @"inputBVector" : [CIVector vectorWithX:0 Y:0 Z:gain W:0],
                                             @"inputAVector" : [CIVector vectorWithX:0 Y:0 Z:0 W:gain]
                                         }];
                }
                CGRect rect = picture.extent;
                CGFloat scale = MIN(canvas.size.width / rect.size.width, canvas.size.height / rect.size.height);
                CGAffineTransform fit = CGAffineTransformMake(
                    scale, 0, 0, scale, (canvas.size.width - rect.size.width * scale) / 2 - rect.origin.x * scale,
                    (canvas.size.height - rect.size.height * scale) / 2 - rect.origin.y * scale);
                CIImage *fitted = [picture imageByApplyingTransform:fit];
                CGAffineTransform transform = CGAffineTransformMakeTranslation(
                    CGRectGetMidX(canvas) + layer.x * canvas.size.width / layer.projectSize.width,
                    CGRectGetMidY(canvas) - layer.y * canvas.size.height / layer.projectSize.height);
                transform = CGAffineTransformRotate(transform, -layer.angle * M_PI / 180.0);
                transform = CGAffineTransformScale(transform, layer.scaleX, layer.scaleY);
                transform = CGAffineTransformTranslate(transform, -CGRectGetMidX(canvas), -CGRectGetMidY(canvas));
                result = [[fitted imageByApplyingTransform:transform] imageByCompositingOverImage:result];
            }
        }
        if (instruction->cut.kind != Transition::Kind::None) {
            const auto effect = Transition::frame(instruction->cut, CMTimeGetSeconds(request.compositionTime) * 1000);
            if (effect.zoom != 1) {
                const auto transform = CGAffineTransformMake(
                    effect.zoom, 0, 0, effect.zoom,
                    (1 - effect.zoom) * CGRectGetMidX(canvas) + effect.x * canvas.size.width,
                    (1 - effect.zoom) * CGRectGetMidY(canvas) - effect.y * canvas.size.height);
                result = [[result imageByApplyingTransform:transform] imageByCroppingToRect:canvas];
            }
            if (effect.matte > 0) {
                const double color = effect.white ? 1 : 0;
                CIColor *matte = [CIColor colorWithRed:color green:color blue:color alpha:effect.matte];
                result = [[[CIImage imageWithColor:matte] imageByCroppingToRect:canvas] imageByCompositingOverImage:result];
            }
        }
        if (instruction.stickers.count) {
            const QSize size(int(canvas.size.width), int(canvas.size.height));
            const qint64 time = CMTimeConvertScale(request.compositionTime, 1000,
                                                  kCMTimeRoundingMethod_RoundTowardNegativeInfinity).value;
            const auto previewScale = CGAffineTransformMakeScale(canvas.size.width / instruction.projectSize.width,
                                                                  canvas.size.height / instruction.projectSize.height);
            for (AntStickerLayer *sticker in instruction.stickers) {
                CIImage *layer = sticker.animated ? [sticker animatedImageAt:time canvas:size]
                                                  : [sticker.still imageByApplyingTransform:previewScale];
                if (layer)
                    result = [layer imageByCompositingOverImage:result];
            }
        }
        if (instruction.caption) {
            auto scaled = [instruction.caption
                imageByApplyingTransform:CGAffineTransformMakeScale(
                                             canvas.size.width / instruction.projectSize.width,
                                             canvas.size.height / instruction.projectSize.height)];
            result = [scaled imageByCompositingOverImage:result];
        }
        [_context render:result toCVPixelBuffer:output bounds:canvas colorSpace:_renderSpace];
        [request finishWithComposedVideoFrame:output];
        CVPixelBufferRelease(output);
    }
}
@end

namespace {
struct Segment {
    qint64 start, end;
    CMPersistentTrackID track;
    CGAffineTransform orientation;
    CIImage *still;
    QString text;
    QJsonObject look, clip;
    qint64 fadeIn = 0, fadeOut = 0;
    AntStickerLayer *sticker = nil;
};

struct Timeline {
    AVMutableComposition *composition = nil;
    AVMutableVideoComposition *video = nil;
    AVMutableAudioMix *audio = nil;
    qint64 duration = 0;
    QString error;
};

struct CaptionPanel {
    QImage image;
    QRect rect;
};

QJsonObject captionAppearance(const QJsonObject &clip) {
    QJsonObject caption{{"text", clip["text"]}};
    for (const auto key : Edit::captionAppearanceKeys) caption.insert(key, clip.value(key));
    return caption;
}

CaptionPanel rasterCaptionPanel(const QJsonArray &captions, int width, int height) {
    struct Row {
        std::shared_ptr<QTextLayout> layout;
        QColor color;
        QColor backplate;
        QPen outline;
        int group, padding;
        QRect ink;
        QRectF glyphs;
        QJsonValue anchorX, anchorY;
        QPointF offset;
    };
    const QRect safe(width / 12, height / 12, width * 5 / 6, height * 5 / 6);
    std::vector<Row> rows;
    int heights[3]{};
    for (const auto caption : captions) {
        const auto values = caption.toObject();
        const QString text = values.value("text").toString();
        if (text.isEmpty())
            continue;
        QFont font = QGuiApplication::font();
        const int inherited = std::max(14, qRound(std::min(width, height) * .048));
        const int shortEdge = std::min(width, height);
        const auto sizeRatio = values["fontSizeRatio"];
        const int fontSize = sizeRatio.isDouble() ? qRound(sizeRatio.toDouble() * shortEdge)
                                                  : values.value("fontSize").toInt(inherited);
        font.setPixelSize(std::clamp(fontSize, 8, 512));
        font.setWeight(values.value("bold").toBool(true) ? QFont::DemiBold : QFont::Normal);
        const QString family = values.value("fontFamily").toString();
        if (!family.isEmpty() && family != "system") font.setFamily(family);
        font.setItalic(values.value("italic").toBool());
        font.setUnderline(values.value("underline").toBool());
        if (values.contains("letterSpacing"))
            font.setLetterSpacing(QFont::AbsoluteSpacing, values["letterSpacing"].toDouble());
        const QString anchor = values.value("verticalAlign").toString();
        const int group = anchor == "top" ? 0 : anchor == "center" ? 1 : 2;
        const auto outlineRatio = values["outlineWidthRatio"];
        const qreal stroke = outlineRatio.isDouble() ? outlineRatio.toDouble() * shortEdge
                                                      : values["outlineWidth"].toDouble(3);
        const qreal outlineWidth = values["outlineEnabled"].toBool() ? std::clamp(stroke, 0.5, 24.0) : 0;
        const QString join = values["outlineJoin"].toString();
        const qreal padding = join == "miter" ? outlineWidth * 2 : outlineWidth;
        const int pad = std::max({3, font.pixelSize() / 5, int(std::ceil(padding)) + 1});
        const QString align = values["horizontalAlign"].toString();
        const int gap = values["lineSpacing"].toInt();
        QString paragraph = text;
        paragraph.replace(QChar(u'\n'), QChar(QChar::LineSeparator));
        auto layout = std::make_shared<QTextLayout>(paragraph, font);
        QTextOption wrapping;
        wrapping.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
        layout->setTextOption(wrapping);
        layout->beginLayout();
        qreal y = 0;
        QRectF ink;
        while (true) {
            auto line = layout->createLine();
            if (!line.isValid()) break;
            line.setLineWidth(safe.width());
            const qreal w = line.naturalTextWidth();
            const qreal spare = safe.width() - w;
            const qreal x = safe.x() + (align == "left" ? 0 : align == "right" ? spare : spare / 2);
            line.setPosition(QPointF(x, y));
            ink = ink.united(QRectF(x, y, std::max<qreal>(1, w), line.height()));
            y += line.height() + gap;
        }
        layout->endLayout();
        const QRect bounds = ink.toAlignedRect();
        const auto anchorX = values["captionX"], anchorY = values["captionY"];
        if (!anchorY.isDouble()) heights[group] += bounds.height();
        QRectF glyphBounds;
        if (anchorX.isDouble() || anchorY.isDouble()) {
            for (const auto &run : layout->glyphRuns()) {
                const auto font = run.rawFont();
                const auto glyphs = run.glyphIndexes();
                const auto positions = run.positions();
                for (qsizetype i = 0; i < std::min(glyphs.size(), positions.size()); ++i)
                    glyphBounds = glyphBounds.united(font.boundingRect(glyphs[i]).translated(positions[i]));
            }
        }
        QColor backplate(values["backplateColor"].toString("#000000"));
        backplate.setAlphaF(values["backplate"].toBool(true)
            ? std::clamp(values["backplateOpacity"].toDouble(160.0 / 255), 0.0, 1.0) : 0);
        QPen outline(Qt::NoPen);
        if (outlineWidth > 0) {
            outline = QPen(QColor(values["outlineColor"].toString("#000000")), outlineWidth * 2);
            outline.setJoinStyle(join == "miter" ? Qt::MiterJoin : join == "bevel" ? Qt::BevelJoin : Qt::RoundJoin);
            outline.setMiterLimit(1);
        }
        rows.push_back({layout, QColor(values["color"].toString("#ffffff")), backplate, outline, group, pad,
                        bounds, glyphBounds.isEmpty() ? ink : glyphBounds, anchorX, anchorY, {}});
    }
    int top[] = {safe.top(), safe.top() + (safe.height() - heights[1]) / 2,
                 safe.top() + safe.height() - heights[2]};
    QRect panel;
    for (auto &row : rows) {
        const auto inset = [](double preferred, double start, double end, int canvas) {
            return start - end + canvas >= 0 ? std::clamp(preferred, -start, canvas - end) : preferred;
        };
        if (row.anchorX.isDouble())
            row.offset.setX(inset(row.anchorX.toDouble() * width - row.glyphs.center().x(),
                                  row.glyphs.left(), row.glyphs.right(), width));
        if (row.anchorY.isDouble())
            row.offset.setY(inset(row.anchorY.toDouble() * height - row.glyphs.center().y(),
                                  row.glyphs.top(), row.glyphs.bottom(), height));
        else {
            row.offset.setY(top[row.group] - row.ink.top());
            top[row.group] += row.ink.height();
        }
        row.ink = QRectF(row.ink).translated(row.offset).toAlignedRect();
        const auto p = row.padding;
        panel = panel.united(row.ink.adjusted(-p, -p, p, p));
    }
    panel = panel.intersected(QRect(0, 0, width, height));
    if (panel.isEmpty())
        return {};
    QImage overlay(panel.size(), QImage::Format_ARGB32_Premultiplied);
    overlay.fill(Qt::transparent);
    QPainter painter(&overlay);
    painter.setRenderHint(QPainter::TextAntialiasing);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.translate(-panel.topLeft());
    // Paint backgrounds first, so overlapping subtitles cannot cover earlier glyphs.
    painter.setPen(Qt::NoPen);
    for (const auto &row : rows) {
        if (row.backplate.alpha() > 0) {
            painter.setBrush(row.backplate);
            const int pad = row.padding;
            painter.drawRoundedRect(row.ink.adjusted(-pad, -pad, pad, pad), pad, pad);
        }
    }
    painter.setBrush(Qt::NoBrush);
    for (const auto &row : rows) {
        if (row.outline.style() != Qt::NoPen) {
            QPainterPath strokes;
            for (const auto &run : row.layout->glyphRuns()) {
                const auto font = run.rawFont();
                const auto glyphs = run.glyphIndexes();
                const auto positions = run.positions();
                for (qsizetype i = 0; i < std::min(glyphs.size(), positions.size()); ++i) {
                    auto path = font.pathForGlyph(glyphs[i]);
                    path.translate(positions[i] + row.offset);
                    strokes.addPath(path);
                }
            }
            painter.setPen(row.outline);
            painter.drawPath(strokes);
        }
        painter.setPen(row.color);
        row.layout->draw(&painter, row.offset);
    }
    painter.end();
    return {overlay, panel};
}

CIImage *captionImage(const QJsonArray &captions, int width, int height) {
    const auto [overlay, panel] = rasterCaptionPanel(captions, width, height);
    if (overlay.isNull()) return nil;
    CGImageRef image = overlay.toCGImage();
    CIImage *result = [[CIImage imageWithCGImage:image]
        imageByApplyingTransform:CGAffineTransformMakeTranslation(panel.x(),
                                                                  height - panel.y() - panel.height())];
    CGImageRelease(image);
    return result;
}

class PreviewCaptions {
  public:
    bool setClips(QList<QJsonObject> updated, QSize project) {
        std::stable_sort(updated.begin(), updated.end(), [](const auto &a, const auto &b) {
            return a["videoLaneOrder"].toInt() < b["videoLaneOrder"].toInt();
        });
        if (clips == updated && canvas == project) return false;
        if (canvas != project) {
            canvas = project;
            cache.clear();
            active = {};
            panel = {};
        }
        clips = std::move(updated);
        until = 0;
        return true;
    }

    void select(qint64 position) {
        if (position >= from && position < until) return;
        QJsonArray visible;
        from = 0;
        until = LLONG_MAX;
        for (const auto &clip : clips) {
            const auto start = clip["startMs"].toInteger();
            const auto end = start + clip["durationMs"].toInteger();
            if (position < start) until = qMin(until, start);
            else if (position >= end) from = qMax(from, end);
            else {
                from = qMax(from, start);
                until = qMin(until, end);
                visible.append(captionAppearance(clip));
            }
        }
        if (visible == active) return;
        active = visible;
        if (active.isEmpty()) {
            panel = {};
            return;
        }
        const auto key = QJsonDocument(active).toJson(QJsonDocument::Compact);
        if (const auto *found = cache.object(key)) {
            panel = *found;
            return;
        }
        panel = rasterCaptionPanel(active, canvas.width(), canvas.height());
        if (!panel.image.isNull())
            cache.insert(key, new CaptionPanel(panel), qMax<qsizetype>(1, panel.image.sizeInBytes() / 1024));
    }

    CaptionPanel panel;
    QSize canvas;

  private:
    QList<QJsonObject> clips;
    QJsonArray active;
    qint64 from = 0, until = 0;
    QCache<QByteArray, CaptionPanel> cache{12288}; // KiB of cropped caption panels.
};

// AVURLAsset can reopen its URL long after the writer finishes. Keep one private
// directory for the lifetime of the cached asset. QTemporaryDir's recursive
// auto-removal cannot distinguish a replaced directory or unexpected siblings.
class ClockScratch {
    QByteArray rootPath;
    const QByteArray name = "antcut-clock-" + QUuid::createUuid().toByteArray(QUuid::WithoutBraces);
    const QByteArray movie = "ant-clock-" + QUuid::createUuid().toByteArray(QUuid::WithoutBraces) + ".mp4";
    int root = -1, directory = -1, output = -1;
    bool abandoned = false;

    static bool matches(int fd, int parent, const QByteArray &leaf, mode_t type) {
        struct stat held{}, named{};
        if (fd < 0 || ::fstat(fd, &held) || !held.st_ino || (held.st_mode & S_IFMT) != type ||
            ::fstatat(parent, leaf.constData(), &named, AT_SYMLINK_NOFOLLOW) ||
            held.st_dev != named.st_dev || held.st_ino != named.st_ino)
            return false;
        if (parent == AT_FDCWD)
            return (held.st_uid == 0 || held.st_uid == ::geteuid()) &&
                   (!(held.st_mode & 0022) || (held.st_mode & S_ISVTX));
        return held.st_uid == ::geteuid() &&
               (type == S_IFDIR ? (held.st_mode & 0777) == 0700 : held.st_nlink == 1);
    }
    bool currentDirectory() const {
        return matches(root, AT_FDCWD, rootPath, S_IFDIR) && matches(directory, root, name, S_IFDIR);
    }

  public:
    ClockScratch() = default;
    ClockScratch(const ClockScratch &) = delete;
    ClockScratch &operator=(const ClockScratch &) = delete;
    void abandon() { abandoned = true; }
    ~ClockScratch() {
        // Never enumerate or follow a replacement. Unknown entries prevent rmdir.
        if (!abandoned && current()) ::unlinkat(directory, movie.constData(), 0);
        if (!abandoned && currentDirectory()) ::unlinkat(root, name.constData(), AT_REMOVEDIR);
        for (int fd : {output, directory, root})
            if (fd >= 0) ::close(fd);
    }
    NSURL *create() {
        QString base = QDir::tempPath();
        if (!base.startsWith('/')) return nil;
        // Only the standard macOS aliases are allowed before the no-follow open.
        if (base == "/tmp" || base.startsWith("/tmp/") || base == "/var" || base.startsWith("/var/")) {
            const auto canonical = QFileInfo(base).canonicalFilePath();
            if (canonical != "/private" + base) return nil;
            base = canonical;
        }
        rootPath = QFile::encodeName(base);
        constexpr int flags = O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW_ANY;
        root = ::open(rootPath.constData(), flags);
        if (!matches(root, AT_FDCWD, rootPath, S_IFDIR) || ::mkdirat(root, name.constData(), 0700)) return nil;
        directory = ::openat(root, name.constData(), flags);
        struct stat entry{};
        if (!currentDirectory() || !::fstatat(directory, movie.constData(), &entry, AT_SYMLINK_NOFOLLOW) ||
            errno != ENOENT) return nil;
        return fileURL(QDir(base).filePath(QString::fromLatin1(name + "/" + movie)));
    }
    bool current() const {
        return currentDirectory() && matches(output, directory, movie, S_IFREG);
    }
    bool pinOutput(bool starting) {
        // Some writers materialize the URL only after startWriting. Once
        // observed, the same open inode must survive through completion.
        if (!currentDirectory()) return false;
        if (output < 0) {
            const int fd = ::openat(directory, movie.constData(), O_RDONLY | O_NONBLOCK | O_CLOEXEC | O_NOFOLLOW);
            if (fd < 0) return starting && errno == ENOENT;
            if (!matches(fd, directory, movie, S_IFREG)) {
                ::close(fd);
                return false;
            }
            output = fd;
        }
        return current();
    }
};

// A one-frame native H.264 clock keeps AVFoundation rendering gaps, stills and audio-only projects.
AVAsset *clockAsset(QString &error) {
    static std::mutex mutex;
    const std::lock_guard lock(mutex);
    // Static destruction also runs for hosts that never enter the Qt event loop.
    static std::unique_ptr<ClockScratch> backing;
    static AVAsset *clock = nil;
    if (clock) {
        if (backing->current()) return clock;
        backing->abandon();
        clock = nil;
        backing.reset();
        Diagnostics::record("media.clock_invalidated", {{"reason", "clock_storage_changed"}}, Diagnostics::Level::Warning);
    }
    const auto unavailable = [&](const QString &reason) -> AVAsset * {
        error = QStringLiteral("无法准备视频时间基准");
        Diagnostics::record("media.clock_failed", {{"reason", reason}}, Diagnostics::Level::Warning);
        return nil;
    };
    auto scratch = std::make_unique<ClockScratch>();
    NSURL *url = scratch->create();
    if (!url) return unavailable("clock_directory_unavailable");
    NSError *failure = nil;
    AVAssetWriter *writer = [[AVAssetWriter alloc] initWithURL:url fileType:AVFileTypeMPEG4 error:&failure];
    AVAssetWriterInput *input = [AVAssetWriterInput assetWriterInputWithMediaType:AVMediaTypeVideo
                                                                   outputSettings:@{
                                                                       AVVideoCodecKey : AVVideoCodecTypeH264,
                                                                       AVVideoWidthKey : @16,
                                                                       AVVideoHeightKey : @16
                                                                   }];
    AVAssetWriterInputPixelBufferAdaptor *adaptor =
        [AVAssetWriterInputPixelBufferAdaptor assetWriterInputPixelBufferAdaptorWithAssetWriterInput:input
                                                                         sourcePixelBufferAttributes:nil];
    if (!writer || ![writer canAddInput:input]) {
        error = failure ? errorText(failure) : QStringLiteral("无法初始化视频时间基准");
        return nil;
    }
    [writer addInput:input];
    if (![writer startWriting]) {
        error = errorText(writer.error);
        return nil;
    }
    if (!scratch->pinOutput(true)) return unavailable("clock_output_unavailable");
    [writer startSessionAtSourceTime:kCMTimeZero];
    CVPixelBufferRef pixels = nullptr;
    CVReturn status = CVPixelBufferCreate(nullptr, 16, 16, kCVPixelFormatType_32BGRA, nullptr, &pixels);
    if (status != kCVReturnSuccess) {
        error = QStringLiteral("无法创建视频时间基准画面");
        if (scratch->current()) [writer cancelWriting];
        return nil;
    }
    CVPixelBufferLockBaseAddress(pixels, 0);
    memset(CVPixelBufferGetBaseAddress(pixels), 0, CVPixelBufferGetDataSize(pixels));
    CVPixelBufferUnlockBaseAddress(pixels, 0);
    BOOL ok = [adaptor appendPixelBuffer:pixels withPresentationTime:kCMTimeZero];
    CVPixelBufferRelease(pixels);
    [input markAsFinished];
    [writer endSessionAtSourceTime:CMTimeMake(1, 1)];
    dispatch_semaphore_t done = dispatch_semaphore_create(0);
    [writer finishWritingWithCompletionHandler:^{
      dispatch_semaphore_signal(done);
    }];
    dispatch_semaphore_wait(done, DISPATCH_TIME_FOREVER);
    if (!ok || writer.status != AVAssetWriterStatusCompleted) {
        error = errorText(writer.error);
        return nil;
    }
    if (!scratch->pinOutput(false)) return unavailable("clock_output_changed");
    AVAsset *asset = [AVURLAsset URLAssetWithURL:url options:nil];
    if (!asset) return unavailable("clock_asset_unavailable");
    clock = asset;
    backing = std::move(scratch);
    Diagnostics::record("media.clock_ready");
    return clock;
}

QString mediaIdentity(const QFileInfo &source) {
    QByteArray identity = source.canonicalFilePath().toUtf8() + '\0' + QByteArray::number(source.size()) +
                          '\0' + QByteArray::number(source.lastModified().toMSecsSinceEpoch());
    return QString::fromLatin1(QCryptographicHash::hash(identity, QCryptographicHash::Sha256).toHex());
}
bool matchingProxy(AVAssetTrack *source, AVAssetTrack *proxy) {
    if (!source || !proxy)
        return false;
    auto a = source.preferredTransform, b = proxy.preferredTransform;
    if (std::abs(a.a - b.a) > .001 || std::abs(a.b - b.b) > .001 || std::abs(a.c - b.c) > .001 ||
        std::abs(a.d - b.d) > .001)
        return false;
    double original = source.naturalSize.width / std::max(1.0, source.naturalSize.height);
    double scaled = proxy.naturalSize.width / std::max(1.0, proxy.naturalSize.height);
    return std::abs(original - scaled) < .02 * original &&
           std::abs(milliseconds(source.timeRange.start) - milliseconds(proxy.timeRange.start)) <= 2 &&
           std::abs(milliseconds(source.timeRange.duration) - milliseconds(proxy.timeRange.duration)) <= 2;
}
Timeline build(const QJsonObject &doc, bool preview = false, bool embedCaptions = true,
               NSCache<NSString *, AVURLAsset *> *previewSources = nil, const std::atomic_bool *cancel = nullptr) {
    Timeline timeline;
    const int width = std::clamp(doc["width"].toInt(1920), 2, 8192) & ~1;
    const int height = std::clamp(doc["height"].toInt(1080), 2, 8192) & ~1;
    const int fps = std::clamp(doc["fps"].toInt(30), 1, 120);
    const auto cuts = Transition::cuts(doc);
    const auto clips = Transition::renderClips(doc, cuts);
    QHash<QString, QJsonObject> assets;
    for (const auto entry : doc["assets"].toArray()) {
        const QJsonObject asset = entry.toObject();
        assets.insert(asset["id"].toString(), asset);
    }
    for (const auto entry : clips) {
        const auto c = entry.toObject();
        timeline.duration =
            std::max(timeline.duration, c["startMs"].toInteger() + c["durationMs"].toInteger());
    }
    if (timeline.duration <= 0)
        return timeline;
    timeline.composition = [AVMutableComposition composition];
    AVMutableCompositionTrack *clockTrack = nil;
    auto ensureClock = [&] {
        if (clockTrack)
            return true;
        AVAsset *clock = clockAsset(timeline.error);
        if (!clock)
            return false;
        AVAssetTrack *clockSource = [clock tracksWithMediaType:AVMediaTypeVideo].firstObject;
        clockTrack = [timeline.composition addMutableTrackWithMediaType:AVMediaTypeVideo
                                                       preferredTrackID:kCMPersistentTrackID_Invalid];
        NSError *failure = nil;
        if (!clockSource || ![clockTrack insertTimeRange:clockSource.timeRange
                                                 ofTrack:clockSource
                                                  atTime:kCMTimeZero
                                                   error:&failure]) {
            timeline.error = failure ? errorText(failure) : QStringLiteral("无法建立视频时间基准");
            return false;
        }
        [clockTrack scaleTimeRange:CMTimeRangeMake(kCMTimeZero, clockSource.timeRange.duration)
                        toDuration:ms(timeline.duration)];
        return true;
    };
    NSMutableArray<AVMutableAudioMixInputParameters *> *mix = [NSMutableArray array];
    std::vector<Segment> segments;
    std::vector<qint64> boundaries{0, timeline.duration};
    for (const auto &cut : cuts) {
        if (cut.kind == Transition::Kind::None || cut.kind == Transition::Kind::Dissolve) continue;
        boundaries.insert(boundaries.end(), {cut.at - cut.before(), cut.at, cut.at + cut.after()});
    }
    NSMutableDictionary<NSString *, AVURLAsset *> *sources = [NSMutableDictionary dictionary];
    auto openSource = [&](const QString &path) -> AVURLAsset * {
        NSString *key = path.toNSString();
        if (auto source = sources[key]) return source;
        NSString *identity = previewSources ? mediaIdentity(QFileInfo(path)).toNSString() : nil;
        AVURLAsset *source = identity ? [previewSources objectForKey:identity] : nil;
        if (!source) {
            source = [AVURLAsset URLAssetWithURL:fileURL(path)
                                        options:@{AVURLAssetPreferPreciseDurationAndTimingKey : @YES}];
            if (identity) [previewSources setObject:source forKey:identity];
        }
        sources[key] = source;
        return source;
    };
    for (const auto entry : clips) {
        if (cancel && cancel->load()) return {};
        const QJsonObject c = entry.toObject();
        qint64 start = std::max<qint64>(0, c["startMs"].toInteger());
        qint64 length = c["durationMs"].toInteger();
        if (length <= 0 || c["disabled"].toBool())
            continue;
        QString lane = c["track"].toString();
        if (lane == "subtitle" && !embedCaptions) continue;
        Segment seg{start, start + length, kCMPersistentTrackID_Invalid, CGAffineTransformIdentity, nil, {}};
        seg.clip = c;
        seg.look = c["look"].toObject();
        seg.fadeIn = std::clamp<qint64>(c["fadeInMs"].toInteger(), 0, length);
        seg.fadeOut = std::clamp<qint64>(c["fadeOutMs"].toInteger(), 0, length - seg.fadeIn);
        if (lane == "subtitle") {
            seg.text = c["text"].toString();
        } else if (lane == "sticker") {
            seg.sticker = [AntStickerLayer new];
            seg.sticker->clip = c;
            seg.sticker.animated = Sticker::animated(c);
            if (!seg.sticker.animated)
                seg.sticker.still = stickerImage(c, QSize(width, height), start);
        } else {
            QJsonObject a = assets.value(c["assetId"].toString());
            QString path = a["path"].toString();
            if (!QFileInfo(path).isFile()) {
                timeline.error = QStringLiteral("找不到素材文件：%1").arg(path);
                return timeline;
            }
            if (a["kind"].toString() == "image" && lane == "video") {
                seg.still = [CIImage imageWithContentsOfURL:fileURL(path)
                                                    options:@{
                                                        kCIImageApplyOrientationProperty : @YES
                                                    }];
                if (!seg.still) {
                    timeline.error = QStringLiteral("无法读取图片：%1").arg(path);
                    return timeline;
                }
            } else {
                AVURLAsset *source = openSource(path);
                AVAssetTrack *proxyTrack = nil;
                const QString proxyPath = a["proxyPath"].toString();
                if (preview && lane == "video" && !proxyPath.isEmpty() && QFileInfo(proxyPath).isFile() &&
                    QFileInfo(proxyPath).baseName() == mediaIdentity(QFileInfo(path))) {
                    AVURLAsset *proxy = openSource(proxyPath);
                    AVAssetTrack *candidate = [proxy tracksWithMediaType:AVMediaTypeVideo].firstObject;
                    if (matchingProxy([source tracksWithMediaType:AVMediaTypeVideo].firstObject, candidate))
                        proxyTrack = candidate;
                }
                CMTime sourceIn = ms(std::max<qint64>(0, c["inMs"].toInteger()));
                qint64 sourceLength =
                    c["sourceDurationMs"].toInteger(qRound64(length * c["speed"].toDouble(1)));
                CMTime span = ms(std::max<qint64>(1, sourceLength));
                auto toTimeline = [&](CMTime time) {
                    return sourceLength == length
                               ? time
                               : CMTimeMultiplyByFloat64(
                                     CMTimeConvertScale(time, 60000, kCMTimeRoundingMethod_Default),
                                     double(length) / sourceLength);
                };
                auto insert = [&](AVMediaType type) -> AVMutableCompositionTrack * {
                    AVAssetTrack *from = proxyTrack && [type isEqual:AVMediaTypeVideo]
                                             ? proxyTrack
                                             : [type isEqual:AVMediaTypeAudio] ? preferredAudio(source)
                                                                             : [source tracksWithMediaType:type].firstObject;
                    if (!from)
                        return nil;
                    CMTimeRange requested = CMTimeRangeMake(sourceIn, span);
                    CMTimeRange usable = CMTimeRangeGetIntersection(requested, from.timeRange);
                    if (CMTIMERANGE_IS_EMPTY(usable) || !CMTIMERANGE_IS_VALID(usable))
                        return nil;
                    AVMutableCompositionTrack *dest =
                        [timeline.composition addMutableTrackWithMediaType:type
                                                          preferredTrackID:kCMPersistentTrackID_Invalid];
                    NSError *insertError = nil;
                    bool isPicture = [type isEqual:AVMediaTypeVideo];
                    if (isPicture)
                        seg.orientation = from.preferredTransform;
                    // Some phone/screen recordings begin with a one-frame empty edit
                    // before the first encoded picture. Hold that genuine picture over
                    // the short container lead-in while leaving all later PTS unchanged.
                    AVAssetTrackSegment *lead = isPicture ? from.segments.firstObject : nil;
                    CMTime first = lead ? CMTimeRangeGetEnd(lead.timeMapping.target) : kCMTimeZero;
                    CMTime frame = from.minFrameDuration;
                    if (!CMTIME_IS_NUMERIC(frame) || CMTimeCompare(frame, kCMTimeZero) <= 0)
                        frame = CMTimeMake(1, fps);
                    if (lead.empty && CMTimeCompare(first, sourceIn) > 0 &&
                        CMTimeGetSeconds(first) <= 1.5 * CMTimeGetSeconds(frame)) {
                        CMTime hold = CMTimeMinimum(span, CMTimeSubtract(first, sourceIn));
                        CMTime inside = CMTimeAdd(first, CMTimeMultiplyByFloat64(frame, .5));
                        CMTimeRange point = CMTimeRangeMake(inside, CMTimeMake(1, 60000));
                        if (![dest insertTimeRange:point ofTrack:from atTime:ms(start) error:&insertError]) {
                            timeline.error = errorText(insertError);
                            return nil;
                        }
                        [dest scaleTimeRange:CMTimeRangeMake(ms(start), point.duration) toDuration:toTimeline(hold)];
                        if (CMTimeCompare(hold, span) >= 0)
                            return dest;
                        usable = CMTimeRangeFromTimeToTime(first, CMTimeRangeGetEnd(usable));
                    }
                    CMTime at = CMTimeAdd(ms(start), toTimeline(CMTimeSubtract(usable.start, sourceIn)));
                    if (![dest insertTimeRange:usable ofTrack:from atTime:at error:&insertError]) {
                        timeline.error =
                            QStringLiteral("%1：%2").arg(QFileInfo(path).fileName(), errorText(insertError));
                        return nil;
                    }
                    if (sourceLength != length)
                        [dest scaleTimeRange:CMTimeRangeMake(at,usable.duration) toDuration:toTimeline(usable.duration)];
                    if ([type isEqual:AVMediaTypeVideo])
                        seg.orientation = from.preferredTransform;
                    return dest;
                };
                if (lane == "video") {
                    AVMutableCompositionTrack *picture = insert(AVMediaTypeVideo);
                    if (picture)
                        seg.track = picture.trackID;
                    else if (timeline.error.isEmpty())
                        timeline.error = QStringLiteral("没有可读取的视频画面：%1").arg(path);
                }
                if ((lane == "video" && !c["audioDetached"].toBool()) || lane == "audio" || lane == "voice") {
                    AVMutableCompositionTrack *sound = insert(AVMediaTypeAudio);
                    if (sound) {
                        const double totalGain = AudioMix::gain(c);
                        auto params = [AVMutableAudioMixInputParameters audioMixInputParametersWithTrack:sound];
                        if (sourceLength != length)
                            params.audioTimePitchAlgorithm = AVAudioTimePitchAlgorithmTimeDomain;
                        float gain = std::min(totalGain,1.);
                        const auto timbre = c["audioTimbre"].toString();
                        const bool hasEffects = (!timbre.isEmpty() && timbre != "original") || !c["audioEffects"].toArray().isEmpty();
                        if (totalGain > 1 || (totalGain > 0 && hasEffects)) {
                            auto tap = AudioEffects::createTap(c, float(std::max(totalGain, 1.)));
                            if (!tap) {
                                timeline.error = QStringLiteral("无法初始化音频处理");
                                return timeline;
                            }
                            params.audioTapProcessor = tap;
                            CFRelease(tap);
                        }
                        const auto envelope = AudioMix::curve(c);
                        [params setVolume:gain atTime:kCMTimeZero];
                        for (qsizetype i = 1; i < envelope.size(); ++i) {
                            const auto &[from, low] = envelope[i - 1];
                            const auto &[to, high] = envelope[i];
                            [params setVolumeRampFromStartVolume:float(gain * low)
                                                     toEndVolume:float(gain * high)
                                                       timeRange:CMTimeRangeMake(ms(start + from), ms(to - from))];
                        }
                        [mix addObject:params];
                    } else if (lane != "video" && timeline.error.isEmpty()) {
                        timeline.error = QStringLiteral("没有可读取的音频：%1").arg(path);
                    }
                }
                if (!timeline.error.isEmpty())
                    return timeline;
            }
        }
        if (lane == "video" || lane == "subtitle" || lane == "sticker") {
            boundaries.push_back(start);
            boundaries.push_back(seg.end);
            segments.push_back(std::move(seg));
        }
    }
    std::stable_sort(segments.begin(), segments.end(), [](const Segment &a, const Segment &b) {
        return a.clip["videoLaneOrder"].toInt() < b.clip["videoLaneOrder"].toInt();
    });
    std::sort(boundaries.begin(), boundaries.end());
    boundaries.erase(std::unique(boundaries.begin(), boundaries.end()), boundaries.end());
    NSMutableArray *instructions = [NSMutableArray array];
    NSMutableDictionary<NSString *, CIImage *> *captions = [NSMutableDictionary dictionary];
    for (size_t i = 1; i < boundaries.size(); ++i) {
        qint64 at = boundaries[i - 1];
        auto instruction = [AntFrameInstruction new];
        instruction.projectSize = CGSizeMake(width, height);
        instruction.timeRange = CMTimeRangeFromTimeToTime(ms(at), ms(boundaries[i]));
        for (const auto &cut : cuts)
            if (cut.kind != Transition::Kind::None && cut.kind != Transition::Kind::Dissolve &&
                at >= cut.at - cut.before() && at < cut.at + cut.after()) {
                instruction->cut = cut;
                break;
            }
        NSMutableArray<AntPictureLayer *> *pictures = [NSMutableArray array];
        NSMutableArray<NSValue *> *sources = [NSMutableArray array];
        QJsonArray activeCaptions;
        NSMutableArray<AntStickerLayer *> *activeStickers = [NSMutableArray array];
        for (const auto &seg : segments) {
            if (at < seg.start || at >= seg.end)
                continue;
            if (!seg.text.isEmpty()) activeCaptions.append(captionAppearance(seg.clip));
            if (seg.sticker) {
                [activeStickers addObject:seg.sticker];
                instruction.animatedStickers |= seg.sticker.animated;
            }
            if (seg.track != kCMPersistentTrackID_Invalid || seg.still) {
                auto layer = [AntPictureLayer new];
                layer.projectSize = instruction.projectSize;
                layer.picture = seg.track;
                layer.orientation = seg.orientation;
                layer.still = seg.still;
                layer.clipStart = seg.start;
                layer.clipEnd = seg.end;
                layer.fadeIn = seg.fadeIn;
                layer.fadeOut = seg.fadeOut;
                auto preset = seg.look["preset"].toString();
                layer.temperature = preset == "warm" ? .22 : preset == "cool" ? -.22 : 0;
                double saturation = preset == "mono" ? 0 : seg.look["saturation"].toDouble(1);
                double contrast = seg.look["contrast"].toDouble(1),
                       brightness = seg.look["brightness"].toDouble();
                const auto &c = seg.clip;
                auto pct = [&](const QString &key) { return c[key].toDouble() / 100.; };
                layer.scaleX = c["scaleX"].toDouble(1) * (c["flipX"].toBool() ? -1 : 1);
                layer.scaleY = c["scaleY"].toDouble(1);
                layer.opacity = c["opacity"].toDouble(1);
                layer.x = c["positionX"].toDouble();
                layer.y = c["positionY"].toDouble();
                layer.angle = c["rotation"].toDouble();
                layer.temperature += .45 * pct("temperature");
                layer.tint = pct("tint");
                layer.sharpness = pct("sharpness");
                layer.vignette = pct("vignette");
                saturation *= 1 + pct("saturation");
                brightness += .3 * pct("brightness");
                contrast *= 1 + .8 * pct("contrast");
                double blacks = pct("blacks"), whites = pct("whites"), shadows = pct("shadows"),
                       highlights = pct("highlights");
                if (blacks || whites || shadows || highlights) {
                    layer.curve = @{
                        @"inputPoint0" : [CIVector vectorWithX:0 Y:std::max(0., blacks * .12)],
                        @"inputPoint1" : [CIVector vectorWithX:.25 Y:.25 + .13 * shadows + .06 * blacks],
                        @"inputPoint2" : [CIVector vectorWithX:.5 Y:.5 + .035 * (shadows + highlights)],
                        @"inputPoint3" : [CIVector vectorWithX:.75 Y:.75 + .13 * highlights + .06 * whites],
                        @"inputPoint4" : [CIVector vectorWithX:1 Y:std::min(1., 1 + whites * .12)]
                    };
                }
                if (saturation != 1 || contrast != 1 || brightness != 0)
                    layer.controls = @{
                        kCIInputSaturationKey : @(saturation),
                        kCIInputContrastKey : @(contrast),
                        kCIInputBrightnessKey : @(brightness)
                    };
                else
                    layer.controls = nil;
                [pictures addObject:layer];
                if (layer.picture != kCMPersistentTrackID_Invalid) [sources addObject:@(layer.picture)];
            }
        }
        if (!sources.count) {
            if (!ensureClock()) return timeline;
            [sources addObject:@(clockTrack.trackID)];
        }
        instruction.pictures = pictures;
        instruction.requiredSourceTrackIDs = sources;
        instruction.stickers = activeStickers;
        if (!activeCaptions.isEmpty()) {
            const QByteArray signature = QJsonDocument(activeCaptions).toJson(QJsonDocument::Compact);
            NSString *key = QString::fromUtf8(signature).toNSString();
            if (!captions[key])
                captions[key] = captionImage(activeCaptions, width, height);
            instruction.caption = captions[key];
        }
        [instructions addObject:instruction];
    }
    timeline.video = [AVMutableVideoComposition videoComposition];
    timeline.video.customVideoCompositorClass = AntVideoCompositor.class;
    // The compositor renders sRGB. Tag the composition explicitly so AVFoundation
    // applies the same RGB-to-YUV matrix at small preview and UHD export sizes.
    timeline.video.colorPrimaries = AVVideoColorPrimaries_ITU_R_709_2;
    timeline.video.colorYCbCrMatrix = AVVideoYCbCrMatrix_ITU_R_709_2;
    timeline.video.colorTransferFunction = (__bridge NSString *)kCVImageBufferTransferFunction_sRGB;
    timeline.video.renderSize = CGSizeMake(width, height);
    timeline.video.frameDuration = CMTimeMake(1, fps);
    timeline.video.instructions = instructions;
    timeline.audio = [AVMutableAudioMix audioMix];
    timeline.audio.inputParameters = mix;
    return timeline;
}

// AVAssetExportSession does not promise encoded PCM over empty composition
// edits (especially a silent tail). Build only the missing intervals of the
// selected export range from genuine zero PCM; keep every original audio
// track, gain curve, source selection, preview and timeline placement intact.
bool padSelectedExportAudio(Timeline &timeline, CMTimeRange selection,
                            std::shared_ptr<QTemporaryDir> &scratch, qsizetype &gapCount) {
    std::vector<CMTimeRange> present;
    AVAssetTrack *formatTrack = nil, *anyAudioTrack = nil;
    for (AVCompositionTrack *track in [timeline.composition tracksWithMediaType:AVMediaTypeAudio]) {
        for (AVCompositionTrackSegment *segment in track.segments) {
            if (segment.empty) continue;
            const auto target = segment.timeMapping.target;
            if (!CMTIMERANGE_IS_VALID(target) || CMTIMERANGE_IS_EMPTY(target) ||
                !CMTIME_IS_NUMERIC(target.start) || !CMTIME_IS_NUMERIC(target.duration) ||
                CMTimeCompare(target.duration, kCMTimeZero) <= 0) continue;
            if (!anyAudioTrack) anyAudioTrack = track;
            const auto range = CMTimeRangeGetIntersection(selection, target);
            if (CMTIMERANGE_IS_VALID(range) && !CMTIMERANGE_IS_EMPTY(range) &&
                CMTIME_IS_NUMERIC(range.start) && CMTIME_IS_NUMERIC(range.duration) &&
                CMTimeCompare(range.duration, kCMTimeZero) > 0) {
                if (!formatTrack) formatTrack = track;
                present.push_back(range);
            }
        }
    }
    // A genuinely audio-free project must still export video only.
    // When a project has real source audio but the selected range is
    // entirely silent, AVFoundation otherwise writes a short phantom
    // AAC tail. Keep the existing audio-stream product semantics and
    // portable exporter parity by supplying the selected full silence.
    if (!anyAudioTrack) return true;
    if (!formatTrack) formatTrack = anyAudioTrack;
    std::sort(present.begin(), present.end(), [](CMTimeRange a, CMTimeRange b) {
        return CMTimeCompare(a.start, b.start) < 0;
    });
    std::vector<CMTimeRange> gaps;
    auto cursor = selection.start;
    for (const auto &range : present) {
        if (CMTimeCompare(range.start, cursor) > 0)
            gaps.push_back(CMTimeRangeFromTimeToTime(cursor, range.start));
        const auto end = CMTimeRangeGetEnd(range);
        if (CMTimeCompare(end, cursor) > 0) cursor = end;
    }
    const auto end = CMTimeRangeGetEnd(selection);
    if (CMTimeCompare(cursor, end) < 0)
        gaps.push_back(CMTimeRangeFromTimeToTime(cursor, end));
    if (gaps.empty()) return true; // preserve the full-coverage fast path exactly
    gapCount = qsizetype(gaps.size());

    const auto invalid = [&](const QString &reason) {
        timeline.error = reason;
        return false;
    };
    const auto format = (__bridge CMAudioFormatDescriptionRef)formatTrack.formatDescriptions.firstObject;
    const auto input = format ? CMAudioFormatDescriptionGetStreamBasicDescription(format) : nullptr;
    if (!input || !std::isfinite(input->mSampleRate) || input->mSampleRate < 8000 ||
        input->mSampleRate > 384000 || std::round(input->mSampleRate) != input->mSampleRate ||
        !input->mChannelsPerFrame || input->mChannelsPerFrame > 32)
        return invalid(QStringLiteral("无法核对导出音频格式"));
    const auto rate = CMTimeScale(input->mSampleRate);
    const auto channels = input->mChannelsPerFrame;
    size_t layoutSize = 0;
    const auto layout = CMAudioFormatDescriptionGetChannelLayout(format, &layoutSize);
    if ((channels > 2 && !layout) || layoutSize > std::numeric_limits<UInt32>::max())
        return invalid(QStringLiteral("无法核对导出音频声道"));

    // Reuse a bounded real PCM block for long gaps instead of writing a
    // many-hour silent file or relying on a giant synthetic time stretch.
    CMTime widest = kCMTimeZero;
    for (const auto &gap : gaps)
        if (CMTimeCompare(gap.duration, widest) > 0) widest = gap.duration;
    const auto wanted = CMTimeConvertScale(widest, rate, kCMTimeRoundingMethod_RoundTowardPositiveInfinity);
    const qint64 frameBytes = qint64(channels) * 2;
    constexpr qint64 maximumBytes = 16LL * 1024 * 1024;
    const qint64 frames = qMin<qint64>(qint64(wanted.value), qMin(qint64(rate) * 60, maximumBytes / frameBytes));
    if (!CMTIME_IS_NUMERIC(wanted) || frames <= 0)
        return invalid(QStringLiteral("无法建立导出音频时基"));
    // Bound segment construction before creating or modifying anything.
    constexpr qint64 maxSegments = 100000;
    qint64 estimatedSegments = 0;
    for (const auto &gap : gaps) {
        const auto samples = CMTimeConvertScale(gap.duration, rate, kCMTimeRoundingMethod_RoundTowardPositiveInfinity);
        if (!CMTIME_IS_NUMERIC(samples) || samples.value <= 0 ||
            samples.value / frames >= maxSegments ||
            (estimatedSegments += samples.value / frames + (samples.value % frames != 0)) > maxSegments)
            return invalid(QStringLiteral("导出静音范围过大"));
    }
    scratch = std::make_shared<QTemporaryDir>(QDir::temp().filePath("antcut-export-silence-XXXXXX"));
    if (!scratch->isValid()) return invalid(QStringLiteral("无法准备导出静音"));
    const auto path = scratch->filePath("padding.caf");
    AudioStreamBasicDescription pcm{};
    pcm.mSampleRate = rate;
    pcm.mFormatID = kAudioFormatLinearPCM;
    pcm.mFormatFlags = kAudioFormatFlagIsSignedInteger | kAudioFormatFlagIsPacked | kAudioFormatFlagsNativeEndian;
    pcm.mBytesPerPacket = UInt32(frameBytes);
    pcm.mFramesPerPacket = 1;
    pcm.mBytesPerFrame = UInt32(frameBytes);
    pcm.mChannelsPerFrame = channels;
    pcm.mBitsPerChannel = 16;
    AudioFileID file = nullptr;
    if (AudioFileCreateWithURL((__bridge CFURLRef)fileURL(path), kAudioFileCAFType, &pcm,
                               kAudioFileFlags_EraseFile, &file) != noErr || !file)
        return invalid(QStringLiteral("无法准备导出静音"));
    auto close = qScopeGuard([&] { if (file) AudioFileClose(file); });
    if (layout && layoutSize &&
        AudioFileSetProperty(file, kAudioFilePropertyChannelLayout, UInt32(layoutSize), layout) != noErr)
        return invalid(QStringLiteral("无法保持导出音频声道"));
    const UInt32 blockFrames = UInt32(qMin<qint64>(frames, (256 * 1024) / frameBytes));
    const QByteArray zeros(qsizetype(blockFrames) * frameBytes, '\0');
    for (qint64 offset = 0; offset < frames;) {
        const UInt32 count = UInt32(qMin<qint64>(blockFrames, frames - offset));
        UInt32 written = count;
        if (AudioFileWritePackets(file, false, UInt32(count * frameBytes), nullptr, offset,
                                  &written, zeros.constData()) != noErr || written != count)
            return invalid(QStringLiteral("无法写入导出静音"));
        offset += count;
    }
    const auto closed = AudioFileClose(file);file = nullptr;
    if (closed != noErr) return invalid(QStringLiteral("无法保存导出静音"));

    AVURLAsset *silent = [AVURLAsset URLAssetWithURL:fileURL(path)
        options:@{AVURLAssetPreferPreciseDurationAndTimingKey : @YES}];
    AVAssetTrack *source = [silent tracksWithMediaType:AVMediaTypeAudio].firstObject;
    if (!source || !CMTIME_IS_NUMERIC(source.timeRange.duration) ||
        CMTimeCompare(source.timeRange.duration, kCMTimeZero) <= 0)
        return invalid(QStringLiteral("无法读取导出静音"));
    auto *padding = [timeline.composition addMutableTrackWithMediaType:AVMediaTypeAudio
                                                       preferredTrackID:kCMPersistentTrackID_Invalid];
    if (!padding) return invalid(QStringLiteral("无法建立导出音频轨"));
    int inserted = 0;
    for (const auto &gap : gaps) {
        const auto limit = CMTimeRangeGetEnd(gap);
        auto at = gap.start;
        while (CMTimeCompare(at, limit) < 0) {
            const auto slice = CMTimeMinimum(CMTimeSubtract(limit, at), source.timeRange.duration);
            if (!CMTIME_IS_NUMERIC(slice) || CMTimeCompare(slice, kCMTimeZero) <= 0 || ++inserted > maxSegments)
                return invalid(QStringLiteral("导出静音范围过大"));
            NSError *error = nil;
            if (![padding insertTimeRange:CMTimeRangeMake(source.timeRange.start, slice)
                                   ofTrack:source atTime:at error:&error])
                return invalid(error ? errorText(error) : QStringLiteral("无法插入导出静音"));
            at = CMTimeAdd(at, slice);
        }
    }
    // Actual zero samples at neutral gain; avoid muting an audible source
    // and relying on mixer optimizations or changing original parameters.
    auto *silenceMix = [AVMutableAudioMixInputParameters audioMixInputParametersWithTrack:padding];
    [silenceMix setVolume:1 atTime:kCMTimeZero];
    auto *mix = [timeline.audio.inputParameters mutableCopy];
    if (!mix) mix = [NSMutableArray array];
    [mix addObject:silenceMix];
    timeline.audio.inputParameters = mix;
    return true;
}

// Independently reject a truncated *padded* native result before
// publication. Container/track metadata is a fail-closed sanity check,
// not a substitute for the actual decoded PCM regression oracle.
bool paddedAudioCoverageCurrent(const QString &path, CMTime expected) {
    AVURLAsset *asset = [AVURLAsset URLAssetWithURL:fileURL(path)
        options:@{AVURLAssetPreferPreciseDurationAndTimingKey : @YES}];
    for (AVAssetTrack *track in [asset tracksWithMediaType:AVMediaTypeAudio]) {
        const auto format = (__bridge CMAudioFormatDescriptionRef)track.formatDescriptions.firstObject;
        const auto asbd = format ? CMAudioFormatDescriptionGetStreamBasicDescription(format) : nullptr;
        const auto range = track.timeRange;
        if (!asbd || !std::isfinite(asbd->mSampleRate) || asbd->mSampleRate <= 0 ||
            !CMTIMERANGE_IS_VALID(range) || !CMTIME_IS_NUMERIC(range.start) ||
            !CMTIME_IS_NUMERIC(range.duration)) continue;
        const double start = CMTimeGetSeconds(range.start), end = CMTimeGetSeconds(CMTimeRangeGetEnd(range));
        const double requested = CMTimeGetSeconds(expected);
        // AAC priming/padding and fractional sample endpoints can differ
        // by at most one codec packet. A missing interval of real time
        // (the observed 2s/4s or 0.139s/2s defect) must never be published.
        const double packet = std::max(1u, asbd->mFramesPerPacket) / asbd->mSampleRate;
        if (std::isfinite(start) && std::isfinite(end) && std::abs(start) <= packet &&
            end >= requested - packet && end <= requested + packet) return true;
    }
    return false;
}

bool sameMediaTracks(AVComposition *before, AVComposition *after) {
    if (!before || !after || before.tracks.count != after.tracks.count) return false;
    auto sameRange = [](CMTimeRange a, CMTimeRange b) {
        return CMTimeCompare(a.start, b.start) == 0 && CMTimeCompare(a.duration, b.duration) == 0;
    };
    for (AVCompositionTrack *track in before.tracks) {
        AVCompositionTrack *next = [after trackWithTrackID:track.trackID];
        if (!next || ![next.mediaType isEqualToString:track.mediaType] || next.segments.count != track.segments.count)
            return false;
        for (NSUInteger i = 0; i < track.segments.count; ++i) {
            AVCompositionTrackSegment *a = track.segments[i], *b = next.segments[i];
            if (a.empty != b.empty || !sameRange(a.timeMapping.target, b.timeMapping.target)) return false;
            if (!a.empty && (a.sourceTrackID != b.sourceTrackID || ![a.sourceURL isEqual:b.sourceURL] ||
                             !sameRange(a.timeMapping.source, b.timeMapping.source))) return false;
        }
    }
    return true;
}

QImage qtImage(CGImageRef source) {
    if (!source)
        return {};
    QImage image(int(CGImageGetWidth(source)), int(CGImageGetHeight(source)),
                 QImage::Format_ARGB32_Premultiplied);
    if (image.isNull())
        return {};
    CGColorSpaceRef space = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    CGContextRef context = CGBitmapContextCreate(
        image.bits(), image.width(), image.height(), 8, image.bytesPerLine(), space,
        CGBitmapInfo(kCGBitmapByteOrder32Little) | CGBitmapInfo(kCGImageAlphaPremultipliedFirst));
    CGColorSpaceRelease(space);
    if (!context)
        return {};
    CGContextDrawImage(context, CGRectMake(0, 0, image.width(), image.height()), source);
    CGContextRelease(context);
    return image;
}

// The lease keeps the CV pool slot alive until both Qt and the Metal command buffer finish.
struct NativeFrameLease {
    CVPixelBufferRef pixels = nullptr;
    CVMetalTextureRef view = nullptr;
    ~NativeFrameLease() {
        if (view)
            CFRelease(view);
        if (pixels)
            CVPixelBufferRelease(pixels);
    }
};

class VideoNode final : public QSGNode {
  public:
    explicit VideoNode(QQuickWindow *window) : window(window), image(window->createImageNode()) {
        image->setOwnsTexture(false);
        image->setFiltering(QSGTexture::Linear);
        appendChildNode(image);
        auto *renderer = window->rendererInterface();
        if (renderer->graphicsApi() != QSGRendererInterface::Metal)
            return;
        id<MTLDevice> device =
            (__bridge id<MTLDevice>)renderer->getResource(window, QSGRendererInterface::DeviceResource);
        if (!device ||
            CVMetalTextureCacheCreate(nullptr, nullptr, device, nullptr, &cache) != kCVReturnSuccess)
            return;
        completion = QObject::connect(
            window, &QQuickWindow::afterRendering, window,
            [this] {
                if (!lease)
                    return;
                auto *renderer = this->window->rendererInterface();
                auto command = (__bridge id<MTLCommandBuffer>)renderer->getResource(
                    this->window, QSGRendererInterface::CommandListResource);
                if (!command)
                    return;
                const auto held = lease;
                [command addCompletedHandler:^(id<MTLCommandBuffer>) {
                  (void)held;
                }];
            },
            Qt::DirectConnection);
    }
    ~VideoNode() override {
        QObject::disconnect(completion);
        delete image->texture();
        if (caption) delete caption->texture();
        if (cache)
            CFRelease(cache);
    }
    void setCaption(MediaEngine *engine, const QRectF &videoRect) {
        QRectF rect;
        const QImage &overlay = engine->previewCaption(rect);
        if (!lease || overlay.isNull()) {
            if (caption) {
                removeChildNode(caption);
                delete caption->texture();
                delete caption;
                caption = nullptr;
                captionKey = 0;
            }
            return;
        }
        if (!caption) {
            caption = window->createImageNode();
            caption->setOwnsTexture(false);
            caption->setFiltering(QSGTexture::Linear);
            appendChildNode(caption);
        }
        if (captionKey != overlay.cacheKey()) {
            auto *texture = window->createTextureFromImage(overlay);
            if (!texture) return;
            auto *previous = caption->texture();
            caption->setTexture(texture);
            delete previous;
            captionKey = overlay.cacheKey();
        }
        caption->setRect(QRectF(videoRect.x() + rect.x() * videoRect.width(),
                                videoRect.y() + rect.y() * videoRect.height(),
                                rect.width() * videoRect.width(), rect.height() * videoRect.height()));
    }
    bool load(MediaEngine *engine) {
        auto pixels = static_cast<CVPixelBufferRef>(engine->nativePreviewBuffer());
        if (pixels && lease && lease->pixels == pixels)
            return true;
        std::shared_ptr<NativeFrameLease> next;
        QSGTexture *texture = nullptr;
        if (cache && pixels) {
            next = std::make_shared<NativeFrameLease>();
            next->pixels = CVPixelBufferRetain(pixels);
            QSize size = engine->previewSize();
            CVReturn result = CVMetalTextureCacheCreateTextureFromImage(
                nullptr, cache, pixels, nullptr, MTLPixelFormatBGRA8Unorm, size.width(), size.height(), 0,
                &next->view);
            if (result == kCVReturnSuccess && next->view) {
                texture = QNativeInterface::QSGMetalTexture::fromNative(CVMetalTextureGetTexture(next->view),
                                                                        window, size);
            }
        }
        if (!texture) {
            next.reset();
            const QImage &frame = engine->previewFrame();
            if (!frame.isNull())
                texture = window->createTextureFromImage(frame);
        }
        if (!texture)
            return false;
        QSGTexture *previous = image->texture();
        image->setTexture(texture);
        delete previous;
        lease = std::move(next);
        return true;
    }
    QQuickWindow *window;
    QSGImageNode *image;
    std::shared_ptr<NativeFrameLease> lease;

  private:
    QSGImageNode *caption = nullptr;
    qint64 captionKey = 0;
    CVMetalTextureCacheRef cache = nullptr;
    QMetaObject::Connection completion;
};

class PreviewSurface : public QQuickItem {
    Q_OBJECT
    Q_PROPERTY(MediaEngine *engine READ engine WRITE setEngine NOTIFY engineChanged)
    Q_PROPERTY(bool nativeTextureActive READ nativeTextureActive)
  public:
    explicit PreviewSurface(QQuickItem *parent = nullptr) : QQuickItem(parent) { setFlag(ItemHasContents); }
    MediaEngine *engine() const { return m_engine; }
    bool nativeTextureActive() const { return nativeActive.load(std::memory_order_relaxed); }
    void setEngine(MediaEngine *engine) {
        if (engine == m_engine)
            return;
        if (m_engine)
            disconnect(m_engine, nullptr, this, nullptr);
        m_engine = engine;
        if (engine)
            connect(engine, &MediaEngine::frameChanged, this, [this] { update(); });
        update();
        emit engineChanged();
    }
    QSGNode *updatePaintNode(QSGNode *old, UpdatePaintNodeData *) override {
        auto *node = static_cast<VideoNode *>(old);
        if (!m_engine || m_engine->previewSize().isEmpty()) {
            delete node;
            nativeActive.store(false, std::memory_order_relaxed);
            return nullptr;
        }
        if (!node)
            node = new VideoNode(window());
        if (!node->load(m_engine)) {
            delete node;
            nativeActive.store(false, std::memory_order_relaxed);
            return nullptr;
        }
        QSizeF size = QSizeF(m_engine->previewSize()).scaled(boundingRect().size(), Qt::KeepAspectRatio);
        QRectF target(QPointF(), size);
        target.moveCenter(boundingRect().center());
        node->image->setRect(target);
        node->setCaption(m_engine, target);
        nativeActive.store(bool(node->lease), std::memory_order_relaxed);
        return node;
    }
    void geometryChange(const QRectF &now, const QRectF &old) override {
        QQuickItem::geometryChange(now, old);
        if (now.size() != old.size())
            update();
    }
  signals:
    void engineChanged();

  private:
    QPointer<MediaEngine> m_engine;
    std::atomic<bool> nativeActive{false};
};
} // namespace

struct MediaEngine::PreparedTimeline {
    Timeline playback, proxy;
};

// Opt-in diagnostic-only trace of the native export state machine. It
// contains no paths, media content, captions, arbitrary NSError text or
// credentials. The immutable clock and correlation id are safe to read from
// the AVFoundation completion queue as well as the GUI thread.
namespace {
struct NativeExportTrace {
    const QString id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    QElapsedTimer clock;
    NativeExportTrace() { clock.start(); }
    void phase(const QString &name, QJsonObject fields = {}) const {
        fields.insert("traceId", id);
        fields.insert("phase", name);
        fields.insert("elapsedMs", clock.elapsed());
        Diagnostics::record("export.native_phase", fields);
    }
};
QJsonObject nativeExportState(AVAssetExportSession *session, const QString &staging) {
    if (!session) return {};
    const auto progress = double(session.progress);
    const auto failure = session.error;
    const QFileInfo file(staging);
    QJsonObject fields{{"nativeStatus", int(session.status)},
        {"stagingPresent", !staging.isEmpty() && file.isFile()},
        {"stagingBytes", !staging.isEmpty() && file.isFile() ? file.size() : qint64(0)}};
    if (std::isfinite(progress)) fields.insert("progress", progress);
    if (failure) {
        fields.insert("nativeErrorCode", qint64(failure.code));
        fields.insert("nativeErrorDomain", [failure.domain isEqualToString:AVFoundationErrorDomain] ?
            QStringLiteral("avfoundation") : [failure.domain isEqualToString:NSPOSIXErrorDomain] ?
            QStringLiteral("posix") : [failure.domain isEqualToString:NSCocoaErrorDomain] ?
            QStringLiteral("cocoa") : QStringLiteral("other"));
    }
    return fields;
}
} // namespace

struct MediaEngine::Impl {
    // AV image generation runs on a worker. Serialize target lifetime against
    // posting the completion to the engine's Qt owner thread.
    struct HoverDelivery {
        std::mutex mutex;
        MediaEngine *target = nullptr;
    };
    std::shared_ptr<HoverDelivery> hoverDelivery = std::make_shared<HoverDelivery>();
    int previewLimit = 1920;
    AVPlayer *player = [AVPlayer playerWithPlayerItem:nil];
    NSCache<NSString *, AVURLAsset *> *previewSources = [NSCache new];
    QThreadPool previewBuildPool;
    std::shared_ptr<std::atomic_bool> previewBuildCancel;
    AVPlayerItemVideoOutput *output = nil;
    AVAssetImageGenerator *stills = nil;
    AVAssetImageGenerator *hoverGenerator = nil;
    AVAssetImageGenerator *playbackStills = nil;
    QTimer hoverTimer;
    QElapsedTimer lastHoverDecode;
    QCache<qint64, QImage> recentHoverFrames{6144}; // KiB; evicts least recently used frames.
    QImage hoverImage;
    qint64 hoverTarget = -1, hoverDecoded = -1;
    quint64 hoverGeneration = 0;
    bool hoverInFlight = false;
    QElapsedTimer pendingFrame;
    QElapsedTimer lastPlaybackFrame;
    bool playbackRecoveryPending = false;
    quint64 playbackRecovery = 0;
    int fps = 30;
    bool requestedStill = false;
    bool strictStartupSeek = false;
    AVAssetExportSession *session = nil;
    enum class ManualExportDispatch { Inactive, Waiting, Cancelled };
    ManualExportDispatch manualExportDispatch = ManualExportDispatch::Inactive;
    // Studio request, not the AV session. Lives through durable settling
    // and private readback. Only this QObject thread changes the weak slot.
    std::weak_ptr<ManualSavedOutputMac::Capture> manualSavedOutputStop;
    std::shared_ptr<const NativeExportTrace> exportTrace;
    QString exportTraceStaging;
    qint64 exportTraceLastTick = -1;
    int exportTraceLastStatus = -1;
    QTimer timer;
    QImage frame;
    QImage compositedFrame;
    PreviewCaptions captions;
    qint64 videoFrameTime = 0;
    void refreshCaption() {
        compositedFrame = {};
        captions.select(hoverImage.isNull() ? videoFrameTime : milliseconds(CMTimeMake(hoverDecoded, fps)));
    }
    void presentAt(qint64 time) {
        videoFrameTime = time;
        refreshCaption();
    }
    CVPixelBufferRef nativeFrame = nullptr;
    void adoptFrame(CVPixelBufferRef pixels) {
        frame = {};
        compositedFrame = {};
        if (nativeFrame)
            CVPixelBufferRelease(nativeFrame);
        nativeFrame = pixels;
    }
    ~Impl() {
        if (nativeFrame)
            CVPixelBufferRelease(nativeFrame);
    }
    QJsonObject timelineSignature, timelineContent;
    QJsonObject timelineSources;
    QString timelineProject;
    QJsonArray audioSettings;
    qint64 duration = 0;
    qint64 position = 0;
    bool playing = false;
    bool seeking = false;
    quint64 seekSerial = 0;
    double progress = 0;
    bool failed = false;
};

MediaEngine::MediaEngine(QObject *parent) : QObject(parent), d(std::make_unique<Impl>()) {
    d->hoverDelivery->target = this;
    d->previewSources.countLimit = 48;
    d->previewBuildPool.setMaxThreadCount(1);
    d->hoverTimer.setSingleShot(true);
    d->hoverTimer.setTimerType(Qt::PreciseTimer);
    connect(&d->hoverTimer, &QTimer::timeout, this, &MediaEngine::decodeHover);
    d->player.actionAtItemEnd = AVPlayerActionAtItemEndPause;
    d->timer.setTimerType(Qt::PreciseTimer);
    d->timer.setInterval(16);
    connect(&d->timer, &QTimer::timeout, this, &MediaEngine::tick);
}

MediaEngine::~MediaEngine() {
    if (const auto capture = d->manualSavedOutputStop.lock())
        capture->revoke();
    {
        std::lock_guard lock(d->hoverDelivery->mutex);
        d->hoverDelivery->target = nullptr;
    }
    if (d->previewBuildCancel) d->previewBuildCancel->store(true);
    d->previewBuildPool.clear();
    d->previewBuildPool.waitForDone();
    [d->hoverGenerator cancelAllCGImageGeneration];
    [d->playbackStills cancelAllCGImageGeneration];
    [d->stills cancelAllCGImageGeneration];
    [d->player pause];
    [d->session cancelExport];
}
qint64 MediaEngine::positionMs() const { return d->position; }
qint64 MediaEngine::hoverPositionMs() const {
    return d->hoverDecoded < 0 ? -1 : milliseconds(CMTimeMake(d->hoverDecoded, d->fps));
}
qint64 MediaEngine::durationMs() const { return d->duration; }
bool MediaEngine::playing() const { return d->playing; }
bool MediaEngine::exporting() const { return d->session != nil; }
double MediaEngine::exportProgress() const { return d->progress; }
void *MediaEngine::nativePreviewBuffer() const { return d->hoverImage.isNull() ? d->nativeFrame : nullptr; }
QSize MediaEngine::previewSize() const {
    if (!d->hoverImage.isNull())
        return d->hoverImage.size();
    if (auto buffer = d->nativeFrame)
        return {int(CVPixelBufferGetWidth(buffer)), int(CVPixelBufferGetHeight(buffer))};
    return d->frame.size();
}
const QImage &MediaEngine::previewCaption(QRectF &rect) const {
    const auto panel = d->captions.panel.rect;
    const auto size = d->captions.canvas;
    if (panel.isEmpty() || size.isEmpty()) rect = {};
    else rect = QRectF(panel.x() / double(size.width()), panel.y() / double(size.height()),
                       panel.width() / double(size.width()), panel.height() / double(size.height()));
    return d->captions.panel.image;
}
const QImage &MediaEngine::previewFrame() const {
    if (d->hoverImage.isNull() && d->frame.isNull() && d->nativeFrame) {
        auto buffer = d->nativeFrame;
        if (CVPixelBufferLockBaseAddress(buffer, kCVPixelBufferLock_ReadOnly) == kCVReturnSuccess) {
            auto *data = static_cast<const uchar *>(CVPixelBufferGetBaseAddress(buffer));
            d->frame = QImage(data, int(CVPixelBufferGetWidth(buffer)), int(CVPixelBufferGetHeight(buffer)),
                qsizetype(CVPixelBufferGetBytesPerRow(buffer)), QImage::Format_RGB32, [](void *info) {
                    auto pixels = static_cast<CVPixelBufferRef>(info);
                    CVPixelBufferUnlockBaseAddress(pixels, kCVPixelBufferLock_ReadOnly);
                    CVPixelBufferRelease(pixels);
                }, CVPixelBufferRetain(buffer));
        }
    }
    const QImage &picture = d->hoverImage.isNull() ? d->frame : d->hoverImage;
    QRectF rect;
    const QImage &caption = previewCaption(rect);
    if (picture.isNull() || caption.isNull()) return picture;
    if (d->compositedFrame.isNull()) {
        d->compositedFrame = picture.copy();
        QPainter painter(&d->compositedFrame);
        painter.setRenderHint(QPainter::SmoothPixmapTransform);
        painter.drawImage(QRectF(rect.x() * picture.width(), rect.y() * picture.height(),
                                 rect.width() * picture.width(), rect.height() * picture.height()), caption);
    }
    return d->compositedFrame;
}

void MediaEngine::setPreviewLimit(int longEdge) {
    d->previewLimit = longEdge;
}

void MediaEngine::setPreparingTimeline(bool value) {
    if (timelinePreparing == value) return;
    const bool hadPreview = hasPreviewFrame();
    timelinePreparing = value;
    emit preparingTimelineChanged();
    if (hadPreview != hasPreviewFrame()) emit frameChanged();
}

void MediaEngine::cancelTimelinePreparation() {
    if (!d->previewBuildCancel) return;
    d->previewBuildCancel->store(true);
    d->previewBuildCancel.reset();
    setPreparingTimeline(false);
}

void MediaEngine::setTimeline(const QJsonObject &doc, bool preservePreviewFrame, bool prepareInBackground) {
    cancelTimelinePreparation();
    QJsonObject relevant{{"previewLimit", d->previewLimit}};
    for (const auto key : {"id", "width", "height", "fps"})
        relevant[key] = doc[key];
    QSet<QString> needed;
    QJsonArray timeline;
    QJsonArray audioSettings;
    QList<QJsonObject> captions;
    qint64 fullDuration = 0;
    for (const auto value : doc["clips"].toArray()) {
        const auto clip = value.toObject();
        fullDuration = qMax(fullDuration, clip["startMs"].toInteger() + clip["durationMs"].toInteger());
        if (clip["track"] == "subtitle") {
            if (!clip["disabled"].toBool() && clip["durationMs"].toInteger() > 0 && !clip["text"].toString().isEmpty())
                captions.append(clip);
            continue;
        }
        QJsonObject entry;
        for (const auto key : {"id", "track", "videoLane", "videoLaneOrder", "transition", "assetId", "startMs", "inMs", "durationMs", "volume", "mixDb", "mixEnvelope", "text", "look",
                               "audioTimbre","audioEffects",
                               "disabled","audioDetached","fadeInMs","fadeOutMs","audioFadeInMs","audioFadeOutMs","scaleX","scaleY","positionX","positionY","rotation","flipX","opacity","speed","sourceDurationMs","temperature","tint","saturation","brightness","contrast","highlights","shadows","whites","blacks","sharpness","vignette"})
            entry.insert(key, clip.value(key));
        if (clip["track"] == "sticker")
            for (const auto key : {"stickerId", "stickerX", "stickerY", "stickerScale", "stickerRotation",
                                   "stickerText", "stickerColor", "stickerTextColor", "stickerBackgroundColor",
                                   "stickerTextOpacity", "stickerBackgroundOpacity", "stickerOpacity", "graphic", "anchors", "stickerMotif", "stickerExit", "stickerExitMode", "stickerMotion", "stickerMotionMs"})
                entry.insert(key, clip.value(key));
        needed.insert(clip["assetId"].toString());
        timeline.append(entry);
        if (clip["track"] != "sticker") {
            QJsonObject audio;
            for (const auto key : {"startMs", "durationMs", "volume", "mixDb", "mixEnvelope", "audioTimbre", "audioEffects", "fadeInMs", "fadeOutMs",
                                   "audioFadeInMs", "audioFadeOutMs"})
                audio.insert(key, clip.value(key));
            audioSettings.append(audio);
        }
    }
    relevant["clips"] = timeline;
    relevant["duration"] = fullDuration;
    const QSize canvas(std::clamp(doc["width"].toInt(1920), 2, 8192) & ~1,
                       std::clamp(doc["height"].toInt(1080), 2, 8192) & ~1);
    const bool captionsChanged = d->captions.setClips(std::move(captions), canvas);
    QJsonObject sources, originals;
    for (const auto value : doc["assets"].toArray()) {
        const auto asset = value.toObject();
        QString id = asset["id"].toString();
        if (!needed.contains(id))
            continue;
        QJsonObject entry;
        for (const auto key : {"kind", "path"})
            entry.insert(key, asset.value(key));
        QFileInfo source(asset["path"].toString());
        entry["modified"] = source.lastModified().toMSecsSinceEpoch();
        entry["size"] = source.size();
        originals[id] = entry;
        entry["proxyPath"] = asset["proxyPath"];
        QString proxy = asset["proxyPath"].toString();
        if (!proxy.isEmpty())
            if (const QFileInfo file(proxy); file.isFile()) {
                entry["proxyExists"] = true;
                entry["proxyModified"] = file.lastModified().toMSecsSinceEpoch();
                entry["proxySize"] = file.size();
            }
        sources[id] = entry;
    }
    auto content = relevant;
    content["assets"] = originals;
    content["revision"] = doc["revision"];
    relevant["assets"] = sources;
    if (relevant == d->timelineSignature) {
        d->timelineContent = content;
        if (captionsChanged) {
            d->refreshCaption();
            emit frameChanged();
        }
        if (prepareInBackground && fullDuration)
            Diagnostics::record("project.preview_reused", {{"projectId", Diagnostics::id(doc["id"])}});
        return;
    }
    const bool useProxy = d->previewLimit > 0;
    const bool buildHoverProxy = !useProxy && std::any_of(sources.constBegin(), sources.constEnd(), [](const auto &source) {
        return source.toObject()["proxyExists"].toBool();
    });
    const auto prepare = [doc, useProxy, buildHoverProxy, cache = d->previewSources](const std::atomic_bool *cancel) {
        @autoreleasepool {
            PreparedTimeline result;
            if (cancel && cancel->load()) return result;
            result.playback = build(doc, useProxy, false, cache, cancel);
            // An original-quality player can still use an all-intra proxy for random access.
            if (buildHoverProxy && result.playback.composition && result.playback.error.isEmpty() &&
                (!cancel || !cancel->load()))
                result.proxy = build(doc, true, false, cache, cancel);
            return result;
        }
    };
    const auto project = doc["id"].toString();
    if (!prepareInBackground || !fullDuration) {
        installTimeline(prepare(nullptr), relevant, content, audioSettings, captionsChanged, preservePreviewFrame);
        return;
    }
    const auto cancel = std::make_shared<std::atomic_bool>(false);
    if (d->playing) playPause();
    // New proxies can change the composition's inputs while the saved timeline and originals match.
    const bool retainPreview = !d->failed && !captionsChanged && content == d->timelineContent && hasPreviewFrame();
    retainedTimelineFrame = retainPreview;
    d->previewBuildCancel = cancel;
    setPreparingTimeline(true);
    QElapsedTimer elapsed;
    elapsed.start();
    auto watcher = new QFutureWatcher<PreparedTimeline>(this);
    connect(watcher, &QFutureWatcherBase::finished, this, [=, this] {
        watcher->deleteLater();
        if (cancel->load()) {
            Diagnostics::record("project.preview_cancelled", {{"projectId", Diagnostics::id(project)},
                                {"elapsedMs", elapsed.elapsed()}, {"reason", "navigation_changed"}});
            return;
        }
        PreparedTimeline result;
        try {
            result = watcher->result();
        } catch (const std::exception &) {
            result.playback.error = QStringLiteral("无法准备时间线预览");
        }
        d->previewBuildCancel.reset();
        installTimeline(result, relevant, content, audioSettings, captionsChanged, retainPreview);
        setPreparingTimeline(false);
        const auto &error = result.playback.error;
        const auto reason = error.isEmpty() ? QStringLiteral("ready") :
            error.startsWith(u"找不到素材文件") ? QStringLiteral("source_missing") : Diagnostics::errorCode(error);
        Diagnostics::record("project.preview_prepared", {{"projectId", Diagnostics::id(project)}, {"elapsedMs", elapsed.elapsed()},
                            {"retainedFrame", retainPreview}, {"reason", reason}},
                            error.isEmpty() ? Diagnostics::Level::Info : Diagnostics::Level::Warning);
    });
    watcher->setFuture(QtConcurrent::run(&d->previewBuildPool, [prepare, cancel] { return prepare(cancel.get()); }));
}

void MediaEngine::installTimeline(const PreparedTimeline &prepared, const QJsonObject &signature, const QJsonObject &content,
                                  const QJsonArray &audioSettings, bool captionsChanged,
                                  bool preservePreviewFrame) {
    clearHoverPreview();
    d->recentHoverFrames.clear();
    d->lastHoverDecode.invalidate();
    d->hoverGenerator = nil;
    [d->playbackStills cancelAllCGImageGeneration];
    d->playbackStills = nil;
    ++d->playbackRecovery;
    d->playbackRecoveryPending = false;
    const auto &t = prepared.playback;
    if (!t.error.isEmpty())
        emit mediaError(t.error);
    d->timelineSignature = t.error.isEmpty() ? signature : QJsonObject{};
    d->timelineContent = t.error.isEmpty() ? content : QJsonObject{};
    bool resume = d->playing;
    AVPlayerItem *previous = d->player.currentItem;
    const auto project = signature["id"].toString();
    const auto sources = signature["assets"].toObject();
    const bool reusePlayer = !d->seeking && !d->failed && previous.status == AVPlayerItemStatusReadyToPlay &&
        t.error.isEmpty() && d->duration == t.duration && d->timelineProject == project && d->timelineSources == sources &&
        sameMediaTracks((AVComposition *)previous.asset, t.composition);
    const bool replaceAudio = d->audioSettings != audioSettings;
    d->timelineProject = project;
    d->timelineSources = sources;
    d->audioSettings = audioSettings;
    if (!reusePlayer) [d->player pause];
    d->seeking = false;
    ++d->seekSerial;
    d->failed = false;
    AVPlayerItem *item = nil;
    if (!reusePlayer) d->output = nil;
    [d->stills cancelAllCGImageGeneration];
    d->stills = nil;
    d->pendingFrame.invalidate();
    if (t.composition && t.error.isEmpty()) {
        item = reusePlayer ? previous : [AVPlayerItem playerItemWithAsset:t.composition];
        const QSizeF canvas(t.video.renderSize.width, t.video.renderSize.height);
        const double scale = d->previewLimit > 0
            ? std::min(1.0, d->previewLimit / std::max(canvas.width(), canvas.height())) : 1.0;
        if (scale < 1)
            t.video.renderSize = CGSizeMake(std::max(2, qRound(canvas.width() * scale / 2) * 2),
                                            std::max(2, qRound(canvas.height() * scale / 2) * 2));
        item.videoComposition = t.video;
        if (!reusePlayer || replaceAudio) item.audioMix = t.audio;
        d->fps = int(t.video.frameDuration.timescale);
        d->timer.setInterval(std::clamp(900 / d->fps, 4, 16));
        d->stills = [AVAssetImageGenerator assetImageGeneratorWithAsset:t.composition];
        d->stills.videoComposition = t.video;
        AVMutableVideoComposition *small = [t.video mutableCopy];
        auto hoverSize = small.renderSize;
        auto factor = std::min(1., 960. / std::max(hoverSize.width, hoverSize.height));
        small.renderSize = CGSizeMake(std::max(2, qRound(hoverSize.width * factor / 2) * 2),
                                      std::max(2, qRound(hoverSize.height * factor / 2) * 2));
        auto hoverComposition = t.composition;
        auto hoverVideo = small;
        bool layeredHover = false;
        for (AntFrameInstruction *instruction in t.video.instructions) {
            if (instruction.pictures.count > 1 || instruction.animatedStickers) {
                layeredHover = true;
                break;
            }
        }
        auto hoverRenderSize = small.renderSize;
        if (layeredHover && std::max(hoverRenderSize.width, hoverRenderSize.height) > 720) {
            // Keep the movable preview responsive when several sources must be composited per seek.
            const auto scale = 720. / std::max(hoverRenderSize.width, hoverRenderSize.height);
            hoverRenderSize = CGSizeMake(qRound(hoverRenderSize.width * scale / 2) * 2,
                                         qRound(hoverRenderSize.height * scale / 2) * 2);
            hoverVideo = [small mutableCopy];
            hoverVideo.renderSize = hoverRenderSize;
        }
        if (prepared.proxy.composition && prepared.proxy.error.isEmpty()) {
            hoverComposition = prepared.proxy.composition;
            hoverVideo = prepared.proxy.video;
            hoverVideo.renderSize = hoverRenderSize;
        }
        d->hoverGenerator = [AVAssetImageGenerator assetImageGeneratorWithAsset:hoverComposition];
        d->hoverGenerator.videoComposition = hoverVideo;
        d->hoverGenerator.requestedTimeToleranceBefore = kCMTimeZero;
        d->hoverGenerator.requestedTimeToleranceAfter = kCMTimeZero;
        d->playbackStills = [AVAssetImageGenerator assetImageGeneratorWithAsset:t.composition];
        d->playbackStills.videoComposition = small;
        d->playbackStills.requestedTimeToleranceBefore = kCMTimeZero;
        d->playbackStills.requestedTimeToleranceAfter = kCMTimeZero;
        d->stills.requestedTimeToleranceBefore = kCMTimeZero;
        d->stills.requestedTimeToleranceAfter = kCMTimeZero;
        if (!reusePlayer) {
            d->output = [[AVPlayerItemVideoOutput alloc] initWithPixelBufferAttributes:@{
                (id)kCVPixelBufferPixelFormatTypeKey : @(kCVPixelFormatType_32BGRA),
                (id)kCVPixelBufferMetalCompatibilityKey : @YES,
                (id)kCVPixelBufferIOSurfacePropertiesKey : @{}
            }];
            [item addOutput:d->output];
        }
    }
    if (reusePlayer) {
        if (captionsChanged) {
            d->refreshCaption();
            emit frameChanged();
        }
        if (!d->playing) {
            // The paused player can still deliver a buffered image from the preceding composition.
            d->strictStartupSeek = true;
            d->requestedStill = false;
            d->pendingFrame.start();
            d->timer.start();
            tick();
        }
        return;
    }
    [d->player replaceCurrentItemWithPlayerItem:item];
    if (!preservePreviewFrame || !item) {
        d->adoptFrame(nullptr);
        emit frameChanged();
    } else if (captionsChanged && !previewSize().isEmpty()) {
        d->refreshCaption();
        emit frameChanged();
    }
    if (d->duration != t.duration) {
        d->duration = t.duration;
        emit durationChanged();
    }
    if (!item && d->playing) {
        d->playing = false;
        emit playingChanged();
    }
    seek(std::min(d->position, d->duration));
    if (resume && item)
        [d->player play];
}
void MediaEngine::hoverPreview(qint64 timeMs) {
    if (!d->hoverGenerator || d->playing || d->duration <= 0)
        return;
    if (timeMs < 0 || timeMs >= d->duration) {
        clearHoverPreview();
        return;
    }
    qint64 frame = timeMs * d->fps / 1000;
    if (frame == d->hoverTarget)
        return;
    d->hoverTarget = frame;
    if (const auto *saved = d->recentHoverFrames.object(frame)) {
        d->hoverTimer.stop();
        d->hoverImage = *saved;
        d->hoverDecoded = frame;
        d->refreshCaption();
        emit frameChanged();
        emit hoverPositionChanged();
        emit hoverFrameReady(milliseconds(CMTimeMake(frame, d->fps)));
    } else if (!d->hoverInFlight && !d->hoverTimer.isActive()) {
        const int delay = scrubbing() ? 0 : d->lastHoverDecode.isValid() ? qMax<qint64>(0, 24 - d->lastHoverDecode.elapsed()) : 8;
        d->hoverTimer.start(delay);
    }
}
void MediaEngine::clearHoverPreview() {
    if (d->hoverTarget < 0)
        return;
    d->hoverTarget = d->hoverDecoded = -1;
    ++d->hoverGeneration;
    d->hoverTimer.stop();
    [d->hoverGenerator cancelAllCGImageGeneration];
    d->hoverInFlight = false;
    if (!d->hoverImage.isNull()) {
        d->hoverImage = {};
        d->refreshCaption();
        emit hoverPositionChanged();
        emit frameChanged();
    }
}
void MediaEngine::decodeHover() {
    const auto frame = d->hoverTarget;
    if (!d->hoverGenerator || d->hoverInFlight || frame < 0 || frame == d->hoverDecoded)
        return;
    d->hoverInFlight = true;
    d->lastHoverDecode.start();
    const auto delivery = d->hoverDelivery;
    QPointer<MediaEngine> self(this);
    auto generation = d->hoverGeneration;
    auto at = CMTimeMake(frame, d->fps);
    [d->hoverGenerator
        generateCGImagesAsynchronouslyForTimes:@[ [NSValue valueWithCMTime:at] ]
                             completionHandler:^(CMTime, CGImageRef image, CMTime,
                                                 AVAssetImageGeneratorResult status, NSError *) {
                               auto result =
                                   status == AVAssetImageGeneratorSucceeded ? qtImage(image) : QImage{};
                               std::lock_guard lock(delivery->mutex);
                               auto *target = delivery->target;
                               if (!target)
                                   return;
                               // Qt offscreen dispatchers need not drain Apple's
                               // main dispatch queue. The receiver context owns
                               // the queued event and discards it on destruction.
                               QMetaObject::invokeMethod(target, [self, generation, frame, at, result] {
                                 if (!self || self->d->hoverGeneration != generation)
                                     return;
                                 auto &state = *self->d;
                                 state.hoverInFlight = false;
                                 if (!result.isNull()) {
                                     state.recentHoverFrames.insert(frame, new QImage(result),
                                         qMax<qsizetype>(1, (result.sizeInBytes() + 1023) / 1024));
                                     if (state.hoverTarget != state.hoverDecoded) {
                                         state.hoverImage = result;
                                         state.hoverDecoded = frame;
                                         state.refreshCaption();
                                         emit self->frameChanged();
                                         emit self->hoverPositionChanged();
                                         emit self->hoverFrameReady(milliseconds(at));
                                     }
                                 }
                                 if (state.hoverTarget != frame && state.hoverTarget != state.hoverDecoded)
                                     state.hoverTimer.start(self->scrubbing() ? 0 : qMax<qint64>(0, 24 - state.lastHoverDecode.elapsed()));
                               }, Qt::QueuedConnection);
                             }];
}
void MediaEngine::updateScrubPosition(qint64 position) {
    if (d->pendingFrame.isValid()) {
        d->pendingFrame.invalidate();
        ++d->seekSerial;
        d->seeking = false;
        [d->stills cancelAllCGImageGeneration];
    }
    if (d->position != position) {
        d->position = position;
        emit positionChanged();
    }
}
void MediaEngine::commitScrubPosition(qint64 position, bool resume) {
    if (!d->hoverImage.isNull()) {
        d->adoptFrame(nullptr);
        d->videoFrameTime = hoverPositionMs();
        d->frame = d->hoverImage;
    }
    seek(position);
    if (resume && !playing()) playPause();
}
void MediaEngine::seek(qint64 pos) {
    clearHoverPreview();
    pos = std::clamp<qint64>(pos, 0, d->duration);
    if (d->position != pos) {
        d->position = pos;
        emit positionChanged();
    }
    if (!d->player.currentItem)
        return;
    d->timer.start();
    d->seeking = true;
    ++d->playbackRecovery;
    d->playbackRecoveryPending = false;
    [d->playbackStills cancelAllCGImageGeneration];
    d->lastPlaybackFrame.start();
    d->strictStartupSeek =
        pos > 0 && (d->player.currentItem.status != AVPlayerItemStatusReadyToPlay || previewSize().isEmpty());
    if (d->requestedStill)
        [d->stills cancelAllCGImageGeneration];
    d->requestedStill = false;
    d->pendingFrame.start();
    quint64 serial = ++d->seekSerial;
    QPointer<MediaEngine> guard(this);
    // The exclusive end has no image. Scrubbing there displays the last actual sample.
    CMTime target = ms(std::min(pos, std::max<qint64>(0, d->duration - 1)));
    [d->player seekToTime:target
          toleranceBefore:kCMTimeZero
           toleranceAfter:kCMTimeZero
        completionHandler:^(BOOL) {
          dispatch_async(dispatch_get_main_queue(), ^{
            if (guard && guard->d->seekSerial == serial) {
                guard->d->seeking = false;
                guard->tick();
            }
          });
        }];
}
void MediaEngine::playPause() {
    if (timelinePreparing) return;
    clearHoverPreview();
    if (!d->player.currentItem || d->failed)
        return;
    d->timer.start();
    if (d->playing)
        [d->player pause];
    else {
        if (d->position >= d->duration - 1)
            seek(0);
        [d->player play];
        d->lastPlaybackFrame.start();
    }
    d->playing = !d->playing;
    if (!d->playing && d->playbackRecoveryPending) {
        ++d->playbackRecovery;
        d->playbackRecoveryPending = false;
        [d->playbackStills cancelAllCGImageGeneration];
    }
    emit playingChanged();
}
void MediaEngine::stop() {
    [d->player pause];
    if (d->playing) {
        d->playing = false;
        emit playingChanged();
    }
    seek(0);
}
void MediaEngine::tick() {
    @autoreleasepool {
        if (d->session) {
            if (const auto trace = d->exportTrace) {
                const qint64 now = trace->clock.elapsed();
                const int status = int(d->session.status);
                if (d->exportTraceLastTick < 0 || now - d->exportTraceLastTick >= 1000 ||
                    status != d->exportTraceLastStatus) {
                    auto fields = nativeExportState(d->session, d->exportTraceStaging);
                    fields.insert("sincePreviousSampleMs", d->exportTraceLastTick < 0 ?
                        qint64(0) : now - d->exportTraceLastTick);
                    trace->phase("gui_sample", fields);
                    d->exportTraceLastTick = now;
                    d->exportTraceLastStatus = status;
                }
            }
            double progress = d->session.progress;
            if (progress != d->progress) {
                d->progress = progress;
                emit exportChanged();
            }
        }
        AVPlayerItem *item = d->player.currentItem;
        if (!item) {
            if (!d->session)
                d->timer.stop();
            return;
        }
        if (item.status == AVPlayerItemStatusFailed) {
            if (!d->failed) {
                d->failed = true;
                if (d->playing) {
                    d->playing = false;
                    emit playingChanged();
                }
                emit mediaError(errorText(item.error));
            }
            return;
        }
        if (!d->playing && !d->pendingFrame.isValid()) {
            // A late AVPlayer seek completion cannot replace a validated paused frame.
            if (!d->session)
                d->timer.stop();
            return;
        }
        bool pendingSeek = !d->playing && d->pendingFrame.isValid();
        if ((d->seeking || item.status != AVPlayerItemStatusReadyToPlay) && !pendingSeek)
            return;
        CMTime time =
            pendingSeek ? ms(std::min(d->position, std::max<qint64>(0, d->duration - 1))) : item.currentTime;
        if (d->playing) {
            qint64 position = std::clamp<qint64>(milliseconds(time), 0, d->duration);
            if (position != d->position) {
                d->position = position;
                emit positionChanged();
            }
            if (position >= d->duration) {
                d->playing = false;
                emit playingChanged();
            }
        }
        CVPixelBufferRef buffer = nullptr;
        CMTime outputTime = time;
        CMTime displayTime = kCMTimeInvalid;
        if (d->playing && d->player.rate > 0) {
            const CMTime display = [d->output itemTimeForHostTime:CACurrentMediaTime()];
            if (CMTIME_IS_NUMERIC(display) && std::abs(CMTimeGetSeconds(CMTimeSubtract(display, time))) < .25)
                outputTime = display;
        }
        if (!d->seeking && item.status == AVPlayerItemStatusReadyToPlay &&
            !(pendingSeek && d->strictStartupSeek) && [d->output hasNewPixelBufferForItemTime:outputTime]) {
            buffer = [d->output copyPixelBufferForItemTime:outputTime itemTimeForDisplay:&displayTime];
            if (pendingSeek && buffer) {
                // Do not mistake a delayed initial frame for the most recent scrub.
                double age = CMTimeGetSeconds(CMTimeSubtract(time, displayTime));
                if (!std::isfinite(age) || age < -.002 || age > 1.0 / d->fps + .002) {
                    CVPixelBufferRelease(buffer);
                    buffer = nullptr;
                }
            }
        }
        if (!buffer) {
            if (d->playing && !d->seeking && d->playbackStills && !d->playbackRecoveryPending &&
                d->lastPlaybackFrame.elapsed() >= 180) {
                d->playbackRecoveryPending = true;
                const auto serial = d->playbackRecovery;
                const CMTime exact = CMTimeConvertScale(time, d->fps, kCMTimeRoundingMethod_RoundTowardZero);
                QPointer<MediaEngine> guard(this);
                [d->playbackStills generateCGImagesAsynchronouslyForTimes:@[[NSValue valueWithCMTime:exact]]
                    completionHandler:^(CMTime, CGImageRef image, CMTime, AVAssetImageGeneratorResult status, NSError *) {
                        const QImage frame = status == AVAssetImageGeneratorSucceeded ? qtImage(image) : QImage{};
                        dispatch_async(dispatch_get_main_queue(), ^{
                            if (!guard || guard->d->playbackRecovery != serial) return;
                            guard->d->playbackRecoveryPending = false;
                            if (!guard->d->playing || guard->d->lastPlaybackFrame.elapsed() < 180) return;
                            if (!frame.isNull()) {
                                guard->d->adoptFrame(nullptr);
                                guard->d->frame = frame;
                                guard->d->presentAt(milliseconds(exact));
                                emit guard->frameChanged();
                            } else {
                                guard->d->lastPlaybackFrame.restart();
                            }
                        });
                    }];
            }
            // A paused AVPlayerItemVideoOutput can omit a notification when seeking into
            // a constant-frame gap. Decode that exact composition frame independently.
            if (!d->playing && d->pendingFrame.isValid() &&
                (d->strictStartupSeek || d->pendingFrame.elapsed() >= 100) && !d->requestedStill) {
                d->requestedStill = true;
                quint64 serial = d->seekSerial;
                QPointer<MediaEngine> guard(this);
                CMTime exact = CMTimeConvertScale(time, d->fps, kCMTimeRoundingMethod_RoundTowardZero);
                [d->stills
                    generateCGImagesAsynchronouslyForTimes:@[ [NSValue valueWithCMTime:exact] ]
                                         completionHandler:^(CMTime, CGImageRef image, CMTime,
                                                             AVAssetImageGeneratorResult status,
                                                             NSError *failure) {
                                           QImage frame = status == AVAssetImageGeneratorSucceeded
                                                              ? qtImage(image)
                                                              : QImage{};
                                           NSString *message = failure.localizedDescription;
                                           dispatch_async(dispatch_get_main_queue(), ^{
                                             if (!guard || guard->d->seekSerial != serial ||
                                                 !guard->d->pendingFrame.isValid())
                                                 return;
                                             guard->d->pendingFrame.invalidate();
                                             if (!frame.isNull()) {
                                                 guard->d->adoptFrame(nullptr);
                                                 guard->d->frame = frame;
                                                 guard->d->presentAt(milliseconds(exact));
                                                 emit guard->frameChanged();
                                             } else if (message)
                                                 emit guard->mediaError(QString::fromNSString(message));
                                             if (!guard->d->playing && !guard->d->session)
                                                 guard->d->timer.stop();
                                           });
                                         }];
            }
            if (!d->playing && !d->pendingFrame.isValid() && !d->session)
                d->timer.stop();
            return;
        }
        d->adoptFrame(buffer);
        d->presentAt(milliseconds(CMTIME_IS_NUMERIC(displayTime) ? displayTime : time));
        d->lastPlaybackFrame.restart();
        d->pendingFrame.invalidate();
        emit frameChanged();
        if (!d->playing && !d->session)
            d->timer.stop();
    }
}

QJsonObject MediaEngine::probe(const QString &path) {
    @autoreleasepool {
        QFileInfo file(path);
        QString kind = "other";
        qint64 duration = 0;
        QSize size;
        double fps = 0;
        bool hasAudio = false;
        int audioStream = -1;
        const QString extension = file.suffix().toLower();
        if (QStringList{"srt", "vtt", "ass", "ssa"}.contains(extension))
            kind = "subtitle";
        else if (QStringList{"txt", "md"}.contains(extension))
            kind = "text";
        else if (file.isFile()) {
            AVURLAsset *source = [AVURLAsset URLAssetWithURL:fileURL(path)
                                                     options:@{
                                                         AVURLAssetPreferPreciseDurationAndTimingKey : @YES
                                                     }];
            hasAudio = preferredAudio(source, &audioStream) != nil;
            AVAssetTrack *video = [source tracksWithMediaType:AVMediaTypeVideo].firstObject;
            if (video) {
                kind = "video";
                fps = video.nominalFrameRate;
                CGRect bounds = CGRectApplyAffineTransform(
                    CGRectMake(0, 0, video.naturalSize.width, video.naturalSize.height),
                    video.preferredTransform);
                size = QSize(qRound(bounds.size.width), qRound(bounds.size.height));
            } else if (hasAudio)
                kind = "audio";
            else {
                CIImage *image = [CIImage imageWithContentsOfURL:fileURL(path)
                                                         options:@{
                                                             kCIImageApplyOrientationProperty : @YES
                                                         }];
                if (image) {
                    kind = "image";
                    size = QSize(qRound(image.extent.size.width), qRound(image.extent.size.height));
                }
            }
            if (kind == "video" || kind == "audio")
                duration = milliseconds(source.duration);
            // Some fragmented MP4s advertise a second, empty span after
            // the last frame. Do not sample it or include it in new clips.
            // Keep intentional retiming, edits and audio tails intact.
            if (video && !hasAudio && duration > 1000 && video.segments.count == 1) {
                const auto mapping = video.segments.firstObject.timeMapping;
                if (CMTimeCompare(mapping.source.duration, mapping.target.duration) == 0 &&
                    CMTimeCompare(mapping.target.start, kCMTimeZero) == 0) {
                    AVSampleCursor *last = [video makeSampleCursorWithPresentationTimeStamp:source.duration];
                    if (last && milliseconds(last.currentSampleDuration) > 0) {
                        const auto end = milliseconds(CMTimeAdd(last.presentationTimeStamp, last.currentSampleDuration));
                        if (end > 0 && duration - end > 1000) duration = end;
                    }
                }
            }
        }
        return {{"name", file.fileName()},
                {"path", file.absoluteFilePath()},
                {"kind", kind},
                {"hasAudio", hasAudio},
                {"audioStream", audioStream},
                {"durationMs", duration},
                {"fps", fps},
                {"width", std::max(0, size.width())},
                {"height", std::max(0, size.height())}};
    }
}
QList<QImage> MediaEngine::reviewFrames(const QJsonObject &document, const QList<qint64> &times, int longEdge) {
    @autoreleasepool {
        const auto timeline = build(document, true);
        if (!timeline.error.isEmpty() || !timeline.composition) return {};
        AVAssetImageGenerator *generator = [AVAssetImageGenerator assetImageGeneratorWithAsset:timeline.composition];
        generator.videoComposition = timeline.video;
        generator.maximumSize = CGSizeMake(longEdge, longEdge);
        const auto tolerance = CMTimeMake(1, qBound(1, document["fps"].toInt(30), 120));
        generator.requestedTimeToleranceBefore = tolerance;
        generator.requestedTimeToleranceAfter = tolerance;
        QList<QImage> frames;
        for (const auto at : times) {
            CGImageRef image = [generator copyCGImageAtTime:ms(at) actualTime:nullptr error:nil];
            frames.append(qtImage(image));
            if (image) CGImageRelease(image);
        }
        return frames;
    }
}
QImage MediaEngine::sourceVideoFrame(const QString &path, qint64 atMs, int edge) {
    @autoreleasepool {
        AVURLAsset *asset = [AVURLAsset URLAssetWithURL:fileURL(path) options:nil];
        AVAssetImageGenerator *generator = [AVAssetImageGenerator assetImageGeneratorWithAsset:asset];
        generator.appliesPreferredTrackTransform = YES;
        generator.maximumSize = CGSizeMake(edge, edge);
        generator.requestedTimeToleranceBefore = ms(42);
        generator.requestedTimeToleranceAfter = kCMTimeZero;
        CGImageRef image = [generator copyCGImageAtTime:ms(atMs) actualTime:nullptr error:nil];
        const auto result = qtImage(image);
        if (image) CGImageRelease(image);
        return result;
    }
}
bool MediaEngine::thumbnail(const QString &path, const QString &destination) {
    @autoreleasepool {
        AVURLAsset *asset = [AVURLAsset URLAssetWithURL:fileURL(path) options:nil];
        AVAssetImageGenerator *generator = [AVAssetImageGenerator assetImageGeneratorWithAsset:asset];
        generator.appliesPreferredTrackTransform = YES;
        generator.maximumSize = CGSizeMake(480, 480);
        CGImageRef image = [generator copyCGImageAtTime:kCMTimeZero actualTime:nullptr error:nil];
        if (image) {
            NSBitmapImageRep *bitmap = [[NSBitmapImageRep alloc] initWithCGImage:image];
            CGImageRelease(image);
            NSData *data = [bitmap representationUsingType:NSBitmapImageFileTypePNG properties:@{}];
            return [data writeToURL:fileURL(destination) atomically:YES];
        }
        QImageReader reader(path);
        reader.setAutoTransform(true);
        QImage still = reader.read();
        if (still.isNull()) return false;
        const auto scaled = still.scaled(480, 480, Qt::KeepAspectRatio, Qt::SmoothTransformation);
        return DerivedImage::previewPixels(scaled).save(destination, "PNG");
    }
}
namespace {
void readPeaks(AVAsset *asset, AVAssetTrack *audio, CMTimeRange range, QList<float> &peaks, double duration,
               int fixedBin) {
    @autoreleasepool {
        NSError *error = nil;
        AVAssetReader *reader = [[AVAssetReader alloc] initWithAsset:asset error:&error];
        auto out = [[AVAssetReaderTrackOutput alloc] initWithTrack:audio
                                                    outputSettings:@{
                                                        AVFormatIDKey : @(kAudioFormatLinearPCM),
                                                        AVSampleRateKey : @8000,
                                                        AVNumberOfChannelsKey : @1,
                                                        AVLinearPCMBitDepthKey : @16,
                                                        AVLinearPCMIsFloatKey : @NO,
                                                        AVLinearPCMIsBigEndianKey : @NO,
                                                        AVLinearPCMIsNonInterleaved : @NO
                                                    }];
        if (!reader || ![reader canAddOutput:out])
            return;
        out.alwaysCopiesSampleData = NO;
        [reader addOutput:out];
        reader.timeRange = range;
        if (![reader startReading])
            return;
        CMSampleBufferRef sample;
        while ((sample = [out copyNextSampleBuffer])) {
            CMBlockBufferRef block = CMSampleBufferGetDataBuffer(sample);
            if (block) {
                size_t size = CMBlockBufferGetDataLength(block);
                QByteArray storage;
                size_t contiguous = 0;
                char *data = nullptr;
                if (CMBlockBufferGetDataPointer(block, 0, &contiguous, nullptr, &data) !=
                        kCMBlockBufferNoErr ||
                    contiguous < size) {
                    storage.resize(qsizetype(size));
                    if (CMBlockBufferCopyDataBytes(block, 0, size, storage.data()) == kCMBlockBufferNoErr)
                        data = storage.data();
                    else
                        data = nullptr;
                }
                auto *samples = reinterpret_cast<const qint16 *>(data);
                const double first = CMTimeGetSeconds(CMSampleBufferGetPresentationTimeStamp(sample));
                for (size_t i = 0; samples && i < size / sizeof(qint16); ++i) {
                    int bin = fixedBin >= 0 ? fixedBin
                                            : std::clamp(int((first + i / 8000.0) / duration * peaks.size()),
                                                         0, int(peaks.size() - 1));
                    float peak = std::abs(int(samples[i])) / 32768.0f;
                    peaks[bin] = std::max(peaks[bin], peak);
                }
            }
            CFRelease(sample);
        }
    }
}
} // namespace

QString MediaEngine::proxyFilePath(const QString &path, const QString &cacheDir) {
    return QDir(cacheDir).filePath("proxy-v1/" + mediaIdentity(QFileInfo(path)) + ".mp4");
}

QString MediaEngine::makeProxy(const QString &path, const QString &cacheDir,
                              const std::shared_ptr<std::atomic_bool> &cancel, bool *sourceHasAudio,
                              const std::function<void(int)> &progress) {
    @autoreleasepool {
        auto fail = [](NSString *reason, NSError *error = nil) {
            QString message = QString::fromNSString(reason);
            if (error)
                message += QStringLiteral("：") + errorText(error);
            throw std::runtime_error(message.toStdString());
        };
        QFileInfo file(path);
        if (!file.isFile() || cacheDir.isEmpty())
            fail(@"预览代理需要有效的本地源文件和缓存目录");
        QDir cache(QDir(cacheDir).filePath("proxy-v1"));
        if (!cache.mkpath("."))
            fail(@"无法创建预览代理目录");
        const QString target = proxyFilePath(path, cacheDir);
        QFile lock(target + ".lock");
        if (!lock.open(QIODevice::ReadWrite))
            fail(@"无法锁定预览代理文件");
        while (::flock(lock.handle(), LOCK_EX | LOCK_NB) != 0) {
            if (errno != EWOULDBLOCK && errno != EINTR)
                fail(@"无法锁定预览代理文件");
            if (cancel && cancel->load())
                fail(@"代理任务已暂停");
            QThread::msleep(40);
        }
        auto openAsset = [](const QString &p) {
            return [AVURLAsset URLAssetWithURL:fileURL(p)
                                       options:@{
                                           AVURLAssetPreferPreciseDurationAndTimingKey : @YES
                                       }];
        };
        AVURLAsset *source = openAsset(path);
        if (sourceHasAudio)
            *sourceHasAudio = [source tracksWithMediaType:AVMediaTypeAudio].count > 0;
        AVAssetTrack *video = [source tracksWithMediaType:AVMediaTypeVideo].firstObject;
        if (!video)
            fail(@"素材没有可生成代理的视频轨");
        auto valid = [&](const QString &p) {
            return QFileInfo::exists(p) &&
                   matchingProxy(video, [openAsset(p) tracksWithMediaType:AVMediaTypeVideo].firstObject);
        };
        if (valid(target))
            return target;
        NSString *suffix = NSUUID.UUID.UUIDString;
        const QString prefix = "." + QFileInfo(target).baseName() + ".partial-";
        for (const auto &abandoned : cache.entryList({prefix + "*.mp4"}, QDir::Files | QDir::Hidden))
            QFile::remove(cache.filePath(abandoned));
        QString staging = cache.filePath(prefix + QString::fromNSString(suffix) + ".mp4");
        auto cleanup = qScopeGuard([&] { QFile::remove(staging); });
        NSError *error = nil;
        AVAssetReader *reader = [[AVAssetReader alloc] initWithAsset:source error:&error];
        if (!reader)
            fail(@"无法打开代理源文件", error);
        AVAssetReaderTrackOutput *out = [[AVAssetReaderTrackOutput alloc]
             initWithTrack:video
            outputSettings:@{
                (id)kCVPixelBufferPixelFormatTypeKey : @(kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange)
            }];
        out.alwaysCopiesSampleData = NO;
        if (![reader canAddOutput:out])
            fail(@"无法创建视频解码器");
        [reader addOutput:out];
        AVAssetWriter *writer = [[AVAssetWriter alloc] initWithURL:fileURL(staging)
                                                          fileType:AVFileTypeMPEG4
                                                             error:&error];
        if (!writer)
            fail(@"无法创建代理文件", error);
        double scale = std::min(1.0, 1280.0 / std::max(video.naturalSize.width, video.naturalSize.height));
        int w = std::max(2, qRound(video.naturalSize.width * scale / 2) * 2);
        int h = std::max(2, qRound(video.naturalSize.height * scale / 2) * 2);
        double fps = std::clamp<double>(video.nominalFrameRate, 1, 120);
        int bitrate = std::clamp<int>(int(w * h * fps * .22), 500000, 14000000);
        auto input = [AVAssetWriterInput assetWriterInputWithMediaType:AVMediaTypeVideo
                                                        outputSettings:@{
                                                            AVVideoCodecKey : AVVideoCodecTypeH264,
                                                            AVVideoWidthKey : @(w),
                                                            AVVideoHeightKey : @(h),
                                                            AVVideoScalingModeKey : AVVideoScalingModeResize,
                                                            AVVideoCompressionPropertiesKey : @{
                                                                AVVideoAverageBitRateKey : @(bitrate),
                                                                AVVideoMaxKeyFrameIntervalKey : @1,
                                                                AVVideoAllowFrameReorderingKey : @NO
                                                            }
                                                        }];
        // No asset or track tag dictionary belongs in a decoded preview.
        writer.metadata = @[];
        input.metadata = @[];
        auto transform = video.preferredTransform;
        transform.tx *= scale;
        transform.ty *= scale;
        input.transform = transform;
        input.mediaTimeScale = video.naturalTimeScale;
        writer.movieTimeScale = video.naturalTimeScale;
        if (![writer canAddInput:input])
            fail(@"无法创建逐帧代理编码器");
        [writer addInput:input];
        if (![writer startWriting])
            fail(@"无法开始代理编码", writer.error);
        if (![reader startReading]) {
            [writer cancelWriting];
            fail(@"无法开始源视频解码", reader.error);
        }
        [writer startSessionAtSourceTime:kCMTimeZero];
        const auto range = video.timeRange;
        const auto seconds = CMTimeGetSeconds(range.duration);
        int lastPercent = -1;
        bool ended = false;
        while (!ended && writer.status == AVAssetWriterStatusWriting) {
            @autoreleasepool {
                if (cancel && cancel->load()) {
                    [reader cancelReading];
                    [writer cancelWriting];
                    fail(@"代理任务已暂停");
                }
                if (!input.readyForMoreMediaData) {
                    QThread::msleep(2);
                    continue;
                }
                CMSampleBufferRef sample = [out copyNextSampleBuffer];
                if (!sample)
                    ended = true;
                else {
                    BOOL ok = [input appendSampleBuffer:sample];
                    if (ok && progress && seconds > 0) {
                        const auto pts = CMSampleBufferGetPresentationTimeStamp(sample);
                        const auto elapsed = CMTimeGetSeconds(CMTimeSubtract(pts, range.start));
                        if (std::isfinite(elapsed)) {
                            const int percent = qBound(0, int(100 * elapsed / seconds), 99);
                            if (percent > lastPercent) { lastPercent = percent; progress(percent); }
                        }
                    }
                    CFRelease(sample);
                    if (!ok)
                        break;
                }
            }
        }
        if (!ended || reader.status != AVAssetReaderStatusCompleted) {
            NSError *failure = writer.error ?: reader.error;
            [reader cancelReading];
            [writer cancelWriting];
            fail(@"代理转码失败", failure);
        }
        [input markAsFinished];
        [writer endSessionAtSourceTime:CMTimeRangeGetEnd(video.timeRange)];
        dispatch_semaphore_t finished = dispatch_semaphore_create(0);
        [writer finishWritingWithCompletionHandler:^{
          dispatch_semaphore_signal(finished);
        }];
        dispatch_semaphore_wait(finished, DISPATCH_TIME_FOREVER);
        if (writer.status != AVAssetWriterStatusCompleted)
            fail(@"代理写入失败", writer.error);
        if (!valid(staging))
            fail(@"代理时间或方向与原片不一致");
        if (::rename(QFile::encodeName(staging).constData(), QFile::encodeName(target).constData()) != 0 &&
            !valid(target))
            fail(@"无法保存预览代理");
        return target;
    }
}

QJsonObject MediaEngine::timelineArtwork(const QString &path, const QString &cacheDir) {
    @autoreleasepool {
        QFileInfo source(path);
        if (!source.isFile() || cacheDir.isEmpty())
            return {};
        QString hash = mediaIdentity(source);
        QDir folder(QDir(cacheDir).filePath("timeline-v1/" + hash));
        if (!folder.mkpath("."))
            return {};
        QString manifest = folder.filePath("art.json");
        QFile stored(manifest);
        if (stored.open(QIODevice::ReadOnly)) {
            const auto cached = QJsonDocument::fromJson(stored.readAll()).object();
            bool valid = cached["waveform"].isArray() && cached["filmstrip"].isArray();
            for (auto image : cached["filmstrip"].toArray())
                valid &= QFileInfo::exists(QUrl(image.toString()).toLocalFile());
            if (valid)
                return cached;
        }
        AVURLAsset *asset = [AVURLAsset URLAssetWithURL:fileURL(path) options:nil];
        double duration = CMTimeGetSeconds(asset.duration);
        if (!std::isfinite(duration) || duration <= 0)
            return {};
        QJsonArray waveform, strip;
        if (AVAssetTrack *track = preferredAudio(asset)) {
            // Short clips get transients from every sample. Long clips use at most 64
            // uniformly spaced 80 ms windows, so PCM work is bounded at about 5 seconds.
            int count = duration <= 30 ? std::clamp(int(std::ceil(duration * 16)), 12, 200) : 64;
            QList<float> peaks(count, 0.0f);
            if (duration <= 30)
                readPeaks(asset, track, CMTimeRangeMake(kCMTimeZero, asset.duration), peaks, duration, -1);
            else {
                for (int i = 0; i < count; ++i) {
                    double center = (i + 0.5) * duration / count;
                    readPeaks(asset, track,
                              CMTimeRangeMake(CMTimeMakeWithSeconds(center - 0.04, 60000), ms(80)), peaks,
                              duration, i);
                }
            }
            for (float peak : peaks)
                waveform.append(qRound(peak * 1000) / 1000.0);
        }
        if ([asset tracksWithMediaType:AVMediaTypeVideo].count) {
            AVAssetImageGenerator *generator = [AVAssetImageGenerator assetImageGeneratorWithAsset:asset];
            generator.appliesPreferredTrackTransform = YES;
            generator.maximumSize = CGSizeMake(192, 108);
            int count = std::clamp(int(std::ceil(duration)), 2, 8);
            CMTime tolerance = CMTimeMakeWithSeconds(std::min(1.0, duration / count / 3), 600);
            generator.requestedTimeToleranceBefore = tolerance;
            generator.requestedTimeToleranceAfter = tolerance;
            for (int i = 0; i < count; ++i) {
                CMTime at = CMTimeMakeWithSeconds((i + 0.5) * duration / count, 60000);
                CGImageRef image = [generator copyCGImageAtTime:at actualTime:nullptr error:nil];
                if (!image)
                    continue;
                NSBitmapImageRep *rep = [[NSBitmapImageRep alloc] initWithCGImage:image];
                CGImageRelease(image);
                NSData *bytes = [rep representationUsingType:NSBitmapImageFileTypeJPEG
                                                  properties:@{
                                                      NSImageCompressionFactor : @0.75
                                                  }];
                QString target = folder.filePath(QString("frame-%1.jpg").arg(i));
                if ([bytes writeToURL:fileURL(target) atomically:YES])
                    strip.append(QUrl::fromLocalFile(target).toString(QUrl::FullyEncoded));
            }
        }
        QJsonObject result{{"waveform", waveform}, {"filmstrip", strip}};
        QSaveFile cache(manifest);
        if (cache.open(QIODevice::WriteOnly)) {
            cache.write(QJsonDocument(result).toJson(QJsonDocument::Compact));
            cache.commit();
        }
        return result;
    }
}

void MediaEngine::exportProject(const QJsonObject &doc, const QString &path) {
    exportProjectImpl(doc, path, {});
}

void MediaEngine::exportProjectImpl(const QJsonObject &doc, const QString &path, ExportCompletion completion,
                                    std::shared_ptr<ManualSavedOutputMac::Capture> capture) {
    const std::shared_ptr<const NativeExportTrace> trace =
        qEnvironmentVariableIntValue("ANTCUT_NATIVE_EXPORT_TRACE") == 1 ?
        std::make_shared<NativeExportTrace>() : nullptr;
    // Silence by default; opt-in runs use a private diagnostic sink.
    if (trace) trace->phase("entered", {{"projectId", Diagnostics::id(doc.value("id"))},
        {"clipCount", doc.value("clips").toArray().size()}, {"revision", doc.value("revision").toInteger()}});
    if (d->session) {
        if (trace) trace->phase("rejected_busy");
        const auto error = QStringLiteral("已有视频正在导出");
        if (completion)
            completion({}, error); // Do not send this refusal to the active run.
        else
            emit mediaError(error);
        return;
    }
    const bool owned = bool(completion);
    if (capture && (!owned || d->manualSavedOutputStop.lock() != capture ||
                    capture->binding().destination != path || !capture->active())) {
        capture->abandon();
        capture.reset(); // Ordinary export still has exactly its original outcome.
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
    QFileInfo target(path);
    if (path.isEmpty() || target.exists() || !target.dir().exists()) {
        if (trace) trace->phase("rejected_destination");
        complete({}, QStringLiteral("请选择有效的空闲输出文件名"));
        return;
    }
    auto bounded = doc;
    Edit::trimFilmTail(bounded);
    if (trace) trace->phase("build_enter");
    Timeline t = build(bounded);
    if (trace) trace->phase("build_return", {{"composition", t.composition != nil},
        {"reason", t.error.isEmpty() ? QString{} : Diagnostics::errorCode(t.error)}});
    if (!t.error.isEmpty() || !t.composition) {
        complete({}, t.error.isEmpty() ? QStringLiteral("请先添加时间线片段") : t.error);
        return;
    }
    const auto exportRange = bounded["exportRange"].toObject();
    const auto duration = Edit::filmEnd(bounded);
    const auto start = qBound<qint64>(0, exportRange["inMs"].toInteger(), duration);
    const auto end = qBound<qint64>(0, exportRange["outMs"].toInteger(duration), duration);
    if (end <= start) {
        if (trace) trace->phase("rejected_range");
        complete({}, QStringLiteral("时间线选区为空，请调整入点或出点"));
        return;
    }
    const auto selectedRange = CMTimeRangeMake(ms(start), ms(end - start));
    std::shared_ptr<QTemporaryDir> audioPadding;
    qsizetype audioGaps = 0;
    QElapsedTimer paddingClock;
    if (trace) paddingClock.start();
    if (!padSelectedExportAudio(t, selectedRange, audioPadding, audioGaps)) {
        if (trace) trace->phase("audio_padding_failed", {{"reason", Diagnostics::errorCode(t.error)}});
        complete({}, t.error);
        return;
    }
    if (trace) trace->phase("audio_padding_ready", {{"gapCount", audioGaps},
        {"preparedMs", paddingClock.elapsed()}, {"scratchBytes", audioPadding ?
            QFileInfo(audioPadding->filePath("padding.caf")).size() : qint64(0)}});
    if (trace) trace->phase("session_create_enter");
    AVAssetExportSession *session =
        [[AVAssetExportSession alloc] initWithAsset:t.composition
                                         presetName:AVAssetExportPresetHighestQuality];
    if (!session || ![session.supportedFileTypes containsObject:AVFileTypeMPEG4]) {
        if (trace) trace->phase("session_unavailable");
        complete({}, QStringLiteral("系统无法创建 MP4 编码器"));
        return;
    }
    QString staging =
        target.dir().absoluteFilePath(".ant-" + QUuid::createUuid().toString(QUuid::WithoutBraces) + ".mp4");
    session.outputURL = fileURL(staging);
    session.outputFileType = AVFileTypeMPEG4;
    // Filter transferred identifying items (including location), not the
    // playback metadata or the composition's authored picture and sound.
    session.metadataItemFilter = [AVMetadataItemFilter metadataItemFilterForSharing];
    session.videoComposition = t.video;
    session.audioMix = t.audio;
    session.timeRange = selectedRange;
    session.shouldOptimizeForNetworkUse = YES;
    d->timer.start();
    d->session = session;
    d->exportTrace = trace;
    if (trace) {
        d->exportTraceStaging = staging;
        d->exportTraceLastTick = -1;
        d->exportTraceLastStatus = -1;
        trace->phase("session_ready", nativeExportState(session, staging));
    }
    const auto deliver = [guard, session, trace, complete](const QString &output, const QString &error) {
        if (!guard || guard->d->session != session)
            return;
        guard->d->progress = error.isEmpty() ? 1 : 0;
        guard->d->session = nil;
        guard->d->exportTrace.reset();
        guard->d->exportTraceStaging.clear();
        emit guard->exportChanged();
        if (trace) trace->phase("gui_changed_return");
        complete(output, error);
        if (trace) trace->phase("gui_finished_return", {{"success", error.isEmpty()}});
    };
    d->progress = 0;
    using Dispatch = Impl::ManualExportDispatch;
    if (owned)
        d->manualExportDispatch = Dispatch::Waiting;
    emit exportChanged();
    if (!guard)
        return;
    if (owned) {
        const bool cancelled = d->manualExportDispatch == Dispatch::Cancelled;
        d->manualExportDispatch = Dispatch::Inactive;
        if (cancelled) {
            // Nothing was dispatched; do not touch the uncreated stage path.
            if (audioPadding)
                audioPadding->remove();
            if (trace) trace->phase("cancelled_before_dispatch");
            deliver({}, QStringLiteral("导出已取消"));
            return;
        }
    }
    const QString destination = target.absoluteFilePath();
    if (trace) trace->phase("dispatch_enter");
    [session exportAsynchronouslyWithCompletionHandler:^{
      // Retain the isolated source until AVFoundation has finished reading
      // every inserted sample (success, failure or cancellation).
      if (trace) trace->phase("callback_enter", nativeExportState(session, staging));
      if (audioPadding) {
          const bool removed = audioPadding->remove();
          if (trace) trace->phase("audio_padding_cleanup", {{"removed", removed}});
      }
      QString error;
      if (session.status == AVAssetExportSessionStatusCancelled)
          error = QStringLiteral("导出已取消");
      else if (session.status != AVAssetExportSessionStatusCompleted)
          error = errorText(session.error);
      else if (audioPadding && !paddedAudioCoverageCurrent(staging, selectedRange.duration)) {
          error = QStringLiteral("导出音频时长待核对");
          if (trace) trace->phase("audio_padding_output_invalid");
      } else {
          const QByteArray from = QFile::encodeName(staging), to = QFile::encodeName(destination);
          // Atomic exclusive rename also works on writable volumes without hard links.
          if (trace) trace->phase("publish_enter");
          if (capture)
              capture->observeBeforeRename(staging, destination);
          const int renamed = ::renamex_np(from.constData(), to.constData(), RENAME_EXCL);
          const int renameError = renamed == 0 ? 0 : errno;
          int linked = -1, linkError = 0;
          if (renamed != 0) {
              linked = ::link(from.constData(), to.constData());
              linkError = linked == 0 ? 0 : errno;
              if (linked != 0)
                  error = QStringLiteral("保存导出文件失败：%1").arg(QString::fromLocal8Bit(strerror(linkError)));
          }
          if (capture)
              capture->observeRenameResult(renamed == 0);
          if (trace) trace->phase("publish_return", {{"renameSucceeded", renamed == 0},
              {"renameErrno", renameError}, {"linkAttempted", renamed != 0}, {"linkSucceeded", linked == 0},
              {"linkErrno", linkError}, {"destinationPresent", QFileInfo(destination).isFile()},
              {"destinationBytes", QFileInfo(destination).size()}});
      }
      if (session.status != AVAssetExportSessionStatusCompleted && error.isEmpty())
          error = QStringLiteral("系统未完成导出");
      if (capture && !error.isEmpty()) {
          if (session.status == AVAssetExportSessionStatusCancelled)
              capture->revoke();
          else
              capture->abandon();
      }
      QFile::remove(staging);
      if (trace) trace->phase("queue_enter", {{"reason", error.isEmpty() ? QString{} : Diagnostics::errorCode(error)},
          {"stagingRemaining", QFileInfo::exists(staging)}});
      const bool queued = QMetaObject::invokeMethod(QCoreApplication::instance(), [guard, error, destination, trace, deliver] {
        if (trace) trace->phase("gui_delivery", {{"engineAlive", bool(guard)}});
        deliver(error.isEmpty() ? destination : QString{}, error);
      }, Qt::QueuedConnection);
      if (capture && !queued)
          capture->abandon();
      if (trace) trace->phase("queue_return", {{"queued", queued}});
    }];
    if (trace) trace->phase("dispatch_return");
}
bool MediaEngine::armManualSavedOutputStop(
    const std::shared_ptr<ManualSavedOutputMac::Capture> &capture) noexcept {
    if (!capture || !d->manualSavedOutputStop.expired())
        return false;
    d->manualSavedOutputStop = capture;
    return true;
}
void MediaEngine::disarmManualSavedOutputStop(
    const std::shared_ptr<ManualSavedOutputMac::Capture> &capture) noexcept {
    if (capture && d->manualSavedOutputStop.lock() == capture)
        d->manualSavedOutputStop.reset();
}
void MediaEngine::cancelExport() {
    // Also works after d->session is cleared, before or during private readback.
    // No signal/user callback is emitted by this revocation.
    if (const auto capture = d->manualSavedOutputStop.lock())
        capture->revoke();
    if (const auto trace = d->exportTrace) trace->phase("cancel_requested");
    using Dispatch = Impl::ManualExportDispatch;
    if (d->manualExportDispatch != Dispatch::Inactive) {
        d->manualExportDispatch = Dispatch::Cancelled;
        return;
    }
    [d->session cancelExport];
}
void registerMediaTypes() {
    Sticker::registerTypes();
    registerSourcePreviewTypes();
    qmlRegisterAnonymousType<MediaEngine>("Ant.Media", 1);
    qmlRegisterType<PreviewSurface>("Ant.Media", 1, 0, "PreviewSurface");
}

#include "mediaengine.moc"
