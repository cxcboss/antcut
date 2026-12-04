#pragma once
#include <QJsonObject>

namespace ExportSelection {
QJsonObject range(const QJsonObject &document, const QJsonObject &requested);
QString name(const QJsonObject &document, const QJsonObject &range, const QString &custom, const QString &pattern,
             int sequence = 1);
QJsonObject options(const QJsonObject &proposal, const QString &instruction);
}
