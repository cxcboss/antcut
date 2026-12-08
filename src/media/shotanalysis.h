#pragma once
#include <QJsonArray>
#include <QJsonObject>
#include <memory>
#include <atomic>

namespace ShotAnalysis {
// A placed video is searchable only within its enabled source intervals.
QJsonObject sourceRanges(const QJsonObject &document, bool wholeSource = false);
QJsonObject search(const QString &library, const QString &projectId, const QString &query, bool wholeSource = false);
QJsonObject detectScenes(const QString &path, const QJsonArray &ranges,
                         const std::shared_ptr<std::atomic_bool> &cancel);
}
