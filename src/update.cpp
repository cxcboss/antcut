#include "update.h"
#include "core/diagnostics.h"

#include <QDesktopServices>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QNetworkReply>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QSysInfo>
#include <QVersionNumber>
#include <utility>

namespace {
const QString repository = QStringLiteral("/cxcboss/antcut/");
constexpr qint64 maxMetadata = 1024 * 1024;
constexpr qint64 maxDownload = 2LL * 1024 * 1024 * 1024;

QString platformAsset() {
#ifdef Q_OS_WIN
    return QSysInfo::buildCpuArchitecture() == "x86_64" ? QStringLiteral("Windows-x64") : QString{};
#elif defined(Q_OS_MACOS)
    return QSysInfo::buildCpuArchitecture() == "arm64" ? QStringLiteral("macOS-arm64") : QString{};
#else
    return {};
#endif
}
QNetworkRequest requestAt(const QUrl &url) {
    QNetworkRequest request(url);
    request.setRawHeader("User-Agent", "AntCut-ReleaseUpdater");
    request.setTransferTimeout(30000);
    request.setMaximumRedirectsAllowed(5);
    return request;
}
}

ReleaseUpdater::ReleaseUpdater(QString version, QObject *parent)
    : QObject(parent), installed(std::move(version)) {}

AppRelease ReleaseUpdater::select(const QByteArray &json, const QString &installed, const QString &platform) {
    if (platform.isEmpty())
        return {};
    const auto data = QJsonDocument::fromJson(json).object();
    if (data["draft"].toBool(true) || data["prerelease"].toBool(true))
        return {};
    const QString tag = data["tag_name"].toString();
    static const QRegularExpression versionPattern(QStringLiteral(R"(^v(0|[1-9][0-9]{0,8})\.(0|[1-9][0-9]{0,8})\.(0|[1-9][0-9]{0,8})$)"));
    if (!versionPattern.match(tag).hasMatch())
        return {};
    const auto version = tag.mid(1);
    if (QVersionNumber::fromString(version) <= QVersionNumber::fromString(installed))
        return {};
    const auto filename = "AntCut_" + version + "_" + platform + ".zip";
    const auto path = repository + "releases/download/" + tag + "/" + filename;
    const QUrl expected("https://github.com" + path);
    static const QRegularExpression digestPattern(QStringLiteral("^sha256:([0-9a-f]{64})$"));
    for (const auto &value : data["assets"].toArray()) {
        const auto asset = value.toObject();
        const auto digest = digestPattern.match(asset["digest"].toString());
        const auto size = asset["size"].toInteger();
        if (asset["name"] == filename && asset["state"] == "uploaded" && size > 0 &&
            size <= maxDownload && digest.hasMatch() && QUrl(asset["browser_download_url"].toString()) == expected)
            return {version, expected, size, digest.captured(1).toLatin1()};
    }
    return {};
}

bool ReleaseUpdater::isDownloadHost(const QUrl &url) {
    const auto host = url.host();
    return url.scheme() == "https" && url.userInfo().isEmpty() && url.port(443) == 443 &&
           (host == "github.com" || host == "release-assets.githubusercontent.com" || host == "objects.githubusercontent.com");
}

QString ReleaseUpdater::packageSize() const {
    return release.size > 0 ? QLocale().formattedDataSize(release.size) : QString{};
}

QString ReleaseUpdater::transferSize() const {
    return release.size > 0
        ? QLocale().formattedDataSize(written) + " / " + packageSize() : QString{};
}

qreal ReleaseUpdater::progress() const {
    return release.size > 0 ? qreal(written) / qreal(release.size) : 0;
}

QString ReleaseUpdater::downloads() const {
    return QStandardPaths::writableLocation(QStandardPaths::DownloadLocation);
}

void ReleaseUpdater::reportError(const QString &message, const std::source_location &where) {
    Diagnostics::record("update.failed", {{"stage", currentState}, {"reason", Diagnostics::errorCode(message)}},
                        Diagnostics::Level::Warning, where);
    currentState = "error";
    lastError = message;
    emit changed();
}

