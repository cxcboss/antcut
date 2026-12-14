#include "savedoutputdecodemac.h"

#ifdef Q_OS_MACOS
#include "savedoutputadmission.h"

#import <Foundation/Foundation.h>
#import <AVFoundation/AVFoundation.h>
#import <AVFAudio/AVAudioSettings.h>
#import <AudioToolbox/AudioToolbox.h>
#import <CoreGraphics/CoreGraphics.h>
#import <CoreMedia/CoreMedia.h>
#import <CoreVideo/CoreVideo.h>
#import <dispatch/dispatch.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <utility>
#include <vector>

#if !__has_feature(objc_arc)
#error "Saved output inspection requires ARC"
#endif

namespace {
using SavedOutputDecodeMac::Detail;
using SavedOutputDecodeMac::Result;
using SavedOutputDecodeMac::Status;
using ManualSavedOutputMac::Live;
using ManualSavedOutputMac::Submission;
using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;

// Limits on application work and observations, not an OS memory cap or a
// hard deadline on SDK internals. No promise of erasing already handed-off
// chunks, preventing system decoder concealment or controlling OS caches.
constexpr auto wallBudget = 12s, maxSeconds = 30s;
constexpr auto pollInterval = 5ms;
constexpr size_t MiB = 1024 * 1024, maxBytes = 64 * MiB, maxServed = 128 * MiB;
constexpr size_t chunkSize = 32 * 1024, maxRequests = 256, maxTurns = 32768;
constexpr size_t maxSurface = 16 * MiB, maxStride = 8192, maxActiveVideo = 1024 * MiB;
constexpr quint32 maxFrames = 1800, maxPcmRows = 4096, maxPcmRowFrames = 65536;
constexpr quint32 maxPcmFrames = 30 * 48000;
constexpr qint64 aacFrame = 1024, maxPriming = 4096;

struct Interval {
    qint64 start;
    quint32 duration;
};

// Only derived geometry and times reach the decoder queue. In particular
// this does not contain the admission input, a QByteArrayView or Live.
struct Plan {
    size_t length = 0, mediaBegin = 0;
    quint32 videoId = 0, audioId = 0, width = 0, height = 0;
    quint32 videoScale = 0, rate = 0, channels = 0, audioFrames = 0;
    qint64 videoEnd = 0;
    std::vector<Interval> display;
};

std::optional<Status> planFor(const SavedOutputAdmission::Result &r, size_t n, Plan &p) {
    const auto &v = r.video;
    const auto &a = r.audio;
    if (!r.eligibleForDecode() || !r.movieTimescale || !r.movieDurationTicks ||
        r.movieDurationTicks > quint64(maxSeconds.count()) * r.movieTimescale ||
        !r.mediaBegin || r.mediaBegin >= n || r.mediaEnd != n ||
        !v.id || !a.id || v.id == a.id || !v.timescale ||
        v.edit.durationMovieTicks != r.movieDurationTicks ||
        a.edit.durationMovieTicks != r.movieDurationTicks)
        return Status::AdmissionRejected;

    // Admission already bounds all clocks to <= 10^6 ticks/sec and 32s.
    // Restrict to full video frames and integer, equally long PCM coverage.
    const auto videoProduct = r.movieDurationTicks * v.timescale;
    const auto audioProduct = r.movieDurationTicks * a.sampleRate;
    if (videoProduct % r.movieTimescale || v.edit.mediaStartTicks != v.presentationFirst ||
        v.samples.size() < 2 || !v.samples.front().sync)
        return Status::VideoClock;
    if (!v.width || !v.height || ((v.width | v.height) & 1u) ||
        std::max(v.width, v.height) > 1920 || std::min(v.width, v.height) > 1080 ||
        v.samples.size() > maxFrames ||
        size_t(v.width) * v.height * 3 / 2 * v.samples.size() > maxActiveVideo)
        return Status::Limit;

    p.length = n;
    p.mediaBegin = size_t(r.mediaBegin);
    p.videoId = v.id;
    p.audioId = a.id;
    p.width = v.width;
    p.height = v.height;
    p.videoScale = v.timescale;
    p.videoEnd = qint64(videoProduct / r.movieTimescale);
    p.display.reserve(v.samples.size());
    for (const auto &s : v.samples)
        p.display.push_back({s.pts - v.edit.mediaStartTicks, s.duration});
    std::sort(p.display.begin(), p.display.end(),
              [](const Interval &x, const Interval &y) { return x.start < y.start; });
    qint64 cursor = 0;
    for (const auto &span : p.display) {
        if (span.start != cursor || !span.duration) return Status::VideoClock;
        cursor += span.duration;
    }
    if (cursor != p.videoEnd || cursor != v.presentationEnd - v.edit.mediaStartTicks)
        return Status::VideoClock;

    // AAC-LC with a 1024-frame access unit (frameLengthFlag=0 at admission).
    // The edit is applied once, by AVF. There is no synthetic trim or padding.
    if (!a.sampleRate || a.sampleRate > 48000 || a.timescale != a.sampleRate ||
        !a.channels || a.channels > 2 || audioProduct % r.movieTimescale ||
        a.samples.empty() || a.presentationFirst != 0 ||
        a.edit.mediaStartTicks < 0 || a.edit.mediaStartTicks > maxPriming)
        return Status::AudioClock;
    const auto effective = qint64(audioProduct / r.movieTimescale);
    if (effective <= 0 || effective > maxPcmFrames) return Status::Limit;
    cursor = 0;
    for (const auto &s : a.samples) {
        if (s.pts != cursor || s.dts != cursor || s.duration != aacFrame) return Status::AudioClock;
        cursor += s.duration;
    }
    const auto tail = cursor - a.edit.mediaStartTicks - effective;
    if (tail < 0 || tail >= aacFrame || cursor != a.presentationEnd ||
        quint64(cursor) != a.mediaDurationTicks)
        return Status::AudioClock;
    p.audioFrames = quint32(effective);
    p.channels = a.channels;
    p.rate = a.sampleRate;
    return std::nullopt;
}

bool authorized(const Live &live) noexcept {
    try {
        @try { return live && live(); }
        @catch (NSException *exception) { (void)exception; return false; }
    } catch (...) { return false; }
}

// One process-local slot, including native calls which outlive a timeout.
// No watchdog ever kills the process or opens another reader. A stuck native
// call quarantines its slot and any SDK-owned buffers until it returns.
std::atomic_flag occupied = ATOMIC_FLAG_INIT;

class Bridge final {
    enum class Phase { Idle, Asked, Granted };
    const Clock::time_point deadline_;
    const Submission permit_;
    std::mutex mutex_;
    std::condition_variable changed_;
    bool ownsSlot_ = false, sealed_ = false, finished_ = false, submitting_ = false;
    std::optional<Result> failure_;
    Result result_;
    Phase phase_ = Phase::Idle;
    size_t offset_ = 0, count_ = 0, turns_ = 0;
    NSData *__strong reply_ = nil; // a single unclaimed bounded COPY, never a view

