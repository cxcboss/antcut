#include "update.h"
#include <QCoreApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QFileInfo>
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
    if (app.arguments().size() == 3 && app.arguments()[1] == "--verify-live") {
        ReleaseUpdater updater(app.arguments()[2]);
        QObject::connect(&updater, &ReleaseUpdater::changed, &app, [&] {
            if (updater.state() == "available") {
                qInfo() << "Published release" << updater.latestVersion() << updater.packageSize();
                QTimer::singleShot(0, &updater, &ReleaseUpdater::download);
            } else if (updater.state() == "downloaded") {
                qInfo() << updater.transferSize() << updater.savedPath();
                app.exit(QFileInfo(updater.savedPath()).isFile() && updater.progress() == 1 ? 0 : 1);
            } else if (updater.state() == "error" || updater.state() == "unpublished" || updater.state() == "current") {
                qCritical() << updater.state() << updater.error();
                app.exit(1);
            }
        });
        QTimer::singleShot(0, &updater, &ReleaseUpdater::check);
        QTimer::singleShot(180000, &app, [&] { app.exit(2); });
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
