#pragma once
#include "store.h"

namespace SourceAnalysis {
inline constexpr int knowledgeVersion = 2;
inline const QString dataSpace = "sourceAnalysisData/" + QString::number(knowledgeVersion);
inline const QString pathSpace = "sourceAnalysisPath/" + QString::number(knowledgeVersion);
inline const QString factsSpace = "sourceAnalysisFacts/" + QString::number(knowledgeVersion);
QString indexSpace(const QString &digest);
QString cacheDirectory(const QString &library);
QString fileDigest(const QString &path, const QString &signature);
// Hash the original bytes off the UI thread without consulting older recognition records.
QJsonObject identify(const QString &path, const QString &signature, const QJsonArray &ranges);
QJsonObject lookup(Store &db, const QString &digest, const QJsonArray &ranges);
// Fill sampled windows from verified observations. Leave only unobserved windows in missing.
QJsonArray reuseSamples(Store &db, const QString &digest, QJsonArray &missing);
QString save(Store &db, const QString &digest, const QJsonArray &ranges, const QJsonObject &data,
             const QString &pathIndex, const QString &signature, bool publish, bool refresh = false);
}