    void closeLocked(Status why, Detail detail = Detail::NoDetail) {
        if (!failure_) failure_ = Result{why, detail};
        sealed_ = true;
        reply_ = nil;
        changed_.notify_all();
    }
    bool openLocked() {
        if (Clock::now() >= deadline_) closeLocked(Status::TimedOut);
        return !sealed_;
    }

public:
    Bridge(Clock::time_point deadline, const Submission &permit) : deadline_(deadline), permit_(permit) {}
    ~Bridge() {
        if (ownsSlot_) occupied.clear(std::memory_order_release);
    }
    bool claim() {
        ownsSlot_ = !occupied.test_and_set(std::memory_order_acquire);
        return ownsSlot_;
    }
    void deny(Status why, Detail detail = Detail::NoDetail) {
        std::lock_guard lock(mutex_);
        closeLocked(why, detail);
    }
    bool open() {
        std::lock_guard lock(mutex_);
        return openLocked();
    }
private:
    // Ask from one of the two private queues. A data grant is a COMMIT while
    // holding this mutex, after its wait and final gate/time check. No AVF or
    // Live call holds the mutex. Only submit() can take a nonempty grant.
    bool ask(size_t offset, size_t count, NSData *__strong &copy) {
        std::unique_lock lock(mutex_);
        if (!changed_.wait_until(lock, deadline_, [&] { return sealed_ || phase_ == Phase::Idle; }))
            closeLocked(Status::TimedOut);
        if (!openLocked()) return false;
        if (count && submitting_) {
            closeLocked(Status::RangeRejected, Detail::RequestState);
            return false;
        }
        if (++turns_ > maxTurns) {
            closeLocked(Status::Limit, Detail::BridgeBudget);
            return false;
        }
        offset_ = offset;
        count_ = count;
        phase_ = Phase::Asked;
        changed_.notify_all();
        if (!changed_.wait_until(lock, deadline_, [&] { return sealed_ || phase_ == Phase::Granted; }))
            closeLocked(Status::TimedOut);
        if (!openLocked()) return false;
        if (count && !reply_) {
            closeLocked(Status::NativeFailure, Detail::BridgeCopy);
            return false;
        }
        copy = reply_;
        // Serialize every SDK handoff and checkpoint with Capture::revoke,
        // after the wait and retain. A worker Live probe by itself cannot
        // establish that Stop did not win while this grant was queued.
        if (!permit_->admit() || !openLocked()) {
            copy = nil;
            closeLocked(Status::Cancelled);
            return false;
        }
        if (count) submitting_ = true;
        reply_ = nil;
        phase_ = Phase::Idle;
        changed_.notify_all();
        return true;
    }

public:
    bool submit(size_t offset, size_t count, AVAssetResourceLoadingDataRequest *data) {
        if (!data || !count) {
            deny(Status::RangeRejected, Detail::BridgeRange);
            return false;
        }
        bool committed = false;
        @try {
            @autoreleasepool {
                NSData *part = nil;
                if (!ask(offset, count, part)) return false;
                committed = true;
                // No allocation, Foundation/AVF getter, wait, validation or
                // error callback after commit and before respondWithData.
                // A scheduled-out thread can race with Stop; a committed
                // SDK submission cannot be forcibly interrupted or recalled.
                @try { [data respondWithData:part]; }
                @finally { part = nil; }
            }
        } @finally {
            // The local part and submission's pool are already drained;
            // only SDK-owned references can outlive the handoff.
            if (committed) {
                std::lock_guard lock(mutex_);
                submitting_ = false;
            }
        }
        return true;
    }
    bool checkpoint() {
        NSData *unused = nil;
        return ask(0, 0, unused);
    }
    void seal() {
        std::lock_guard lock(mutex_);
        if (phase_ != Phase::Idle || submitting_) closeLocked(Status::RangeRejected, Detail::BridgeRange);
        sealed_ = true;
        reply_ = nil;
        changed_.notify_all();
    }
    void finish(Result r) {
        std::lock_guard lock(mutex_);
        sealed_ = true;
        reply_ = nil;
        result_ = r;
        finished_ = true;
        changed_.notify_all();
    }

