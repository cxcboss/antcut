#pragma once
#include <QtGlobal>
#ifdef Q_OS_MACOS
#include <QByteArray>
#include <QByteArrayView>
#include <QString>
#include <atomic>
#include <functional>
#include <limits>
#include <memory>
#include <utility>

class Studio;
class MediaEngine;

namespace ManualSavedOutputMac {
inline constexpr int snapshotLifetimeMs = 120000;
inline constexpr qint64 maxSnapshotBytes = 64LL * 1024 * 1024;

// A sleep-inclusive time window, independent of Qt timer delivery. Starts at
// the native decision, not when a potentially delayed worker first runs.
struct Window {
    enum class State { Invalid, Current, Expired };
    quint64 started = 0;
    static Window start() noexcept;
    State state() const noexcept;
    bool current() const noexcept;
    bool operator==(const Window &) const = default;
};

// Host-only RAM facts. A path or any of these values alone authorizes no I/O.
struct Binding {
    QString exportId, nonce, projectId, destination;
    qint64 revision = -1, headSeq = -1;
    QString headHash, documentHash, markerHash, renderHash;
    Window window;
    bool operator==(const Binding &) const = default;
};

// SnapshotObserved records only a bounded post-save observation. It cannot
// establish the original writer FD, current pathname contents or A/V quality.
enum class Status { Unavailable, Unsupported, Changed, TooLarge, Cancelled, Expired, IoFailed, ConsumerRejected, SnapshotObserved };
struct Result {
    Status status = Status::Unavailable;
    qint64 byteCount = 0;
    QByteArray sha256;
};

// One counter and one sleep-inclusive deadline for a single saved object.
// The decoder may keep only this inert handoff gate for late SDK teardown:
// no view, file, callback, credentials, project or path live in it. No reset.
class Capture;
class SubmissionGate final {
    friend class Capture;
    static constexpr quint64 closed = std::numeric_limits<quint64>::max();
    static_assert(std::atomic<quint64>::is_always_lock_free);
    const Window window;
    mutable std::atomic<quint64> serial{0};
    std::atomic_bool parserCancelled{false};
    mutable std::atomic_bool decoderTimedOut{false};

    explicit SubmissionGate(Window w) noexcept : window(w) {}
    void close() noexcept {
        // Linearizes with admit(), including on the native callback queue.
        serial.exchange(closed, std::memory_order_acq_rel);
        parserCancelled.store(true, std::memory_order_release);
    }
  public:
    bool admit() const noexcept {
        auto before = serial.load(std::memory_order_acquire);
        while (before < closed - 1 && window.current()) {
            if (serial.compare_exchange_strong(before, before + 1,
                                              std::memory_order_acq_rel, std::memory_order_acquire))
                return window.current(); // also reject descheduling across expiry
        }
        return false;
    }
    const std::atomic_bool *parserStop() const noexcept { return &parserCancelled; }
    void noteTimeout() const noexcept { decoderTimedOut.store(true, std::memory_order_release); }
};
using Submission = std::shared_ptr<const SubmissionGate>;

// Consumer runs once in the reader's private worker stack. It must not retain,
// copy out, enqueue, or share the borrowed view, or keep the live callback.
// Call live() before/after each bounded transfer or decode step, including
// delegated loader requests on the worker. Retire all view and Live access
// before returning. Late SDK cleanup can retain a permanently closed gate,
// never another borrow. Each submission needs its own atomic admit() at the
// point of transfer. Live also rechecks metadata on the private worker. A true
// result is provisional until Studio claims the same run's observation.
// No media payload or file handle is delivered to the GUI or a public signal.
using Live = std::function<bool()>;
using Consumer = std::function<bool(QByteArrayView, const Live &, const Submission &)>;
using Completion = std::function<void(Result)>;

class Activation final {
    friend class ::Studio;
    friend class Capture;
    Binding binding;
    explicit Activation(Binding value) : binding(std::move(value)) {}
  public:
    Activation(Activation &&) = default;
    Activation(const Activation &) = delete;
};
class SavedCas final {
    friend class ::Studio;
    friend class Capture;
    Binding binding;
    QString receiptHash;
    explicit SavedCas(Binding value, QString receipt) : binding(std::move(value)), receiptHash(std::move(receipt)) {}
  public:
    SavedCas(SavedCas &&) = default;
    SavedCas(const SavedCas &) = delete;
};

class Capture final {
  public:
    ~Capture();
    Capture(const Capture &) = delete;
    Capture &operator=(const Capture &) = delete;

  private:
    friend class ::Studio;
    friend class ::MediaEngine;
    static std::shared_ptr<Capture> create(Activation activation) noexcept;
    const Binding &binding() const noexcept;
    // Preparation and observations are opt-in, never call a publishing API,
    // and never read media bytes. Native call sites use the original rename.
    void prepareParents() noexcept;
    void observeBeforeRename(const QString &nativeStage, const QString &nativeDestination) noexcept;
    void observeRenameResult(bool exclusiveRenameSucceeded) noexcept;
    bool permitRead(SavedCas proof) noexcept;
    Result readOnce(const Consumer &consumer) noexcept;
    bool claimResult(const Result &result, const QString &durableReceiptHash) noexcept;
    bool active() const noexcept;
    void revoke() noexcept;
    void abandon() noexcept;
    void expire() noexcept;
    Result unavailable() const noexcept;

    struct Impl;
    std::shared_ptr<Impl> d; // Live holds only a weak, borrow-phase-checked link.
    explicit Capture(Binding binding);
};
} // namespace ManualSavedOutputMac
#endif
