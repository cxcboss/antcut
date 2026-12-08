#include "diagnostics.h"

#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QLoggingCategory>
#include <QMutex>
#include <QRegularExpression>
#include <QScopedValueRollback>
#include <QStandardPaths>
#include <QUuid>
#include <atomic>
#include <cstdio>

namespace Diagnostics {
namespace {
struct Sink {
    QMutex mutex;
    QString directory;
    QFile file;
    std::atomic<QtMessageHandler> previousHandler{nullptr};
};

Sink &sink() {
    static Sink state;
    return state;
}

const char *levelName(Level level) {
    switch (level) {
    case Level::Info: return "info";
    case Level::Warning: return "warning";
    case Level::Error: return "error";
    case Level::Fatal: return "fatal";
    }
    return "info";
}

QString sourceName(const char *path) {
    const auto file = QString::fromUtf8(path);
    return file.mid(qMax(file.lastIndexOf(u'/'), file.lastIndexOf(u'\\')) + 1);
}

void write(const QString &event, const QJsonObject &fields, Level level, const QString &source, int line) {
    // QFile can itself report a Qt warning when the log directory becomes unavailable.
    thread_local bool writing = false;
    if (writing) return;
    const QScopedValueRollback guard(writing, true);
    auto &state = sink();
    const QMutexLocker lock(&state.mutex);
    if (!state.file.isOpen()) return;
    QJsonObject entry{{"time", QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs)},
                      {"level", levelName(level)}, {"event", event}};
    if (!source.isEmpty()) entry["source"] = source;
    if (line > 0) entry["line"] = line;
    if (!fields.isEmpty()) entry["data"] = fields;
    auto bytes = QJsonDocument(entry).toJson(QJsonDocument::Compact);
    bytes.append('\n');
    if (state.file.write(bytes) != bytes.size() || !state.file.flush()) {
        state.file.close();
        std::fputs("AntCut: diagnostic log could not be written\n", stderr);
    }
}

QString qtReason(const QString &message) {
    if (message.contains("ReferenceError:")) return "qml_reference";
    if (message.contains("TypeError:")) return "qml_type";
    if (message.contains("Binding loop detected")) return "qml_binding_loop";
    if (message.startsWith("QQmlApplicationEngine failed to load component")) return "qml_load_failed";
    if (message.startsWith("QObject::connect:")) return "qt_signal_connection";
    return "qt_message";
}

void qtMessage(QtMsgType type, const QMessageLogContext &context, const QString &message) {
    if (type == QtWarningMsg || type == QtCriticalMsg || type == QtFatalMsg) {
        auto source = sourceName(context.file);
        int line = context.line;
        // Release Qt builds can omit QMessageLogContext. Read only the location of bundled QML.
        static const QRegularExpression qmlLocation(R"(^qrc:/ui/(?:[\w-]+/)*([\w-]+\.qml):(\d+):)");
        const auto match = qmlLocation.match(message);
        if (match.hasMatch()) {
            source = match.captured(1);
            line = match.captured(2).toInt();
        }
        const auto level = type == QtWarningMsg ? Level::Warning : type == QtCriticalMsg ? Level::Error : Level::Fatal;
        write("qt.message", {{"category", QString::fromUtf8(context.category)}, {"reason", qtReason(message)}},
              level, source, line);
    }
    if (const auto previous = sink().previousHandler.load())
        previous(type, context, message);
    else
        std::fprintf(stderr, "%s\n", qFormatLogMessage(type, context, message).toLocal8Bit().constData());
}
} // namespace

Session::Session(const QString &path) : directory(path) {
    auto &state = sink();
    {
        const QMutexLocker lock(&state.mutex);
        state.directory = directory;
        const auto started = QDateTime::currentDateTimeUtc().toString("yyyyMMdd'T'HHmmsszzz'Z'");
        const auto candidate = QString("AntCut-%1-%2.log").arg(started, QUuid::createUuid().toString(QUuid::Id128));
        state.file.setFileName(QDir(directory).filePath(candidate));
        if (directory.isEmpty() || !QDir().mkpath(directory) ||
            !state.file.open(QIODevice::WriteOnly | QIODevice::NewOnly)) {
            std::fputs("AntCut: diagnostic log could not be opened\n", stderr);
            return;
        }
        filename = candidate;
    }
    state.previousHandler.store(qInstallMessageHandler(qtMessage));
}