    // Sole owner of the borrow. Neither argument escapes, even if a native
    // read hangs. No native reader, loader or delegate runs on this stack.
    Result serve(QByteArrayView bytes, const Live &live) {
        for (;;) {
            if (!authorized(live)) {
                deny(Status::Cancelled);
                return {Status::Cancelled};
            }
            size_t at = 0, n = 0;
            {
                std::unique_lock lock(mutex_);
                changed_.wait_until(lock, std::min(Clock::now() + pollInterval, deadline_), [&] {
                    return failure_.has_value() || finished_ || phase_ == Phase::Asked;
                });
                if (Clock::now() >= deadline_) closeLocked(Status::TimedOut);
                if (failure_) return *failure_;
                if (finished_) {
                    lock.unlock();
                    if (!authorized(live)) return {Status::Cancelled};
                    lock.lock();
                    if (failure_) return *failure_;
                    if (Clock::now() >= deadline_) return {Status::TimedOut};
                    return result_.observed() ? result_ : Result{result_.status, result_.detail};
                }
                if (phase_ != Phase::Asked) continue;
                at = offset_;
                n = count_;
            }
            @autoreleasepool {
                if (n > chunkSize || at > size_t(bytes.size()) || n > size_t(bytes.size()) - at) {
                    deny(Status::RangeRejected, Detail::BridgeRange);
                    return {Status::RangeRejected, Detail::BridgeRange};
                }
                if (!authorized(live)) {
                    deny(Status::Cancelled);
                    return {Status::Cancelled};
                }
                if (!open()) continue;
                if (!permit_->admit()) {
                    deny(Status::Cancelled);
                    return {Status::Cancelled};
                }
                NSData *copy = n ? [[NSData alloc] initWithBytes:bytes.data() + at length:n] : nil;
                if (n && (!copy || copy.length != n)) {
                    deny(Status::NativeFailure, Detail::BridgeCopy);
                    return {Status::NativeFailure, Detail::BridgeCopy};
                }
                // Recheck the held file. A published copy is only provisional:
                // ask() must win a separate atomic admission before transfer.
                if (!authorized(live)) {
                    deny(Status::Cancelled);
                    return {Status::Cancelled};
                }
                std::lock_guard lock(mutex_);
                if (!openLocked()) continue;
                reply_ = copy;
                phase_ = Phase::Granted;
                changed_.notify_all();
            }
        }
    }
};

NSError *deniedError() {
    return [NSError errorWithDomain:@"AntCutSavedOutput" code:1 userInfo:nil];
}
} // namespace

// Serial delegate. It has no pointer back to the caller's stack or media.
// Once the gate closes, even a retained delegate cannot request another byte.
@interface ACSavedOutputReadDelegate : NSObject <AVAssetResourceLoaderDelegate> {
    std::shared_ptr<Bridge> _bridge;
    NSString *_allowed;
    NSMutableIndexSet *_served;
    size_t _length, _mediaBegin, _requests, _delivered;
}
- (instancetype)initWithGate:(const std::shared_ptr<Bridge> &)gate
                         url:(NSURL *)url
                        plan:(const Plan &)plan;
- (BOOL)covered;
@end

@implementation ACSavedOutputReadDelegate
- (instancetype)initWithGate:(const std::shared_ptr<Bridge> &)gate
                         url:(NSURL *)url
                        plan:(const Plan &)plan {
    if ((self = [super init])) {
        _bridge = gate;
        _allowed = [url.absoluteString copy];
        _length = plan.length;
        _mediaBegin = plan.mediaBegin;
        _served = [[NSMutableIndexSet alloc] init];
    }
    return self;
}

- (BOOL)covered {
    // Admission independently proved that the two forward offset tables
    // exactly partition mdat. Overlapping requests cannot mask one hole.
    return _requests && _served.count == _length &&
           [_served containsIndexesInRange:NSMakeRange(0, _length)] &&
           [_served containsIndexesInRange:NSMakeRange(_mediaBegin, _length - _mediaBegin)];
}

- (BOOL)reject:(AVAssetResourceLoadingRequest *)r code:(Status)code detail:(Detail)detail {
    _bridge->deny(code, detail);
    @try {
        if (!r.cancelled && !r.finished) [r finishLoadingWithError:deniedError()];
    } @catch (NSException *exception) { (void)exception; }
    return YES; // take responsibility, fail closed; no fallback
}

- (BOOL)serveRequest:(AVAssetResourceLoadingRequest *)r {
    if (++_requests > maxRequests) return [self reject:r code:Status::Limit detail:Detail::RequestBudget];
    if (!_bridge->checkpoint() || r.cancelled || r.finished)
        return [self reject:r code:Status::RangeRejected detail:Detail::RequestState];
    NSURLRequest *request = r.request;
    NSString *method = request.HTTPMethod;
    auto info = r.contentInformationRequest;
    auto data = r.dataRequest;
    if (!request || ![request.URL.absoluteString isEqualToString:_allowed] || r.redirect ||
        request.HTTPBody || request.HTTPBodyStream || (!info && !data) ||
        (method && ![method isEqualToString:@"GET"] && !(!data && [method isEqualToString:@"HEAD"])))
        return [self reject:r code:Status::RangeRejected detail:Detail::RequestIdentity];

    size_t begin = 0, end = 0;
    if (data) {
        const auto at = data.requestedOffset;
        const auto requested = data.requestedLength;
        if (at < 0 || quint64(at) >= _length || data.currentOffset != at)
            return [self reject:r code:Status::RangeRejected detail:Detail::RequestOffset];
        if (requested < 0)
            return [self reject:r code:Status::RangeRejected detail:Detail::RequestLength];
        begin = size_t(at);
        // With the all-to-end flag the SDK length is a placeholder. Fixed
        // length requests must fit exactly; never clamp an invalid range.
        if (data.requestsAllDataToEndOfResource) end = _length;
        else {
            if (!requested || size_t(requested) > _length - begin)
                return [self reject:r code:Status::RangeRejected detail:Detail::RequestLength];
            end = begin + size_t(requested);
        }
        const auto budget = std::min(maxServed, 4 * _length);
        if (_delivered > budget || end - begin > budget - _delivered)
            return [self reject:r code:Status::Limit detail:Detail::RequestBudget];
    }
    if (info) {
        NSArray<NSString *> *types = info.allowedContentTypes;
        if (types.count && ![types containsObject:AVFileTypeMPEG4])
            return [self reject:r code:Status::RangeRejected detail:Detail::RequestType];
        if (!_bridge->checkpoint())
            return [self reject:r code:Status::RangeRejected detail:Detail::RequestState];
        info.contentType = AVFileTypeMPEG4;
        info.contentLength = static_cast<long long>(_length);
        info.byteRangeAccessSupported = YES;
    }

    for (size_t at = begin; at < end;) {
        @autoreleasepool {
            const auto n = std::min(chunkSize, end - at);
            // Potentially blocking SDK getters MUST precede the request for
            // a chunk. submit() does not return holding an unsubmitted copy,
            // including if respondWithData throws.
            if (r.cancelled || r.finished)
                return [self reject:r code:Status::RangeRejected detail:Detail::RequestState];
            if (data.currentOffset != static_cast<long long>(at))
                return [self reject:r code:Status::RangeRejected detail:Detail::RequestAdvance];
            if (!_bridge->submit(at, n, data))
                return [self reject:r code:Status::RangeRejected detail:Detail::RequestResponse];
            at += n;
            _delivered += n;
            if (!_bridge->checkpoint() || r.cancelled)
                return [self reject:r code:Status::RangeRejected detail:Detail::RequestState];
            if (data.currentOffset != static_cast<long long>(at))
                return [self reject:r code:Status::RangeRejected detail:Detail::RequestAdvance];
        }
    }
    if (r.cancelled || r.finished || !_bridge->checkpoint())
        return [self reject:r code:Status::RangeRejected detail:Detail::RequestState];
    [r finishLoading];
    if (!_bridge->checkpoint() || r.cancelled)
        return [self reject:r code:Status::RangeRejected detail:Detail::RequestState];
    if (data) [_served addIndexesInRange:NSMakeRange(begin, end - begin)];
    return YES;
}

