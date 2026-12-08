#pragma once
#include <source_location>

#include <QCryptographicHash>
#include <QNetworkAccessManager>
#include <QObject>
#include <QSaveFile>
#include <QUrl>
#include <memory>

struct AppRelease {
    QString version;
    QUrl download;
    qint64 size = 0;
    QByteArray sha256;

    bool isValid() const { return download.isValid() && size > 0 && sha256.size() == 64; }
};

class ReleaseUpdater final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString version READ version CONSTANT)
    Q_PROPERTY(QString state READ state NOTIFY changed)
    Q_PROPERTY(QString latestVersion READ latestVersion NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)
    Q_PROPERTY(QString packageSize READ packageSize NOTIFY changed)
    Q_PROPERTY(QString transferSize READ transferSize NOTIFY changed)
    Q_PROPERTY(qreal progress READ progress NOTIFY changed)
    Q_PROPERTY(QString savedPath READ savedPath NOTIFY changed)
  public:
    explicit ReleaseUpdater(QString version, QObject *parent = nullptr);
    QString version() const { return installed; }
    QString state() const { return currentState; }
    QString latestVersion() const { return release.version; }
    QString error() const { return lastError; }
    QString packageSize() const;
    QString transferSize() const;
    qreal progress() const;
    QString savedPath() const { return saved; }

    Q_INVOKABLE void check();
    Q_INVOKABLE void download();
    Q_INVOKABLE void cancelDownload();
    Q_INVOKABLE void openDownloads();
    static AppRelease select(const QByteArray &json, const QString &installed, const QString &platform);
    static bool isDownloadHost(const QUrl &url);

  signals:
    void changed();

  private:
    void reportError(const QString &message, const std::source_location &where = std::source_location::current());
    QString downloads() const;
    QString installed, currentState = "idle", lastError, saved;
    AppRelease release;
    QNetworkAccessManager network;
    QNetworkReply *transfer = nullptr;
    std::unique_ptr<QSaveFile> output;
    QCryptographicHash hash{QCryptographicHash::Sha256};
    qint64 written = 0;
};
