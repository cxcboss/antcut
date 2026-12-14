#include "manualsavedoutputmac.h"
#include <QCryptographicHash>
#include <QFile>
#include <QRegularExpression>
#include <algorithm>
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <mach/kern_return.h>
#include <mach/mach_time.h>
#include <mutex>
#include <sys/mount.h>
#include <sys/stat.h>
#include <thread>
#include <unistd.h>
#include <vector>

namespace ManualSavedOutputMac {
namespace {
using Stat = struct stat;
using Mount = struct statfs;
constexpr qsizetype maxDepth = 32;
constexpr int maxMounts = 128;
constexpr qsizetype blockSize = 256 * 1024;

class Fd {
    int fd = -1;
  public:
    explicit Fd(int value = -1) noexcept : fd(value) {}
    ~Fd() { if (fd >= 0) ::close(fd); }
    Fd(Fd &&other) noexcept : fd(std::exchange(other.fd, -1)) {}
    Fd(const Fd &) = delete;
    Fd &operator=(Fd &&) = delete;
    int get() const noexcept { return fd; }
};

struct Node {
    QByteArray leaf;
    Fd fd;
    Stat stamp{};
};
struct Parents {
    QByteArray parentPath, finalLeaf;
    std::vector<Node> chain;
    Mount finalMount{};
    int last() const noexcept { return chain.back().fd.get(); }
};
struct Held {
    Fd fd;
    Stat stamp{}, directoryAfterRename{};
};

bool hexHash(const QString &value) noexcept {
    if (value.size() != 64) return false;
    for (const auto c : value) {
        const auto u = c.unicode();
        if (!(u >= '0' && u <= '9') && !(u >= 'a' && u <= 'f')) return false;
    }
    return true;
}
bool sameTime(const timespec &a, const timespec &b) noexcept {
    return a.tv_sec == b.tv_sec && a.tv_nsec == b.tv_nsec;
}
bool sameObject(const Stat &a, const Stat &b) noexcept {
    return a.st_ino != 0 && a.st_dev == b.st_dev && a.st_ino == b.st_ino &&
           a.st_gen == b.st_gen && a.st_uid == b.st_uid && a.st_gid == b.st_gid &&
           a.st_mode == b.st_mode && sameTime(a.st_birthtimespec, b.st_birthtimespec);
}
bool localApfs(const Mount &mount) noexcept {
    return (mount.f_flags & MNT_LOCAL) && std::strncmp(mount.f_fstypename, "apfs", sizeof mount.f_fstypename) == 0;
}
bool sameVolume(const Mount &a, const Mount &b) noexcept {
    return std::memcmp(&a.f_fsid, &b.f_fsid, sizeof a.f_fsid) == 0;
}
bool resident(const Stat &stamp) noexcept {
#ifdef SF_DATALESS
    return !(stamp.st_flags & SF_DATALESS);
#else
    (void)stamp;
    return false;
#endif
}
bool safeDirectory(const Stat &stamp) noexcept {
    return S_ISDIR(stamp.st_mode) && stamp.st_ino != 0 && resident(stamp) &&
           (stamp.st_uid == 0 || stamp.st_uid == ::geteuid()) &&
           (!(stamp.st_mode & 0022) || (stamp.st_mode & S_ISVTX));
}
bool regular(const Stat &stamp) noexcept {
    return S_ISREG(stamp.st_mode) && resident(stamp) && stamp.st_nlink == 1 &&
           stamp.st_uid == ::geteuid() && !(stamp.st_mode & 0022) &&
           stamp.st_ino != 0 && stamp.st_size > 0 && (stamp.st_birthtimespec.tv_sec || stamp.st_birthtimespec.tv_nsec);
}
bool sameAcrossRename(const Stat &a, const Stat &b) noexcept {
    return regular(a) && regular(b) && sameObject(a, b) && a.st_size == b.st_size &&
           sameTime(a.st_mtimespec, b.st_mtimespec);
}
bool sameSaved(const Stat &a, const Stat &b) noexcept {
    return sameAcrossRename(a, b) && a.st_flags == b.st_flags && sameTime(a.st_ctimespec, b.st_ctimespec);
}
bool safeLeaf(const QByteArray &leaf) noexcept {
    return !leaf.isEmpty() && leaf.size() <= 255 && leaf != "." && leaf != ".." &&
           !leaf.contains('/') && !leaf.contains('\0');
}
bool allowedByMountTable(const std::vector<Mount> &mounted, const QByteArray &path) {
    const Mount *best = nullptr;
    qsizetype width = 0;
    for (const auto &entry : mounted) {
        const auto len = strnlen(entry.f_mntonname, sizeof entry.f_mntonname);
        if (!len || len == sizeof entry.f_mntonname)
            return false;
        const auto mount = QByteArray::fromRawData(entry.f_mntonname, qsizetype(len));
        if ((mount == "/" || path == mount || (path.startsWith(mount) && path.size() > mount.size() &&
                                               path.at(mount.size()) == '/')) && mount.size() >= width) {
            if (best && width == mount.size())
                return false;
            best = &entry;
            width = mount.size();
        }
    }
    return best && localApfs(*best);
}

enum class Phase { New, Pinning, Pinned, Observing, SeenStage, Opening, Held, Approved, Reading, Consuming, Ready, Delivered, Dead };
}

Window Window::start() noexcept {
    return {::mach_continuous_time()};
}
bool Window::current() const noexcept {
    return state() == State::Current;
}

Window::State Window::state() const noexcept {
    static const auto scale = [] {
        mach_timebase_info_data_t value{};
        if (::mach_timebase_info(&value) != KERN_SUCCESS)
            return mach_timebase_info_data_t{};
        return value;
    }();
    const auto now = ::mach_continuous_time();
    if (!started || now < started || !scale.denom || !scale.numer)
        return State::Invalid;
    // Both supported Mac architectures provide a wide intermediate.
    using Wide = unsigned __int128;
    return Wide(now - started) * scale.numer < Wide(snapshotLifetimeMs) * 1000000 * scale.denom
        ? State::Current : State::Expired;
}

struct Capture::Impl {
    const Binding binding;
    const std::shared_ptr<SubmissionGate> submission;
    const std::thread::id ownerThread = std::this_thread::get_id();
    std::mutex borrowGate; // Serializes only Live probes, never Stop.
    bool checkedBorrow = false;
    mutable std::mutex gate;
    Phase phase = Phase::New;
    Status failure = Status::Unavailable;
    bool inFlight = false;
    std::shared_ptr<const Parents> parents;
    QByteArray stageLeaf;
    Stat stageStamp{};
    std::shared_ptr<const Held> held;
    QString receiptHash;
    Result observed;

