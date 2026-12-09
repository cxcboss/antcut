#include "store.h"
#include "diagnostics.h"
#include "edits.h"
#include <QDateTime>
#include <QDir>
#include <QJsonDocument>
#include <QUuid>
#include <algorithm>
#include <limits>
#include <sqlite3.h>
#include <stdexcept>

namespace {
void logSqliteError(sqlite3 *db, int rc, const std::source_location &where = std::source_location::current()) {
    Diagnostics::record("store.sqlite_error", {{"code", rc}, {"extendedCode", db ? sqlite3_extended_errcode(db) : rc}},
                        Diagnostics::Level::Error, where);
}

void check(sqlite3 *db, int rc, const std::source_location &where = std::source_location::current()) {
    if (rc != SQLITE_OK && rc != SQLITE_ROW && rc != SQLITE_DONE) {
        const std::string message = sqlite3_errmsg(db);
        logSqliteError(db, rc, where);
        throw StoreError(message);
    }
}
class Query {
  public:
    Query(sqlite3 *db, const char *sql) : db(db) {
        check(db, sqlite3_prepare_v2(db, sql, -1, &st, nullptr));
    }
    ~Query() {
        sqlite3_finalize(st);
    }
    void bind(int i, const QString &s) {
        auto b = s.toUtf8();
        check(db, sqlite3_bind_text(st, i, b.constData(), b.size(), SQLITE_TRANSIENT));
    }
    void bind(int i, qint64 n) {
        check(db, sqlite3_bind_int64(st, i, n));
    }
    void json(int i, const QJsonDocument &j) {
        auto bytes = j.toJson(QJsonDocument::Compact);
        check(db, sqlite3_bind_blob(st, i, bytes.constData(), bytes.size(), SQLITE_TRANSIENT));
    }
    bool next() {
        int rc = sqlite3_step(st);
        check(db, rc);
        return rc == SQLITE_ROW;
    }
    QString str(int col) const {
        return QString::fromUtf8(reinterpret_cast<const char *>(sqlite3_column_text(st, col)),
                                 sqlite3_column_bytes(st, col));
    }
    bool missing(int col) const { return sqlite3_column_type(st, col) == SQLITE_NULL; }
    qint64 number(int col) const {
        return sqlite3_column_int64(st, col);
    }
    QJsonDocument data(int col) const {
        const auto bytes = QByteArray::fromRawData(static_cast<const char *>(sqlite3_column_blob(st, col)),
                                                   sqlite3_column_bytes(st, col));
        QJsonParseError e;
        auto d = QJsonDocument::fromJson(bytes, &e);
        if (e.error != QJsonParseError::NoError)
            throw std::runtime_error("草稿数据无法解析");
        return d;
    }

