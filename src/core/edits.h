#pragma once
#include <QJsonArray>
#include <QJsonObject>
#include <QList>
#include <QString>

namespace Edit {
QJsonObject transcriptionSource(const QJsonObject &doc, const QString &clipId);
inline constexpr const char *captionAppearanceKeys[] = {
    "fontSize", "color", "bold", "verticalAlign", "backplate", "backplateOpacity", "backplateColor",
    "fontFamily", "italic", "underline", "letterSpacing", "lineSpacing", "horizontalAlign",
    "outlineEnabled", "outlineColor", "outlineWidth", "outlineJoin",
    "captionX", "captionY", "fontSizeRatio", "outlineWidthRatio"
};
QJsonObject newDocument(const QString &name);
bool isImportedAsset(const QJsonObject &asset);
void updateFrameRate(QJsonObject &doc);
QJsonObject videoSourceRanges(const QJsonObject &doc);
QList<QPair<qint64, qint64>> videoTimelineRanges(const QJsonObject &doc);
qint64 filmEnd(const QJsonObject &doc);
int trimFilmTail(QJsonObject &doc);
QList<QPair<qint64, qint64>> videoGaps(const QJsonObject &doc);
qint64 videoCueDuration(const QJsonObject &doc, qint64 start, qint64 duration);
QJsonObject speechClips(const QJsonObject &doc, const QString &clipId);
QString apply(QJsonObject &doc, const QString &type, const QJsonObject &args);
QString alignBeatCuts(QJsonObject &doc, const QJsonObject &args);
QString cleanSpeechRanges(QJsonObject &doc, const QJsonObject &args);
QString applyTimelineAction(QJsonObject &doc, const QString &type, const QJsonObject &args);
void insertCopiedClip(QJsonObject &doc, QJsonObject clip, qint64 at);
QJsonArray diff(const QJsonObject &before, const QJsonObject &after);
int replay(QJsonObject &doc, const QJsonArray &delta, bool reverse);
} // namespace Edit
