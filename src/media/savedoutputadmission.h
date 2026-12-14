#pragma once

#include <QByteArrayView>
#include <QtEndian>
#include <algorithm>
#include <atomic>
#include <cstddef>
#include <initializer_list>
#include <vector>

// Gate for a broker-owned, immutable saved-output snapshot. No paths, I/O,
// parsing of compressed sample payloads, process launch, or receipt authority.
// Passing establishes a narrow table/byte geometry only. The broker must keep
// custody and cancellation live, use its pinned offline tools on the same
// bytes, and independently reconcile actual packet/frame/PCM observations.
namespace SavedOutputAdmission {
enum class Status {
    Admitted, Cancelled, InputLimit, InvalidBox, UnsupportedBox, UnsupportedBrand,
    TrackLayout, DataReference, SampleDescription, SampleTable, Clock, MediaCoverage
};

struct Sample {
    quint64 offset = 0;
    quint32 bytes = 0;
    qint64 dts = 0, pts = 0;
    quint32 duration = 0; // all three clocks in this track's timescale
    bool sync = false; // video: stss in decode order; validated again from decoded frames
};
struct Edit {
    bool explicitList = false;
    quint64 durationMovieTicks = 0;
    qint64 mediaStartTicks = 0; // exact rate 1; never rounded to frame, ms, or zero
};
struct Track {
    quint32 id = 0, timescale = 0;
    quint64 mediaDurationTicks = 0; // stts decode duration, NOT presentation end
    qint64 presentationFirst = 0, presentationEnd = 0;
    quint32 width = 0, height = 0, sampleRate = 0, channels = 0;
    quint32 sampleEntryChannels = 0, headerFlags = 0;
    quint8 decoderConfigStreamFlags = 0;
    bool hasAudioRollGroup = false;
    int audioRollDistance = 0; // descriptive only, no assertion about trim/priming
    Edit edit;
    std::vector<Sample> samples; // decode order; physical offsets strictly increasing
};
struct Result {
    Status status = Status::InputLimit;
    quint32 movieTimescale = 0;
    quint64 movieDurationTicks = 0;
    quint64 mediaBegin = 0, mediaEnd = 0; // exact mdat payload, half-open
    Track video, audio; // track IDs, not inferred FFmpeg stream indices
    bool eligibleForDecode() const noexcept { return status == Status::Admitted; }
};

namespace Detail {
using Tag = quint32;
inline constexpr Tag tag(const char (&s)[5]) noexcept {
    return (Tag(s[0]) << 24) | (Tag(s[1]) << 16) | (Tag(s[2]) << 8) | Tag(s[3]);
}
inline constexpr qsizetype maxBytes = 64 * 1024 * 1024, maxMoov = 512 * 1024;
inline constexpr qsizetype maxPadding = 64 * 1024;
inline constexpr unsigned maxBoxes = 128, maxDepth = 8;
inline constexpr quint32 maxSamples = 4096, maxScale = 1000000, maxSeconds = 30;
inline constexpr quint32 maxVideoSample = 8 * 1024 * 1024, maxAudioSample = 64 * 1024;
struct Box {
    Tag type = 0;
    qsizetype payload = 0, end = 0;
    unsigned depth = 0;
    qsizetype size() const noexcept { return end - payload; }
};
using Boxes = std::vector<Box>;

class Gate {
    const QByteArrayView bytes_;
    const std::atomic_bool *const stop_;
    unsigned boxes_ = 0;
    bool mp42Layout_ = false; // format compatibility only; a brand is NOT an identity proof
    Status failure_ = Status::InvalidBox;