  private:
    sqlite3 *db;
    sqlite3_stmt *st = nullptr;
};
constexpr char activeMessageFilter[] =
    "space GLOB 'chat/*' AND json_extract(CAST(body AS TEXT),'$.role')='user' "
    "AND json_extract(CAST(body AS TEXT),'$.status') IN ('pending','queued','running')";
constexpr char projectJobFilter[] =
    "space='jobHeads' AND NOT COALESCE(json_extract(CAST(body AS TEXT),'$.manager'),0) "
    "AND NOT COALESCE(json_extract(CAST(body AS TEXT),'$.analysisOnly'),0) "
    "AND NOT COALESCE(json_extract(CAST(body AS TEXT),'$.nameFromContent'),0) "
    "AND COALESCE(json_extract(CAST(body AS TEXT),'$.scope'),'')!='export'";
constexpr char projectJobPriority[] =
    "CASE json_extract(CAST(body AS TEXT),'$.status') WHEN 'running' THEN 3 WHEN 'queued' THEN 2 "
    "WHEN 'pending' THEN 2 WHEN 'paused' THEN 1 ELSE 0 END";
constexpr char jobProjectId[] = "json_extract(CAST(body AS TEXT),'$.projectId')";
constexpr char jobCreatedAt[] = "json_extract(CAST(body AS TEXT),'$.createdAt')";

QJsonArray rows(Query &query) {
    QJsonArray result;
    while (query.next()) result.append(query.data(0).object());
    return result;
}

QString jsonStrings(const QStringList &values) {
    return QString::fromUtf8(QJsonDocument(QJsonArray::fromStringList(values)).toJson(QJsonDocument::Compact));
}
} // namespace
QString newId() {
    return QUuid::createUuid().toString(QUuid::WithoutBraces);
}
QString nowISO() {
    return QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
}
Store::Store(const QString &dir, Access access) {
    if (access == Access::ReadWrite && !QDir().mkpath(dir))
        throw std::runtime_error("无法创建草稿目录");
    auto name = QDir(dir).filePath("library.sqlite3").toUtf8();
    const int flags = access == Access::ReadOnly ? SQLITE_OPEN_READONLY : SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE;
    const int rc = sqlite3_open_v2(name.constData(), &db, flags | SQLITE_OPEN_FULLMUTEX, nullptr);
    if (rc != SQLITE_OK) {
        const std::string message = sqlite3_errmsg(db);
        logSqliteError(db, rc);
        sqlite3_close(db);
        throw StoreError(message);
    }
    sqlite3_busy_timeout(db, 5000);
    if (access == Access::ReadOnly) {
        // A report's facets, totals and page must describe the same WAL snapshot.
        sql("BEGIN");
        return;
    }
    sql("PRAGMA journal_mode=WAL; PRAGMA synchronous=FULL; PRAGMA foreign_keys=ON;"
        "CREATE TABLE IF NOT EXISTS items(space TEXT NOT NULL,id TEXT NOT NULL,body BLOB NOT NULL,PRIMARY "
        "KEY(space,id));"
        "CREATE TABLE IF NOT EXISTS edits(seq INTEGER PRIMARY KEY AUTOINCREMENT,project TEXT NOT NULL,actor "
        "TEXT NOT NULL,"
        "label TEXT NOT NULL,roundid TEXT NOT NULL,created TEXT NOT NULL,patch BLOB NOT NULL,undone INTEGER "
        "NOT NULL DEFAULT 0,"
        "retired INTEGER NOT NULL DEFAULT 0,undoOrder INTEGER NOT NULL DEFAULT 0);"
        "CREATE INDEX IF NOT EXISTS job_heads_status ON items(json_extract(CAST(body AS TEXT),'$.status')) "
        "WHERE space='jobHeads';"
        "CREATE INDEX IF NOT EXISTS edits_project ON edits(project,seq);"
        "CREATE TABLE IF NOT EXISTS applied(id TEXT PRIMARY KEY);");
    // A single space is ordered by its implicit rowid in this index, including legacy libraries.
    sql("CREATE INDEX IF NOT EXISTS items_space_sequence ON items(space);"
        "CREATE INDEX IF NOT EXISTS jobs_message ON items(json_extract(CAST(body AS TEXT),'$.messageId')) "
        "WHERE space='jobHeads';");
    sql((QByteArray("CREATE INDEX IF NOT EXISTS chat_work_queue ON items(space) WHERE ") + activeMessageFilter).constData());
    sql((QByteArray("CREATE INDEX IF NOT EXISTS job_heads_project_status ON items(") + jobProjectId + "," +
         projectJobPriority + " DESC," + jobCreatedAt + " DESC) WHERE " + projectJobFilter).constData());
}
Store::~Store() {
    if (db)
        sqlite3_close(db);
}
void Store::sql(const char *s) const {
    check(db, sqlite3_exec(db, s, nullptr, nullptr, nullptr));
}
void Store::transaction(const std::function<void()> &op) {
    sql("BEGIN IMMEDIATE");
    try {
        op();
        sql("COMMIT");
    } catch (...) {
        sqlite3_exec(db, "ROLLBACK", nullptr, nullptr, nullptr);
        throw;
    }
}
QJsonObject Store::get(const QString &space, const QString &id) const {
    Query q(db, "SELECT body FROM items WHERE space=? AND id=?");
    q.bind(1, space);
    q.bind(2, id);
    auto value = q.next() ? q.data(0).object() : QJsonObject{};
    if (space == "documents" && !value.isEmpty()) Edit::updateFrameRate(value);
    return value;
}
int Store::count(const QString &space) const {
    Query q(db, "SELECT COUNT(*) FROM items WHERE space=?");
    q.bind(1, space);
    return q.next() ? q.number(0) : 0;
}
QJsonArray Store::activeJobHeads() const {
    Query q(db, "SELECT body FROM items INDEXED BY job_heads_status WHERE space='jobHeads' AND "
                "json_extract(CAST(body AS TEXT),'$.status') IN ('pending','queued','running','paused') ORDER BY rowid");
    QJsonArray rows;
    while (q.next()) rows.append(q.data(0).object());
    return rows;
}
QVariantMap Store::projectJobStates() const {
    // Each project card needs one badge, even if the project has thousands of completed jobs.
    const auto statement = QByteArray("SELECT project.id, job.body FROM items AS project JOIN items AS job "
                                      "ON job.rowid=(SELECT rowid FROM items WHERE ") + projectJobFilter +
                           " AND " + jobProjectId + "=project.id ORDER BY " + projectJobPriority + " DESC," +
                           jobCreatedAt + " DESC,rowid LIMIT 1) WHERE project.space='projects'";
    Query q(db, statement.constData());
    QVariantMap states;
    while (q.next()) states.insert(q.str(0), q.data(1).object().toVariantMap());
    return states;
}
QJsonArray Store::list(const QString &space) const {
    Query q(db, "SELECT body FROM items WHERE space=? ORDER BY rowid");
    q.bind(1, space);
    QJsonArray arr;
    while (q.next())
        arr.append(q.data(0).object());
    return arr;
}
QJsonArray Store::latestMessages(const QString &scope, int limit) const {
    Query query(db, "SELECT body FROM (SELECT rowid AS seq,body FROM items WHERE space=? "
                    "ORDER BY rowid DESC LIMIT ?) ORDER BY seq");
    query.bind(1, "chat/" + scope);
    query.bind(2, limit);
    return rows(query);
}
QJsonArray Store::activeMessages(const QString &scope, bool includeRunning, int limit) const {
    auto statement = QByteArray("SELECT body FROM items WHERE space=? AND ") + activeMessageFilter;
    if (!includeRunning) statement += " AND json_extract(CAST(body AS TEXT),'$.status')!='running'";
    statement += " ORDER BY rowid LIMIT ?";
    Query query(db, statement.constData());
    query.bind(1, "chat/" + scope);
    query.bind(2, limit);
    return rows(query);
}
QJsonArray Store::messagesById(const QString &scope, const QStringList &ids) const {
    if (ids.isEmpty()) return {};
    Query query(db, "SELECT body FROM (SELECT DISTINCT value FROM json_each(?)) AS ids CROSS JOIN items "
                    "ON items.space=? AND items.id=ids.value ORDER BY items.rowid");
    query.bind(1, jsonStrings(ids));
    query.bind(2, "chat/" + scope);
    return rows(query);
}
QJsonArray Store::jobsForMessages(const QStringList &ids) const {
    if (ids.isEmpty()) return {};
    Query query(db, "SELECT body FROM (SELECT DISTINCT value FROM json_each(?)) AS ids CROSS JOIN items "
                    "ON items.space='jobHeads' AND json_extract(CAST(body AS TEXT),'$.messageId')=ids.value ORDER BY items.rowid");
    query.bind(1, jsonStrings(ids));
    return rows(query);
}
QJsonArray Store::chatContext(const QString &scope, const QString &messageId, const QString &delegatedAt,
                              int turnLimit, qsizetype &before) const {
    before = 0;
    const auto space = "chat/" + scope;
    qint64 boundary = std::numeric_limits<qint64>::max();
    if (!messageId.isEmpty()) {
        Query query(db, "SELECT rowid FROM items WHERE space=? AND id=?");
        query.bind(1, space);
        query.bind(2, messageId);
        if (!query.next()) return {};
        boundary = query.number(0);
    } else {
        // Handed-off home requests have no message in the project's chat.
        Query query(db, "SELECT rowid FROM items WHERE space=? AND json_extract(CAST(body AS TEXT),'$.role')='user' "
                        "AND coalesce(json_extract(CAST(body AS TEXT),'$.createdAt'),'')>=? ORDER BY rowid LIMIT 1");
        query.bind(1, space);
        query.bind(2, delegatedAt);
        if (query.next()) boundary = query.number(0);
    }
    QList<QJsonObject> newest;
    QStringList turns;
    Query earlier(db, "SELECT body FROM items WHERE space=? AND rowid<? ORDER BY rowid DESC");
    earlier.bind(1, space);
    earlier.bind(2, boundary);
    while (turns.size() < turnLimit && earlier.next()) {
        const auto row = earlier.data(0).object();
        newest.append(row);
        if (row["role"] == "user" && !row["credentialSetup"].toBool()) turns.append(row["id"].toString());
    }
    QJsonArray history;
    for (auto it = newest.crbegin(); it != newest.crend(); ++it) history.append(*it);
    before = history.size();
    // A queued request may predate the assistant's reply to an earlier turn.
    if (!turns.isEmpty() && boundary != std::numeric_limits<qint64>::max()) {
        Query replies(db, "SELECT body FROM items WHERE space=? AND rowid>=? "
                          "AND json_extract(CAST(body AS TEXT),'$.role')='assistant' "
                          "AND json_extract(CAST(body AS TEXT),'$.replyTo') IN (SELECT value FROM json_each(?)) ORDER BY rowid");
        replies.bind(1, space);
        replies.bind(2, boundary);
        replies.bind(3, jsonStrings(turns));
        while (replies.next()) history.append(replies.data(0).object());
    }
    return history;
}
void Store::visitNewest(const QString &space, const std::function<bool(const QString &, const QJsonObject &)> &visit) const {
    Query query(db, "SELECT id,body FROM items WHERE space=? ORDER BY rowid DESC");
    query.bind(1, space);
    while (query.next()) {
        if (!visit(query.str(0), query.data(1).object()))
            return;
    }
}
void Store::put(const QString &space, const QString &id, const QJsonObject &v) {
    Query q(db, "INSERT INTO items(space,id,body) VALUES(?,?,?) ON CONFLICT(space,id) DO UPDATE SET "
                "body=excluded.body");
    q.bind(1, space);
    q.bind(2, id);
    q.json(3, QJsonDocument(v));
    q.next();
}
void Store::erase(const QString &space, const QString &id) {
    Query q(db, "DELETE FROM items WHERE space=? AND id=?");
    q.bind(1, space);
    q.bind(2, id);
    q.next();
}
bool Store::applied(const QString &id) const {
    if (id.isEmpty())
        return false;
    Query q(db, "SELECT 1 FROM applied WHERE id=?");
    q.bind(1, id);
    return q.next();
}
void Store::markApplied(const QString &id) {
    if (id.isEmpty())
        return;
    Query q(db, "INSERT OR IGNORE INTO applied(id) VALUES(?)");
    q.bind(1, id);
    q.next();
}
void Store::saveDocument(const QJsonObject &doc) {
    QString id = doc["id"].toString();
    put("documents", id, doc);
    if (doc["internalTimelineDraft"].toBool()) return;
    auto head = doc;
    head.remove("assets");
    head.remove("clips");
    head["durationMs"] = Edit::filmEnd(doc);
    head["assetCount"] = doc["assets"].toArray().size();
    for (auto v : doc["assets"].toArray()) {
        auto a = v.toObject();
        if (!a["thumbnail"].toString().isEmpty()) {
            head["thumbnail"] = a["thumbnail"];
            break;
        }
    }
    put("projects", id, head);
}
void Store::discardTimelineDraft(const QString &id) {
    if (!get("documents", id)["internalTimelineDraft"].toBool()) return;
    erase("documents", id);
    Query q(db, "DELETE FROM edits WHERE project=?");
    q.bind(1, id);
    q.next();
}
void Store::record(const QString &project, const QString &actor, const QString &label, const QString &round,
                   const QJsonArray &patch) {
    Query reset(db, "UPDATE edits SET retired=1 WHERE project=? AND undone=1 AND retired=0");
    reset.bind(1, project);
    reset.next();
    Query q(db, "INSERT INTO edits(project,actor,label,roundid,created,patch) VALUES(?,?,?,?,?,?)");
    q.bind(1, project);
    q.bind(2, actor);
    q.bind(3, label);
    q.bind(4, round);
    q.bind(5, nowISO());
    q.json(6, QJsonDocument(patch));
    q.next();
}
QJsonArray Store::history(const QString &id, int limit, bool includeChanges, const QString &actor, int offset) const {
    const QByteArray fields = includeChanges ? "seq,actor,label,roundid,created,undone,patch"
                                             : "seq,actor,label,roundid,created,undone";
    const QByteArray filter = actor.isEmpty() ? "" : " AND actor=?";
    const QByteArray sql = "SELECT " + fields + " FROM edits WHERE project=?" + filter + " ORDER BY seq DESC LIMIT ? OFFSET ?";
    Query q(db, sql.constData());
    q.bind(1, id);
    if (!actor.isEmpty())
        q.bind(2, actor);
    q.bind(actor.isEmpty() ? 2 : 3, limit);
    q.bind(actor.isEmpty() ? 3 : 4, offset);
    QJsonArray out;
    while (q.next()) {
        QJsonObject row{{"seq", q.number(0)},  {"actor", q.str(1)},     {"label", q.str(2)},
                        {"roundId", q.str(3)}, {"createdAt", q.str(4)}, {"undone", bool(q.number(5))}};
        if (includeChanges) {
            QJsonArray changes;
            for (auto v : q.data(6).array()) {
                auto change = v.toObject();
                const auto field = change["field"].toString();
                if (QStringList{"waveform", "filmstrip", "thumbnail", "proxyPath"}.contains(field))
                    continue;
                change.remove("index");
                for (auto k : {"before", "after"})
                    if (change[k].isObject()) {
                        auto value = change[k].toObject();
                        for (auto omitted : {"waveform", "filmstrip", "thumbnail", "proxyPath", "path"})
                            value.remove(omitted);
                        change[k] = value;
                    }
                changes << change;
                if (changes.size() >= 8)
                    break;
            }
            row["changes"] = changes;
        }
        out << row;
    }
    return out;
}
QJsonArray Store::undoEntries(const QString &id, bool redo, bool round) const {
    QString sql;
    if (redo)
        sql = "SELECT seq,patch,label FROM edits WHERE project=? AND undone=1 AND retired=0 ORDER BY undoOrder "
              "DESC LIMIT 1";
    else if (round)
        sql = "SELECT seq,patch,label FROM edits WHERE project=? AND undone=0 AND retired=0 AND "
              "roundid=(SELECT roundid FROM edits WHERE project=? AND actor='AI' AND roundid<>'' AND undone=0 "
              "AND retired=0 ORDER BY seq DESC LIMIT 1) ORDER BY seq DESC";
    else
        sql = "SELECT seq,patch,label FROM edits WHERE project=? AND undone=0 AND retired=0 ORDER BY seq DESC "
              "LIMIT 1";
    Query q(db, sql.toUtf8().constData());
    q.bind(1, id);
    if (round && !redo)
        q.bind(2, id);
    QJsonArray out;
    while (q.next())
        out.append(QJsonObject{{"seq", q.number(0)}, {"patch", q.data(1).array()}, {"label", q.str(2)}});
    return out;
}
void Store::markUndo(qint64 seq, bool undone) {
    Query q(db,
            "UPDATE edits SET undone=?,undoOrder=(SELECT COALESCE(MAX(undoOrder),0)+1 FROM edits) WHERE seq=?");
    q.bind(1, qint64(undone));
    q.bind(2, seq);
    q.next();
}

