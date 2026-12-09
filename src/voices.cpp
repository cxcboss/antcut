#include "studio.h"
#include "common.h"
#include "core/analysisinput.h"
#include "core/diagnostics.h"
#include "core/edits.h"
#include "core/sourceanalysis.h"
#include "media/audiotiming.h"
#include "media/mediaengine.h"
#include <QScopeGuard>
#include "platform/voiceplayer.h"
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QFile>
#include <QFutureWatcher>
#include <QtConcurrent>
#include <algorithm>

namespace {
constexpr auto learnedVoiceSpace = "learnedVoices";
constexpr auto learnedVoicePrefix = "learned:";
constexpr auto referenceVoiceFeatures = {"referenceAudio", "referenceText", "referenceSamples", "voiceProfile"};
constexpr qsizetype maxVoiceNameLength = 12;

// Reject bursts that a speech model can return for a mismatched reference
// transcript. Even short cues must contain more than a click of audio.
bool usableSpeech(const QString &line, qint64 duration) {
    return duration >= std::min<qint64>(400, 35 * line.toUcs4().size());
}

QString shortVoiceName(const QString &name, qsizetype limit = maxVoiceNameLength) {
    const auto characters = name.toStdU32String();
    return QString::fromUcs4(characters.data(), qMin(limit, qsizetype(characters.size()))).trimmed();
}

QString cleanVoiceName(QString name) {
    static const QRegularExpression label(QStringLiteral(R"(^\s*(?:音色名称|音色名|名称)\s*[:：]\s*)"));
    static const QRegularExpression unwanted(QStringLiteral(R"([^\p{L}\p{M}\p{N}\s-]+)"));
    static const QRegularExpression meaningful(QStringLiteral(R"([\p{L}\p{N}])"));
    name = name.trimmed().section(u'\n', 0, 0).normalized(QString::NormalizationForm_KC);
    name.remove(label).remove(unwanted);
    return meaningful.match(name).hasMatch() ? shortVoiceName(name.simplified()) : QString{};
}

QString voiceNameKey(const QString &name) {
    static const QRegularExpression spaces(QStringLiteral(R"(\s+)"));
    return name.normalized(QString::NormalizationForm_KC).toCaseFolded().remove(spaces);
}

QVariantMap learnedVoiceOption(const QJsonObject &voice) {
    if (voice.isEmpty())
        return {};
    const auto detail = QStringLiteral("已学习 · 本地配音");
    return {{"id", voice["id"].toString()}, {"name", voice["name"].toString()},
            {"detail", detail}, {"backend", "learned"}};
}

struct VoiceSource {
    QJsonObject asset;
    QJsonArray ranges;
    QString signature;
    bool onTimeline;
};

bool containsSourceInterval(const QJsonArray &ranges, qint64 from, qint64 to) {
    return std::any_of(ranges.begin(), ranges.end(), [&](const QJsonValue &item) {
        const auto range = item.toObject();
        return range["startMs"].toInteger() <= from && to <= range["endMs"].toInteger();
    });
}

void chooseReference(QJsonObject &best, const VoiceSource &source, const QJsonObject &audio) {
    for (const auto &entry : AudioTiming::voiceReferences(audio)) {
        auto cue = entry.toObject();
        const auto from = cue["startMs"].toInteger(), to = cue["endMs"].toInteger();
        if (!containsSourceInterval(source.ranges, from, to)) continue;
        const auto score = to - from + (cue["audioOnly"].toBool() ? 0 : 20000) + (source.onTimeline ? 50000 : 0);
        if (score <= best["score"].toInteger()) continue;
        cue["score"] = score;
        cue["assetId"] = source.asset["id"];
        cue["assetName"] = source.asset["name"].toString().left(100);
        cue["path"] = source.asset["path"];
        cue["signature"] = source.signature;
        best = cue;
    }
}
} // namespace

