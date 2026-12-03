#include "studio.h"
#include "common.h"
#include "core/edits.h"
#include "media/mediaengine.h"
#include <QScopeGuard>
#include "platform/voiceplayer.h"
#include <QCoreApplication>
#include <QFile>

namespace {
// Reject bursts that a speech model can return for a mismatched reference
// transcript. Even short cues must contain more than a click of audio.
bool usableSpeech(const QString &line, qint64 duration) {
    return duration >= std::min<qint64>(400, 35 * line.toUcs4().size());
}
} // namespace

QVariantMap Studio::voiceOption(const QString &id) const {
    for (const auto &entry : voices) {
        auto option = entry.toMap();
        if (option.value("id").toString() == id)
            return option;
    }
    return {};
}

void Studio::initializeVoices() {
    const auto bin = QCoreApplication::applicationDirPath();
#ifdef Q_OS_WIN
    voices.append(QVariantMap{{"id", "system"}, {"name", "Windows 系统语音"}, {"backend", "system"}});
#endif
    for (const auto &path : {bin + "/../Resources/Voices/catalog.json", bin + "/Voices/catalog.json"}) {
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly))
            continue;
        for (const auto &item : QJsonDocument::fromJson(file.readAll()).array()) {
            auto v = item.toObject();
#ifdef Q_OS_WIN
            if (v["backend"] != "azure" && v["backend"] != "edge") continue;
#endif
            if (!v["id"].toString().isEmpty() && !v["name"].toString().isEmpty())
                voices.append(QVariantMap{{"id", v["id"].toString()}, {"name", v["name"].toString()},
                                          {"detail", v["detail"].toString()}, {"backend", v["backend"].toString()}});
        }
        if (!voices.isEmpty())
            break;
    }
    if (voices.isEmpty())
        voices.append(QVariantMap{{"id", "system"}, {"name", "macOS 系统语音"}, {"backend", "system"}});
    auto st = db.get("styles", "plain");
    const bool initial = st.isEmpty();
    const bool factoryVoice = st["version"].toInt() == 1 && !st.contains("voicePreset") &&
                              st["systemVoice"] == "Tingting" && st["voice"] == "普通话 · 婷婷" &&
                              st["voiceStyleId"].toString().isEmpty() && st["ttsConnectionId"].toString().isEmpty() &&
                              st["cloneModel"].toString().isEmpty() && st["features"].toObject().isEmpty();
    if (initial || factoryVoice) {
        if (initial)
            st = {{"id", "plain"}, {"name", "自然解说"}, {"writing", "如实描述画面，使用简短自然的中文。"},
                  {"pace", "自然，给动作留白"}, {"systemVoice", "Tingting"}};
        const auto option = voices.first().toMap();
        st["voicePreset"] = option.value("id").toString();
        st["voice"] = option.value("name").toString();
        st["version"] = st["version"].toInt() + 1;
        db.put("styles", "plain", st);
    }
    auto saveBuiltIn = [this](QString id, QString name, QString writing, QString example, QString pace,
                              QString preset, int rate, QString color, int size, QString position) {
        if (!db.get("styles", id).isEmpty())
            return;
        if (voiceOption(preset).isEmpty())
            preset = "system";
        db.put("styles", id,
               {{"id", id}, {"name", name}, {"builtIn", true}, {"version", 1},
                {"writing", writing}, {"writingExample", example}, {"pace", pace},
                {"voicePreset", preset}, {"voice", voiceOption(preset).value("name").toString()},
                {"features", QJsonObject{{"rateWPM", rate}}},
                {"captionStyle", QJsonObject{{"fontSize", size}, {"color", color}, {"verticalAlign", position},
                                             {"bold", true}, {"backplate", false}, {"outlineEnabled", true}}}});
    };
    saveBuiltIn("kids-craft", "儿童手工", "面向小朋友，用活泼短句邀请一起观察。按画面动作讲步骤，揭晓成品时呼应开场。遇到剪刀等工具时可提醒请大人帮忙。",
                "猜猜这张纸会变成什么？先给小叶子涂上颜色。沿着边剪下来，看，小叶子从纸上跳出来啦！",
                "活泼，关键操作和成品展示留白", "antbot:xiaojiejie", 175, "#ffe063", 54, "bottom");
    saveBuiltIn("shop-visit", "探店剪辑", "用第一人称口语，先给画面里最有记忆点的细节，再说进店、环境、出品和可见体验。价格、位置和口味有明确依据时才讲。",
                "一进门，我先注意到了这整面开放式吧台。镜头往近一点，刚出炉的面包还在冒热气。",
                "开场利落，环境略过，出品特写留白", "antbot:narrator-shuai", 208, "#ffffff", 46, "bottom");
}

