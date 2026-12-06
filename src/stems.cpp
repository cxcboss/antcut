#include "studio.h"
#include "common.h"
#include "media/mediaengine.h"
#include <QCoreApplication>
#include <QFile>

namespace {
const QString engineVersion = QStringLiteral("/models/stems/sherpa-v2.0.3-uvr-voc-ft");
QJsonObject record(const QJsonArray &items, const QString &id) {
    const int index = indexOfId(items, id);
    return index >= 0 ? items[index].toObject() : QJsonObject{};
}
}

bool Studio::stemModelReady() const {
#ifdef Q_OS_WIN
    const QDir app(QCoreApplication::applicationDirPath());
    return QFileInfo(app.filePath("Helpers/StemSeparation/sherpa-onnx-offline-source-separation.exe")).isFile() &&
           QFileInfo(app.filePath("models/UVR-MDX-NET-Voc_FT.onnx")).size() == 66762795;
#else
    QDir runtime(directory + engineVersion);
    return QFileInfo(runtime.filePath("ready")).isFile() &&
           QFileInfo(runtime.filePath("bin/sherpa-onnx-offline-source-separation")).isExecutable() &&
           QFileInfo(runtime.filePath("lib/libonnxruntime.dylib")).isFile() &&
           QFileInfo(runtime.filePath("UVR-MDX-NET-Voc_FT.onnx")).size() == 66762795;
#endif
}

void Studio::separateVocals(const QString &clipId, const QString &keep) {
    safe([&] {
        guardManual();
        runStemSeparation(scope(), clipId, "用户", {}, {}, [this](QString err) {
            if (!err.isEmpty()) failure(err);
        }, keep);
    });
}

void Studio::cancelStemSeparation(const QString &clipId) {
    safe([&] {
        auto state = stemStates.value(clipId).toMap();
        if (state.value("status") != "running") return;
        auto round = state.value("round").toString();
        state["status"] = "cancelled";
        state["phase"] = "已取消分离";
        stemStates[clipId] = state;
        emit stemTasksChanged();
        if (!round.isEmpty()) {
            stopJob(round, false);
        } else if (auto p = workers.value("stems/" + state.value("taskId").toString())) {
            p->kill();
        }
    });
}

