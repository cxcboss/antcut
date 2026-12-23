#include "common.h"
#include "stylenames.h"
#include "core/edits.h"
#include "core/connectionkeys.h"
#include "core/diagnostics.h"
#include "media/mediaengine.h"
#include "normaldraftrolepaired.h"
#include "ownerauthorityexclusive.h"
#include "rolecompositionuniverse.h"
#include "core/sourceunderstandingcatalog.h"
#include "sourceunderstandingplanproof.h"
#include "providerwholescope.h"
#include "core/sourceanalysis.h"
#include "studio.h"
#include "selectedplanusage.h"
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QElapsedTimer>
#include <QFile>
#include <QHostAddress>
#include <QJsonDocument>
#include <QProcessEnvironment>
#include <QStandardPaths>
#include <QTimer>
#include <algorithm>
#include <cmath>
#ifdef Q_OS_WIN
#include <windows.h>
#endif

namespace {
QString lockedVisionId(const QJsonObject &row) {
    const auto name = row.value("model").toString();
    return row.value("singleVisionModel")==true && row.value("kind")=="api" &&
           row.value("provider")=="generic" && row.value("vision")==true &&
           row.value("visionAuto")==false && row.value("visionModel")==name &&
           !name.isEmpty() && name==name.trimmed() && name.size()<=256 ? name : QString{};
}
namespace FlashEvidence {
const QString model=QStringLiteral("glm-4.6v-flash");
const QString base=QStringLiteral("https://open.bigmodel.cn/api/paas/v4");
const auto marker="ordinaryZhipuFlashEvidenceV1";
const auto receipt="onlineFlashReceipt";
bool sameBundleHelper(const QString &exe) {
    const auto macos=QDir(QCoreApplication::applicationDirPath()).canonicalPath();
    if(!macos.endsWith("/Contents/MacOS"))return false;
    const auto helpers=QDir::cleanPath(macos+"/../Helpers");
    const QFileInfo file(exe),dir(helpers);
    return !dir.isSymLink() && dir.isDir() && file.isFile() && file.isExecutable() &&
           !file.isSymLink() && file.canonicalFilePath()==helpers+"/AntAssistant";
}
bool validReceipt(const QJsonValue &value, int pictures) {
    const auto row=value.toObject();
    const auto requests=row.value("requests").toArray();
    if(pictures<0 || pictures>2048 || row.size()!=5 || row.value("model")!=model ||
       row.value("batchType").toInteger(-1)!=(pictures?1:2) ||
       row.value("batchCount").toInteger(-1)!=requests.size() ||
       row.value("imageCount").toInteger(-1)!=pictures ||
       requests.size()!=(pictures?(pictures+3)/4:1))return false;
    static const QRegularExpression hex(QStringLiteral(R"(\A[0-9a-f]{64}\z)"));
    QSet<QString> seen;
    int remaining=pictures;
    for(const auto &item:requests){
        const auto r=item.toObject();
        const auto digest=r.value("requestIdDigest").toString();
        const auto input=r.value("input").toInteger(-1), output=r.value("output").toInteger(-1);
        const auto n=qMin(4,remaining);
        const auto cached=r.value("cached");
        if(r.size()!=(cached.isUndefined()?5:6) || !hex.match(digest).hasMatch() || seen.contains(digest) ||
           input<1 || input>131072 || output<1 || output>32768 ||
           r.value("total").toInteger(-1)!=input+output || r.value("imageCount").toInteger(-1)!=n ||
           (!cached.isUndefined()&&(cached.toInteger(-1)<0||cached.toInteger(-1)>input)))return false;
        seen.insert(digest);remaining-=n;
    }
    return remaining==0;
}
// Matches the existing numeric diagnostic; only called on a validated receipt.
QString receiptSetHash(const QJsonObject &receipt) {
    QByteArray joined;
    for(const auto &item:receipt.value("requests").toArray())
        joined+=item.toObject().value("requestIdDigest").toString().toLatin1();
    return joined.isEmpty() ? QString{} :
        QString::fromLatin1(QCryptographicHash::hash(joined,QCryptographicHash::Sha256).toHex());
}
} // namespace FlashEvidence

bool voiceOnly(const QVariantList &dimensions) {
    return dimensions.size() == 1 && dimensions.first().toString() == "voice";
}
bool needsVisualReference(const QList<QUrl> &urls) {
    return std::any_of(urls.begin(), urls.end(), [](const QUrl &url) {
        const auto kind = pathKind(url.toLocalFile());
        return kind == "video" || kind == "image";
    });
}
double median(QVector<double> values) {
    if (values.isEmpty())
        return 0;
    std::sort(values.begin(), values.end());
    const auto at = values.size() / 2;
    return (values[(values.size() - 1) / 2] + values[at]) / 2;
}

void learnWritingTraits(QJsonObject &features, const QStringList &lines) {
    int questions = 0, exclamations = 0, addresses = 0;
    for (const auto &line : lines) {
        questions += line.count(u'？') + line.count(u'?');
        exclamations += line.count(u'！') + line.count(u'!');
        addresses += line.count(u'你');
    }
    const auto count = qMax<qsizetype>(1, lines.size());
    features["questionStyle"] = questions * 3 >= count;
    features["exclamationStyle"] = exclamations * 2 >= count;
    features["addressStyle"] = addresses * 2 >= count;
}

QJsonObject timelineCaptionLook(const QJsonObject &clip, int shortEdge) {
    QJsonObject look{
        {"fontSize", qMax(14, qRound(shortEdge * .048))},
        {"color", "#ffffff"}, {"outlineEnabled", false}, {"bold", true},
        {"backplate", true}, {"verticalAlign", "bottom"}
    };
    for (const auto *key : Edit::captionAppearanceKeys)
        if (clip.contains(key))
            look[key] = clip[key];
    if (shortEdge > 0) {
        if (!look.contains("fontSizeRatio"))
            look["fontSizeRatio"] = look["fontSize"].toDouble() / shortEdge;
        if (look["outlineEnabled"].toBool() && !look.contains("outlineWidthRatio")) {
            look["outlineWidth"] = look["outlineWidth"].toDouble(3);
            look["outlineColor"] = look["outlineColor"].toString("#000000");
            look["outlineWidthRatio"] = look["outlineWidth"].toDouble() / shortEdge;
        }
    }
    return look;
}

QString projectStyleTitle(const QJsonObject &project, const QJsonObject &document, const QVector<QJsonObject> &clips) {
    auto title = project["name"].toString(document["name"].toString()).trimmed();
    static const QRegularExpression generic(QStringLiteral("^(?:未命名|新建)(?:(?:项目|草稿)|(?:\\s*\\d+)?$)"));
    static const QRegularExpression meaningful(QStringLiteral("[\\p{L}\\p{N}]"));
    if (meaningful.match(title).hasMatch() && !generic.match(title).hasMatch())
        return title + "风格";

    QHash<QString, qint64> videoDuration;
    for (const auto &clip : clips)
        if (clip["track"] == "video")
            videoDuration[clip["assetId"].toString()] += clip["durationMs"].toInteger();
    qint64 longest = 0;
    for (const auto &entry : document["assets"].toArray()) {
        const auto asset = entry.toObject();
        const auto duration = videoDuration.value(asset["id"].toString());
        if (duration <= longest)
            continue;
        const QFileInfo file(asset["path"].toString());
        auto candidate = asset["name"].toString().trimmed();
        if (candidate == file.fileName() || candidate.isEmpty())
            candidate = file.completeBaseName();
        if (meaningful.match(candidate).hasMatch() && !generic.match(candidate).hasMatch()) {
            title = candidate.left(40).trimmed();
            longest = duration;
        }
    }
    if (longest > 0)
        return title + "风格";

    static const QRegularExpression clause(QStringLiteral("^[^，。！？、,.!?\\n]{1,18}"));
    for (const auto &clip : clips) {
        if (clip["track"] != "subtitle")
            continue;
        const auto text = clip["text"].toString().trimmed();
        const auto start = meaningful.match(text);
        if (!start.hasMatch())
            continue;
        const auto excerpt = clause.match(text.mid(start.capturedStart())).captured().trimmed();
        if (!excerpt.isEmpty())
            return excerpt + "风格";
    }
    return "当前项目风格";
}
}

