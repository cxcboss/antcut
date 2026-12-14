#pragma once

#include <QByteArray>
#include <QJsonObject>
#include <QString>
#include <functional>

namespace SourceProfileProbe {
// All objects returned by this module are host-private. Never pass the
// inventory/source digest/probe identity to a provider. No source writes.
// A demux ordinal is FFmpeg's 0:v:n / 0:a:n, NOT an AVFoundation track ID
// or a guess based on the media engine's preferred stream.
enum class SelectionMode { Unconfirmed, AbsoluteIndex, DemuxOrdinal, NoStream, Omitted };
struct Selection {
    SelectionMode mode = SelectionMode::Unconfirmed;
    int index = -1;
};

struct Options {
    QString ffprobe;             // absolute trusted local executable chosen by host
    QString ffprobeSha256;       // exact executable bytes from trusted runtime manifest
    QString sourceSha256;        // actual previously measured source bytes
    // Verifies source authorization + immutable byte identity and job epoch.
    // Called before starting and again after reaping probe. Host must repeat
    // freshness before publication; no path/SQLite transaction is held here.
    std::function<bool()> current;
    std::function<bool()> cancelled;
    int timeoutMs = 15000;       // <= 15000
    qsizetype maxOutputBytes = 512 * 1024;
};

// Pure parser for a bounded FFprobe JSON report. Selection is an assertion
// by the actual producer; this checks that the stream exists and establishes
// metadata only. It does NOT prove AVFoundation, ASR or another producer
// consumed that stream. In particular old AudioTiming may try fallback
// streams; its choice must be independently recorded before binding.
QJsonObject inventory(const QByteArray &report, Selection video = {}, Selection audio = {});
// Rebind an already inspected inventory after independent producer receipt.
// No new observation or source freshness is implied; caller revalidates.
QJsonObject select(const QJsonObject &report, Selection video, Selection audio);

// Run the exact approved FFprobe with local-only input and a constrained
// demuxer list. Raw stdout/stderr never returned; explicit unknown/failure.
QJsonObject inspect(const QString &path, const Options &options, Selection video = {}, Selection audio = {});

// Compose the exact SourceUnderstanding v1 17-key profile only when stream
// selection and time bases/offsets are resolved. The caller supplies seven
// independent, nonsecret fingerprints (decoder, sampling, visual, ASR,
// ASR parameters, diarizer, resample). Decoder != FFprobe. Unknown offsets,
// conflicting data, or a stale/unqualified probe cannot be represented by 0.
QJsonObject profile(const QJsonObject &report, const QString &expectedSourceSha256,
                    const QJsonObject &modalityFingerprints);
}
