#pragma once
#include <QJsonArray>
#include <QJsonObject>
#include <QString>
#include <QVariantMap>
#include <functional>
#include <stdexcept>
struct StoreError : std::runtime_error {
    using std::runtime_error::runtime_error;
};
struct sqlite3;

class Store {
  public:
    enum class Access { ReadWrite, ReadOnly };
    explicit Store(const QString &directory, Access access = Access::ReadWrite);
    ~Store();
    Store(const Store &) = delete;
    void transaction(const std::function<void()> &operation);
    QJsonObject get(const QString &space, const QString &id) const;
    int count(const QString &space) const;
    QJsonArray list(const QString &space) const;
    void visitNewest(const QString &space, const std::function<bool(const QString &, const QJsonObject &)> &visit) const;
    void put(const QString &space, const QString &id, const QJsonObject &value);
    void erase(const QString &space, const QString &id);
    bool applied(const QString &key) const;
    void markApplied(const QString &key);
    void saveDocument(const QJsonObject &doc);
    void record(const QString &project, const QString &actor, const QString &label, const QString &round,
                const QJsonArray &patch);
    QJsonArray history(const QString &project, int limit = 80, bool includeChanges = false,
                       const QString &actor = {}, int offset = 0) const;
    QJsonArray undoEntries(const QString &project, bool redo, bool round) const;
    void markUndo(qint64 seq, bool undone);
    QVariantMap usageReport(const QVariantMap &filters, int page, bool includeChoices) const;

  private:
    sqlite3 *db = nullptr;
    void sql(const char *statement) const;
};
QString newId();
QString nowISO();
