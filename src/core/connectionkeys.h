#pragma once
#include <QString>

namespace ConnectionKeys {
QString read(const QString &library, const QString &connectionId);
void write(const QString &library, const QString &connectionId, const QString &secret);
void remove(const QString &library, const QString &connectionId);
}
