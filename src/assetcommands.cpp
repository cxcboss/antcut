#include "common.h"
#include "core/files.h"
#include "media/mediaengine.h"
#include "studio.h"
#include <QFutureWatcher>
#include <QtConcurrent>

namespace {
QJsonObject instruction(const QJsonObject &job) {
    auto guides = job["acceptedGuides"].toArray();
    if (!guides.isEmpty())
        return guides.last().toObject();
    return {{"text", job["prompt"]},
            {"attachments", job["attachments"]},
            {"selectedClipId", job["selectedClipId"]}};
}

bool containsFile(const QJsonArray &entries, const QString &path, bool explicitDirectory = false) {
    for (const auto entry : entries)
        if ((!explicitDirectory || entry.toObject()["explicitDirectory"].toBool()) &&
            includesPath(entry.toObject()["path"].toString(), path))
            return true;
    return false;
}
} // namespace

void Studio::assetCommand(const QString &projectId, const QString &type, const QJsonObject &args,
                          const QJsonObject &job, const QString &step, std::function<void()> done) {
    const auto jobId = job["id"].toString();
    const auto assetId = args["assetId"].toString();
    auto doc = db.get("documents", projectId);
    auto assets = doc["assets"].toArray();
    int index = indexOfId(assets, assetId);
    require(index >= 0, "没有找到素材");
    const auto oldPath = assets[index].toObject()["path"].toString();
    const bool proxy = type == "makeProxy";
    const auto path = QFileInfo(proxy ? oldPath : localPath(args["path"].toVariant())).canonicalFilePath();
    require(QFileInfo(path).isFile(), "素材文件不存在");
    if (!jobId.isEmpty()) {
        auto message = instruction(job);
        auto clips = doc["clips"].toArray();
        int selected = indexOfId(clips, message["selectedClipId"].toString());
        require(selected >= 0 && clips[selected].toObject()["assetId"] == assetId,
                "请先在时间线上选中要处理的素材片段");
        if (!proxy)
            require(containsFile(message["attachments"].toArray(), path) ||
                        containsFile(db.list("sources"), path, true),
                    "请把替换文件附到本条指令，或选择已添加素材目录中的文件");
    }
    const auto epoch = epochs.value(jobId);
    const QString key = projectId + "/" + assetId + "/" + type + "/" + jobId + "/" + QString::number(epoch);
    require(!imports.contains(key), "素材已在处理中");
    imports.insert(key);
    feedback(proxy ? "正在生成预览代理" : "正在重新关联素材");
    auto watcher = new QFutureWatcher<QPair<QJsonObject, QString>>(this);
    connect(watcher, &QFutureWatcherBase::finished, this, [=, this] {
        auto [result, error] = watcher->result();
        watcher->deleteLater();
        imports.remove(key);
        if (!jobId.isEmpty() && (epochs.value(jobId) != epoch || !activeJobs.contains(jobId)))
            return;
        try {
            require(error.isEmpty(), error);
            auto list = db.get("documents", projectId)["assets"].toArray();
            int at = indexOfId(list, assetId);
            require(at >= 0 && list[at].toObject()["path"] == oldPath, "素材在处理期间已更换");
            result["assetId"] = assetId;
            edit(projectId, proxy ? "setProxy" : "relinkAsset", result, jobId.isEmpty() ? "用户" : "AI",
                 jobId, step);
            if (done)
                done();
        } catch (const std::exception &e) {
            if (jobId.isEmpty())
                failure(QString::fromUtf8(e.what()));
            else
                failJob(jobId, QString::fromUtf8(e.what()));
        }
    });
    watcher->setFuture(QtConcurrent::run([proxy, path, cache = directory] {
        try {
            QJsonObject result;
            if (proxy) {
                result["proxyPath"] = MediaEngine::makeProxy(path, cache + "/proxies");
                require(QFileInfo(result["proxyPath"].toString()).isFile(), "预览代理生成失败");
            } else {
                QStringList errors;
                auto items = probeFiles({path}, cache, errors);
                require(!items.isEmpty(), errors.isEmpty() ? QString("素材无法读取") : errors.join("、"));
                result["asset"] = items.first();
            }
            return qMakePair(result, QString{});
        } catch (const std::exception &e) {
            return qMakePair(QJsonObject{}, QString::fromUtf8(e.what()));
        }
    }));
}

void Studio::recycleCommand(const QJsonObject &job, const QJsonObject &cmd, const QString &step) {
    const auto currentId = job["projectId"].toString();
    const auto target = cmd["projectId"].toString(currentId);
    auto doc = db.get("documents", target);
    require(!doc.isEmpty(), "没有找到指定草稿");
    auto message = instruction(job);
    const auto text = message["text"].toString().trimmed();
    const bool restore = cmd["type"] == "restoreProject";
    static const QRegularExpression trash(
        QStringLiteral("删除|移除|丢弃|扔掉|移.{0,16}(回收站|废纸篓)|\\b(trash|"
                       "delete|discard)\\b"),
        QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression recover(
        QStringLiteral("恢复|还原|找回|移出.{0,10}(回收站|废纸篓)|\\b(restore|"
                       "recover|undelete)\\b"),
        QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression uncertain(
        QStringLiteral("不要|不用|别|不想|禁止|取消|不删|勿|莫|保留|不恢复|"
                       "不还原|如何|怎么|能否|是否|能不能|永久|彻底|[?？]|\\b("
                       "don.t|do not|never|how|permanently)\\b"),
        QRegularExpression::CaseInsensitiveOption);
    require((restore ? recover : trash).match(text).hasMatch() && !uncertain.match(text).hasMatch() &&
                (restore || !recover.match(text).hasMatch()),
            "请明确要求将草稿移入最近删除或从中恢复");
    const bool named =
        !doc["name"].toString().isEmpty() && text.contains(doc["name"].toString(), Qt::CaseInsensitive);
    bool attached = false;
    for (const auto entry : message["attachments"].toArray())
        attached |= entry.toObject()["projectId"].toString() == target;
    static const QRegularExpression object(QStringLiteral("项目|草稿|\\b(project|draft)\\b"),
                                           QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression content(
        QStringLiteral("素材|片段|字幕|音轨|旁白|文件|\\b(asset|clip|subtitle|"
                       "track|file)s?\\b"),
        QRegularExpression::CaseInsensitiveOption);
    auto wording = text;
    if (named)
        wording.replace(doc["name"].toString(), QString(), Qt::CaseInsensitive);
    require((named || object.match(wording).hasMatch() || attached) && !content.match(wording).hasMatch(),
            "请明确指定要处理的是项目草稿");
    require(named || attached || (target == currentId && job["scope"] == target),
            "请指明要处理的项目名称，或把项目附到指令中");
    require(target == currentId || !isLocked(target), "另一个任务正在修改这个项目");
    require(restore == !doc["trashedAt"].toString().isEmpty(),
            restore ? "该项目未在最近删除中" : "该项目已在最近删除中");
    edit(target, cmd["type"].toString(), {}, "AI", job["id"].toString(), step);
}