void Studio::refreshVoiceModel() {
    if (workers.contains("voiceModel/status") || workers.contains("voiceModel/install"))
        return;
    launchWorker("voiceModel/status", {{"op", "voiceModelStatus"}}, [this](QJsonObject result, QString error) {
        if (workers.contains("voiceModel/install"))
            return;
        modelState = result.toVariantMap();
        if (!error.isEmpty())
            modelState["phase"] = error;
        emit voiceModelChanged();
    });
}

void Studio::stopVoicePreview() {
    ++auditionRevision;
    if (auto p = workers.value(auditionWorker); p && p->state() != QProcess::NotRunning)
        p->kill();
    if (auditionPlayer)
        auditionPlayer->stop();
    auditionId.clear();
    auditionStatus.clear();
    auditionWorker.clear();
    auditionDir.reset();
    emit voicePreviewChanged();
}

QJsonObject Studio::speechConnection(const QJsonObject &style) const {
    if (voiceOption(style["voicePreset"].toString()).value("backend") == "azure") {
        require(!db.get("connections", "azure-speech").isEmpty(),
                "此音色需要 Azure Speech，请在「模型连接」添加资源地址和密钥");
        return connectionConfig("azure-speech");
    }
    const auto id = style["ttsConnectionId"].toString();
    return id.isEmpty() ? QJsonObject{{"id", "local"}, {"kind", "local"}} : connectionConfig(id);
}

void Studio::previewVoice(const QString &presetId, const QString &styleId) {
    stopVoicePreview();
    safe([&] {
        const bool external = presetId.startsWith("fish:");
        auto style = styleConfig(styleId);
        auto source = db.get("styles", styleId);
        if (!source.isEmpty())
            copyStyleDimension(style, source, "voice");
        QJsonObject service{{"kind", "local"}};
        if (external) {
            service = connectionConfig(presetId.mid(5));
            require(service["kind"] == "fish", "请选择现有的配音服务");
            style["voicePreset"] = "reference";
        } else {
            require(!voiceOption(presetId).isEmpty(), "找不到所选音色");
            style["voicePreset"] = presetId;
            style.remove("ttsConnectionId");
            service = speechConnection(style);
        }
        startVoicePreview(presetId, "先听听这个声音。准备好了，我们就出发。", style, service);
    });
}

void Studio::startVoicePreview(const QString &key, const QString &line, const QJsonObject &style,
                              const QJsonObject &service) {
    auditionDir = std::make_shared<QTemporaryDir>();
    require(auditionDir->isValid(), "无法创建试听缓存");
    auto output = auditionDir->filePath("试听.wav");
    auditionWorker = "audition/" + newId();
    auditionId = key;
    auditionStatus = "正在生成试听";
    emit voicePreviewChanged();
    const auto revision = auditionRevision;
    launchWorker(auditionWorker,
                 {{"op", "speak"}, {"text", line}, {"cacheDir", directory + "/analysis"},
                  {"style", style}, {"connection", service}, {"output", output}},
                 [this, revision, output, line, temp = auditionDir, serviceId = service["id"].toString(), pid = scope()](QJsonObject result, QString error) {
                     if (result["usage"].isObject())
                         logUsage(result, {{"projectId", pid}, {"style", QJsonObject{{"ttsConnectionId", serviceId}}}}, "audition");
                     if (revision != auditionRevision) return;
                     if (error.isEmpty() && !usableSpeech(line, result["durationMs"].toInteger()))
                         error = "生成的试听太短，请更换音色或检查参考录音";
                     auditionWorker.clear();
                     if (!auditionPlayer) {
                         auditionPlayer = new VoicePlayer(this);
                         connect(auditionPlayer, &VoicePlayer::finished, this, [this](const QString &message) {
                             stopVoicePreview();
                             auditionStatus = message.isEmpty() ? QStringLiteral("试听结束") : message;
                             emit voicePreviewChanged();
                         });
                     }
                     if (error.isEmpty())
                         error = auditionPlayer->play(output);
                     if (!error.isEmpty()) {
                         stopVoicePreview();
                         auditionStatus = error;
                         emit voicePreviewChanged();
                         failure(error);
                         return;
                     }
                     auditionStatus = "正在播放";
                     emit voicePreviewChanged();
                 });
}

