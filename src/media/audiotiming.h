#pragma once
#include <QJsonArray>
#include <QJsonObject>
#include <QString>

namespace AudioTiming {
QString executable(const QString &name);
QString whisperModel();
QJsonObject beats(const QString &path, qint64 sourceIn, qint64 length);
QJsonObject measure(const QJsonObject &source);
QJsonObject speech(const QJsonObject &source, bool fillers);
QJsonObject sourceEvidence(const QString &path, const QJsonArray &ranges);
QJsonArray voiceReferences(const QJsonObject &evidence);
QString spokenText(const QString &text);
QJsonArray alignCaptionLines(const QString &path, qint64 duration, const QJsonArray &lines);
void writeVoiceReference(const QString &path, qint64 start, qint64 length, const QString &output);
}