    explicit Impl(Binding value) : binding(std::move(value)), submission(new SubmissionGate(binding.window)) {}

    bool liveLocked() const noexcept {
        return phase != Phase::Dead && phase != Phase::Delivered && binding.window.current();
    }
    bool live() const noexcept {
        std::lock_guard lock(gate);
        return liveLocked();
    }
    void fail(Status reason) noexcept {
        std::shared_ptr<const Parents> dropParents;
        std::shared_ptr<const Held> dropHeld;
        {
            std::lock_guard lock(gate);
            submission->close();
            if (phase == Phase::Delivered)
                return;
            if (phase == Phase::Dead) {
                if (reason == Status::Cancelled)
                    failure = reason; // Stop still owns an undelivered result.
                return;
            }
            failure = !binding.window.current() && reason != Status::Cancelled ? Status::Expired : reason;
            phase = Phase::Dead;
            dropParents.swap(parents);
            dropHeld.swap(held);
        }
    }
    Result failed() const noexcept {
        std::lock_guard lock(gate);
        return {!binding.window.current() && phase != Phase::Dead ? Status::Expired : failure, 0, {}};
    }
    // Stop and each syscall admission are serialized here, not across kernel
    // I/O. A just-admitted syscall may return after Stop; never use that result.
    template<class F>
    bool operation(F syscall) noexcept {
        {
            std::lock_guard lock(gate);
            if (!liveLocked() || inFlight)
                return false;
            inFlight = true;
        }
        const bool ok = syscall();
        std::lock_guard lock(gate);
        inFlight = false;
        return ok && liveLocked();
    }