QString Studio::outputDirectory() const {
    return prefs["outputDirectory"].toString();
}
void Studio::setOutputDirectory(const QString &value) {
    perform("setOutputDirectory", {{"path", value}});
}
void Studio::setPreviewQuality(const QString &value) {
    safe([&] {
        require(QStringList{"480", "720", "original"}.contains(value), "这个预览画质不可用");
        if (previewQuality() == value)
            return;
        prefs["previewQuality"] = value;
        db.put("app", "preferences", prefs);
        media->setPreviewLimit(value == "480" ? 854 : value == "720" ? 1280 : 0);
        media->setTimeline(current, true, media->preparingTimeline());
        emit settingsChanged();
    });
}
void Studio::setSpeechMode(const QString &value) {
    safe([&] {
        require(value == "performance" || value == "fast", "这个语音模式不可用");
        if (speechMode() == value)
            return;
        prefs["speechMode"] = value;
        db.put("app", "preferences", prefs);
        emit settingsChanged();
    });
}
QJsonObject Studio::connectionConfig(QString id) const {
    if (id.isEmpty())
        id = activeConnectionId();
    auto c = db.get("connections", id);
    require(!c.isEmpty(), "AI 连接已删除，请重新选择");
    for (const auto &field : {"models", "savedModels", "recentModels", "visionModels", "catalogError", "lastTest", "lastReply", "lastError"})
        c.remove(field);
    if (c["hasKey"].toBool() && c["authMode"] != "official" && c["kind"] != "codex") {
        const auto key = ConnectionKeys::read(directory, id);
        require(!key.isEmpty(), "请在「模型设置」编辑此连接，补填一次 API Key 后保存");
        c["apiKey"] = key;
    }
    return c;
}
QString Studio::chatModel(const QString &id, bool management, const QString &projectId) const {
    const auto registered = db.get("connections", id);
    if (registered.value("singleVisionModel")==true) return lockedVisionId(registered);
    const auto choices = prefs[management ? "managerModelChoices" : "editorModelChoices"].toObject();
    if (!management) {
        const auto pid = projectId.isEmpty() ? current["id"].toString() : projectId;
        const auto route = prefs["editorProjectRoutes"].toObject().value(pid).toObject();
        const auto specific = route["models"].toObject().value(id);
        if (specific.isString()) return specific.toString();
    }
    return choices[id].toString(db.get("connections", id)["model"].toString());
}
QJsonObject Studio::styleConfig(QString id) const {
    if (id.isEmpty()) id = activeStyleId();
    if (id == "none") return {};
    auto style = db.get("styles", id);
    if (style.isEmpty())
        style = db.get("styles", "plain");
    const auto source = style;
    for (const QString &dim : {"writing", "pace", "voice"}) {
        auto other = db.get("styles", source[dim + "StyleId"].toString());
        if (other.isEmpty())
            continue;
        copyStyleDimension(style, other, dim);
    }
    return style;
}
QJsonObject Studio::learnProjectStyle(const QString &projectId, const QString &requestedName, bool save) {
    const auto document = db.get("documents", projectId);
    require(!document.isEmpty(), "找不到要学习的项目");
    const auto metadata = db.get("projects", projectId);
    auto name = requestedName.trimmed();
    QVector<QJsonObject> clips;
    for (const auto &entry : document["clips"].toArray()) {
        const auto clip = entry.toObject();
        if (!clip["disabled"].toBool() && clip["durationMs"].toInteger() > 0 &&
            (clip["track"] != "video" || clip["opacity"].toDouble(1) > 0))
            clips.append(clip);
    }
    require(!clips.isEmpty(), "当前时间线没有启用的片段，加入剪好的内容后即可学习风格。");
    std::stable_sort(clips.begin(), clips.end(), [](const QJsonObject &a, const QJsonObject &b) {
        return a["startMs"].toInteger() < b["startMs"].toInteger();
    });
    if (name.isEmpty())
        name = projectStyleTitle(metadata, document, clips);
    const QString baseName = name;
    QSet<QString> usedNames;
    for (const auto &entry : db.list("styles"))
        usedNames.insert(entry.toObject()["name"].toString());
    for (int suffix = 2; usedNames.contains(name); ++suffix)
        name = QStringLiteral("%1 %2").arg(baseName).arg(suffix);

    const int shortEdge = qMin(document["width"].toInt(1920), document["height"].toInt(1080));
    QVector<double> shotLengths, shotSpeeds, captionLengths, captionGaps, videoGaps;
    QHash<QString, QVector<double>> levels;
    QHash<QString, double> voiceUse;
    QHash<QByteArray, double> looks;
    QSet<QString> captionsRead, spokenRead, audioEffects;
    QStringList captions, spoken;
    QSet<QString> audibleAssets;
    for (const auto &entry : document["assets"].toArray()) {
        const auto asset = entry.toObject();
        if (asset["hasAudio"].toBool())
            audibleAssets.insert(asset["id"].toString());
    }
    double captionEnd = -1, videoEnd = -1, voiceDuration = 0;
    int mutedSource = 0, alteredVideo = 0, fadedAudio = 0, voiceUnits = 0;
    for (const auto &clip : clips) {
        const QString track = clip["track"].toString();
        const double start = clip["startMs"].toDouble() / 1000;
        const double duration = clip["durationMs"].toDouble() / 1000;
        const QString text = clip["text"].toString().trimmed();
        if (track == "subtitle") {
            if (text.isEmpty())
                continue;
            const auto look = timelineCaptionLook(clip, shortEdge);
            looks[QJsonDocument(look).toJson(QJsonDocument::Compact)] += duration;
            captionLengths.append(duration);
            if (captionEnd >= 0 && start > captionEnd)
                captionGaps.append(start - captionEnd);
            captionEnd = qMax(captionEnd, start + duration);
            if (!captionsRead.contains(text)) {
                captionsRead.insert(text);
                captions.append(text);
            }
            continue;
        }
        if (track == "video") {
            shotLengths.append(duration);
            shotSpeeds.append(clip["speed"].toDouble(1));
            if (videoEnd >= 0 && start > videoEnd)
                videoGaps.append(start - videoEnd);
            videoEnd = qMax(videoEnd, start + duration);
            if (clip.contains("look") || clip.contains("rotation") || clip.contains("scaleX") ||
                clip.contains("scaleY") || clip.contains("positionX") || clip.contains("positionY"))
                ++alteredVideo;
            if (clip["audioDetached"].toBool() || !audibleAssets.contains(clip["assetId"].toString()))
                continue;
        }
        const double volume = clip["volume"].toDouble(1);
        if (volume <= 0) {
            if (track == "video") ++mutedSource;
            continue;
        }
        levels[track].append(volume);
        if (clip["audioFadeInMs"].toInteger() > 0 || clip["audioFadeOutMs"].toInteger() > 0)
            ++fadedAudio;
        for (const auto &effect : clip["audioEffects"].toArray())
            if (effect.isString())
                audioEffects.insert(effect.toString());
        if (track != "voice")
            continue;
        if (!clip["speechChoice"].toString().isEmpty())
            voiceUse[clip["speechChoice"].toString()] += duration;
        if (!text.isEmpty()) {
            voiceDuration += duration;
            if (!spokenRead.contains(text)) {
                spokenRead.insert(text);
                spoken.append(text);
                for (const auto ch : text)
                    voiceUnits += ch.isLetterOrNumber() ? 1 : 0;
            }
        }
    }

    QStringList summary, notes, beats;
    QJsonObject style{{"id", newId()}, {"name", name}};
    QJsonObject features;
    if (!shotLengths.isEmpty()) {
        const auto [shortest, longest] = std::minmax_element(shotLengths.begin(), shotLengths.end());
        notes << QStringLiteral("镜头：%1 段，单段中位时长 %2 秒，范围 %3–%4 秒。")
                     .arg(shotLengths.size()).arg(median(shotLengths), 0, 'f', 2)
                     .arg(*shortest, 0, 'f', 2).arg(*longest, 0, 'f', 2);
        if (std::any_of(shotSpeeds.begin(), shotSpeeds.end(), [](double speed) {
                return qAbs(speed - 1) > .005;
            })) {
            const auto [slowest, fastest] = std::minmax_element(shotSpeeds.begin(), shotSpeeds.end());
            notes << QStringLiteral("画面变速：%1–%2 倍。").arg(*slowest, 0, 'f', 2).arg(*fastest, 0, 'f', 2);
        }
        if (!videoGaps.isEmpty())
            notes << QStringLiteral("镜头间有 %1 处留白，中位时长 %2 秒。")
                         .arg(videoGaps.size()).arg(median(videoGaps), 0, 'f', 2);
        if (alteredVideo)
            notes << QStringLiteral("%1 段画面使用了调色或变换。").arg(alteredVideo);
        beats << QStringLiteral("镜头中位时长 %1 秒").arg(median(shotLengths), 0, 'f', 2);
        summary << "镜头节奏";
    }
    if (!looks.isEmpty()) {
        const auto selected = std::max_element(looks.keyValueBegin(), looks.keyValueEnd(), [](const auto &a, const auto &b) {
            return a.second == b.second ? a.first > b.first : a.second < b.second;
        });
        style["captionStyle"] = QJsonDocument::fromJson((*selected).first).object();
        notes << QStringLiteral("字幕：%1 条，单条中位时长 %2 秒，%3 组外观。")
                     .arg(captionLengths.size()).arg(median(captionLengths), 0, 'f', 2).arg(looks.size());
        if (!captionGaps.isEmpty())
            notes << QStringLiteral("字幕间隔中位时长 %1 秒。").arg(median(captionGaps), 0, 'f', 2);
        summary << "字幕样式";
    }
    const auto examples = captions.isEmpty() ? spoken : captions;
    if (!examples.isEmpty()) {
        const auto example = examples.join(u'\n').left(4000);
        style["learnedWritingExample"] = example;
        int characters = 0;
        for (const auto &line : examples)
            for (const auto ch : line)
                characters += ch.isLetterOrNumber() ? 1 : 0;
        const auto average = qRound(double(characters) / examples.size());
        learnWritingTraits(features, examples);
        style["writing"] = QStringLiteral("%1，每条约 %2 字。").arg(average < 16 ? "短句" : "长句").arg(average);
        summary << "文案";
    }
    for (const auto &track : QStringList{"video", "audio", "voice"}) {
        const auto samples = levels.value(track);
        if (samples.isEmpty())
            continue;
        const QString label = track == "video" ? "视频原声" : track == "audio" ? "独立音频" : "配音";
        notes << QStringLiteral("%1：%2 段，片段增益中位值 %3 dB。")
                     .arg(label).arg(samples.size()).arg(20 * std::log10(median(samples)), 0, 'f', 1);
    }
    if (mutedSource)
        notes << QStringLiteral("%1 段视频原声静音。").arg(mutedSource);
    if (fadedAudio)
        notes << QStringLiteral("%1 段应用了音频淡入或淡出。").arg(fadedAudio);
    if (!audioEffects.isEmpty()) {
        auto names = audioEffects.values();
        names.sort();
        notes << QStringLiteral("音频效果：%1。").arg(names.join("、"));
    }
    if (!levels.isEmpty() || mutedSource)
        summary << "音轨混音";
    if (voiceDuration > 0 && voiceUnits > 0) {
        const double rate = voiceUnits / voiceDuration;
        features["rateWPM"] = qBound(100, qRound(rate * 54), 300);
        beats << QStringLiteral("有词配音平均每秒约 %1 字").arg(rate, 0, 'f', 1);
    }
    style["features"] = features;
    if (!voiceUse.isEmpty()) {
        const auto selected = std::max_element(voiceUse.keyValueBegin(), voiceUse.keyValueEnd(), [](const auto &a, const auto &b) {
            return a.second == b.second ? a.first > b.first : a.second < b.second;
        });
        const auto choice = (*selected).first;
        const auto voiceStyle = choice.startsWith("style:") ? db.get("styles", choice.mid(6)) : QJsonObject{};
        if (!voiceStyle.isEmpty())
            copyStyleDimension(style, styleConfig(choice.mid(6)), "voice");
        else if (const auto option = voiceOption(choice); !option.isEmpty()) {
            style["voicePreset"] = choice;
            style["voice"] = option["name"].toString();
        }
        if (style.contains("voicePreset"))
            summary << "配音音色";
    }
    style["pace"] = beats.join("，");
    style["editNotes"] = notes.join(u'\n');
    style["learnedSummary"] = summary.isEmpty() ? QString() :
        QStringLiteral("记录了%1。").arg(summary.join("、"));
    style["version"] = 1;
    style["updatedAt"] = nowISO();
    if (save) {
        db.put("styles", style["id"].toString(), style);
        emit settingsChanged();
    }
    return style;
}
QString Studio::mentionedStyleId(const QString &prompt) const {
    QString matched;
    qsizetype longest = 0;
    for (const auto &value : db.list("styles")) {
        const auto style = value.toObject();
        const auto name = style["name"].toString();
        if (name.size() > longest && prompt.contains(name, Qt::CaseInsensitive)) {
            matched = style["id"].toString();
            longest = name.size();
        }
    }
    if (matched.isEmpty() &&
        containsAny(prompt, {"适合小孩子", "适合小朋友", "适合儿童", "儿童手工风", "儿童手作", "给小朋友看",
                             "儿童解说", "小朋友解说", "儿童讲解"}))
        matched = "kids-craft";
    return matched;
}
QStringList Studio::loadingModelConnections() const {
    QStringList ids;
    for (const auto &key : workers.keys())
        if (key.startsWith("models/")) ids << key.mid(7);
    return ids;
}
QStringList Studio::testingConnections() const {
    QStringList ids;
    for (const auto &key : workers.keys())
        if (key.startsWith("test/")) ids << key.mid(5);
    return ids;
}
bool Studio::chooseChatModel(const QString &id, const QString &model) {
    return selectChatModel(id, model, false);
}
bool Studio::selectChatModel(const QString &id, const QString &model, bool management) {
    // Direct picker choices follow the user across projects. The project
    // assistant can still explicitly configure a single project by ID.
    const bool ok = configureChatModel(id, model, management, {});
    Diagnostics::record("connection.chat_choice", {{"management",management},{"result",ok?"saved":"failed"},
        {"reason",ok?"none":"choice_rejected"}});
    return ok;
}
bool Studio::configureChatModel(const QString &id, const QString &model, bool management, const QString &projectId) {
    bool saved = false;
    safe([&] {
        auto connection = db.get("connections", id);
        const auto kind = connection["kind"].toString();
        const auto next = model.trimmed();
        require(kind == "api" || kind == "codex" || kind == "gemini" || kind == "local", "这个连接不能作为助手模型");
        require(next.size() <= 256 && (kind != "api" || !next.isEmpty()), "请输入有效的模型 ID");
        require(connection.value("singleVisionModel")!=true || next==lockedVisionId(connection), "此连接的模型已锁定");
        const bool delegatedRouteChanged=!management&&(projectId.isEmpty()||projectId==current.value("id").toString())&&
            (id!=activeConnectionId()||next!=chatModel(id,false,projectId));
        auto recent = connection["recentModels"].toVariant().toStringList();
        for (const auto &name : {chatModel(id, management, projectId), next}) {
            recent.removeAll(name);
            if (!name.isEmpty()) recent.prepend(name);
        }
        connection["recentModels"] = QJsonArray::fromStringList(recent.mid(0, 20));
        auto updated = prefs;
        const auto key = management ? "managerModelChoices" : "editorModelChoices";
        if (!management && !projectId.isEmpty() && projectId != "home") {
            require(!db.get("projects", projectId).isEmpty(), "找不到要配置的剪辑项目");
            auto routes = updated["editorProjectRoutes"].toObject();
            auto route = routes[projectId].toObject();
            auto models = route["models"].toObject();
            if (kind != "local") models[id] = next;
            route["models"] = models;
            route["connectionId"] = id;
            routes[projectId] = route;
            updated["editorProjectRoutes"] = routes;
        } else {
            // Legacy UI selections were pinned to individual projects. A
            // newer manual choice takes precedence over those old defaults.
            if (!management && projectId.isEmpty()) updated.remove("editorProjectRoutes");
            auto choices = updated[key].toObject();
            if (kind != "local") choices[id] = next;
            updated[key] = choices;
            updated[management ? "managerConnectionId" : "activeConnectionId"] = id;
        }
        db.transaction([&] {
            db.put("connections", id, connection);
            db.put("app", "preferences", updated);
        });
        if(delegatedRouteChanged){
            ++flashOriginSendGeneration;
            flashOriginRun.reset();
            revokeSelectedVoiceGainLease();
            observeMixedCompositionAuthority(true);invalidateDelegatedCreativeProofs(true);
        }
        // Default editor changes can also affect an unpinned open project.
        const auto voiceRoute=selectedVoiceGainEditorRoute();
        prefs = updated;
        if(voiceRoute!=selectedVoiceGainEditorRoute())revokeSelectedVoiceGainLease();
        observeSelectedRecognition();
        revokeNormalRole();
        observeNativeCreativeAuthorityMutation();
        saved = true;
        emit settingsChanged();
    });
    return saved;
}
bool Studio::saveChatModels(const QString &id, const QStringList &models) {
    bool saved = false;
    safe([&] {
        auto connection = db.get("connections", id);
        const auto kind = connection["kind"].toString();
        require(connection.value("singleVisionModel")!=true, "此连接的模型已锁定");
        require(kind == "api" || kind == "codex" || kind == "gemini", "这个连接由本机管理模型");
        QStringList selected;
        for (const auto &entry : models) {
            const auto name = entry.trimmed();
            require(!name.isEmpty() && name.size() <= 256, "请输入有效的模型 ID");
            if (!selected.contains(name))
                selected << name;
        }
        connection["savedModels"] = QJsonArray::fromStringList(selected);
        if (connection["model"].toString().isEmpty() && kind == "api" && !selected.isEmpty())
            connection["model"] = selected.first();
        const auto voiceRoute=selectedVoiceGainEditorRoute();
        db.put("connections", id, connection);
        if(voiceRoute!=selectedVoiceGainEditorRoute())revokeSelectedVoiceGainLease();
        observeSelectedRecognition();
        revokeNormalRole();
        observeNativeCreativeAuthorityMutation();
        emit settingsChanged();
        saved = true;
    });
    return saved;
}
void Studio::previewModels(int token, QString id, QString endpoint, QString key) {
    const auto finish = [this,token](QJsonObject result, QString error) {
        QStringList models;
        if (error.isEmpty()) {
            for (const auto &v : result.value("models").toArray()) {
                const auto name = v.toString().trimmed();
                if (!name.isEmpty() && name.size()<=256 && !name.contains(QChar::LineFeed) && !name.contains(QChar::CarriageReturn))
                    models.append(name);
            }
            models.removeDuplicates();
        }
        Diagnostics::record("connection.catalog_preview", {{"result", models.isEmpty()?"unavailable":"ready"},
            {"count",models.size()},{"reason",models.isEmpty()?"catalog_unavailable":"none"}});
        emit modelsPreviewed(token,models);
    };
    try {
        endpoint=endpoint.trimmed();
        require(connectionEndpointError(endpoint).isEmpty(),"服务地址无效");
        const auto prior=db.get("connections",id);
        require(!prior.value("singleVisionModel").toBool(),"此连接已锁定");
        key=key.trimmed();
        if (key.isEmpty() && prior.value("hasKey").toBool()) {
            require(prior.value("kind")=="api" && prior.value("endpoint")==endpoint,"请重新填写密钥");
            key=connectionConfig(id).value("apiKey").toString();
        }
        const QJsonObject cfg{{"kind","api"},{"endpoint",endpoint},{"apiKey",key}};
        launchWorker("catalogPreview/"+newId(), {{"op","models"},{"connection",cfg},{"detectVision",false}},finish);
    } catch (const std::exception &) { finish({},"unavailable"); }
}

void Studio::refreshChatModels(const QString &id) {
    safe([&] {
        if (db.get("connections",id).value("singleVisionModel")==true) return;
        const auto cfg = connectionConfig(id);
        require(cfg["kind"] == "api" || cfg["kind"] == "codex", "此连接可手动填写模型 ID");
        const QString key = "models/" + id;
        if (workers.contains(key)) return;
        launchWorker(key, {{"op","models"},{"connection",cfg},{"detectVision", cfg["kind"] == "api"}},
            [this, id, cfg](QJsonObject result, QString error) {
                emit modelCatalogChanged();
                auto row = db.get("connections", id);
                if (row.isEmpty() || row.value("singleVisionModel")==true || row.value("endpoint") != cfg.value("endpoint") ||
                    row.value("kind") != cfg.value("kind") || connectionConfig(id).value("apiKey") != cfg.value("apiKey"))
                    return;
                row["catalogError"] = error;
                if (error.isEmpty() && result["models"].isArray()) {
                    const auto models = result["models"].toArray();
                    row["models"] = models;
                    if (row["kind"] == "api" && row["model"].toString().isEmpty() && !models.isEmpty())
                        row["model"] = models.first();
                }
                if (error.isEmpty() && result["visionModels"].isArray()) {
                    const auto models = result["visionModels"].toArray();
                    row["visionModels"] = models;
                    if (!models.isEmpty() && row["visionModel"].toString().isEmpty() && row["visionAuto"].toBool(true)) {
                        const auto preferred = row["model"].toString();
                        row["visionModel"] = models.contains(preferred) ? QJsonValue(preferred) : models.first();
                        row["vision"] = true;
                    }
                }
                const auto voiceRoute=selectedVoiceGainEditorRoute();
                db.put("connections", id, row);
                if(voiceRoute!=selectedVoiceGainEditorRoute())revokeSelectedVoiceGainLease();
                observeSelectedRecognition();
                revokeNormalRole();
                observeNativeCreativeAuthorityMutation();
                emit settingsChanged();
            });
        emit modelCatalogChanged();
    });
}

QString Studio::connectionEndpointError(const QString &address) const {
    const QUrl url(address.trimmed(), QUrl::StrictMode);
    if (!url.isValid() || url.host().isEmpty() || !url.userInfo().isEmpty() || url.hasFragment())
        return QStringLiteral("请输入完整服务地址，例如 https://api.deepseek.com");
    const bool loopback = QStringList{"localhost", "127.0.0.1", "::1"}.contains(url.host().toLower());
    if (url.scheme() != "https" && !(url.scheme() == "http" && loopback))
        return QStringLiteral("远程服务需使用 HTTPS，本机服务可使用 HTTP");
    return {};
}

