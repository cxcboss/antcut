#include "exportselection.h"
#include "common.h"
#include <QStandardPaths>

namespace {
QString timeLabel(qint64 milliseconds) {
    const auto seconds = milliseconds / 1000;
    auto label = QStringLiteral("%1m%2").arg(seconds / 60, 2, 10, QChar('0')).arg(seconds % 60, 2, 10, QChar('0'));
    if (milliseconds % 1000 != 0) label += QStringLiteral(".%1").arg(milliseconds % 1000, 3, 10, QChar('0'));
    return label + 's';
}

QString capture(const QString &instruction, const QString &pattern) {
    return QRegularExpression(pattern).match(instruction).captured(1).trimmed();
}
}

QJsonObject ExportSelection::range(const QJsonObject &document, const QJsonObject &requested) {
    const auto clips = document["clips"].toArray();
    const auto duration = endOf(clips);
    const auto start = requested["inMs"].toInteger(requested["startMs"].toInteger());
    const auto end = requested["outMs"].toInteger(requested["endMs"].toInteger(duration));
    require(start >= 0 && end <= duration && start < end, "导出区间超出时间线或没有长度");
    require(std::any_of(clips.begin(), clips.end(), [start, end](const QJsonValue &entry) {
        const auto clip = entry.toObject();
        const auto at = clip["startMs"].toInteger();
        return !clip["disabled"].toBool() && at < end && at + clip["durationMs"].toInteger() > start;
    }), "导出区间没有启用的片段");
    return {{"inMs", start}, {"outMs", end}};
}

QString ExportSelection::name(const QJsonObject &document, const QJsonObject &range, const QString &custom,
                              const QString &pattern, int sequence) {
    auto chosen = custom.trimmed();
    const auto project = document["name"].toString(QStringLiteral("未命名项目"));
    QString part;
    if (!range.isEmpty())
        part = timeLabel(range["inMs"].toInteger()) + "-" + timeLabel(range["outMs"].toInteger());
    if (chosen.isEmpty()) chosen = pattern;
    if (chosen.isEmpty()) chosen = part.isEmpty() ? project : project + " - " + part;
    const auto number = QStringLiteral("%1").arg(sequence, 2, 10, QChar('0'));
    chosen.replace("{项目名}", project).replace("{序号}", number).replace("{片段}", part.isEmpty() ? number : part);
    if (chosen.endsWith(".mp4", Qt::CaseInsensitive)) chosen.chop(4);
    return cleanFilename(chosen);
}

QJsonObject ExportSelection::options(const QJsonObject &proposal, const QString &instruction) {
    QJsonObject result;
    if (suppressExport(instruction)) return result;
    if (!instruction.contains("导出") && !instruction.contains("成品") && !instruction.contains("输出") &&
        !instruction.contains("export", Qt::CaseInsensitive)) return result;

    auto expectedPath = capture(instruction, QStringLiteral(
        R"((?:导出到|导出至|输出到|输出在|保存到|导出目录|成品位置|放到|移到|移至|移动到)\s*[:：]?\s*[「『“"]([^」』”"\n]+)[」』”"])"));
    auto requestedPath = localPath(proposal["directory"].toVariant()).trimmed();
    if (requestedPath.isEmpty()) requestedPath = expectedPath;
    if (requestedPath.isEmpty()) {
        requestedPath = capture(instruction, QStringLiteral(
            R"((?:导出到|导出至|输出到|输出在|保存到|导出目录|成品位置|放到|移到|移至|移动到)\s*[:：]?\s*((?:/|[a-zA-Z]:[\\/])[^\s，。；]+))"));
    }
    requestedPath = QDir::fromNativeSeparators(requestedPath);
    if (!requestedPath.isEmpty() && QDir::isAbsolutePath(requestedPath) &&
        QDir::fromNativeSeparators(instruction).contains(requestedPath)) {
        result["directory"] = QDir::cleanPath(requestedPath);
    } else {
        const auto location = capture(instruction, QStringLiteral(
            R"((?:导出到|导出至|输出到|输出在|保存到|导出目录|成品位置|放到|移到|移至|移动到)\s*[:：「『“"]*\s*(桌面|下载|文稿|文档))"));
        if (!location.isEmpty()) {
            const auto kind = location == "桌面" ? QStandardPaths::DesktopLocation
                : location == "下载" ? QStandardPaths::DownloadLocation : QStandardPaths::DocumentsLocation;
            const auto folder = QStandardPaths::writableLocation(kind);
            if (!folder.isEmpty()) result["directory"] = folder;
        }
    }

    const auto named = capture(instruction, QStringLiteral(
        R"((?:导出文件名(?:用|为)?|文件名(?:用|为|叫)?|命名格式(?:用|为)?|成品(?:命名为|叫)|命名为|改名为|重命名为|改成)\s*[:：]?\s*[「『“"]([^」』”"\n]+)[」』”"])"));
    const auto proposedName = proposal["name"].toString().trimmed();
    if (!named.isEmpty()) result["name"] = named.left(180);
    else if (!proposedName.isEmpty() && (instruction.contains(proposedName) ||
             containsAny(instruction, {"命名", "文件名", "起名", "取名", "前缀", "按内容"})))
        result["name"] = proposedName.left(180);
    return result;
}
