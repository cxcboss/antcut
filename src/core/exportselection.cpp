#include "exportselection.h"
#include "edits.h"
#include "common.h"
#include "timelinegapguard.h"
#include "media/generatedgraphics.h"
#include "media/stickers.h"
#include <QHash>
#include <QSet>
#include <QStandardPaths>
#include <algorithm>
#include <cmath>

namespace {
// Keep sums and Qt/renderer conversions within exact JSON integer range.
constexpr qint64 maxRecoveryTime = (qint64(1) << 53) - 1;
bool omitted(const QJsonValue &value) {
    return value.isUndefined() || value.isNull();
}
qint64 recoveryTime(const QJsonValue &value, qint64 fallback = -1) {
    if (omitted(value))
        return fallback;
    const auto result = value.toInteger(-1);
    return result >= 0 && result <= maxRecoveryTime ? result : -1;
}
bool recoveryNumber(const QJsonValue &value, double lower, double upper) {
    if (omitted(value))
        return true; // Match the renderer's legacy default.
    const auto n = value.toDouble();
    return value.isDouble() && std::isfinite(n) && n >= lower && n <= upper;
}
bool recoveryDimension(const QJsonValue &value) {
    if (omitted(value))
        return true;
    const auto n = value.toInteger(-1);
    // Legacy renderers both round an odd integral canvas down to even.
    return n >= 2 && n <= 8192;
}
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

bool ExportSelection::absoluteMediaPath(const QString &path) {
    if (path.isEmpty() || path.contains(QChar(u'\0')))
        return false;
    const auto local = QDir::fromNativeSeparators(path);
#ifdef Q_OS_WIN
    // Keep qualified drive/UNC roots. Check the tail before QFileInfo can
    // open or interpret a DOS device name, even under an ordinary drive root.
    static const QRegularExpression drive(
        QStringLiteral(R"(^(?:(?://\?/)?[A-Za-z]:|//\?/Volume\{[0-9A-Fa-f-]{36}\})/([^:]+)$)"));
    static const QRegularExpression share(
        QStringLiteral(R"(^(?://\?/UNC/|//)(?![.?]+/)[^/:]+/[^/:]+/([^:]+)$)"),
        QRegularExpression::CaseInsensitiveOption);
    auto match = drive.match(local);
    if (!match.hasMatch())
        match = share.match(local);
    if (!match.hasMatch())
        return false;
    // Same device set as HomePrivateStage::safeWinLeaf, including suffixes.
    static const QRegularExpression reserved(QStringLiteral(
        "^(CON|PRN|AUX|NUL|CLOCK\\$|CONIN\\$|CONOUT\\$|COM[1-9\u00b9\u00b2\u00b3]|LPT[1-9\u00b9\u00b2\u00b3])$"),
        QRegularExpression::CaseInsensitiveOption);
    const auto tail = match.captured(1).split('/', Qt::KeepEmptyParts);
    for (const auto &part : tail) {
        if (part.isEmpty() || part.size() > 255 || part.endsWith('.') || part.endsWith(' ') ||
            reserved.match(part.section('.', 0, 0).trimmed()).hasMatch())
            return false;
        for (const auto c : part)
            if (c.unicode() < 32 || QStringLiteral("<>:\"/\\|?*").contains(c))
                return false;
    }
    return true;
#else
    return local.startsWith('/') && !local.endsWith('/');
#endif
}

bool ExportSelection::recoverableSnapshot(const QJsonObject &snapshot) {
    const auto assetsValue = snapshot.value("assets");
    const auto clipsValue = snapshot.value("clips");
    const auto rangeValue = snapshot.value("exportRange");
    if (snapshot.value("id").toString().isEmpty() || snapshot.value("internalTimelineDraft").toBool() ||
        !clipsValue.isArray() || (!omitted(assetsValue) && !assetsValue.isArray()) ||
        (!omitted(rangeValue) && !rangeValue.isObject()) ||
        !recoveryDimension(snapshot.value("width")) || !recoveryDimension(snapshot.value("height")) ||
        !recoveryNumber(snapshot.value("fps"), 1, 120))
        return false;
    QHash<QString, QJsonObject> assets;
    for (const auto entry : assetsValue.toArray()) {
        const auto asset = entry.toObject();
        const auto id = asset.value("id").toString();
        if (!entry.isObject() || id.isEmpty() || assets.contains(id) || asset.value("kind").toString().isEmpty() ||
            asset.value("path").toString().isEmpty())
            return false;
        assets.insert(id, asset);
    }
    QSet<QString> ids, renderable;
    bool anyEnabled = false;
    try {
        for (const auto entry : clipsValue.toArray()) {
            const auto clip = entry.toObject();
            const auto id = clip.value("id").toString();
            const auto track = clip.value("track").toString();
            const auto disabled = clip.value("disabled");
            const auto start = recoveryTime(clip.value("startMs"));
            const auto duration = recoveryTime(clip.value("durationMs"));
            const auto in = recoveryTime(clip.value("inMs"), 0);
            const auto speed = clip.value("speed");
            const auto explicitSourceDuration = clip.value("sourceDurationMs");
            if (!entry.isObject() || id.isEmpty() || ids.contains(id) || start < 0 || duration <= 0 || in < 0 ||
                TimelineGap::checkedEnd(start, duration) > maxRecoveryTime ||
                (!omitted(disabled) && !disabled.isBool()) || !recoveryNumber(clip.value("opacity"), 0, 1) ||
                !recoveryNumber(clip.value("volume"), 0, 4) || !recoveryNumber(speed, .01, 100) ||
                (!omitted(explicitSourceDuration) && recoveryTime(explicitSourceDuration) <= 0))
                return false;
            for (const auto key : {"fadeInMs", "fadeOutMs", "audioFadeInMs", "audioFadeOutMs"})
                if (recoveryTime(clip.value(key), 0) < 0)
                    return false;
            ids.insert(id);

            const auto assetRef = clip.value("assetId");
            const auto assetId = assetRef.toString();
            if ((!omitted(assetRef) && !assetRef.isString()) || (!assetId.isEmpty() && !assets.contains(assetId)))
                return false;
            bool contributes = true;
            if (track == "subtitle") {
                const auto text = clip.value("text");
                if (!omitted(text) && !text.isString())
                    return false;
                contributes = !text.toString().trimmed().isEmpty();
            } else if (track == "sticker") {
                const auto sticker = clip.value("stickerId").toString();
                if (!Sticker::find(sticker))
                    return false;
                if (sticker == "generated")
                    GeneratedGraphics::validate(clip.value("graphic").toObject());
            } else {
                if (track != "video" && track != "audio" && track != "voice")
                    return false;
                const auto asset = assets.value(assetId);
                const auto kind = asset.value("kind").toString();
                // The same media/track pairing as Edit::addMedia, with a
                // lexical path only: no existence or metadata/decoder probe.
                const bool compatible = track == "video" ? kind == "video" || kind == "image"
                                                         : kind == "audio" || kind == "video";
                if (!compatible || !absoluteMediaPath(asset.value("path").toString()))
                    return false;
                if (kind != "image") {
                    const auto fallback = qMax<qint64>(1, qRound64(duration * speed.toDouble(1)));
                    const auto sourceDuration = recoveryTime(explicitSourceDuration, fallback);
                    const auto available = recoveryTime(asset.value("durationMs"), 0);
                    if (sourceDuration <= 0 || available < 0)
                        return false;
                    const auto sourceEnd = TimelineGap::checkedEnd(in, sourceDuration);
                    // Existing detached/stem audio accepts a 50 ms recorded
                    // duration discrepancy; file/track truth remains unknown.
                    if (sourceEnd > maxRecoveryTime || (available && (in >= available || sourceEnd > available + 50)))
                        return false;
                    const auto hasAudio = asset.value("hasAudio");
                    if (track != "video" && hasAudio.isBool() && !hasAudio.toBool())
                        contributes = false;
                }
            }
            if (!disabled.toBool()) {
                anyEnabled = true;
                if (contributes)
                    renderable.insert(id);
            }
        }
        // Reuse the normal export's trim/interval admission after the raw
        // clip geometry is safe. Never correct or replace the saved snapshot.
        auto rendered = snapshot;
        Edit::trimFilmTail(rendered);
        const auto savedRange = rangeValue.toObject();
        const auto filmEnd = Edit::filmEnd(rendered);
        // Whole-film export has always allowed a positive black timeline
        // when every track is hidden. The work-range entry has no such path.
        if (savedRange.isEmpty() && !anyEnabled)
            return filmEnd > 0;
        if (renderable.isEmpty())
            return false;
        const auto in = recoveryTime(savedRange.value("inMs"), 0);
        const auto out = recoveryTime(savedRange.value("outMs"), filmEnd);
        if (in < 0 || out <= in)
            return false;
        const auto selected = range(rendered, {{"inMs", in}, {"outMs", out}});
        const auto first = selected.value("inMs").toInteger(), last = selected.value("outMs").toInteger();
        const auto clips = rendered.value("clips").toArray();
        return std::any_of(clips.begin(), clips.end(), [&](const QJsonValue &entry) {
            const auto clip = entry.toObject();
            const auto start = clip.value("startMs").toInteger();
            return renderable.contains(clip.value("id").toString()) && start < last &&
                   TimelineGap::checkedEnd(start, clip.value("durationMs").toInteger()) > first;
        });
    } catch (const std::runtime_error &) {
        return false;
    }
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
