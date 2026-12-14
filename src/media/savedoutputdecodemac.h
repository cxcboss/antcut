#pragma once

#include <QtGlobal>
#ifdef Q_OS_MACOS
#include "manualsavedoutputmac.h"

// Private observer, not a receipt or a publish decision. No paths, URLs,
// digests, image/audio content, user fields, or error strings in the result.
namespace SavedOutputDecodeMac {
enum class Status {
    Unavailable, Busy, Cancelled, TimedOut, AdmissionRejected, Limit,
    RangeRejected, AssetShape, VideoClock, VideoBuffer, AudioClock,
    AudioBuffer, Incomplete, NativeFailure, CleanupFailed,
    ObservedNativeDurations, ObservedTableCorroborated
};

// Technical stage only. No native error text, URLs, offsets, media bytes,
// per-frame times, or other content. Consume on the private worker only.
enum class Detail {
    NoDetail, BridgeBudget, BridgeRange, BridgeCopy, BridgeClosed,
    RequestBudget, RequestState, RequestIdentity, RequestType,
    RequestOffset, RequestLength, RequestAdvance, RequestResponse,
    RequestCoverage, RequestRenewal, RequestAuthentication, RequestCancelled,
    AssetTracks, AssetPolicy, AssetDuration, TrackIdentity, TrackTransform,
    VideoNaturalTimeScale, AudioNaturalTimeScale, VideoTimeRange, AudioTimeRange,
    CompressedVideoShape, CompressedAudioShape,
    VideoDataReady, VideoAttachments, VideoPixelFormat, VideoDimensions,
    VideoCapacity, VideoPlaneLayout, VideoPixelLock, VideoPixelUnlock,
    VideoPts, VideoDuration, VideoAdjacentPts, VideoTail, VideoCount,
    PcmRows, PcmCount, PcmDataReady, PcmPts, PcmDuration, PcmTiming, PcmFormat, PcmFlags,
    PcmDataLength, PcmTotalSampleSize, PcmDataSegment,
    ReaderSetup, ReaderStart, ReaderEnd, Cleanup
};

struct Result {
    Status status = Status::Unavailable;
    Detail detail = Detail::NoDetail;
    quint32 videoFrames = 0;
    quint32 rawVideoDurations = 0, missingRawVideoDurations = 0;
    quint32 outputVideoDurations = 0, missingOutputVideoDurations = 0;
    quint32 tableCorroboratedFrames = 0; // one or both AVF durations absent
    quint32 audioRows = 0, audioSampleFrames = 0; // per-channel frames
    quint32 audioChannels = 0, audioSampleRate = 0;

    bool observed() const noexcept {
        return status == Status::ObservedNativeDurations ||
               status == Status::ObservedTableCorroborated;
    }
};

// Only inside Capture::readOnce's synchronous Consumer on its private worker.
// The view and Live stay on that worker. Live must be a short, nonblocking
// authorization check. A successful observation is still subject to Capture's
// final custody and revocation checks. Closing the bridge discards unclaimed
// data. An already committed submission cannot be recalled; a stuck SDK call
// can quarantine that decoder slot after this returns. No evidence of
// writer-handle continuity, compressed packet consumption, rendered intent,
// quality or distribution.
[[nodiscard]] Result inspect(QByteArrayView snapshot, const ManualSavedOutputMac::Live &live,
                             const ManualSavedOutputMac::Submission &permit) noexcept;
} // namespace SavedOutputDecodeMac
#endif