void Studio::analyzeOriginalVoice(QJsonObject job, const QJsonObject &document, const QString &intent) {
    const auto id = job["id"].toString(), pid = job["projectId"].toString();
    const auto placed = placedAssets(document);
    const auto timeline = Edit::videoSourceRanges(document);
    const auto assets = document["assets"].toArray();
    QSet<QString> named;
    for (const auto &value : assets) {
        const auto asset = value.toObject();
        const auto name = QFileInfo(asset["name"].toString()).completeBaseName();
        if (asset["kind"] == "video" && name.size() >= 4 && intent.contains(name, Qt::CaseInsensitive))
            named.insert(asset["id"].toString());
    }
    if (named.isEmpty() && containsAny(intent, {"选中的", "选中这段", "当前片段", "这段原片"})) {
        const auto clips = document["clips"].toArray();
        const int index = indexOfId(clips, job["selectedClipId"].toString());
        if (index >= 0 && clips.at(index).toObject()["track"] == "video")
            named.insert(clips.at(index).toObject()["assetId"].toString());
    }
    const bool useLibrary = !containsAny(intent, {"只看时间线", "只用时间线", "不要用素材库"});
    QHash<QString, VoiceSource> sources;
    for (const auto &value : assets) {
        const auto asset = value.toObject();
        const auto assetId = asset["id"].toString();
        if (asset["kind"] != "video" || !asset["hasAudio"].toBool(true) ||
            (!named.isEmpty() && !named.contains(assetId))) continue;
        auto ranges = timeline[assetId].toArray();
        const bool onTimeline = !ranges.isEmpty();
        if (ranges.isEmpty() && useLibrary && !placed.contains(assetId) && Edit::isImportedAsset(asset))
            ranges.append(QJsonObject{{"startMs", 0}, {"endMs", asset["durationMs"]}});
        if (ranges.isEmpty()) continue;
        const auto signature = analysisFileSignature(asset["path"].toString());
        if (!signature.isEmpty()) sources.insert(assetId, VoiceSource{asset, ranges, signature, onTimeline});
    }

    QJsonObject best;
    QSet<QString> checked;
    const auto read = [&](const QJsonObject &previous) {
        for (const auto &entry : previous["analysis"].toArray()) {
            const auto record = entry.toObject();
            const auto assetId = record["assetId"].toString();
            const auto source = sources.constFind(assetId);
            if (source == sources.cend() || record["signature"] != source->signature || record["path"] != source->asset["path"]) continue;
            const auto audio = db.get(SourceAnalysis::dataSpace, record["ref"].toString())["audio"].toObject();
            if (audio.isEmpty() || audio["status"] == "unavailable") continue;
            chooseReference(best, *source, audio);
            const auto examined = record["sourceRanges"].toArray();
            if (std::all_of(source->ranges.begin(), source->ranges.end(), [&](const QJsonValue &item) {
                const auto range = item.toObject();
                return containsSourceInterval(examined, range["startMs"].toInteger(), range["endMs"].toInteger());
            })) checked.insert(assetId);
        }
    };
    read(job);
    int previousJobs = 0;
    db.visitNewest("jobHeads", [&](const QString &otherId, const QJsonObject &head) {
        if (otherId != id && head["projectId"] == pid) {
            read(db.get("jobs", otherId));
            ++previousJobs;
        }
        return previousJobs < 16 && checked.size() != sources.size();
    });
    const auto epoch = epochs.value(id);
    const auto finish = [this, id, epoch, intent](QJsonObject reference) {
        if (epochs.value(id) != epoch || !activeJobs.contains(id)) return;
        reference.remove("score");
        auto currentJob = db.get("jobs", id);
        currentJob["originalVoiceIntent"] = intent;
        currentJob["originalVoice"] = reference;
        Diagnostics::record("source_study.voice_checked", {{"jobId", Diagnostics::id(id)},
            {"assetId", Diagnostics::id(reference["assetId"])},
            {"result", reference.isEmpty() ? "no_reference" : reference["audioOnly"].toBool() ? "audio_only" : "with_transcript"},
            {"durationMs", reference["endMs"].toInteger() - reference["startMs"].toInteger()}},
            reference.isEmpty() ? Diagnostics::Level::Warning : Diagnostics::Level::Info);
        updateJob(currentJob);
        queueAdvance(id);
    };
    const bool needsActive = best["score"].toInteger() < 50000;
    QList<VoiceSource> pending;
    for (const auto &value : assets) {
        const auto assetId = value.toObject()["id"].toString();
        const auto source = sources.constFind(assetId);
        if (source != sources.cend() && !checked.contains(assetId) && (best.isEmpty() || (needsActive && source->onTimeline)))
            pending.append(*source);
    }
    if (pending.isEmpty()) { finish(best); return; }
    job["phase"] = "正在查找原片的单人参考音色";
    updateJob(job);
    auto *watch = new QFutureWatcher<QJsonObject>(this);
    connect(watch, &QFutureWatcherBase::finished, this, [watch, finish] {
        auto result = watch->result();
        watch->deleteLater();
        finish(result);
    });
    watch->setFuture(QtConcurrent::run([pending, best]() mutable {
        for (const auto &source : pending)
            chooseReference(best, source, AudioTiming::sourceEvidence(source.asset["path"].toString(), source.ranges));
        return best;
    }));
}

