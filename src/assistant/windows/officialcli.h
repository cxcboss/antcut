#pragma once

#include <QJsonObject>
#include <QList>
#include <QString>

namespace OfficialCli {
using Reply = QPair<QString, QJsonObject>;
QJsonObject runtime(const QJsonObject &connection);
QJsonObject codexModels();
void checkCodexLogin(const QJsonObject &connection);
Reply codex(const QJsonObject &connection, const QString &instructions, const QString &user,
            const QList<QByteArray> &images);
Reply antigravity(const QJsonObject &connection, const QString &prompt = {}, const QList<QByteArray> &images = {}, const QByteArray &audio = {});
}
