#include "common.h"
#include "core/analysisinput.h"
#include "core/diagnostics.h"
#include "core/sourceanalysis.h"
#include "media/audiotiming.h"
#include "media/mediaengine.h"
#include "media/shotanalysis.h"
#include "studio.h"

#include <QElapsedTimer>
#include <QFile>
#include <QGuiApplication>
#include <QProcess>
#include <QThread>
#include <cstdio>

namespace {
void until(const std::function<bool()> &done, const QString &failure, int timeout = 12000) {
    QElapsedTimer timer;
    timer.start();
    while (!done()) {
        require(timer.elapsed() < timeout, failure);
        QCoreApplication::processEvents(QEventLoop::AllEvents, 25);
        QThread::msleep(5);
    }
}
QVariantList search(Studio &studio, const QString &text, bool whole = false) {
    studio.requestShotSearch(text, whole);
    until([&] { return !studio.shotSearch().value("searching").toBool(); }, "搜索未完成");
    require(studio.shotSearch().value("searchError").toString().isEmpty(), "搜索失败");
    return studio.shotSearch().value("rows").toList();
}
QJsonObject segment(qint64 from, qint64 to, qint64 sample, const QString &description, const QString &ocr) {
    return {{"startMs", from}, {"endMs", to}, {"sampleMs", sample}, {"description", description}, {"ocr", QJsonArray{ocr}}};
}
}

