#include "common.h"
#include "core/beatdraft.h"
#include "core/diagnostics.h"
#include "core/edits.h"
#include "media/audiotiming.h"
#include "media/mediaengine.h"
#include "studio.h"
#include <QDataStream>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QGuiApplication>
#include <QProcess>
#include <QTemporaryDir>
#include <QTimer>
#include <cmath>

namespace {
QJsonObject video(const QString &folder, const QString &id, const QString &color) {
    const auto path = QDir(folder).filePath(id + ".mp4");
    QProcess encode;
    encode.start(AudioTiming::executable("ffmpeg"), {"-v", "error", "-f", "lavfi", "-i",
                 "color=c=" + color + ":s=160x90:r=25:d=16", "-an", "-c:v", "mpeg4", path});
    require(encode.waitForFinished(30000) && encode.exitCode() == 0, "无法建立合成视频");
    auto asset = MediaEngine::probe(path);
    asset["id"] = id;
    asset["name"] = id;
    return asset;
}
QJsonObject music(const QString &folder, const QString &id, bool silence) {
    const auto path = QDir(folder).filePath(id + ".wav");
    QFile file(path);
    require(file.open(QIODevice::WriteOnly), "无法建立合成音乐");
    QDataStream stream(&file);
    stream.setByteOrder(QDataStream::LittleEndian);
    constexpr int rate = 16000, samples = 16 * rate;
    stream.writeRawData("RIFF", 4); stream << quint32(36 + samples * 2);
    stream.writeRawData("WAVEfmt ", 8); stream << quint32(16) << quint16(1) << quint16(1);
    stream << quint32(rate) << quint32(rate * 2) << quint16(2) << quint16(16);
    stream.writeRawData("data", 4); stream << quint32(samples * 2);
    for (int i = 0; i < samples; ++i) {
        const int phase = i % (rate / 2);
        const double pulse = std::sin(i * (6.28318530718 * 90 / rate)) * std::exp(-phase / 400.);
        stream << qint16(!silence && phase < 1200 ? pulse * 25000 : 0);
    }
    file.close();
    return {{"id", id}, {"name", id}, {"path", path}, {"kind", "audio"}, {"hasAudio", true}, {"durationMs", 16000}};
}
QJsonObject clip(const QString &id, const QString &asset, const QString &track, int at, int in, int span) {
    return {{"id", id}, {"assetId", asset}, {"track", track}, {"startMs", at}, {"inMs", in}, {"durationMs", span}};
}
QJsonObject result(Studio &studio) {
    QElapsedTimer elapsed;
    elapsed.start();
    while (studio.beatDraft().value("busy").toBool()) {
        require(elapsed.elapsed() < 25000, "节拍分析超时");
        QEventLoop loop;
        QTimer::singleShot(10, &loop, &QEventLoop::quit);
        loop.exec();
    }
    return QJsonObject::fromVariantMap(studio.beatDraft());
}
}