    bool fail(Status why) noexcept { failure_ = why; return false; }
    bool live() noexcept {
        return !stop_ || !stop_->load(std::memory_order_acquire) || fail(Status::Cancelled);
    }
    quint8 u8(qsizetype p) const noexcept { return static_cast<quint8>(bytes_[p]); }
    quint16 u16(qsizetype p) const noexcept { return qFromBigEndian<quint16>(bytes_.data() + p); }
    quint32 u32(qsizetype p) const noexcept { return qFromBigEndian<quint32>(bytes_.data() + p); }
    quint64 u64(qsizetype p) const noexcept { return qFromBigEndian<quint64>(bytes_.data() + p); }
    static qint64 signed32(quint32 x) noexcept {
        return x <= 0x7fffffffu ? qint64(x) : qint64(x) - (qint64(1) << 32);
    }
    bool zeros(qsizetype p, qsizetype n) const noexcept {
        for (qsizetype i = 0; i < n; ++i) if (u8(p + i) != 0) return false;
        return true;
    }
    bool box(qsizetype &next, qsizetype end, unsigned depth, Box &out) {
        if (!live()) return false;
        if (next < 0 || end > bytes_.size() || next > end || end - next < 8 ||
            depth > maxDepth || ++boxes_ > maxBoxes) return fail(Status::InvalidBox);
        const auto type = u32(next + 4);
        quint64 count = u32(next);
        qsizetype head = 8;
        if (count == 1) {
            head = 16;
            if (end - next < head) return fail(Status::InvalidBox);
            count = u64(next + 8);
        }
        // size 0 (implicit extent), uuid, and opaque containers are not admitted.
        if (count < quint64(head) || count > quint64(end - next)) return fail(Status::InvalidBox);
        if (type == tag("uuid")) return fail(Status::UnsupportedBox);
        out = {type, next + head, next + qsizetype(count), depth};
        next = out.end;
        return true;
    }
    static const Box *find(const Boxes &list, Tag what) noexcept {
        for (const auto &child : list) if (child.type == what) return &child;
        return nullptr;
    }
    bool children(const Box &parent, qsizetype skip, std::initializer_list<Tag> allowed,
                  Boxes &out, Tag repeat = 0) {
        if (skip > parent.size()) return fail(Status::InvalidBox);
        auto next = parent.payload + skip;
        while (next < parent.end) {
            Box child;
            if (!box(next, parent.end, parent.depth + 1, child)) return false;
            if (std::find(allowed.begin(), allowed.end(), child.type) == allowed.end())
                return fail(Status::UnsupportedBox);
            if (child.type != repeat && find(out, child.type)) return fail(Status::InvalidBox);
            out.push_back(child);
        }
        return true;
    }
    bool version(const Box &b, bool canBeV1, bool &v1) const noexcept {
        if (b.size() < 4) return false;
        const auto value = u32(b.payload);
        v1 = value == 0x01000000u;
        return value == 0 || (canBeV1 && v1);
    }
    bool table(const Box &b, quint32 &entries, qsizetype stride, bool allowV1 = false) const noexcept {
        bool v1 = false;
        if (b.size() < 8 || !version(b, allowV1, v1)) return false;
        entries = u32(b.payload + 4);
        return entries > 0 && entries <= maxSamples && b.size() == 8 + qsizetype(entries) * stride;
    }
    bool matrix(qsizetype p) const noexcept {
        // ISO/BMFF unity, signed 16.16 with 2.30 homogeneous component.
        return u32(p) == 0x10000 && zeros(p + 4, 12) &&
               u32(p + 16) == 0x10000 && zeros(p + 20, 12) && u32(p + 32) == 0x40000000;
    }
    static bool brand(Tag t) noexcept {
        return t == tag("isom") || t == tag("iso2") || t == tag("iso4") || t == tag("iso5") ||
               t == tag("iso6") || t == tag("mp41") || t == tag("mp42") || t == tag("avc1") ||
               t == tag("M4V ") || t == tag("qt  ");
    }
    bool fileType(const Box &b) {
        if (b.type != tag("ftyp") || b.size() < 12 || b.size() > 72 || b.size() % 4)
            return fail(Status::UnsupportedBrand);
        if (!brand(u32(b.payload))) return fail(Status::UnsupportedBrand);
        // Core Media's mp42 v1 layout includes a different version-0 mp4a
        // channel field and a small set of non-semantic flags. Only recognise
        // this specific layout; keep the original descriptor and bit fields
        // for reconciliation, never relax dref, URL, table or channel limits.
        const auto p0 = b.payload;
        mp42Layout_ = b.size() == 20 && u32(p0) == tag("mp42") && u32(p0 + 4) == 1 &&
            u32(p0 + 8) == tag("isom") && u32(p0 + 12) == tag("mp41") && u32(p0 + 16) == tag("mp42");
        for (qsizetype p = b.payload + 8; p < b.end; p += 4)
            if (!brand(u32(p))) return fail(Status::UnsupportedBrand);
        return true;
    }
    bool clocks(const Box &b, bool movie, quint32 &scale, quint64 &length) {
        bool v1 = false;
        if (!version(b, true, v1) || b.size() != (movie ? (v1 ? 112 : 100) : (v1 ? 36 : 24)))
            return fail(Status::Clock);
        const auto p = b.payload;
        scale = u32(p + (v1 ? 20 : 12));
        length = v1 ? u64(p + 24) : u32(p + 16);
        if (!scale || scale > maxScale || !length ||
            length > quint64(movie ? maxSeconds : maxSeconds + 2) * scale) return fail(Status::Clock);
        if (movie) {
            const auto rate = p + (v1 ? 32 : 20);
            if (u32(rate) != 0x10000 || u16(rate + 4) != 0x0100 ||
                !zeros(rate + 6, 10) || !matrix(rate + 16)) return fail(Status::Clock);
        }
        return true;
    }
    bool trackHeader(const Box &b, quint64 movieLength, Track &track, quint32 &fixedW, quint32 &fixedH) {
        if (b.size() != 84 && b.size() != 96) return fail(Status::TrackLayout);
        const auto p = b.payload;
        const auto full = u32(p), flags = full & 0xffffffu;
        const auto v = full >> 24;
        // Actual native Mac exports can set just track_enabled. Keep the
        // enabled bit mandatory; still require both exact decoded streams.
        track.headerFlags = flags;
        if (v > 1 || b.size() != (v ? 96 : 84) || (flags & ~7u) ||
            ((flags & 3u) != 3u && !(mp42Layout_ && !v && flags == 1u)))
            return fail(Status::TrackLayout);
        const auto idPos = p + (v ? 20 : 12), durPos = idPos + 8, mat = p + (v ? 52 : 40);
        track.id = u32(idPos);
        track.edit.durationMovieTicks = v ? u64(durPos) : u32(durPos);
        fixedW = u32(mat + 36);
        fixedH = u32(mat + 40);
        if (!track.id || track.id > 0x7fffffffu || !track.edit.durationMovieTicks ||
            track.edit.durationMovieTicks > movieLength || !matrix(mat)) return fail(Status::TrackLayout);
        return true;
    }
    bool editorial(const Box &outer, Edit &edit) {
        Boxes list;
        if (!children(outer, 0, {tag("elst")}, list)) return false;
        if (list.size() != 1) return fail(Status::Clock);
        const auto &b = list[0];
        bool v1 = false;
        if (!version(b, true, v1) || b.size() != (v1 ? 28 : 20) || u32(b.payload + 4) != 1)
            return fail(Status::Clock);
        const auto p = b.payload + 8;
        const quint64 duration = v1 ? u64(p) : u32(p);
        const quint64 start = v1 ? u64(p + 8) : u32(p + 4);
        // Negative media_time (including -1 empty edits), rate/dwell and
        // unsupported multiple edits never become a different clock.
        if (duration != edit.durationMovieTicks || start > quint64(maxSeconds + 2) * maxScale ||
            u32(p + (v1 ? 16 : 8)) != 0x00010000u) return fail(Status::Clock);
        edit.explicitList = true;
        edit.mediaStartTicks = qint64(start);
        return true;
    }
    bool dataRef(const Box &outer) {
        Boxes list;
        if (!children(outer, 0, {tag("dref")}, list)) return false;
        if (list.size() != 1) return fail(Status::DataReference);
        const auto &b = list[0];
        if (b.size() < 8 || u32(b.payload) || u32(b.payload + 4) != 1)
            return fail(Status::DataReference);
        auto next = b.payload + 8;
        Box url;
        if (!box(next, b.end, b.depth + 1, url)) return false;
        // A single self-contained url entry with no location bytes. Not
        // alis, urn, remote path, or a self-contained flag with extra data.
        return (next == b.end && url.type == tag("url ") && url.size() == 4 &&
                u32(url.payload) == 1) || fail(Status::DataReference);
    }

