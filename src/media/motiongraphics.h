#pragma once
#include <QJsonArray>
#include <QJsonObject>
#include <atomic>
#include <memory>

namespace MotionGraphics {
constexpr int fps = 30;
QJsonObject design(const QJsonObject &spec);
QString themeForSkill(const QString &id);
qint64 duration(const QJsonObject &command);
QJsonObject plan(const QJsonObject &document, const QJsonObject &command);
QJsonArray insertionPoints(const QJsonObject &document);
QJsonObject placeholder(const QJsonObject &document, const QJsonObject &command, const QString &id);
QJsonObject render(const QJsonObject &document, const QJsonObject &command, const QString &directory,
                   const std::shared_ptr<std::atomic_bool> &cancel);
}
