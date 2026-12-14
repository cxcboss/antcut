#pragma once
#include <QJsonArray>
#include <QString>
#include <functional>

namespace CaptionTiming {
// Full token metadata is optional; only complete UTF-8 segment text is authoritative.
// A non-empty error requests the original minimal JSON path if full metadata was requested.
struct Result {
    QJsonArray cues;
    QString error;
    int unresolvedLong = 0;
};
int reviewCount(const QJsonArray &cues);
Result read(const QString &jsonPath, const QString &wavePath, qint64 length,
            const std::function<bool()> &cancelled = {});
}