    bool avcConfig(const Box &b) {
        if (b.size() < 7 || b.size() > 16384) return false;
        auto p = b.payload;
        const auto profile = u8(p + 1), lengths = u8(p + 4), sps = u8(p + 5);
        if (u8(p) != 1 || (lengths & 0xfcu) != 0xfcu || (lengths & 3u) == 2u ||
            (sps & 0xe0u) != 0xe0u) return false;
        p += 6;
        const auto list = [&](unsigned count, unsigned type) {
            for (unsigned i = 0; i < count; ++i) {
                if (b.end - p < 2) return false;
                const auto n = u16(p);
                p += 2;
                if (!n || n > b.end - p || (u8(p) & 0x9fu) != type) return false;
                p += n;
            }
            return true;
        };
        const unsigned spsCount = sps & 31u;
        if (!spsCount || spsCount > 8 || !list(spsCount, 7) || p == b.end) return false;
        const auto pps = u8(p++);
        if (!pps || pps > 16 || !list(pps, 8)) return false;
        if (p == b.end) return true;
        // Optional avcC High-profile extension. Treat config NAL bodies as
        // opaque; the decoder still has to validate them and every sample.
        if ((profile != 100 && profile != 110 && profile != 122 && profile != 144) ||
            b.end - p < 4 || (u8(p) & 0xfcu) != 0xfcu || (u8(p + 1) & 0xf8u) != 0xf8u ||
            (u8(p + 2) & 0xf8u) != 0xf8u) return false;
        p += 3;
        const auto extra = u8(p++);
        return extra <= 4 && list(extra, 13) && p == b.end;
    }
    bool descriptor(qsizetype &p, qsizetype end, quint8 expected, qsizetype &start, qsizetype &last) const noexcept {
        if (p >= end || u8(p++) != expected) return false;
        quint32 len = 0;
        for (int byte = 0; byte < 4 && p < end; ++byte) {
            const auto x = u8(p++);
            len = (len << 7) | (x & 0x7fu);
            if (!(x & 0x80u)) {
                if (quint64(len) > quint64(end - p)) return false;
                start = p;
                last = p += len;
                return true;
            }
        }
        return false;
    }
    bool aacConfig(const Box &b, Track &track) {
        if (b.size() < 8 || b.size() > 256 || u32(b.payload)) return false;
        auto p = b.payload + 4;
        qsizetype es = 0, esEnd = 0, dc = 0, dcEnd = 0, asc = 0, ascEnd = 0, sl = 0, slEnd = 0;
        if (!descriptor(p, b.end, 0x03, es, esEnd) || esEnd != b.end || esEnd - es < 3 ||
            (u8(es + 2) & 0xe0u)) return false; // no ES dependency, URL or OCR redirect
        p = es + 3;
        if (!descriptor(p, esEnd, 0x04, dc, dcEnd) || dcEnd - dc < 13 ||
            u8(dc) != 0x40) return false;
        track.decoderConfigStreamFlags = u8(dc + 1);
        // Both recorded forms have streamType=5, upStream=0. The last
        // reserved bit is clear on the scoped Core Media family only.
        if (track.decoderConfigStreamFlags != 0x15 &&
            !(mp42Layout_ && track.headerFlags == 1 && track.decoderConfigStreamFlags == 0x14))
            return false;
        if (!descriptor(p, esEnd, 0x06, sl, slEnd) || p != esEnd || slEnd - sl != 1 || u8(sl) != 2) return false;
        p = dc + 13;
        if (!descriptor(p, dcEnd, 0x05, asc, ascEnd) || p != dcEnd) return false;
        const auto n = ascEnd - asc;
        if (n != 2 && n != 5) return false;
        if (n == 5 && (u16(asc + 2) != 0x56e5u || u8(asc + 4) != 0)) return false;
        // Known optional 0x2b7/AOT5 sync extension with SBR off and zero padding.
        const auto first = u8(asc), second = u8(asc + 1);
        const auto rateIndex = ((first & 7u) << 1) | (second >> 7);
        static constexpr quint32 rates[]{96000,88200,64000,48000,44100,32000,24000,22050,16000,12000,11025,8000,7350};
        if ((first >> 3) != 2 || rateIndex >= sizeof(rates) / sizeof(rates[0]) ||
            rates[rateIndex] != track.sampleRate || (second & 7u)) return false;
        // AAC-LC only, no PCE/core dependency/extension. FFmpeg 9.0.3
        // libavformat/isom.c ff_mp4_read_dec_config_descr obtains the real
        // channel count from ASC. A v0 mp4a sample entry may still advertise
        // two. Preserve both; later require ASC == inventory == PCM ledger.
        track.channels = (second >> 3) & 15u;
        if (track.channels < 1 || track.channels > 2) return false;
        return track.channels == track.sampleEntryChannels ||
            (mp42Layout_ && track.headerFlags == 1 && track.decoderConfigStreamFlags == 0x14 &&
             n == 2 && track.sampleEntryChannels == 2 && track.channels == 1);
    }
    bool visualExtra(const Box &b, const Track &track) const noexcept {
        const auto p = b.payload;
        if (b.type == tag("btrt")) return b.size() == 12;
        if (b.type == tag("pasp")) return b.size() == 8 && u32(p) && u32(p) == u32(p + 4);
        if (b.type == tag("fiel")) return b.size() == 2 && u8(p) == 1 && u8(p + 1) == 0;
        if (b.type == tag("clap")) return b.size() == 32 && u32(p + 4) && u32(p + 12) &&
            u32(p) == quint64(track.width) * u32(p + 4) &&
            u32(p + 8) == quint64(track.height) * u32(p + 12) &&
            !u32(p + 16) && u32(p + 20) && !u32(p + 24) && u32(p + 28);
        // Native output carries this opaque two-byte zero value alongside
        // nclx. Do not derive or override any colour property from it.
        if (b.type == tag("chrm")) return mp42Layout_ && track.headerFlags == 1 &&
            b.size() == 2 && u16(p) == 0;
        if (b.type != tag("colr")) return false;
        return (b.size() == 10 && u32(p) == tag("nclc")) ||
               (b.size() == 11 && u32(p) == tag("nclx") && !(u8(p + 10) & 0x7fu));
    }
    bool sampleDescription(const Box &b, bool video, Track &track) {
        if (b.size() < 8 || u32(b.payload) || u32(b.payload + 4) != 1)
            return fail(Status::SampleDescription);
        auto next = b.payload + 8;
        Box entry;
        if (!box(next, b.end, b.depth + 1, entry)) return false;
        const qsizetype prefix = video ? 78 : 28;
        const auto p = entry.payload;
        if (next != b.end || entry.type != (video ? tag("avc1") : tag("mp4a")) ||
            entry.size() < prefix || !zeros(p, 6)) return fail(Status::SampleDescription);
        if (u16(p + 6) != 1) return fail(Status::DataReference);
        Boxes extras;
        if (video) {
            track.width = u16(p + 24); track.height = u16(p + 26);
            const auto longer = std::max(track.width, track.height), shorter = std::min(track.width, track.height);
            if (!shorter || longer > 1920 || shorter > 1080 || u16(p + 40) != 1 ||
                u8(p + 42) > 31 || u16(p + 76) != 0xffffu) return fail(Status::SampleDescription);
            if (!children(entry, prefix,{tag("avcC"),tag("btrt"),tag("colr"),tag("pasp"),tag("clap"),tag("fiel"),tag("chrm")},extras))
                return false;
            const auto config = find(extras, tag("avcC"));
            const auto colour = find(extras, tag("colr"));
            if (find(extras, tag("chrm")) && (!colour || colour->size() != 11 ||
                u32(colour->payload) != tag("nclx"))) return fail(Status::SampleDescription);
            if (!config || !avcConfig(*config)) return fail(Status::SampleDescription);
            for (const auto &extra : extras)
                if (extra.type != tag("avcC") && !visualExtra(extra, track)) return fail(Status::SampleDescription);
        } else {
            track.sampleEntryChannels = u16(p + 16);
            const auto rate = u32(p + 24);
            track.sampleRate = rate >> 16;
            if (!zeros(p + 8, 8) || !track.sampleEntryChannels || track.sampleEntryChannels > 2 || u16(p + 18) != 16 ||
                !zeros(p + 20, 4) || (rate & 0xffffu) || track.sampleRate < 8000 ||
                track.sampleRate > 48000 || track.timescale != track.sampleRate) return fail(Status::SampleDescription);
            if (!children(entry,prefix,{tag("esds"),tag("btrt")},extras)) return false;
            const auto config = find(extras,tag("esds")), bitrate = find(extras,tag("btrt"));
            if (!config || !aacConfig(*config, track) || (bitrate && bitrate->size() != 12))
                return fail(Status::SampleDescription);
        }
        return true;
    }
    bool sampleSizes(const Box &b, bool video, Track &track) {
        if (b.size() < 12 || u32(b.payload)) return fail(Status::SampleTable);
        const auto fixed = u32(b.payload + 4), count = u32(b.payload + 8);
        const auto maximum = video ? maxVideoSample : maxAudioSample;
        if (!count || count > maxSamples || b.size() != 12 + (fixed ? 0 : qsizetype(count) * 4))
            return fail(Status::SampleTable);
        track.samples.resize(count);
        for (quint32 i = 0; i < count; ++i) {
            if (!(i % 128) && !live()) return false;
            const auto bytes = fixed ? fixed : u32(b.payload + 12 + qsizetype(i) * 4);
            if (!bytes || bytes > maximum) return fail(Status::SampleTable);
            track.samples[i].bytes = bytes;
        }
        return true;
    }
    bool sampleClocks(const Box &dts, const Box *cts, bool video, const Result &r, Track &track) {
        quint32 entries = 0;
        if (!table(dts, entries, 8)) return fail(Status::SampleTable);
        const auto count = track.samples.size();
        std::size_t at = 0;
        qint64 elapsed = 0;
        quint32 videoDelta = 0;
        for (quint32 i = 0; i < entries; ++i) {
            if (!(i % 128) && !live()) return false;
            const auto p = dts.payload + 8 + qsizetype(i) * 8;
            const auto run = u32(p), delta = u32(p + 4);
            if (!run || run > count - at || !delta || delta > track.timescale) return fail(Status::Clock);
            if (video) {
                if (!videoDelta) videoDelta = delta;
                if (delta != videoDelta || quint64(delta) * 60 < track.timescale) return fail(Status::Clock);
            }
            for (quint32 j = 0; j < run; ++j) {
                auto &sample = track.samples[at++];
                sample.dts = sample.pts = elapsed;
                sample.duration = delta;
                elapsed += delta;
                if (quint64(elapsed) > track.mediaDurationTicks) return fail(Status::Clock);
            }
        }
        if (at != count || quint64(elapsed) != track.mediaDurationTicks) return fail(Status::Clock);
        if (cts) {
            if (!video || !table(*cts, entries, 8, true)) return fail(Status::SampleTable);
            const bool sign = u8(cts->payload) == 1;
            at = 0;
            for (quint32 i = 0; i < entries; ++i) {
                if (!(i % 128) && !live()) return false;
                const auto p = cts->payload + 8 + qsizetype(i) * 8;
                const auto run = u32(p), raw = u32(p + 4);
                const auto delta = sign ? signed32(raw) : qint64(raw);
                if (!run || run > count - at || delta < -qint64(track.timescale) || delta > track.timescale)
                    return fail(Status::Clock);
                for (quint32 j = 0; j < run; ++j) track.samples[at++].pts += delta;
            }
            if (at != count) return fail(Status::Clock);
        }
        std::vector<const Sample *> presentation;
        presentation.reserve(count);
        for (const auto &sample : track.samples) presentation.push_back(&sample);
        std::sort(presentation.begin(), presentation.end(), [](auto a, auto b) { return a->pts < b->pts; });
        track.presentationFirst = presentation.front()->pts;
        qint64 cursor = track.presentationFirst;
        for (const auto *sample : presentation) {
            if (sample->pts != cursor) return fail(Status::Clock);
            cursor += sample->duration;
        }
        track.presentationEnd = cursor;
        // Compare the movie edit and media coverage without rounding the
        // track clocks. Bounds above keep every cross-product below 2^63.
        const auto start = track.edit.mediaStartTicks, end = track.presentationEnd;
        const auto editEnd = start * r.movieTimescale + qint64(track.edit.durationMovieTicks) * track.timescale;
        return (start >= track.presentationFirst && editEnd <= end * r.movieTimescale) || fail(Status::Clock);
    }
    bool sampleOffsets(const Box &sc, const Box &co, const Result &r, Track &track) {
        quint32 runs = 0, chunks = 0;
        const qsizetype stride = co.type == tag("co64") ? 8 : 4;
        if (!table(sc,runs,12) || !table(co,chunks,stride) || runs > chunks)
            return fail(Status::SampleTable);
        std::size_t sample = 0;
        quint32 nextRun = 0, lastChunk = 0, perChunk = 0;
        quint64 previousEnd = r.mediaBegin;
        for (quint32 chunk = 1; chunk <= chunks; ++chunk) {
            if (!live()) return false;
            if (nextRun < runs) {
                const auto p = sc.payload + 8 + qsizetype(nextRun) * 12;
                const auto first = u32(p);
                if (!first || first <= lastChunk || first > chunks || (nextRun == 0 && first != 1))
                    return fail(Status::SampleTable);
                if (first == chunk) {
                    perChunk = u32(p + 4);
                    if (!perChunk || u32(p + 8) != 1) return fail(Status::SampleTable);
                    lastChunk = chunk;
                    ++nextRun;
                } else if (first < chunk) return fail(Status::SampleTable);
            }
            const auto p = co.payload + 8 + qsizetype(chunk - 1) * stride;
            auto offset = stride == 8 ? u64(p) : quint64(u32(p));
            if (offset < previousEnd || offset >= r.mediaEnd || perChunk > track.samples.size() - sample)
                return fail(Status::MediaCoverage);
            for (quint32 j = 0; j < perChunk; ++j) {
                auto &row = track.samples[sample++];
                if (row.bytes > r.mediaEnd - offset) return fail(Status::MediaCoverage);
                row.offset = offset;
                offset += row.bytes;
            }
            previousEnd = offset;
        }
        return (nextRun == runs && sample == track.samples.size()) || fail(Status::SampleTable);
    }
    bool syncTable(const Box &b, Track &track) {
        const auto samples = track.samples.size();
        quint32 count = 0, previous = 0;
        if (!table(b,count,4) || count > samples) return fail(Status::SampleTable);
        for (quint32 i = 0; i < count; ++i) {
            const auto id = u32(b.payload + 8 + qsizetype(i) * 4);
            if (id <= previous || id > samples || (!previous && id != 1)) return fail(Status::SampleTable);
            track.samples[id - 1].sync = true;
            previous = id;
        }
        return true;
    }
    bool audioRoll(const Box &d, const Box &g, Track &track) {
        if (d.size() != 18 || u32(d.payload) != 0x01000000u || u32(d.payload + 8) != 2 ||
            u32(d.payload + 12) != 1) return fail(Status::SampleTable);
        const auto kind = u32(d.payload + 4);
        if (kind != tag("roll") && kind != tag("prol")) return fail(Status::UnsupportedBox);
        const auto word = u16(d.payload + 16);
        const int distance = int(word) - (word >= 0x8000 ? 0x10000 : 0);
        if (distance < -32 || distance > 0) return fail(Status::SampleTable);
        bool v1 = false;
        if (g.size() < 12 || !version(g,true,v1) || u32(g.payload + 4) != kind ||
            (v1 && (g.size() < 16 || u32(g.payload + 8)))) return fail(Status::SampleTable);
        const auto p = g.payload + (v1 ? 12 : 8);
        const auto groups = u32(p);
        if (!groups || groups > track.samples.size() || g.end - p != 4 + qsizetype(groups) * 8)
            return fail(Status::SampleTable);
        std::size_t samples = 0;
        bool hasMember = false;
        for (quint32 i = 0; i < groups; ++i) {
            const auto at = p + 4 + qsizetype(i) * 8;
            const auto n = u32(at), index = u32(at + 4);
            if (!n || n > track.samples.size() - samples || index > 1) return fail(Status::SampleTable);
            samples += n;
            hasMember |= index == 1;
        }
        if (samples != track.samples.size() || !hasMember) return fail(Status::SampleTable);
        track.hasAudioRollGroup = true;
        track.audioRollDistance = distance;
        return true;
    }
    bool samples(const Box &bl, const Result &r, bool video, Track &track) {
        Boxes t;
        if (!children(bl,0,{tag("stsd"),tag("stts"),tag("ctts"),tag("stss"),tag("sdtp"),tag("stsc"),
                           tag("stsz"),tag("stco"),tag("co64"),tag("sgpd"),tag("sbgp")},t)) return false;
        const auto desc = find(t,tag("stsd")), dts = find(t,tag("stts")), pts = find(t,tag("ctts")),
                   sc = find(t,tag("stsc")), sz = find(t,tag("stsz")), co = find(t,tag("stco")), co64 = find(t,tag("co64")),
                   sync = find(t,tag("stss")), depend = find(t,tag("sdtp")), gd = find(t,tag("sgpd")), gp = find(t,tag("sbgp"));
        if (!desc || !dts || !sz || !sc || bool(co) == bool(co64) || bool(gd) != bool(gp) ||
            (video && gd) || (!video && (pts || sync || depend))) return fail(Status::SampleTable);
        if (!sampleDescription(*desc,video,track) || !sampleSizes(*sz,video,track) ||
            !sampleClocks(*dts,pts,video,r,track) || !sampleOffsets(*sc,*(co ? co : co64),r,track)) return false;
        if (sync && !syncTable(*sync,track)) return false;
        if (video && !sync) for (auto &sample : track.samples) sample.sync = true;
        if (depend && (depend->size() != 4 + qsizetype(track.samples.size()) || u32(depend->payload)))
            return fail(Status::SampleTable);
        return !gd || audioRoll(*gd,*gp,track);
    }
    bool track(const Box &outer, Result &r) {
        Boxes t, media, info;
        if (!children(outer,0,{tag("tkhd"),tag("edts"),tag("mdia")},t)) return false;
        const auto head = find(t,tag("tkhd")), ed = find(t,tag("edts")), m = find(t,tag("mdia"));
        if (!head || !m) return fail(Status::TrackLayout);
        if (!children(*m,0,{tag("mdhd"),tag("hdlr"),tag("minf")},media)) return false;
        const auto clock = find(media,tag("mdhd")), handler = find(media,tag("hdlr")), i = find(media,tag("minf"));
        if (!clock || !handler || !i || handler->size() < 24 || handler->size() > 128 ||
            u32(handler->payload) || u32(handler->payload + 4) || !zeros(handler->payload + 12,12))
            return fail(Status::TrackLayout);
        const auto kind = u32(handler->payload + 8);
        const bool video = kind == tag("vide");
        if (!video && kind != tag("soun")) return fail(Status::TrackLayout);
        auto &out = video ? r.video : r.audio;
        if (out.id) return fail(Status::TrackLayout);
        quint32 w = 0, h = 0;
        if (!trackHeader(*head,r.movieDurationTicks,out,w,h) ||
            !clocks(*clock,false,out.timescale,out.mediaDurationTicks) || (ed && !editorial(*ed,out.edit))) return false;
        if (!children(*i,0,{video ? tag("vmhd") : tag("smhd"),tag("dinf"),tag("stbl")},info)) return false;
        const auto hm = find(info,video ? tag("vmhd") : tag("smhd")), di = find(info,tag("dinf")), bl = find(info,tag("stbl"));
        if (!hm || !di || !bl || hm->size() != (video ? 12 : 8) ||
            u32(hm->payload) != (video ? 1u : 0u)) return fail(Status::TrackLayout);
        if (!dataRef(*di) || !samples(*bl,r,video,out)) return false;
        return (w == (out.width << 16) && h == (out.height << 16)) || fail(Status::TrackLayout);
    }
    bool fullMediaCoverage(const Result &r) {
        auto cursor = r.mediaBegin;
        std::size_t a = 0, v = 0;
        // Linear merge of the already forward-only track tables. This is
        // physical ordering; presentation may reorder and demux behavior
        // still needs verification on a genuinely nonseekable pipe.
        while (a < r.audio.samples.size() || v < r.video.samples.size()) {
            if (!live()) return false;
            const bool audioNext = v == r.video.samples.size() ||
                (a < r.audio.samples.size() && r.audio.samples[a].offset < r.video.samples[v].offset);
            const auto &sample = audioNext ? r.audio.samples[a++] : r.video.samples[v++];
            if (sample.offset != cursor) return fail(Status::MediaCoverage);
            cursor += sample.bytes; // each range already checked in sampleOffsets
        }
        return cursor == r.mediaEnd || fail(Status::MediaCoverage);
    }
    bool inspectInto(Result &r) {
        if (!live()) return false;
        if (!bytes_.data() || bytes_.size() < 24 || bytes_.size() > maxBytes) return fail(Status::InputLimit);
        qsizetype next = 0, padding = 0;
        Box first, movie, data;
        if (!box(next,bytes_.size(),1,first) || !fileType(first)) return false;
        while (next < bytes_.size()) {
            Box b;
            if (!box(next,bytes_.size(),1,b)) return false;
            if (b.type == tag("moov") && !movie.type && b.size() <= maxMoov) movie = b;
            else if (b.type == tag("mdat") && movie.type && b.size() && next == bytes_.size()) data = b;
            else if ((b.type == tag("free") || b.type == tag("skip") || (b.type == tag("wide") && !b.size())) &&
                     b.size() <= maxPadding - padding && zeros(b.payload,b.size())) padding += b.size();
            else return fail(Status::UnsupportedBox);
        }
        if (!movie.type || !data.type) return fail(Status::UnsupportedBox);
        r.mediaBegin = quint64(data.payload); r.mediaEnd = quint64(data.end);
        Boxes top;
        if (!children(movie,0,{tag("mvhd"),tag("trak")},top,tag("trak"))) return false;
        const auto header = find(top,tag("mvhd"));
        if (!header || top.size() != 3) return fail(Status::TrackLayout);
        if (!clocks(*header,true,r.movieTimescale,r.movieDurationTicks)) return false;
        for (const auto &entry : top) if (entry.type == tag("trak") && !track(entry,r)) return false;
        if (!r.video.id || !r.audio.id || r.video.id == r.audio.id ||
            std::max(r.video.edit.durationMovieTicks,r.audio.edit.durationMovieTicks) != r.movieDurationTicks)
            return fail(Status::TrackLayout);
        return fullMediaCoverage(r) && live();
    }
public:
    Gate(QByteArrayView bytes, const std::atomic_bool *stop) : bytes_(bytes), stop_(stop) {}
    Result inspect() {
        Result r;
        if (!inspectInto(r)) { Result refused; refused.status = failure_; return refused; }
        r.status = Status::Admitted;
        return r;
    }
};
} // namespace Detail

// Caller owns this exact immutable byte range until return; no path can be
// supplied here. Check authorization before/after inspection and between
// every subsequent I/O stage, regardless of this result.
inline Result inspect(QByteArrayView bytes, const std::atomic_bool *stop = nullptr) {
    return Detail::Gate(bytes,stop).inspect();
}
} // namespace SavedOutputAdmission