- (BOOL)resourceLoader:(AVAssetResourceLoader *)loader
    shouldWaitForLoadingOfRequestedResource:(AVAssetResourceLoadingRequest *)r {
    (void)loader;
    try {
        @try { @autoreleasepool { return [self serveRequest:r]; } }
        @catch (NSException *exception) { (void)exception; }
    } catch (...) {}
    return [self reject:r code:Status::NativeFailure detail:Detail::RequestResponse];
}

- (BOOL)resourceLoader:(AVAssetResourceLoader *)loader
    shouldWaitForRenewalOfRequestedResource:(AVAssetResourceRenewalRequest *)r {
    (void)loader;
    return [self reject:r code:Status::RangeRejected detail:Detail::RequestRenewal];
}

- (BOOL)resourceLoader:(AVAssetResourceLoader *)loader
    shouldWaitForResponseToAuthenticationChallenge:(NSURLAuthenticationChallenge *)challenge {
    (void)loader;
    _bridge->deny(Status::RangeRejected, Detail::RequestAuthentication);
    @try { [challenge.sender cancelAuthenticationChallenge:challenge]; }
    @catch (NSException *exception) { (void)exception; }
    return YES;
}

- (void)resourceLoader:(AVAssetResourceLoader *)loader
    didCancelLoadingRequest:(AVAssetResourceLoadingRequest *)r {
    (void)loader;
    (void)r;
    _bridge->deny(Status::RangeRejected, Detail::RequestCancelled);
}
@end

