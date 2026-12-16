#include "media/mediaengine.h"
#include "studio.h"
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QProcess>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTimer>
#include <csignal>
#include <stdexcept>
#include <unistd.h>

namespace {
void insist(bool pass, const QString &message) {
    if (!pass)
        throw std::runtime_error(message.toStdString());
}
void wait(Studio &s, const QString &why, std::function<bool()> ready, int seconds = 160) {
    QElapsedTimer elapsed;
    elapsed.start();
    while (!ready()) {
        insist(elapsed.elapsed() < seconds * 1000, "超时 " + why + " " + s.status());
        insist(s.error().isEmpty(), s.error());
        for (auto item : s.jobs())
            if (item.toMap()["status"] == "failed")
                throw std::runtime_error(item.toMap()["error"].toString().toStdString());
        QEventLoop events;
        QTimer::singleShot(18, &events, &QEventLoop::quit);
        events.exec();
    }
}
QVariantList track(const Studio &s, const QString &kind) {
    QVariantList r;
    for (auto v : s.project()["clips"].toList())
        if (v.toMap()["track"] == kind)
            r << v;
    return r;
}
void report(const QString &file, const QJsonObject &obj) {
    QSaveFile f(file);
    insist(f.open(QIODevice::WriteOnly), f.errorString());
    f.write(QJsonDocument(obj).toJson());
    insist(f.commit(), f.errorString());
}
void runChild(const QStringList &args, bool crash) {
    QProcess p;
    p.setProgram(QCoreApplication::applicationFilePath());
    p.setArguments(args);
    p.start();
    insist(p.waitForStarted(), p.errorString());
    insist(p.waitForFinished(240000), "子进程超时");
    if (crash)
        insist(p.exitStatus() == QProcess::CrashExit,
               "未能模拟进程异常终止：" + QString::fromUtf8(p.readAllStandardError()));
    else
        insist(p.exitStatus() == QProcess::NormalExit && p.exitCode() == 0,
               QString::fromUtf8(p.readAllStandardError()));
}
void testProjectOrdering() {
    QTemporaryDir area;
    insist(area.isValid(), "无法创建排序测试资料库");
    QString a, b, c;
    {
        MediaEngine media;
        Studio studio(area.path(), &media);
        studio.newProject("A");
        a = studio.project()["id"].toString();
        studio.newProject("B");
        b = studio.project()["id"].toString();
        studio.newProject("C");
        c = studio.project()["id"].toString();
        studio.goHome();
        studio.perform("setProjectSort", {{"mode", "name"}});
        studio.perform("reorderProjects", {{"projectIds", QVariantList{c, a}}});
        insist(studio.error().isEmpty(), studio.error());
    }
    {
        MediaEngine media;
        Studio studio(area.path(), &media);
        const QStringList ordered{c, b, a};
        insist(studio.projectSortMode() == "manual" && studio.manualProjectOrder() == ordered,
               "新建 Studio 后未恢复自定义排序，或改变了筛选掉的项目位置");
        studio.perform("reorderProjects", {{"projectIds", QVariantList{a, a}}});
        insist(!studio.error().isEmpty() && studio.manualProjectOrder() == ordered, "重复的项目参与了排序");
        studio.clearError();
        studio.perform("trashProject", {{"projectId", b}});
        studio.perform("reorderProjects", {{"projectIds", QVariantList{a, b}}});
        insist(!studio.error().isEmpty() && studio.manualProjectOrder() == ordered, "已删除的项目参与了排序");
    }
}
} // namespace
int main(int argc, char **argv) {
    QGuiApplication app(argc, argv);
    app.setQuitOnLastWindowClosed(false);
    try {
        const auto args = app.arguments();
        if (args == QStringList{args.first(), "--project-order"}) {
            testProjectOrdering();
            qInfo("项目排序通过重新打开、筛选位置保留以及无效排序校验");
            return 0;
        }
        if (args.size() == 1) {
            testProjectOrdering();
            QTemporaryDir area;
            insist(area.isValid(), "无法创建工作区");
            auto ffmpeg = QStandardPaths::findExecutable("ffmpeg");
            if (ffmpeg.isEmpty())
                return 77;
            auto src = area.filePath("原片.mp4"), lib = area.filePath("library"),
                 flag = area.filePath("checkpoint.json"), out = area.filePath("恢复成片.mp4");
            insist(QProcess::execute(ffmpeg, {"-v", "error", "-f", "lavfi", "-i",
                                              "testsrc2=size=320x240:rate=24:duration=7", "-an", "-c:v",
                                              "libx264", "-pix_fmt", "yuv420p", src}) == 0,
                   "源片生成失败");
            runChild({"--kill", lib, src, flag}, true);
            insist(QFileInfo::exists(flag), "未写入崩溃点");
            runChild({"--recover", lib, out, flag}, false);
            qInfo("强制终止后成功恢复已提交旁白、保留手剪、继续导出");
            return 0;
        }
        insist(args.size() == 5, "需要模式、资料库、输入或输出、标记路径");
        const auto mode = args[1], lib = args[2], path = args[3], flag = args[4];
        MediaEngine media;
        Studio studio(lib, &media);
        studio.resumeAfterOpen();
        if (mode == "--kill")
            studio.saveStyle({{"id", "plain"}, {"voicePreset", "system"}});
        if (mode == "--recover") {
            QFile marker(flag);
            insist(marker.open(QIODevice::ReadOnly), "找不到保存标记");
            auto want = QJsonDocument::fromJson(marker.readAll()).object();
            insist(studio.project().isEmpty(), "重新启动时应显示项目管理");
            studio.openProject(want["project"].toString());
            insist(studio.project()["id"].toString() == want["project"].toString(), "草稿未恢复");
            insist(!studio.jobs().isEmpty() && studio.jobs().first().toMap()["status"] == "paused",
                   "重启后任务必须等待用户明确继续");
            studio.retryJob(studio.jobs().first().toMap()["id"].toString());
            insist(studio.error().isEmpty(),studio.error());
            wait(studio, "恢复任务", [&] {
                return !studio.jobs().isEmpty() && studio.jobs().first().toMap()["status"] == "completed";
            });
            auto voice = track(studio, "voice");
            int surviving = 0;
            for (auto x : voice)
                if (x.toMap()["id"].toString() == want["voice"].toString())
                    ++surviving;
            insist(surviving == 1 && voice.size() == 2 && track(studio, "video").size() == 2 &&
                       track(studio, "subtitle").size() == 2,
                   "恢复后片段重复或丢失");
            studio.exportTo(QUrl::fromLocalFile(path));
            insist(!studio.exportTasks().isEmpty() && studio.exportTasks().first().toMap()["status"] == "running",
                   "导出列表没有显示正在导出的任务");
            wait(studio, "恢复后的导出", [&] { return QFileInfo::exists(path) && !media.exporting(); });
            insist(studio.exportTasks().first().toMap()["status"] == "completed",
                   "导出列表没有记录完成状态");
            return 0;
        }
        if (mode == "--finish-sample") {
            for (const auto &entry : studio.projects()) {
                const auto row = entry.toMap();
                if (row["name"] == "蛙趣送包裹 · Mac 试剪") {
                    studio.openProject(row["id"].toString());
                    break;
                }
            }
            insist(studio.project()["name"] == "蛙趣送包裹 · Mac 试剪", "试剪草稿没有打开");
            const auto pid = studio.project()["id"].toString();
            QVariantMap active;
            for (auto v : studio.jobs()) {
                auto job = v.toMap();
                if (job["projectId"] == pid && job["connectionId"] == "local-vision") {
                    active = job;
                    break;
                }
            }
            insist(!active.isEmpty(), "没有等待中的本机画面解说任务");
            auto id = active["id"].toString();
            if (active["status"] == "failed" || active["status"] == "paused")
                studio.retryJob(id);
            wait(
                studio, "本机画面解说",
                [&] {
                    for (auto v : studio.jobs()) {
                        auto j = v.toMap();
                        if (j["id"] == id)
                            return j["status"] == "completed";
                    }
                    return false;
                },
                1100);
            insist(!track(studio, "voice").isEmpty() &&
                       track(studio, "subtitle").size() == track(studio, "voice").size(),
                   "旁白与字幕未对齐");
            studio.exportTo(QUrl::fromLocalFile(flag));
            wait(studio, "样片导出", [&] { return QFileInfo::exists(flag) && !media.exporting(); }, 240);
            qInfo().noquote() << "项目" << pid << "旁白和字幕" << track(studio, "voice").size() << "输出"
                              << flag;
            for (auto v : track(studio, "subtitle")) {
                auto c = v.toMap();
                qInfo().noquote() << c["startMs"].toInt() << c["durationMs"].toInt() << c["text"].toString();
            }
            return 0;
        }
        const bool fresh = mode == "--clean-sample";
        const bool visual = mode == "--sample-vision" || fresh;
        const bool sample = mode == "--sample" || visual;
        insist(sample || mode == "--kill", "未知模式");
        if (visual) {
            studio.installLocalVision();
            wait(studio, "本机模型", [&] { return studio.activeConnectionId() == "local-vision"; }, 900);
        }
        if (fresh) {
            // Keep our earlier acceptance runs separately so the sample opens with one coherent conversation.
            const QString oldId = studio.project()["id"].toString();
            if (studio.project()["name"] == "蛙趣送包裹 · Mac 试剪" &&
                oldId == qEnvironmentVariable("ANT_QA_PROJECT")) {
                int humanSteps = 0;
                for (const auto &x : studio.history())
                    if (x.toMap()["actor"] != "AI")
                        ++humanSteps;
                if (humanSteps == 2) {
                    studio.perform("rename", {{"name", "蛙趣送包裹 · 开发试剪记录"}});
                    studio.perform("trashProject", {{"projectId", oldId}});
                }
            }
            studio.goHome();
        }
        bool reuse = false;
        if (sample && studio.project()["name"] == "蛙趣送包裹 · Mac 试剪") {
            for (auto v : studio.assets())
                if (v.toMap()["path"].toString() == path)
                    reuse = true;
        }
        if (reuse) {
            if (!track(studio, "voice").isEmpty())
                studio.undoRound();
        } else {
            studio.newProject(sample ? "蛙趣送包裹 · Mac 试剪" : "崩溃恢复");
            studio.importUrls({QUrl::fromLocalFile(path)});
            wait(studio, "导入真实素材", [&] { return track(studio, "video").size() == 1; });
            auto clip = track(studio, "video").first().toMap();
            const auto at = sample ? qint64(9000) : qint64(3500);
            insist(clip["durationMs"].toLongLong() > at, "样片太短");
            studio.perform("split", {{"clipId", clip["id"]}, {"atMs", at}});
        }
        const auto pid = studio.project()["id"].toString();
        const int previousCount = studio.jobs().size();
        if (!sample) {
            QObject::connect(&studio, &Studio::projectChanged, &app, [&] {
                auto voces = track(studio, "voice");
                if (voces.isEmpty())
                    return;
                // Kill after the edit has been durably acknowledged but before its job cursor advances.
                report(flag, {{"project", pid}, {"voice", voces.first().toMap()["id"].toString()}});
                ::kill(::getpid(), SIGKILL);
            });
        }
        studio.send(sample ? "根据这段游戏录屏的画面配自然的普通话旁白和同步字幕。"
                           : "配旁白和同步字幕。开头旁白说「开始测试」，后半段旁白说「继续送件」。");
        wait(
            studio, "旁白与字幕",
            [&] {
                return studio.jobs().size() > previousCount &&
                       studio.jobs().first().toMap()["status"] == "completed";
            },
            600);
        if (sample) {
            insist(!track(studio, "voice").isEmpty() &&
                       track(studio, "subtitle").size() == track(studio, "voice").size(),
                   "没有生成配套的旁白与字幕");
            studio.exportTo(QUrl::fromLocalFile(flag));
            wait(studio, "样片导出", [&] { return QFileInfo::exists(flag) && !media.exporting(); }, 240);
            qInfo().noquote() << "项目" << pid << "字幕和配音" << track(studio, "voice").size() << "输出"
                              << flag;
            for (auto x : track(studio, "subtitle"))
                qInfo().noquote() << x.toMap()["text"].toString();
            return 0;
        }
        return 3;
    } catch (const std::exception &e) {
        qCritical().noquote() << e.what();
        return 1;
    }
}
