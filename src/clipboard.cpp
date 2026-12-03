#include "studio.h"
#include "common.h"
#include "media/mediaengine.h"
#include <QClipboard>
#include <QGuiApplication>
#include <QMimeData>

namespace {
const QString itemType = QStringLiteral("application/x-jianjiyi-timeline");
}
void Studio::copyTimeline(bool cut, bool attributes, bool ripple) {
    safe([&] {
        guardManual();
        auto clips = current["clips"].toArray();
        auto index = indexOfId(clips, selection);
        require(index >= 0, "请先选择时间线片段");
        auto clip = clips.at(index).toObject();
        const auto token = newId();
        const auto assets = db.get("documents", scope()).value("assets").toArray();
        const auto assetIndex = indexOfId(assets, clip["assetId"].toString());
        QJsonObject snapshot{{"token", token}, {"attributes", attributes}, {"clip", clip}};
        if (assetIndex >= 0)
            snapshot["asset"] = assets[assetIndex];
        db.put("app", "clipClipboard", snapshot);
        auto mime = new QMimeData;
        mime->setData(itemType, token.toUtf8());
        if (!attributes && !clip["text"].toString().isEmpty())
            mime->setText(clip["text"].toString());
        QGuiApplication::clipboard()->setMimeData(mime);
        if (cut)
            edit(scope(), "remove", {{"clipId", selection}, {"ripple", ripple}});
        else
            feedback(attributes ? "已复制属性" : "已复制片段");
    });
}
void Studio::pasteTimeline(bool attributes) {
    safe([&] {
        guardManual();
        auto saved = db.get("app", "clipClipboard");
        const auto mime = QGuiApplication::clipboard()->mimeData();
        require(mime && !saved.isEmpty() && mime->data(itemType) == saved["token"].toString().toUtf8(),
                "剪贴板里没有来自本资料库的片段");
        const auto clip = saved["clip"].toObject();
        if (attributes || saved["attributes"].toBool()) {
            edit(scope(), "pasteAttributes", {{"source", clip}, {"clipId", selection}});
        } else {
            auto id = newId();
            edit(scope(), "pasteClip", {{"clip", clip}, {"asset", saved["asset"]}, {"newId", id},
                                        {"atMs", media->positionMs()}});
            setSelectedClipId(id);
        }
    });
}
