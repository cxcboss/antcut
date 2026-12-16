#include "transitions.h"
#include "common.h"
#include <algorithm>
#include <cmath>

namespace Transition {
namespace {
struct Preset {
    Kind kind;
    QString id, name, category, hint;
    qint64 duration;
};
const QList<Preset> &presets() {
    static const QList<Preset> values=[] {
        QList<Preset> rows{
        {Kind::Dissolve, "dissolve", "叠化", "基础", "柔和过渡、时间经过、收尾", 340},
        {Kind::BlackDip, "black-dip", "淡黑", "基础", "段落结束、场景换章", 440},
        {Kind::WhiteFlash, "white-flash", "白闪", "光效", "短促强调、踩点、动作变化", 180},
        {Kind::ZoomIn, "zoom-in", "推近", "镜头", "动作起势、主体揭晓", 260},
        {Kind::ZoomOut, "zoom-out", "拉远", "镜头", "从特写切到全景、打开空间", 300},
        {Kind::WhipLeft, "whip-left", "向左甩镜", "镜头", "衔接向左运动、快速换场", 250},
        {Kind::WhipRight, "whip-right", "向右甩镜", "镜头", "衔接向右运动、快速换场", 250},
        {Kind::WhipUp, "whip-up", "向上甩镜", "镜头", "竖屏场景切换、向上运动", 250},
        {Kind::WhipDown, "whip-down", "向下甩镜", "镜头", "竖屏场景切换、向下运动", 250},
        {Kind::CameraMove, "camera-move", "自定义运镜", "镜头", "按两个镜头的运动方向设计平移和推拉", 320}
        };
        const QStringList basics{"柔光","墨色","雾白","金晕","蓝调","暮色","晨曦","琥珀","深海","茶绿","暖灰","樱粉","月白","紫夜","银幕","透光","暖闪"};
        for(int i=0;i<basics.size();++i)
            rows.append({Kind::Graphic,"tone-"+QString::number(i),basics[i],"基础","色调呼吸、场景分隔",i==16?220:400});
        const QStringList moves{"左上","右上","左下","右下","向左","向右","向上","向下","中心"};
        for (int i=0;i<18;++i)
            rows.append({Kind::Glide,"glide-"+QString::number(i),moves[i%9]+(i<9?"轻推":"急拉"),"镜头","保持运动方向，主体衔接",i<9?390:240});
        const QStringList masks{"暖帘","圆窗","菱形","光圈","百叶","横帘","斜切","反斜切","左右开幕","上下开幕","棋盘","错落方格","波浪","扇面","星芒","折扇","胶片","快门","双圆","花瓣","水滴","书页","窗格","斜纹","印章"};
        for(int i=0;i<masks.size();++i)
            rows.append({Kind::Graphic,"mask-"+QString::number(i),masks[i],"创意","造型遮罩、主题换场",i==0?680:460});
        return rows;
    }();
    return values;
}
const Preset *find(const QString &id) {
    for (const auto &preset : presets()) if (preset.id == id) return &preset;
    return nullptr;
}
const Preset *find(Kind kind) {
    for (const auto &preset : presets()) if (preset.kind == kind) return &preset;
    return nullptr;
}
qint64 maxDuration(const Cut &cut, Kind kind) {
    return qMin<qint64>(1500, kind == Kind::Dissolve ? qMin(cut.leftLength, cut.rightLength / 2)
                                                    : qMin(cut.leftLength, cut.rightLength));
}
qint64 minimum(const QJsonObject &document) {
    return qMax<qint64>(80, 2000 / qBound(1, document["fps"].toInt(30), 120) + 1);
}
Motion customMotion(const QJsonObject &values) {
    const auto zoom = std::clamp(values["zoom"].toDouble(.30), .05, .65);
    const auto limit = qMin(.24, zoom / 2);
    return {zoom, std::clamp(values["x"].toDouble(.12), -limit, limit),
                  std::clamp(values["y"].toDouble(-.07), -limit, limit)};
}
}

QString label(Kind kind) {
    const auto preset = find(kind);
    return preset ? preset->name : QString();
}

QJsonArray catalog() {
    QJsonArray list;
    for (const auto &item : presets())
        list.append(QJsonObject{{"id", item.id}, {"name", item.name}, {"category", item.category},
                                {"scene", item.hint}, {"durationMs", item.duration}});
    return list;
}

QList<Cut> cuts(const QJsonObject &document) {
    QList<QJsonObject> visible;
    for (const auto &entry : document["clips"].toArray()) {
        const auto clip = entry.toObject();
        if (clip["track"] == "video" && clip["videoLane"].toString().isEmpty() && !clip["disabled"].toBool() &&
            clip["opacity"].toDouble(1) > 0 && clip["durationMs"].toInteger() > 0)
            visible.append(clip);
    }
    std::stable_sort(visible.begin(), visible.end(), [](const auto &a, const auto &b) {
        return a["startMs"].toInteger() < b["startMs"].toInteger();
    });
    QList<Cut> list;
    for (qsizetype i = 1; i < visible.size(); ++i) {
        const auto &left = visible[i - 1], &right = visible[i];
        Cut cut{left["id"].toString(), right["id"].toString(), right["startMs"].toInteger(),
                left["durationMs"].toInteger(), right["durationMs"].toInteger()};
        if (left["startMs"].toInteger() + cut.leftLength != cut.at || cut.leftId.isEmpty() || cut.rightId.isEmpty() ||
            qMin(cut.leftLength, cut.rightLength) < minimum(document)) continue;
        const auto saved = right["transition"].toObject();
        const auto preset = find(saved["id"].toString());
        if (preset && saved["fromClipId"] == cut.leftId) {
            const auto duration = qMin(maxDuration(cut, preset->kind), saved["durationMs"].toInteger());
            if (duration >= minimum(document)) {
                cut.kind = preset->kind;
                cut.presetId=preset->id;
                cut.tint=saved["tint"].toString();
                cut.duration = duration;
                if (preset->kind == Kind::CameraMove) cut.camera = customMotion(saved["motion"].toObject());
            }
        }
        list.append(cut);
    }
    return list;
}

QJsonArray cutRows(const QJsonObject &doc) {
    QJsonArray result;
    for (const auto &cut : cuts(doc)) {
        const auto preset = find(cut.presetId);
        QJsonObject row{{"atMs", cut.at}, {"leftClipId", cut.leftId}, {"rightClipId", cut.rightId},
                                  {"transitionId", preset ? preset->id : QString()},
                                  {"name", preset ? preset->name : QString()}, {"durationMs", cut.duration},
                                  {"minDurationMs", minimum(doc)}, {"maxDurationMs", maxDuration(cut, cut.kind)}};
        if (cut.kind == Kind::CameraMove)
            row["motion"] = QJsonObject{{"zoom", cut.camera.zoom}, {"x", cut.camera.x}, {"y", cut.camera.y}};
        result.append(row);
    }
    return result;
}

QString editSelection(QJsonObject &document, const QJsonObject &args) {
    const auto ids = args["rightClipIds"].toArray();
    require(!ids.isEmpty(), "请选择相邻镜头的切点");
    const auto rows = cutRows(document);
    auto updated = document;
    for (const auto &id : ids) {
        auto found = std::find_if(rows.begin(), rows.end(), [&](const QJsonValue &row) {
            return row.toObject()["rightClipId"] == id;
        });
        require(found != rows.end(), "切点已改变，请重新选择镜头");
        const auto cut = (*found).toObject();
        QJsonObject edit{{"rightClipId",id},{"transitionId",args.value("transitionId").toString(cut["transitionId"].toString())}};
        if (args.contains("durationMs"))
            edit["durationMs"] = args["durationMs"];
        else if (!args.contains("transitionId") && cut["durationMs"].toInt() > 0)
            edit["durationMs"] = cut["durationMs"];
        if (args.contains("motion")) {
            auto motion = cut["motion"].toObject();
            const auto fields = args["motion"].toObject();
            for (auto field = fields.begin(); field != fields.end(); ++field)
                motion[field.key()] = field.value();
            edit["motion"] = motion;
        }
        apply(updated, edit);
    }
    document = updated;
    return ids.size() == 1 ? QStringLiteral("调整转场") : QStringLiteral("批量调整转场");
}

QString apply(QJsonObject &doc, const QJsonObject &args) {
    const auto id = args["transitionId"].toString();
    const auto preset = find(id);
    require(preset || id == "none", "找不到指定转场");
    auto clips = doc["clips"].toArray();
    const auto list = cuts(doc);
    const auto rightId = args["rightClipId"].toString();
    const auto at = args["atMs"].toInteger(-1);
    const auto tolerance = (1000 / qBound(1, doc["fps"].toInt(30), 120) + 1) / 2;
    const Cut *chosen = nullptr;
    for (const auto &cut : list) {
        if (!rightId.isEmpty() ? cut.rightId != rightId : at < 0 || qAbs(cut.at - at) > tolerance) continue;
        if (!chosen || qAbs(cut.at - at) < qAbs(chosen->at - at)) chosen = &cut;
    }
    require(chosen, "转场需要两个相邻、启用的主轨画面");
    const auto index = indexOfId(clips, chosen->rightId);
    auto clip = clips.at(index).toObject();
    if (!preset) {
        clip.remove("transition");
    } else {
        const auto limit = maxDuration(*chosen, preset->kind);
        require(limit >= minimum(doc), "镜头太短，无法添加此转场");
        const auto requested = args.contains("durationMs") ? args["durationMs"].toInteger(-1) : preset->duration;
        require(requested > 0 && requested <= 1500, "转场时长无效");
        QJsonObject transition{{"id", preset->id}, {"fromClipId", chosen->leftId},
                               {"durationMs", std::clamp(requested, minimum(doc), limit)}};
        if (preset->kind==Kind::Graphic && preset->id.startsWith("mask-")) {
            const auto tint=args.value("tint").toString(clip.value("transition").toObject()["tint"].toString());
            if(tint.contains(QRegularExpression("^#[0-9a-fA-F]{6}$")))transition["tint"]=tint;
        }
        if (preset->kind == Kind::CameraMove) {
            const auto settings = args.contains("motion") ? args["motion"] :
                clip.value("transition").toObject().value("motion");
            require(settings.isUndefined() || settings.isObject(), "自定义运镜参数无效");
            const auto values = settings.toObject();
            for (const auto *key : {"zoom", "x", "y"})
                require(!values.contains(key) || values[key].isDouble(), "自定义运镜需要数值参数");
            const auto move = customMotion(values);
            transition["motion"] = QJsonObject{{"zoom", move.zoom}, {"x", move.x}, {"y", move.y}};
        } else {
            require(!args.contains("motion"), "运动参数适用于自定义运镜");
        }
        clip["transition"] = transition;
    }
    clips[index] = clip;
    doc["clips"] = clips;
    return preset ? QStringLiteral("添加转场 · ") + preset->name : QStringLiteral("移除转场");
}

QString preferred(const QString &intent) {
    for (const auto &item : presets())
        if (intent.contains(item.name)) return item.id;
    if (containsAny(intent, {"溶解", "交叉淡化", "交叉淡入", "dissolve"})) return "dissolve";
    if (containsAny(intent, {"左甩", "往左甩", "向左推", "左滑"})) return "whip-left";
    if (containsAny(intent, {"右甩", "往右甩", "向右推", "右滑"})) return "whip-right";
    if (containsAny(intent, {"闪白", "闪光"})) return "white-flash";
    if (containsAny(intent, {"设计转场", "自定义转场", "原创转场"})) return "camera-move";
    if (containsAny(intent, {"快节奏", "运动", "卡点", "vlog", "滑雪"})) return "zoom-in";
    return "dissolve";
}

QJsonArray renderClips(const QJsonObject &document, const QList<Cut> &list) {
    auto rendered = document["clips"].toArray();
    QHash<QString, QJsonObject> assets;
    for (const auto &entry : document["assets"].toArray()) {
        const auto asset = entry.toObject();
        assets.insert(asset["id"].toString(), asset);
    }
    for (const auto &cut : list) {
        if(cut.kind==Kind::Graphic) {
            // Generated layers live only in the render graph, below manual annotations.
            rendered.prepend(QJsonObject{{"track","sticker"},{"id","__cut/"+cut.rightId},
                {"stickerId","__cut"},{"mask",cut.presetId},{"tint",cut.tint},{"videoLaneOrder",-1},
                {"startMs",cut.at-cut.before()},{"durationMs",cut.duration}});
        }
        if (cut.kind != Kind::Dissolve) continue;
        auto outgoing = rendered.at(indexOfId(rendered, cut.leftId)).toObject();
        const auto asset = assets.value(outgoing["assetId"].toString());
        const auto span = outgoing["sourceDurationMs"].toInteger(
            qRound64(cut.leftLength * outgoing["speed"].toDouble(1)));
        // Hold a genuine outgoing frame from its retained source interval over the incoming shot.
        const auto frameLength = qMax<qint64>(1, qRound64(1000 / qMax(1.0, asset["fps"].toDouble(30))));
        const auto hold = qMin(span, frameLength * 2);
        if (hold <= 0 && asset["kind"] != "image") continue;
        outgoing["id"] = "__transition/" + cut.rightId;
        outgoing["startMs"] = cut.at;
        outgoing["inMs"] = outgoing["inMs"].toInteger() + qMax<qint64>(0, span - hold);
        outgoing["durationMs"] = cut.duration;
        outgoing["sourceDurationMs"] = hold;
        outgoing["audioDetached"] = true;
        outgoing["fadeInMs"] = 0;
        outgoing["fadeOutMs"] = cut.duration;
        outgoing["transitionHold"] = true;
        outgoing.remove("transition");
        rendered.append(outgoing);
    }
    return rendered;
}

Motion motion(const Cut &cut, bool outgoing) {
    switch (cut.kind) {
    case Kind::Glide: {
        static constexpr int dx[]={-1,1,-1,1,-1,1,0,0,0},dy[]={-1,-1,1,1,0,0,-1,1,0};
        const auto i=qBound(0,cut.presetId.mid(6).toInt(),17);
        const double z=i<9?(outgoing?.17:.08):(outgoing?.18:.48);
        const double shift=(outgoing?1:-1)*z*.45;
        return {z,shift*dx[i%9],shift*dy[i%9]};
    }
    case Kind::ZoomIn: return {outgoing ? .28 : .12, 0, 0};
    case Kind::ZoomOut: return {outgoing ? .12 : .30, 0, 0};
    case Kind::WhipLeft: return {.28, outgoing ? -.13 : .13, 0};
    case Kind::WhipRight: return {.28, outgoing ? .13 : -.13, 0};
    case Kind::WhipUp: return {.28, 0, outgoing ? -.13 : .13};
    case Kind::WhipDown: return {.28, 0, outgoing ? .13 : -.13};
    case Kind::CameraMove: return {cut.camera.zoom, outgoing ? cut.camera.x : -cut.camera.x,
                                  outgoing ? cut.camera.y : -cut.camera.y};
    default: return {};
    }
}

Frame frame(const Cut &cut, double at) {
    const auto left = at < cut.at;
    const auto length = left ? cut.before() : cut.after();
    if (length <= 0) return {};
    const auto amount = std::clamp(1 - std::abs(at - cut.at) / length, 0., 1.);
    if (cut.kind == Kind::WhiteFlash || cut.kind == Kind::BlackDip)
        return {1, 0, 0, amount, cut.kind == Kind::WhiteFlash};
    const auto ease = amount * amount * (3 - 2 * amount);
    const auto move = motion(cut, left);
    return {1 + move.zoom * ease, move.x * ease, move.y * ease};
}
} // namespace Transition
