#pragma once

#include <QDateTime>
#include <QJsonObject>
#include <QString>
#include <source_location>

namespace Diagnostics {
enum class Level { Info, Warning, Error, Fatal };

// Fields must be explicitly selected diagnostic data. Never pass a request, response, or error string.
void record(const QString &event, const QJsonObject &fields = {}, Level level = Level::Info,
            const std::source_location &where = std::source_location::current());
QString id(const QJsonValue &value);
QString errorCode(const QString &message);
inline QString emptyPlanNotice() { return QStringLiteral("未生成可用的剪辑方案"); }
QString logDirectory(const QString &customLibrary = {});
QString activeDirectory();

class Session {
  public:
    explicit Session(const QString &directory);
    ~Session();
    Session(const Session &) = delete;
    Session &operator=(const Session &) = delete;

    void pruneExpired(const QDateTime &now = QDateTime::currentDateTimeUtc());

  private:
    QString directory;
    QString filename;
};
} // namespace Diagnostics
