#include "common.h"
#include "core/diagnostics.h"
#include "core/edits.h"
#include "media/audiotiming.h"
#include "media/finishanalysis.h"
#include "media/mediaengine.h"
#include "studio.h"
#include <QElapsedTimer>
#include <QGuiApplication>
#include <QPainter>
#include <QThread>
#include <cstdio>

namespace {
void wait(Studio &s) {
    QElapsedTimer timer;
    timer.start();
    while (s.finishToolsRunning()) {
        require(timer.elapsed() < 60000, "等待成片工具超时");
        QCoreApplication::processEvents(QEventLoop::AllEvents, 25);
        QThread::msleep(5);
    }
}
QString video(const QDir &dir, const QString &type) {
    const auto path = dir.filePath(type + ".mp4");
    for (int i = 0; i < 48; ++i) {
        QImage image(240, 136, QImage::Format_RGB32);
        image.fill(type == "qc" && i >= 30 ? QColor(190, 80, 20) : Qt::black);
        if (type == "subject" || (i >= 15 && i < 30)) {
            QPainter p(&image);
            int x = type == "subject" ? (i < 24 ? 16 : 174) + i % 12 : i * 4;
            p.fillRect(x, 16 + i % 8 * 3, 26, 45, Qt::white);
        }
        require(image.save(dir.filePath(QString("%1.bmp").arg(i, 3, 10, QChar('0')))), "无法创建合成帧");
    }
    QProcess p;
    p.start(AudioTiming::executable("ffmpeg"), {"-nostdin",
                                                "-v",
                                                "error",
                                                "-framerate",
                                                "12",
                                                "-i",
                                                dir.filePath("%03d.bmp"),
                                                "-f",
                                                "lavfi",
                                                "-i",
                                                "aevalsrc=if(lt(t\\,2.6)\\,0\\,0.15*sin(440*2*PI*t)):s=48000:d=4",
                                                "-c:v",
                                                "mpeg4",
                                                "-q:v",
                                                "3",
                                                "-pix_fmt",
                                                "yuv420p",
                                                "-c:a",
                                                "aac",
                                                "-t",
                                                "4",
                                                path});
    require(p.waitForFinished(15000) && p.exitCode() == 0,
            "无法创建合成测试视频 " + QString::fromUtf8(p.readAllStandardError()));
    return path;
}
QJsonObject shot(const QString &id, const QString &assetId, int start, int in, int length) {
    return {{"id", id},         {"assetId", assetId}, {"track", "video"},
            {"startMs", start}, {"inMs", in},         {"durationMs", length}};
}
QJsonObject row(const QVariantList &rows, const QString &key, const QString &value) {
    for (const auto &v : rows)
        if (v.toMap().value(key).toString() == value) return QJsonObject::fromVariantMap(v.toMap());
    return {};
}
} // namespace

