#pragma once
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
