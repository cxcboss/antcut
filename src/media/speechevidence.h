#pragma once
#include <QByteArray>
#include <QJsonArray>
#include <QJsonObject>
#include <QString>
#include <optional>

namespace SpeechEvidence {
inline constexpr int version = 2;
inline constexpr int maxComparisonWindows = 4;
inline constexpr qint64 maxComparisonMs = 120000;
inline constexpr int maxReviewRows = 64;
inline constexpr int maxActivityRows = 128;

bool factSensitive(const QString &text);
// Same text-only negative classifier as the local ASR decoder. No positive
// claim of speech, diarization, or accuracy when this returns false.
bool isNonSpeechAnnotation(const QString &text);
bool current(const QJsonObject &audio);
bool needsReview(const QJsonObject &audio);
// Count only generated text fields that actually assert a class of unresolved
// source facts. Original audio, unrelated edits, and explicit user facts do
// not create review notices. No automatic replacement of any value.
int outputReviewCount(const QJsonArray &audioRecords, const QJsonArray &completedCommands,
                      const QString &userText);
// Minimal exact text-write proof from a native committed delta. Values are
// hashes, not duplicated caption text. No proof authorizes another edit.
QJsonObject textWriteReceipt(const QJsonArray &nativeDelta);
QJsonObject activeTextIndex(const QJsonArray &activeClips);
QJsonArray committedTextOutputs(const QJsonObject &receipt, const QJsonObject &command,
                                const QJsonObject &activeTextById);
void markUncertain(QJsonObject &cue, const QString &reason);
// Complete segment text is authoritative. Full JSON token fragments are only
// used for confidence after exact, reversible byte reconstruction.
std::optional<QJsonArray> readWhisper(const QByteArray &raw, qint64 start, qint64 end);
QJsonArray activityWithoutTranscript(const QByteArray &pcm16le, qint64 start, qint64 end,
                                     const QJsonArray &speech);
bool shouldCompare(const QJsonArray &speech, const QJsonArray &gaps, qint64 length,
                   int usedLongWindows, qint64 usedLongMs);
// Keep the primary transcript intact and attach separate, source-bounded
// review candidates. An agreement is not proof that a number is true.
void compare(QJsonObject &cue, const std::optional<QJsonArray> &comparison,
             QJsonArray &reviewCandidates);
void addUncoveredCandidates(const QJsonArray &gaps, const QJsonArray &comparison,
                            QJsonArray &reviewCandidates);
}
