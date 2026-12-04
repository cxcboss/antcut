#pragma once
#include <QString>
namespace Keys {
QString read(const QString &id, bool allowInteraction = false);
void write(const QString &id, const QString &secret);
void remove(const QString &id);
} // namespace Keys
