#pragma once

#include <QImage>
#include <QJsonObject>
#include <QStringList>
#include <algorithm>
#include <array>
#include <cmath>

namespace PortableColor {

struct Detail {
    std::array<double, 5> tone;
    double sharpness;
    double vignette;

    explicit Detail(const QJsonObject &clip) {
        const auto pct = [&](const char *field) { return std::clamp(clip[field].toDouble() / 100., -1., 1.); };
        const auto black = pct("blacks"), shadow = pct("shadows"), light = pct("highlights"), white = pct("whites");
        tone = {std::max(0., black * .12), .25 + .13 * shadow + .06 * black, .5 + .035 * (shadow + light),
                .75 + .13 * light + .06 * white, std::min(1., 1. + white * .12)};
        sharpness = std::max(0., pct("sharpness"));
        vignette = std::max(0., pct("vignette"));
    }

    bool hasCurve() const { return tone != std::array<double, 5>{0., .25, .5, .75, 1.}; }
    bool active() const { return hasCurve() || sharpness || vignette; }

    QStringList filters() const {
        QStringList filters;
        if (hasCurve()) {
            QStringList points;
            for (size_t i = 0; i < tone.size(); ++i)
                points << QString::number(i / 4.) + "/" + QString::number(tone[i], 'f', 6);
            filters << "curves=all='" + points.join(' ') + "'";
        }
        if (sharpness)
            filters << "unsharp=luma_msize_x=3:luma_msize_y=3:luma_amount=" + QString::number(sharpness, 'f', 6);
        if (vignette)
            filters << "format=rgb24" << "vignette=angle=" + QString::number(.8 * vignette, 'f', 6) + ":dither=0";
        return filters;
    }

    // Natural cubic interpolation through the five equally spaced tone controls, as in FFmpeg curves.
    std::array<int, 256> curveLut() const {
        std::array<double, 5> second{};
        const double d1 = 6 * (tone[2] - 2 * tone[1] + tone[0]);
        const double d2 = 6 * (tone[3] - 2 * tone[2] + tone[1]);
        const double d3 = 6 * (tone[4] - 2 * tone[3] + tone[2]);
        second[2] = (4 * d2 - d1 - d3) / 14.;
        second[1] = (d1 - second[2]) / 4.;
        second[3] = (d3 - second[2]) / 4.;
        std::array<int, 256> lut;
        for (size_t i = 0; i < lut.size(); ++i) {
            const double x = i * 4. / 255.;
            const size_t j = std::min<size_t>(size_t(x), 3);
            const double b = x - j, a = 1 - b;
            const auto value = a * tone[j] + b * tone[j + 1]
                + ((a * a * a - a) * second[j] + (b * b * b - b) * second[j + 1]) / 6.;
            lut[i] = std::clamp(qRound(value * 255.), 0, 255);
        }
        return lut;
    }

    void apply(QImage &image) const {
        if (!active() || image.isNull()) return;
        image = image.convertToFormat(QImage::Format_ARGB32);
        if (hasCurve()) {
            const auto lut = curveLut();
            for (int y = 0; y < image.height(); ++y) {
                auto *row = reinterpret_cast<QRgb *>(image.scanLine(y));
                for (int x = 0; x < image.width(); ++x) {
                    const auto p = row[x];
                    row[x] = qRgba(lut[qRed(p)], lut[qGreen(p)], lut[qBlue(p)], qAlpha(p));
                }
            }
        }
        if (!sharpness && !vignette) return;

        const auto luma = sharpness ? image.convertToFormat(QImage::Format_Grayscale8) : QImage();
        std::array<double, 1025> falloff;
        const auto cx = image.width() / 2., cy = image.height() / 2.;
        const auto radiusScale = 1024. / (cx * cx + cy * cy);
        if (vignette) {
            for (size_t i = 0; i < falloff.size(); ++i) {
                const double c = std::cos(.8 * vignette * std::sqrt(i / 1024.));
                falloff[i] = c * c * c * c;
            }
        }
        for (int y = 0; y < image.height(); ++y) {
            auto *row = reinterpret_cast<QRgb *>(image.scanLine(y));
            const uchar *above = nullptr, *center = nullptr, *below = nullptr;
            if (sharpness) {
                above = luma.constScanLine(std::max(0, y - 1));
                center = luma.constScanLine(y);
                below = luma.constScanLine(std::min(image.height() - 1, y + 1));
            }
            const double dy2 = (y - cy) * (y - cy);
            for (int x = 0; x < image.width(); ++x) {
                double detail = 0;
                if (sharpness) {
                    const auto left = std::max(0, x - 1), right = std::min(image.width() - 1, x + 1);
                    const double blur = (above[left] + 2 * above[x] + above[right] +
                        2 * center[left] + 4 * center[x] + 2 * center[right] +
                        below[left] + 2 * below[x] + below[right]) / 16.;
                    detail = (center[x] - blur) * sharpness;
                }
                const double factor = vignette ? falloff[std::clamp(qRound(((x - cx) * (x - cx) + dy2) * radiusScale), 0, 1024)] : 1.;
                const auto channel = [&](int v) { return qRound(std::clamp(v + detail, 0., 255.) * factor); };
                const auto p = row[x];
                row[x] = qRgba(channel(qRed(p)), channel(qGreen(p)), channel(qBlue(p)), qAlpha(p));
            }
        }
    }
};

} // namespace PortableColor
