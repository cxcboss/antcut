#pragma once
#include <QJsonArray>
#include <QJsonObject>
#include <atomic>
#include <functional>

namespace FinishAnalysis {
using Cancelled = std::function<bool()>;
QJsonObject portrait(const QJsonObject &document, const Cancelled &cancelled);
QString applyPortrait(QJsonObject &document, const QJsonObject &args);
QJsonArray stillRanges(const QJsonObject &snapshot);
QJsonObject scan(const QString &path, const QJsonArray &expectedStills, const Cancelled &cancelled);
} // namespace FinishAnalysis
