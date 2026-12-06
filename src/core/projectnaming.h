#pragma once

#include <QJsonArray>
#include <QJsonObject>
#include <QString>

namespace ProjectNaming {
inline constexpr int maximumLength = 10;

QString shortFileLabel(QString text, int limit = maximumLength);
QString videoTitle(QString text);
QJsonArray timelineObservations(const QJsonObject &project, const QJsonArray &analysis);
QString localVideoTitle(const QJsonArray &observations);
}
