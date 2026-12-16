#pragma once
#include <QByteArray>
#include <QJsonArray>
#include <QJsonObject>
#include <QString>
#include <QVariantMap>
#include <functional>
#include <optional>
#include <stdexcept>
#include <thread>
#include <atomic>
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
    bool writeTransactionActive() const { return writeTransaction_; }
    QJsonObject get(const QString &space, const QString &id) const;
    // These helpers are confined to the existing manual export slots. The
    // marker body distinguishes absent, empty and unparseable records.
    std::optional<QByteArray> manualExportMarkerBody() const;
    std::optional<QJsonObject> manualExportRecord(const QString &id) const;
    QJsonArray manualExportRows() const;
    bool isolateManualExportMarker(const QString &archiveId, const QByteArray &expectedBody);
    int count(const QString &space) const;
    QJsonArray activeJobHeads() const;
    QVariantMap projectJobStates() const;
    QJsonArray list(const QString &space) const;
    QJsonArray latestMessages(const QString &scope, int limit) const;
    QJsonArray activeMessages(const QString &scope, bool includeRunning = true, int limit = -1) const;
    QJsonArray chatContext(const QString &scope, const QString &messageId, const QString &delegatedAt,
                           int turnLimit, qsizetype &before) const;
    QJsonArray messagesById(const QString &scope, const QStringList &ids) const;
    QJsonArray jobsForMessages(const QStringList &messageIds) const;
    void visitNewest(const QString &space, const std::function<bool(const QString &, const QJsonObject &)> &visit) const;
    void put(const QString &space, const QString &id, const QJsonObject &value);
    void erase(const QString &space, const QString &id);
    bool applied(const QString &key) const;
    // Durable exact round proof, including undone/retired edits. A new
    // bare retry may not replay a previous non-idempotent public write.
    bool hasRoundEdits(const QString &projectId,const QString &roundId) const;
    bool hasSingleActiveAIRoundEdit(const QString&projectId,const QString&roundId)const;
    bool hasActiveAIRoundEdits(const QString&projectId,const QString&roundId,qsizetype count)const;
    void markApplied(const QString &key);
    void saveDocument(const QJsonObject &doc);
    void discardTimelineDraft(const QString &id);
    void record(const QString &project, const QString &actor, const QString &label, const QString &round,
                const QJsonArray &patch);
    QJsonObject manualClipFields(const QJsonObject &document) const;
    QJsonArray history(const QString &project, int limit = 80, bool includeChanges = false,
                       const QString &actor = {}, int offset = 0) const;
    QJsonArray undoEntries(const QString &project, bool redo, bool round) const;
    void markUndo(qint64 seq, bool undone);
    QVariantMap usageReport(const QVariantMap &filters, int page, bool includeChoices) const;

    class EditHistory;

  private:
    // The only caller is the synchronous Studio observer. No public raw
    // history API, alternate library, read/write transaction or event pump.
    friend class Studio;
    void purgeTrashedProject(const QString &id);
    // Native history command only. Stage the complete command under the caller's
    // write transaction; any exception leaves the caller to roll that transaction back.
    enum class HistoryReplayMode { UndoOne, UndoAIRound, RedoOne };
    struct HistoryReplayResult {
        QJsonObject document;
        qint64 revision=-1;
        qsizetype affectedRows=0, preserved=0, conflicts=0;
    };
    QJsonArray historyReplayTargets(const QString &project,HistoryReplayMode mode) const;
    HistoryReplayResult applyHistoryReplay(const QString &project,const QJsonObject &expectedHead,
        const QJsonArray &expectedTargets,HistoryReplayMode mode);
    QJsonObject readSelectedPlanTail(const QString &project,
        const std::function<QJsonObject(const QJsonObject &,const QJsonArray &,bool)> &inspect) const;
    QJsonObject selectedPlanTerminalReply(const QString &project,const QString &job,const QString &owner) const;
    sqlite3 *db = nullptr;
    bool writeTransaction_=false;
    void sql(const char *statement) const;
};

// Native, synchronous edit command for the existing local editor and chat
// command handlers. Not a QObject, a provider permission, or a serializable
// token. Prepare outside a transaction; commit once in the caller's existing
// write transaction. Keep the Store alive until this stack object is gone.
class Store::EditHistory final {
  public:
    using Mode = Store::HistoryReplayMode;
    using Result = Store::HistoryReplayResult;
    struct Rejected final : std::runtime_error {
        using std::runtime_error::runtime_error;
    };
    EditHistory(const EditHistory &) = delete;
    EditHistory(EditHistory &&) = delete;
    EditHistory &operator=(const EditHistory &) = delete;
    EditHistory &operator=(EditHistory &&) = delete;

    static EditHistory prepare(Store &store, const QString &project, Mode mode,
                               const QJsonObject &observedDoc);
    bool empty() const { return targets_.isEmpty(); }
    qsizetype size() const { return targets_.size(); }
    QString digest() const { return digest_; }
    Result commit() &&;

  private:
    EditHistory(Store &store, QString project, Mode mode, QJsonObject head,
                QJsonObject card, QJsonArray targets, QString digest);
    Store &store_;
    const QString project_;
    const Mode mode_;
    const QJsonObject head_, card_;
    const QJsonArray targets_;
    const QString digest_;
    const std::thread::id thread_;
    std::atomic_bool consumed_{false};
};

QString newId();
QString nowISO();