    bool recheck(const Parents &parent) noexcept {
        for (size_t i = 0; i < parent.chain.size(); ++i) {
            const auto &node = parent.chain[i];
            Stat held{}, at{};
            if (!operation([&] { return ::fstat(node.fd.get(), &held) == 0; }) ||
                !safeDirectory(held) || !sameObject(held, node.stamp))
                return false;
            if (i && (!operation([&] {
                    return ::fstatat(parent.chain[i-1].fd.get(), node.leaf.constData(), &at, AT_SYMLINK_NOFOLLOW) == 0;
                }) || !safeDirectory(at) || !sameObject(held, at)))
                return false;
        }
        Mount observed{};
        return operation([&] { return ::fstatfs(parent.last(), &observed) == 0; }) &&
               localApfs(observed) && sameVolume(observed, parent.finalMount);
    }
    bool leafStat(const Parents &parent, const QByteArray &leaf, Stat &stamp) noexcept {
        return operation([&] { return ::fstatat(parent.last(), leaf.constData(), &stamp, AT_SYMLINK_NOFOLLOW) == 0; });
    }
    bool missing(const Parents &parent, const QByteArray &leaf) noexcept {
        return operation([&] {
            Stat rejected{};
            return ::fstatat(parent.last(), leaf.constData(), &rejected, AT_SYMLINK_NOFOLLOW) != 0 && errno == ENOENT;
        });
    }
    bool currentFile(const Parents &parent, const Held &file) noexcept {
        // Post-publish directory changes (including a swap and swap-back
        // with an observable metadata change) invalidate this observation.
        Stat actual{}, at{}, directory{};
        const auto &savedDirectory = file.directoryAfterRename;
        return recheck(parent) &&
               operation([&] { return ::fstat(parent.last(), &directory) == 0; }) &&
               sameObject(savedDirectory, directory) &&
               sameTime(savedDirectory.st_ctimespec, directory.st_ctimespec) &&
               sameTime(savedDirectory.st_mtimespec, directory.st_mtimespec) &&
               operation([&] { return ::fstat(file.fd.get(), &actual) == 0; }) &&
               sameSaved(file.stamp, actual) && leafStat(parent, parent.finalLeaf, at) &&
               sameSaved(file.stamp, at);
    }

    bool borrowedLive() noexcept {
        if (std::this_thread::get_id() == ownerThread)
            return false;
        std::lock_guard probe(borrowGate);
        std::shared_ptr<const Parents> parent;
        std::shared_ptr<const Held> file;
        {
            std::lock_guard lock(gate);
            if (phase != Phase::Consuming || !liveLocked())
                return false;
            parent = parents;
            file = held;
        }
        if (!parent || !file || !currentFile(*parent, *file)) {
            fail(Status::Changed);
            return false;
        }
        std::lock_guard lock(gate);
        if (phase != Phase::Consuming || !liveLocked())
            return false;
        checkedBorrow = true;
        return true;
    }
    bool consume(const Consumer &consumer, QByteArrayView bytes, const Live &current) noexcept {
        {
            std::lock_guard lock(gate);
            if (!liveLocked() || inFlight || phase != Phase::Reading)
                return false;
            phase = Phase::Consuming; // One invocation admitted; never call out under gate.
        }
        bool accepted = false;
        const Submission permit = submission;
        try {
            accepted = consumer(bytes, current, permit);
        } catch (...) {
            accepted = false;
        }
        submission->close();
        if (!accepted) return false;
        // Retired callbacks cannot obtain new data. Do not race a metadata
        // probe or let a copied Live access a later phase.
        std::unique_lock probe(borrowGate, std::try_to_lock);
        if (!probe.owns_lock())
            return false;
        std::lock_guard lock(gate);
        if (!checkedBorrow || !liveLocked() || inFlight || phase != Phase::Consuming)
            return false;
        phase = Phase::Reading;
        return true;
    }

