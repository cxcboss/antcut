#pragma once
#include <QJsonArray>
#include <QJsonObject>
#include <QList>
#include <QPair>
#include <QString>

namespace AudioMix {
using Points = QList<QPair<qint64, double>>;
double gain(const QJsonObject &clip);
double duck(const QJsonObject &clip, qint64 relativeMs);
Points curve(const QJsonObject &clip, bool includeFades = true);
QString expression(const QJsonObject &clip);
QJsonArray layout(const QJsonObject &document, const QJsonObject &measurements, bool useCameraDialogue = false);
}
