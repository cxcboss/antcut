#pragma once

#include <QProcess>

#ifdef Q_OS_MAC
#include <QSocketNotifier>
#include <QTimer>

// Reap assistant children by PID on macOS. Their completion must not depend
// on Qt receiving the process-wide SIGCHLD notification.
class AssistantProcess final : public QObject {
    Q_OBJECT
  public:
    explicit AssistantProcess(QObject *parent);
    ~AssistantProcess() override;

    void start(const QString &program, const QProcessEnvironment &environment, const QByteArray &request,
               const QStringList &arguments = {});
    bool running() const { return pid > 0; }
    void terminate();
    void kill();
    QByteArray readAllStandardOutput();
    QByteArray readAllStandardError();

  signals:
    void failedToStart(const QString &error);
    // Local socket only; no claim that the child read it or a server received it.
    void requestPipeClosed(bool complete);
    void readyReadStandardError();
    void finished(int exitCode, QProcess::ExitStatus status);

  private:
    struct Channel {
        int fd = -1;
        QSocketNotifier *notifier = nullptr;
        void close();
    };
    void writeInput();
    void drain(Channel &channel, QByteArray &buffer);
    void drainError();
    void checkExit();

    Channel input, output, diagnostics;
    QByteArray pendingInput, stdoutData, stderrData;
    qsizetype inputOffset = 0;
    QTimer exitTimer;
    int pid = 0;
};
#else
using AssistantProcess = QProcess;
#endif
