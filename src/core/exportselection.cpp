#include "exportselection.h"
#include "edits.h"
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
    const auto duration = Edit::filmEnd(document);
    const auto start = requested["inMs"].toInteger(requested["startMs"].toInteger());
    const auto end = qMin(duration, requested["outMs"].toInteger(requested["endMs"].toInteger(duration)));
    require(start >= 0 && start < end, "导出范围没有成片内容");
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
    if (chosen.isEmpty()) chosen = part.isEmpty() ? "{项目名}" : "{项目名} - {片段}";
    const auto number = QStringLiteral("%1").arg(sequence, 2, 10, QChar('0'));
    static const QRegularExpression tokens(QStringLiteral(R"(\{(项目名|序号|片段)\})"));
    const auto patternText = chosen;
    chosen.clear();
    qsizetype offset = 0;
    auto matches = tokens.globalMatch(patternText);
    while (matches.hasNext()) {
        const auto m = matches.next();
        chosen += patternText.mid(offset, m.capturedStart() - offset);
        chosen += m.captured(1) == "项目名" ? project : m.captured(1) == "片段" && !part.isEmpty() ? part : number;
        offset = m.capturedEnd();
    }
    chosen += patternText.mid(offset);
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
    if (expectedPath.isEmpty()) {
        expectedPath = capture(instruction, QStringLiteral(
            R"((?:导出到|导出至|输出到|输出在|保存到|导出目录|成品位置|放到|移到|移至|移动到)\s*[:：]?\s*((?:file://|~/|/|[a-zA-Z]:[\\/])[^\s，。；]+))"));
    }
    const auto proposed = proposal["directory"].toString().trimmed();
    const auto explicitDirectory = QDir::isAbsolutePath(expectedPath) || expectedPath.startsWith("~/") ||
                                   QUrl(expectedPath).isLocalFile();
    const auto destination = localPath(expectedPath);
    if (explicitDirectory && (proposed.isEmpty() || QDir(localPath(proposed)) == QDir(destination))) {
        result["directory"] = destination;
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
