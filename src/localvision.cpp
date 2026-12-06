#include "common.h"
#include "studio.h"
#include <QCoreApplication>
#include <QProcessEnvironment>
#include <QTimer>

void Studio::runLocalVision(const QString &key, const QString &action, std::function<void(QString)> done) {
    const QString parent = QCoreApplication::applicationDirPath();
#ifdef Q_OS_WIN
    const auto executable = parent + "/LocalVision/ollama.cjs";
#else
    QString executable;
    for (const QString &candidate :
         {parent + "/../Resources/local-vision-mac.sh", parent + "/local-vision-mac.sh"}) {
        if (QFileInfo(candidate).isFile()) {
            executable = QDir::cleanPath(candidate);
            break;
        }
    }
#endif
    if (!QFileInfo(executable).isFile()) {
        done("安装包缺少本机画面模型启动器");
        return;
    }
    if (cliWorkers.contains(key) || workers.contains(key)) {
        done("本机画面模型正在处理请求");
        return;
    }
    auto proc = new QProcess(this);
    cliWorkers.insert(key, proc);
#ifdef Q_OS_WIN
    proc->setProgram(parent + "/Helpers/node.exe");
#else
    proc->setProgram("/bin/bash");
#endif
    proc->setArguments({executable, action});
#ifndef Q_OS_WIN
    auto env = QProcessEnvironment::systemEnvironment();
    env.insert("PATH", "/opt/homebrew/bin:/usr/local/bin:/usr/bin:/bin:/usr/sbin:/sbin");
    proc->setProcessEnvironment(env);
#endif
    auto log = std::make_shared<QString>();
    connect(proc, &QProcess::readyReadStandardError, this, [this, action, proc, log] {
        auto lines = QString::fromUtf8(proc->readAllStandardError()).trimmed();
        if (lines.isEmpty())
            return;
        *log = (*log + "\n" + lines).right(1500);
        if (action == "install")
            feedback(lines.section('\n', -1).right(160));
    });
    auto delivered = std::make_shared<bool>(false);
    auto finish = [this, proc, key, done, delivered](const QString &error) {
        if (*delivered)
            return;
        *delivered = true;
        if (cliWorkers.value(key) == proc)
            cliWorkers.remove(key);
        proc->deleteLater();
        if (!shuttingDown)
            safe([&] { done(error); });
    };
    connect(proc, &QProcess::errorOccurred, this, [finish, proc](auto err) {
        if (err == QProcess::FailedToStart)
            finish(proc->errorString());
    });
    connect(proc, &QProcess::finished, this, [finish, proc, log](int code, QProcess::ExitStatus status) {
        const auto bytes = proc->readAllStandardOutput().trimmed();
        const auto result = QJsonDocument::fromJson(bytes.mid(bytes.lastIndexOf('\n') + 1)).object();
        if (code == 0 && status == QProcess::NormalExit) {
            finish({});
            return;
        }
        const auto reason = result["error"].toString(result["message"].toString());
        finish(reason.isEmpty() ? (log->isEmpty() ? "本机画面模型启动失败" : log->right(450)) : reason);
    });
    auto timer = new QTimer(proc);
    timer->setSingleShot(true);
    connect(timer, &QTimer::timeout, proc, [proc, finish] {
        proc->kill();
        finish("本机模型操作超时，可在模型连接中重试");
    });
    timer->start(action == "install" ? 60 * 60 * 1000 : 60 * 1000);
    proc->start();
}
void Studio::installLocalVision() {
    safe([&] {
        require(!cliWorkers.contains("vision/install"), "本机画面模型正在安装");
        feedback("正在准备本机画面模型，首次下载约 1.9 GB");
        runLocalVision("vision/install", "install", [this](QString error) {
            if (!error.isEmpty()) {
                failure(error);
                return;
            }
            const QString id = "local-vision";
            QJsonObject config{{"id", id},
                               {"name", "本机画面解说"},
                               {"kind", "local"},
                               {"model", "本机剪辑规划"},
                               {"vision", true},
                               {"visionModel", "qwen3-vl:2b"},
                               {"visionEndpoint", "http://127.0.0.1:11438/v1"},
                               {"builtIn", true}};
            db.put("connections", id, config);
            setActiveConnectionId(id);
            emit settingsChanged();
            feedback("本机画面模型已就绪");
        });
    });
}
