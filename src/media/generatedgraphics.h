#pragma once
#include <QJsonObject>
#include <QRectF>

class QPainter;
class QColor;

namespace GeneratedGraphics {
QJsonObject validate(const QJsonObject &spec);
QRectF bounds(const QJsonObject &spec);
void paint(QPainter &painter, const QJsonObject &spec, const QColor &accent);
}
