#pragma once
#include <QJsonArray>
#include <QJsonObject>
#include <QString>
#include <QMap>
#include <functional>
#include <QtGlobal>

namespace AudioTiming {
QString executable(const QString &name);
QString whisperModel();
QJsonObject beats(const QString &path, qint64 sourceIn, qint64 length);
QJsonObject measure(const QJsonObject &source);
QJsonObject speech(const QJsonObject &source, bool fillers);
QJsonObject sourceEvidence(const QString &path, const QJsonArray &ranges,
                           const std::function<bool()> &cancelled = {});
// Opt-in independent exact-source audio observations. The evidence remains
// separate from its private cache receipt; callers must never send receipts
// to model providers or commit a candidate after its job epoch was retired.
struct SourceEvidenceOptions {
    QString digest, signature, cacheDirectory, diagnosticId, diagnosticAssetId;
    bool refresh = false;
    std::function<bool()> cancelled;
    std::function<void(const QString &, int, int, qint64)> progress;
};
// Explicit opt-in, host-private source-only producer. Output contains evidence,
// canonical clock and byte-window observations, not a legacy cache receipt.
// Caller must use a trusted local probe digest and a live source authorization,
// and independently recheck ownership/freshness immediately before publication.
struct CanonicalSourceOptions {
    QString digest, ffprobe, ffprobeSha256;
    qint64 editorNominalMs = 0;
    int streamIndex = -1;
    std::function<bool()> current;
    std::function<bool()> cancelled;
    std::function<void(const QString &, int, int, qint64)> progress;
};
QJsonObject canonicalSourceEvidence(const QString &path, const QJsonArray &ranges,
                                    const CanonicalSourceOptions &options);
// Separate experimental 48 kHz WAV input. No legacy receipt or queue authority.
// The local caller must independently inventory the non-system, file-backed
// loader dependencies of the selected FFmpeg runtime before granting pins.
// The function verifies those bytes/stamps but does not discover loaded images.
struct CanonicalSource48Options : CanonicalSourceOptions {
    QString ffmpeg, ffmpegSha256;
    QMap<QString,QString> ffmpegDependencySha256; // absolute canonical path -> exact SHA
    QString dependencyInventoryFingerprint; // SHA of compact canonical JSON pin map
};
// Private runtime comparison: digest the same speech runtime used by the
// 48k producer before lease admission; the stamp is a cheap late guard.
QJsonObject canonicalSource48RuntimeIdentity(const QString &ffmpeg,const std::function<bool()> &cancelled);
QString canonicalSource48RuntimeStamp(const QString &ffmpeg);
QJsonObject canonicalSourceEvidence48(const QString &path, const QJsonArray &ranges,
                                      const CanonicalSource48Options &options);
// Read-only runtime identity of the exact existing sourceEvidence producer.
// Does not run ASR, decode audio, or publish observations.
QJsonObject sourceEvidenceRuntimeIdentity(const std::function<bool()> &cancelled);
QString sourceEvidenceRuntimeStamp();
bool sourceEvidenceCacheEnabled();
// Private native selection only. The caller owns the live authorization
// and supplies a freshly staged file, digest, ranges and cancellation.
bool installedSelectionRuntime(const QString &helper);
QJsonObject freshSourceEvidenceForSelection(const QString &path,const QJsonArray &ranges,
                                            const SourceEvidenceOptions &options,const QString &helper);
QJsonObject sourceEvidenceCandidate(const QString &path, const QJsonArray &ranges,
                                    const SourceEvidenceOptions &options);
bool publishSourceEvidence(const QJsonObject &candidate, const SourceEvidenceOptions &options);
bool sourceEvidenceReceiptCurrent(const QJsonObject &receipt, const QJsonObject &evidence,
                                  const QString &path, const QJsonArray &ranges,
                                  const QString &digest, const QString &signature);
QJsonArray voiceReferences(const QJsonObject &evidence);
QString spokenText(const QString &text);
QJsonArray alignCaptionLines(const QString &path, qint64 duration, const QJsonArray &lines);
void writeVoiceReference(const QString &path, qint64 start, qint64 length, const QString &output);
}
