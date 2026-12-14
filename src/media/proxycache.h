#pragma once
#include <QDir>
#include <QFile>
#include <QtEndian>

// Older releases atomically published completed MP4s without recording their stat
// in SQLite. Check their top-level boxes without reading or decoding the video.
inline bool completeProxyContainer(const QString &path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return false;
    const qint64 total = file.size();
    bool format = false, movie = false, data = false;
    for (int boxes = 0; file.pos() < total && boxes < 128; ++boxes) {
        const qint64 offset = file.pos();
        char header[8];
        if (file.read(header, sizeof header) != sizeof header) return false;
        quint64 size = qFromBigEndian<quint32>(header);
        const QByteArrayView type(header + 4, 4);
        if (size == 1) {
            char extended[8];
            if (file.read(extended, sizeof extended) != sizeof extended) return false;
            size = qFromBigEndian<quint64>(extended);
        } else if (size == 0) {
            size = quint64(total - offset);
        }
        if (size < quint64(file.pos() - offset) || size > quint64(total - offset)) return false;
        const bool hasPayload = size > quint64(file.pos() - offset);
        if (type == "ftyp") format |= hasPayload;
        if (type == "moov") movie |= hasPayload;
        if (type == "mdat") data |= hasPayload;
        if (!file.seek(offset + qint64(size))) return false;
    }
    return file.pos() == total && format && movie && data;
}

#ifdef Q_OS_WIN
namespace WindowsPreviewCache {
inline QString target(const QString &cache, const QString &hash) {
    return QDir(cache).filePath(QStringLiteral("proxy-windows-v2/") + hash + QStringLiteral(".mp4"));
}
enum class Generation { Current, Retired, Unknown };
// SQLite stores absolute addresses made by the cache, not arbitrary export
// paths. Compare lexical addresses only: no stat on old or absent volumes.
inline Generation generation(const QString &cache, const QString &address) {
    if (cache.isEmpty() || address.size() < 69 || !address.endsWith(QStringLiteral(".mp4")))
        return Generation::Unknown;
    const auto hash = address.mid(address.size() - 68, 64);
    for (const QChar c : hash) {
        const auto u = c.unicode();
        if (!((u >= '0' && u <= '9') || (u >= 'a' && u <= 'f'))) return Generation::Unknown;
    }
    if (address == target(cache, hash)) return Generation::Current;
    if (address == QDir(cache).filePath(QStringLiteral("proxy-windows-v1/") + hash + QStringLiteral(".mp4")))
        return Generation::Retired;
    return Generation::Unknown;
}
} // namespace WindowsPreviewCache
#endif
