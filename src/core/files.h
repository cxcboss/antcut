#pragma once
#include <QJsonArray>
#include <QStringList>
#include <functional>
QStringList collectFiles(const QStringList &paths, bool videosOnly = false);
QJsonArray probeFiles(const QStringList &paths, const QString &cacheRoot, QStringList &errors,
                      const std::function<void(int, const QString &)> &reading = {});
QJsonArray readSubtitles(const QString &path);
QString freeExportPath(const QString &dir, const QString &name);