void Studio::extractOriginalVoice(const QJsonObject &job, const QJsonObject &reference, std::function<void(QJsonObject)> ready) {
    require(!reference.isEmpty(), "未取得已核对的原素材参考人声");
    const auto id = job["id"].toString();
    const auto folder = directory + "/generated/" + id;
    require(QDir().mkpath(folder), "无法创建原片音色目录");
    const auto tag = QCryptographicHash::hash(QJsonDocument(reference).toJson(QJsonDocument::Compact), QCryptographicHash::Sha256).toHex().left(24);
    const auto file = folder + "/source-voice-" + QString::fromLatin1(tag) + ".wav";
    const auto epoch = epochs.value(id);
    const auto complete = [this, id, epoch, reference, file, ready](bool ok) {
        if (epochs.value(id) != epoch || !activeJobs.contains(id)) return;
        Diagnostics::record("source_study.voice_reference", {{"jobId", Diagnostics::id(id)}, {"assetId", Diagnostics::id(reference["assetId"])},
            {"ok", ok}, {"audioOnly", reference["audioOnly"].toBool()}}, ok ? Diagnostics::Level::Info : Diagnostics::Level::Warning);
        if (!ok) { failJob(id, QStringLiteral("无法从原片提取可用的参考人声")); return; }
        try {
            ready(QJsonObject{{"referenceAudio", file}, {"referenceText", reference["text"]}, {"assetId", reference["assetId"]},
                {"assetName", reference["assetName"]}, {"startMs", reference["startMs"]}, {"endMs", reference["endMs"]},
                {"audioOnly", reference["audioOnly"].toBool()}});
        } catch (const std::exception &error) {
            failJob(id, QString::fromUtf8(error.what()));
        }
    };
    if (QFileInfo(file).size() > 44) { complete(true); return; }
    auto *watch = new QFutureWatcher<bool>(this);
    connect(watch, &QFutureWatcherBase::finished, this, [watch, complete] {
        const bool ok = watch->result();
        watch->deleteLater();
        complete(ok);
    });
    watch->setFuture(QtConcurrent::run([reference, file] {
        try {
            const auto start = reference["startMs"].toInteger();
            AudioTiming::writeVoiceReference(reference["path"].toString(), start, reference["endMs"].toInteger() - start, file);
            return true;
        } catch (const std::exception &) { return false; }
    }));
}

void Studio::useOriginalVoice(QJsonObject &style, const QJsonObject &reference) {
    auto features = style["features"].toObject();
    for (const auto key : referenceVoiceFeatures) features.remove(key);
    features["referenceAudio"] = reference["referenceAudio"];
    features["referenceText"] = reference["referenceText"];
    style["features"] = features;
    style["voicePreset"] = "reference";
    style.remove("ttsConnectionId");
}

QVariantList Studio::voiceOptions() const {
    auto options = voices;
    for (const auto &entry : db.list(learnedVoiceSpace))
        options.append(learnedVoiceOption(entry.toObject()));
    return options;
}

