#include "store.h"
#include "diagnostics.h"
#include "edits.h"
#include <QCryptographicHash>
#include <QDateTime>
#include <QHash>
#include <QSet>
#include <cmath>
#include <utility>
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
    void bindBlob(int i, const QByteArray &bytes) {
        check(db, bytes.isEmpty() ? sqlite3_bind_zeroblob(st, i, 0)
                                  : sqlite3_bind_blob(st, i, bytes.constData(), bytes.size(), SQLITE_TRANSIENT));
    }
    QByteArray blob(int col) const {
        return QByteArray(static_cast<const char *>(sqlite3_column_blob(st, col)), sqlite3_column_bytes(st, col));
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
    writeTransaction_=true;
    try {
        op();
        sql("COMMIT");
        writeTransaction_=false;
    } catch (...) {
        sqlite3_exec(db, "ROLLBACK", nullptr, nullptr, nullptr);
        writeTransaction_=false;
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
std::optional<QByteArray> Store::manualExportMarkerBody() const {
    Query q(db, "SELECT CAST(body AS BLOB) FROM items WHERE space='app' AND id='manualExport'");
    if (!q.next())
        return std::nullopt;
    return q.blob(0);
}
std::optional<QJsonObject> Store::manualExportRecord(const QString &id) const {
    Query q(db, "SELECT body FROM items WHERE space='exports' AND id=?");
    q.bind(1, id);
    if (!q.next())
        return std::nullopt;
    // An empty/invalid object is present, not a missing record to reconstruct.
    return QJsonDocument::fromJson(q.blob(0)).object();
}
QJsonArray Store::manualExportRows() const {
    Query q(db, "SELECT body FROM items WHERE space='exports' ORDER BY rowid");
    QJsonArray rows;
    while (q.next()) {
        const auto row = QJsonDocument::fromJson(q.blob(0)).object();
        if (!row.isEmpty())
            rows.append(row);
    }
    return rows;
}
bool Store::isolateManualExportMarker(const QString &archiveId, const QByteArray &expectedBody) {
    if (!writeTransaction_ || archiveId.isEmpty())
        return false;
    // Move only the exact pending app record. No parse/serialize and no
    // change to any exports row, draft, path or physical file.
    Query q(db, "UPDATE items SET space='manualExportRecoveryIsolated', id=? "
                "WHERE space='app' AND id='manualExport' AND CAST(body AS BLOB)=?");
    q.bind(1, archiveId);
    q.bindBlob(2, expectedBody);
    q.next();
    return sqlite3_changes(db) == 1;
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
        // These remain visible in local chat/archival APIs, but never
        // become model context, including when a later turn was queued.
        if(row["localEvidenceOnly"]==true)continue;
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
        while (replies.next()) {
            const auto row=replies.data(0).object();
            if(row["localEvidenceOnly"]!=true)history.append(row);
        }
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
bool Store::hasRoundEdits(const QString&projectId,const QString&roundId)const{
    if(projectId.isEmpty()||roundId.isEmpty())return false;
    Query q(db,"SELECT 1 FROM edits WHERE project=? AND roundid=? LIMIT 1");
    q.bind(1,projectId);q.bind(2,roundId);return q.next();
}
bool Store::hasSingleActiveAIRoundEdit(const QString&projectId,const QString&roundId)const{
    return hasActiveAIRoundEdits(projectId,roundId,1);
}
bool Store::hasActiveAIRoundEdits(const QString&projectId,const QString&roundId,qsizetype count)const{
    if(projectId.isEmpty()||roundId.isEmpty()||count<=0||count>512)return false;
    Query q(db,"SELECT actor,undone,retired FROM edits WHERE project=? AND roundid=? LIMIT ?");
    q.bind(1,projectId);q.bind(2,roundId);q.bind(3,qint64(count)+1);
    qsizetype actual=0;while(q.next()){if(q.str(0)!="AI"||q.number(1)!=0||q.number(2)!=0||++actual>count)return false;}
    return actual==count;
}
// A derived view of the existing undo journal, never a second source of truth.
// Keys remain local. Only fixed field names may accompany an authorized clip.
QJsonObject Store::manualClipFields(const QJsonObject &document) const {
    const auto project = document.value("id").toString();
    QHash<QString, QJsonObject> current;
    for (const auto &v : document.value("clips").toArray()) {
        const auto row = v.toObject();
        const auto id = row.value("id").toString();
        if (id.isEmpty() || current.contains(id)) return {};
        current.insert(id, row);
    }
    if (project.isEmpty() || current.isEmpty()) return {};
    static const QSet<QString> allowed{"startMs","durationMs","sourceDurationMs","inMs","speed",
        "volume","fadeInMs","fadeOutMs","disabled","text","opacity","fontSize","color",
        "transition","scale","rotation","offsetX","offsetY","audioDetached","captionX","captionY",
        "fontSizeRatio","outlineWidthRatio","outlineWidth","outlineColor","outlineEnabled","fontFamily","verticalAlign","bold"};
    QJsonObject result;
    QHash<QString, QSet<QString>> seen;
    Query q(db, "SELECT actor,patch FROM edits WHERE project=? AND undone=0 AND retired=0 ORDER BY seq DESC");
    q.bind(1, project);
    while (!current.isEmpty() && q.next()) {
        const bool manual = q.str(0) == "用户";
        const auto patch = q.data(1).array();
        for (auto it = patch.constEnd(); it != patch.constBegin();) {
            const auto change = (*--it).toObject();
            if (change.value("space") != "clips") continue;
            const auto id = change.value("id").toString();
            if (!current.contains(id)) continue;
            const auto field = change.value("field").toString();
            const auto after = change.value("after");
            if (field.isEmpty()) {
                // Stop at the current incarnation, even for a reused identifier.
                current.remove(id);
                if (!manual || after.toObject().value("id") != id) continue;
            } else {
                if (!allowed.contains(field) || seen[id].contains(field)) continue;
                seen[id].insert(field);
                if (!manual || current.value(id).value(field) != after) continue;
            }
            auto names = result.value(id).toArray();
            names.append(field.isEmpty() ? QStringLiteral("created") : field);
            result[id] = names;
        }
    }
    return result;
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
                // Exact array order is private replay metadata. History
                // summaries (including assistant context) need the recorded
                // edit label, not a potentially large list of stable IDs.
                if (change.value("space") == "entityOrder") continue;
                const auto field = change["field"].toString();
                if (QStringList{"waveform", "filmstrip", "thumbnail", "proxyPath"}.contains(field))
                    continue;
                change.remove("index");
                change.remove("replayOverlap"); // private exact replay geometry, not a semantic edit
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
QJsonObject Store::readSelectedPlanTail(const QString &project,
        const std::function<QJsonObject(const QJsonObject &,const QJsonArray &,bool)> &inspect) const {
    if (!inspect || project.isEmpty() || project.size()>96 || writeTransaction_ ||
        sqlite3_get_autocommit(db)==0) return {};
    // Do not inherit an earlier reader's snapshot via synchronous reentry.
    for (auto *st=sqlite3_next_stmt(db,nullptr);st;st=sqlite3_next_stmt(db,st))
        if (sqlite3_stmt_busy(st)) return {};
    // Leave the first cursor on SQLITE_ROW until *after* inspect returns.
    // All nested SELECTs on the same connection share its SQLite read snapshot.
    Query pin(db,"SELECT body FROM items WHERE space='documents' AND id=? AND "
                 "typeof(body)='blob' AND length(body) BETWEEN 2 AND 4194304");
    pin.bind(1,project);
    if (!pin.next()) return {};
    const auto bytes=pin.blob(0);
    const auto parsed=QJsonDocument::fromJson(bytes);
    if (!parsed.isObject() || parsed.toJson(QJsonDocument::Compact)!=bytes) return {};
    auto doc=parsed.object();
    if (doc.value("id")!=project || !doc.value("clips").isArray() || !doc.value("assets").isArray() ||
        doc.value("clips").toArray().size()>1200 || doc.value("assets").toArray().size()>512) return {};
    Edit::updateFrameRate(doc); // same normalization as Store::get
    // The later native-only uniqueness read may need every edit of
    // this project. Cap its range up front; a large old project still
    // opens, edits, saves and exports normally without this optional proof.
    {
        Query count(db,"SELECT 1 FROM edits INDEXED BY edits_project WHERE project=? LIMIT 1 OFFSET 4096");
        count.bind(1,project);
        if (count.next()) return {};
    }
    QJsonArray rows;
    bool capped=false;
    {
        // Include inactive edits and unknown actors. Never silently step
        // over a second AI, retired branch, malformed or truncated patch.
        Query q(db,R"sql(
SELECT seq,actor,roundid,undone,retired,undoOrder,
    typeof(actor)='text' AND length(CAST(actor AS BLOB)) BETWEEN 1 AND 32
    AND typeof(roundid)='text' AND length(CAST(roundid AS BLOB))<=128
    AND typeof(undone)='integer' AND typeof(retired)='integer' AND typeof(undoOrder)='integer'
    AND typeof(patch)='blob' AND length(patch) BETWEEN 3 AND 1048576, patch
FROM edits WHERE project=? ORDER BY seq DESC LIMIT 34
)sql");
        q.bind(1,project);
        qint64 total=0;
        while (q.next()) {
            if (rows.size()==33) { capped=true; break; }
            const auto seq=q.number(0), undone=q.number(3), retired=q.number(4), order=q.number(5);
            if (q.number(6)!=1 || seq<=0 || (undone!=0 && undone!=1) || (retired!=0 && retired!=1) ||
                (retired && !undone) || order<0 || (undone && !order)) return {};
            const auto raw=q.blob(7);
            if ((total+=raw.size())>4194304) return {};
            const auto patch=QJsonDocument::fromJson(raw);
            if (!patch.isArray() || patch.array().isEmpty() || patch.array().size()>1201 ||
                patch.toJson(QJsonDocument::Compact)!=raw) return {};
            const auto actor=q.str(1);
            rows.append(QJsonObject{{"seq",seq},{"actor",actor},{"round",q.str(2)},{"undone",bool(undone)},
                                    {"retired",bool(retired)},{"undoOrder",order},{"patch",patch.array()}});
            if (actor=="AI") break;
        }
    }
    return inspect(doc,rows,capped);
}

QJsonObject Store::selectedPlanTerminalReply(const QString &project,const QString &job,const QString &owner) const {
    // Under the live document cursor, admit exactly the owner-bound job
    // head. A missing expression index is not permission to scan other jobs.
    {
        Query head(db,"SELECT id FROM items INDEXED BY jobs_message WHERE space='jobHeads' "
                      "AND json_extract(CAST(body AS TEXT),'$.messageId')=? LIMIT 2");
        head.bind(1,owner);
        if (!head.next() || head.str(0)!=job || head.next()) return {};
    }
    // Bound work *before* JSON parsing. Require the whole current project
    // chat to fit, not just the newest suffix: a second reply is ambiguous.
    const auto space=QStringLiteral("chat/")+project;
    qint64 rows=0,total=0;
    {
        Query size(db,"SELECT length(CAST(id AS BLOB)),typeof(body)='blob',length(body) "
                      "FROM items INDEXED BY items_space_sequence WHERE space=? LIMIT 129");
        size.bind(1,space);
        while (size.next()) {
            const auto n=size.number(2);
            if (++rows>128 || size.number(0)<1 || size.number(0)>128 ||
                !size.number(1) || n<2 || n>262144 || (total+=n)>2097152) return {};
        }
    }
    if (!rows) return {};
    QJsonObject result;
    Query q(db,"SELECT id,body FROM items INDEXED BY items_space_sequence WHERE space=? LIMIT 129");
    q.bind(1,space);
    while (q.next()) {
        const auto raw=q.blob(1);
        if (--rows<0 || raw.size()<2 || raw.size()>262144 || (total-=raw.size())<0) return {};
        const auto d=QJsonDocument::fromJson(raw);
        if (!d.isObject() || d.toJson(QJsonDocument::Compact)!=raw) return {};
        const auto row=d.object();
        if (row.value("id")!=q.str(0)) return {};
        if (row.value("jobId")!=job && row.value("replyTo")!=owner) continue;
        if (!result.isEmpty() || row.value("jobId")!=job || row.value("replyTo")!=owner ||
            raw.size()>65536) return {};
        result=row;
    }
    if (rows || total) return {};
    return result;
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


namespace {
constexpr int guardedHistoryRows=512, guardedRoundRows=64;
constexpr qint64 historyTotalBytes=8388608;
const QString historyWitnessSpace=QStringLiteral("nativeHistoryReplay/v1");
constexpr char staleHistory[]="编辑历史或草稿已变化，未修改。";
constexpr char unsupportedHistory[]="当前历史无法安全撤销或重做，未修改。";

// A policy refusal leaves the saved status intact. A failed save, cursor
// or post-write readback is still a StoreError, never a successful edit.
void historyRequire(bool yes,const char *why=staleHistory) {
    if (!yes) throw Store::EditHistory::Rejected(why);
}
void historyWritten(bool yes) {
    if (!yes) throw StoreError("历史保存核对失败，请重开核对");
}
bool historyProject(const QString &id) { return !id.isEmpty(); }
bool witnessedHistoryProject(const QString &id) {
    const QUuid uuid(id);
    return !uuid.isNull() && uuid.toString(QUuid::WithoutBraces)==id;
}
bool sparseHistoryValue(const QJsonValue &value) {
    return value.isUndefined() || value.isNull();
}
QJsonObject plainManualHistoryShape(QJsonObject doc) {
    // A legacy absent or null list had the ordinary native empty-list
    // semantics. This is only a roundtrip comparison, not a write or CAS basis.
    for (auto k:{"assets","clips"})
        if (sparseHistoryValue(doc.value(k))) doc[k]=QJsonArray{};
    return doc;
}
bool historyName(const QJsonValue &v,qsizetype max=128) {
    const auto s=v.toString();
    return v.isString() && !s.isEmpty() && s.size()<=max && !s.contains(QChar(0));
}
bool historyWhole(const QJsonValue &v,qint64 min,qint64 max=9007199254740991LL) {
    const auto n=v.toInteger(-1);
    return v.isDouble() && n>=min && n<=max;
}
QString historyDigest(const QByteArray &bytes) {
    return QString::fromLatin1(QCryptographicHash::hash(bytes,QCryptographicHash::Sha256).toHex());
}
QString historyShape(QJsonObject value) {
    value.remove("revision");
    value.remove("updatedAt");
    value.remove("openedAt");
    const auto bytes=QJsonDocument(value).toJson(QJsonDocument::Compact);
    return bytes.size()<=historyTotalBytes ? historyDigest(bytes) : QString{};
}
struct HistoryRow {
    qint64 seq=0, order=0;
    QString actor, round, label, digest;
    bool undone=false, retired=false;
    QJsonArray patch;
};
constexpr char historyColumns[] =
    "seq,actor,roundid,label,undone,retired,undoOrder,"
    "typeof(actor)='text' AND length(CAST(actor AS BLOB)) BETWEEN 1 AND 64 "
    "AND typeof(roundid)='text' AND length(CAST(roundid AS BLOB))<=512 "
    "AND typeof(label)='text' AND length(CAST(label AS BLOB))<=4096 "
    "AND typeof(undone)='integer' AND typeof(retired)='integer' AND typeof(undoOrder)='integer' "
    "AND typeof(patch)='blob' AND length(patch) BETWEEN 3 AND 1048576,"
    "CASE WHEN typeof(patch)='blob' AND length(patch) BETWEEN 3 AND 1048576 THEN patch END";

bool validHistoryPatch(const QJsonArray &a) {
    if (a.isEmpty() || a.size()>2048) return false;
    QSet<QString> seen, whole, fieldEntities;
    for (const auto &v:a) {
        const auto op=v.toObject();
        const auto space=op.value("space").toString();
        const auto id=op.value("id").toString(), field=op.value("field").toString(),
                   sub=op.value("subfield").toString();
        if (space=="entityOrder") {
            const auto entity=op.value("entitySpace").toString();
            if ((entity!="clips" && entity!="assets") || op.size()!=5 || op.value("version")!=1 ||
                !op.value("beforeOrder").isArray() || !op.value("afterOrder").isArray() ||
                seen.contains("order:"+entity)) return false;
            for (auto k:{"beforeOrder","afterOrder"}) {
                QSet<QString> list;
                for (const auto &item:op.value(k).toArray()) {
                    if (!historyName(item) || list.contains(item.toString())) return false;
                    list.insert(item.toString());
                }
            }
            seen.insert("order:"+entity);
            continue;
        }
        if ((space!="clips" && space!="assets" && space!="project") ||
            !op.value("id").isString() || (space=="project" ? !id.isEmpty() : !historyName(op.value("id"))))
            return false;
        const bool fieldOperation=op.contains("field"), nested=op.contains("subfield");
        const bool before=op.contains("before"), after=op.contains("after");
        if ((!before && !after) || op.value("before")==op.value("after")) return false;
        if (fieldOperation) {
            if (!historyName(op.value("field")) || field=="id" || op.contains("index") ||
                (space=="project" && (field=="clips" || field=="assets" || field=="revision" ||
                                      field=="openedAt" || field=="updatedAt" || field=="createdAt")) ||
                (nested && (space=="project" || field!="look" || !historyName(op.value("subfield"))))) return false;
        } else {
            const auto entity=op.value(before?"before":"after");
            if (space=="project" || nested || before==after || !historyWhole(op.value("index"),0) ||
                !entity.isObject() || entity.toObject().value("id")!=id) return false;
        }
        for (auto i=op.constBegin();i!=op.constEnd();++i)
            if (i.key()!="space" && i.key()!="id" && i.key()!="field" && i.key()!="subfield" &&
                i.key()!="before" && i.key()!="after" && i.key()!="index" &&
                !(i.key()=="replayOverlap" && space=="clips" && i.value().isArray())) return false;
        const auto entity=space+QChar(0)+id;
        if (fieldOperation) {
            if (whole.contains(entity)) return false;
            fieldEntities.insert(entity);
        } else {
            if (fieldEntities.contains(entity)) return false;
            whole.insert(entity);
        }
        const auto key=entity+QChar(0)+field+QChar(0)+sub;
        if (seen.contains(key)) return false;
        seen.insert(key);
    }
    return true;
}
HistoryRow historyReadRow(Query &q,qint64 &total) {
    HistoryRow r;
    r.seq=q.number(0); r.order=q.number(6);
    const auto undone=q.number(4), retired=q.number(5);
    historyRequire(q.number(7)==1 && r.seq>0 && r.order>=0 && (undone==0 || undone==1) &&
        (retired==0 || retired==1) && (!retired || undone)); // an old row may have no recorded cursor
    const auto raw=q.blob(8);
    historyRequire((total+=raw.size())<=historyTotalBytes,unsupportedHistory);
    const auto parsed=QJsonDocument::fromJson(raw);
    historyRequire(parsed.isArray() && parsed.toJson(QJsonDocument::Compact)==raw &&
        validHistoryPatch(parsed.array()));
    r.actor=q.str(1); r.round=q.str(2); r.label=q.str(3); r.undone=undone; r.retired=retired;
    r.patch=parsed.array(); r.digest=historyDigest(raw);
    return r;
}
void boundedHistory(sqlite3 *db,const QString &project) {
    // Index-ordered metadata admission, before scanning or decoding the raw
    // history of this scope. Other projects are not walked for attribution.
    Query q(db,"SELECT seq FROM edits WHERE project=? ORDER BY seq DESC LIMIT 513");
    q.bind(1,project);
    int n=0;
    while (q.next()) historyRequire(++n<=guardedHistoryRows,unsupportedHistory);
}
QList<HistoryRow> historyTargets(sqlite3 *db,const QString &project,bool redo,bool round) {
    if (round) boundedHistory(db,project);
    const auto sql=QByteArray("SELECT ")+historyColumns+" FROM edits WHERE project=? AND retired=0 AND "+
        (redo ? QByteArray("undone=1 ORDER BY undoOrder DESC LIMIT 2") :
         round ? QByteArray("undone=0 AND roundid=(SELECT roundid FROM edits WHERE project=? AND actor='AI' "
                            "AND roundid<>'' AND undone=0 AND retired=0 ORDER BY seq DESC LIMIT 1) ORDER BY seq DESC LIMIT 65") :
                 QByteArray("undone=0 ORDER BY seq DESC LIMIT 1"));
    Query q(db,sql.constData());
    q.bind(1,project);
    if (round) q.bind(2,project);
    QList<HistoryRow> out;
    qint64 bytes=0;
    while (q.next()) {
        if (redo && !out.isEmpty()) {
            historyRequire(out.first().order>q.number(6)); // never choose an ambiguous cursor
            break;
        }
        historyRequire(out.size()<guardedRoundRows,unsupportedHistory);
        auto row=historyReadRow(q,bytes);
        historyRequire(row.undone==redo && !row.retired);
        out.append(std::move(row));
    }
    return out;
}
QJsonArray historyTargetDisplay(const QList<HistoryRow> &rows) {
    QJsonArray result;
    for (const auto &r:rows) result.append(QJsonObject{{"seq",r.seq},{"patch",r.patch},{"label",r.label},
        {"actor",r.actor},{"round",r.round},{"undone",r.undone},{"retired",r.retired},{"undoOrder",r.order}});
    return result;
}
QList<HistoryRow> historyUniverse(sqlite3 *db,const QString &project) {
    boundedHistory(db,project);
    const auto sql=QByteArray("SELECT ")+historyColumns+" FROM edits WHERE project=? ORDER BY seq DESC LIMIT 513";
    Query q(db,sql.constData());
    q.bind(1,project);
    QList<HistoryRow> out;
    qint64 total=0;
    while (q.next()) {
        historyRequire(out.size()<guardedHistoryRows,unsupportedHistory);
        out.append(historyReadRow(q,total));
    }
    return out;
}

struct HistoryWitness {
    QList<qsizetype> effective;
    qint64 group=-1;
    bool native=false;
    QString shape;
};
QString historyWitnessKey(const HistoryRow &r) { return QString::number(r.seq); }
QList<qsizetype> historyAll(const HistoryRow &r) {
    QList<qsizetype> out;
    for (qsizetype i=0;i<r.patch.size();++i) out.append(i);
    return out;
}
std::optional<HistoryWitness> readHistoryWitness(const QJsonObject &w,const QString &project,const HistoryRow &r) {
    if (w.size()!=10 || w.value("version")!=1 || w.value("project")!=project || w.value("seq")!=r.seq ||
        r.actor!="AI" || r.order<=0 || w.value("order")!=r.order || w.value("patch")!=r.digest ||
        w.value("undone")!=r.undone || !w.value("native").isBool() || !historyWhole(w.value("group"),1) ||
        !w.value("indices").isArray() || !w.value("shape").isString()) return {};
    HistoryWitness out;
    out.native=w.value("native").toBool();
    out.group=w.value("group").toInteger();
    out.shape=w.value("shape").toString();
    qsizetype last=-1;
    for (const auto &v:w.value("indices").toArray()) {
        if (!historyWhole(v,last+1,r.patch.size()-1)) return {};
        last=qsizetype(v.toInteger());
        out.effective.append(last);
    }
    if (out.native ? (out.shape.size()!=64 || out.effective!=historyAll(r)) : !out.shape.isEmpty()) return {};
    return out;
}
QJsonObject historyWitness(const QString &project,const HistoryRow &r,const HistoryWitness &w,qint64 order,bool undone) {
    QJsonArray list;
    for (auto index:w.effective) list.append(qint64(index));
    return {{"version",1},{"project",project},{"seq",r.seq},{"order",order},{"patch",r.digest},
            {"undone",undone},{"native",w.native},{"group",w.group},{"indices",list},{"shape",w.shape}};
}

bool historyReplayExact(QJsonObject &shadow,const QJsonArray &delta,bool reverse) {
    if (delta.isEmpty()) return true;
    auto candidate=shadow;
    if (Edit::replay(candidate,delta,reverse)!=0 || candidate==shadow) return false;
    auto original=candidate;
    if (Edit::replay(original,delta,!reverse)!=0 || original!=shadow) return false;
    shadow=std::move(candidate);
    return true;
}


// Native, non-retired undo receipts are transparent only as one exact
// adjacent chain. Every shape check is paired with strict replay on a value
// copy, never an independent receipt-hash match or DB replay.
constexpr qsizetype exactNeighborLimit=24;
// Project names and manual gain changes can commute with a disjoint
// edit. Validate the suffix in reverse on a disposable copy. The actual
// undo and redo must still round-trip with the manual values in place.
bool independentManualRow(const HistoryRow &r) {
    if (r.actor!="用户" || r.undone || r.retired || r.order || r.patch.isEmpty()) return false;
    for (const auto &part:r.patch) {
        const auto p=part.toObject();
        if (p.contains("subfield") || p.contains("replayOverlap")) return false;
        if (p.value("space")=="project" && (p.value("field")=="name" || p.value("field")=="nameManual")) continue;
        if (p.value("space")=="clips" && p.value("field")=="volume" &&
            p.value("after").isDouble() && p.value("after").toDouble()>=0 && p.value("after").toDouble()<=4) continue;
        return false;
    }
    return true;
}
bool stripManualTail(QJsonObject &copy,const QList<HistoryRow> &universe,qint64 afterSeq) {
    qsizetype count=0;
    for(const auto &r:universe) {
        if(r.seq<=afterSeq || !independentManualRow(r)) break;
        if(++count>exactNeighborLimit || !historyReplayExact(copy,r.patch,true)) return false;
    }
    return true;
}
bool inactiveNativeTail(const QJsonObject &at,const QList<HistoryRow> &universe,
        const QHash<qint64,HistoryWitness> &known,qint64 afterSeq,
        qint64 orderCeiling=std::numeric_limits<qint64>::max()) {
    auto copy=at;
    if(!stripManualTail(copy,universe,afterSeq))return false;
    bool inManualTail=false;
    qsizetype vertices=0;
    for (auto it=universe.crbegin();it!=universe.crend();++it) {
        const auto &r=*it; // ascending seq must also be next-to-last redo order
        if (r.seq<=afterSeq) continue;
        if (independentManualRow(r)) {inManualTail=true;continue;}
        if (inManualTail) return false;
        const auto witness=known.constFind(r.seq);
        if (++vertices>exactNeighborLimit || !r.undone || r.retired || r.order<=0 || r.order>=orderCeiling ||
            witness==known.constEnd() || !witness->native || witness->shape.isEmpty() ||
            historyShape(copy)!=witness->shape || !historyReplayExact(copy,r.patch,false)) return false;
        orderCeiling=r.order;
    }
    return true;
}

bool priorNativeReplays(const QJsonObject &at,const QList<HistoryRow> &universe,
        const QHash<qint64,HistoryWitness> &known,qint64 beforeSeq) {
    qint64 earliest=beforeSeq;
    for (const auto &r:universe)
        if (r.seq<beforeSeq && (r.order>0 || r.undone)) earliest=qMin(earliest,r.seq);
    if (earliest==beforeSeq) return true;
    // A retired branch must still match its fork, including all manual
    // changes made before the fork. Never cross interposed manual writers
    // when any active AI replay would depend on their order.
    bool manualPrefix=true;
    for(const auto &r:universe) {
        if(r.seq<earliest)break;
        if(r.seq<beforeSeq && !(r.retired && r.undone) &&
           (r.actor!="用户" || r.undone || r.retired)) {manualPrefix=false;break;}
    }
    auto copy=at;
    if(!stripManualTail(copy,universe,beforeSeq))return false;
    qsizetype vertices=0;
    qint64 orderCeiling=std::numeric_limits<qint64>::max();
    bool afterLastReplay=true;
    for (const auto &r:universe) {
        if (r.seq>=beforeSeq) continue;
        if (r.seq<earliest) break;
        const auto witness=known.constFind(r.seq);
        // Uninterrupted edits after the last replay must exactly reverse
        // back to its saved state. Never jump over a writer between replays.
        if (afterLastReplay && !r.order && !r.undone && !r.retired) {
            if (++vertices>exactNeighborLimit || !historyReplayExact(copy,r.patch,true)) return false;
            continue;
        }
        afterLastReplay=false;
        // A new edit after undo retires the old redo branch. Prove that
        // branch from the exact fork on a disposable copy. It must never
        // advance the active history or become eligible for redo again.
        if (r.retired && r.undone) {
            auto fork=copy;
            if (++vertices>exactNeighborLimit || r.order<=0 || r.order>=orderCeiling ||
                witness==known.constEnd() || !witness->native ||
                historyShape(fork)!=witness->shape || !historyReplayExact(fork,r.patch,false)) return false;
            orderCeiling=r.order;
            continue;
        }
        if(manualPrefix) {
            if(++vertices>exactNeighborLimit || !historyReplayExact(copy,r.patch,true))return false;
            continue;
        }
        // No jumping around an interposed manual writer, even if a later
        // native replay or two text edits happened to leave the same bytes.
        if (++vertices>exactNeighborLimit || r.undone || r.retired || r.order<=0 || r.order>=orderCeiling ||
            witness==known.constEnd() || !witness->native || witness->shape.isEmpty() ||
            !historyReplayExact(copy,r.patch,true) || historyShape(copy)!=witness->shape) return false;
        orderCeiling=r.order;
    }
    return true;
}

bool mappingField(const QString &field) {
    static const QSet<QString> keys{"startMs","durationMs","inMs","sourceDurationMs","speed"};
    return keys.contains(field);
}
bool videoSeamField(const QString &field) {
    static const QSet<QString> keys{"transition","transitionHold","transitionMs","videoLane","videoLaneOrder",
        "disabled","fadeInMs","fadeOutMs","audioFadeInMs","audioFadeOutMs"};
    return keys.contains(field);
}
bool captionTimeField(const QString &field) {
    return field=="startMs" || field=="durationMs" || field=="inMs" || field=="autoReadingMs";
}
bool materialLinkField(const QString &field) {
    static const QSet<QString> keys{"assetId","track","pairId","generatedCaption","generatedState","separatedFrom",
        "sourceClipId","linkedClipId","parentClipId","generatedFrom","transcribedFrom","transcriptionOriginal",
        "captionSourceId","sourceCaptionId","paragraphVoiceId","voiceClipId","captionClipId"};
    return keys.contains(field);
}
using ClipRows=QHash<QString,QJsonObject>;
ClipRows historyRows(const QJsonArray &array) {
    historyRequire(array.size()<=1200,unsupportedHistory);
    ClipRows rows;
    for (const auto &v:array) {
        const auto row=v.toObject();
        const auto id=row.value("id").toString();
        historyRequire(historyName(row.value("id")) && !rows.contains(id));
        rows.insert(id,row);
    }
    return rows;
}
bool presentHistoryField(const QJsonValue &v) {
    return !v.isUndefined() && !v.isNull() && v!="" && v!=false;
}
bool linkedHistoryCaption(const QJsonObject &row) {
    for (const auto *k:{"pairId","generatedCaption","generatedState","sourceClipId","linkedClipId","parentClipId",
                        "generatedFrom","transcribedFrom","transcriptionOriginal","captionSourceId","sourceCaptionId",
                        "paragraphVoiceId","voiceClipId","captionClipId"})
        if (presentHistoryField(row.value(k))) return true;
    return false;
}
struct HistoryFences {
    QSet<QString> life, text, captionTime, volume;
    bool video=false;
    void observe(const QJsonObject &p,const ClipRows &clips) {
        if (p.value("space")!="clips") { video=true; return; }
        const auto id=p.value("id").toString(), field=p.value("field").toString();
        const auto row=clips.value(id);
        if (field.isEmpty() || materialLinkField(field)) {
            life.insert(id);
            if (row.value("track")!="subtitle" ||
                p.value("before").toObject().value("track")=="video" ||
                p.value("after").toObject().value("track")=="video" || field=="track") video=true;
            return;
        }
        if (field=="volume" || field=="audioDetached" || field=="disabled" || p.contains("replayOverlap")) volume.insert(id);
        if (field=="text") text.insert(id);
        if (captionTimeField(field) || field=="disabled") captionTime.insert(id);
        if (row.value("track")!="subtitle" &&
            (mappingField(field) || videoSeamField(field) || p.contains("replayOverlap"))) video=true;
    }
};

bool safeVideoClock(const QJsonObject &clip,const ClipRows &assets) {
    const auto asset=assets.value(clip.value("assetId").toString());
    if (clip.value("track")!="video" || presentHistoryField(clip.value("videoLane")) ||
        clip.value("disabled")==true || asset.value("kind")!="video" || asset.value("missing")==true) return false;
    for (const auto *k:{"reverse","reversed","isReversed","reversePlayback","timeMap","timeWarp","speedCurve",
                        "rateCurve","speedRamp","transition","transitionHold","transitionMs"})
        if (presentHistoryField(clip.value(k)) && clip.value(k)!=0) return false;
    const auto at=clip.value("startMs"), duration=clip.value("durationMs"), in=clip.value("inMs");
    const auto explicitSpan=clip.value("sourceDurationMs"), speed=clip.value("speed");
    const auto source=asset.value("durationMs");
    const auto rate=speed.toDouble(1.0);
    if ((!speed.isUndefined() && !speed.isNull() && !speed.isDouble()) || !std::isfinite(rate) ||
        rate<0.1 || rate>10 || !historyWhole(at,0,3000000000LL) ||
        !historyWhole(duration,1,3000000000LL) || !historyWhole(in,0,3000000000LL) ||
        !historyWhole(source,1,3000000000LL) || at.toInteger()>3000000000LL-duration.toInteger() ||
        (!explicitSpan.isUndefined() && !explicitSpan.isNull() && !historyWhole(explicitSpan,1,3000000000LL))) return false;
    const auto span=explicitSpan.toInteger(qRound64(duration.toDouble()*rate));
    return span>0 && span<=source.toInteger()-in.toInteger();
}
bool safeCaptionClock(const QJsonObject &clip) {
    const auto start=clip.value("startMs"), duration=clip.value("durationMs");
    return !linkedHistoryCaption(clip) && !presentHistoryField(clip.value("assetId")) &&
        historyWhole(start,0,3000000000LL) &&
        historyWhole(duration,1,3000000000LL) && start.toInteger()<=3000000000LL-duration.toInteger();
}
struct HistoryEffect {
    QJsonArray delta;
    QList<qsizetype> effective;
    qsizetype conflicts=0; // retained entries whose direct current side also differed
};

// Isolate independently editable subtitle fields, gain and video clock groups
// in a history with later writers. Unknown membership refuses the whole command.
HistoryEffect guardedHistoryEffect(const HistoryRow &target,const QList<qsizetype> &prior,
        const QJsonObject &shadow,const HistoryFences &later,bool reverse) {
    const auto clips=historyRows(shadow.value("clips").toArray());
    const auto assets=historyRows(shadow.value("assets").toArray());
    bool blockVideo=later.video;
    for (auto it=clips.constBegin();!blockVideo && it!=clips.constEnd();++it)
        if (it.value().value("track")=="video")
            for (auto k:{"transition","transitionHold","transitionMs"})
                if (presentHistoryField(it.value().value(k)) && it.value().value(k)!=0) blockVideo=true;
    QSet<QString> blockedCaptionTime;
    const auto expected=reverse?"after":"before", replacement=reverse?"before":"after";
    for (auto i:prior) {
        const auto p=target.patch.at(i).toObject();
        const auto id=p.value("id").toString(), key=p.value("field").toString();
        const auto row=clips.value(id);
        historyRequire(p.value("space")=="clips" && !p.contains("subfield") && !key.isEmpty(),unsupportedHistory);
        if (row.isEmpty()) { historyRequire(later.life.contains(id),unsupportedHistory); continue; }
        if (row.value("track")=="video" && (mappingField(key) || videoSeamField(key))) {
            if (later.life.contains(id) || !safeVideoClock(row,assets) || videoSeamField(key) ||
                p.contains("replayOverlap")) blockVideo=true;
        } else if (row.value("track")=="video" && key=="volume" && !p.contains("replayOverlap")) {
            // A previous undo on a different clip must not block a standalone
            // gain edit. Never overwrite a subsequent writer, even at equal gain.
            for (const auto *side : {"before","after"}) {
                const auto gain = p.value(side).toDouble(-1);
                historyRequire(std::isfinite(gain) && gain >= 0 && gain <= 4, unsupportedHistory);
            }
            historyRequire(safeVideoClock(row,assets) && !row.value("audioDetached").toBool() &&
                assets.value(row.value("assetId").toString()).value("hasAudio")==true,unsupportedHistory);
        } else if (row.value("track")=="subtitle" && captionTimeField(key) && !p.contains("replayOverlap")) {
            if (later.life.contains(id) || later.captionTime.contains(id) || !safeCaptionClock(row) ||
                (later.text.contains(id) && (key=="autoReadingMs" || row.value("autoReadingMs").isDouble())))
                blockedCaptionTime.insert(id);
        } else if (row.value("track")=="subtitle" && key=="text" && !p.contains("replayOverlap")) {
            for (auto k:{"before","after"})
                historyRequire(p.value(k).isString() || p.value(k).isUndefined(),unsupportedHistory);
        } else {
            historyRequire(later.life.contains(id),unsupportedHistory);
        }
    }
    HistoryEffect out;
    auto exact=shadow.value("clips").toArray();
    QHash<QString,qsizetype> indexes;
    for (qsizetype i=0;i<exact.size();++i) indexes.insert(exact.at(i).toObject().value("id").toString(),i);
    QSet<QString> videoTouched, captionTouched;
    for (auto i:prior) {
        const auto p=target.patch.at(i).toObject();
        const auto id=p.value("id").toString(), key=p.value("field").toString();
        const auto row=clips.value(id);
        const bool video=row.value("track")=="video";
        const bool skip=later.life.contains(id) || (key=="volume" ? later.volume.contains(id) : video ? blockVideo :
            key=="text" ? later.text.contains(id) : blockedCaptionTime.contains(id));
        if (skip) {
            if (row.value(key)!=p.value(expected)) ++out.conflicts;
            continue;
        }
        historyRequire(!row.isEmpty() && row.value(key)==p.value(expected)); // equality alone is not the source gate
        const auto position=indexes.value(id,-1);
        historyRequire(position>=0);
        auto change=exact.at(position).toObject();
        change.insert(key,p.value(replacement));
        exact.replace(position,change);
        out.delta.append(p);
        out.effective.append(i);
        if (video) videoTouched.insert(id);
        else if (key!="text") captionTouched.insert(id);
    }
    QJsonObject wanted=shadow;
    wanted["clips"]=exact;
    const auto changed=historyRows(exact);
    for (const auto &id:videoTouched) historyRequire(safeVideoClock(changed.value(id),assets),unsupportedHistory);
    for (const auto &id:captionTouched) historyRequire(safeCaptionClock(changed.value(id)),unsupportedHistory);
    auto native=shadow;
    historyRequire(historyReplayExact(native,out.delta,reverse) && native==wanted,unsupportedHistory);
    return out;
}
} // namespace

QJsonArray Store::historyReplayTargets(const QString &project,HistoryReplayMode mode) const {
    historyRequire(historyProject(project));
    return historyTargetDisplay(historyTargets(db,project,mode==HistoryReplayMode::RedoOne,mode==HistoryReplayMode::UndoAIRound));
}

Store::HistoryReplayResult Store::applyHistoryReplay(const QString &project,const QJsonObject &expectedHead,
        const QJsonArray &expectedTargets,HistoryReplayMode mode) {
    historyRequire(writeTransaction_ && sqlite3_get_autocommit(db)==0 && historyProject(project));
    const bool redo=mode==HistoryReplayMode::RedoOne, round=mode==HistoryReplayMode::UndoAIRound;
    const auto targets=historyTargets(db,project,redo,round);
    historyRequire(!targets.isEmpty() && historyTargetDisplay(targets)==expectedTargets);
    const auto head=get("documents",project), card=get("projects",project);
    const bool ai=targets.first().actor=="AI";
    const auto storedRevision=head.value("revision"), cardRevision=card.value("revision");
    historyRequire(head==expectedHead && head.value("id")==project && card.value("id")==project &&
        !head.value("internalTimelineDraft").toBool() && head.value("trashedAt").toString().isEmpty() &&
        card.value("trashedAt").toString().isEmpty());
    if (ai) {
        historyRequire(witnessedHistoryProject(project) && cardRevision==storedRevision &&
            historyWhole(storedRevision,0,9007199254740990LL) &&
            head.value("clips").isArray() && head.value("assets").isArray(),unsupportedHistory);
    } else {
        const auto manualRevision=[](const QJsonValue &value) {
            return sparseHistoryValue(value) || historyWhole(value,0,9007199254740990LL);
        };
        historyRequire(manualRevision(storedRevision) && manualRevision(cardRevision) &&
            storedRevision.toInteger(0)==cardRevision.toInteger(0));
        for (auto k:{"clips","assets"})
            historyRequire(head.value(k).isArray() || sparseHistoryValue(head.value(k)));
    }
    const auto revision=storedRevision.toInteger(0)+1;
    HistoryReplayResult result;
    auto shadow=head;
    QList<HistoryWitness> nextWitnesses;

    if (!ai) {
        // Ordinary undo/redo uses the original native operation on its single
        // actual user row, including structural edits and nonempty manual tool
        // rounds. No AI marker required or written for normal user history.
        historyRequire(!round && targets.size()==1 && targets.first().actor=="用户",unsupportedHistory);
        // Native losses may only retain already-independent plain fields;
        // do not persist a partial structural or mapping replay on conflict.
        const auto &delta=targets.first().patch;
        result.conflicts=Edit::replay(shadow,delta,!redo);
        if (result.conflicts) {
            const auto effective=redo ? Edit::diff(head,shadow) : Edit::diff(shadow,head);
            for (const auto &v:delta) {
                const auto p=v.toObject(); const auto field=p.value("field").toString();
                historyRequire(p.value("space")=="clips" && !field.isEmpty() && !mappingField(field) &&
                    !materialLinkField(field) && !videoSeamField(field) &&
                    !p.contains("replayOverlap"),unsupportedHistory);
            }
            for (const auto &v:effective) historyRequire(std::any_of(delta.begin(),delta.end(),
                [&](const auto &source){return source.toObject()==v.toObject();}));
        } else {
            auto restored=shadow;
            historyRequire(Edit::replay(restored,delta,redo)==0 &&
                plainManualHistoryShape(restored)==plainManualHistoryShape(head),unsupportedHistory);
        }
    } else {
        const auto groupRound=targets.first().round;
        QSet<qint64> targetSeq;
        for (const auto &r:targets) {
            historyRequire(r.actor=="AI" && !r.round.isEmpty() && r.round==groupRound,unsupportedHistory);
            targetSeq.insert(r.seq);
        }
        const auto universe=historyUniverse(db,project);
        qsizetype parts=0;
        QHash<qint64,HistoryWitness> known;
        for (const auto &r:universe) {
            historyRequire((parts+=r.patch.size())<=4096,unsupportedHistory);
            if (r.actor=="AI" && r.order>0) {
                const auto w=readHistoryWitness(get(historyWitnessSpace,historyWitnessKey(r)),project,r);
                if (w) known.insert(r.seq,*w);
            }
        }
        bool clean=!redo;
        const auto earliest=targets.last().seq, latest=targets.first().seq;
        auto earliestInRound=earliest;
        bool movesOnly=true, changesName=false;
        for(const auto &target:targets)for(const auto &part:target.patch) {
            const auto p=part.toObject();
            movesOnly &= p.value("space")=="clips" && p.value("field")=="startMs";
            changesName |= p.value("space")=="project" && (p.value("field")=="name" || p.value("field")=="nameManual");
        }
        bool priorTrace=false;
        for (const auto &r:universe) {
            if (r.actor=="AI" && r.round==groupRound) earliestInRound=qMin(earliestInRound,r.seq);
            if (!targetSeq.contains(r.seq) && r.seq>=earliest && r.seq<=latest) clean=false;
            if (r.seq>latest && independentManualRow(r))
                for (const auto &part:r.patch)
                    if (part.toObject().value("space")=="project" ? changesName : !movesOnly) clean=false;
            if (r.seq<earliest && (r.order>0 || r.undone)) priorTrace=true;
        }
        for (const auto &r:targets) {
            const auto it=known.constFind(r.seq);
            historyRequire(!r.order || it!=known.constEnd(),unsupportedHistory); // legacy replay had no exact effect witness
            if (it!=known.constEnd() && it->effective!=historyAll(r)) clean=false;
        }
        if (clean) {
            clean=inactiveNativeTail(head,universe,known,latest);
            if (clean && priorTrace) {
                auto prelude=head;
                for (const auto &target:targets)
                    if (!historyReplayExact(prelude,target.patch,true)) { clean=false; break; }
                if (clean) clean=priorNativeReplays(prelude,universe,known,earliest);
            }
        }

        HistoryFences retained;
        for (const auto &target:targets) {
            const auto previous=known.constFind(target.seq);
            historyRequire(!redo || previous!=known.constEnd(),unsupportedHistory);
            const auto prior=previous==known.constEnd() ? historyAll(target) : previous->effective;
            HistoryWitness outcome;
            outcome.group=redo ? previous->group : revision;
            outcome.native=redo ? previous->native : clean;
            if (outcome.native) {
                if (redo) {
                    historyRequire(!previous->shape.isEmpty() && historyShape(shadow)==previous->shape &&
                        priorNativeReplays(shadow,universe,known,target.seq),unsupportedHistory);
                }
                historyRequire(prior==historyAll(target) && historyReplayExact(shadow,target.patch,!redo),unsupportedHistory);
                // Re-prove the following dormant redo shapes from the actual
                // newly restored state, without replaying them into the project.
                if (redo) historyRequire(inactiveNativeTail(shadow,universe,known,target.seq,target.order),unsupportedHistory);
                outcome.effective=prior;
                outcome.shape=redo ? previous->shape : historyShape(shadow);
                historyRequire(!outcome.shape.isEmpty(),unsupportedHistory);
            } else {
                auto fences=retained;
                const auto clips=historyRows(shadow.value("clips").toArray());
                for (const auto &side:universe) {
                    // Redo must not overwrite a manual writer between two AI
                    // rows of the same round, even when undo had restored it.
                    const bool interposedUser=redo && side.actor=="用户" && !side.undone && side.seq>=earliestInRound;
                    if (targetSeq.contains(side.seq) ||
                        (side.seq<target.seq && !side.order && !side.undone && !interposedUser)) continue;
                    const auto witness=known.constFind(side.seq);
                    if (redo && side.seq<target.seq && !side.undone && witness!=known.constEnd() &&
                        side.round==target.round && witness->group==previous->group) continue;
                    for (qsizetype i=0;i<side.patch.size();++i) {
                        // Absent/legacy markers do not prove that an inactive
                        // row stopped affecting a field. Only actually reversed
                        // indices of a verified receipt can be treated as gone.
                        if (side.undone && witness!=known.constEnd() &&
                            std::binary_search(witness->effective.cbegin(),witness->effective.cend(),i)) continue;
                        fences.observe(side.patch.at(i).toObject(),clips);
                    }
                }
                const auto effect=guardedHistoryEffect(target,prior,shadow,fences,!redo);
                historyRequire(historyReplayExact(shadow,effect.delta,!redo),unsupportedHistory);
                outcome.effective=effect.effective;
                result.conflicts+=effect.conflicts;
                // An unchanged later selected write also blocks any older
                // selected write of the same field/dependency in this round.
                for (qsizetype i=0;i<target.patch.size();++i)
                    if (!std::binary_search(outcome.effective.cbegin(),outcome.effective.cend(),i))
                        retained.observe(target.patch.at(i).toObject(),clips);
            }
            result.preserved+=target.patch.size()-outcome.effective.size();
            nextWitnesses.append(std::move(outcome));
        }
    }

    // No document, cursor or witness changes before the entire command has
    // been planned. There are no callbacks or independent commits here.
    shadow["revision"]=revision;
    shadow["updatedAt"]=nowISO();
    saveDocument(shadow);
    for (qsizetype i=0;i<targets.size();++i) {
        const auto &target=targets.at(i);
        markUndo(target.seq,!redo);
        qint64 order=0;
        {
            Query q(db,"SELECT undone,retired,undoOrder,typeof(undoOrder) FROM edits WHERE project=? AND seq=?");
            q.bind(1,project);
            q.bind(2,target.seq);
            historyWritten(q.next() && q.number(0)==qint64(!redo) && q.number(1)==0 &&
                q.number(2)>target.order && q.str(3)=="integer");
            order=q.number(2);
        }
        if (ai) {
            const auto key=historyWitnessKey(target);
            const auto note=historyWitness(project,target,nextWitnesses.at(i),order,!redo);
            put(historyWitnessSpace,key,note);
            historyWritten(get(historyWitnessSpace,key)==note);
        }
    }
    historyWritten(get("documents",project)==shadow && get("projects",project).value("revision")==revision);
    result.document=std::move(shadow);
    result.revision=revision;
    result.affectedRows=targets.size();
    return result;
}

// A workspace timestamp is not an edit. This exception is for the ordinary
// local history operation only, not an online or candidate authorization.
namespace {
QJsonObject replayBasis(QJsonObject row) {
    row.remove("openedAt");
    return row;
}
bool historySameBasis(const QJsonObject &a, const QJsonObject &b, const QString &id) {
    return a.value("id")==id && b.value("id")==id &&
           a.value("revision")==b.value("revision") && replayBasis(a)==replayBasis(b);
}
QString localHistoryDigest(const QString &id, Store::EditHistory::Mode mode, const QJsonObject &head,
                           const QJsonObject &card, const QJsonArray &targets) {
    // An operation identifier only. It confers no authority and does not
    // promise an effect until the full lineage has passed under the lock.
    const QJsonArray witness{QStringLiteral("local-history-command/v1"), id, int(mode),
                             replayBasis(head), replayBasis(card), targets};
    return historyDigest(QJsonDocument(witness).toJson(QJsonDocument::Compact));
}
}

Store::EditHistory::EditHistory(Store &store, QString project, Mode mode, QJsonObject head,
                               QJsonObject card, QJsonArray targets, QString digest)
    : store_(store), project_(std::move(project)), mode_(mode), head_(std::move(head)),
      card_(std::move(card)), targets_(std::move(targets)), digest_(std::move(digest)),
      thread_(std::this_thread::get_id()) {}

Store::EditHistory Store::EditHistory::prepare(Store &store, const QString &project,
                                              Mode mode, const QJsonObject &observedDoc) {
    historyRequire(mode==Mode::UndoOne || mode==Mode::UndoAIRound || mode==Mode::RedoOne);
    historyRequire(historyProject(project) && observedDoc.value("id")==project &&
                   !store.writeTransaction_ && sqlite3_get_autocommit(store.db)!=0);
    for (auto *st=sqlite3_next_stmt(store.db,nullptr);st;st=sqlite3_next_stmt(store.db,st))
        historyRequire(!sqlite3_stmt_busy(st));

    // Keep the cursor on SQLITE_ROW until the whole read projection (the
    // same one used by the actual editor) and ordered target set are frozen.
    Query snapshot(store.db,"SELECT 1 FROM items WHERE space='documents' AND id=?");
    snapshot.bind(1,project);
    historyRequire(snapshot.next());
    const auto head=store.get("documents",project);
    const auto card=store.get("projects",project);
    historyRequire(historySameBasis(observedDoc,head,project) && card.value("id")==project &&
                   !head.value("internalTimelineDraft").toBool() &&
                   head.value("trashedAt").toString().isEmpty() && card.value("trashedAt").toString().isEmpty());
    const auto targets=store.historyReplayTargets(project,mode);
    const auto digest=localHistoryDigest(project,mode,head,card,targets);
    return EditHistory(store,project,mode,head,card,targets,digest);
}

Store::EditHistory::Result Store::EditHistory::commit() && {
    historyRequire(!consumed_.exchange(true) && std::this_thread::get_id()==thread_);
    historyRequire(!targets_.isEmpty() &&
                   store_.writeTransaction_ && sqlite3_get_autocommit(store_.db)==0);
    const auto live=store_.get("documents",project_);
    const auto card=store_.get("projects",project_);
    historyRequire(historySameBasis(head_,live,project_) && historySameBasis(card_,card,project_) &&
                   localHistoryDigest(project_,mode_,live,card,targets_)==digest_);
    // This verifies the complete targets again, computes protected effects
    // under the same write lock, then writes doc + flags + replay witnesses.
    return store_.applyHistoryReplay(project_,live,targets_,mode_);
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
    // Native planner uncertainty is not a remote request or a cache miss.
    aggregates << "COUNT(CASE WHEN id GLOB 'selected-plan/*' "
                  "AND id=('selected-plan/' || json_extract(CAST(body AS TEXT),'$.jobId')) "
                  "AND json_extract(CAST(body AS TEXT),'$.selectedPlanState') IN ('approved','dispatched') THEN 1 END)";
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
                       {"metrics", metrics}, {"coverage", coverage}, {"unconfirmedPlans", total.number(column)}};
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

// Permanent removal is confined to SQLite. Never unlink an asset or an export.
void Store::purgeTrashedProject(const QString &id) {
    if (!writeTransaction_ || id.isEmpty() || id == "home" ||
        get("documents",id).value("trashedAt").toString().isEmpty())
        throw StoreError("项目未在最近删除中");
    for (const auto &space : {"documents","projects","draftText"})
        erase(space,id);
    Query messages(db,"DELETE FROM items WHERE space IN (?,?)");
    messages.bind(1,"chat/"+id);
    messages.bind(2,"attachment/"+id);
    messages.next();
    Query witnesses(db,"DELETE FROM items WHERE space='nativeHistoryReplay/v1' AND id IN "
                       "(SELECT CAST(seq AS TEXT) FROM edits WHERE project=?)");
    witnesses.bind(1,id);
    witnesses.next();
    Query edits(db,"DELETE FROM edits WHERE project=?");
    edits.bind(1,id);
    edits.next();
    Query rows(db,"DELETE FROM items WHERE json_valid(CAST(body AS TEXT)) AND ("
                  "((space IN ('jobHeads','jobs','exports') OR space LIKE 'attachment/%') "
                  "AND json_extract(CAST(body AS TEXT),'$.projectId')=?) "
                  "OR (space='memory' AND json_extract(CAST(body AS TEXT),'$.scope')=?))");
    rows.bind(1,id);
    rows.bind(2,id);
    rows.next();
}