bool Studio::saveConnection(const QVariantMap &map) {
    bool saved = false;
    safe([&] {
        auto a = QJsonObject::fromVariantMap(map);
        QString id = a["id"].toString();
        if (id.isEmpty())
            id = newId();
        require(id != "local", "内置本机连接无需修改");
        auto c = db.get("connections", id);
        auto kind = a["kind"].toString(c["kind"].toString("api"));
        if (kind == "azure") {
            require(a["id"].toString().isEmpty() || id == "azure-speech", "请添加一个独立的 Azure Speech 连接");
            id = "azure-speech";
            c = db.get("connections", id);
        } else {
            require(id != "azure-speech", "此连接用于 Azure Speech");
        }
        const bool official = id == "codex-official";
        if (official)
            require(kind == "codex", "此连接使用官方 Codex 运行时");
        require(QStringList{"codex", "gemini", "api", "fish", "azure"}.contains(kind), "不支持的连接类型");
        for (const QString &k :
             {"name", "endpoint", "model", "visionModel", "ttsEndpoint", "ttsModel", "voice", "cliPath", "provider"})
            if (a.contains(k) && (!official || k == "model" || k == "cliPath" || k == "visionModel"))
                c[k] = a[k].toString().trimmed();
        const auto previous = db.get("connections", id);
        if (previous["kind"] != kind) {
            if (kind == "gemini" && a["apiKey"].toString().isEmpty()) c["authMode"] = "official";
            else c.remove("authMode");
        }
        if (!a["apiKey"].toString().trimmed().isEmpty()) c.remove("authMode");
        const bool changedService = previous["endpoint"] != c["endpoint"] || previous["kind"] != kind;
        if (changedService) {
            for (const auto &field : {"models", "recentModels", "visionModels", "catalogError"}) c.remove(field);
            if (!a.contains("visionModel")) {
                c.remove("visionModel");
                c.remove("vision");
            }
        }
        if (kind == "fish" && c["endpoint"].toString().isEmpty())
            c["endpoint"] = "https://api.fish.audio";
        if (a.contains("vision"))
            c["vision"] = a["vision"].toBool();
        if (a.contains("visionAuto"))
            c["visionAuto"] = a["visionAuto"].toBool();
        if (kind == "api" || kind == "fish") {
            const auto error = connectionEndpointError(c["endpoint"].toString());
            require(error.isEmpty(), error);
            require(c["model"].toString().size() <= 256, "请输入有效的模型 ID");
        }
        QString key = a["apiKey"].toString();
        if (a.contains("singleVisionModel") || previous.value("singleVisionModel")==true) {
#ifdef Q_OS_MACOS
            const bool alreadyLocked = previous.value("singleVisionModel")==true;
            require(a.value("singleVisionModel")==true && (previous.isEmpty() || alreadyLocked) &&
                    kind=="api" && c.value("provider")=="generic", "单模型仅用于新建通用 API");
            if (alreadyLocked)
                require(!lockedVisionId(previous).isEmpty() && c.value("model")==previous.value("model") &&
                        c.value("endpoint")==previous.value("endpoint") && key.trimmed().isEmpty(),
                        "更换地址、型号或密钥需新建连接");
            const QUrl endpoint(c.value("endpoint").toString(), QUrl::StrictMode);
            const auto model = c.value("model").toString();
            require(endpoint.scheme()=="https" && !endpoint.hasQuery() && !model.isEmpty() &&
                    a.value("vision")==true && a.value("visionAuto")==false && a.value("visionModel")==model,
                    "请指定 HTTPS 地址和唯一视觉模型");
            c["kind"] = kind;
            require(alreadyLocked ? previous.value("hasKey")==true :
                    (!key.isEmpty() && key.size()<=4096 && std::all_of(key.cbegin(), key.cend(), [](QChar c) {
                       return c.unicode()>=33 && c.unicode()<=126;
                    })), "请填写有效的 API Key");
            if (endpoint.host().compare("open.bigmodel.cn", Qt::CaseInsensitive)==0 ||
                model.compare(FlashEvidence::model, Qt::CaseInsensitive)==0)
                require(c.value("endpoint")==FlashEvidence::base && model==FlashEvidence::model,
                        "请核对智谱普通接口地址及视觉型号");
            c["singleVisionModel"] = true;
            c["visionModel"] = model;
            c["vision"] = true;
            c["visionAuto"] = false;
            for (const auto field : {"models","visionModels","catalogError","recentModels","savedModels"}) c.remove(field);
#else
            require(false, "此连接选项仅在 macOS 可用");
#endif
        }
        if (previous["hasKey"].toBool() && key.trimmed().isEmpty() && !c["endpoint"].toString().isEmpty()) {
            const QUrl prior(previous["endpoint"].toString()), next(c["endpoint"].toString());
            const auto priorPort = prior.port(prior.scheme() == "https" ? 443 : 80);
            const auto nextPort = next.port(next.scheme() == "https" ? 443 : 80);
            require(prior.host() == next.host() && prior.scheme() == next.scheme() && priorPort == nextPort,
                    "更换服务地址后，请重新填写该服务的 API Key");
        }
        if (kind == "azure") {
            const QUrl endpoint(c["endpoint"].toString(), QUrl::StrictMode);
            const QString host = endpoint.host().toLower();
            static const QRegularExpression azureHost(
                QStringLiteral(R"(^[a-z0-9-]+\.(tts\.speech\.(microsoft\.com|azure\.cn)|cognitiveservices\.azure\.(com|cn))$)"));
            require(endpoint.scheme() == "https" && endpoint.userInfo().isEmpty() && !endpoint.hasFragment() &&
                        !endpoint.hasQuery() && endpoint.port() < 0 && azureHost.match(host).hasMatch(),
                    "请输入 Azure Speech 的 HTTPS 资源地址");
            require(!key.trimmed().isEmpty() || c["hasKey"].toBool(), "请填写 Azure Speech 资源密钥");
        }
        if (!key.trimmed().isEmpty() && !official) {
            if(id==activeConnectionId())invalidateDelegatedCreativeProofs(true);
            if(!selectedVoiceGainSelectionLease.isEmpty()&&id==activeConnectionId())revokeSelectedVoiceGainLease();
            ConnectionKeys::write(directory, id, key.trimmed());
            if(id==activeConnectionId()){observeSelectedRecognition(true);observeMixedCompositionAuthority(true);}
            // Check the actual key immediately, even if a later registry write throws.
            revokeNormalRole();
            observeNativeCreativeAuthorityMutation();
            c["hasKey"] = true;
        }
        if (c["name"].toString().isEmpty())
            c["name"] = kind;
        c["id"] = id;
        c["kind"] = kind;
        const auto voiceRoute=selectedVoiceGainEditorRoute();
        db.put("connections", id, c);
        if(voiceRoute!=selectedVoiceGainEditorRoute())revokeSelectedVoiceGainLease();
        observeSelectedRecognition();
        revokeNormalRole();
        observeNativeCreativeAuthorityMutation();
        if(id==activeConnectionId()&&(previous.value("endpoint")!=c.value("endpoint")||
           previous.value("model")!=c.value("model")||previous.value("kind")!=c.value("kind")||!key.trimmed().isEmpty()))
            invalidateDelegatedCreativeProofs(true);
        emit settingsChanged();
        feedback("连接已保存");
        saved = true;
        emit connectionSaved(id);
        if (kind == "api" && c["visionAuto"].toBool(true) &&
            (!c["visionModels"].isArray() || previous["endpoint"] != c["endpoint"] ||
             previous["model"] != c["model"] || !key.trimmed().isEmpty()))
            QTimer::singleShot(0, this, [this, id] { if (!db.get("connections", id).isEmpty()) refreshChatModels(id); });
    });
    return saved;
}
void Studio::deleteConnection(const QString &id) {
    safe([&] {
        require(!db.get("connections", id)["builtIn"].toBool(), "内置连接始终可用");
        if(!selectedVoiceGainSelectionLease.isEmpty()&&id==activeConnectionId())revokeSelectedVoiceGainLease();
        if(id==activeConnectionId())invalidateDelegatedCreativeProofs(true);
        if (db.get("connections", id)["hasKey"].toBool()){
            ConnectionKeys::remove(directory, id);
            if(id==activeConnectionId()){observeSelectedRecognition(true);observeMixedCompositionAuthority(true);}
            revokeNormalRole();
            observeNativeCreativeAuthorityMutation();
        }
        db.erase("connections", id);
        observeSelectedRecognition();
        revokeNormalRole();
        observeNativeCreativeAuthorityMutation();
        if (prefs["activeConnectionId"] == id)
            prefs["activeConnectionId"] = "local";
        if (managerConnectionId() == id)
            prefs["managerConnectionId"] = "local";
        for (const auto *key : {"managerModelChoices", "editorModelChoices"}) {
            auto choices = prefs[key].toObject();
            choices.remove(id);
            prefs[key] = choices;
        }
        persistPrefs();
    });
}
void Studio::testConnection(const QString &id) {
    safe([&] {
        require(db.get("connections",id).value("singleVisionModel")!=true, "单模型连接只在整片发送时请求");
        require(!workers.contains("test/" + id), "这个连接正在测试");
        auto c = connectionConfig(id);
        feedback(c["kind"] == "codex" ? "正在用 Codex 发起一次简短测试" : "正在测试连接");
        launchWorker("test/" + id, {{"op", "test"}, {"connection", c}},
                     [this, id, model = c["model"].toString(), name = c["name"].toString()](QJsonObject result, QString error) {
                         emit modelCatalogChanged();
                         if (!result["usage"].toObject().isEmpty())
                             logUsage(result, {{"connectionId", id}, {"model", model}, {"connectionName", name}, {"id", "test/" + id}}, "test");
                         auto c = db.get("connections", id);
                         if (c.isEmpty())
                             return;
                         if (c["kind"] == "api") {
                             if (error == "模型服务返回 HTTP 401")
                                 error = "模型服务未通过身份验证（HTTP 401），请核对 API Key 和服务地址";
                             else if (error == "模型服务返回 HTTP 403")
                                 error = "模型服务拒绝访问（HTTP 403），请检查模型权限和套餐适用范围";
                         }
                         c["lastTest"] = nowISO();
                         c["lastError"] = error;
                         c["lastReply"] = error.isEmpty() ? result["reply"].toString() : QString();
                         db.put("connections", id, c);
                         emit settingsChanged();
                         if (error.isEmpty())
                             feedback(result["reply"].toString("连接可用"));
                         else
                             failure(error);
                     });
        emit modelCatalogChanged();
    });
}
void Studio::authorizeConnection(const QString &id) {
    safe([&] {
        auto c = db.get("connections", id);
        const bool codex = c["kind"] == "codex";
        require(codex || c["kind"] == "gemini", "此连接使用 API 密钥");
        const QString key = "authorize/" + id;
        require(!cliWorkers.contains(key) && !workers.contains(key + "/find"), "此连接正在授权");
        auto login = [this, key, codex](const QString &exe, const QString &path, QStringList args = {}) {
            if (!QFileInfo(exe).isExecutable()) {
                failure("未找到官方登录工具，请检查 CLI 路径");
                return;
            }
            auto p = new QProcess(this);
            cliWorkers.insert(key, p);
            auto env = QProcessEnvironment::systemEnvironment();
            env.insert("PATH", path);
            for (const auto key : {"OPENAI_API_KEY", "CODEX_API_KEY", "GOOGLE_API_KEY", "GEMINI_API_KEY", "GOOGLE_APPLICATION_CREDENTIALS"})
                env.remove(key);
            p->setProcessEnvironment(env);
            p->setProgram(exe);
            args += codex ? QStringList{"login"} : QStringList{"acp", "--app-data-dir", "ant-editor-acp", "--login"};
            p->setArguments(args);
#ifdef Q_OS_WIN
            // agy can require an interactive terminal for the verification code.
            p->setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments *options) {
                options->flags &= ~CREATE_NO_WINDOW;
                options->flags |= CREATE_NEW_CONSOLE;
                options->startupInfo->dwFlags &= ~(STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW);
                options->inheritHandles = false;
            });
#else
            p->setProcessChannelMode(QProcess::MergedChannels);
            connect(p, &QProcess::readyReadStandardOutput, this, [this, p] {
                QString m = QString::fromUtf8(p->readAllStandardOutput());
                if (m.contains("http") || m.contains("code", Qt::CaseInsensitive))
                    feedback(m.trimmed().left(500));
            });
#endif
            connect(p, &QProcess::finished, this, [this, p, key](int code) {
                cliWorkers.remove(key);
                feedback(code == 0 ? "官方授权已完成" : "授权流程已结束，请检查连接");
                p->deleteLater();
            });
            connect(p, &QProcess::errorOccurred, this, [this, p, key](QProcess::ProcessError error) {
                if (error == QProcess::FailedToStart) {
                    cliWorkers.remove(key);
                    failure(p->errorString());
                    p->deleteLater();
                }
            });
            p->start();
            feedback("请在官方授权窗口完成登录");
        };
#ifdef Q_OS_WIN
        const QString discovery = "officialRuntime";
#else
        if (!codex) {
            QStringList dirs = QProcessEnvironment::systemEnvironment().value("PATH").split(':');
            dirs << QDir::homePath() + "/.local/bin" << QDir::homePath() + "/.npm-global/bin" << "/opt/homebrew/bin"
                 << "/usr/local/bin";
            auto exe = c["cliPath"].toString();
            login(exe.isEmpty() ? QStandardPaths::findExecutable("agy", dirs) : exe, dirs.join(':'));
            return;
        }
        const QString discovery = "codexRuntime";
#endif
        launchWorker(key + "/find", {{"op", discovery}, {"connection", c}},
                     [this, login](QJsonObject r, QString err) {
                         if (!err.isEmpty()) failure(err);
                         else login(r["cliPath"].toString(), r["searchPath"].toString(), r["prefixArgs"].toVariant().toStringList());
                     });
    });
}
void Studio::saveStyle(const QVariantMap &map) {
    safe([&] {
        auto a = QJsonObject::fromVariantMap(map);
        QString id = a["id"].toString();
        if (id.isEmpty())
            id = newId();
        auto s = db.get("styles", id);
        const bool newStyle = s.isEmpty();
        const auto previous = s;
        const QString oldVoiceName = voiceOption(s["voicePreset"].toString()).value("name").toString();
        const bool automaticName = s["voice"].toString().isEmpty() || s["voice"].toString() == oldVoiceName;
        for (auto i = a.begin(); i != a.end(); ++i)
            s[i.key()] = i.value();
        if (a.contains("learnedWritingExample")) {
            auto features = s["features"].toObject();
            const auto example = s["learnedWritingExample"].toString();
            learnWritingTraits(features, example.split(u'\n', Qt::SkipEmptyParts));
            s["features"] = features;
        }
        if (newStyle && s["voicePreset"].toString().isEmpty() && s["systemVoice"].toString().isEmpty() &&
            s["cloneModel"].toString().isEmpty() && s["ttsConnectionId"].toString().isEmpty()) {
            auto option = voices.first().toMap();
            s["voicePreset"] = option.value("id").toString();
            if (s["voice"].toString().isEmpty())
                s["voice"] = option.value("name").toString();
        }
        if (!s["voicePreset"].toString().isEmpty()) {
            const auto option = voiceOption(s["voicePreset"].toString());
            require(!option.isEmpty(), "请选择已有音色");
            if (a.contains("voicePreset") && automaticName &&
                (!a.contains("voice") || s["voice"] == oldVoiceName || s["voice"].toString().isEmpty()))
                s["voice"] = option.value("name").toString();
        }
        s["name"]=s["name"].toString().trimmed();
        require(!s["name"].toString().isEmpty(), "请输入风格名称");
        if (!newStyle && a.contains("name")) s.remove("pendingStyleName");
        if (a.contains("captionStyle")) {
            const auto caption = a["captionStyle"].toObject();
            const auto size = caption["fontSize"].toInt();
            const auto unitValue = [&](const QString &key, double minimum) {
                const auto value = caption[key];
                return !caption.contains(key) || (value.isDouble() && value.toDouble() >= minimum && value.toDouble() <= 1);
            };
            static const QRegularExpression hex(QStringLiteral("^#[0-9a-fA-F]{6}$"));
            require((!caption.contains("fontSize") || (size >= 8 && size <= 512)) &&
                        (!caption.contains("color") || hex.match(caption["color"].toString()).hasMatch()) &&
                        (!caption.contains("outlineColor") || hex.match(caption["outlineColor"].toString()).hasMatch()) &&
                        (!caption.contains("outlineWidth") ||
                         (caption["outlineWidth"].toDouble() >= 0.5 && caption["outlineWidth"].toDouble() <= 24)) &&
                        (!caption.contains("outlineEnabled") || caption["outlineEnabled"].isBool()) &&
                        unitValue("captionX", 0) && unitValue("captionY", 0) &&
                        unitValue("fontSizeRatio", .00001) && unitValue("outlineWidthRatio", .00001) &&
                        (!caption.contains("verticalAlign") ||
                         QStringList{"top", "center", "bottom"}.contains(caption["verticalAlign"].toString())),
                    "请选择有效的字幕字号、颜色和位置");
        }
        if (!newStyle) {
            auto manual = previous.value("manualStyleFields").toArray();
            auto mark = [&](const QString &field) { if (!manual.contains(field)) manual.append(field); };
            for (auto k : {"writing", "pace", "learnedWritingExample", "editNotes", "voice", "voicePreset", "voiceStyleId", "ttsConnectionId"})
                if (a.contains(k) && previous.value(k) != s.value(k)) mark(k);
            if (a.contains("captionStyle")) {
                const auto old = previous.value("captionStyle").toObject(), now = a["captionStyle"].toObject();
                for (auto k : old.keys() + now.keys()) if (old.value(k) != now.value(k)) {
                    mark("caption." + k);
                    if (k == "fontSize") mark("caption.fontSizeRatio");
                    if (k == "outlineWidth") mark("caption.outlineWidthRatio");
                }
            }
            s["manualStyleFields"] = manual;
        }
        s["id"] = id;
        s["version"] = s["version"].toInt() + 1;
        s["updatedAt"] = nowISO();
        db.transaction([&] {
            if(newStyle || s["name"]!=previous["name"]) StyleNames::Catalog(db,id).validate(s["name"].toString());
            db.put("styles", id, s);
        });
        emit settingsChanged();
        Diagnostics::record("style.saved",{{"created",newStyle}});
        feedback("风格已保存");
    });
}
void Studio::deleteStyle(const QString &id) {
    safe([&] {
        require(id != "plain" && !db.get("styles", id)["builtIn"].toBool(), "内置风格可以编辑");
        db.erase("styles", id);
        Diagnostics::record("style.deleted");
        if (referenceStates.remove(id))
            emit referenceTasksChanged();
        if (activeStyleId() == id) {
            prefs["activeStyleId"] = "plain";
            persistPrefs();
        }
        emit settingsChanged();
    });
}
void Studio::installVoiceModel(const QString &) {
    safe([&] {
        require(!workers.contains("voiceModel/install"), "模型正在安装");
        feedback("正在下载本地音色模型");
        modelState["busy"] = true;
        modelState["phase"] = "正在安装";
        emit voiceModelChanged();
        launchWorker("voiceModel/install", {{"op", "installVoiceModel"}},
                     [this](QJsonObject r, QString err) {
                         modelState["busy"] = false;
                         if (!err.isEmpty()) {
                             modelState["phase"] = err;
                             emit voiceModelChanged();
                             failure(err);
                             return;
                         }
                         const auto model = r["modelPath"].toString();
                         require(QFileInfo(model).isDir(), "未找到安装的音色模型");
                         modelState = r.toVariantMap();
                         emit voiceModelChanged();
                         feedback("本机音色模型已就绪");
                     });
    });
}
void Studio::learnStyle(const QString &id, const QUrl &url, const QVariantList &dimensions) {
    learnStyleFiles(id, {url}, dimensions);
}
QString Studio::learnNewStyle(const QString &name, const QUrl &url, const QVariantList &dimensions) {
    return learnNewStyleFiles(name, {url}, dimensions);
}
QJsonObject Studio::learningConnection(const QString &connectionId, const QString &model, bool needsVision) const {
    auto choose = [&](const QJsonObject &row, QString name, bool explicitChoice) -> QJsonObject {
        const auto kind = row["kind"].toString();
        const auto id = row["id"].toString();
        const bool supported = kind == "api" || kind == "gemini" || kind == "codex";
        if (!supported || id.isEmpty()) return {};
        const QUrl url(row["endpoint"].toString());
        const bool loopback = url.host().compare("localhost", Qt::CaseInsensitive) == 0 || QHostAddress(url.host()).isLoopback();
        if (kind == "api" && loopback && (url.port() == 11434 || url.port() == 11438 || url.port() == 1234)) return {};

        if (name.isEmpty()) name = chatModel(id, false);
        const auto knownVision = row["visionModels"].toArray();
        if (needsVision && !explicitChoice && kind == "api" && !knownVision.contains(name)) {
            const auto visual = row["visionModel"].toString();
            if (!visual.isEmpty()) name = visual;
            else if (!knownVision.isEmpty()) name = knownVision.first().toString();
            else if (!row["vision"].toBool()) return {};
        }
        const bool officialDefault = kind == "codex" || (kind == "gemini" && (row["authMode"] == "official" || !row["hasKey"].toBool()));
        if ((!officialDefault && name.isEmpty()) || name.size() > 256) return {};
        auto connection = connectionConfig(id);
        connection["model"] = name;
        connection["vision"] = needsVision;
        connection.remove("visionModel");
        return connection;
    };
    const QString hint = needsVision ? QStringLiteral("请在「模型连接」配置支持图片的云端 AI，再学习参考画面")
                                     : QStringLiteral("请在「模型连接」配置云端 AI，再学习参考文案或节奏");
    if (!connectionId.isEmpty()) {
        const auto selected = choose(db.get("connections", connectionId), model.trimmed(), !model.trimmed().isEmpty());
        require(!selected.isEmpty(), hint);
        return selected;
    }
    for (const auto &id : {activeConnectionId(), prefs["managerConnectionId"].toString()}) {
        const auto row = db.get("connections", id);
        if (row["kind"] != "api" && row["kind"] != "gemini" && row["kind"] != "codex") continue;
        const auto selected = choose(row, {}, false);
        require(!selected.isEmpty(), hint);
        return selected;
    }
    QJsonObject candidate;
    for (const auto &entry : db.list("connections")) {
        const auto row = entry.toObject();
        if (row["builtIn"].toBool() && row["lastTest"].toString().isEmpty()) continue;
        const auto usable = choose(row, {}, false);
        if (usable.isEmpty()) continue;
        require(candidate.isEmpty(), "已配置多个云端 AI，请在学习窗口选择本次使用的模型");
        candidate = usable;
    }
    require(!candidate.isEmpty(), hint);
    return candidate;
}
void Studio::learnStyleFiles(const QString &id, const QList<QUrl> &urls, const QVariantList &dimensions,
                             const QString &connectionId, const QString &model) {
    learnReference(id, urls, dimensions, false, connectionId, model);
}
QString Studio::learnNewStyleFiles(const QString &name, const QList<QUrl> &urls, const QVariantList &dimensions,
                                  const QString &connectionId, const QString &model) {
    QString created;
    safe([&] {
        require(!urls.isEmpty(), "请选择参考视频");
        const QFileInfo file(urls.first().toLocalFile());
        require(file.isFile(), "参考视频不存在");
        require(!dimensions.isEmpty(), "请选择学习维度");
        if (!voiceOnly(dimensions)) learningConnection(connectionId, model, needsVisualReference(urls));
        const QString id = newId();
        const auto title=name.trimmed();
        if(title.isEmpty())
            saveStyle({{"id",id},{"name",StyleNames::Catalog(db).unique("新学风格")},{"pendingStyleName",true}});
        else
            saveStyle({{"id",id},{"name",title}});
        if (db.get("styles", id).isEmpty())
            return;
        created = id;
        learnStyleFiles(id, urls, dimensions, connectionId, model);
    });
    return created;
}
void Studio::importVoiceReference(const QString &id, const QUrl &url) {
    learnReference(id, {url}, {QStringLiteral("voice")}, true);
}
void Studio::learnReference(const QString &id, const QList<QUrl> &urls, const QVariantList &dimensions, bool useForCloning,
                            const QString &connectionId, const QString &model) {
    const auto key = "learn/" + id;
    if (referenceStates.value(id).toMap().value("status") == "running" || workers.contains(key)) {
        feedback("这个风格正在学习，请等本次完成");
        return;
    }
    const auto taskId = newId();
    auto update = [this, id, taskId, useForCloning](const QString &status, const QString &phase, int progress) {
        referenceStates.insert(id, QVariantMap{{"taskId", taskId}, {"clonedVoice", useForCloning},
                                               {"status", status}, {"phase", phase}, {"progress", progress}});
        emit referenceTasksChanged();
    };
    auto fail = [this, id, taskId, update](const QString &error) {
        Diagnostics::record("style.study",{{"taskId",taskId},{"result","failed"},{"reason",Diagnostics::errorCode(error)}},Diagnostics::Level::Warning);
        if (referenceStates.value(id).toMap().value("taskId") == taskId)
            update("failed", error, 0);
        failure(error);
    };
    try {
        const auto style = db.get("styles", id);
        require(!style.isEmpty(), "请先保存要追加学习的风格");
        update("running", "准备读取参考文件", 0);
        QJsonArray paths;
        QSet<QString> seen;
        for (const auto &url : urls) {
            const QFileInfo file(url.toLocalFile());
            require(file.isFile(), "参考文件不存在");
            if (useForCloning)
                require(!QStringList{"text","subtitle","image"}.contains(pathKind(file.filePath())),
                        "请选择包含清晰人声的音频或视频文件");
            const auto path = file.canonicalFilePath();
            if (!seen.contains(path)) paths.append(path);
            seen.insert(path);
        }
        require(!paths.isEmpty(), "请选择参考文件");
        require(!dimensions.isEmpty(), "请选择学习维度");
        QJsonObject request{{"op", "learn"}, {"progressToken", taskId}, {"path", paths.first()},
                            {"paths", paths}, {"style", style},
                            {"dimensions", QJsonArray::fromVariantList(dimensions)}, {"cacheDir", directory + "/analysis"}};
        QJsonObject route;
        const auto connection = useForCloning || voiceOnly(dimensions) ? QJsonObject{}
                               : learningConnection(connectionId, model, needsVisualReference(urls));
        if (!connection.isEmpty()) {
            request["connection"] = connection;
            request["requireOnlineStudy"] = true;
            request["existingStyleNames"] = StyleNames::existing(db,style);
            route = {{"id", taskId}, {"connectionId", connection["id"]}, {"connectionName", connection["name"]},
                     {"model", connection["model"]}};
        }
        launchWorker(key, request,
                     [this, id, taskId, style, useForCloning, update, fail, route](QJsonObject res, QString err) {
                         if (referenceStates.value(id).toMap().value("taskId") != taskId)
                             return; // The style was removed while the worker was running.
                         if (!route.isEmpty())
                             logUsage(res, route, "reference");
                         if (!err.isEmpty()) {
                             fail(err);
                             return;
                         }
                         try {
                             auto learned = res["style"].toObject();
                             require(!learned.isEmpty(), "参考资料未产生可用风格");
                             if (useForCloning) {
                                 auto features = learned["features"].toObject();
                                 require(QFileInfo(features["referenceAudio"].toString()).isFile(),
                                         "未取得参考人声，请选有清楚人声的音频或视频");
                                 learned["voicePreset"] = "reference";
                                 learned.remove("voiceStyleId");
                                 learned.remove("ttsConnectionId");
                             }
                             update("running", useForCloning ? "正在保存参考音色" : "正在保存参考风格", 95);
                             db.transaction([&] {
                                 require(db.get("styles", id) == style, "风格已在学习期间修改，请基于最新版本重新学习");
                                 learned["id"] = id;
                                 learned["version"] = style["version"].toInt() + 1;
                                 learned["updatedAt"] = nowISO();
                                 if (useForCloning || res["learnedVoice"].toBool()) registerLearnedVoice(learned);
                                 const auto manual = style.value("manualStyleFields").toArray();
                                 auto look = learned.value("captionStyle").toObject();
                                 for (const auto &entry : manual) {
                                     const auto k = entry.toString();
                                     if (k.startsWith("caption.")) {
                                         const auto key = k.mid(8);
                                         look.insert(key, style.value("captionStyle").toObject().value(key));
                                     } else if (!useForCloning || !k.startsWith("voice")) {
                                         learned.insert(k, style.value(k));
                                     }
                                 }
                                 if (!manual.isEmpty()) {
                                     learned["manualStyleFields"] = manual;
                                     learned["captionStyle"] = look;
                                     Diagnostics::record("style.kept_adjustments", {{"count",manual.size()}});
                                 }
                                 StyleNames::finish(db,style,learned);
                                 db.put("styles", id, learned);
                             });
                             const auto study=learned["referenceStudy"].toObject();
                             const auto rhythm=study["rhythm"].toObject();
                             Diagnostics::record("style.study",{{"taskId",taskId},{"result","saved"},
                                 {"narrativeFields",study["narrative"].toObject().size()},
                                 {"frames",study["sampledFrames"].toInt()},{"matchedFrames",study["matchedFrames"].toInt()},
                                 {"captionLines",study["captionLines"].toInt()},{"speechWindows",study["speechWindowsRead"].toInt()},
                                 {"speechRetries",study["speechRetries"].toInt()},{"plannedWindows",study["speechWindowsPlanned"].toInt()},{"visualScanMs",rhythm["visualScanMs"].toInteger()},
                                 {"speechScannedMs",study["speechScannedMs"].toInteger()},{"strongChanges",rhythm["strongChanges"].toInt()}});

                         } catch (const StoreError &e) {
                             fail("保存失败 · " + QString::fromUtf8(e.what()));
                             return;
                         } catch (const std::exception &e) {
                             fail(QString::fromUtf8(e.what()));
                             return;
                         }
                         const QString defaultResult = useForCloning ? "已保存参考音色" : "已保存参考风格";
                         QString notice = res["notice"].toString();
                         if (!route.isEmpty()) {
                             const auto label = route["connectionName"].toString() + (route["model"].toString().isEmpty()
                                 ? QString() : QStringLiteral(" · ") + route["model"].toString());
                             notice = notice.isEmpty() ? label : label + " · " + notice;
                         }
                         const QString result = notice.isEmpty() ? defaultResult : defaultResult + " · " + notice;
                         emit settingsChanged();
                         if (referenceStates.value(id).toMap().value("taskId") != taskId) return;
                         update("saved", result, 100);
                         emit referenceSaved(id, taskId, useForCloning);
                         feedback(result);
                     },
                     [this, id, taskId, update](const QString &stage) {
                         // These positions mark actual stages, not estimates of elapsed processing time.
                         static const QHash<QString, QPair<QString, int>> stages{
                             {"read", {"正在读取参考文件", 8}}, {"audio", {"正在准备参考音轨", 22}},
                             {"ocr", {"正在识别画面文字", 32}}, {"text", {"正在读取参考文案", 32}},
                             {"transcribe", {"正在转写参考人声", 46}}, {"analyze", {"正在分析参考特征", 62}},
                             {"profile", {"正在提取说话人音色", 76}}, {"study", {"模型正在对照画面和台词", 84}},
                             {"measure", {"正在核对字幕位置、颜色和描边", 88}},
                             {"combine", {"正在整合参考特征", 90}}};
                         const auto entry = stages.constFind(stage);
                         const auto task = referenceStates.value(id).toMap();
                         if (stage.startsWith("speech") && task.value("taskId")==taskId && task.value("status")=="running"){
                             bool ok=false;
                             const int percent=stage.mid(6).toInt(&ok);
                             if(ok && percent>0 && percent<=100 && task.value("progress").toInt()<=61)
                                 update("running",QString("正在转写参考人声 · %1%").arg(percent),46+percent*15/100);
                         }
                         if (entry != stages.cend() && task.value("taskId") == taskId &&
                             task.value("status") == "running" && entry->second > task.value("progress").toInt())
                             update("running", entry->first, entry->second);
                     });
    } catch (const std::exception &e) {
        fail(QString::fromUtf8(e.what()));
    }
}
void Studio::remember(QString text, QString sc, QString source, QString id) {
    text = text.trimmed().left(3000);
    if (text.isEmpty())
        return;
    if (sc.isEmpty())
        sc = "global";
    auto normalize = [](QString s) {
        return s.toLower().remove(QRegularExpression("[[:space:]，。！？、,!.]"));
    };
    QString topic;
    if (text.contains("字幕") && containsAny(text, {"每行", "一行", "断行"}))
        topic = "字幕断行";
    else if (text.contains("字幕") && containsAny(text, {"颜色", "字体", "描边", "字号", "字幕样式"}))
        topic = "字幕外观";
    else if (containsAny(text, {"旁白", "配音", "解说"}) && containsAny(text, {"声音", "音色", "语速", "口吻", "声线"}))
        topic = "旁白偏好";
    else if (containsAny(text, {"剪辑", "转场", "镜头"}) && containsAny(text, {"节奏", "过渡", "快剪", "慢剪"}))
        topic = "剪辑节奏";
    for (auto v : db.list("memory")) {
        auto o = v.toObject();
        if (id.isEmpty() && o["scope"] == sc &&
            (normalize(o["text"].toString()) == normalize(text) || (!topic.isEmpty() && o["topic"] == topic))) {
            id = o["id"].toString();
            break;
        }
    }
    if (id.isEmpty())
        id = newId();
    auto m = db.get("memory", id);
    if (!m["text"].toString().isEmpty() && m["text"] != text) {
        auto prior = m["prior"].toArray();
        prior.append(QJsonObject{{"text", m["text"]}, {"source", m["source"]}, {"updatedAt", m["updatedAt"]}});
        m["prior"] = prior;
    }
    m["id"] = id;
    m["text"] = text;
    m["scope"] = sc;
    m["source"] = source.isEmpty() ? "用户编辑" : source;
    // A user-edited preference is free text from this point on.
    m.remove("filmField");m.remove("filmValue");m.remove("filmContext");
    m["updatedAt"] = nowISO();
    m["topic"] = topic;
    db.put("memory", id, m);
    emit settingsChanged();
}
void Studio::saveMemory(const QVariantMap &map) {
    safe([&] {
        remember(map.value("text").toString(), map.value("scope", "global").toString(), "用户编辑",
                 map.value("id").toString());
    });
}
void Studio::deleteMemory(const QString &id) {
    safe([&] {
        db.erase("memory", id);
        emit settingsChanged();
    });
}
void Studio::logUsage(const QJsonObject &reply, const QJsonObject &job, const QString &operation) {
    auto u = reply["usage"].toObject();
    if (reply["cached"].toBool())
        u["localHits"] = 1;
    if (u.isEmpty())
        return;
    auto id = newId();
    u["id"] = id;
    QString charged = job["connectionId"].toString("local");
    const bool speech = operation == "speech" || operation == "audition";
    if (speech) {
        const auto source = reply["source"].toString();
        charged = (source.startsWith("Fish Audio") || source.startsWith("Azure Speech"))
                      ? job["style"].toObject()["ttsConnectionId"].toString("local")
                      : "local";
    }
    u["operation"] = operation;
    u["connectionId"] = charged;
    const auto routeName = db.get("connections", charged)["name"].toString();
    u["connectionName"] = speech ? routeName : job["connectionName"].toString(routeName);
    if (u["model"].toString().isEmpty())
        u["model"] = speech ? reply["source"] : job["model"];
    if (reply["cached"].toBool())
        u["remoteRequests"] = 0;
    u["projectName"] = db.get("projects", job["projectId"].toString())["name"];
    u["projectId"] = job["projectId"];
    u["jobId"] = job["id"];
    u["createdAt"] = nowISO();
    db.put("usage", id, u);
    emit usageChanged();
}
QString Studio::helperPath() const {
    const auto bin = QCoreApplication::applicationDirPath();
#ifdef Q_OS_WIN
    const auto paths = {bin + "/AntAssistant.exe", qEnvironmentVariable("ANT_ASSISTANT_PATH")};
#else
    const auto paths = {bin + "/../Helpers/AntAssistant", bin + "/AntAssistant", qEnvironmentVariable("ANT_ASSISTANT_PATH")};
#endif
    for (const QString &path : paths)
        if (!path.isEmpty() && QFileInfo(path).isExecutable())
            return QDir::cleanPath(path);
    return {};
}
namespace {
constexpr int selectedPlanBit=16;
// M::identity and the native consent deliberately reserve mixed bit 4.
// Neither bit alone (nor any additional owner) may ever launch this worker.
constexpr int selectedPlanLane=selectedPlanBit|4;
bool selectedPlanMarker(const QJsonObject&row){
    const auto identity=row.value("sourceUnderstandingMultiRoleGrant").toObject();
    return row.contains("ordinarySelectedPlanVersion")||identity.contains("ordinary")||identity.contains("ordinaryBatch");
}
bool selectedPlanHelper(const QString&exe){
#ifdef Q_OS_MAC
    // No ANT_ASSISTANT_PATH substitute for this purpose. Accept only the
    // bundled helper or the actual sibling helper in a native build tree.
    const auto bin=QDir(QCoreApplication::applicationDirPath()).canonicalPath();
    const QFileInfo file(exe);
    if(bin.isEmpty()||exe.isEmpty()||!file.isFile()||!file.isExecutable()||file.isSymLink())return false;
    const auto path=file.canonicalFilePath();
    return path==bin+"/AntAssistant"||path==QDir::cleanPath(bin+"/../Helpers/AntAssistant");
#else
    Q_UNUSED(exe);return false;
#endif
}
// Pure reject-only check. The route and digest originate in the live
// approved snapshot, never in the worker request or in durable markers.
bool selectedPlanEnvelope(const QJsonObject&job,const QJsonObject&user,const QJsonObject&reg,
                          const QJsonObject&request,const QJsonObject&pin){
    namespace C=SourceUnderstandingCatalog;
    namespace R=SourceUnderstandingPlanProof;
    namespace E=OwnerAuthorityExclusive;
    if(!C::exactKeys(pin,{"url","model","reviewSHA"})||
       !C::exactKeys(request,{"op","connection","reviewJson"})||request.value("op")!="ordinarySelectedPicturePlan")return false;
    const auto connection=request.value("connection").toObject();
    const auto cid=job.value("connectionId").toString(),model=pin.value("model").toString();
    const auto url=pin.value("url").toString(),digest=pin.value("reviewSHA").toString();
    static const QRegularExpression modelShape(QStringLiteral(R"(\A[A-Za-z0-9._:/-]{1,128}\z)"));
    static const QRegularExpression bearerShape(QStringLiteral(R"(\A[A-Za-z0-9._~+/-]+=*\z)"));
    const auto credential=connection.value("apiKey").toString();
    if(!C::id(cid)||reg.value("id")!=cid||reg.value("kind")!="api"||reg.value("authMode")=="official"||
       reg.value("hasKey")!=true||reg.contains("apiKey")||!modelShape.match(model).hasMatch()||
       reg.value("model")!=model||job.value("requestedModel")!=model||
       user.value("connectionId")!=cid||user.value("requestedModel")!=model||
       url.isEmpty()||R::ordinaryRecognitionDestination(reg.value("endpoint").toString())!=url||
       R::ordinaryRecognitionDestination(url)!=url||digest.size()!=64||!C::fingerprint(digest)||
       !C::exactKeys(connection,{"ordinaryPlanner","kind","endpoint","model","apiKey"})||
       connection.value("ordinaryPlanner")!=true||connection.value("kind")!="api"||
       connection.value("endpoint")!=url||connection.value("model")!=model||
       credential.size()>4096||!bearerShape.match(credential).hasMatch())return false;

    // These local grants are prerequisites for M::Frozen and N::commit;
    // they do not confer any authority to send the mixed v1 projection.
    const auto identity=job.value("sourceUnderstandingMultiRoleGrant").toObject();
    const auto consent=job.value("sourceUnderstandingMultiRoleCommitGrant").toObject();
    const auto route=R::route(reg,model);
    if(!E::only(E::Family::MixedComposition,job,user)||job.value("mixedCompositionVersion")!=1||
       user.value("mixedCompositionVersion")!=1||job.value("ordinarySelectedPlanVersion")!=1||
       user.value("ordinarySelectedPlanVersion")!=1||E::any(job,user,{"directMixedOwnerProof","mixedCompositionAttempted",
         "sourceUnderstandingMultiRoleNativeReceipt"})||route.isEmpty()||user.value("sourceUnderstandingMultiRoleRoute")!=route||
       job.value("sourceUnderstandingMultiRoleRoute")!=route||job.contains("sourceUnderstandingMultiRoleSelection")||
       user.value("sourceUnderstandingMultiRoleSelection")!=without(identity,{"job","epoch"})||
       user.value("sourceUnderstandingMultiRoleGrant")!=identity||user.value("sourceUnderstandingMultiRoleCommitGrant")!=consent||
       identity.value("version")!=1||identity.value("ordinary")!=1||!C::fingerprint(identity.value("ordinaryBatch").toString())||
       identity.value("project")!=job.value("projectId")||identity.value("job")!=job.value("id")||
       identity.value("owner")!=user.value("id")||identity.value("goal")!=user.value("text")||
       identity.value("goal")!=job.value("prompt")||consent.value("version")!=1||
       consent.value("authorityHash")!=C::hash(identity))return false;

    const auto review=request.value("reviewJson").toString();
    constexpr qsizetype maxBytes=2*1024*1024;
    if(review.isEmpty()||review.size()>maxBytes)return false;
    const auto raw=review.toUtf8();
    if(raw.size()>maxBytes||QString::fromUtf8(raw)!=review)return false;
    const auto document=QJsonDocument::fromJson(raw);
    if(!document.isObject()||document.toJson(QJsonDocument::Compact)!=raw)return false;
    const auto data=document.object();
    return C::hash(data)==digest&&C::exactKeys(data,{"version","dispatch","writeAuthority","goal","videos",
        "targetDurationMs","unobservedTime","localTracks"})&&data.value("version")==2&&data.value("writeAuthority")==false&&
        data.value("goal")==identity.value("goal")&&data.value("videos").toArray().size()==2&&
        data.value("targetDurationMs")==consent.value("durationMs")&&data.value("unobservedTime")=="unknown"&&
        data.value("localTracks")=="fixed_locally_no_literals";
}
bool selectedPlanResult(const QJsonObject&result,const QString&model){
    namespace C=SourceUnderstandingCatalog;
    const auto raw=result.value("rawCandidate").toString();
    const auto usage=result.value("usage").toObject();
    const QJsonObject fixed{{"provider","api"},{"model",model},{"remoteRequests",1}};
    if(!C::exactKeys(result,{"rawCandidate","usage"})||raw.isEmpty()||raw.toUtf8().size()>64*1024||
       without(usage,{"input","output","cached"})!=fixed)return false;
    for(const auto*field:{"input","output","cached"})
        if(usage.contains(field)&&!C::num(usage.value(field),0,1000000000))return false;
    return true; // The original content string still requires native review.
}
}
// Persisted rows RESERVE a restrictive lane and can never grant entry. In
// particular no late callback may fall through after stop/close removed RAM.
int Studio::normalRoleWorkerReservation(const QString&key)const{
    namespace H=NormalDraftRoleHandoff;namespace P=NormalDraftRolePaired;
    if(key.isEmpty())return 0;
    const auto j=db.get("jobs",key);
    const auto mid=j.value("messageId").toString();
    const auto o=mid.isEmpty()?QJsonObject{}:db.get("chat/"+j.value("scope").toString(),mid);
    const bool parent=key==normalRoleJob||!db.get(H::space,key).isEmpty()||
        !db.get(P::childSpace,key).isEmpty()||!db.get(H::space+"/role",key).isEmpty()||
        j.contains(H::lineageKey)||o.contains(H::lineageKey);
    const bool child=key==normalRoleChildJob||!db.get(H::space+"/childJob",key).isEmpty()||
        !db.get(H::space+"/childOrigin",key).isEmpty()||(!mid.isEmpty()&&!db.get(H::space+"/childOrigin",mid).isEmpty());
    // Legacy mixed is lane 4; an independently approved ordinary picture
    // plan must own both 4 and 16. Damage can reserve but never authorize.
    const auto mixedMarker=[](const QJsonObject&row){
        for(const auto field:{"mixedCompositionVersion","directMixedOwnerProof","mixedCompositionAttempted",
            "sourceUnderstandingMultiRoleGrant","sourceUnderstandingMultiRoleCommitGrant",
            "sourceUnderstandingMultiRoleSelection","sourceUnderstandingMultiRoleRoute","sourceUnderstandingMultiRoleNativeReceipt"})
            if(row.contains(field))return true;
        return false;
    };
    const auto head=db.get("jobHeads",key);
    const bool mixed=mixedCompositionRuns.contains(key)||mixedMarker(j)||mixedMarker(o)||mixedMarker(head);
    const bool selected=key==selectedRecognition.owner||key==selectedRecognition.job||
        SourceUnderstandingCatalog::selectedJobReserved(db,key,j)||
        SourceUnderstandingCatalog::selectedJobReserved(db,key,head);
    const bool plan=selectedPlanMarker(j)||selectedPlanMarker(o)||selectedPlanMarker(head)||selectedPlanReserved(key);
    return int(parent)+2*int(child)+4*int(mixed)+8*int(selected)+selectedPlanBit*int(plan);
}
bool Studio::flashOriginRequired(const QJsonObject &job) {
#ifdef Q_OS_MACOS
    return job.value("singleVisionAtSend").toObject().value("model")==FlashEvidence::model;
#else
    Q_UNUSED(job);
    return false;
#endif
}

