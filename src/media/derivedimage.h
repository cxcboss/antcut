#pragma once
#include <QColorSpace>
#include <QImage>

namespace DerivedImage {
// Rewrap the already oriented pixels, never the source text dictionary
// (including XMP). copy() breaks the borrowed-buffer lifetime before return.
inline QImage previewPixels(const QImage &image) {
    if (image.isNull()) return {};
    const QImage view(image.constBits(), image.width(), image.height(), image.bytesPerLine(), image.format());
    auto result = view.copy();
    if (result.isNull()) return {};
    if (image.colorCount()) result.setColorTable(image.colorTable());
    result.setColorSpace(image.colorSpace());
    result.setDevicePixelRatio(image.devicePixelRatio());
    result.setDotsPerMeterX(image.dotsPerMeterX());
    result.setDotsPerMeterY(image.dotsPerMeterY());
    return result;
}
} // namespace DerivedImage
