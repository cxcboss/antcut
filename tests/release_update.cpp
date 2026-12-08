#include "update.h"
#include <QCoreApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStandardPaths>
#include <QTimer>

namespace {
QJsonObject asset(const QString &platform, qint64 size = 2048) {
    const auto name = "AntCut_0.4.10_" + platform + ".zip";
    return {{"name", name}, {"state", "uploaded"}, {"size", size},
            {"digest", "sha256:" + QString(64, 'a')},
            {"browser_download_url", "https://github.com/cxcboss/antcut/releases/download/v0.4.10/" + name}};
}
QByteArray release(const QJsonArray &assets, bool draft = false, bool prerelease = false) {
    return QJsonDocument(QJsonObject{{"tag_name", "v0.4.10"}, {"draft", draft}, {"prerelease", prerelease},
                                     {"assets", assets}}).toJson(QJsonDocument::Compact);
}
}
int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    const auto args = app.arguments();
    const bool strict = args.size() == 6 && args[1] == "--verify-release";
    if (strict || (args.size() == 3 && args[1] == "--verify-live")) {
        const auto installed = args[2];
#ifdef ANT_UPDATER_VERSION
        if (installed != QStringLiteral(ANT_UPDATER_VERSION)) return 1;
#endif
        const auto target = args.value(3);
        const bool expectCurrent = strict && installed == target;
        const auto path = QDir(QStandardPaths::writableLocation(QStandardPaths::DownloadLocation))
                              .absoluteFilePath("剪辑蚁_" + target + ".zip");
        if (strict && !expectCurrent && (QFileInfo::exists(path) || QFileInfo(path).isSymLink())) {
            qCritical() << "Live download requires an unused destination:" << path;
            return 1;
        }
        ReleaseUpdater updater(installed);
        bool receivedBytes = false;
        QObject::connect(&updater, &ReleaseUpdater::changed, &app, [&] {
            if (updater.state() == "available") {
                if (strict && (expectCurrent || updater.latestVersion() != target)) {
                    app.exit(1);
                    return;
                }
                qInfo() << "Published release" << updater.latestVersion() << updater.packageSize();
                QTimer::singleShot(0, &updater, &ReleaseUpdater::download);
            } else if (updater.state() == "downloading" && updater.progress() > 0) {
                receivedBytes = true;
            } else if (updater.state() == "downloaded") {
                qInfo() << updater.transferSize() << updater.savedPath();
                bool valid = QFileInfo(updater.savedPath()).isFile() && updater.progress() == 1;
                if (strict) {
                    QFile saved(path);
                    QCryptographicHash checksum(QCryptographicHash::Sha256);
                    valid = valid && receivedBytes && !expectCurrent && updater.savedPath() == path &&
                            saved.size() == args[4].toLongLong() && saved.open(QIODevice::ReadOnly) &&
                            checksum.addData(&saved) && checksum.result().toHex() == args[5].toLatin1();
                    if (valid) {
                        qInfo() << "Verified received ZIP:" << saved.size() << "bytes, SHA-256" << checksum.result().toHex();
                        saved.close();
                        valid = saved.remove();
                    }
                }
                app.exit(valid ? 0 : 1);
            } else if (updater.state() == "current" && expectCurrent) {
                qInfo() << "Current version confirmed:" << installed;
                app.exit(0);
            } else if (updater.state() == "error" || updater.state() == "unpublished" || updater.state() == "current") {
                qCritical() << updater.state() << updater.error();
                app.exit(1);
            }
        });
        QTimer::singleShot(0, &updater, &ReleaseUpdater::check);
        QTimer::singleShot(strict ? 480000 : 180000, &app, [&] { app.exit(2); });
        return app.exec();
    }
    const auto mac = asset("macOS-arm64");
    const auto windows = asset("Windows-x64", 4096);
    const auto json = release({windows, mac});
    const auto selected = ReleaseUpdater::select(json, "0.4.9", "macOS-arm64");
    const auto pickedWindows = ReleaseUpdater::select(json, "0.4.9", "Windows-x64");
    if (!selected.isValid() || selected.version != "0.4.10" || selected.size != 2048 ||
        !pickedWindows.isValid() || pickedWindows.size != 4096) {
        qCritical("The updater didn't match both platform-specific artifacts or compare versions numerically.");
        return 1;
    }
    auto spoofed = mac;
    spoofed["browser_download_url"] = "https://github.com.evil.test/cxcboss/antcut/releases/download/v0.4.10/AntCut_0.4.10_macOS-arm64.zip";
    auto broken = mac;
    broken["digest"] = "sha256:bad";
    if (ReleaseUpdater::select(json, "0.4.10", "macOS-arm64").isValid() ||
        ReleaseUpdater::select(json, "1.0.0", "macOS-arm64").isValid() ||
        ReleaseUpdater::select(json, "0.4.9", "Windows-arm64").isValid() ||
        ReleaseUpdater::select(release({mac}, true), "0.4.9", "macOS-arm64").isValid() ||
        ReleaseUpdater::select(release({mac}, false, true), "0.4.9", "macOS-arm64").isValid() ||
        ReleaseUpdater::select(release({spoofed, broken}), "0.4.9", "macOS-arm64").isValid() ||
        ReleaseUpdater::isDownloadHost(QUrl("https://release-assets.githubusercontent.com.evil.test/file")) ||
        ReleaseUpdater::isDownloadHost(QUrl("http://release-assets.githubusercontent.com/file")) ||
        !ReleaseUpdater::isDownloadHost(QUrl("https://release-assets.githubusercontent.com/file"))) {
        qCritical("The updater accepted an ineligible release or an untrusted redirection.");
        return 1;
    }
    qInfo("Release version, checksum and size metadata, platform selection and download hosts validated.");
    return 0;
}
