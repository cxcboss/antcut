#pragma once
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QUrl>
#include <QVariant>
#include <stdexcept>
inline void require(bool ok, const QString &message) {
    if (!ok)
        throw std::runtime_error(message.toStdString());
}
inline QString localPath(const QVariant &v) {
    const QUrl url = v.toUrl();
    const QString path = url.isLocalFile() ? url.toLocalFile() : v.toString();
    if (path.isEmpty())
        return {};
    QString expanded = path.startsWith("~/") ? QDir::home().filePath(path.mid(2)) : path;
    return QDir::cleanPath(QFileInfo(expanded).absoluteFilePath());
}
inline QString cleanFilename(QString name) {
    name.replace(QRegularExpression(QStringLiteral(R"([/\\:*?"<>|\x00-\x1F])")), QStringLiteral(" "));
    name = name.simplified().left(100);
    while (name.toUtf8().size() > 200) name.chop(name.back().isLowSurrogate() ? 2 : 1);
    while (name.endsWith('.') || name.endsWith(' '))
        name.chop(1);
    static const QRegularExpression reserved(QStringLiteral(R"(^(?:CON|PRN|AUX|NUL|COM[1-9]|LPT[1-9])(?:\.|$))"),
                                              QRegularExpression::CaseInsensitiveOption);
    if (reserved.match(name).hasMatch()) name.prepend('_');
    return name.isEmpty() || name == ".." ? QStringLiteral("未命名项目") : name;
}
inline bool containsAny(const QString &s, std::initializer_list<const char *> terms) {
    for (auto k : terms)
        if (s.contains(QString::fromUtf8(k), Qt::CaseInsensitive))
            return true;
    return false;
}
inline int indexOfId(const QJsonArray &ar, const QString &id) {
    for (qsizetype i = 0; i < ar.size(); ++i)
        if (ar.at(i).toObject()["id"].toString() == id)
            return int(i);
    return -1;
}
inline QString pathKind(const QString &path) {
    QFileInfo f(path);
    if (f.isDir())
        return "directory";
    const auto ext = f.suffix().toLower();
    if (QStringList{"mp4", "mov", "m4v", "mkv", "webm", "avi", "mts", "m2ts", "mpg", "mpeg", "3gp"}.contains(
            ext))
        return "video";
    if (QStringList{"wav", "m4a", "aac", "mp3", "aif", "aiff", "flac", "ogg", "caf"}.contains(ext))
        return "audio";
    if (QStringList{"srt", "vtt"}.contains(ext))
        return "subtitle";
    if (QStringList{"png", "jpg", "jpeg", "webp", "heic", "tif", "gif"}.contains(ext))
        return "image";
    if (QStringList{"txt", "md", "json", "csv", "rtf"}.contains(ext))
        return "text";
    return "other";
}
inline qint64 endOf(const QJsonArray &clips, const QString &track = {}) {
    qint64 end = 0;
    for (auto v : clips) {
        auto c = v.toObject();
        if (track.isEmpty() || c["track"] == track)
            end = qMax(end, c["startMs"].toInteger() + c["durationMs"].toInteger());
    }
    return end;
}
inline QJsonObject without(QJsonObject o, std::initializer_list<const char *> names) {
    for (auto k : names)
        o.remove(k);
    return o;
}
inline QJsonObject jobSummary(const QJsonObject &job) {
    auto summary = without(job, {"filmBoard", "filmSources", "filmGuides", "filmOptions", "analysis", "commands", "exportDocument", "attachments", "acceptedGuides", "handling",
                         "guides", "style", "sourcePaths", "recordRequests", "focusProjects", "managerRequests",
                         "verifiedSteps", "paragraphTargets", "creativeGuideProtections", "sourceUnderstandingMultiRoleGrant",
                         "roleSkeletonAuthority","roleSkeletonDestination","roleSkeletonAccepted","roleCompositionV2OwnerGrant","sourceUnderstandingMultiRoleCommitGrant", "sourceUnderstandingMultiRoleRoute", "sourceUnderstandingMultiRoleSelection","recognizedCreativeOwner","recognizedCreativeSelectionHash","recognizedCreativeReviewHash","ordinaryWholeSubmissionConsent","homePrivateStageV2","readOnlyIntentProposalAtSend","normalDraftIntentProposalAtSend","normalDraftRoleHandoffAtSend","sourceClock16Receipt"});
    if (job["timelineRebuildTarget"].isString()) summary["projectId"] = job["timelineRebuildTarget"];
    return summary;
}

inline bool suppressExport(const QString &s) {
    return s.contains(
        QRegularExpression(QStringLiteral("(?:不必|不要|不用|无需|先不|暂不|(?<!分)别|禁止|取消|不)(?:再|自动|进行)?"
                                          "导出|只(?:存|保存)草稿|do(?:n’t|n't| not) export|no export"),
                           QRegularExpression::CaseInsensitiveOption));
}
inline bool includesPath(const QString &root, const QString &file) {
    QFileInfo origin(root), target(file);
    const auto source = origin.canonicalFilePath(), candidate = target.canonicalFilePath();
    if (source.isEmpty() || candidate.isEmpty())
        return false;
    if (source == candidate)
        return true;
    const QString rel = QDir(source).relativeFilePath(candidate);
    return origin.isDir() && !QDir::isAbsolutePath(rel) && rel != ".." && !rel.startsWith("../");
}
inline void copyStyleDimension(QJsonObject &dest, const QJsonObject &src, const QString &dim) {
    if (src.isEmpty())
        return;
    dest[dim] = src[dim];
    if (dim == "writing") {
        // Mixed styles keep the destination's cut and caption analysis, but
        // the narrator and speech examples belong to the selected writer.
        auto study = dest.value("referenceStudy").toObject();
        const auto writer = src.value("referenceStudy").toObject();
        for (auto key : {"narrative", "writingRules", "writingExample", "writingStudied"})
            study.insert(key, writer.value(key));
        if (!study.isEmpty()) {
            const auto samples = writer.value("writingStudied").toBool(true) ? writer.value("examples").toArray() : QJsonArray{};
            study["writingSamples"] = writer.value("writingSamples").toArray(samples);
            dest["referenceStudy"] = study;
        } else dest.remove("referenceStudy");
        for (auto key : {"writingExample", "learnedWritingExample"}) {
            if (src.contains(key))
                dest[key] = src[key];
            else
                dest.remove(key);
        }
    }
    if (dim == "voice")
        for (auto key : {"voicePreset", "systemVoice", "referenceAudio", "voiceReference", "voiceModel", "ttsEndpoint",
                         "ttsConnectionId", "cloneModel"}) {
            if (src.contains(key))
                dest[key] = src[key];
            else
                dest.remove(key);
        }
    auto features = dest["features"].toObject(), theirs = src["features"].toObject();
    auto relevant = [&](const QString &key) {
        auto k = key.toLower();
        return (dim == "writing" &&
                containsAny(k, {"writing", "question", "address", "exclamation", "sentence", "vocabulary"})) ||
               (dim == "pace" && containsAny(k, {"rate", "pace", "pause"})) ||
               (dim == "voice" && containsAny(k, {"voice", "reference"}));
    };
    for (const auto &k : features.keys())
        if (relevant(k))
            features.remove(k);
    for (auto i = theirs.begin(); i != theirs.end(); ++i)
        if (relevant(i.key()))
            features[i.key()] = i.value();
    dest["features"] = features;
}
