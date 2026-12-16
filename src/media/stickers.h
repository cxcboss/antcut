#pragma once

#include <QJsonObject>
#include <QRect>
#include <QSize>
#include <QString>
#include <QVariantList>

class QPainter;

namespace Sticker {
struct Template {
    const char *id;
    const char *name;
    const char *category;
    const char *keywords;
    const char *color;
    const char *text;
    enum Shape { Star, Heart, Spark, Sun, Cloud, Flower, Confetti, Check, Arrow, Ring, Pointer,
                 Smile, Wink, Surprise, Bubble, Tag, Banner } shape;
    enum Motion { Still, Pop, Pulse, Twinkle, Spin, Bounce, Drift } motion = Still;
    bool designed = false;
};

const Template *find(const QString &id);
QVariantList catalog();
int periodMs(const QJsonObject &clip);
bool animated(const QJsonObject &clip);
QRect bounds(const QJsonObject &clip, QSize canvas);
void paint(QPainter &painter, const QJsonObject &clip, QSize canvas, qint64 timelineMs);
void registerTypes();
}
