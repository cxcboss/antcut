#include "typedintentsession.h"
#include "typedintent.h"
#include <QJsonDocument>
#include <atomic>
#ifdef ANTCUT_TYPED_INTENT_PILOT
#include "antcut_index_v1.h"
#endif

namespace {
struct Counters {
    std::atomic<qint64> prepared{0}, reused{0}, requested{0}, unavailable{0}, live{0};
    std::atomic<qint64> timedLegacyCalls{0}, timedLegacyNs{0}, timedCachedCalls{0}, timedCachedNs{0};
};
Counters counters;

QByteArray pack(const QJsonObject &object) {
    return QJsonDocument(object).toJson(QJsonDocument::Compact);
}

#ifdef ANTCUT_TYPED_INTENT_PILOT
QJsonObject reply(AntCutIntentReplyV1 *raw) {
    std::unique_ptr<AntCutIntentReplyV1, decltype(&antcut_intent_reply_free_v1)> result(raw,
                                                                                      antcut_intent_reply_free_v1);
    size_t length = 0;
    const auto p = result ? antcut_intent_reply_bytes_v1(result.get(), &length) : nullptr;
    if (!p || length > 64 * 1024 * 1024)
        return {};
    QJsonParseError error;
    const auto decoded =
        QJsonDocument::fromJson(QByteArray(reinterpret_cast<const char *>(p), qsizetype(length)), &error).object();
    if (error.error != QJsonParseError::NoError || !decoded.value("ok").isBool())
        return {};
    return decoded;
}
#endif
}

bool TypedIntentSession::enabled() {
#ifdef ANTCUT_TYPED_INTENT_PILOT
    return TypedIntent::enabled() && qEnvironmentVariable("ANTCUT_TYPED_SESSION_ENABLE") == QStringLiteral("1");
#else
    return false;
#endif
}

bool TypedIntentSession::eligible(const QJsonObject &job, const QJsonObject &basis, const QJsonObject &intent) {
    if (!enabled() || !job["typedIntentAccepted"].toBool() || basis["state"] != "bound" ||
        basis["version"] != 1 || job["id"].toString().isEmpty() || job["messageId"].toString().isEmpty() ||
        job["typedIntentKey"] != job["messageId"] || job["scope"] != job["projectId"] ||
        job["manager"].toBool() || job["batch"].toBool() || basis["projectId"] != job["projectId"] ||
        basis["prompt"] != job["prompt"] || intent.isEmpty() || basis["acceptedIntent"] != intent ||
        !basis["document"].isObject() || !basis["guard"].isObject() || !basis["sourceSignatures"].isObject())
        return false;
    const auto d = basis["document"].toObject(), guard = basis["guard"].toObject();
    const auto binding = guard["binding"].toObject();
    // The established host guard/intent must name exactly this job's original
    // turn and persisted immutable snapshot. Keep the current pilot's caps,
    // even though the independent Rust prototype can accept larger documents.
    return !d["id"].toString().isEmpty() && !TypedIntent::exceedsClipCap(d) &&
           d["id"] == job["projectId"] && d["revision"] == basis["revision"] &&
           binding["project_id"] == d["id"] && binding["revision"] == d["revision"] &&
           binding["turn_id"] == job["messageId"] && intent["binding"] == binding &&
           guard["snapshot_hash"].toString().size() == 64;
}

struct TypedIntentSession::Compiled::State {
    QString jobId, projectId, turn;
    QJsonObject document, guard, intent, sourceSignatures, description;
#ifdef ANTCUT_TYPED_INTENT_PILOT
    std::unique_ptr<AntCutIndexCancelV1, decltype(&antcut_index_cancel_free_v1)> cancel{
        nullptr, antcut_index_cancel_free_v1};
    std::unique_ptr<AntCutIndexSessionV1, decltype(&antcut_index_session_free_v1)> session{
        nullptr, antcut_index_session_free_v1};
#endif
};

TypedIntentSession::Compiled::Compiled(std::unique_ptr<State> s) : state(std::move(s)) {
    counters.prepared.fetch_add(1, std::memory_order_relaxed);
    counters.live.fetch_add(1, std::memory_order_relaxed);
}
TypedIntentSession::Compiled::~Compiled() {
    // No asynchronous FFI work in this stage. Session dies before cancel
    // token (reverse field destruction order) and no actual proof is cached.
    state.reset();
    counters.live.fetch_sub(1, std::memory_order_relaxed);
}

