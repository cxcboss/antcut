#pragma once
#include "store.h"

namespace SourceAnalysis {
QString fileDigest(const QString &path, const QString &signature);
// Hash the original bytes off the UI thread. Import historical evidence only when its source can still be verified.
QJsonObject identify(const QString &directory, const QString &path, const QString &signature, const QJsonArray &ranges);
QJsonObject lookup(Store &db, const QString &digest, const QJsonArray &ranges);
// Fill sampled windows from verified observations. Leave only unobserved windows in missing.
QJsonArray reuseSamples(Store &db, const QString &digest, QJsonArray &missing, const QJsonObject &legacy);
QString save(Store &db, const QString &digest, const QJsonArray &ranges, const QJsonObject &data,
             const QString &pathIndex, const QString &signature, bool publish, bool refresh = false);
}