namespace {
bool ticks(CMTime t, quint32 scale, qint64 &out) {
    if (t.flags != kCMTimeFlags_Valid || t.epoch || t.timescale <= 0 || !scale) return false;
    const auto numerator = static_cast<__int128>(t.value) * scale;
    if (numerator % t.timescale) return false;
    const auto value = numerator / t.timescale;
    if (value < 0 || value > static_cast<__int128>(scale) * maxSeconds.count()) return false;
    out = qint64(value);
    return true;
}

bool exactly(CMTime t, qint64 expected, quint32 scale) {
    qint64 actual = 0;
    return ticks(t, scale, actual) && actual == expected;
}

bool duration(CMTime d, const Interval &span, quint32 scale, bool &missing) {
    // Only the canonical kCMTimeInvalid is absent. A rounded, indefinite,
    // numeric zero, negative or inconsistent duration is a contradiction.
    missing = !d.flags && !d.epoch && !d.value && !d.timescale;
    return missing || exactly(d, span.duration, scale);
}

bool trackEndsAt(CMTimeRange range, quint32 scale, qint64 expected, qint64 &observedEnd) {
    return exactly(range.start, 0, scale) && exactly(range.duration, expected, scale) &&
           ticks(CMTimeRangeGetEnd(range), scale, observedEnd) && observedEnd == expected;
}

bool noTrim(CMSampleBufferRef s, CFStringRef key) {
    const auto value = CMGetAttachment(s, key, nullptr);
    if (!value) return true;
    return CFGetTypeID(value) == CFDictionaryGetTypeID() &&
           exactly(CMTimeMakeFromDictionary(static_cast<CFDictionaryRef>(value)), 0, 1);
}

bool ready(CMSampleBufferRef s) {
    return CMSampleBufferIsValid(s) && CMSampleBufferDataIsReady(s) &&
           noTrim(s, kCMSampleBufferAttachmentKey_TrimDurationAtStart) &&
           noTrim(s, kCMSampleBufferAttachmentKey_TrimDurationAtEnd);
}

// Materialize the active media bytes without retaining even a fingerprint.
// Pixel row padding and compressed bytes are not treated as decoded output.
void touch(const void *base, size_t n) {
    const auto *p = static_cast<const volatile unsigned char *>(base);
    for (size_t i = 0; i < n; ++i) (void)p[i];
}

Detail visitPlanes(CVPixelBufferRef image, const Plan &p, Bridge &gate) {
    const auto capacity = CVPixelBufferGetDataSize(image);
    if (!capacity || capacity > maxSurface) return Detail::VideoCapacity;
    size_t used = 0;
    uintptr_t first = 0, previousEnd = 0;
    const auto pollRows = chunkSize / p.width; // width is preflight-bounded, nonzero
    for (size_t plane = 0; plane != 2; ++plane) {
        const auto *base = static_cast<const unsigned char *>(CVPixelBufferGetBaseAddressOfPlane(image, plane));
        const auto stride = CVPixelBufferGetBytesPerRowOfPlane(image, plane);
        const auto rows = CVPixelBufferGetHeightOfPlane(image, plane);
        const auto address = reinterpret_cast<uintptr_t>(base);
        const auto divisor = plane ? 2u : 1u;
        if (!base || CVPixelBufferGetWidthOfPlane(image, plane) != p.width / divisor ||
            rows != p.height / divisor || stride < p.width || stride > maxStride)
            return Detail::VideoPlaneLayout;
        if (rows > (capacity - used) / stride) return Detail::VideoCapacity;
        if (!plane) first = address;
        const auto bytes = rows * stride;
        if (address < previousEnd || address < first || address > UINTPTR_MAX - bytes)
            return Detail::VideoPlaneLayout;
        if (address - first > capacity - bytes) return Detail::VideoCapacity;
        previousEnd = address + bytes;
        used += bytes;
        for (size_t y = 0; y < rows; ++y) {
            if (!(y % pollRows) && !gate.open()) return Detail::BridgeClosed;
            touch(base + y * stride, p.width);
        }
    }
    return Detail::NoDetail;
}

Detail videoBuffer(CMSampleBufferRef s, const Plan &p, Bridge &gate) {
    if (!ready(s) || CMSampleBufferGetNumSamples(s) != 1) return Detail::VideoDataReady;
    auto attachments = CMSampleBufferGetSampleAttachmentsArray(s, false);
    if (attachments) {
        if (CFArrayGetCount(attachments) != 1) return Detail::VideoAttachments;
        const auto row = CFArrayGetValueAtIndex(attachments, 0);
        if (!row || CFGetTypeID(row) != CFDictionaryGetTypeID()) return Detail::VideoAttachments;
        const auto dict = static_cast<CFDictionaryRef>(row);
        for (auto key : {kCMSampleAttachmentKey_DoNotDisplay, kCMSampleAttachmentKey_DisplayImmediately}) {
            const auto value = CFDictionaryGetValue(dict, key);
            if (value && value != kCFBooleanFalse) return Detail::VideoAttachments;
        }
    }
    const auto format = CMSampleBufferGetFormatDescription(s);
    const auto image = CMSampleBufferGetImageBuffer(s);
    constexpr auto nv12 = kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange;
    if (!format || CMFormatDescriptionGetMediaType(format) != kCMMediaType_Video ||
        CMFormatDescriptionGetMediaSubType(format) != nv12 ||
        !image || CFGetTypeID(image) != CVPixelBufferGetTypeID() ||
        CVPixelBufferGetPixelFormatType(image) != nv12)
        return Detail::VideoPixelFormat;
    if (CVPixelBufferGetPlaneCount(image) != 2) return Detail::VideoPlaneLayout;
    const auto dimensions = CMVideoFormatDescriptionGetDimensions(format);
    if (CVPixelBufferGetWidth(image) != p.width || CVPixelBufferGetHeight(image) != p.height ||
        dimensions.width != int(p.width) || dimensions.height != int(p.height))
        return Detail::VideoDimensions;
    if (!gate.open()) return Detail::BridgeClosed;
    if (CVPixelBufferLockBaseAddress(image, kCVPixelBufferLock_ReadOnly) != kCVReturnSuccess)
        return Detail::VideoPixelLock;
    Detail why = Detail::NoDetail;
    @try { why = visitPlanes(image, p, gate); }
    @finally {
        if (CVPixelBufferUnlockBaseAddress(image, kCVPixelBufferLock_ReadOnly) != kCVReturnSuccess)
            why = Detail::VideoPixelUnlock;
    }
    return why;
}

struct VideoClock {
    qint64 previousRaw = 0, previousOutput = 0;
    quint32 pending = 0;