bool Studio::addCaption(const QString &text, qint64 at) {
    bool inserted = false;
    safe([&] {
        guardManual();
        if (edit(scope(), "subtitle", {{"text", text}, {"startMs", at}})) {
            inserted = true;
            const auto caption = current["clips"].toArray().last().toObject();
            setSelectedClipId(caption["id"].toString());
            media->seek(at);
        }
    });
    return inserted;
}

void Studio::reportTimelineEdit(const QString &projectId, const QString &operation, const QString &clipId,
                                bool assistant, const QJsonArray &patch) {
    const bool properties = !clipId.isEmpty() && (operation == "setTransform" || operation == "volume" ||
        operation == "setAudioFade" || operation == "setAudioEffects" || operation == "subtitle" ||
        operation == "setAdjustments" || operation == "setSpeed");
    const bool added = assistant && (operation == "addClip" || operation == "importAssets");
    const bool cut = assistant && (operation == "split" || operation == "splitAll" ||
        operation == "trim" || operation == "trimLeft" || operation == "trimRight");
    if (operation != "readClip" && operation != "voiceClip" && operation != "subtitle" &&
        operation != "move" && operation != "remove" && !properties && !added && !cut) return;
    const auto clips = current["clips"].toArray();
    QVariantList results;
    QVariantMap fields;
    QSet<QString> reported;
    for (const auto &value : patch) {
        const auto change = value.toObject();
        if (change["space"] != "clips") continue;
        const auto id = change["id"].toString(), field = change["field"].toString();
        if (properties) {
            if (id == clipId && !field.isEmpty()) {
                const auto name = change.contains("subfield") ? field + "." + change["subfield"].toString() : field;
                fields[name] = QVariantMap{{"before", change["before"].toVariant()}, {"after", change["after"].toVariant()}};
            }
            continue;
        }
        if (reported.contains(id)) continue;
        const bool deleted = operation == "remove" && id == clipId && field.isEmpty();
        const bool moved = operation == "move" && id == clipId && field == "startMs";
        const bool written = (operation == "readClip" || (assistant && operation == "voiceClip") ||
                              (assistant && operation == "subtitle")) &&
                             (field.isEmpty() || field == "assetId" || field == "text");
        const bool newBlock = (added || operation == "split" || operation == "splitAll") &&
                              field.isEmpty() && change.contains("after");
        const bool trimmed = cut && operation.startsWith("trim") && id == clipId &&
                             (field == "durationMs" || field == "startMs" || field == "inMs");
        if (!deleted && !moved && !written && !newBlock && !trimmed) continue;
        if (!deleted && field.isEmpty() && !change.contains("after")) continue;
        const auto clip = deleted ? change["before"].toObject() : clips.at(indexOfId(clips, id)).toObject();
        if (clip.isEmpty() || (written && operation == "readClip" && clip["track"] != "voice")) continue;
        results << QVariantMap{{"id", id}, {"track", clip["track"].toString()},
                               {"startMs", clip["startMs"].toInteger()}, {"durationMs", clip["durationMs"].toInteger()},
                               {"beforeMs", moved ? change["before"].toInteger() : clip["startMs"].toInteger()},
                               {"replacement", !field.isEmpty()}};
        reported.insert(id);
    }
    if (!fields.isEmpty()) results << QVariantMap{{"id", clipId}, {"fields", fields}};
    if (!results.isEmpty())
        emit timelineEditCommitted(projectId, operation, clipId, assistant, results);
}

void Studio::readClip(const QString &clipId, const QString &choice, bool audition) {
    safe([&] {
        guardManual();
        synthesizeClip(scope(), clipId, choice, audition);
    });
}

