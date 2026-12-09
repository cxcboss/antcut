#include "common.h"
#include "core/edits.h"
#include "core/connectionkeys.h"
#include "core/diagnostics.h"
#include "media/mediaengine.h"
#include "studio.h"
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QFile>
#include <QHostAddress>
#include <QProcessEnvironment>
#include <QStandardPaths>
#include <QTimer>
#include <algorithm>
#include <cmath>
#ifdef Q_OS_WIN
#include <windows.h>
#endif

namespace {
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
    return configureChatModel(id, model, management, current["id"].toString());
}
bool Studio::configureChatModel(const QString &id, const QString &model, bool management, const QString &projectId) {
    bool saved = false;
    safe([&] {
        auto connection = db.get("connections", id);
        const auto kind = connection["kind"].toString();
        const auto next = model.trimmed();
        require(kind == "api" || kind == "codex" || kind == "gemini" || kind == "local", "这个连接不能作为助手模型");
        require(next.size() <= 256 && (kind != "api" || !next.isEmpty()), "请输入有效的模型 ID");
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
            auto choices = updated[key].toObject();
            if (kind != "local") choices[id] = next;
            updated[key] = choices;
            updated[management ? "managerConnectionId" : "activeConnectionId"] = id;
        }
        db.transaction([&] {
            db.put("connections", id, connection);
            db.put("app", "preferences", updated);
        });
        prefs = updated;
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
        db.put("connections", id, connection);
        emit settingsChanged();
        saved = true;
    });
    return saved;
}
void Studio::refreshChatModels(const QString &id) {
    safe([&] {
        const auto cfg = connectionConfig(id);
        require(cfg["kind"] == "api" || cfg["kind"] == "codex", "此连接可手动填写模型 ID");
        const QString key = "models/" + id;
        if (workers.contains(key)) return;
        launchWorker(key, {{"op","models"},{"connection",cfg},{"detectVision", cfg["kind"] == "api"}},
            [this, id, cfg](QJsonObject result, QString error) {
                emit modelCatalogChanged();
                auto row = db.get("connections", id);
                if (row.isEmpty() || row.value("endpoint") != cfg.value("endpoint") ||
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
                db.put("connections", id, row);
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
            ConnectionKeys::write(directory, id, key.trimmed());
            c["hasKey"] = true;
        }
        if (c["name"].toString().isEmpty())
            c["name"] = kind;
        c["id"] = id;
        c["kind"] = kind;
        db.put("connections", id, c);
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
        if (db.get("connections", id)["hasKey"].toBool())
            ConnectionKeys::remove(directory, id);
        db.erase("connections", id);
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
        require(!s["name"].toString().trimmed().isEmpty(), "请输入风格名称");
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
        s["id"] = id;
        s["version"] = s["version"].toInt() + 1;
        s["updatedAt"] = nowISO();
        db.put("styles", id, s);
        emit settingsChanged();
        feedback("风格已保存");
    });
}
void Studio::deleteStyle(const QString &id) {
    safe([&] {
        require(id != "plain" && !db.get("styles", id)["builtIn"].toBool(), "内置风格可以编辑");
        db.erase("styles", id);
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
        saveStyle({{"id", id}, {"name", name.trimmed().isEmpty() ? file.completeBaseName() : name.trimmed()}});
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
                                 db.put("styles", id, learned);
                             });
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
                             {"combine", {"正在整合参考特征", 90}}};
                         const auto entry = stages.constFind(stage);
                         const auto task = referenceStates.value(id).toMap();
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
void Studio::launchWorker(const QString &key, QJsonObject request,
                          std::function<void(QJsonObject, QString)> done,
                          std::function<void(const QString &)> onStage) {
    const auto operation = request.value("op").toString();
    const auto connection = request.value("connection").toObject();
    const auto provider = connection["kind"].toString();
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
    const auto exe = helperPath();
    if (exe.isEmpty()) {
        report("worker_not_found");
        done({}, "找不到应用内置的 AI 助手");
        return;
    }
    if (workers.contains(key) || cliWorkers.contains(key)) {
        report("worker_busy");
        done({}, "操作已经在进行");
        return;
    }
    Diagnostics::record("worker.started", worker);
    auto p = new AssistantProcess(this);
    workers.insert(key, p);
    if (request["op"] == "speak" || request["op"] == "separateVocals")
        request["speechMode"] = speechMode();
    auto bytes = QJsonDocument(request).toJson(QJsonDocument::Compact);
    auto env = QProcessEnvironment::systemEnvironment();
#ifndef Q_OS_WIN
    env.insert("PATH",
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
    auto finish = [this, key, p, done, delivered, drainStages, report](QString err, const QString &processReason = {}) {
        if (*delivered)
            return;
        *delivered = true;
        if (drainStages)
            drainStages();
        if (workers.value(key) == p)
            workers.remove(key);
        auto data = p->readAllStandardOutput();
        QJsonParseError parseError;
        auto json = QJsonDocument::fromJson(data, &parseError).object();
        if (err.isEmpty())
            err = json["error"].toString();
        if (err.isEmpty() && json.isEmpty())
            err = "AI 助手没有返回可读结果";
        const auto reason = !processReason.isEmpty() ? processReason : err.isEmpty() ? QString{} : Diagnostics::errorCode(err);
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
    connect(p, &AssistantProcess::failedToStart, this, [finish, p](const QString &error) {
        p->deleteLater();
        finish(error, "worker_start_failed");
    });
#else
    p->setProgram(exe);
    p->setProcessEnvironment(env);
    connect(p, &AssistantProcess::started, this, [p, bytes] {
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
    connect(p, &AssistantProcess::finished, this, [finish, p](int, QProcess::ExitStatus status) {
        p->deleteLater();
        finish(status == QProcess::CrashExit ? "助手进程已停止" : QString());
    });
    auto timeout = new QTimer(p);
    timeout->setSingleShot(true);
    const bool httpConnection = connection["kind"] == "api" ||
        (connection["kind"] == "gemini" && !connection["apiKey"].toString().isEmpty());
    const bool apiTest = operation == "test" && httpConnection;
    const bool apiPlan = operation == "plan" && httpConnection;
    const bool apiModels = operation == "models" && connection["kind"] == "api";
    int seconds = 15 * 60;
    if (apiTest) seconds = 25;
    else if (apiPlan) seconds = 125;
    else if (apiModels) seconds = 75;
    else if (key == "voiceModel/install") seconds = 60 * 60;
    else if (operation == "separateVocals") seconds = 24 * 60 * 60;
    timeout->setInterval(seconds * 1000);
    connect(timeout, &QTimer::timeout, p, [p, finish, apiTest, apiModels, apiPlan] {
        auto message = QStringLiteral("AI 助手超时，可以重试本步");
        if (apiTest) message = QStringLiteral("连接测试超时，请检查网络和服务地址后重试");
        if (apiModels) message = QStringLiteral("获取模型超时，可以重试或手动填写模型 ID");
        if (apiPlan) message = QStringLiteral("生成剪辑计划超时，模型未及时返回完整结果，可重试");
        p->kill();
        finish(message);
    });
    timeout->start();
#ifdef Q_OS_MAC
    p->start(exe, env, bytes);
#else
    p->start();
#endif
}
