#include "common.h"
#include "core/analysisinput.h"
#include "core/sourceanalysis.h"
#include "scopeevidence.h"
#include <QDebug>
#include <QFile>
#include <QTemporaryDir>

int main() {
    try {
        QTemporaryDir tmp;
        require(tmp.isValid(), "无临时资料库");
        const auto library = tmp.filePath("library");
        const auto original = tmp.filePath("one take.mp4"), copy = tmp.filePath("renamed.mp4");
        const auto write = [](const QString &path, const QByteArray &bytes) {
            QFile f(path);
            require(f.open(QIODevice::WriteOnly) && f.write(bytes) == bytes.size(), "写入测试素材失败");
        };
        const auto range = [](int from, int to) { return QJsonObject{{"startMs", from}, {"endMs", to}}; };
        const QJsonArray whole{range(0, 3000)}, middle{range(500, 1500)};
        const QJsonObject frame{{"startMs", 0}, {"endMs", 3000}, {"sampleMs", 1000}, {"description", "升级后观察"}};
        const QJsonObject data{{"segments", QJsonArray{frame}}, {"audio", QJsonObject{{"status", "silence"}}}};
        auto oldFrame = frame;
        oldFrame["description"] = "旧版观察";
        const QJsonObject oldData{{"segments", QJsonArray{oldFrame}}};
        write(original, "abc");
        require(QFile::copy(original, copy), "复制素材失败");
        // Real timeline-range routing: scope proof changes analysis cost, never
        // grants a write or invents observations for content-dependent requests.
        {
            QJsonArray clips,assets;
            for(int i=0;i<3;++i){
                const auto aid=QString("source-%1").arg(i),cid=QString("video-%1").arg(i);
                assets.append(QJsonObject{{"id",aid},{"kind","video"},{"path",original},{"durationMs",4000}});
                clips.append(QJsonObject{{"id",cid},{"track","video"},{"assetId",aid},{"startMs",i*4000},{"inMs",0},{"durationMs",4000}});
            }
            const QJsonObject document{{"id","route-test"},{"revision",9},{"assets",assets},{"clips",clips}};
            auto job=[&](const QString &prompt) {
                return QJsonObject{{"id","j"},{"scope","route-test"},{"projectId","route-test"},{"messageId","turn"},
                    {"prompt",prompt},{"scopeAtSend",ScopeEvidence::bind("route-test","turn",prompt,document)}};
            };
            for (const QString &prompt : {"把第2个视频静音","把第2个镜头缩短到一秒，其他轨不要动",
                    "怎么删除第3个视频？","怎么把第二个视频开头剪去半秒？先告诉我做法。",
                    "第二条原声不用静音。","只导出成片，不要修改时间线"})
                require(requiredVideoRanges(job(prompt),document).isEmpty(),QStringLiteral("metadata route unexpectedly scanned: ")+prompt);
            for (const QString &prompt : {"剪掉第3段会不会损失必要信息？","剪得更快一些","帮我挑选关键画面",
                    "第一段太长了，节奏快一点","把第二个镜头剪短一些",
                    "怎么选择哪段视频删除比较合适？","把第2段改成电影感","听写第二段原声"})
                require(!requiredVideoRanges(job(prompt),document).isEmpty(),QStringLiteral("content request lost source evidence: ")+prompt);
            for (const auto *flag : {"sourceStudy","creativeAuthority","creativeStudyOnly","analysisOnly","sceneNarration","manualContinuation","manager","batch","nameFromContent"}) {
                auto j=job("把第2个视频静音");j[flag]=true;
                require(!requiredVideoRanges(j,document).isEmpty(),QStringLiteral("explicit source requirement lost: ")+QString::fromUtf8(flag));
            }
            auto creative=job("查看历史");creative["sourceStudy"]=true;
            require(!requiredVideoRanges(creative,document).isEmpty(),"explicit source study lost to metadata wording");
            auto exportJob=job("只导出成片，不要修改时间线");exportJob["sceneNarration"]=true;
            require(requiredVideoRanges(exportJob,document).isEmpty(),"derived scene narration overrode explicit pure export");
            auto attached=job("把第2个视频静音");attached["attachments"]=QJsonArray{QJsonObject{{"path",original}}};
            require(!requiredVideoRanges(attached,document).isEmpty(),"new attachment analysis must not disappear");
            auto stale=document;stale["revision"]=10;
            require(!requiredVideoRanges(job("把第2个视频静音"),stale).isEmpty(),"stale scope treated as authorized metadata request");
            qInfo()<<"METADATA_ANALYSIS_ROUTE_CONTROLS" << 27;
        }
        const auto sig = analysisFileSignature(original);
        const auto oldKey = original + "|title-v1/local|[{\"endMs\":3000,\"startMs\":0}]";
        {
            Store db(library);
            db.put("analysisData", "old", oldData);
            db.put("analysisIndex", oldKey, {{"ref", "old"}, {"signature", sig}});
        }
        const auto clone = SourceAnalysis::identify(copy, analysisFileSignature(copy), whole);
        const auto digest = clone["digest"].toString();
        require(digest == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad", "完整内容摘要不符");
        require(!clone.contains("legacy"), "升级后仍然读取旧版路径识别结果");
        {
            Store db(library);
            db.put("analysisData", "old-shared", oldData);
            db.put("sourceAnalysis/" + digest, "whole", {{"ref", "old-shared"}, {"ranges", whole}});
            require(SourceAnalysis::lookup(db, digest, whole).isEmpty(), "升级后仍然读取 0.8.7 的共享识别结果");
            auto oldWindows = whole;
            require(SourceAnalysis::reuseSamples(db, digest, oldWindows).isEmpty() && oldWindows == whole,
                    "升级后用 0.8.7 的识别结果填充了新采样区间");
            SourceAnalysis::save(db, digest, whole, data, oldKey, sig, true);
            require(db.get("analysisData", "old") == oldData &&
                    db.get("analysisIndex", oldKey)["ref"] == "old" &&
                    db.get("sourceAnalysis/" + digest, "whole")["ref"] == "old-shared",
                    "升级覆盖了旧版本资料库记录");
        }
        Store db(library);
        const auto narrowed = SourceAnalysis::lookup(db, digest, middle);
        const auto clipped = narrowed["segments"].toArray().first().toObject();
        require(!narrowed.contains("audio") && clipped["description"] == frame["description"] &&
                    clipped["startMs"] == 500 && clipped["endMs"] == 1500,
                "跨项目复用越过启用区间");
        require(SourceAnalysis::lookup(db, digest, {range(1500, 2500)}).isEmpty(), "从未观察的区间被当成已识别");
        QJsonArray missing{range(0, 1000), range(1000, 2000), range(2000, 3000)};
        const auto reused = SourceAnalysis::reuseSamples(db, digest, missing);
        require(reused.size() == 1 && missing == QJsonArray{range(0, 1000), range(2000, 3000)}, "补识别应排除已观察的时间窗");
        auto fresh = frame;
        fresh["description"] = "新观察";
        SourceAnalysis::save(db, digest, whole, {{"segments", QJsonArray{fresh}}}, oldKey, sig, true);
        require(SourceAnalysis::lookup(db, digest, whole)["segments"].toArray().first().toObject() == fresh,
                "刷新后的最新版本没有生效");
        {
            Store reopened(library, Store::Access::ReadOnly);
            require(SourceAnalysis::lookup(reopened, digest, whole)["segments"].toArray().first().toObject() == fresh,
                    "重新打开资料库后未复用新识别结果");
        }
        write(copy, "abd");
        const auto changed = SourceAnalysis::identify(copy, analysisFileSignature(copy), whole);
        require(changed["digest"] != digest && !changed.contains("legacy") &&
                SourceAnalysis::lookup(db, changed["digest"].toString(), whole).isEmpty(), "同名等长替换误用缓存");
        require(QFile::remove(copy) && SourceAnalysis::identify(copy, sig, whole).isEmpty(), "缺失源文件仍被识别");
    } catch (const std::exception &error) {
        qCritical() << error.what();
        return 1;
    }
    return 0;
}
