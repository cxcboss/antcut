#pragma once
#include <QJsonObject>
#include <QRectF>

class QPainter;
class QColor;

namespace GeneratedGraphics {
QJsonObject validate(const QJsonObject &spec);
QJsonObject edited(const QJsonObject &spec, const QJsonObject &fields);
QRectF bounds(const QJsonObject &spec);
// Only for exact literal-label authorization; leaves legacy display unchanged.
bool labelTitleFits(const QString &title);
void paint(QPainter &painter, const QJsonObject &clip, const QColor &accent, double progress = 1);
}
