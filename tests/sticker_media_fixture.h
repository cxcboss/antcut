#pragma once

#include "media/mediaengine.h"
#include <QGuiApplication>
#include <QJsonArray>
#include <cmath>

// Exercise the renderer at its actual preview and MP4 output boundary, without using the
// sticker painter to decide the expected pixels. Only the test's decoder varies by platform.
template <typename Check, typename Wait, typename FrameAt>
void verifyStickerFrames(const QString &destination, Check check, Wait wait, FrameAt frameAt) {
    const QJsonObject star{{"id", "original"}, {"track", "sticker"}, {"stickerId", "star"},
                           {"stickerX", .26}, {"stickerY", .38}, {"stickerScale", 1.35},
                           {"stickerRotation", 30}, {"stickerColor", "#fa208c"},
                           {"startMs", 80}, {"durationMs", 320}};
    const QJsonObject animated{{"id", "motion"}, {"track", "sticker"}, {"stickerId", "pop-star"},
                                {"stickerX", .73}, {"stickerY", .62}, {"stickerScale", 1.4},
                                {"startMs", 411}, {"durationMs", 1680}, {"inMs", 130}};
    auto disabled = star;
    disabled["id"] = "muted";
    disabled["startMs"] = 2100;
    disabled["durationMs"] = 300;
    disabled["disabled"] = true;
    QJsonObject draft{{"width", 320}, {"height", 180}, {"fps", 25},
                      {"clips", QJsonArray{star, animated, disabled}}};

    MediaEngine media;
    int frames = 0;
    bool exported = false;
    QString error;
    QObject::connect(&media, &MediaEngine::frameChanged, &media, [&] {
        if (!media.previewFrame().isNull()) ++frames;
    });
    QObject::connect(&media, &MediaEngine::mediaError, &media, [&](const QString &reason) { error = reason; });
    QObject::connect(&media, &MediaEngine::exportFinished, &media, [&](const QString &, const QString &reason) {
        error = reason;
        exported = true;
    });
    media.setTimeline(draft);
    check(error.isEmpty(), "sticker-only timeline failed: " + error);

    auto seek = [&](qint64 position) {
        const int previous = frames;
        media.seek(position);
        wait([&] { return frames > previous || !error.isEmpty(); });
        check(error.isEmpty(), error);
        return media.previewFrame().copy();
    };
    auto changed = [&](const QImage &before, const QImage &after) {
        check(before.size() == QSize(320, 180) && before.size() == after.size(), "sticker frame dimensions");
        int different = 0;
        for (int y = 0; y < before.height(); ++y) {
            for (int x = 0; x < before.width(); ++x) {
                const auto a = before.pixelColor(x, y), b = after.pixelColor(x, y);
                different += std::abs(a.red() - b.red()) + std::abs(a.green() - b.green()) +
                             std::abs(a.blue() - b.blue()) > 85;
            }
        }
        return different;
    };
    auto checkTint = [&](const QImage &frame, int x) {
        const auto ink = frame.pixelColor(x, 68);
        check(ink.red() > 170 && ink.green() < 110 && ink.blue() > 90,
              "static sticker lost edited color or position");
    };
    const auto blank = seek(40);
    const auto staticFrame = seek(240);
    checkTint(staticFrame, 83);
    const auto animatedA = seek(480);
    const auto animatedB = seek(800);
    const auto animatedRepeat = seek(1480);
    check(changed(blank, animatedA) > 160 && changed(animatedA, animatedB) > 65 &&
              changed(animatedA, animatedRepeat) < 20,
          "animated sticker is missing, fixed, or does not repeat");
    check(changed(blank, seek(2120)) == 0, "ended or disabled sticker visible in preview");

    auto moved = star;
    moved["stickerX"] = .48;
    draft["clips"] = QJsonArray{moved, animated, disabled};
    media.setTimeline(draft);
    auto movedFrame = seek(240);
    checkTint(movedFrame, 154);
    check(movedFrame.pixelColor(83, 68).red() < 16, "preview cache retained old sticker placement");

    draft["exportRange"] = QJsonObject{{"inMs", 80}, {"outMs", 2320}};
    media.exportProject(draft, destination);
    wait([&] { return exported; });
    check(error.isEmpty(), "sticker export failed: " + error);
    const auto exportedStatic = frameAt(destination, .16);
    checkTint(exportedStatic, 154);
    check(changed(blank, frameAt(destination, .32)) < 25, "sticker appeared before its in-point");
    check(changed(animatedA, frameAt(destination, .40)) < 75 &&
              changed(animatedB, frameAt(destination, .72)) < 75 &&
              changed(animatedRepeat, frameAt(destination, 1.40)) < 75,
          "animated sticker geometry or timing differs between preview and range export");
    check(changed(blank, frameAt(destination, 2.04)) == 0, "ended or disabled sticker leaked into export");
}
