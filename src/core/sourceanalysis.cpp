#include "sourceanalysis.h"
#include "analysisinput.h"
#include <QCryptographicHash>
#include <QFile>
#include <QJsonDocument>
#include <QMap>
#include <algorithm>

QString SourceAnalysis::fileDigest(const QString &path, const QString &signature) {
    QFile file(path);
    QCryptographicHash hash(QCryptographicHash::Sha256);
    if (signature.isEmpty() || signature != analysisFileSignature(path) || !file.open(QIODevice::ReadOnly) ||
        !hash.addData(&file) || file.error() != QFileDevice::NoError || signature != analysisFileSignature(path)) return {};
    return QString::fromLatin1(hash.result().toHex());
}

namespace {
QJsonObject scoped(QJsonObject data, const QJsonArray &available, const QJsonArray &ranges) {
    const auto observations = data["segments"].toArray();
    QJsonArray segments;
    for (const auto &range : ranges) {
        const auto start = range.toObject()["startMs"].toInteger(), end = range.toObject()["endMs"].toInteger();
        if (!std::any_of(available.begin(), available.end(), [&](const QJsonValue &v) {
                return v.toObject()["startMs"].toInteger() <= start && v.toObject()["endMs"].toInteger() >= end;
            })) return {};
        const auto before = segments.size();
        for (const auto &entry : observations) {
            auto s = entry.toObject();
            const auto sample = s["sampleMs"].toInteger(-1);
            if (sample < start || sample >= end || sample < s["startMs"].toInteger() || sample >= s["endMs"].toInteger() ||
                (s["description"].toString().trimmed().isEmpty() && s["ocr"].toArray().isEmpty())) continue;
            s["startMs"] = qMax(start, s["startMs"].toInteger());
            s["endMs"] = qMin(end, s["endMs"].toInteger());
            segments.append(s);
        }
        if (segments.size() == before) return {};
    }
    if (available != ranges) {
        data.remove("audio"); // Local speech and speaker estimates must belong to exactly the requested intervals.
        data.remove("title");
        data.remove("summary");
    }
    data["segments"] = segments;
    return data;
}
}

QJsonObject SourceAnalysis::identify(const QString &directory, const QString &path, const QString &signature,
                                     const QJsonArray &ranges) {
    const auto digest = fileDigest(path, signature);
    if (digest.isEmpty()) return {};
    QJsonObject result{{"digest", digest}, {"path", path}, {"signature", signature}, {"ranges", ranges}};
    try {
        Store db(directory, Store::Access::ReadOnly);
        if (db.count("sourceAnalysis/" + digest)) return result;
        const auto currentPath = QFileInfo(path).canonicalFilePath();
        const auto sizePrefix = signature.section('/', 0, 0) + '/';
        QHash<QString, QString> checked;
        db.visitNewest("analysisIndex", [&](const QString &key, const QJsonObject &link) {
            const auto sig = link["signature"].toString();
            if (link.contains("contentId") || !sig.startsWith(sizePrefix)) return true;
            const auto sep = key.lastIndexOf("|[");
            if (sep < 0) return true;
            const auto available = QJsonDocument::fromJson(key.mid(sep + 1).toUtf8()).array();
            // Legacy keys contain an unescaped path. Only accept an existing file with the exact saved signature.
            for (auto at = key.indexOf('|'); at >= 0 && at < sep; at = key.indexOf('|', at + 1)) {
                const auto old = key.left(at);
                if (analysisFileSignature(old) != sig) continue;
                if (!checked.contains(old)) checked[old] = old == currentPath ? digest : fileDigest(old, sig);
                if (checked[old] != digest) continue;
                const auto data = scoped(db.get("analysisData", link["ref"].toString()), available, ranges);
                if (data.isEmpty()) continue;
                result["legacy"] = data;
                return false;
            }
            return true;
        });
    } catch (const std::exception &) {
        result["error"] = "index_read_failed";
    }
    return result;
}

QJsonObject SourceAnalysis::lookup(Store &db, const QString &digest, const QJsonArray &ranges) {
    QJsonObject found;
    db.visitNewest("sourceAnalysis/" + digest, [&](const QString &, const QJsonObject &link) {
        found = scoped(db.get("analysisData", link["ref"].toString()), link["ranges"].toArray(), ranges);
        return found.isEmpty();
    });
    return found;
}

QJsonArray SourceAnalysis::reuseSamples(Store &db, const QString &digest, QJsonArray &missing, const QJsonObject &legacy) {
    QMap<qint64, QJsonObject> windows;
    for (const auto &v : missing) windows.insert(v.toObject()["startMs"].toInteger(), v.toObject());
    QMap<qint64, QJsonObject> found;
    const auto collect = [&](const QJsonObject &data) {
        for (const auto &v : data["segments"].toArray()) {
            auto frame = v.toObject();
            const auto t = frame["sampleMs"].toInteger(-1);
            auto it = windows.upperBound(t);
            if (it == windows.begin()) continue;
            --it;
            const auto end = it.value()["endMs"].toInteger();
            if (t >= end || t < frame["startMs"].toInteger() || t >= frame["endMs"].toInteger() ||
                (frame["description"].toString().trimmed().isEmpty() && frame["ocr"].toArray().isEmpty())) continue;
            frame["startMs"] = qMax(it.key(), frame["startMs"].toInteger());
            frame["endMs"] = qMin(end, frame["endMs"].toInteger());
            found.insert(it.key(), frame);
            windows.erase(it);
            if (windows.isEmpty()) break;
        }
    };
    db.visitNewest("sourceAnalysis/" + digest, [&](const QString &, const QJsonObject &link) {
        collect(db.get("analysisData", link["ref"].toString()));
        return !windows.isEmpty();
    });
    if (!windows.isEmpty()) collect(legacy);
    missing = {};
    for (const auto &frame : std::as_const(windows)) missing.append(frame);
    QJsonArray result;
    for (const auto &frame : std::as_const(found)) result.append(frame);
    return result;
}

QString SourceAnalysis::save(Store &db, const QString &digest, const QJsonArray &ranges, const QJsonObject &data,
                             const QString &pathIndex, const QString &signature, bool publish, bool refresh) {
    const auto bytes = QJsonDocument(data).toJson(QJsonDocument::Compact);
    const auto ref = digest + "/" + QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex());
    db.transaction([&] {
        if (db.get("analysisData", ref).isEmpty()) db.put("analysisData", ref, data);
        db.put("analysisIndex", pathIndex, {{"ref", ref}, {"signature", signature}, {"contentId", digest}});
        if (!publish) return;
        const auto space = "sourceAnalysis/" + digest;
        const auto key = QString::fromUtf8(QJsonDocument(ranges).toJson(QJsonDocument::Compact));
        if (refresh) {
            // Manual recognition covers the entire original. Retain job snapshots and replace current observations.
            QStringList obsolete;
            db.visitNewest(space, [&](const QString &id, const QJsonObject &) { obsolete.append(id); return true; });
            for (const auto &id : obsolete) db.erase(space, id);
        } else db.erase(space, key);
        db.put(space, key, {{"ref", ref}, {"ranges", ranges}});
    });
    return ref;
}
