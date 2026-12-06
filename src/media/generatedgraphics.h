#pragma once
#include <QJsonObject>
#include <QRectF>

class QPainter;
class QColor;

namespace GeneratedGraphics {
QJsonObject validate(const QJsonObject &spec);
QJsonObject edited(const QJsonObject &spec, const QJsonObject &fields);
QRectF bounds(const QJsonObject &spec);
void paint(QPainter &painter, const QJsonObject &clip, const QColor &accent);
}