bool Studio::flashOriginOwnerCurrent(const QString &pid,const QJsonObject &owner) const {
    const auto run=flashOriginRun;
    const auto pin=owner.value("singleVisionAtSend").toObject();
    return run && !shuttingDown && !changingHistorySession && run->session==selectedHistorySession &&
        run->sendGeneration==flashOriginSendGeneration && !pid.isEmpty() && pid!="home" && run->project==pid &&
        scope()==pid && current.value("id")==pid && flashOriginRequired(owner) && owner.value("role")=="user" &&
        !run->owner.isEmpty() && owner.value("id")==run->owner && pin.size()==2 &&
        pin.value("connectionId")==owner.value("connectionId") && pin.value("connectionId")==activeConnectionId() &&
        pin.value("model")==owner.value("requestedModel") && !db.get("paused",pid).value("value").toBool() &&
        !run->sendOwnerHash.isEmpty() && run->sendOwnerHash==ScopeEvidence::snapshotHash(without(owner,{"status"}));
}

bool Studio::flashOriginJobOwnerCurrent(const QJsonObject &job) const {
    const auto run=flashOriginRun;
    const auto id=job.value("id").toString(),pid=job.value("projectId").toString(),mid=job.value("messageId").toString();
    if(!run || id.isEmpty() || run->job!=id || mid!=run->owner || run->epoch!=epochs.value(id) ||
       !activeJobs.contains(id) || job.value("status")!="running" || job.value("scope")!=pid)return false;
    const auto owner=db.get("chat/"+pid,mid);
    return owner.value("status")=="running" && owner.value("text")==job.value("prompt") &&
        owner.value("singleVisionAtSend")==job.value("singleVisionAtSend") &&
        owner.value("connectionId")==job.value("connectionId") && owner.value("requestedModel")==job.value("requestedModel") &&
        flashOriginOwnerCurrent(pid,owner);
}