Session::~Session() {
    auto &state = sink();
    if (!filename.isEmpty()) qInstallMessageHandler(state.previousHandler.load());
    const QMutexLocker lock(&state.mutex);
    state.file.close();
    state.directory.clear();
}

void Session::pruneExpired(const QDateTime &now) {
    if (directory.isEmpty()) return;
    constexpr int retentionDays = 7;
    const auto cutoff = now.toUTC().addDays(-retentionDays);
    static const QRegularExpression sessionName(R"(^AntCut-\d{8}T\d{9}Z-[0-9a-f]{32}\.log$)");
    int removed = 0, failed = 0;
    const QDir folder(directory);
    for (const auto &file : folder.entryInfoList({"AntCut-*.log"}, QDir::Files | QDir::NoSymLinks)) {
        const auto modified = file.lastModified();
        if (file.fileName() == filename || !sessionName.match(file.fileName()).hasMatch() ||
            !modified.isValid() || modified.toUTC() >= cutoff) continue;
        if (QFile::remove(file.absoluteFilePath())) ++removed;
        else ++failed;
    }
    if (removed || failed)
        record("log.retention", {{"removed", removed}, {"failed", failed}}, failed ? Level::Warning : Level::Info);
}

void record(const QString &event, const QJsonObject &fields, Level level, const std::source_location &where) {
    write(event, fields, level, sourceName(where.file_name()), int(where.line()));
}

QString id(const QJsonValue &value) {
    const QUuid key(value.toString());
    return key.isNull() ? QString{} : key.toString(QUuid::WithoutBraces);
}

QString errorCode(const QString &message) {
    // Map known errors to searchable codes. The original text may contain local paths or provider data.
    QStringView reason(message);
    constexpr QStringView planPrefix(u"方案校验未通过 · ");
    if (reason.startsWith(planPrefix)) reason = reason.sliced(planPrefix.size());
    if (reason.startsWith(u"连续剪辑超出原片时长")) return "source_out_of_bounds";
    if (reason.startsWith(u"主轨重复使用了同一原片区间")) return "repeated_source_range";
    if (reason.startsWith(u"选区包含无效或重复")) return "invalid_edit_selection";
    if (reason.startsWith(u"未取得已核对的原片单人参考音色")) return "source_voice_unavailable";
    if (reason.startsWith(u"修剪范围超出素材时长") || reason.startsWith(u"返修修剪入点超出可用区间")) return "trim_out_of_bounds";
    if (reason.startsWith(u"连续剪辑超出启用的原片区间")) return "enabled_source_out_of_bounds";
    if (reason.startsWith(u"镜头太短，无法添加此转场")) return "transition_clips_too_short";
    if (reason.startsWith(u"转场需要两个相邻、启用的主轨画面") || reason.startsWith(u"切点已改变"))
        return "transition_cut_unavailable";
    if (reason == u"请输入消息") return "chat_empty";
    if (reason == u"请在首页项目助手中添加 API 连接") return "chat_credentials_require_home";
    if (reason.startsWith(u"保存失败")) return "store_error";
    if (reason.startsWith(u"方案画面长度")) return "target_duration_out_of_bounds";
    if (reason.startsWith(u"无法创建日志目录")) return "log_directory_unavailable";
    if (reason.startsWith(u"无法打开日志目录")) return "log_directory_open_failed";
    if (reason.startsWith(u"AI 助手没有返回可读结果")) return "worker_reply_invalid";
    if (reason.contains(u"需要有效的非负整数")) return "invalid_numeric_argument";
    static const QRegularExpression http(R"(^模型服务(?:返回|请求失败 ·) HTTP ([45]\d\d)(?:$| · [a-z_]+$))");
    const auto status = http.matchView(reason);
    if (status.hasMatch()) return "http_" + status.captured(1);
    if (reason.contains(u"重新关联") || reason.contains(u"原片缺失")) return "source_unavailable";
    if (reason.contains(u"超时")) return "timeout";
    if (reason.contains(u"取消") || reason.contains(u"助手进程已停止")) return "interrupted";
    return "operation_failed";
}

QString logDirectory(const QString &customLibrary) {
    if (!customLibrary.isEmpty()) return QDir(customLibrary).absoluteFilePath("logs");
#ifdef Q_OS_MAC
    return QDir::home().filePath("Library/Logs/剪辑蚁");
#else
    return QDir(QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation)).filePath("剪辑蚁/Logs");
#endif
}

QString activeDirectory() {
    auto &state = sink();
    const QMutexLocker lock(&state.mutex);
    return state.directory;
}
} // namespace Diagnostics