void Studio::synthesizeClip(const QString &pid, const QString &clipId, QString choice, bool audition,
                            const QString &round, const QString &step, std::function<void()> done) {
    const auto doc = db.get("documents", pid);
    const auto pair = Edit::speechClips(doc, clipId);
    const auto caption = pair["caption"].toObject(), voice = pair["voice"].toObject();
    const QString line = (caption.isEmpty() ? voice : caption)["text"].toString().trimmed();
    require(!line.isEmpty(), "片段缺少朗读文案");
    require(line.toUcs4().size() <= 16000, "单次朗读最多支持 16000 字，请先拆分字幕");
    auto style = styleConfig(doc["voiceStyleId"].toString());
    if (choice.isEmpty()) choice = voice["speechChoice"].toString("style:" + style["id"].toString());
    if (choice.startsWith("style:")) {
        const auto id = choice.mid(6);
        require(!db.get("styles", id).isEmpty(), "所选配音风格已移除");
        style = styleConfig(id);
    } else {
        require(!voiceOption(choice).isEmpty(), "找不到所选音色");
        style["voicePreset"] = choice;
        style.remove("ttsConnectionId");
    }
    auto service = speechConnection(style);
    if (service["kind"] == "fish")
        style["voicePreset"] = "reference";
    if (style["voicePreset"] == "reference")
        require(!style["features"].toObject()["referenceAudio"].toString().isEmpty(),
                "请先在剪辑风格中导入参考录音，再使用克隆音色");
    if (round.isEmpty()) stopVoicePreview();
    if (audition) {
        startVoicePreview(clipId + "/" + choice, line, style, service);
        return;
    }
    QStringList ids;
    if (round.isEmpty())
        for (const auto &member : {caption, voice})
            if (!member.isEmpty()) ids << member["id"].toString();
    for (const auto &id : ids) require(!readingClips.contains(id), "这个片段正在生成配音");
    const auto folder = directory + "/generated/" + (round.isEmpty() ? QStringLiteral("manual") : round);
    require(QDir().mkpath(folder), "无法创建配音目录");
    const auto taskId = newId();
    auto staging = std::make_shared<QTemporaryDir>();
    require(staging->isValid(), "无法创建临时配音文件");
    const auto tmp = staging->filePath("speech.wav");
    const auto file = folder + "/" + taskId + ".wav";
    QJsonObject charge{{"id", round.isEmpty() ? taskId : round}, {"projectId", pid}, {"connectionId", service["id"]},
                       {"model", service["model"]}, {"connectionName", service["name"]},
                       {"style", QJsonObject{{"ttsConnectionId", service["id"]}}}};
    for (const auto &id : ids) readingClips.insert(id);
    if (!ids.isEmpty()) emit clipSpeechChanged();
    const auto epoch = epochs.value(round);
    launchWorker(round.isEmpty() ? "speech/" + taskId : round,
                 {{"op", "speak"}, {"text", line}, {"style", style}, {"connection", service},
                  {"output", tmp}, {"cacheDir", directory + "/analysis"}},
                 [this, pid, ids, clipId, choice, pair, line, staging, tmp, file, charge, round, epoch, step, done]
                 (const QJsonObject &result, const QString &error) {
        const auto release = qScopeGuard([&] {
            for (const auto &id : ids) readingClips.remove(id);
            if (!ids.isEmpty()) emit clipSpeechChanged();
        });
        if (!round.isEmpty() && (epochs.value(round) != epoch || !activeJobs.contains(round))) return;
        require(error.isEmpty(), error);
        logUsage(result, charge, "speech");
        require(!round.isEmpty() || !isLocked(pid), "AI 正在修改这个项目，请稍后重新朗读");
        require(db.get("documents", pid)["trashedAt"].toString().isEmpty(), "草稿已移到回收站");
        auto asset = MediaEngine::probe(tmp);
        require(usableSpeech(line, asset["durationMs"].toInteger()),
                "生成的配音太短，请更换音色或检查参考录音后重试");
        asset["id"] = newId();
        asset["path"] = file;
        asset["kind"] = "audio";
        asset["name"] = line.left(32);
        require(QFile::rename(tmp, file), "无法保存生成的配音文件");
        auto discard = qScopeGuard([&] { QFile::remove(file); });
        asset["waveform"] = MediaEngine::timelineArtwork(file, directory + "/timeline")["waveform"];
        edit(pid, "readClip", {{"clipId", clipId}, {"asset", asset}, {"text", line}, {"choice", choice},
                               {"expectedPair", pair}, {"source", result["source"]}},
             round.isEmpty() ? "用户" : "AI", round, step);
        discard.dismiss();
        if (done) done();
    });
}