    ssize_t readAt(const Parents &parent, const Held &file, char *buffer, size_t count, off_t offset) noexcept {
        for (;;) {
            ssize_t n = -1;
            int reason = 0;
            // Each block, short read, EINTR retry and EOF probe has its own
            // identity check and independent Stop/deadline admission.
            if (!currentFile(parent, file) || !operation([&] {
                    n = ::pread(file.fd.get(), buffer, count, offset);
                    reason = n < 0 ? errno : 0;
                    return n >= 0 || reason == EINTR;
                }) || !currentFile(parent, file))
                return -1;
            if (n >= 0)
                return n;
        }
    }
    QByteArray readDigest(const Parents &parent, const Held &file, QByteArray *retained) {
        const qint64 bytes = file.stamp.st_size;
        if (bytes <= 0 || bytes > maxSnapshotBytes || !live())
            return {};
        if (retained)
            retained->resize(qsizetype(bytes));
        QByteArray scratch(retained ? 0 : blockSize, Qt::Uninitialized);
        QCryptographicHash sha(QCryptographicHash::Sha256);
        for (qint64 offset = 0; offset < bytes;) {
            const auto wanted = size_t(std::min<qint64>(blockSize, bytes - offset));
            char *out = retained ? retained->data() + offset : scratch.data();
            const auto n = readAt(parent, file, out, wanted, off_t(offset));
            if (n <= 0 || size_t(n) > wanted)
                return {};
            sha.addData(QByteArrayView(out, qsizetype(n)));
            offset += n;
        }
        char extra = 0;
        if (readAt(parent, file, &extra, 1, off_t(bytes)) != 0)
            return {};
        return sha.result();
    }
};

Capture::Capture(Binding binding) : d(std::make_shared<Impl>(std::move(binding))) {}
Capture::~Capture() { d->fail(Status::Unavailable); }
const Binding &Capture::binding() const noexcept { return d->binding; }

std::shared_ptr<Capture> Capture::create(Activation activation) noexcept {
    try {
        const auto &b = activation.binding;
        if (!b.window.current() || b.exportId.isEmpty() || !hexHash(b.nonce) || b.projectId.isEmpty() ||
            !b.destination.startsWith('/') || !b.destination.endsWith(".mp4", Qt::CaseInsensitive) ||
            b.revision < 0 || b.headSeq < 0 || !hexHash(b.headHash) || !hexHash(b.documentHash) ||
            !hexHash(b.markerHash) || !hexHash(b.renderHash))
            return {};
        return std::shared_ptr<Capture>(new Capture(std::move(activation.binding)));
    } catch (...) {
        return {};
    }
}

void Capture::prepareParents() noexcept {
    try {
        {
            std::lock_guard lock(d->gate);
            if (!d->liveLocked() || d->phase != Phase::New || std::this_thread::get_id() == d->ownerThread)
                return;
            d->phase = Phase::Pinning;
        }
        const auto path = QFile::encodeName(d->binding.destination);
        if (!path.startsWith('/') || path.size() > 4096 ||
            QFile::decodeName(path).normalized(QString::NormalizationForm_C) !=
                d->binding.destination.normalized(QString::NormalizationForm_C)) {
            d->fail(Status::Unsupported);
            return;
        }
        const auto components = path.mid(1).split('/');
        if (components.isEmpty() || components.size() > maxDepth) {
            d->fail(Status::Unsupported);
            return;
        }
        for (const auto &leaf : components)
            if (!safeLeaf(leaf)) {
                d->fail(Status::Unsupported);
                return;
            }

        // MNT_NOWAIT is only a cached namespace prefilter, not proof that a
        // mount cannot be changed by another process between observations.
        std::vector<Mount> mounted(maxMounts);
        int count = 0;
        if (!d->operation([&] {
                count = ::getfsstat(mounted.data(), int(mounted.size() * sizeof(Mount)), MNT_NOWAIT);
                return count > 0 && count < maxMounts;
            })) {
            d->fail(Status::Unsupported);
            return;
        }
        mounted.resize(size_t(count));
        auto result = std::make_shared<Parents>();
        result->finalLeaf = components.last();
        result->parentPath = path.left(path.size() - result->finalLeaf.size() - 1);
        if (result->parentPath.isEmpty()) result->parentPath = "/";
        result->chain.reserve(size_t(components.size()));
        QByteArray name = "/";
        for (qsizetype i = 0; i < components.size(); ++i) {
            const bool root = i == 0;
            const auto leaf = root ? QByteArray("/") : components.at(i - 1);
            if (!root) {
                if (name != "/") name += '/';
                name += leaf;
            }
            if (!allowedByMountTable(mounted, name)) {
                d->fail(Status::Unsupported);
                return;
            }
            int opened = -1;
            const int parent = root ? -1 : result->chain.back().fd.get();
            Stat named{};
            if (!root && (!d->operation([&] {
                    return ::fstatat(parent, leaf.constData(), &named, AT_SYMLINK_NOFOLLOW) == 0;
                }) || !safeDirectory(named))) {
                d->fail(Status::Unsupported);
                return;
            }
            const auto admitted = d->operation([&] {
                // Traversal only. Never request listing rights for ancestors.
                // Search failure disables inspection, not the ordinary export.
                constexpr auto flags = O_SEARCH | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC;
                opened = root ? ::open("/", flags) : ::openat(parent, leaf.constData(), flags);
                return opened >= 0;
            });
            Fd fd(opened);
            Stat st{};
            Mount mount{};
            if (!admitted || !d->operation([&] { return ::fstat(fd.get(), &st) == 0; }) ||
                !safeDirectory(st) || (!root && !sameObject(named, st)) ||
                !d->operation([&] { return ::fstatfs(fd.get(), &mount) == 0; }) || !localApfs(mount)) {
                d->fail(Status::Unsupported);
                return;
            }
            result->finalMount = mount;
            result->chain.push_back({leaf, std::move(fd), st});
        }
        // The optional reader is stricter than ordinary export. In
        // particular, do not capture in a shared writable drop directory.
        if (result->chain.back().stamp.st_uid != ::geteuid() ||
            (result->chain.back().stamp.st_mode & 0022) || !d->recheck(*result)) {
            d->fail(Status::Changed);
            return;
        }
        std::lock_guard lock(d->gate);
        if (d->liveLocked() && d->phase == Phase::Pinning) {
            d->parents = std::move(result);
            d->phase = Phase::Pinned;
        }
    } catch (...) {
        d->fail(Status::IoFailed);
    }
}

void Capture::observeBeforeRename(const QString &nativeStage, const QString &nativeDestination) noexcept {
    try {
        std::shared_ptr<const Parents> parent;
        {
            std::lock_guard lock(d->gate);
            if (d->liveLocked() && d->phase == Phase::Pinned) {
                d->phase = Phase::Observing;
                parent = d->parents;
            }
        }
        if (!parent || nativeDestination != d->binding.destination || std::this_thread::get_id() == d->ownerThread) {
            d->fail(Status::Unavailable);
            return;
        }
        const auto stagePath = QFile::encodeName(nativeStage);
        const auto prefix = parent->parentPath == "/" ? parent->parentPath : parent->parentPath + '/';
        const auto stage = stagePath.mid(prefix.size());
        static const QRegularExpression stagePattern(
            QStringLiteral("^\\.ant-[0-9a-f]{8}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{12}\\.mp4$"));
        if (!stagePath.startsWith(prefix) || !safeLeaf(stage) || stage.size() != 45 || stage == parent->finalLeaf ||
            !stagePattern.match(QString::fromLatin1(stage)).hasMatch()) {
            d->fail(Status::Unsupported);
            return;
        }
        Stat stamp{};
        if (!d->recheck(*parent) || !d->missing(*parent, parent->finalLeaf) ||
            !d->leafStat(*parent, stage, stamp) || !regular(stamp) ||
            stamp.st_dev != parent->chain.back().stamp.st_dev) {
            d->fail(Status::Changed);
            return;
        }
        if (stamp.st_size > maxSnapshotBytes) {
            d->fail(Status::TooLarge);
            return;
        }
        std::lock_guard lock(d->gate);
        if (d->liveLocked() && d->phase == Phase::Observing) {
            d->stageLeaf = stage;
            d->stageStamp = stamp;
            d->phase = Phase::SeenStage;
        }
    } catch (...) {
        d->fail(Status::IoFailed);
    }
}

void Capture::observeRenameResult(bool exclusiveRenameSucceeded) noexcept {
    if (!exclusiveRenameSucceeded) {
        d->fail(Status::Unavailable); // A successful legacy link is not this proof.
        return;
    }
    try {
        std::shared_ptr<const Parents> parent;
        QByteArray stage;
        Stat before{};
        {
            std::lock_guard lock(d->gate);
            if (d->liveLocked() && d->phase == Phase::SeenStage) {
                d->phase = Phase::Opening;
                parent = d->parents;
                stage = d->stageLeaf;
                before = d->stageStamp;
            }
        }
        Stat at{}, opened{}, directory{};
        Mount mount{};
        if (!parent || std::this_thread::get_id() == d->ownerThread || !d->recheck(*parent) ||
            !d->operation([&] { return ::fstat(parent->last(), &directory) == 0; }) ||
            !d->missing(*parent, stage) ||
            !d->leafStat(*parent, parent->finalLeaf, at) || !sameAcrossRename(before, at)) {
            d->fail(Status::Changed);
            return;
        }
        int file = -1;
        const bool admitted = d->operation([&] {
            file = ::openat(parent->last(), parent->finalLeaf.constData(), O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
            return file >= 0;
        });
        Fd fd(file);
        if (!admitted ||
            !d->operation([&] { return ::fstat(fd.get(), &opened) == 0; }) || !sameSaved(at, opened) ||
            !d->operation([&] { return ::fstatfs(fd.get(), &mount) == 0; }) || !localApfs(mount) ||
            !sameVolume(parent->finalMount, mount)) {
            d->fail(Status::Changed);
            return;
        }
        auto candidate = std::make_shared<Held>(Held{std::move(fd), opened, directory});
        if (!d->currentFile(*parent, *candidate)) {
            d->fail(Status::Changed);
            return;
        }
        std::lock_guard lock(d->gate);
        if (d->liveLocked() && d->phase == Phase::Opening) {
            d->held = std::move(candidate);
            d->phase = Phase::Held;
        }
    } catch (...) {
        d->fail(Status::IoFailed);
    }
}

bool Capture::permitRead(SavedCas proof) noexcept {
    {
        std::lock_guard lock(d->gate);
        if (d->liveLocked() && d->phase == Phase::Held && d->held && proof.binding == d->binding &&
            hexHash(proof.receiptHash)) {
            d->receiptHash = std::move(proof.receiptHash);
            d->phase = Phase::Approved;
            return true;
        }
    }
    d->fail(Status::Unavailable);
    return false;
}

Result Capture::readOnce(const Consumer &consumer) noexcept {
    try {
        std::shared_ptr<const Parents> parent;
        std::shared_ptr<const Held> file;
        {
            std::lock_guard lock(d->gate);
            if (d->liveLocked() && d->phase == Phase::Approved && consumer &&
                std::this_thread::get_id() != d->ownerThread) {
                d->phase = Phase::Reading;
                parent = d->parents;
                file = d->held;
            }
        }
        if (!parent || !file || !d->currentFile(*parent, *file)) {
            d->fail(Status::Changed);
            return d->failed();
        }
        QByteArray snapshot;
        const auto digest = d->readDigest(*parent, *file, &snapshot);
        if (digest.size() != 32 || !d->currentFile(*parent, *file)) {
            d->fail(Status::Changed);
            return d->failed();
        }
        const Live current = [weak = std::weak_ptr<Impl>(d)]() noexcept {
            const auto borrowed = weak.lock();
            return borrowed && borrowed->borrowedLive();
        };
        if (!d->consume(consumer, QByteArrayView(snapshot), current)) {
            d->fail(d->submission->decoderTimedOut.load(std::memory_order_acquire) ?
                    Status::Expired : Status::ConsumerRejected);
            return d->failed();
        }
        const auto afterDigest = d->readDigest(*parent, *file, nullptr);
        if (afterDigest != digest || !d->currentFile(*parent, *file)) {
            d->fail(Status::Changed);
            return d->failed();
        }
        {
            std::lock_guard lock(d->gate);
            if (d->liveLocked() && d->phase == Phase::Reading) {
                d->observed = {Status::SnapshotObserved, qint64(snapshot.size()), digest};
                // The local worker still owns both handles until this
                // stack returns. Only non-media observations await GUI.
                d->parents.reset();
                d->held.reset();
                d->phase = Phase::Ready;
                return d->observed;
            }
        }
    } catch (...) {
        d->fail(Status::IoFailed);
    }
    return d->failed();
}

bool Capture::claimResult(const Result &result, const QString &receiptHash) noexcept {
    std::shared_ptr<const Parents> dropParents;
    std::shared_ptr<const Held> dropHeld;
    {
        std::lock_guard lock(d->gate);
        if (!d->liveLocked() || d->phase != Phase::Ready || d->receiptHash != receiptHash ||
            result.status != Status::SnapshotObserved || result.byteCount != d->observed.byteCount ||
            result.sha256 != d->observed.sha256)
            return false;
        d->phase = Phase::Delivered;
        dropParents.swap(d->parents);
        dropHeld.swap(d->held);
    }
    return true;
}

bool Capture::active() const noexcept { return d->live(); }
void Capture::revoke() noexcept { d->fail(Status::Cancelled); }
void Capture::abandon() noexcept { d->fail(Status::Unavailable); }
void Capture::expire() noexcept {
    if (!d->binding.window.current())
        d->fail(Status::Expired);
}
Result Capture::unavailable() const noexcept { return d->failed(); }
} // namespace ManualSavedOutputMac
