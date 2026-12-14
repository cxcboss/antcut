#pragma once
#include "core/sourceunderstandingcatalog.h"
#include <QJsonObject>
#include <QVariantMap>

namespace SourceRecognitionView {
namespace C=SourceUnderstandingCatalog;
inline const QString pointerSpace="sourceRecognitionManager/v1/project", proofSpace="sourceRecognitionManager/v1/consent";
struct Queue {
    QString key;
    QJsonObject manifest,state,owner,job;
    bool active=false;
};
Queue currentQueue(Store&db,const QString&project);
void remember(Store&db,const QString&project,const QString&queue);
QJsonObject frozenSources(const Store&db,const QString&project,const QString&owner);
void freezeSources(Store&db,const QString&project,const QString&owner,const QJsonObject&stamps);
QJsonObject descriptors(const QJsonObject&document);
QJsonObject physicalStamps(const QJsonObject&descriptors);
bool stampsValid(const QJsonObject&document,const QJsonObject&stamps,const QString&selectionHash={},bool ordinary=false);
bool canResume(Store&db,const Queue&queue,const QJsonObject&snapshot);
QVariantMap projectView(Store&db,const QJsonObject&document,const Queue&queue,const QJsonObject&snapshot,
                        bool enabled,bool busy);
} // namespace SourceRecognitionView