int main(int argc, char **argv) {
    QGuiApplication app(argc, argv);
    try {
        QTemporaryDir work;
        require(work.isValid(), "无法建立测试目录");
        require(!AudioTiming::executable("ffmpeg").isEmpty(), "本机缺少 FFmpeg");
        const auto logFolder = work.filePath("logs");
        Diagnostics::Session logs(logFolder);
        const auto a = video(work.path(), "a", "red"), b = video(work.path(), "b", "blue");
        const auto sound = music(work.path(), "beat", false), silence = music(work.path(), "silence", true);
        auto doc = Edit::newDocument("卡点合成回归");
        doc["width"] = 160; doc["height"] = 90;
        doc["assets"] = QJsonArray{a,b,sound,silence};
        const auto library = BeatDraft::pictureRanges(doc);
        require(library.size() == 2 && library[0].toObject()["inMs"] == 0, "空画面轨应能使用素材库");
        auto soundClip = clip("song", "beat", "audio", 0, 1000, 6000);
        soundClip["sourceDurationMs"] = 12000;
        soundClip["speed"] = 2.0;
        doc["clips"] = QJsonArray{soundClip};
        require(BeatDraft::destination(doc, BeatDraft::musicChoices(doc).first().toObject())["reuseMusic"].toBool(),
                "单独的配乐轨应直接配画");
        auto disabled = clip("outtake", "a", "video", 12000, 12000, 1000);
        disabled["disabled"] = true;
        const auto originals = QJsonArray{clip("a1","a","video",0,1000,6000),clip("b1","b","video",6000,3000,6000),
                                         soundClip, clip("caption", "", "subtitle", 1200, 0, 1000), disabled};
        doc["clips"] = originals;
        doc["markers"] = QJsonArray{QJsonObject{{"id","marker"},{"atMs",3400}}};
        doc["workRange"] = QJsonObject{{"inMs",2000},{"outMs",7900}};
        const auto revision = doc["revision"].toInteger();
        const auto directory = work.filePath("studio");
        { Store store(directory); store.saveDocument(doc); }
        const auto id = doc["id"].toString();
        QVariantList saved;
        {
            MediaEngine engine;
            Studio studio(directory, &engine);
            studio.openProject(id);
            require(studio.beatMusicChoices().size() == 3, "应列出在轨配乐及两首素材库音频");
            studio.generateBeatDraft("clip/song", 15, 4);
            auto draft = result(studio);
            auto shots = draft["shots"].toArray();
            require(studio.project().value("clips").toList() == originals.toVariantList(), "预览前修改了草稿");
            require(shots.size() > 2 && draft["bpm"].toInt() >= 230 && draft["bpm"].toInt() <= 250,
                    "未按配乐变速识别节拍：" + draft["message"].toString());
            const auto measured = AudioTiming::beats(sound["path"].toString(),1000,12000)["beatsMs"].toArray();
            qint64 cursor = 0;
            for (const auto &v : shots) {
                const auto s = v.toObject();
                const auto in = s["inMs"].toInteger(), len = s["durationMs"].toInteger();
                const int sourceStart = s["assetId"] == "a" ? 1000 : 3000;
                require(in >= sourceStart && in + len <= sourceStart + 6000, "镜头越过启用源区间");
                require(s["startMs"] == cursor, "生成画面存在空隙");
                if (cursor > 0) {
                    bool isBeat = false;
                    for (const auto &beat : measured) isBeat |= qRound64(beat.toInteger() / 2.) == cursor;
                    require(isBeat, "切点没有落在实测节拍上");
                }
                cursor += len;
            }
            require(cursor == 6000, "画面未覆盖已选取的配乐");
            studio.lockBeatShot(1);
            const auto locked = result(studio)["shots"].toArray().at(1);
            studio.replanBeatDraft(2);
            draft = result(studio);
            require(draft["shots"].toArray().contains(locked) && draft["shots"].toArray().size() > shots.size(),
                    "调整频率后未保留锁定的镜头和切点");
            const auto old = draft["shots"].toArray()[0].toObject();
            studio.changeBeatShot(0);
            draft = result(studio);
            const auto replacement = draft["shots"].toArray()[0].toObject();
            require(old != replacement && old["durationMs"] == replacement["durationMs"] && old["startMs"] == replacement["startMs"],
                    "换镜头应替换画面并保留切点");
            MediaEngine audition;
            studio.loadBeatPreview(&audition);
            require(audition.durationMs() == 6000, "预览播放器未加载完整的声画时间线");
            const auto preview = BeatDraft::preview(doc, draft);
            auto frames = MediaEngine::reviewFrames(preview, {450, 1550}, 160);
            require(frames.size() == 2 && !frames[0].isNull() && !frames[1].isNull(), "草稿预览无法解码合成画面");
            audition.closeSource();
            require(studio.commitBeatDraft(), "应用卡点草稿失败：" + studio.error());
            saved = studio.project().value("clips").toList();
            require(saved.mid(0, originals.size()) == originals.toVariantList() &&
                    studio.project().value("revision").toLongLong() == revision + 1 &&
                    studio.project().value("markers") == doc["markers"].toVariant() &&
                    studio.project().value("workRange") == doc["workRange"].toVariant(), "提交覆盖了已有片段、标记或范围");
            const auto first = saved[originals.size()].toMap(), last = saved.last().toMap();
            require(first.value("startMs") == 13000 && last.value("assetId") == "beat" &&
                    last.value("startMs") == 13000 && last.value("inMs") == 1000 &&
                    last.value("sourceDurationMs") == 12000, "追加位置或配乐源区间发生偏移");
            studio.undo();
            require(studio.project().value("clips").toList() == originals.toVariantList(), "一次撤销未恢复原草稿");
            studio.redo();
            require(studio.project().value("clips").toList() == saved, "重做未恢复相同片段");
            studio.generateBeatDraft("asset/silence", 15, 4);
            require(result(studio)["shots"].toArray().isEmpty() && !result(studio)["message"].toString().isEmpty() &&
                    studio.project().value("clips").toList() == saved, "静音输入应提示并保留工程");
            studio.generateBeatDraft("asset/beat", 12, 4);
            draft = result(studio);
            require(!draft["shots"].toArray().isEmpty() && draft["targetMs"] == 12000, "自定义 12 秒草稿未生成");
            studio.perform("addMarker", {{"atMs", 200}});
            require(!studio.commitBeatDraft() && studio.project().value("clips").toList() == saved, "过期方案不应提交");
        }
        {
            MediaEngine engine;
            Studio studio(directory, &engine);
            studio.openProject(id);
            require(studio.project().value("clips").toList() == saved, "重启未恢复已确认镜头");
            studio.generateBeatDraft("asset/beat", 15, 4);
            auto draft = result(studio);
            require(!draft["shots"].toArray().isEmpty(), "重启后无法生成预览");
            const auto firstId = draft["shots"].toArray().first().toObject()["assetId"].toString();
            const auto path = firstId == "a" ? a["path"].toString() : b["path"].toString();
            // A moved input invalidates the plan even when the project revision itself is unchanged.
            require(QFile::rename(path, path + ".offline"), "无法移动测试视频");
            require(!studio.commitBeatDraft() && studio.project().value("clips").toList() == saved,
                    "失效素材不应写入草稿");
            require(QFile::rename(path + ".offline", path), "无法恢复测试视频");
        }
        const QDir dir(logFolder);
        const auto sessions = dir.entryList({"AntCut-*.log"});
        require(sessions.size() == 1, "缺少诊断日志");
        QFile log(dir.filePath(sessions.first()));
        require(log.open(QIODevice::ReadOnly), "诊断日志不可读");
        const auto data = log.readAll();
        require(data.contains("beat_draft.planned") && data.contains("beats_unavailable") &&
                data.contains("commitBeatDraft") && data.contains("commit_rejected") &&
                !data.contains(work.path().toUtf8()), "诊断日志缺少结果或包含测试素材路径");
        qInfo("Beat draft playback, timing, source bounds, locks, replacement, undo/redo, persistence and diagnostics passed.");
    } catch (const std::exception &e) {
        qCritical("%s", e.what());
        return 1;
    }
}