int main(int argc, char **argv) {
    QGuiApplication app(argc, argv);
    try {
        QTemporaryDir temp;
        require(temp.isValid(), "无法创建测试目录");
        const auto dir = temp.filePath("library");
        Diagnostics::Session logs(temp.filePath("logs"));
        const auto path = temp.filePath("火箭起飞.mp4");
        const auto ffmpeg = AudioTiming::executable("ffmpeg");
        if (ffmpeg.isEmpty()) return 77;
        const auto rc = QProcess::execute(ffmpeg, {"-nostdin", "-v", "error", "-f", "lavfi", "-i",
            "color=black:s=96x64:r=10:d=6,drawbox=x=0:y=0:w=iw:h=ih:color=white:t=fill:enable='between(t,2,3.99)'",
            "-c:v", "mpeg4", "-q:v", "3", "-pix_fmt", "yuv420p", path});
        require(rc == 0, "合成测试原片失败");
        const QJsonArray full{QJsonObject{{"startMs", 0}, {"endMs", 6000}}};
        const auto cuts = ShotAnalysis::detectScenes(path, full, std::make_shared<std::atomic_bool>(false));
        const auto spans = cuts["ranges"].toArray();
        require(spans.size() == 3 && spans.at(1).toObject()["startMs"] == 2000 &&
                spans.at(1).toObject()["endMs"] == 4000, "实际 FFmpeg 镜头检测的边界错误");
        auto doc = Edit::newDocument("素材搜索测试");
        const auto pid = doc["id"].toString(), aid = newId(), sig = analysisFileSignature(path);
        auto asset = MediaEngine::probe(path);
        asset["id"] = aid;
        asset["name"] = QFileInfo(path).fileName();
        asset["path"] = path;
        asset["proxyPath"] = "untrusted-proxy";
        asset["alpha"] = true;
        const auto sparePath = temp.filePath("移走的素材.mp4"), spareId = newId();
        require(QFile::copy(path, sparePath), "无法创建失效测试素材");
        auto spare = asset;
        spare["id"] = spareId;
        spare["path"] = sparePath;
        spare["name"] = QFileInfo(sparePath).fileName();
        doc["assets"] = QJsonArray{asset, spare};
        Edit::apply(doc, "addClip", {{"assetId", aid}, {"track", "video"}, {"inMs", 2000}, {"durationMs", 2000}});
        const QJsonArray evidence{segment(0, 2000, 900, "山洞", ""), segment(1500, 4300, 3000, "路牌立在山坡上", "Wolf CAMP"),
                                  segment(1500, 4300, 3000, "路牌立在山坡上", "Wolf CAMP"),
                                  segment(2000, 5000, 4450, "在片外的白鹤", ""),
                                  segment(0, 7000, 3000, "越界时间码", "")};
        {
            Store store(dir);
            // The synthetic video has no audio track. The speech cache is a separate signed fixture.
            store.saveDocument(doc);
            store.put("analysisData", "obsolete", {{"segments", QJsonArray{segment(2000, 4000, 2850, "旧版识别的景物", "")}}});
            store.put("analysisIndex", QFileInfo(path).canonicalFilePath() + "|obsolete", {{"signature", sig}, {"ref", "obsolete"}});
            store.put(SourceAnalysis::dataSpace, "evidence", {{"segments", evidence}, {"title", "火箭起飞"}});
            store.put(SourceAnalysis::pathSpace, QFileInfo(path).canonicalFilePath() + "|local", {{"signature", sig}, {"ref", "evidence"}});
            store.put(SourceAnalysis::dataSpace, "spare", {{"segments", QJsonArray{segment(0, 6000, 2400, "路边的猫", "")}}});
            store.put(SourceAnalysis::pathSpace, QFileInfo(sparePath).canonicalFilePath() + "|local",
                      {{"signature", analysisFileSignature(sparePath)}, {"ref", "spare"}});
            store.put("speechEvidence/" + pid, "original-clip", {{"signature", sig}, {"assetId", aid},
                {"segments", QJsonArray{QJsonObject{{"startMs", 2500}, {"endMs", 2900}, {"text", "我们出发吧"}}}}});
        }
        MediaEngine media;
        Studio studio(dir, &media);
        studio.openProject(pid);
        require(search(studio, "旧版识别的景物", true).isEmpty(), "镜头搜索仍在读取旧版识别结果");
        require(search(studio, "火箭").isEmpty(), "文件名和无时间码的标题不能产生语义命中");
        require(search(studio, "山洞").isEmpty() && search(studio, "白鹤").isEmpty(), "已剪除区间参与了搜索");
        require(search(studio, "山洞", true).size() == 1 && search(studio, "越界时间码", true).isEmpty(),
                "显式检索整条原片的边界错误");
        const auto speech = search(studio, "出发");
        require(speech.size() == 1 && speech.first().toMap().value("inMs") == 2500 &&
                speech.first().toMap().value("outMs") == 2900, "原声转写搜索错误");
        const auto hits = search(studio, "路牌 camp");
        require(hits.size() == 1, "画面描述与 OCR 应在同帧合并并去重");
        const auto hit = hits.first().toMap();
        require(hit.value("inMs") == 2000 && hit.value("outMs") == 4000 && !hit.contains("path"), "源区间裁剪错误");
        const auto id = hit.value("id").toString();
        const auto preview = studio.shotPreviewAsset(id);
        require(preview.value("path") == path && !preview.contains("proxyPath"), "试看没有使用原片");
        MediaEngine player;
        require(player.openSource(preview), "无法打开原片试看");
        player.seek(2000);
        player.closeSource();
        const auto original = studio.project().value("clips");
        const auto history = studio.history().size();
        require(studio.appendSearchShot(id), "镜头未加入主轨");
        const auto clips = studio.project().value("clips").toList();
        require(clips.size() == 2 && clips.last().toMap().value("inMs") == 2000 &&
            clips.last().toMap().value("startMs") == 2000 && clips.last().toMap().value("durationMs") == 2000 &&
            studio.history().size() == history + 1, "镜头入出点或编辑历史错误");
        {
            Store reader(dir, Store::Access::ReadOnly);
            require(reader.get("documents", pid)["clips"].toArray().size() == 2, "镜头没有持久保存");
        }
        studio.undo();
        require(studio.project().value("clips") == original, "加入镜头不能一次撤销");
        const auto stale = search(studio, "路边的猫").first().toMap().value("id").toString();
        QFile moved(sparePath);
        require(moved.rename(sparePath + ".moved"), "无法模拟外部源文件移动");
        require(studio.shotPreviewAsset(stale).isEmpty() && !studio.appendSearchShot(stale), "原片失效后仍能插入");
        require(studio.project().value("clips") == original, "失效结果改变了时间线");
        require(moved.rename(sparePath), "无法恢复测试原片");
        search(studio, {}, true);
        studio.indexShotAsset(aid);
        until([&] { return !studio.shotSearch().value("indexing").toBool(); }, "本机索引未完成", 90000);
        require(studio.shotSearch().value("indexMessage").toString().contains("已保存"),
                "本机索引失败：" + studio.shotSearch().value("indexMessage").toString());
        {
            const auto cacheKey = QFileInfo(path).canonicalFilePath() + "|shot-search-v1|" +
                QString::fromUtf8(QJsonDocument(full).toJson(QJsonDocument::Compact));
            Store reader(dir, Store::Access::ReadOnly);
            const auto ref = reader.get(SourceAnalysis::pathSpace, cacheKey)["ref"].toString();
            require(reader.get(SourceAnalysis::dataSpace, ref)["segments"].toArray().size() >= 3,
                    "本机视觉助手没有为三个真实镜头分别保存观察");
        }
        require(!search(studio, {}, true).isEmpty(), "本机索引没有生成可浏览的镜头");
        studio.indexShotAsset(aid);
        require(studio.shotSearch().value("indexMessage").toString().contains("最新") &&
                !studio.shotSearch().value("indexing").toBool(), "已完成的索引不应重复解码");
        until([&] { return !studio.shotSearch().value("searching").toBool(); }, "索引复用后未刷新");
        studio.indexShotAsset("unknown");
        require(studio.shotSearch().value("indexMessage").toString().contains("失效"), "无效源索引应给出原因");
        QByteArray audit;
        for (const auto &file : QDir(temp.filePath("logs")).entryList({"*.log"}, QDir::Files)) {
            QFile f(QDir(temp.filePath("logs")).filePath(file));
            require(f.open(QIODevice::ReadOnly), "无法读取诊断日志");
            audit += f.readAll();
        }
        require(audit.contains("shot.search_finished") && audit.contains("shot.index_finished") &&
                audit.contains("source_changed") && audit.contains("source_unavailable") && !audit.contains("Wolf CAMP") &&
                !audit.contains(path.toUtf8()), "搜索诊断遗漏结果、失效原因或泄漏了外部内容");
    } catch (const std::exception &error) {
        std::fprintf(stderr, "%s\n", error.what());
        return 1;
    }
    return 0;
}