void Studio::runStemSeparation(const QString &pid, const QString &clipId, const QString &actor,
                               const QString &round, const QString &step, std::function<void(QString)> done,
                               const QString &keep) {
    const auto token = newId();
    const auto key = round.isEmpty() ? "stems/" + token : round;
    auto update = [this, pid, clipId, token, round, keep](QString status, QString phase, int progress) {
        stemStates[clipId] = QVariantMap{{"projectId", pid}, {"taskId", token}, {"round", round}, {"keep", keep},
                                         {"status", status}, {"phase", phase}, {"progress", progress}};
        emit stemTasksChanged();
    };
    try {
        if (db.applied(step)) { done({}); return; }
        const auto existing = stemStates.value(clipId).toMap();
        const auto previousRound = existing.value("round").toString();
        const auto previousKey = previousRound.isEmpty() ? "stems/" + existing.value("taskId").toString() : previousRound;
        if (existing.value("status") == "running" && workers.contains(previousKey)) {
            done("这个片段正在分离声音");
            return;
        }
        require(keep == "both" || keep == "vocals" || keep == "backing", "请选择要保留的声音");
        const auto doc = db.get("documents", pid);
        const auto clip = record(doc["clips"].toArray(), clipId);
        const auto aid = clip["assetId"].toString();
        const auto asset = record(doc["assets"].toArray(), aid);
        const auto track = clip["track"].toString();
        require(track == "audio" || track == "voice" || track == "video", "请选择带声音的视频或音频片段");
        require(!clip["audioDetached"].toBool() && clip["audioStem"].toString().isEmpty(), "该片段已经分离声音");
        const auto path = asset["path"].toString();
        const QFileInfo info(path);
        require(info.isFile() && info.isReadable(), "找不到可读取的原始音频文件");
        const auto probe = MediaEngine::probe(path);
        require(probe["hasAudio"].toBool() && probe["durationMs"].toInteger() > 0, "片段没有可分离的原声");
        const auto sourceDuration = probe["durationMs"].toInteger();
        const auto sourceSize = info.size();
        const auto modified = info.lastModified();
        auto output = std::make_shared<QTemporaryDir>(directory + "/generated/stems-XXXXXX");
        require(output->isValid(), "无法创建分离音频目录");
        const auto epoch = epochs.value(round);
        update("running", "正在准备本地人声分离", 0);
        if (stemStates.value(clipId).toMap().value("status") == "cancelled") return;
        launchWorker(key,
                     {{"op", "separateVocals"}, {"progressToken", token}, {"path", path}, {"durationMs", sourceDuration},
                      {"audioStream", probe["audioStream"].toInt(0)},
                      {"outputDir", output->path()}, {"runtimeDir", directory + engineVersion}, {"keep", keep}},
                     [=, this](QJsonObject result, QString err) {
            const auto state = stemStates.value(clipId).toMap();
            if (state.value("taskId") != token || state.value("status") == "cancelled") return;
            if (!round.isEmpty() && (epochs.value(round) != epoch || !activeJobs.contains(round))) {
                update("cancelled", "已暂停分离", 0);
                return;
            }
            try {
                require(err.isEmpty(), err);
                require(result["frames"].toInteger() > 0, "未获得分离音频");
                const auto liveAsset = record(db.get("documents", pid)["assets"].toArray(), aid);
                const QFileInfo latest(path);
                require(liveAsset["path"] == path && latest.size() == sourceSize && latest.lastModified() == modified,
                        "原始素材在分离期间发生变化，请重新分离");
                update("running", "正在写入时间线", 98);
                if (stemStates.value(clipId).toMap().value("status") == "cancelled" ||
                    (!round.isEmpty() && (epochs.value(round) != epoch || !activeJobs.contains(round)))) return;
                QJsonObject args{{"clipId", clipId}, {"expectedClip", clip}, {"keep", keep}};
                for (const QString &stem : {QStringLiteral("vocals"), QStringLiteral("backing")}) {
                    if (keep != "both" && keep != stem) continue;
                    const auto file = output->filePath(stem + ".m4a");
                    auto value = MediaEngine::probe(file);
                    require(value["kind"] == "audio" && qAbs(value["durationMs"].toInteger() - sourceDuration) <= 5,
                            "分离音轨与原片时长不一致");
                    value["id"] = newId();
                    value["size"] = QFileInfo(file).size();
                    value["name"] = info.completeBaseName() + (stem == "vocals" ? " · 人声" : " · 背景声");
                    value["stemModel"] = result["model"];
                    value["waveform"] = result.contains(stem + "Waveform") ? result[stem + "Waveform"] :
                        MediaEngine::timelineArtwork(file, directory + "/timeline")["waveform"];
                    value["generated"] = true;
                    args[stem == "vocals" ? "vocalsAsset" : "backingAsset"] = value;
                }
                // edit() commits before refreshing the views. Keep files if the latter fails after a commit.
                output->setAutoRemove(false);
                try {
                    if (!edit(pid, "separateVocals", args, actor, round, step))
                        output->setAutoRemove(true);
                } catch (...) {
                    const auto saved = db.get("documents", pid)["assets"].toArray();
                    bool committed = false;
                    for (const auto &entry : saved)
                        if (QFileInfo(entry.toObject()["path"].toString()).absolutePath() == output->path()) {
                            committed = true;
                            break;
                        }
                    if (!committed) {
                        output->setAutoRemove(true);
                        throw;
                    }
                }
            } catch (const std::exception &e) {
                const auto message = QString::fromUtf8(e.what());
                update("failed", message, 0);
                done(message);
                return;
            }
            update("saved", "分离完成", 100);
            emit stemsSeparated(pid, clipId);
            done({});
        }, [=, this](const QString &stage) {
            const auto state = stemStates.value(clipId).toMap();
            if (state.value("taskId") != token || state.value("status") != "running") return;
            if (stage == "waiting") { update("running", "正在等待本机分离引擎", 15); return; }
            if (stage == "decode") { update("running", "正在解码原始音轨", 16); return; }
            const auto parts = stage.split('/');
            if (parts.size() != 2) return;
            bool ok = false;
            const int pct = parts[1].toInt(&ok);
            if (!ok || pct < 0 || pct > 100) return;
            if (parts[0] == "runtime") update("running", QString("下载分离引擎 · %1%").arg(pct), 1 + pct * 3 / 100);
            if (parts[0] == "model") update("running", QString("下载人声分离模型 · %1%").arg(pct), 4 + pct * 11 / 100);
            if (parts[0] == "split") update("running", QString("正在分离人声与背景声 · %1%").arg(pct), 18 + pct * 78 / 100);
        });
    } catch (const std::exception &e) {
        const auto message = QString::fromUtf8(e.what());
        update("failed", message, 0);
        done(message);
    }
}
