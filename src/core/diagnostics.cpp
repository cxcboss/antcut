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
    if (reason.startsWith(u"请明确单个镜头") || reason.startsWith(u"请输入整数毫秒")) return "trim_request_unclear";
    if (reason.startsWith(u"找不到指定主轨") || reason.startsWith(u"请核对主轨") ||
        reason.startsWith(u"请选择一个主轨")) return "trim_target_unavailable";
    if (reason.startsWith(u"请单独发送修剪")) return "trim_request_context";
    if (reason.startsWith(u"预览已失效")) return "preview_expired";
    if (reason.startsWith(u"请核对缩短时长")) return "trim_out_of_bounds";
    if (reason.startsWith(u"修剪会影响") || reason.startsWith(u"片段含转场") ||
        reason.startsWith(u"修剪结果与预览")) return "trim_conflict";
    if (reason.startsWith(u"原片已变化或不可用")) return "trim_source_changed";
    if (reason.startsWith(u"请选择独立无声") || reason.startsWith(u"请选择原速独立")) return "trim_unsupported";
    if (reason.startsWith(u"连续剪辑超出原片时长")) return "source_out_of_bounds";
    if (reason.startsWith(u"主轨重复使用了同一原片区间")) return "repeated_source_range";
    if (reason.startsWith(u"选区包含无效或重复")) return "invalid_edit_selection";
    if (reason.startsWith(u"未取得已核对的原片单人参考音色")) return "source_voice_unavailable";
    if (reason.startsWith(u"修剪范围超出素材时长") || reason.startsWith(u"返修修剪入点超出可用区间")) return "trim_out_of_bounds";
    if (reason.startsWith(u"连续剪辑超出启用的原片区间")) return "enabled_source_out_of_bounds";
    // Fixed internal authorization failures, never the raw owner/provider text.
    if (reason.startsWith(u"本轮未授权新增音频或全片混音") ||
        reason.startsWith(u"派生音频操作超出本轮授权") ||
        reason.startsWith(u"本轮未授权全片混音") ||
        reason.startsWith(u"本轮未授权新增库音频"))
        return "audio_authority_denied";
    if (reason.startsWith(u"模型未返回可执行的时间线剪辑指令") || reason == emptyPlanNotice())
        return "empty_timeline_plan";
    if (reason.startsWith(u"已保留原有镜头，本轮没有可执行的修改")) return "film_no_edits";
    if (reason.startsWith(u"连接测试收到回复，但未返回有效的 JSON 确认")) return "connection_reply_not_json";
    if (reason.startsWith(u"模型回复缺少可读取的 JSON 对象")) return "plan_reply_not_json";
    if (reason.startsWith(u"每次最多向项目助手查询两项记录")) return "plan_lookup_limit";
    if (reason.startsWith(u"模型返回的剪辑指令 commands")) return "plan_commands_invalid";
    if (reason.startsWith(u"每条剪辑指令须为对象")) return "plan_command_type_missing";
    if (reason.startsWith(u"模型返回的剪辑指令须包含 reply")) return "plan_reply_missing";
    if (reason.startsWith(u"验收回复须直接核对已保存草稿")) return "completion_lookup_not_allowed";
    if (reason.startsWith(u"验收回复须提供 completionCheck")) return "completion_check_missing";
    if (reason.startsWith(u"completionCheck.status 须为")) return "completion_status_invalid";
    if (reason.startsWith(u"completionCheck.summary 须说明")) return "completion_summary_missing";
    if (reason.startsWith(u"completionCheck.status 为 needsChanges")) return "completion_commands_inconsistent";
    if (reason.startsWith(u"没有取得可核对的验收结果") || reason.startsWith(u"验收回复须包含 completionCheck"))
        return "completion_result_invalid";
    if (reason.startsWith(u"验收时未发现本轮已保存的时间线修改")) return "completion_no_saved_edit";
    if (reason.startsWith(u"剪辑要求还未全部达到，草稿已保存")) return "completion_unmet";
    if (reason.startsWith(u"未知编辑操作") || reason.startsWith(u"收到未知编辑操作")) return "unknown_edit_operation";
    if (reason.startsWith(u"模型指定了不存在的片段") || reason.startsWith(u"方案引用了已移除或不存在的片段"))
        return "invalid_clip_reference";
    if (reason.startsWith(u"没有可核对的素材画面")) return "missing_visual_evidence";
    if (reason.startsWith(u"这次要求剪出一条片子") || reason.startsWith(u"本轮要求剪选镜头")) return "missing_picture_edit";
    if (reason.startsWith(u"重剪任务只能编辑当前草稿")) return "unrelated_rebuild_command";
    if (reason.startsWith(u"连贯旁白需要提供分行字幕") || reason.startsWith(u"需要提交整段 narrate"))
        return "invalid_narration_plan";
    if (reason.startsWith(u"贴纸与计划不符") || reason.startsWith(u"物品标注与计划不符") ||
        reason.startsWith(u"已保存的贴纸数量") || reason.startsWith(u"未找到本轮调整的贴纸") ||
        reason.startsWith(u"无法确认本轮贴纸编号")) return "film_sticker_mismatch";
    if (reason.startsWith(u"有转场未保存到指定切点")) return "film_transition_mismatch";
    if (reason.startsWith(u"无法确认本轮效果范围")) return "film_effect_scope_invalid";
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
    if (reason.startsWith(u"未能抽取当前片段内的画面") || reason.startsWith(u"无法读取视频、图片或音频"))
        return "source_decode_failed";
    if (reason.startsWith(u"无法编码画面")) return "frame_encode_failed";
    if (reason.startsWith(u"本机画面模型安装失败")) return "local_vision_install_failed";
    if (reason.startsWith(u"缺少本机画面识别组件")) return "local_vision_unavailable";
    if (reason.startsWith(u"视觉模型回复不完整或无法确认")) return "vision_reply_incomplete";
    if (reason.startsWith(u"视觉模型返回的描述与抽帧数量不符") ||
        reason.startsWith(u"视觉模型未描述全部抽帧") ||
        reason.startsWith(u"视觉模型未按抽帧顺序返回有效描述") ||
        reason.startsWith(u"画面识别重试后仍未返回对应的描述"))
        return "vision_observation_invalid";
    if (reason.startsWith(u"本机模型没有返回可用的画面观察") || reason.startsWith(u"本机模型缺少单帧描述") ||
        reason.startsWith(u"本机画面模型没能生成可用的描述"))
        return "local_vision_no_observation";
    if (reason.startsWith(u"主画面须在原位置安全缩短")) return "unsafe_main_trim";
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
