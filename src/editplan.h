#pragma once
#include <QJsonArray>
#include <QJsonObject>
#include <QPair>
#include <QString>

namespace EditPlan {
bool montage(const QString &intent);
bool continuous(const QString &intent);
bool requestsMusic(const QString &intent);
bool requestsGlobalMix(const QString &intent);
bool requestsTransition(const QString &intent);
QPair<qint64, qint64> durationGoal(const QString &intent);
QJsonArray localLibraryCut(const QJsonObject &project, const QJsonArray &analysis, const QString &intent);
QJsonObject namedMusic(const QString &intent, const QJsonArray &catalog);
QString musicClip(const QJsonObject &document, const QString &musicId);
QJsonArray preferNamedMusic(const QJsonArray &commands, const QJsonObject &music);
QJsonArray resolveReferences(const QJsonObject &project, const QJsonArray &commands);
QJsonArray anchorGraphicsAndEffects(const QJsonObject &project, const QJsonArray &commands, const QString &intent);
bool timelineCommand(const QString &type);
bool pictureCommand(const QJsonObject &command, const QJsonArray &clips);
QJsonArray prepare(QJsonObject document, const QJsonArray &commands, const QString &intent,
                   bool modelPlan, qint64 playhead, bool requireAssembly = true, bool allowEndAdjustment = false,
                   const QString &originalIntent = {}, const QJsonObject &studiedRanges = {},
                   const QJsonObject &frozenConstraints = {});
}
