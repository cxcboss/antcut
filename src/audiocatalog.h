#pragma once
#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <functional>

class Store;

class AudioCatalog final : public QObject {
  public:
    using SearchResult = std::function<void(QJsonArray, bool, QString)>;
    using AudioResult = std::function<void(QJsonObject, QString)>;
    AudioCatalog(const QString &directory, Store &store, QObject *parent);
    static QJsonObject capabilities();
    static QJsonArray parseResults(const QJsonArray &results, const QString &kind);
    static QString searchTerms(const QString &kind, const QString &text);
    static QJsonArray ranked(QJsonArray rows, const QString &query, qint64 duration, bool requireMatch);
    static QJsonArray localCommands(const QString &prompt, const QJsonObject &project, const QString &observations,
                                    qint64 playhead, const QString &selected);
    void search(const QString &kind, const QString &query, int page, SearchResult finished);
    void fetch(const QJsonObject &row, AudioResult finished);
    QJsonArray cached() const;
    QJsonObject cachedEntry(const QString &id) const;

  private:
    QString directory;
    Store &store;
    QNetworkAccessManager network;
    QHash<QString, QList<AudioResult>> downloads;
    void complete(const QString &id, const QJsonObject &asset, const QString &error);
    QString cachedPath(const QString &id) const;
};
