#pragma once

#include "store.h"

namespace ManagerContext {
struct Dialogue {
    QJsonArray messages;
    QJsonArray projects;
    bool renameRequested = false;
    bool renameDeclined = false;
    bool titleFromContent = false;
};

QString safeText(QString text, int limit);
QString explicitMemory(const QString &prompt);
QString preference(const QString &prompt);
QJsonArray attachments(const QJsonArray &items);
Dialogue dialogue(const Store &store, const QJsonObject &job, const QJsonArray &projects);
QJsonArray projectConversation(const Store &store, const QString &projectId, const QJsonObject &job);
QJsonArray memories(const Store &store, const QJsonArray &projects);
QJsonObject recordRequest(const QJsonObject &input);
QJsonObject lookup(const Store &store, const QJsonObject &request);
}