QJsonObject Studio::flashOriginBasis(const QJsonObject &job,const QJsonObject &doc) const {
    if(!flashOriginRequired(job) || shuttingDown || changingHistorySession) return {};
    const auto id=job.value("id").toString(),pid=job.value("projectId").toString(),mid=job.value("messageId").toString();
    const auto pin=job.value("singleVisionAtSend").toObject(),proof=job.value("providerWholeScopeAtSend").toObject();
    const auto cid=pin.value("connectionId").toString();
    if(id.isEmpty() || pid.isEmpty() || mid.isEmpty() || cid.isEmpty() || pin.size()!=2 ||
       !activeJobs.contains(id) || job.value("status")!="running" || job.value("scope")!=pid ||
       scope()!=pid || current.value("id")!=pid || doc.value("id")!=pid || !doc.value("clips").isArray() ||
       !doc.value("clips").toArray().isEmpty() || !doc.value("assets").isArray() ||
       doc.value("revision").toInteger(-1)<0 || proof.value("revision")!=doc.value("revision") ||
       proof.value("sourcePolicy")!="current_imported" || cid!=activeConnectionId() ||
       job.value("connectionId")!=cid || job.value("requestedModel")!=FlashEvidence::model ||
       job.value("wantsExport").toBool() || job.value("sourceStudy")!=false ||
       db.get("paused",pid).value("value").toBool()) return {};
    const auto owner=db.get("chat/"+pid,mid),card=db.get("projects",pid),route=db.get("connections",cid);
    if(owner.value("status")!="running" || owner.value("singleVisionAtSend")!=pin ||
       owner.value("connectionId")!=cid || owner.value("requestedModel")!=FlashEvidence::model ||
       lockedVisionId(route)!=FlashEvidence::model || route.value("endpoint")!=FlashEvidence::base ||
       ProviderWholeScope::current(db,job,doc)!=proof) return {};
    const auto sources=proof.value("sources").toObject();
    const auto cert=job.value("sourceScopeCertificate").toObject();
    if(sources.isEmpty() || sources.size()>15 || cert.isEmpty() || owner.value("sourceScopeCertificate")!=cert) return {};
    const auto docHash=ScopeEvidence::snapshotHash(doc),cardHash=ScopeEvidence::snapshotHash(card),
        sourceHash=ScopeEvidence::snapshotHash(sources),scopeHash=ScopeEvidence::snapshotHash(proof),
        certHash=ScopeEvidence::snapshotHash(cert),
        assetsHash=ScopeEvidence::snapshotHash(QJsonObject{{"assets",doc.value("assets")}});
    if(docHash.isEmpty() || cardHash.isEmpty() || sourceHash.isEmpty() || scopeHash.isEmpty() ||
       certHash.isEmpty() || assetsHash.isEmpty()) return {};
    return {{"jobId",id},{"projectId",pid},{"ownerId",mid},{"model",FlashEvidence::model},
        {"connectionId",cid},{"ownerHash",proof.value("ownerHash")},{"scopeHash",scopeHash},
        {"certificateHash",certHash},{"sourceSnapshotHash",sourceHash},{"assetsHash",assetsHash},
        {"beforeHash",docHash},{"beforeCardHash",cardHash},{"beforeRevision",doc.value("revision")},
        {"beforeUpdatedAt",doc.value("updatedAt")},{"historyHead",proof.value("historyHead")}};
}