std::shared_ptr<TypedIntentSession::Compiled> TypedIntentSession::Compiled::create(
    const QJsonObject &job, const QJsonObject &basis, const QJsonObject &intent) {
#ifdef ANTCUT_TYPED_INTENT_PILOT
    if (!eligible(job, basis, intent))
        return {};
    auto s = std::make_unique<State>();
    s->jobId = job["id"].toString();
    s->projectId = job["projectId"].toString();
    s->turn = job["messageId"].toString();
    s->document = basis["document"].toObject();
    s->guard = basis["guard"].toObject();
    s->intent = intent;
    s->sourceSignatures = basis["sourceSignatures"].toObject();
    auto document = pack(s->document);
    if (document.size() > 2 * 1024 * 1024)
        return {};
    s->cancel.reset(antcut_index_cancel_new_v1());
    if (!s->cancel)
        return {};
    std::unique_ptr<AntCutIndexSnapshotV1, decltype(&antcut_index_snapshot_free_v1)> snapshot(
        antcut_index_snapshot_new_v1(reinterpret_cast<const uint8_t *>(document.constData()), size_t(document.size()),
                                     s->cancel.get()), antcut_index_snapshot_free_v1);
    if (!snapshot)
        return {};
    document.clear();
    const auto params = pack({{"guard", s->guard}, {"intent", s->intent}});
    s->session.reset(antcut_index_prepare_v1(snapshot.get(), reinterpret_cast<const uint8_t *>(params.constData()),
                                             size_t(params.size()), s->cancel.get()));
    if (!s->session)
        return {};
    s->description = reply(antcut_index_describe_v1(s->session.get()));
    const auto result = s->description["result"].toObject();
    if (!s->description["ok"].toBool() || result["binding"] != s->guard["binding"] ||
        result["initial_hash"] != s->guard["snapshot_hash"] || result["plan_hash"].toString().size() != 64 ||
        result["final_hash"].toString().size() != 64 || !result["steps"].isArray())
        return {};
    // Dropping the snapshot handle is safe; the Rust compiled plan owns its
    // immutable Arc. Only one cache is retained per Studio in Stage A.
    return std::shared_ptr<Compiled>(new Compiled(std::move(s)));
#else
    Q_UNUSED(job); Q_UNUSED(basis); Q_UNUSED(intent);
    return {};
#endif
}

bool TypedIntentSession::Compiled::matches(const QJsonObject &job, const QJsonObject &basis,
                                           const QJsonObject &intent) const {
    // Exact, host-supplied, immutable values; a hash or same revision alone
    // would not be a safe cache key. Changing even unrelated metadata in
    // the trusted base/guard/intent causes a rebuild with full old rules.
    return state && eligible(job, basis, intent) && state->jobId == job["id"].toString() &&
           state->projectId == job["projectId"].toString() && state->turn == job["messageId"].toString() &&
           state->document == basis["document"].toObject() && state->guard == basis["guard"].toObject() &&
           state->intent == intent && state->sourceSignatures == basis["sourceSignatures"].toObject();
}

QJsonObject TypedIntentSession::Compiled::request(const QJsonObject &action) const {
#ifdef ANTCUT_TYPED_INTENT_PILOT
    if (!enabled() || !state || !state->session)
        return {};
    const auto kind = action["kind"].toString();
    counters.requested.fetch_add(1, std::memory_order_relaxed);
    if (kind == "validate" && action.keys().size() == 1)
        return state->description; // C++ accepted executor consumes steps only.
    if (kind != "next" && kind != "verify_step" && kind != "partial" && kind != "confirm_export")
        return {};
    const auto bytes = pack(action);
    if (bytes.size() > 32 * 1024 * 1024)
        return {};
    return reply(antcut_index_action_v1(state->session.get(),
                                       reinterpret_cast<const uint8_t *>(bytes.constData()), size_t(bytes.size()),
                                       state->cancel.get()));
#else
    Q_UNUSED(action);
    return {};
#endif
}

QJsonObject TypedIntentSession::statistics() {
    return {{"prepared", counters.prepared.load(std::memory_order_relaxed)},
            {"reused", counters.reused.load(std::memory_order_relaxed)},
            {"requested", counters.requested.load(std::memory_order_relaxed)},
            {"unavailable", counters.unavailable.load(std::memory_order_relaxed)},
            {"live", counters.live.load(std::memory_order_relaxed)},
            {"timedLegacyCalls", counters.timedLegacyCalls.load(std::memory_order_relaxed)},
            {"timedLegacyNs", counters.timedLegacyNs.load(std::memory_order_relaxed)},
            {"timedCachedCalls", counters.timedCachedCalls.load(std::memory_order_relaxed)},
            {"timedCachedNs", counters.timedCachedNs.load(std::memory_order_relaxed)}};
}
void TypedIntentSession::noteReuse() { counters.reused.fetch_add(1, std::memory_order_relaxed); }
void TypedIntentSession::noteUnavailable() { counters.unavailable.fetch_add(1, std::memory_order_relaxed); }

bool TypedIntentSession::benchmarkTimingEnabled() {
    return qEnvironmentVariable("ANTCUT_TYPED_SESSION_BENCH_TIMING") == QStringLiteral("1");
}
void TypedIntentSession::noteTiming(bool cached, qint64 nanoseconds) {
    if (cached) {
        counters.timedCachedCalls.fetch_add(1,std::memory_order_relaxed);
        counters.timedCachedNs.fetch_add(nanoseconds,std::memory_order_relaxed);
    } else {
        counters.timedLegacyCalls.fetch_add(1,std::memory_order_relaxed);
        counters.timedLegacyNs.fetch_add(nanoseconds,std::memory_order_relaxed);
    }
}
