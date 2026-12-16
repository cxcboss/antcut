#include "assistantprocess.h"

#include <QFile>
#include <cerrno>
#include <csignal>
#include <cstring>
#include <fcntl.h>
#include <spawn.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>
#include <utility>

namespace {
struct Pipe {
    int fds[2] = {-1, -1};
    ~Pipe() {
        for (int fd : fds)
            if (fd >= 0)
                ::close(fd);
    }
    int take(int side) { return std::exchange(fds[side], -1); }
};

bool configurePipe(const Pipe &pipe, int parentSide) {
    return fcntl(pipe.fds[0], F_SETFD, FD_CLOEXEC) == 0 &&
           fcntl(pipe.fds[1], F_SETFD, FD_CLOEXEC) == 0 &&
           fcntl(pipe.fds[parentSide], F_SETFL, O_NONBLOCK) == 0;
}

int spawnAssistant(QByteArray path, const QProcessEnvironment &environment, const QStringList &arguments,
                   int in, int out, int err, pid_t &pid) {
    QList<QByteArray> variables;
    for (const auto &entry : environment.toStringList())
        variables.append(entry.toUtf8());
    QList<char *> env;
    for (auto &entry : variables)
        env.append(entry.data());
    env.append(nullptr);
    QList<QByteArray> encoded;
    for (const auto &argument : arguments)
        encoded.append(argument.toUtf8());
    QList<char *> args{path.data()};
    for (auto &argument : encoded)
        args.append(argument.data());
    args.append(nullptr);

    posix_spawn_file_actions_t files;
    int result = posix_spawn_file_actions_init(&files);
    if (result) return result;
    posix_spawnattr_t attributes;
    result = posix_spawnattr_init(&attributes);
    if (!result) {
        result = posix_spawnattr_setflags(&attributes, POSIX_SPAWN_CLOEXEC_DEFAULT);
        if (!result) result = posix_spawn_file_actions_adddup2(&files, in, STDIN_FILENO);
        if (!result) result = posix_spawn_file_actions_adddup2(&files, out, STDOUT_FILENO);
        if (!result) result = posix_spawn_file_actions_adddup2(&files, err, STDERR_FILENO);
        if (!result) result = posix_spawn(&pid, path.constData(), &files, &attributes, args.data(), env.data());
        posix_spawnattr_destroy(&attributes);
    }
    posix_spawn_file_actions_destroy(&files);
    return result;
}
} // namespace

AssistantProcess::AssistantProcess(QObject *parent) : QObject(parent) {
    exitTimer.setInterval(100);
    connect(&exitTimer, &QTimer::timeout, this, &AssistantProcess::checkExit);
}

AssistantProcess::~AssistantProcess() {
    kill();
    if (pid > 0)
        waitpid(pid, nullptr, WNOHANG);
    input.close();
    output.close();
    diagnostics.close();
}

void AssistantProcess::Channel::close() {
    if (fd < 0) return;
    if (notifier) notifier->setEnabled(false);
    ::close(std::exchange(fd, -1));
}

void AssistantProcess::start(const QString &program, const QProcessEnvironment &environment, const QByteArray &request,
                             const QStringList &arguments) {
    Pipe stdinPipe, stdoutPipe, stderrPipe;
    int noSignal = 1;
    if (socketpair(AF_UNIX, SOCK_STREAM, 0, stdinPipe.fds) != 0 ||
        pipe(stdoutPipe.fds) != 0 || pipe(stderrPipe.fds) != 0 ||
        !configurePipe(stdinPipe, 1) || !configurePipe(stdoutPipe, 0) || !configurePipe(stderrPipe, 0) ||
        setsockopt(stdinPipe.fds[1], SOL_SOCKET, SO_NOSIGPIPE, &noSignal, sizeof(noSignal)) != 0) {
        emit failedToStart(QString::fromLocal8Bit(strerror(errno)));
        return;
    }
    pid_t child = 0;
    const int error = spawnAssistant(QFile::encodeName(program), environment, arguments,
                                     stdinPipe.fds[0], stdoutPipe.fds[1], stderrPipe.fds[1], child);
    if (error) {
        emit failedToStart(QString::fromLocal8Bit(strerror(error)));
        return;
    }
    pid = child;
    input.fd = stdinPipe.take(1);
    output.fd = stdoutPipe.take(0);
    diagnostics.fd = stderrPipe.take(0);
    input.notifier = new QSocketNotifier(input.fd, QSocketNotifier::Write, this);
    output.notifier = new QSocketNotifier(output.fd, QSocketNotifier::Read, this);
    diagnostics.notifier = new QSocketNotifier(diagnostics.fd, QSocketNotifier::Read, this);
    connect(input.notifier, &QSocketNotifier::activated, this, &AssistantProcess::writeInput);
    connect(output.notifier, &QSocketNotifier::activated, this, [this] { drain(output, stdoutData); });
    connect(diagnostics.notifier, &QSocketNotifier::activated, this, &AssistantProcess::drainError);
    pendingInput = request;
    exitTimer.start();
    writeInput();
}

void AssistantProcess::writeInput() {
    if (input.fd < 0) return; // A late notifier cannot close a second time.
    while (inputOffset < pendingInput.size()) {
        const auto result = ::write(input.fd, pendingInput.constData() + inputOffset, pendingInput.size() - inputOffset);
        if (result > 0) {
            inputOffset += result;
            continue;
        }
        if (result < 0 && errno == EINTR) continue;
        if (result < 0 && errno == EAGAIN) return;
        break;
    }
    const bool complete = !pendingInput.isEmpty() && inputOffset == pendingInput.size();
    input.close();
    pendingInput.clear();
    emit requestPipeClosed(complete);
}

void AssistantProcess::drain(Channel &channel, QByteArray &buffer) {
    char bytes[16384];
    while (channel.fd >= 0) {
        const auto count = ::read(channel.fd, bytes, sizeof(bytes));
        if (count > 0) {
            buffer.append(bytes, count);
            continue;
        }
        if (count < 0 && errno == EINTR) continue;
        if (count < 0 && errno == EAGAIN) return;
        channel.close();
    }
}

void AssistantProcess::drainError() {
    drain(diagnostics, stderrData);
    if (!stderrData.isEmpty())
        emit readyReadStandardError();
}

void AssistantProcess::checkExit() {
    int status = 0;
    const auto child = waitpid(pid, &status, WNOHANG);
    if (child == 0 || (child < 0 && errno == EINTR)) return;
    pid = 0;
    exitTimer.stop();
    // waitpid can retire the child before the next writable notification.
    // Only a reaped child with a provably unfinished input is a short write.
    const bool incomplete = child > 0 && input.fd >= 0 && !pendingInput.isEmpty() && inputOffset < pendingInput.size();
    input.close();
    pendingInput.clear();
    if (incomplete) emit requestPipeClosed(false);
    drain(output, stdoutData);
    drainError();
    output.close();
    diagnostics.close();
    const bool exited = child > 0 && WIFEXITED(status);
    emit finished(exited ? WEXITSTATUS(status) : -1, exited ? QProcess::NormalExit : QProcess::CrashExit);
}

void AssistantProcess::terminate() {
    if (pid > 0) ::kill(pid, SIGTERM);
}

void AssistantProcess::kill() {
    if (pid > 0) ::kill(pid, SIGKILL);
}

QByteArray AssistantProcess::readAllStandardOutput() { return std::exchange(stdoutData, {}); }
QByteArray AssistantProcess::readAllStandardError() { return std::exchange(stderrData, {}); }