int main(int argc, char **argv) {
    QGuiApplication app(argc, argv);
    try {
        QTemporaryDir temp;
        require(temp.isValid(), "无法创建临时资料库");
        const QDir d(temp.path());
        Diagnostics::Session diagnostics(d.filePath("logs"));
        require(!AudioTiming::executable("ffmpeg").isEmpty(), "找不到 FFmpeg");
        const auto source = video(d, "subject");
        const auto output = video(d, "qc");
        auto doc = Edit::newDocument("竖屏和质检验收");
        const auto pid = doc["id"].toString();
        const auto assetId = newId();
        auto asset = MediaEngine::probe(source);
        require(asset["kind"] == "video" && asset["durationMs"].toInteger() >= 4000, "无法读取合成素材");
        asset["id"] = assetId;
        const auto id1 = newId(), id2 = newId(), id3 = newId(), id4 = newId();
        auto edited = shot(id2, assetId, 2000, 0, 600);
        edited["positionX"] = 27;
        auto disabled = shot(id3, assetId, 2600, 0, 200);
        disabled["disabled"] = true;
        auto wide = shot(id4, assetId, 2800, 0, 4000);
        doc["width"] = 1920;
        doc["height"] = 1080;
        doc["assets"] = QJsonArray{asset};
        doc["clips"] = QJsonArray{shot(id1, assetId, 0, 2000, 2000), edited, disabled, wide};
        const auto photoId = newId();
        auto photo = shot(newId(), photoId, 2000, 0, 2000);
        auto stills =
            FinishAnalysis::stillRanges({{"assets", QJsonArray{QJsonObject{{"id", photoId}, {"kind", "image"}}}},
                                         {"clips", QJsonArray{photo, shot(newId(), assetId, 3000, 0, 500)}},
                                         {"exportRange", QJsonObject{{"inMs", 2500}, {"outMs", 3900}}}});
        require(stills == QJsonArray{QJsonObject{{"startMs", 0}, {"endMs", 500}},
                                     QJsonObject{{"startMs", 1000}, {"endMs", 1400}}},
                "图片静帧区间没有处理导出入点或叠加的活动视频");
        auto first = shot(newId(), photoId, 0, 0, 2000);
        first["fadeInMs"] = 500;
        const auto adjacent = FinishAnalysis::stillRanges(
            {{"assets", QJsonArray{QJsonObject{{"id", photoId}, {"kind", "image"}}}},
             {"clips", QJsonArray{first, photo}}});
        require(adjacent == QJsonArray{QJsonObject{{"startMs", 500}, {"endMs", 2000}},
                                       QJsonObject{{"startMs", 2000}, {"endMs", 4000}}},
                "连续图片切点或淡入被当成同一段正常静帧");
        auto existingPortrait = doc;
        existingPortrait["width"] = 720;
        existingPortrait["height"] = 1280;
        existingPortrait["clips"] = QJsonArray{edited};
        const auto protectedPortrait = FinishAnalysis::portrait(existingPortrait, [] { return false; });
        require(!protectedPortrait["changeCanvas"].toBool() && protectedPortrait["width"].toInt() == 720 &&
                    protectedPortrait["protected"].toInt() == 1,
                "已有竖屏画布或显式手调被覆盖");
        const auto record = newId();
        const auto peer = Edit::newDocument("其它工程");
        const auto peerId = peer.value("id").toString();
        {
            Store store(temp.path());
            store.saveDocument(doc);
            store.saveDocument(peer);
            store.put("exports", record,
                      {{"id", record},
                       {"projectId", pid},
                       {"status", "completed"},
                       {"path", output},
                       {"expectedStillRanges", QJsonArray{QJsonObject{{"startMs", 2500}, {"endMs", 4000}}}}});
        }
        {
            MediaEngine engine;
            Studio studio(temp.path(), &engine);
            studio.goHome();
            studio.analyzePortrait();
            wait(studio);
            require(studio.portraitReport().value("reason") == "no_picture", "未打开项目时缺少失败结果");
            studio.openProject(pid);
            studio.analyzePortrait();
            wait(studio);
            const auto portrait = studio.portraitReport();
            auto rows = portrait.value("rows").toList();
            auto subject = row(rows, "clipId", id1);
            require(portrait.value("status") == "ready" && rows.size() == 3, "构图未跳过停用镜头");
            require(subject["method"] == "motion" && subject["transform"].toObject()["positionX"].toDouble() < -200 &&
                        !subject["thumbnail"].toString().isEmpty(),
                    "右侧主体裁切未尊重镜头入点");
            require(row(rows, "clipId", id2)["method"] == "protected", "手调构图未受到保护");
            require(row(rows, "clipId", id4)["method"] == "fit", "横跨画面的主体未保留完整构图");
            auto before = studio.history().size();
            studio.applyPortraitSuggestions({id1});
            require(studio.error().isEmpty() && studio.history().size() == before + 1 &&
                        studio.project().value("width") == 1080 &&
                        row(studio.project().value("clips").toList(), "id", id2)["positionX"].toInt() == 27,
                    "构图未通过可撤销的单次事务应用");
            studio.undo();
            require(studio.project().value("width") == 1920 &&
                        !row(studio.project().value("clips").toList(), "id", id1).contains("scaleX"),
                    "撤销未恢复原画布或原镜头");
            studio.redo();
            studio.scanFinishedVideo({}, record);
            wait(studio);
            auto report = studio.qualityReport();
            rows = report.value("rows").toList();
            require(report.value("status") == "ready" && !report.value("loudness").toString().isEmpty() &&
                        !report.value("peak").toString().isEmpty(),
                    "缺少真实成片响度结果：" + report.value("reason").toString() + " " + report.value("message").toString());
            const auto black = row(rows, "kind", "black"), silence = row(rows, "kind", "silence");
            require(black["startMs"].toInt() == 0 && black["endMs"].toInt() >= 1100 && silence["endMs"].toInt() >= 2500,
                    "黑场或静音时间区间不正确");
            int expected = 0, suspicious = 0;
            for (auto v : rows) {
                auto r = v.toMap();
                if (r.value("kind") != "freeze") continue;
                if (r.value("expected").toBool()) {
                    ++expected;
                    require(r.value("endMs").toInt() >= 3990, "未封闭文件末尾的冻结区间");
                } else ++suspicious;
            }
            require(expected == 1 && suspicious > 0, "图片静帧与未知静帧未区分");
            studio.openProject(peerId);
            studio.scanFinishedVideo(d.filePath("wrong.mp4"), record);
            require(!studio.finishToolsRunning() && studio.qualityReport().value("reason") == "record_changed",
                    "旧接口接受了错误路径");
            studio.scanFinishedVideo(output, record);
            const auto request = studio.qualityReport().value("requestId").toString();
            require(studio.finishToolsRunning() && !request.isEmpty() &&
                        !studio.cancelFinishRequest(request, pid) && !studio.cancelFinishRequest("old", peerId),
                    "错误工作区或请求可取消扫描");
            wait(studio);
            report = studio.qualityReport();
            require(report.value("status") == "ready" && report.value("projectId") == pid &&
                        report.value("recordPath") == output && report.value("requestId") == request,
                    "旧接口无法在另一工程显式扫描精确记录");
            if (report.value("canPreview").toBool()) {
                require(studio.finishedReviewCurrent(request, peerId), "当前报告不能复看");
                const auto held = d.filePath("previous.mp4");
                const auto modified = QFileInfo(output).lastModified();
                require(QFile::rename(output, held) && QFile::copy(held, output), "无法创建同字节的替换文件");
                QFile replaced(output);
                require(replaced.open(QIODevice::ReadWrite) &&
                            replaced.setFileTime(modified, QFileDevice::FileModificationTime), "无法保留文件修改时间");
                replaced.close();
                require(!studio.finishedReviewCurrent(request, peerId), "复看误读了同路径的新文件对象");
                require(QFile::remove(output) && QFile::rename(held, output), "无法恢复测试成片");
            }
            {
                Store store(temp.path());
                const auto duplicate = newId();
                const QJsonObject head{{"id", duplicate}, {"projectId", peerId}, {"stage", "export"},
                                       {"status", "completed"}, {"outputPath", output}};
                store.put("jobs", duplicate, head);
                store.put("jobHeads", duplicate, head);
                require(!studio.finishedRecordMatches(output, record, pid), "允许了共用输出路径的记录");
                studio.scanFinishedVideo(output, record);
                require(!studio.finishToolsRunning() && studio.qualityReport().value("reason") == "record_changed",
                        "共用路径仍启动了记录扫描");
                store.erase("jobHeads", duplicate);
                store.erase("jobs", duplicate);
            }
            studio.scanFinishedRecord(output, record, pid);
            const auto released = studio.qualityReport().value("requestId").toString();
            studio.releaseFinishRequest(released, peerId);
            require(!released.isEmpty() && !studio.cancelFinishRequest(released, peerId), "已关闭工作台仍能取消");
            studio.cancelFinishAnalysis();
            wait(studio);
            require(studio.qualityReport().value("status") == "cancelled", "原生取消接口不可用");
            studio.scanFinishedRecord(output, record, pid);
            const auto moved = studio.qualityReport().value("requestId").toString();
            studio.openProject(pid);
            studio.openProject(peerId);
            require(!moved.isEmpty() && !studio.cancelFinishRequest(moved, peerId), "切换工作区往返恢复了旧取消权限");
            studio.cancelFinishAnalysis();
            wait(studio);
            studio.scanFinishedVideo(output, {});
            require(studio.cancelFinishRequest(studio.qualityReport().value("requestId").toString(), peerId),
                    "本轮工作区无法取消显式扫描");
            wait(studio);
            require(studio.qualityReport().value("status") == "cancelled", "无法取消成品扫描");
            studio.scanFinishedVideo(d.filePath("missing.mp4"), {});
            wait(studio);
            require(studio.qualityReport().value("reason") == "file_missing", "缺失成品未报告可恢复错误");
            studio.scanFinishedVideo(QUrl::fromLocalFile(output).toString(), {});
            wait(studio);
            require(studio.qualityReport().value("status") == "ready", "失败后未能从文件选择入口恢复");
        }
        Store restored(temp.path());
        auto saved = restored.get("documents", pid);
        require(saved["width"] == 1080 && saved["height"] == 1920 &&
                    saved["clips"].toArray().first().toObject()["positionX"].toDouble() < 0,
                "重读草稿时构图未持久化");
        const auto logs = QDir(d.filePath("logs")).entryList({"*.log"}, QDir::Files);
        require(!logs.isEmpty(), "缺少诊断日志");
        QFile log(QDir(d.filePath("logs")).filePath(logs.first()));
        require(log.open(QIODevice::ReadOnly), "无法读取结果日志");
        auto bytes = log.readAll();
        require(bytes.contains("finish.completed") && bytes.contains("file_missing") &&
                    bytes.contains("smartPortrait") && !bytes.contains(output.toUtf8()),
                "未能核实成功、失败或日志脱敏");
        std::puts("finish_tools passed");
        return 0;
    } catch (const std::exception &e) {
        std::fprintf(stderr, "%s\n", e.what());
        return 1;
    }
}