QVariantMap Store::usageReport(const QVariantMap &filters, int requestedPage, bool includeChoices) const {
    constexpr int pageSize = 30;
    const QStringList counters{"input", "output", "cached", "localHits", "cachedFrames", "remoteRequests",
                               "savedInputTokens", "savedOutputTokens", "ttsCharacters"};
    QStringList columns{
        "id", "rowid AS sequence", "body", "json_extract(CAST(body AS TEXT),'$.createdAt') AS stamp",
        "COALESCE(NULLIF(json_extract(CAST(body AS TEXT),'$.connectionId'),''),'@unknown') AS connection",
        "COALESCE(NULLIF(json_extract(CAST(body AS TEXT),'$.model'),''),'@unknown') AS model",
        "COALESCE(NULLIF(json_extract(CAST(body AS TEXT),'$.operation'),''),'@unknown') AS operation",
        "COALESCE(NULLIF(json_extract(CAST(body AS TEXT),'$.projectId'),''), "
        "CASE WHEN json_extract(CAST(body AS TEXT),'$.operation') IS NULL THEN '@unknown' ELSE '@none' END) AS project"};
    for (const auto &key : counters)
        columns << QString("json_extract(CAST(body AS TEXT),'$.%1') AS %1").arg(key);
    const QString ledger = "WITH ledger AS (SELECT " + columns.join(',') + " FROM items WHERE space='usage') ";

    const QString hitLocal = "COALESCE(localHits,0)>0";
    const QString hitFrame = "COALESCE(cachedFrames,0)>0";
    const QString hitServer = "COALESCE(cached,0)>0";
    const QString hasCacheReport = "(localHits IS NOT NULL OR cachedFrames IS NOT NULL OR cached IS NOT NULL)";
    const QMap<QString, QString> cacheConditions{
        {"local", hitLocal}, {"frame", hitFrame}, {"server", hitServer},
        {"miss", hasCacheReport + " AND NOT (" + hitLocal + " OR " + hitFrame + " OR " + hitServer + ")"},
        {"unknown", "NOT " + hasCacheReport}};
    QStringList tests, values;
    for (const auto &k : {"connection", "model", "project", "operation"}) {
        const auto value = filters.value(k).toString();
        if (!value.isEmpty()) {
            tests << QString(k) + "=?";
            values << value;
        }
    }
    const QString cache = filters.value("cache").toString();
    if (!cache.isEmpty() && cacheConditions.contains(cache))
        tests << cacheConditions.value(cache);
    QDate from, through;
    for (const auto &key : {"from", "through"}) {
        const auto iso = filters.value(key).toString();
        if (iso.isEmpty())
            continue;
        const auto d = QDate::fromString(iso, Qt::ISODate);
        if (!d.isValid())
            return {{"error", "请输入有效日期，格式为 YYYY-MM-DD"}};
        const bool isStart = qstrcmp(key, "from") == 0;
        if (isStart) from = d;
        else through = d;
        const auto midnight = (isStart ? d : d.addDays(1)).startOfDay().toUTC();
        tests << (isStart ? "julianday(stamp)>=julianday(?)" : "julianday(stamp)<julianday(?)");
        values << midnight.toString(Qt::ISODateWithMs);
    }
    if (from.isValid() && through.isValid() && from > through)
        return {{"error", "开始日期须早于或等于结束日期"}};
    const auto fromLedger = " FROM ledger" + (tests.isEmpty() ? QString{} : " WHERE " + tests.join(" AND "));
    const auto bindFilters = [&](Query &q) {
        for (qsizetype i = 0; i < values.size(); ++i)
            q.bind(i + 1, values[i]);
    };
    QStringList aggregates{"COUNT(*)"};
    for (const auto &field : counters)
        aggregates << "SUM(" + field + ")" << "COUNT(" + field + ")";
    // Only paired, valid provider measurements belong in the server-cache token denominator.
    const QString paired = "cached IS NOT NULL AND input>0 AND cached>=0 AND cached<=input";
    const QString plan = "operation IN ('plan','guidance') AND remoteRequests IS NOT NULL";
    for (const auto &expr : {paired + " THEN cached", paired + " THEN input",
                             plan + " THEN COALESCE(localHits,0)", plan + " THEN remoteRequests"})
        aggregates << "SUM(CASE WHEN " + expr + " END)";
    Query total(db, (ledger + "SELECT " + aggregates.join(',') + fromLedger).toUtf8().constData());
    bindFilters(total);
    total.next();
    const qint64 count = total.number(0);
    QVariantMap metrics, coverage;
    int column = 1;
    for (const auto &field : counters) {
        if (!total.missing(column))
            metrics[field] = total.number(column);
        coverage[field] = total.number(column + 1);
        column += 2;
    }
    for (const auto &field : {"pairedCached", "pairedInput", "planHits", "planRequests"}) {
        if (!total.missing(column))
            metrics[field] = total.number(column);
        ++column;
    }
    const int pages = qMax(1, int((count + pageSize - 1) / pageSize));
    const int page = qBound(0, requestedPage, pages - 1);
    Query detail(db, (ledger + "SELECT body,connection,model,project,operation" + fromLedger +
                      " ORDER BY julianday(stamp) DESC, sequence DESC LIMIT ? OFFSET ?").toUtf8().constData());
    bindFilters(detail);
    detail.bind(values.size() + 1, pageSize);
    detail.bind(values.size() + 2, qint64(page) * pageSize);
    QMap<QString, QString> connectionFallbacks, projectFallbacks;
    auto label = [&](const QString &key, const QString &snapshot, bool forProject) {
        if (!snapshot.isEmpty())
            return snapshot;
        if (key == "@none") return QStringLiteral("未关联项目");
        if (key == "@unknown") return QStringLiteral("未记录");
        auto &cache = forProject ? projectFallbacks : connectionFallbacks;
        if (!cache.contains(key)) {
            const auto fallback = !forProject && key == "local" ? QStringLiteral("本机") : key;
            cache.insert(key, get(forProject ? "projects" : "connections", key)["name"].toString(fallback));
        }
        return cache.value(key);
    };
    QVariantList rows;
    while (detail.next()) {
        auto row = detail.data(0).object().toVariantMap();
        row["connectionName"] = label(detail.str(1), row.value("connectionName").toString(), false);
        row["model"] = detail.str(2);
        row["projectName"] = label(detail.str(3), row.value("projectName").toString(), true);
        row["operation"] = detail.str(4);
        rows << row;
    }
    QVariantMap result{{"total", count}, {"page", page}, {"pages", pages}, {"rows", rows},
                       {"metrics", metrics}, {"coverage", coverage}};
    if (includeChoices) {
        Query facets(db, (ledger + "SELECT connection,model,project,operation,"
                          "json_extract(CAST(body AS TEXT),'$.connectionName'),"
                          "json_extract(CAST(body AS TEXT),'$.projectName') FROM ledger ORDER BY sequence DESC")
                         .toUtf8().constData());
        QMap<QString, QMap<QString, QString>> dimensions;
        while (facets.next()) {
            const QString connection = facets.str(0), project = facets.str(2);
            if (!dimensions["connections"].contains(connection))
                dimensions["connections"].insert(connection, label(connection, facets.str(4), false));
            if (!dimensions["projects"].contains(project))
                dimensions["projects"].insert(project, label(project, facets.str(5), true));
            for (auto [name, index] : {std::pair{"models", 1}, std::pair{"operations", 3}}) {
                const QString key = facets.str(index);
                dimensions[name].insert(key, key == "@unknown" ? QStringLiteral("未记录") : key);
            }
        }
        QVariantMap choices;
        for (auto it = dimensions.cbegin(); it != dimensions.cend(); ++it) {
            QVariantList options;
            for (auto v = it->cbegin(); v != it->cend(); ++v)
                options << QVariantMap{{"key", v.key()}, {"name", v.value()}};
            std::sort(options.begin(), options.end(), [](const QVariant &a, const QVariant &b) {
                return QString::localeAwareCompare(a.toMap().value("name").toString(),
                                                   b.toMap().value("name").toString()) < 0;
            });
            choices[it.key()] = options;
        }
        result["choices"] = choices;
    }
    return result;
}
