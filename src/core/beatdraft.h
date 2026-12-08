#pragma once
#include <QJsonArray>
#include <QJsonObject>

namespace BeatDraft {
inline constexpr int maxSeconds = 180;
inline constexpr int minSeconds = 4;
QJsonArray musicChoices(const QJsonObject &doc);
QJsonArray pictureRanges(const QJsonObject &doc);
QJsonArray plan(const QJsonArray &ranges, const QJsonArray &beats, qint64 target, int beatsPerCut,
                const QJsonArray &previous = {}, int variation = 0);
QJsonArray replace(const QJsonArray &ranges, QJsonArray shots, int row);
QJsonObject destination(const QJsonObject &doc, const QJsonObject &music);
QJsonObject preview(const QJsonObject &doc, const QJsonObject &draft);
QString apply(QJsonObject &doc, const QJsonObject &draft);
}