QJsonObject Studio::flashOriginObservations(const QJsonObject &job,const QJsonObject &accepted) const {
    const auto proof=job.value("providerWholeScopeAtSend").toObject();
    const auto sources=proof.value("sources").toObject();
    const auto analysis=job.value("analysis").toArray();
    if(sources.isEmpty() || sources.size()>15 || analysis.size()!=sources.size() || accepted.size()!=sources.size()) return {};
    QJsonObject bound;
    qint64 batches=0;
    for(const auto &v:analysis){
        const auto row=v.toObject();
        const auto aid=row.value("assetId").toString();
        if(aid.isEmpty() || bound.contains(aid) || !sources.contains(aid) || !accepted.contains(aid) ||
           row.value("cached")!=false || row.value("sourceRanges")!=sources.value(aid).toObject().value("ranges") ||
           !ProviderRebuild::record(proof,row)) return {};
        const auto witnessed=accepted.value(aid).toObject();
        const auto ref=row.value("ref").toString(),content=row.value("contentId").toString();
        const auto saved=db.get(SourceAnalysis::dataSpace,ref);
        if(saved.isEmpty() || !saved.value("segments").isArray()) return {};
        const auto bytes=QJsonDocument(saved).toJson(QJsonDocument::Compact);
        const auto hex=QString::fromLatin1(QCryptographicHash::hash(bytes,QCryptographicHash::Sha256).toHex());
        const auto segments=saved.value("segments").toArray();
        const auto segmentHash=ScopeEvidence::snapshotHash(QJsonObject{{"segments",segments}});
        const auto frames=witnessed.value("frames").toInteger(-1),requests=witnessed.value("requests").toInteger(-1);
        if(ref!=content+"/"+hex || frames<1 || frames>60 || requests!=(frames+3)/4 ||
           segments.size()!=frames || segmentHash.isEmpty() || witnessed.value("segmentsHash")!=segmentHash ||
           witnessed.value("receiptHash").toString().size()!=64 || witnessed.value("receiptSetHash").toString().size()!=64 ||
           witnessed.value("requestHash").toString().size()!=64) return {};
        batches+=requests;
        auto verified=witnessed;
        verified.insert("sourceRef",ref);
        bound.insert(aid,verified);
    }
    return batches<=15 ? bound : QJsonObject{};
}