    bool closeInterval(qint64 raw, qint64 output) const {
        return raw - previousRaw == pending && output - previousOutput == pending;
    }
    Detail consume(CMSampleBufferRef s, const Plan &p, Result &r) {
        if (r.videoFrames >= p.display.size()) return Detail::VideoCount;
        const auto &span = p.display[r.videoFrames];
        qint64 raw = 0, output = 0;
        bool rawAbsent = false, outputAbsent = false;
        if (!ticks(CMSampleBufferGetPresentationTimeStamp(s), p.videoScale, raw) ||
            !ticks(CMSampleBufferGetOutputPresentationTimeStamp(s), p.videoScale, output) ||
            raw != span.start || output != span.start)
            return Detail::VideoPts;
        if (r.videoFrames && !closeInterval(raw, output)) return Detail::VideoAdjacentPts;
        if (!duration(CMSampleBufferGetDuration(s), span, p.videoScale, rawAbsent) ||
            !duration(CMSampleBufferGetOutputDuration(s), span, p.videoScale, outputAbsent))
            return Detail::VideoDuration;

        // A missing duration is not credited as native. Every interval stays
        // pending until BOTH next PTS (or the AVF track end) close it exactly.
        previousRaw = raw;
        previousOutput = output;
        pending = span.duration;
        ++r.videoFrames;
        if (rawAbsent) ++r.missingRawVideoDurations;
        else ++r.rawVideoDurations;
        if (outputAbsent) ++r.missingOutputVideoDurations;
        else ++r.outputVideoDurations;
        if (rawAbsent || outputAbsent) ++r.tableCorroboratedFrames;
        return Detail::NoDetail;
    }
};

std::optional<Result> audioBuffer(CMSampleBufferRef s, const Plan &p, Result &r, Bridge &gate) {
    const auto count = CMSampleBufferGetNumSamples(s);
    if (r.audioRows >= maxPcmRows || count <= 0 || count > maxPcmRowFrames)
        return Result{Status::Limit, Detail::PcmRows};
    if (!ready(s)) return Result{Status::AudioClock, Detail::PcmDataReady};
    if (r.audioSampleFrames > p.audioFrames || quint64(count) > p.audioFrames - r.audioSampleFrames)
        return Result{Status::AudioClock, Detail::PcmCount};
    if (!exactly(CMSampleBufferGetPresentationTimeStamp(s), r.audioSampleFrames, p.rate) ||
        !exactly(CMSampleBufferGetOutputPresentationTimeStamp(s), r.audioSampleFrames, p.rate))
        return Result{Status::AudioClock, Detail::PcmPts};
    if (!exactly(CMSampleBufferGetDuration(s), count, p.rate) ||
        !exactly(CMSampleBufferGetOutputDuration(s), count, p.rate))
        return Result{Status::AudioClock, Detail::PcmDuration};
    // Only the single regular timing entry for a constant-rate PCM run.
    CMSampleTimingInfo timing{};
    CMItemCount entries = 0;
    if (CMSampleBufferGetSampleTimingInfoArray(s, 1, &timing, &entries) != 0 || entries != 1 ||
        !exactly(timing.presentationTimeStamp, r.audioSampleFrames, p.rate) ||
        !exactly(timing.duration, 1, p.rate))
        return Result{Status::AudioClock, Detail::PcmTiming};
    const auto f = CMSampleBufferGetFormatDescription(s);
    if (!f || CMFormatDescriptionGetMediaType(f) != kCMMediaType_Audio)
        return Result{Status::AudioBuffer, Detail::PcmFormat};
    const auto d = CMAudioFormatDescriptionGetStreamBasicDescription(f);
    const auto stride = p.channels * 2;
    const auto required = size_t(count) * stride;
    const auto block = CMSampleBufferGetDataBuffer(s);
    constexpr auto flags = kAudioFormatFlagIsSignedInteger | kAudioFormatFlagIsPacked;
    if (!d || d->mFormatID != kAudioFormatLinearPCM || d->mSampleRate != p.rate ||
        d->mChannelsPerFrame != p.channels || d->mBitsPerChannel != 16 ||
        d->mFramesPerPacket != 1 || d->mBytesPerPacket != stride || d->mBytesPerFrame != stride)
        return Result{Status::AudioBuffer, Detail::PcmFormat};
    if (d->mFormatFlags != flags) return Result{Status::AudioBuffer, Detail::PcmFlags};
    if (!block || CMBlockBufferGetDataLength(block) != required)
        return Result{Status::AudioBuffer, Detail::PcmDataLength};
    if (CMSampleBufferGetTotalSampleSize(s) != required)
        return Result{Status::AudioBuffer, Detail::PcmTotalSampleSize};

    size_t segments = 0;
    for (size_t at = 0; at < required;) {
        size_t available = 0, total = 0;
        char *data = nullptr;
        if (++segments > 256 || !gate.open() ||
            CMBlockBufferGetDataPointer(block, at, &available, &total, &data) != kCMBlockBufferNoErr ||
            total != required || !data || !available || available > required - at)
            return Result{Status::AudioBuffer, Detail::PcmDataSegment};
        for (size_t scanned = 0; scanned < available;) {
            if (!gate.open()) return Result{Status::AudioBuffer, Detail::BridgeClosed};
            const auto n = std::min(chunkSize, available - scanned);
            touch(data + scanned, n);
            scanned += n;
        }
        at += available;
    }
    ++r.audioRows;
    r.audioSampleFrames += quint32(count);
    r.audioChannels = d->mChannelsPerFrame;
    r.audioSampleRate = quint32(d->mSampleRate);
    return std::nullopt;
}

struct Sample {
    CMSampleBufferRef value;
    ~Sample() { if (value) CFRelease(value); }
};

// These synchronous SDK calls run on one private queue, never on the caller
// or the resource delegate queue. They cannot be forcibly interrupted in
// process; the owner times out, closes the bridge, and withholds any result.
Result decode(AVURLAsset *asset, AVAssetReader *__strong &reader, const Plan &p, Bridge &gate) {
    if (!gate.checkpoint()) return {Status::Cancelled};
    NSArray<AVAssetTrack *> *tracks = asset.tracks;
    if (!gate.checkpoint()) return {Status::Cancelled};
    if (tracks.count != 2) return {Status::AssetShape, Detail::AssetTracks};
    if (asset.referenceRestrictions != AVAssetReferenceRestrictionForbidAll ||
        asset.hasProtectedContent || !asset.providesPreciseDurationAndTiming)
        return {Status::AssetShape, Detail::AssetPolicy};
    if (!gate.checkpoint()) return {Status::Cancelled};
    const auto assetDuration = asset.duration;
    if (!exactly(assetDuration, p.videoEnd, p.videoScale) ||
        !exactly(assetDuration, p.audioFrames, p.rate))
        return {Status::AssetShape, Detail::AssetDuration};

    AVAssetTrack *video = nil, *audio = nil;
    for (AVAssetTrack *track in tracks) {
        if (!gate.checkpoint() || ![track isEnabled]) return {Status::AssetShape, Detail::TrackIdentity};
        if (track.trackID == static_cast<CMPersistentTrackID>(p.videoId) && [track.mediaType isEqualToString:AVMediaTypeVideo])
            video = track;
        else if (track.trackID == static_cast<CMPersistentTrackID>(p.audioId) && [track.mediaType isEqualToString:AVMediaTypeAudio])
            audio = track;
        else return {Status::AssetShape, Detail::TrackIdentity};
    }
    if (!video || !audio) return {Status::AssetShape, Detail::TrackIdentity};
    if (!gate.checkpoint()) return {Status::Cancelled};
    if (!CGAffineTransformIsIdentity(video.preferredTransform))
        return {Status::AssetShape, Detail::TrackTransform};
    if (video.naturalTimeScale != CMTimeScale(p.videoScale))
        return {Status::AssetShape, Detail::VideoNaturalTimeScale};
    if (audio.naturalTimeScale != CMTimeScale(p.rate))
        return {Status::AssetShape, Detail::AudioNaturalTimeScale};
    qint64 videoEnd = 0, audioEnd = 0;
    if (!gate.checkpoint() || !trackEndsAt(video.timeRange, p.videoScale, p.videoEnd, videoEnd))
        return {Status::VideoClock, Detail::VideoTimeRange};
    if (!gate.checkpoint() || !trackEndsAt(audio.timeRange, p.rate, p.audioFrames, audioEnd))
        return {Status::AudioClock, Detail::AudioTimeRange};

    if (!gate.checkpoint()) return {Status::Cancelled};
    NSArray *vFormats __attribute__((objc_precise_lifetime)) = video.formatDescriptions;
    NSArray *aFormats __attribute__((objc_precise_lifetime)) = audio.formatDescriptions;
    if (!gate.checkpoint()) return {Status::Cancelled};
    if (vFormats.count != 1) return {Status::AssetShape, Detail::CompressedVideoShape};
    if (aFormats.count != 1) return {Status::AssetShape, Detail::CompressedAudioShape};
    auto vf = (__bridge CMFormatDescriptionRef)vFormats.firstObject;
    auto af = (__bridge CMFormatDescriptionRef)aFormats.firstObject;
    if (!vf || CMFormatDescriptionGetMediaType(vf) != kCMMediaType_Video ||
        CMFormatDescriptionGetMediaSubType(vf) != kCMVideoCodecType_H264)
        return {Status::AssetShape, Detail::CompressedVideoShape};
    if (!af || CMFormatDescriptionGetMediaType(af) != kCMMediaType_Audio ||
        CMFormatDescriptionGetMediaSubType(af) != kAudioFormatMPEG4AAC)
        return {Status::AssetShape, Detail::CompressedAudioShape};
    const auto dims = CMVideoFormatDescriptionGetDimensions(vf);
    if (dims.width != int(p.width) || dims.height != int(p.height))
        return {Status::AssetShape, Detail::CompressedVideoShape};
    const auto source = CMAudioFormatDescriptionGetStreamBasicDescription(af);
    if (!source || source->mFormatID != kAudioFormatMPEG4AAC || source->mSampleRate != p.rate ||
        source->mChannelsPerFrame != p.channels || source->mFramesPerPacket != aacFrame)
        return {Status::AssetShape, Detail::CompressedAudioShape};

    if (!gate.checkpoint()) return {Status::Cancelled};
    reader = [[AVAssetReader alloc] initWithAsset:asset error:nullptr];
    if (!reader || !gate.checkpoint()) return {Status::NativeFailure, Detail::ReaderSetup};
    auto frames = [[AVAssetReaderTrackOutput alloc] initWithTrack:video outputSettings:@{
        (__bridge NSString *)kCVPixelBufferPixelFormatTypeKey : @(kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange)
    }];
    // Deliberately no scaling, channel/rate overrides, custom timeRange,
    // mix, video composition or fallback conversion.
    auto pcm = [[AVAssetReaderTrackOutput alloc] initWithTrack:audio outputSettings:@{
        AVFormatIDKey : @(kAudioFormatLinearPCM), AVLinearPCMBitDepthKey : @16,
        AVLinearPCMIsFloatKey : @NO, AVLinearPCMIsBigEndianKey : @NO, AVLinearPCMIsNonInterleaved : @NO
    }];
    frames.alwaysCopiesSampleData = NO;
    pcm.alwaysCopiesSampleData = NO;
    if (!frames || !pcm || !gate.checkpoint() || ![reader canAddOutput:frames])
        return {Status::NativeFailure, Detail::ReaderSetup};
    [reader addOutput:frames];
    if (!gate.checkpoint() || ![reader canAddOutput:pcm])
        return {Status::NativeFailure, Detail::ReaderSetup};
    [reader addOutput:pcm];
    if (!gate.checkpoint() || ![reader startReading] || !gate.checkpoint())
        return {Status::NativeFailure, Detail::ReaderStart};

    Result r;
    VideoClock clock;
    bool videoEof = false, audioEof = false;
    while (!videoEof || !audioEof) {
        @autoreleasepool {
            if (!videoEof) {
                if (!gate.checkpoint()) return {Status::Cancelled};
                Sample frame{[frames copyNextSampleBuffer]};
                if (!gate.checkpoint()) return {Status::Cancelled};
                videoEof = !frame.value;
                if (!videoEof) {
                    if (r.videoFrames >= p.display.size()) return {Status::VideoClock, Detail::VideoCount};
                    const auto buffer = videoBuffer(frame.value, p, gate);
                    if (buffer != Detail::NoDetail) return {Status::VideoBuffer, buffer};
                    if (!gate.open()) return {Status::VideoBuffer, Detail::BridgeClosed};
                    const auto timing = clock.consume(frame.value, p, r);
                    if (timing != Detail::NoDetail) return {Status::VideoClock, timing};
                }
            }
            if (!audioEof) {
                if (!gate.checkpoint()) return {Status::Cancelled};
                Sample sample{[pcm copyNextSampleBuffer]};
                if (!gate.checkpoint()) return {Status::Cancelled};
                audioEof = !sample.value;
                if (!audioEof) {
                    const auto why = audioBuffer(sample.value, p, r, gate);
                    if (why) return *why;
                }
            }
        }
    }
    if (!gate.checkpoint() || reader.status != AVAssetReaderStatusCompleted)
        return {Status::Incomplete, Detail::ReaderEnd};
    if (r.videoFrames != p.display.size()) return {Status::Incomplete, Detail::VideoCount};
    if (r.audioSampleFrames != audioEnd) return {Status::Incomplete, Detail::PcmCount};
    if (!clock.closeInterval(videoEnd, videoEnd)) return {Status::VideoClock, Detail::VideoTail};
    if (!gate.checkpoint()) return {Status::Cancelled};
    r.status = r.tableCorroboratedFrames ? Status::ObservedTableCorroborated
                                         : Status::ObservedNativeDurations;
    return r;
}

Result run(const std::shared_ptr<Bridge> &gate, const Plan &plan) {
    auto loading = dispatch_queue_create("antcut.saved.range", DISPATCH_QUEUE_SERIAL);
    if (!loading || !gate->checkpoint()) return {Status::NativeFailure};
    AVURLAsset *asset = nil;
    AVAssetReader *reader = nil;
    ACSavedOutputReadDelegate *loader = nil;
    Result r{Status::NativeFailure};
    bool cleaned = true;
    @try {
        // A fresh, process-local, non-resolving identity. No caller-supplied
        // scheme, authority, path, aliases, headers, cache key or credentials.
        NSString *token = NSUUID.UUID.UUIDString;
        NSString *key = [NSString stringWithFormat:@"antcut-ram://snapshot/%@.mp4", token];
        NSURL *url = token.length ? [NSURL URLWithString:key] : nil;
        loader = [[ACSavedOutputReadDelegate alloc] initWithGate:gate url:url plan:plan];
        if (url && loader && gate->checkpoint()) {
            asset = [AVURLAsset URLAssetWithURL:url options:@{
                AVURLAssetReferenceRestrictionsKey : @(AVAssetReferenceRestrictionForbidAll),
                AVURLAssetShouldSupportAliasDataReferencesKey : @NO,
                AVURLAssetOverrideMIMETypeKey : @"video/mp4",
                AVURLAssetPreferPreciseDurationAndTimingKey : @YES
            }];
            if (asset && asset.resourceLoader && gate->checkpoint()) {
                [asset.resourceLoader setDelegate:loader queue:loading];
                r = decode(asset, reader, plan, *gate);
            }
        }
        if (r.observed()) {
            // Drain outstanding post-response checks before sealing. This
            // queue never waits on the decode queue; the owner serves both.
            __block BOOL covered = NO;
            dispatch_sync(loading, ^{
                @try { covered = [loader covered]; }
                @catch (NSException *exception) { (void)exception; covered = NO; }
            });
            if (!covered || !gate->checkpoint()) r = {Status::RangeRejected, Detail::RequestCoverage};
        }
    } @catch (NSException *exception) {
        (void)exception;
        r = {Status::NativeFailure};
    } @finally {
        // No more grants. On timeout/Stop, the owner has already done this.
        // Keep independent cleanup attempts: a failure in one cannot skip
        // cancellation or the final queue barrier.
        gate->seal();
        @try { [asset.resourceLoader setDelegate:nil queue:nil]; }
        @catch (NSException *exception) { (void)exception; cleaned = false; }
        @try { if (reader && reader.status == AVAssetReaderStatusReading) [reader cancelReading]; }
        @catch (NSException *exception) { (void)exception; cleaned = false; }
        @try { [asset cancelLoading]; }
        @catch (NSException *exception) { (void)exception; cleaned = false; }
        reader = nil;
        asset = nil;
        // This drains callbacks already queued before the barrier. It does
        // not assert AVF can never call this delegate again. Any later call
        // sees the permanently closed bridge; it cannot own bytes or Live.
        dispatch_sync(loading, ^{});
        loader = nil;
    }
    return cleaned ? r : Result{Status::CleanupFailed, Detail::Cleanup};
}

Result inspectWorker(QByteArrayView bytes, const Live &live, const Submission &permit) {
    if ([NSThread isMainThread]) return {Status::Unavailable};
    const auto deadline = Clock::now() + wallBudget;
    if (!permit || !permit->admit()) return {Status::Cancelled};
    auto gate = std::make_shared<Bridge>(deadline, permit);
    if (!gate->claim()) return {Status::Busy};
    if (!authorized(live)) return {Status::Cancelled};
    if (!bytes.data() || bytes.size() < 24 || size_t(bytes.size()) > maxBytes) return {Status::Limit};
    Plan candidate;
    {
        if (!permit->admit()) return {Status::Cancelled};
        const auto admitted = SavedOutputAdmission::inspect(bytes, permit->parserStop());
        if (!authorized(live)) return {Status::Cancelled};
        if (!admitted.eligibleForDecode()) return {Status::AdmissionRejected};
        const auto why = planFor(admitted, size_t(bytes.size()), candidate);
        if (why) return {*why};
    }
    if (!authorized(live)) return {Status::Cancelled};
    if (Clock::now() >= deadline) return {Status::TimedOut};
    const auto plan = std::make_shared<const Plan>(std::move(candidate));
    auto worker = dispatch_queue_create("antcut.saved.decode", DISPATCH_QUEUE_SERIAL);
    if (!worker) return {Status::Unavailable};

    // Only gate and derived plan are captured. On any exit (including an
    // exception on this worker) detach pending data and permanently seal.
    struct Retire {
        Bridge &bridge;
        ~Retire() { bridge.seal(); }
    } retire{*gate};
    dispatch_async(worker, ^{
        Result observation{Status::NativeFailure};
        try {
            @try { @autoreleasepool { observation = run(gate, *plan); } }
            @catch (NSException *exception) { (void)exception; observation = {Status::NativeFailure}; }
        } catch (...) { observation = {Status::NativeFailure}; }
        gate->finish(observation);
    });
    return gate->serve(bytes, live);
}
} // namespace

namespace SavedOutputDecodeMac {
Result inspect(QByteArrayView snapshot, const ManualSavedOutputMac::Live &live,
               const ManualSavedOutputMac::Submission &permit) noexcept {
    try {
        @try { @autoreleasepool { return inspectWorker(snapshot, live, permit); } }
        @catch (NSException *exception) { (void)exception; }
    } catch (...) {}
    return {Status::NativeFailure};
}
} // namespace SavedOutputDecodeMac
#endif