void ReleaseUpdater::check() {
    if (currentState == "checking" || transfer)
        return;
    const auto platform = platformAsset();
    if (platform.isEmpty()) {
        reportError("当前平台没有更新包");
        return;
    }
    lastError.clear();
    currentState = "checking";
    emit changed();

    auto request = requestAt(QUrl("https://api.github.com/repos" + repository + "releases/latest"));
    request.setRawHeader("Accept", "application/vnd.github+json");
    request.setRawHeader("X-GitHub-Api-Version", "2022-11-28");
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::SameOriginRedirectPolicy);
    auto *reply = network.get(request);
    auto body = std::make_shared<QByteArray>();
    auto collect = [reply, body] {
        if (reply->bytesAvailable() + body->size() > maxMetadata) {
            reply->abort();
            return;
        }
        body->append(reply->readAll());
    };
    connect(reply, &QNetworkReply::readyRead, this, collect);
    connect(reply, &QNetworkReply::finished, this, [this, reply, body, collect, platform] {
        reply->deleteLater();
        const auto status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (status == 404) {
            currentState = "unpublished";
            emit changed();
            return;
        }
        if (reply->error() != QNetworkReply::NoError) {
            reportError("检查更新失败，请稍后重试");
            return;
        }
        collect();
        const auto data = QJsonDocument::fromJson(*body);
        if (!data.isObject()) {
            reportError("GitHub 返回的版本信息无效");
            return;
        }
        const auto fresh = select(*body, installed, platform);
        if (fresh.version != release.version || !QFileInfo::exists(saved))
            saved.clear();
        release = fresh;
        const auto tag = data.object()["tag_name"].toString();
        const auto offered = QVersionNumber::fromString(tag.mid(1));
        const bool newer = tag.startsWith('v') && !offered.isNull() && offered > QVersionNumber::fromString(installed);
        currentState = release.isValid() ? (saved.isEmpty() ? "available" : "downloaded")
                                         : newer ? "unpublished" : "current";
        emit changed();
    });
}

void ReleaseUpdater::download() {
    if (transfer || currentState == "checking" || !release.isValid())
        return;
    const auto directory = downloads();
    if (directory.isEmpty() || !QDir().mkpath(directory)) {
        reportError("找不到系统下载目录");
        return;
    }
    const auto name = QStringLiteral("剪辑蚁_") + release.version + ".zip";
    const auto path = QDir(directory).filePath(name);
    const QFileInfo existing(path);
    // A separately downloaded file in the destination might be the user's only copy.
    if (existing.exists() || existing.isSymLink()) {
        QFile file(path);
        if (!existing.isSymLink() && file.size() == release.size && file.open(QIODevice::ReadOnly)) {
            QCryptographicHash local(QCryptographicHash::Sha256);
            if (local.addData(&file) && local.result().toHex() == release.sha256) {
                saved = path;
                written = release.size;
                currentState = "downloaded";
                lastError.clear();
                emit changed();
                return;
            }
        }
        reportError("下载目录已有同名文件。移走该文件后可重新下载。");
        return;
    }

    output = std::make_unique<QSaveFile>(path);
    if (!output->open(QIODevice::WriteOnly)) {
        output.reset();
        reportError("无法写入系统下载目录");
        return;
    }
    output->setDirectWriteFallback(false);
    written = 0;
    hash.reset();
    lastError.clear();
    saved.clear();
    currentState = "downloading";
    auto request = requestAt(release.download);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::UserVerifiedRedirectPolicy);
    auto *reply = network.get(request);
    transfer = reply;
    connect(reply, &QNetworkReply::redirected, this, [reply](const QUrl &url) {
        if (isDownloadHost(url))
            emit reply->redirectAllowed();
        else
            reply->abort();
    });
    auto write = [this, reply] {
        if (!output || !reply->bytesAvailable())
            return;
        const auto data = reply->readAll();
        if (written + data.size() > release.size || output->write(data) != data.size()) {
            lastError = "更新包大小不符或写入失败";
            reply->abort();
            return;
        }
        written += data.size();
        hash.addData(data);
        emit changed();
    };
    connect(reply, &QNetworkReply::readyRead, this, write);
    connect(reply, &QNetworkReply::finished, this, [this, reply, write, path] {
        reply->deleteLater();
        if (reply->error() == QNetworkReply::NoError)
            write();
        transfer = nullptr;
        if (currentState != "downloading") {
            output.reset();
            emit changed();
            return;
        }
        if (reply->error() != QNetworkReply::NoError || !lastError.isEmpty() ||
            written != release.size || hash.result().toHex() != release.sha256) {
            output.reset();
            reportError(lastError.isEmpty() ? QStringLiteral("下载失败或文件校验未通过，请重试") : lastError);
            return;
        }
        const QFileInfo destination(path);
        if (destination.exists() || destination.isSymLink() || !output->commit()) {
            output.reset();
            reportError("下载目录中的同名文件已存在，或无法保存更新包");
            return;
        }
        output.reset();
        saved = path;
        currentState = "downloaded";
        emit changed();
    });
    emit changed();
}

void ReleaseUpdater::cancelDownload() {
    if (!transfer)
        return;
    currentState = "available";
    transfer->abort();
}

void ReleaseUpdater::openDownloads() {
    const auto path = downloads();
    if (!path.isEmpty() && QDir().mkpath(path))
        QDesktopServices::openUrl(QUrl::fromLocalFile(path));
}
