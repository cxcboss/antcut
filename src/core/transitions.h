#pragma once
#include <QJsonArray>
#include <QJsonObject>
#include <QList>
#include <QString>

namespace Transition {
enum class Kind { None, Dissolve, BlackDip, WhiteFlash, ZoomIn, ZoomOut, WhipLeft, WhipRight, WhipUp, WhipDown, CameraMove, Graphic, Glide };
struct Motion {
    double zoom = 0, x = 0, y = 0;
};
struct Cut {
    QString leftId, rightId;
    qint64 at = 0, leftLength = 0, rightLength = 0, duration = 0;
    Kind kind = Kind::None;
    Motion camera;
    QString presetId, tint;
    qint64 before() const { return kind == Kind::Dissolve ? 0 : duration / 2; }
    qint64 after() const { return duration - before(); }
};
struct Frame {
    double zoom = 1, x = 0, y = 0, matte = 0;
    bool white = false;
};

QJsonArray catalog();
QJsonArray cutRows(const QJsonObject &document);
QList<Cut> cuts(const QJsonObject &document);
QJsonArray renderClips(const QJsonObject &document, const QList<Cut> &cuts);
QString editSelection(QJsonObject &document, const QJsonObject &args);
QString apply(QJsonObject &document, const QJsonObject &args);
QString preferred(const QString &intent);
QString label(Kind kind);
Motion motion(const Cut &cut, bool outgoing);
Frame frame(const Cut &cut, double at);
} // namespace Transition
