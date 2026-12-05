#pragma once
#include <QJsonArray>
#include <QJsonObject>
#include <QString>

namespace EditorSkills {
QJsonArray catalog();
bool valid(const QString &id);
QJsonObject select(const QString &id, const QString &intent);
}