QVariantMap Studio::voiceOption(const QString &id) const {
    if (id.startsWith(learnedVoicePrefix))
        return learnedVoiceOption(db.get(learnedVoiceSpace, id));
    for (const auto &entry : voices) {
        auto option = entry.toMap();
        if (option.value("id").toString() == id)
            return option;
    }
    return {};
}

void Studio::registerLearnedVoice(QJsonObject &style) {
    // Call only inside the style-save transaction: another learning job must
    // see this name before it can reserve a name of its own.
    auto features = style["features"].toObject();
    require(QFileInfo(features["referenceAudio"].toString()).isFile(), "未取得可用的参考人声");
    auto baseName = cleanVoiceName(features.take("suggestedVoiceName").toString());
    if (baseName.isEmpty()) {
        const auto pitch = features["voiceProfile"].toObject()["pitchHz"].toDouble();
        baseName = pitch >= 185 ? QStringLiteral("清亮旁白")
                  : pitch > 0 ? QStringLiteral("沉稳旁白") : QStringLiteral("参考配音");
    }
    QSet<QString> usedNames;
    for (const auto &entry : voiceOptions())
        usedNames.insert(voiceNameKey(entry.toMap()["name"].toString()));
    auto name = baseName;
    for (int number = 2; usedNames.contains(voiceNameKey(name)); ++number) {
        const auto suffix = QStringLiteral(" %1").arg(number);
        name = shortVoiceName(baseName, maxVoiceNameLength - suffix.size()) + suffix;
    }
    const auto id = learnedVoicePrefix + newId();
    QJsonObject voiceFeatures;
    for (const auto key : referenceVoiceFeatures)
        if (features.contains(key))
            voiceFeatures[key] = features[key];
    db.put(learnedVoiceSpace, id, {{"id", id}, {"name", name}, {"features", voiceFeatures}});
    style["features"] = features;
    style.remove("voiceStyleId");
    style["voicePreset"] = id;
    style["voice"] = name;
}

void Studio::initializeLearnedVoices() {
    db.transaction([&] {
        QSet<QString> registeredPaths;
        for (const auto &entry : db.list(learnedVoiceSpace))
            registeredPaths.insert(entry.toObject()["features"].toObject()["referenceAudio"].toString());
        for (const auto &entry : db.list("styles")) {
            auto style = entry.toObject();
            const auto preset = style["voicePreset"].toString();
            if (!preset.isEmpty() && preset != "reference")
                continue;
            const auto path = style["features"].toObject()["referenceAudio"].toString();
            if (registeredPaths.contains(path) || !QFileInfo(path).isFile())
                continue;
            // Keep legacy style links unchanged while making their voice reusable.
            registerLearnedVoice(style);
            registeredPaths.insert(path);
        }
    });
}

void Studio::applyLearnedVoice(QJsonObject &style) const {
    const auto id = style["voicePreset"].toString();
    if (!id.startsWith(learnedVoicePrefix))
        return;
    const auto voice = db.get(learnedVoiceSpace, id);
    require(!voice.isEmpty(), "所选学习音色已不可用，请重新选择");
    const auto reference = voice["features"].toObject();
    require(QFileInfo(reference["referenceAudio"].toString()).isFile(), "已学习的参考录音已移动或删除，请重新添加");
    auto features = style["features"].toObject();
    for (const auto key : referenceVoiceFeatures) {
        features.remove(key);
        if (reference.contains(key))
            features[key] = reference[key];
    }
    style["features"] = features;
    style["voicePreset"] = "reference";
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
            if (v["backend"] == "system") continue;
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
    if (auto p = workers.value(auditionWorker))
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
    const auto service = id.isEmpty() ? QJsonObject{{"id", "local"}, {"kind", "local"}} : connectionConfig(id);
    return service;
}

