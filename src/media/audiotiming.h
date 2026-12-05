#pragma once
#include <QJsonArray>
#include <QJsonObject>
#include <QString>

namespace AudioTiming {
QString executable(const QString &name);
QString whisperModel();
QJsonObject beats(const QString &path, qint64 sourceIn, qint64 length);
QJsonObject measure(const QJsonObject &source);
QJsonObject speech(const QJsonObject &source, bool fillers);
}
