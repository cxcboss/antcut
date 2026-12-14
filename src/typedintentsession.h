#pragma once
#include <QJsonObject>
#include <QString>
#include <memory>

// Developer-only, cache of one already-authorized v1 intent. This does not
// resolve language, approve an edit, cache actual-state proof, or persist a
// pointer. Current 512/2 MiB entry bounds and native write gates stay intact.
// Synchronous Stage A: the existing Studio thread owns and calls the cache.
namespace TypedIntentSession {
bool enabled();
bool eligible(const QJsonObject &job, const QJsonObject &basis, const QJsonObject &intent);
class Compiled {
  public:
    static std::shared_ptr<Compiled> create(const QJsonObject &job, const QJsonObject &basis,
                                            const QJsonObject &intent);
    ~Compiled();
    Compiled(const Compiled &) = delete;
    Compiled &operator=(const Compiled &) = delete;

    bool matches(const QJsonObject &job, const QJsonObject &basis, const QJsonObject &intent) const;
    // Non-empty returned JSON (including failure) is authoritative for this
    // exact plan verification; empty means no usable ABI reply. Host then
    // invokes the unchanged full v1 verifier, never generic commands.
    QJsonObject request(const QJsonObject &action) const;

  private:
    struct State;
    explicit Compiled(std::unique_ptr<State> state);
    std::unique_ptr<State> state;
};
// Process-local counters for developer regression/benchmarks; no project
// contents, user identifiers, persisted receipts or telemetry.
QJsonObject statistics();
void noteReuse();
void noteUnavailable();
// Optional developer-only wall clock aggregates for actual accepted verifier.
bool benchmarkTimingEnabled();
void noteTiming(bool cached, qint64 nanoseconds);
}
