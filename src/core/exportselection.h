#pragma once
#include <QJsonObject>

namespace ExportSelection {
QJsonObject range(const QJsonObject &document, const QJsonObject &requested);
// Pure lexical/structural recovery admission; no filesystem or renderer access.
bool absoluteMediaPath(const QString &path);
bool recoverableSnapshot(const QJsonObject &snapshot);
QString name(const QJsonObject &document, const QJsonObject &range, const QString &custom, const QString &pattern,
             int sequence = 1);
QJsonObject options(const QJsonObject &proposal, const QString &instruction);
}
