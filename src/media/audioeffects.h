#pragma once
#include <QString>
#include <QJsonObject>
#if defined(Q_OS_MACOS)
#include <MediaToolbox/MTAudioProcessingTap.h>
#endif

namespace AudioEffects {
bool validTimbre(const QString &id);
bool validEffect(const QString &id);
#if defined(Q_OS_MACOS)
MTAudioProcessingTapRef createTap(const QJsonObject &clip, float multiplier);
#endif
}
