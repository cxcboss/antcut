#pragma once
#include <QJsonArray>
#include <QJsonObject>
#include <QString>

namespace GeneratedSound {
QJsonArray catalog();
QJsonObject asset(const QJsonObject &command, const QString &path);
}
