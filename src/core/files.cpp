#include "files.h"
#include "analysisinput.h"
#include "sourceanalysis.h"
#include "common.h"
#include "media/mediaengine.h"
#include "store.h"
#include <QFile>
#include <QSet>
#include <QTextStream>
#include <algorithm>

QStringList collectFiles(const QStringList &paths, bool videosOnly) {
    QStringList results;
    QSet<QString> dirs, files;
    std::function<void(const QString &)> visit = [&](const QString &path) {
        QFileInfo f(path);
        if (!f.exists())
            return;
        const QString real = f.canonicalFilePath();
        if (f.isDir()) {
            if (dirs.contains(real) || f.isSymLink())
                return;
            dirs.insert(real);
            for (const auto &entry :
                 QDir(real).entryInfoList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Readable,
                                          QDir::Name | QDir::DirsFirst | QDir::IgnoreCase)) {
                if (entry.isSymLink() && !includesPath(real, entry.absoluteFilePath()))
                    continue;
                if (entry.isDir() &&
                    (entry.fileName() == "剪辑成片" || entry.fileName().startsWith('.') || entry.isBundle()))
                    continue;
                visit(entry.absoluteFilePath());
            }
            return;
        }
        if (!f.isFile() || files.contains(real) || (videosOnly && pathKind(real) != "video"))
            return;
        files.insert(real);
        results << real;
    };
    for (const auto &p : paths)
        visit(p);
    return results;
}
QJsonArray probeFiles(const QStringList &paths, const QString &cacheRoot, QStringList &errors,
                      const std::function<void(int, const QString &)> &reading) {
    QJsonArray out;
    QDir().mkpath(cacheRoot + "/covers");
    int completed = 0;
    for (const auto &p : paths) {
        QFileInfo info(p);
        if (reading) reading(completed++, info.fileName());
        if (!info.isFile() || !info.isReadable()) {
            errors << info.fileName() + " 无法读取";
            continue;
        }
        auto kind = pathKind(p);
        QJsonObject a;
        if (kind == "video" || kind == "audio" || kind == "image") {
            a = MediaEngine::probe(p);
            if (a.contains("error") ||
                ((kind == "video" || kind == "audio") && (a["durationMs"].toInteger() <= 0))) {
                errors << info.fileName() + " 解码失败";
                continue;
            }
        }
        if (!a.contains("kind") || a["kind"].toString().isEmpty())
            a["kind"] = kind;
        a["id"] = newId();
        a["imported"] = true;
        a["name"] = info.fileName();
        a["path"] = info.canonicalFilePath();
        a["size"] = info.size();
        const auto signature = analysisFileSignature(p);
        const auto digest = SourceAnalysis::fileDigest(p, signature);
        if (digest.isEmpty()) {
            errors << info.fileName() + " 读取期间发生变化或无法读取";
            continue;
        }
        a["contentId"] = digest;
        a["contentSignature"] = signature;
        if (a["kind"] == "video" || a["kind"] == "image") {
            // Do not reuse a pre-policy image that may still contain source text tags.
            auto cover = cacheRoot + "/covers/" + digest + "-v2.png";
            if (QFileInfo::exists(cover) || MediaEngine::thumbnail(p, cover))
                a["thumbnail"] = QUrl::fromLocalFile(cover).toString();
        }
        if (a["kind"] == "video" || a["kind"] == "audio") {
            auto art = MediaEngine::timelineArtwork(p, cacheRoot + "/timeline");
            for (auto it = art.begin(); it != art.end(); ++it)
                a[it.key()] = it.value();
        }
        // Preview generation can coincide with a filesystem metadata update.
        // Do not persist a stale stamp or adopt a different file at this path.
        const auto finalSignature = analysisFileSignature(p);
        if (signature != finalSignature) {
            if (SourceAnalysis::fileDigest(p, finalSignature) != digest) {
                errors << info.fileName() + " 生成预览期间文件发生变化或无法读取";
                continue;
            }
            a["contentSignature"] = finalSignature;
        }
        out.append(a);
    }
    return out;
}
QJsonArray readSubtitles(const QString &path) {
    QFile f(path);
    require(f.open(QIODevice::ReadOnly), "无法打开字幕");
    require(f.size() < 24 * 1024 * 1024, "字幕文件过大");
    QString data = QString::fromUtf8(f.readAll()).replace("\r\n", "\n").replace('\r', '\n');
    if (data.startsWith(QChar(0xfeff)))
        data.remove(0, 1);
    const QRegularExpression timing(
        R"((?:(\d+):)?(\d{1,2}):(\d{2})[,.](\d{1,3})\s*-->\s*(?:(\d+):)?(\d{1,2}):(\d{2})[,.](\d{1,3}))");
    QJsonArray out;
    for (const auto &block : data.split(QRegularExpression("\n[ \t]*\n"), Qt::SkipEmptyParts)) {
        auto match = timing.match(block);
        if (!match.hasMatch())
            continue;
        auto ms = [&](int i) {
            return (match.captured(i).toLongLong() * 3600 + match.captured(i + 1).toLongLong() * 60 +
                    match.captured(i + 2).toLongLong()) *
                       1000 +
                   match.captured(i + 3).leftJustified(3, '0').toInt();
        };
        int nl = block.indexOf('\n', match.capturedEnd());
        if (nl < 0)
            continue;
        QString text = block.mid(nl + 1).trimmed();
        auto s = ms(1), e = ms(5);
        if (e > s && !text.isEmpty())
            out.append(QJsonObject{{"startMs", s}, {"durationMs", e - s}, {"text", text}});
    }
    return out;
}
QString freeExportPath(const QString &directory, const QString &name) {
    QDir dir(directory);
    auto base = cleanFilename(name);
    QString result = dir.filePath(base + ".mp4");
    for (int i = 2; QFileInfo::exists(result) || QFileInfo(result).isSymLink(); ++i)
        result = dir.filePath(base + QString(" (%1).mp4").arg(i));
    return result;
}
