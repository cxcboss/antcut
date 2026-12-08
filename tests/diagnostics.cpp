#include "common.h"
#include "core/diagnostics.h"

#include <QCoreApplication>
#include <QFile>
#include <QTemporaryDir>
#include <atomic>
#include <thread>

namespace {
std::atomic<int> forwardedWarnings = 0;

void countWarnings(QtMsgType level, const QMessageLogContext &, const QString &) {
    if (level == QtWarningMsg) ++forwardedWarnings;
}

QStringList logNames(const QDir &directory) {
    return directory.entryList({"AntCut-*.log"}, QDir::Files);
}

void oldFile(const QDir &directory, const QString &name, const QDateTime &modified) {
    QFile file(directory.filePath(name));
    require(file.open(QIODevice::WriteOnly), "无法准备日志清理测试文件");
    require(file.write("fixture\n") == 8 && file.flush(), "无法写入清理测试文件");
    require(file.setFileTime(modified, QFileDevice::FileModificationTime), "无法设置测试文件时间");
}
} // namespace

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    QTemporaryDir temporary;
    try {
        require(temporary.isValid(), "无法建立隔离日志目录");
        const QDir folder(Diagnostics::logDirectory(temporary.path()));
        QString firstName;
        const auto previous = qInstallMessageHandler(countWarnings);
        {
            Diagnostics::Session session(folder.path());
            const auto sessions = logNames(folder);
            require(sessions.size() == 1, "一次启动应产生一个日志文件");
            firstName = sessions.first();
            require(Diagnostics::activeDirectory() == folder.path(), "设置入口的目录和日志目录不一致");
            Diagnostics::record("test.started", {{"sample", 3}});
            qWarning("qrc:/ui/Main.qml:17: TypeError: /Users/demo/private.mov Bearer fixture-secret");
            qDebug("ignored-debug-fixture");
            auto writeEvents = [] {
                for (int i = 0; i < 10; ++i) Diagnostics::record("test.concurrent", {{"sample", i}});
            };
            std::thread first(writeEvents), second(writeEvents);
            first.join();
            second.join();

            QFile file(folder.filePath(firstName));
            require(file.open(QIODevice::ReadOnly), "日志应在软件运行时可读");
            const auto contents = file.readAll();
            require(!contents.contains("fixture-secret") && !contents.contains("private.mov") &&
                    !contents.contains("ignored-debug-fixture"), "日志写入了原始 Qt 消息");
            int concurrent = 0;
            bool qtWarning = false;
            for (const auto &line : contents.split('\n')) {
                if (line.isEmpty()) continue;
                const auto event = QJsonDocument::fromJson(line).object();
                require(!event.isEmpty() && QDateTime::fromString(event["time"].toString(), Qt::ISODateWithMs).isValid(),
                        "日志不是带时间的完整 JSON 行");
                if (event["event"] == "test.concurrent") ++concurrent;
                if (event["event"] == "qt.message" && event["level"] == "warning" && event["source"] == "Main.qml" &&
                    event["line"].toInt() == 17 && event["data"].toObject()["reason"] == "qml_type") qtWarning = true;
            }
            require(qtWarning && concurrent == 20, "Qt 警告或并发写入的日志缺失");
        }
        qWarning("Previous handler restored");
        qInstallMessageHandler(previous);
        require(forwardedWarnings == 2, "Qt 原有的日志回调应继续工作");
        {
            Diagnostics::Session session(folder.path());
            const auto sessions = logNames(folder);
            require(sessions.size() == 2 && sessions.contains(firstName), "重启应新建文件并保留上一次日志");
            const auto current = sessions.first() == firstName ? sessions.last() : sessions.first();
            const auto now = QDateTime::currentDateTimeUtc();
            const auto cutoff = now.addDays(-7);
            const auto expired = QStringLiteral("AntCut-20260101T000000000Z-11111111111111111111111111111111.log");
            const auto boundary = QStringLiteral("AntCut-20260101T000000000Z-22222222222222222222222222222222.log");
            oldFile(folder, expired, cutoff.addSecs(-60));
            oldFile(folder, boundary, cutoff);
            oldFile(folder, "AntCut-manual.log", cutoff.addDays(-2));
            session.pruneExpired(now);
            require(!folder.exists(expired) && folder.exists(boundary) && folder.exists(firstName) &&
                    folder.exists("AntCut-manual.log"), "7 天清理边界或文件范围有误");
            session.pruneExpired(now.addDays(8));
            require(folder.exists(current) && !folder.exists(firstName), "清理误删了当前进程正在写的日志");
        }
        return 0;
    } catch (const std::exception &error) {
        qCritical("%s", error.what());
        return 1;
    }
}
