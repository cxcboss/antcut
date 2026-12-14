#include "manualsavedoutputinspectionmac.h"

#ifdef Q_OS_MACOS
#include "savedoutputdecodemac.h"
#include <QCryptographicHash>
#include <algorithm>
#include <atomic>
#include <memory>
#include <pthread.h>

namespace ManualSavedOutputMac {
namespace {
// Each native save decision creates a new one-shot pair. Keeping a copy of
// either function cannot reopen a spent observation or substitute a result.
// The digest and length never leave this private pair or become a receipt.
enum class Step : unsigned char { New, Reading, Ready, Spent };
struct Observation {
    std::atomic<Step> step{Step::New};
    QByteArray digest;
    qint64 length = 0;
};

bool soundAndPicture(const SavedOutputDecodeMac::Result &r) noexcept {
    using D = SavedOutputDecodeMac::Status;
    if (!r.observed() || r.detail != SavedOutputDecodeMac::Detail::NoDetail ||
        r.videoFrames < 2 || !r.audioRows || !r.audioSampleFrames ||
        !r.audioSampleRate || (r.audioChannels != 1 && r.audioChannels != 2) ||
        r.videoFrames != r.rawVideoDurations + r.missingRawVideoDurations ||
        r.videoFrames != r.outputVideoDurations + r.missingOutputVideoDurations ||
        r.tableCorroboratedFrames > r.videoFrames ||
        r.tableCorroboratedFrames < std::max(r.missingRawVideoDurations, r.missingOutputVideoDurations) ||
        r.tableCorroboratedFrames > r.missingRawVideoDurations + r.missingOutputVideoDurations)
        return false;
    return (r.status == D::ObservedNativeDurations) == !r.tableCorroboratedFrames;
}
} // namespace

Inspection makeInspection() noexcept {
    try {
        auto state = std::make_shared<Observation>();
        return {
            [state](QByteArrayView bytes, const Live &live, const Submission &permit) noexcept {
                auto step = Step::New;
                if (!state->step.compare_exchange_strong(step, Step::Reading))
                    return false;
                // Any failure leaves the one-use permit taken. Never enqueue
                // the borrowed input or the live callback, even on cancellation.
                try {
                    if (pthread_main_np() || !live || !live() || !permit || !bytes.data() ||
                        bytes.size() < 24 || bytes.size() > maxSnapshotBytes)
                        return false;
                    QCryptographicHash sha(QCryptographicHash::Sha256);
                    constexpr qsizetype chunk = 32 * 1024;
                    for (qsizetype at = 0; at < bytes.size(); at += chunk) {
                        if (!live() || !permit->admit()) return false;
                        sha.addData(bytes.sliced(at, std::min(chunk, bytes.size() - at)));
                        if (!live()) return false;
                    }
                    auto hash = sha.result();
                    if (hash.size() != 32 || !live()) return false;
                    const auto evidence = SavedOutputDecodeMac::inspect(bytes, live, permit);
                    if (evidence.status == SavedOutputDecodeMac::Status::TimedOut) permit->noteTimeout();
                    if (!live() || !soundAndPicture(evidence)) return false;
                    state->length = bytes.size();
                    state->digest = std::move(hash);
                    step = Step::Reading;
                    return state->step.compare_exchange_strong(step, Step::Ready,
                                                              std::memory_order_release,
                                                              std::memory_order_relaxed);
                } catch (...) {
                    return false;
                }
            },
            [state](const Result &claimed) noexcept {
                // Studio must first commit the normal export, recheck its
                // project, history and save claim, and retire the worker.
                // No media, file or further SDK access on the GUI thread.
                if (state->step.exchange(Step::Spent, std::memory_order_acq_rel) != Step::Ready)
                    return false;
                return pthread_main_np() && claimed.status == Status::SnapshotObserved &&
                    claimed.byteCount == state->length && claimed.sha256.size() == 32 &&
                    claimed.sha256 == state->digest;
            }
        };
    } catch (...) {
        return {};
    }
}
} // namespace ManualSavedOutputMac
#endif