void Studio::previewVoice(const QString &presetId, const QString &styleId, const QString &draftReferencePreset) {
    stopLibraryAudio();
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
            if (draftReferencePreset.startsWith(learnedVoicePrefix))
                style["voicePreset"] = draftReferencePreset;
            applyLearnedVoice(style);
            style["voicePreset"] = "reference";
        } else {
            require(!voiceOption(presetId).isEmpty(), "找不到所选音色");
            style["voicePreset"] = presetId;
            style.remove("ttsConnectionId");
            applyLearnedVoice(style);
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
        const auto index = indexOfId(clips, id);
        if (!deleted && index < 0) continue;
        const auto clip = deleted ? change["before"].toObject() : clips.at(index).toObject();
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
                            const QString &round, const QString &step, std::function<void()> done, qint64 pictureSlot,
                            QJsonObject originalVoice) {
    const auto doc = db.get("documents", pid);
    const auto pair = Edit::speechClips(doc, clipId);
    const auto caption = pair["caption"].toObject(), voice = pair["voice"].toObject();
    const QString line = (caption.isEmpty() ? voice : caption)["text"].toString().trimmed();
    require(!line.isEmpty(), "片段缺少朗读文案");
    require(line.toUcs4().size() <= 16000, "单次朗读最多支持 16000 字，请先拆分字幕");
    auto style = styleConfig(doc["voiceStyleId"].toString());
    if (originalVoice.isEmpty() && (choice.isEmpty() || choice == "reference"))
        originalVoice = voice["speechReference"].toObject();
    if (choice.isEmpty()) choice = voice["speechChoice"].toString("style:" + style["id"].toString());
    if (!originalVoice.isEmpty()) {
        choice = "reference";
        require(QFileInfo(originalVoice["referenceAudio"].toString()).isFile(), "原片音色参考文件已丢失，请重新从素材提取");
        useOriginalVoice(style, originalVoice);
    } else if (choice.startsWith("style:")) {
        const auto id = choice.mid(6);
        require(!db.get("styles", id).isEmpty(), "所选配音风格已移除");
        style = styleConfig(id);
    } else {
        require(!voiceOption(choice).isEmpty(), "找不到所选音色");
        style["voicePreset"] = choice;
        style.remove("ttsConnectionId");
    }
    if (originalVoice.isEmpty()) applyLearnedVoice(style);
    auto service = originalVoice.isEmpty() ? speechConnection(style) : QJsonObject{{"id", "local"}, {"kind", "local"}};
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
                  {"output", tmp}, {"cacheDir", directory + "/analysis"}, {"durationMs", pictureSlot},
                  {"fitVoiceSlot", !originalVoice.isEmpty() && pictureSlot > 0}},
                 [this, pid, ids, clipId, choice, pair, line, staging, tmp, file, charge, round, epoch, step, done, pictureSlot, originalVoice]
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
        require(pictureSlot <= 0 || asset["durationMs"].toInteger() <= pictureSlot,
                QStringLiteral("新配音时长 %1 毫秒，当前可用 %2 毫秒。原配音已保留，请缩短该句后重试")
                    .arg(asset["durationMs"].toInteger()).arg(pictureSlot));
        asset["id"] = newId();
        asset["path"] = file;
        asset["kind"] = "audio";
        asset["name"] = line.left(32);
        require(QFile::rename(tmp, file), "无法保存生成的配音文件");
        auto discard = qScopeGuard([&] { QFile::remove(file); });
        asset["waveform"] = MediaEngine::timelineArtwork(file, directory + "/timeline")["waveform"];
        const auto source = originalVoice.isEmpty() ? result["source"].toString()
            : result["source"].toString() + QStringLiteral(" · 原片 %1").arg(originalVoice["assetName"].toString());
        auto fields = QJsonObject{{"clipId", clipId}, {"asset", asset}, {"text", line}, {"choice", choice},
                                  {"expectedPair", pair}, {"source", source}};
        if (!originalVoice.isEmpty()) fields["speechReference"] = originalVoice;
        const bool written = edit(pid, "readClip", fields, round.isEmpty() ? "用户" : "AI", round, step);
        discard.dismiss();
        if (!round.isEmpty() && !source.isEmpty()) {
            auto job = db.get("jobs", round);
            job["voiceSource"] = source;
            if (written && !originalVoice.isEmpty())
                job["originalVoiceReplacements"] = job["originalVoiceReplacements"].toInt() + 1;
            updateJob(job);
        }
        if (done) done();
    });
}