void Studio::launchWorker(const QString &key, QJsonObject request,
                          std::function<void(QJsonObject, QString)> done,
                          std::function<void(const QString &)> onStage,
                          std::function<bool()> nativeRolePhase,
                          std::shared_ptr<MixedCompositionHost::Run> mixedOwner,
                          std::shared_ptr<SelectedRecognitionPhase> selectedPhase,
                          std::shared_ptr<SelectedPlanHost::Run> selectedPlan) {
    namespace H=NormalDraftRoleHandoff;
    const auto operation = request.value("op").toString();
    const auto connection = request.value("connection").toObject();
    const auto provider = connection["kind"].toString();
    const int lane=normalRoleWorkerReservation(key);
    const bool ordinaryPlanner=lane==selectedPlanLane;
    // This is a deny-only routing policy, not source consent or a capability receipt.
    const auto dispatch = db.get("jobs",key);
    const auto single = dispatch.value("singleVisionAtSend").toObject();
    const bool singleRequired = dispatch.contains("singleVisionAtSend") || connection.value("singleVisionModel")==true ||
        db.get("connections",connection.value("id").toString()).value("singleVisionModel")==true;
    const auto singleCurrent = [this,key,connection,operation,lane,singleRequired,single]{
        if (!singleRequired) return true;
        if (single.size()!=2 || lane || shuttingDown || !activeJobs.contains(key) ||
            !QStringList{"analyze","plan","reviewEditor"}.contains(operation)) return false;
        const auto cid = single.value("connectionId").toString();
        const auto model = lockedVisionId(db.get("connections",cid));
        const auto job = db.get("jobs",key);
        const auto sender = db.get("chat/"+job.value("scope").toString(),job.value("messageId").toString());
        const auto registered = db.get("connections",cid);
        const auto pid=job.value("projectId").toString();
        return !pid.isEmpty() && job.value("scope")==pid && scope()==pid && current.value("id")==pid &&
            !db.get("paused",pid).value("value").toBool() && cid==activeConnectionId() &&
            !model.isEmpty() && single.value("model")==model &&
            job.value("status")=="running" && job.value("singleVisionAtSend")==single &&
            job.value("connectionId")==cid && job.value("requestedModel")==model &&
            sender.value("role")=="user" && sender.value("singleVisionAtSend")==single &&
            sender.value("connectionId")==cid && sender.value("requestedModel")==model &&
            connection.value("id")==cid && connection.value("kind")=="api" &&
            connection.value("endpoint")==registered.value("endpoint") &&
            connection.value("model")==model && connection.value("visionModel")==model &&
            connection.value("vision")==true && connection.value("visionAuto")==false;
    };
    if (!singleCurrent()) { done({}, "单模型连接已变化，未发送。"); return; }
    // Worker-only marker: never accept it from a generic caller or from the model.
    if(request.contains(FlashEvidence::marker)||request.contains(FlashEvidence::receipt)){
        done({}, "在线首剪入口不符，未发送。");return;
    }
    bool flashEvidence=false;
    int flashPictures=0;
#ifdef Q_OS_MACOS
    const auto locked=db.get("connections",single.value("connectionId").toString());
    flashEvidence=!single.isEmpty() &&
        (single.value("model")==FlashEvidence::model || locked.value("endpoint")==FlashEvidence::base);
    if(flashEvidence){
        if(!flashOriginJobOwnerCurrent(dispatch)){
            done({}, "在线首剪会话已变化，未发送。");return;
        }
        const auto whole=dispatch.value("providerWholeScopeAtSend").toObject();
        if(single.value("model")!=FlashEvidence::model || locked.value("endpoint")!=FlashEvidence::base ||
           connection.value("endpoint")!=FlashEvidence::base || connection.value("model")!=FlashEvidence::model ||
           connection.value("apiKey").toString().isEmpty() || dispatch.value("sourceStudy")!=false ||
           dispatch.value("scope")!=dispatch.value("projectId") || dispatch.value("manager")==true ||
           whole.value("sourcePolicy")!="current_imported" || !dispatch.value("sourceScopeCertificate").isObject() ||
           !dispatch.value("attachments").toArray().isEmpty() || request.value("sourceStudy")!=false){
            done({}, "在线首剪模型、地址或素材范围不符，未发送。");return;
        }
        if(operation=="analyze"){
            flashPictures=int(request.value("sampling").toObject().value("samples").toArray().size());
            if(request.value("assetKind")!="video" || request.value("sourceRanges").toArray().isEmpty() ||
               request.contains("audio") || request.contains("visualTextStudy") || request.contains("multimodalEvidenceVersion") ||
               flashPictures<1 || flashPictures>2048){
                done({}, "在线首剪抽帧范围不符，未发送。");return;
            }
        }else{
            const auto mode=request.value("executionMode").toString();
            if(operation!="plan" || dispatch.value("checkingCompletion")==true || dispatch.value("manualContinuation")==true ||
               dispatch.value("planValidationAttempts").toInt()!=0 || dispatch.value("planFeedback").isString() ||
               request.contains("planFeedback") || request.contains("reviewRevision") || request.contains("typedIntentContract") ||
               request.contains("dialogueContract") || request.contains("opaqueFinitePlan") || request.contains("opaqueWholePlan") ||
               (!mode.isEmpty()&&mode!="plan") || !request.value("providerEnvelope").isObject()){
                done({}, "本轮只接纳首次在线编排，未发送后续请求。");return;
            }
        }
    }
#endif
    // Bidirectional reservation: no generic worker, old mixed transport,
    // partial grant or additional owner may enter with any planner marker.
    if(((lane&selectedPlanBit)&&!ordinaryPlanner)||ordinaryPlanner!=bool(selectedPlan)||
       ordinaryPlanner!=(operation=="ordinarySelectedPicturePlan")||
       ordinaryPlanner!=connection.contains("ordinaryPlanner")||ordinaryPlanner!=request.contains("reviewJson")||
       request.contains("ordinaryPlanner")||connection.contains("reviewJson")||
       (ordinaryPlanner&&(onStage||nativeRolePhase||mixedOwner||selectedPhase||workers.contains(key)||cliWorkers.contains(key)))){
        done({},"编排授权已变化。");return;
    }
    QJsonObject plannerPin;
    QString plannerHelper;
    if(ordinaryPlanner){
        try{
            plannerHelper=helperPath();
            if(selectedPlanHelper(plannerHelper))plannerPin=selectedPlanWorkerPin(key,selectedPlan);
        }catch(...){done({},"编排授权已变化。");return;}
        if(plannerPin.isEmpty()){done({},"编排助手不可用。");return;}
    }
    const bool pairedPlanner=lane==1,pairedVision=lane==2;
    const auto owner=lane?db.get("jobs",key):QJsonObject{};
    const auto reg=lane?db.get("connections",owner.value("connectionId").toString()):QJsonObject{};
    const auto selected=owner.value("requestedModel").toString();
    const auto recog=pairedVision?sourceRecognitionRequestSnapshot({}).value("route").toObject():QJsonObject{};
    const auto approved=reg.value("endpoint").toString();
    const auto pinnedModel=pairedPlanner?selected:recog.value("visionModel").toString();
    const bool ordinaryVision=lane==8&&selectedRecognition.context.ordinary;
    const auto ordinaryURL=ordinaryVision?selectedRecognition.context.snapshot.value("finalVisualEndpoint").toString():QString{};
    const auto ordinaryModel=ordinaryVision?selectedRecognition.context.snapshot.value("route").toObject().value("visionModel").toString():QString{};
    const auto workerCurrent=[this,key,lane,owner,reg,recog,request,connection,operation,selected,approved,pinnedModel,nativeRolePhase,mixedOwner,selectedPhase,
                              ordinaryVision,ordinaryURL,ordinaryModel,ordinaryPlanner,selectedPlan,plannerPin,plannerHelper,singleCurrent](bool handoff){
        if(!singleCurrent())return false;
        if(ordinaryPlanner){
            try{
                namespace C=SourceUnderstandingCatalog;
                const auto pid=owner.value("projectId").toString(),mid=owner.value("messageId").toString();
                const auto cid=owner.value("connectionId").toString();
                if(shuttingDown||!activeJobs.contains(key)||!C::id(pid)||!C::id(mid)||!C::id(cid)||
                   current.value("id")!=pid||scope()!=pid||owner.value("scope")!=pid||owner.value("id")!=key||
                   owner.value("status")!="running"||owner.value("stage")!="plan"||owner.value("requiresTimelineEdit")!=true||
                   db.get("paused",pid).value("value").toBool()||db.get("jobs",key)!=owner||db.get("connections",cid)!=reg||
                   mixedCompositionRuns.contains(key)||normalRoleWorkerReservation(key)!=selectedPlanLane||
                   !selectedPlanReserved(key)||plannerHelper!=helperPath()||!selectedPlanHelper(plannerHelper)||
                   selectedPlanWorkerPin(key,selectedPlan)!=plannerPin)return false;
                const auto user=C::ownerRow(db,pid,mid);
                const auto identity=owner.value("sourceUnderstandingMultiRoleGrant").toObject();
                const auto head=db.get("jobHeads",key);
                if(!OwnerAuthorityExclusive::only(OwnerAuthorityExclusive::Family::MixedComposition,owner,head)||
                   OwnerAuthorityExclusive::any(owner,head,{"directMixedOwnerProof","mixedCompositionAttempted",
                     "sourceUnderstandingMultiRoleNativeReceipt"})||
                   user.value("status")!="running"||identity.value("epoch").toInteger(-1)!=qint64(epochs.value(key))||
                   !selectedPlanEnvelope(owner,user,reg,request,plannerPin))return false;
                // Final owner check includes the live credential, selected
                // evidence and consent. Claim once and hand off once only.
                return selectedPlanWorkerCurrent(key,request,selectedPlan,handoff);
            }catch(...){return false;}
        }
        if(normalRoleWorkerReservation(key)!=lane)return false;
        if(connection.contains("ordinaryVisual")!=ordinaryVision)return false;
        if(lane==8)return !nativeRolePhase&&!mixedOwner&&operation=="analyze"&&
            (!ordinaryVision||(!ordinaryURL.isEmpty()&&!ordinaryModel.isEmpty()&&
             SourceUnderstandingPlanProof::ordinaryRecognitionDestination(reg.value("endpoint").toString())==ordinaryURL&&
             connection.value("endpoint")==ordinaryURL&&connection.value("visionModel")==ordinaryModel))&&
            selectedRecognitionWorkerCurrent(key,request,selectedPhase,handoff);
        if(selectedPhase)return false;
        if(lane==4)return !nativeRolePhase&&operation=="sourceUnderstandingMultiRolePlan"&&
            mixedCompositionWorkerCurrent(key,request,mixedOwner,handoff);
        if(mixedOwner||operation=="sourceUnderstandingMultiRolePlan")return false;
        if(!lane)return !nativeRolePhase;
        if((lane!=1&&lane!=2)||!nativeRolePhase||!nativeRolePhase()||shuttingDown||!activeJobs.contains(key)||
           db.get("jobs",key)!=owner||owner.value("status")!="running"||db.get("connections",owner.value("connectionId").toString())!=reg||
           connection.value("kind")!="api"||connection.value("endpoint")!=approved||connection.value("model")!=selected||
           !connection.value("apiKey").toString().isEmpty()||pinnedModel.isEmpty()||pinnedModel.size()>128)return false;
        if(lane==1)return key==normalRoleJob&&operation=="roleCompositionSemanticCandidate"&&normalRolePlannerEgressCurrent(key,request);
        const auto mid=owner.value("messageId").toString(),queue=owner.value("sourceUnderstandingQueue").toString();
        const auto origin=db.get(H::space+"/childOrigin",mid);
        return key==normalRoleChildJob&&operation=="analyze"&&normalRolePending&&
            origin==QJsonObject{{"project",owner.value("projectId")},{"parent",normalRoleJob},{"child",mid}}&&
            db.get(H::space+"/childJob",key)==origin&&normalRolePending->childBinding().value("job")==key&&
            normalRoleChildCurrent(mid,queue)&&normalRolePending->envelope().value("snapshot").toObject().value("route")==recog&&
            recog.value("kind")=="api"&&recog.value("selectedModel")==selected&&recog.value("endpoint")==approved&&
            recog.value("connectionId")==owner.value("connectionId")&&connection.value("visionModel")==pinnedModel&&connection.value("vision")==true&&
            request.value("multimodalEvidenceVersion")==1&&request.value("assetKind")=="video"&&request.value("sourceStudy")==false&&
            RoleCompositionPlan::keys(request,{"op","multimodalEvidenceVersion","path","assetKind","sourceRanges","durationMs","sourceStudy","sampling","sourceKey","cacheDir","connection"});
    };
    const bool nativeRemoteAnalysis = lane||operation == "readonlyIntentProposal" || operation == "normalDraftIntentProposal" || (operation == "analyze" &&
        (provider == "api" || (provider == "gemini" && !connection.value("apiKey").toString().isEmpty())) &&
        (connection.value("vision").toBool() || request.value("remoteVision").toBool() ||
         !connection.value("visionModel").toString().isEmpty()));
    if (nativeRemoteAnalysis && shuttingDown) return;
    if(!workerCurrent(false)){done({},"素材模型授权已变化。");return;}
    QString pinnedURL;
    if(pairedPlanner||pairedVision){
        QUrl url(approved,QUrl::StrictMode);
        if(!approved.startsWith("http://127.0.0.1:")||!url.isValid()||url.host()!="127.0.0.1"||url.port()<=0||
           !url.userInfo().isEmpty()||url.hasQuery()||url.hasFragment()||
           !QStringList{"","/","/v1","/v1/","/chat/completions","/v1/chat/completions"}.contains(url.path(QUrl::FullyEncoded))){
            done({},"素材模型授权已变化。");return;
        }
        auto path=url.path();while(path.endsWith('/'))path.chop(1);
        if(!path.endsWith("/chat/completions"))path+="/chat/completions";
        url.setPath(path);pinnedURL=url.toString(QUrl::FullyEncoded);
    }
    const QJsonObject worker{{"requestId", newId()}, {"jobId", Diagnostics::id(key)}, {"operation", operation},
        {"provider", QStringList{"api", "local", "codex", "gemini", "antigravity", "fish", "azure"}.contains(provider)
            ? provider : QString{}}};
    QElapsedTimer started;
    started.start();
    const auto report = [worker, started](const QString &reason, int jsonError = 0) {
        auto data = worker;
        data["elapsedMs"] = started.elapsed();
        data["status"] = reason.isEmpty() ? "completed" : "failed";
        if (!reason.isEmpty()) data["reason"] = reason;
        if (jsonError) data["jsonError"] = jsonError;
        Diagnostics::record("worker.finished", data, reason.isEmpty() ? Diagnostics::Level::Info : Diagnostics::Level::Warning);
    };
    const auto exe = ordinaryPlanner ? plannerHelper : helperPath();
    if(flashEvidence&&!FlashEvidence::sameBundleHelper(exe)){
        done({}, "找不到同包在线首剪助手，未发送。");return;
    }
    if (exe.isEmpty()) {
        report("worker_not_found");
        done({}, "找不到应用内置的 AI 助手");
        return;
    }
    if (workers.contains(key) || cliWorkers.contains(key) || videoTasks.contains(key)) {
        report("worker_busy");
        done({}, "操作已经在进行");
        return;
    }
    if (request.take("videoUnderstanding").toBool()) {
        if (lane || flashEvidence || operation!="analyze" || !activeJobs.contains(key) ||
            request.contains("multimodalEvidenceVersion") || request.contains("visualTextStudy") ||
            !connection.value("vision").toBool() || connection.value("model").toString()!=connection.value("visionModel").toString()) {
            done({},"当前识别任务不允许发送视频。"); return;
        }
        launchVideoTask(key,request,[workerCurrent]{ return workerCurrent(true); },done,onStage);
        return;
    }
    // Preserve single-model ownership checks above, but give local pixel
    // measurement only the requested timestamps and no remote credentials.
    if (request.take("measureVideoScenes").toBool()) {
        if (lane || flashEvidence || operation!="analyze" || !request.contains("nativeVisualEvidenceVersion")) {
            done({},"本机画面核对范围无效。"); return;
        }
        request["connection"]=QJsonObject{{"kind","local"},{"vision",false}};
        request.remove("audio");
        request["sourceStudy"]=false;
    }
    // A reservation can only refuse work. Never replay an uncertain request,
    // even if the process terminates before it delivers its first byte.
    std::shared_ptr<FlashOriginRun> flashRun;
    QString flashLedgerKey,flashRequestHash,flashAsset;
    QJsonObject flashClaim,flashPlanObservations;
    if(flashEvidence){
        bool reserved=false;
        try{
            db.transaction([&]{
                const auto pid=dispatch.value("projectId").toString(),mid=dispatch.value("messageId").toString();
                const auto proof=dispatch.value("providerWholeScopeAtSend").toObject();
                const auto sources=proof.value("sources").toObject();
                const auto doc=db.get("documents",pid);
                if(!singleCurrent()||!flashOriginJobOwnerCurrent(dispatch)||mid.isEmpty()||sources.isEmpty()||
                   !doc.value("clips").isArray()||!doc.value("clips").toArray().isEmpty()||
                   db.get("jobs",key)!=dispatch||dispatch.value("id")!=key||dispatch.value("wantsExport").toBool())return;
                const auto ledgerKey=QString::fromLatin1(QCryptographicHash::hash(
                    QJsonDocument(QJsonArray{pid,mid}).toJson(QJsonDocument::Compact),QCryptographicHash::Sha256).toHex());
                auto claims=db.get("singleVisionHandoffs",ledgerKey);
                if(!claims.isEmpty()&&(claims.value("job")!=key||!claims.value("assets").isObject()||claims.contains("planner")))return;
                const auto basis=flashOriginBasis(dispatch,doc);
                if(basis.isEmpty())return;
                flashRun=flashOriginRun;
                if(claims.isEmpty()){
                    if(operation!="analyze" || !flashRun || !flashRun->basis.isEmpty())return;
                    flashRun->basis=basis;
                }
                if(!flashRun || flashRun->consumed || flashRun->basis!=basis ||
                   flashRun->session!=selectedHistorySession || flashRun->epoch!=epochs.value(key) ||
                   !flashRun->planner.isEmpty())return;
                auto assets=claims.value("assets").toObject();
                if(assets.size()!=flashRun->observations.size())return;
                for(auto it=assets.constBegin();it!=assets.constEnd();++it)
                    if(flashRun->observations.value(it.key()).toObject().value("frames")!=it.value())return;
                if(operation=="analyze"){
                    const auto aid=dispatch.value("analysisAssetId").toString();
                    const auto source=sources.value(aid).toObject();
                    const auto duration=source.value("durationMs").toInteger(-1);
                    const auto samples=request.value("sampling").toObject().value("samples").toArray();
                    if(aid.isEmpty()||assets.contains(aid)||source.value("id")!=aid||source.value("available")!=true||
                       source.value("kind")!="video"||source.value("path")!=request.value("path")||
                       source.value("ranges")!=request.value("sourceRanges")||duration<=0||duration>2048000||
                       duration!=request.value("durationMs").toInteger(-1)||flashPictures!=(duration+999)/1000)return;
                    for(qint64 i=0;i<samples.size();++i){
                        const auto s=samples.at(i).toObject();
                        if(s.size()!=3||s.value("startMs").toInteger(-1)!=i*1000||s.value("sampleMs").toInteger(-1)!=i*1000||
                           s.value("endMs").toInteger(-1)!=qMin<qint64>(duration,i*1000+1000))return;
                    }
                    flashAsset=aid;
                    assets[aid]=flashPictures;
                }else{
                    QSet<QString> verified;
                    for(const auto &entry:dispatch.value("analysis").toArray()){
                        const auto r=entry.toObject();const auto aid=r.value("assetId").toString();
                        if(aid.isEmpty()||verified.contains(aid)||!assets.contains(aid)||!sources.contains(aid)||
                           r.value("sourceRanges")!=sources.value(aid).toObject().value("ranges"))return;
                        verified.insert(aid);
                    }
                    if(verified.size()!=sources.size()||assets.size()!=sources.size())return;
                    flashPlanObservations=flashOriginObservations(dispatch,flashRun->observations);
                    if(flashPlanObservations.isEmpty())return;
                    claims["planner"]=true;
                }
                // The full request carries a credential. Hash only the bounded recipe
                // or already-projected plan envelope, never connection or raw stdin.
                QJsonObject projected;
                if(operation=="analyze"){
                    projected={{"assetId",flashAsset},{"sampling",request.value("sampling")},
                               {"sourceRanges",request.value("sourceRanges")}};
                }else{
                    // Swift verifies this exact envelope SHA against the canonical payload.
                    const auto payloadHash=request.value("providerEnvelope").toObject().value("sha256").toString();
                    static const QRegularExpression hex(QStringLiteral(R"(\A[0-9a-f]{64}\z)"));
                    if(!hex.match(payloadHash).hasMatch())return;
                    projected={{"payloadSha256",payloadHash}};
                }
                flashRequestHash=ScopeEvidence::snapshotHash(QJsonObject{{"operation",operation},
                    {"attempt",worker.value("requestId")},{"basisHash",ScopeEvidence::snapshotHash(basis)},{"input",projected}});
                if(projected.isEmpty() || flashRequestHash.isEmpty())return;
                claims["job"]=key;claims["assets"]=assets;
                flashLedgerKey=ledgerKey;flashClaim=claims;
                db.put("singleVisionHandoffs",ledgerKey,claims);
                require(db.get("singleVisionHandoffs",ledgerKey)==claims,"画面请求记录不可用");
                reserved=true;
            });
        }catch(...){reserved=false;}
        if(!reserved || flashOriginRun!=flashRun){done({},"本轮来源或请求已变化，不重复发送。");return;}
    }
    const auto flashCurrent=[this,key,flashRun,flashAsset,flashLedgerKey,flashClaim,stage=dispatch.value("stage")]{
        if(!flashRun || flashOriginRun!=flashRun || flashRun->consumed ||
           flashRun->session!=selectedHistorySession || flashRun->epoch!=epochs.value(key) ||
           !flashRun->planner.isEmpty())return false;
        const auto job=db.get("jobs",key);
        return flashOriginJobOwnerCurrent(job) && job.value("stage")==stage &&
             (flashAsset.isEmpty() || job.value("analysisAssetId")==flashAsset) &&
            db.get("singleVisionHandoffs",flashLedgerKey)==flashClaim &&
            flashOriginBasis(job,db.get("documents",job.value("projectId").toString()))==flashRun->basis;
    };
    Diagnostics::record("worker.started", worker);
    auto p = new AssistantProcess(this);
    workers.insert(key, p);
    // This comes from the native call site, not a model-provided field.
    // Native-owned observations must never self-renew their source send
    // authority inside the helper after a malformed response.
    if (operation == "analyze") request["nativeManagedVisualRequest"] = true;
    if (flashEvidence) request[FlashEvidence::marker] = true;
    p->setProperty("nativeRemoteAnalysis", nativeRemoteAnalysis);
    if (request["op"] == "speak" || request["op"] == "separateVocals")
        request["speechMode"] = speechMode();
    auto bytes = QJsonDocument(request).toJson(QJsonDocument::Compact);
    // The text-only Swift helper needs no inherited credentials, loader
    // overrides, proxies or provider/feature flags. Mac passes this exact
    // dictionary to posix_spawn. The credential remains stdin-only.
    auto env = (ordinaryPlanner || flashEvidence) ? QProcessEnvironment{} : QProcessEnvironment::systemEnvironment();
    // Process-private restrictions, never copied from the caller's environment,
    // model, persisted job or network data. Each helper has one operation.
    env.remove("ANTCUT_INTERNAL_NORMAL_ROLE_URL");env.remove("ANTCUT_INTERNAL_NORMAL_ROLE_MODE");env.remove("ANTCUT_INTERNAL_NORMAL_ROLE_MODEL");
    env.remove("ANTCUT_INTERNAL_ORDINARY_VISION_URL");env.remove("ANTCUT_INTERNAL_ORDINARY_VISION_MODEL");
    for(const auto&name:env.keys())
        if(name.startsWith("ANTCUT_INTERNAL_ORDINARY_PLANNER_"))env.remove(name);
    if(ordinaryPlanner){
        env.insert("ANTCUT_INTERNAL_ORDINARY_PLANNER_URL",plannerPin.value("url").toString());
        env.insert("ANTCUT_INTERNAL_ORDINARY_PLANNER_MODEL",plannerPin.value("model").toString());
        env.insert("ANTCUT_INTERNAL_ORDINARY_PLANNER_REVIEW_SHA256",plannerPin.value("reviewSHA").toString());
    }
    if(ordinaryVision){
        env.insert("ANTCUT_INTERNAL_ORDINARY_VISION_URL",ordinaryURL);
        env.insert("ANTCUT_INTERNAL_ORDINARY_VISION_MODEL",ordinaryModel);
    }
    if(!pinnedURL.isEmpty()){
        env.insert("ANTCUT_INTERNAL_NORMAL_ROLE_URL",pinnedURL);env.insert("ANTCUT_INTERNAL_NORMAL_ROLE_MODEL",pinnedModel);
        env.insert("ANTCUT_INTERNAL_NORMAL_ROLE_MODE",pairedPlanner?"picture-plan":"visual-observe");
    }
#ifndef Q_OS_WIN
    if(!ordinaryPlanner && !flashEvidence)env.insert("PATH",
               QDir::homePath() + "/.local/bin:" + QDir::homePath() +
                   "/.npm-global/bin:/opt/homebrew/bin:/usr/local/bin:" + env.value("PATH", "/usr/bin:/bin"));
#endif
    auto delivered = std::make_shared<bool>(false);
    std::function<void()> drainStages;
    if (onStage) {
        const auto token = request["progressToken"].toString();
        struct StageBuffer {
            QByteArray line;
            bool discard = false;
        };
        auto pending = std::make_shared<StageBuffer>();
        drainStages = [p, token, onStage, pending] {
            auto &[line, discard] = *pending;
            const auto chunk = p->readAllStandardError();
            for (const auto byte : chunk) {
                if (byte == '\n') {
                    if (!discard && !line.isEmpty()) {
                        const auto event = QJsonDocument::fromJson(line).object();
                        if (event["event"] == "workerStage" && event["token"] == token)
                            onStage(event["stage"].toString());
                    }
                    line.clear();
                    discard = false;
                } else if (line.size() < 512) {
                    line.append(byte);
                } else {
                    discard = true;
                }
            }
        };
        connect(p, &AssistantProcess::readyReadStandardError, this, drainStages);
    }
    using UsageStep = SelectedPlanUsage::Step;
    const auto note = [this, attempt = ordinaryPlanner ? SelectedPlanUsage::Attempt::from(owner)
                                                      : SelectedPlanUsage::Attempt{}](UsageStep step) {
        try {
            attempt.record(db, step);
        } catch (...) {
            // Diagnostic already recorded. Approval must be durable before
            // this worker can start; failure to upgrade keeps uncertainty.
            return false;
        }
        // Never emit UI callbacks synchronously before the handoff check.
        QTimer::singleShot(0, this, [this] { emit usageChanged(); });
        return true;
    };
    const bool studyWriting = operation == "learn" && request.value("dimensions").toArray().contains("writing");
    auto finish = [this, key, p, done, delivered, drainStages, report, ordinaryPlanner, selected, note, singleCurrent, studyWriting, learning = operation == "learn",
                   flashEvidence,flashPictures,flashRun,flashCurrent,flashAsset,flashRequestHash,
                   flashPlanObservations,flashLedgerKey,flashClaim](QString err, const QString &processReason = {}) {
        if (*delivered)
            return;
        *delivered = true;
        if (drainStages)
            drainStages();
        const bool ownsWorker=workers.value(key)==p;
        if (ownsWorker)
            workers.remove(key);
        auto data = p->readAllStandardOutput();
        if(ordinaryPlanner&&(!ownsWorker||!activeJobs.contains(key)||!err.isEmpty()||data.size()>256*1024)){
            data.clear();
            if(err.isEmpty())err="编排请求未完成。";
        }
        QJsonParseError parseError;
        auto json = QJsonDocument::fromJson(data, &parseError).object();
        // Consume the worker-only proof. The return object, job/chat rows and
        // all subsequent worker envelopes still never contain this raw proof.
        const auto flashReceipt=json.take(FlashEvidence::receipt);
        if(flashEvidence&&(!ownsWorker || !err.isEmpty() || json.contains("error") ||
                !FlashEvidence::validReceipt(flashReceipt,flashPictures))){
            const auto workerError=json.value("error").toString();
            const bool trustedLocalError=ownsWorker && err.isEmpty() && json.size()==1 &&
                QStringList{"模型服务未授权，未重试","模型服务限流，未重试","账号速率受限，未重试","模型服务繁忙，未重试","账号额度受限，未重试","账号未开放此模型，未重试","模型服务未确认，未重试","在线首剪传输未确认，未重试","在线首剪超时，未重试",
                            "在线首剪模型或地址不符，未发送","在线首剪答复未完整核对，未接纳"}.contains(workerError);
            json={};
            err=trustedLocalError?workerError:QStringLiteral("在线首剪请求未确认，未重试。");
        }
        if(!singleCurrent()){
            const auto usage = json.value("usage");
            json = {};
            if(usage.isObject())json["usage"] = usage;
            err = "单模型连接已变化，结果未采用。";
        }else if (flashEvidence && err.isEmpty()) {
            const auto remember=[&]{
                if(!flashCurrent())return false;
                const auto seal=flashReceipt.toObject();
                const auto receiptHash=ScopeEvidence::snapshotHash(seal),setHash=FlashEvidence::receiptSetHash(seal);
                if(receiptHash.isEmpty() || setHash.isEmpty())return false;
                const QJsonObject entry{{"requestHash",flashRequestHash},{"receiptHash",receiptHash},{"receiptSetHash",setHash},
                    {"requests",seal.value("batchCount")},{"frames",flashPictures}};
                if(!flashAsset.isEmpty()){
                    const auto segments=json.value("analysis").toObject().value("segments");
                    if(flashRun->observations.contains(flashAsset) || !segments.isArray() ||
                       segments.toArray().size()!=flashPictures)return false;
                    const auto segmentsHash=ScopeEvidence::snapshotHash(QJsonObject{{"segments",segments}});
                    if(segmentsHash.isEmpty())return false;
                    auto observed=entry;
                    observed.insert("segmentsHash",segmentsHash);
                    flashRun->observations.insert(flashAsset,observed);
                }else{
                    const auto job=db.get("jobs",key),checked=flashOriginObservations(job,flashRun->observations);
                    const auto cmds=json.value("commands").toArray();
                    if(checked.isEmpty() || checked!=flashPlanObservations || cmds.size()!=1)return false;
                    const auto cmd=cmds.first().toObject();
                    if(cmd.size()!=2 || cmd.value("type")!="assembleVideo" || cmd.value("segments").toArray().isEmpty())return false;
                    auto plan=entry;
                    plan.insert("commandHash",ScopeEvidence::snapshotHash(cmd));
                    plan.insert("observationsHash",ScopeEvidence::snapshotHash(checked));
                    plan.insert("ledgerKey",flashLedgerKey);
                    plan.insert("ledgerHash",ScopeEvidence::snapshotHash(flashClaim));
                    if(plan.value("commandHash").toString().isEmpty() ||
                       plan.value("observationsHash").toString().isEmpty() ||
                       plan.value("ledgerHash").toString().isEmpty())return false;
                    flashRun->planner=plan;
                }
                return true;
            };
            bool kept=false;
            try{kept=remember();}catch(const std::exception &){}
            if(!kept){
                const auto usage=json.value("usage");
                json={};
                if(usage.isObject())json["usage"]=usage;
                err=QStringLiteral("本轮在线回执与草稿不一致，未采用。");
            }
        }
        if(flashEvidence && !err.isEmpty() && flashOriginRun==flashRun)flashOriginRun.reset();
        if(flashEvidence && err.isEmpty()){
            // Local numeric observation only. No prompts, names, reply text or provider IDs.
            const auto seal=flashReceipt.toObject();
            Diagnostics::record("worker.flash_receipt_validated",
                {{"jobId",Diagnostics::id(key)},{"model",FlashEvidence::model},{"batchCount",seal.value("batchCount")},
                 {"imageCount",flashPictures},{"receiptSetSha256",FlashEvidence::receiptSetHash(seal)}});
        }
        if(ordinaryPlanner&&err.isEmpty()&&!selectedPlanResult(json,selected)){
            const auto reason=json.value("error").toString();
            // Only exact pre-POST singletons from the still-owned local helper.
            // Arbitrary error text, a network failure or a missing result never qualifies.
            if (!shuttingDown && (data == QByteArrayLiteral(R"({"error":"编排资料校验失败"})") ||
                                  data == QByteArrayLiteral(R"({"error":"编排授权已变化"})")))
                note(UsageStep::LocalRefusal);
            const QJsonObject counted{{"error","编排结果无效"},
                {"usage",QJsonObject{{"provider","api"},{"model",selected},{"remoteRequests",1}}}};
            if(json!=counted)json={};
            err=QStringList{"编排授权已变化","编排资料校验失败","编排请求未完成","编排结果无效"}.contains(reason)?
                reason:QStringLiteral("编排结果无效");
        }
        if (err.isEmpty())
            // Read the optional worker error without inserting an absent key.
            // Strict one-shot provider contracts bind the exact result object.
            err = json.value("error").toString();
        if (err.isEmpty() && json.isEmpty())
            err = "AI 助手没有返回可读结果";
        const auto reason = !processReason.isEmpty() ? processReason : err.isEmpty() ? QString{} : Diagnostics::errorCode(err);
        if (learning && reason.isEmpty()) {
            const auto style = json.value("style").toObject();
            const bool available = !style.value("features").toObject().value("coverHash").toString().isEmpty();
            const bool video = style.value("referenceStudy").toObject().value("sampledFrames").toInt() > 0;
            QJsonObject fields{{"jobId", Diagnostics::id(key)}, {"result", available ? "available" : "fallback"}};
            if (!available) fields["reason"] = video ? "cover_unavailable" : "no_sample_frame";
            Diagnostics::record("style.cover", fields);
        }
        if (studyWriting) {
            const auto study = json.value("style").toObject().value("referenceStudy").toObject();
            const auto traits = study.value("narrative").toObject();
            const bool writing = study.value("writingStudied").toBool();
            const auto issue = !reason.isEmpty() ? reason : !writing ? QStringLiteral("no_writing_evidence")
                : traits.isEmpty() ? QStringLiteral("rules_only") : QString{};
            QJsonObject observation{{"jobId", Diagnostics::id(key)}, {"count", traits.size()},
                {"result", !reason.isEmpty() ? "failed" : issue.isEmpty() ? "available" : "fallback"}};
            if (!issue.isEmpty()) observation["reason"] = issue;
            Diagnostics::record("style.narrative", observation, reason.isEmpty() ? Diagnostics::Level::Info : Diagnostics::Level::Warning);
        }
        report(reason, !data.isEmpty() ? int(parseError.error) : 0);
        if (!shuttingDown) {
            try {
                done(json, err);
            } catch (const std::exception &e) {
                if (activeJobs.contains(key))
                    failJob(key, QString::fromUtf8(e.what()));
                else
                    failure(QString::fromUtf8(e.what()));
            }
        }
    };
#ifdef Q_OS_MAC
    if (ordinaryPlanner) {
        connect(p, &AssistantProcess::failedToStart, this, [note] { note(UsageStep::NotDispatched); });
        connect(p, &AssistantProcess::requestPipeClosed, this, [this, p, key, note](bool complete) {
            if (!shuttingDown && workers.value(key) == p && activeJobs.contains(key))
                note(complete ? UsageStep::Dispatched : UsageStep::NotDispatched);
        });
    }
    connect(p, &AssistantProcess::failedToStart, this, [finish, p](const QString &error) {
        p->deleteLater();
        finish(error, "worker_start_failed");
    });
#else
    p->setProgram(exe);
    p->setProcessEnvironment(env);
    connect(p, &AssistantProcess::started, this, [this, p, bytes, key, nativeRemoteAnalysis, workerCurrent] {
        // A stop while the HTTP analysis child was still starting must
        // not feed the old request into a newly started process.
        if (nativeRemoteAnalysis && (workers.value(key) != p||!workerCurrent(true))) {
            p->kill();
            return;
        }
        p->write(bytes);
        p->closeWriteChannel();
    });
    connect(p, &AssistantProcess::errorOccurred, this, [finish, p](QProcess::ProcessError e) {
        if (e == QProcess::FailedToStart) {
            p->deleteLater();
            finish(p->errorString(), "worker_start_failed");
        }
    });
#endif
    connect(p, &AssistantProcess::finished, this, [finish, p, ordinaryPlanner](int code, QProcess::ExitStatus status) {
        p->deleteLater();
        finish(status == QProcess::CrashExit || (ordinaryPlanner&&code!=0) ? "助手进程已停止" : QString());
    });
    auto timeout = new QTimer(p);
    if (nativeRemoteAnalysis) timeout->setObjectName("nativeRemoteAnalysisDeadline");
    timeout->setSingleShot(true);
    const bool httpConnection = connection["kind"] == "api" ||
        (connection["kind"] == "gemini" && !connection["apiKey"].toString().isEmpty());
    const bool apiTest = operation == "test" && httpConnection;
    const bool apiPlan = operation == "plan" && httpConnection;
    const bool apiModels = operation == "models" && connection["kind"] == "api";
    int seconds = 15 * 60;
    if (apiTest) seconds = 25;
    else if (apiPlan || ordinaryPlanner) seconds = 125; // Swift POST deadline: 90s
    else if (apiModels) seconds = 75;
    else if (key == "voiceModel/install") seconds = 60 * 60;
    else if (operation == "separateVocals") seconds = 24 * 60 * 60;
    timeout->setInterval(seconds * 1000);
    connect(timeout, &QTimer::timeout, p, [p, finish, apiTest, apiModels, apiPlan, ordinaryPlanner] {
        auto message = QStringLiteral("AI 助手超时，可以重试本步");
        if (apiTest) message = QStringLiteral("连接测试超时，请检查网络和服务地址后重试");
        if (apiModels) message = QStringLiteral("获取模型超时，可以重试或手动填写模型 ID");
        if (apiPlan) message = QStringLiteral("生成剪辑计划超时，模型未及时返回完整结果，可重试");
        if (ordinaryPlanner) message = QStringLiteral("编排请求超时。");
        p->kill();
        finish(message);
    });
    if(selectedPhase){
        auto *guard=new QTimer(p);
        guard->setInterval(120);
        // Complements native synchronous mutations for external file
        // replacement noticed after handoff. Never grants egress itself.
        connect(guard,&QTimer::timeout,this,[this,key,p,selectedPhase]{
            if(workers.value(key)!=p||selectedRecognition.phase!=selectedPhase)return;
            try{if(selectedPhase->current())return;}catch(...){}
            observeSelectedRecognition(true);
        });
        guard->start();
    }
#ifdef Q_OS_MAC
    // A durable approval is required before the final owner check, not
    // between that check and start(). It can veto only; it grants nothing.
    if (ordinaryPlanner && !note(UsageStep::Approved)) {
        p->deleteLater();
        finish(SelectedPlanUsage::approvalWriteFailed, SelectedPlanUsage::approvalWriteFailedCode);
        return;
    }
#endif
    timeout->start();
#ifdef Q_OS_MAC
    bool flashMayStart=true;
    if(flashEvidence){
        try{flashMayStart=!*delivered && workers.value(key)==p && flashCurrent();}
        catch(const std::exception &){flashMayStart=false;}
    }
    if((nativeRemoteAnalysis&&workers.value(key)!=p)||!workerCurrent(true)||!flashMayStart||
       (ordinaryPlanner&&(*delivered||shuttingDown||workers.value(key)!=p||!activeJobs.contains(key)))){
        if (ordinaryPlanner) note(UsageStep::NotDispatched);
        p->deleteLater();finish("素材模型授权已变化。");return;
    }
    p->start(exe, env, bytes);
#else
    p->start();
#endif
}
