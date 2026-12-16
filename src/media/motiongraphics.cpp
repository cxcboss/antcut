#include "motiongraphics.h"
#include "audiotiming.h"
#include "common.h"
#include "mediaengine.h"
#include <QElapsedTimer>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QProcess>
#include <QSize>
#include <QTemporaryDir>
#include <algorithm>
#include <cmath>

namespace MotionGraphics {
namespace {
QString textField(const QJsonValue &input, int max, const char *label, bool required = false) {
    const auto text = input.toString().simplified();
    require((!required || !text.isEmpty()) && text.size() <= max,
            QStringLiteral("%1最多 %2 个字").arg(QString::fromUtf8(label)).arg(max));
    return text;
}
QString enumField(const QJsonObject &spec, const char *key, const QString &fallback, const QStringList &allowed) {
    const auto value = spec[key].toString(fallback);
    require(allowed.contains(value), QStringLiteral("不支持的动效选项 · ") + QString::fromUtf8(key));
    return value;
}
QSize canvas(const QJsonObject &document) {
    QSize scale(qBound(16, document["width"].toInt(1920), 3840),
                qBound(16, document["height"].toInt(1080), 3840));
    if (qMax(scale.width(), scale.height()) > 1920) scale.scale(1920, 1920, Qt::KeepAspectRatio);
    return {scale.width() & ~1, scale.height() & ~1};
}
bool blocksInsertion(const QJsonObject &clip, qint64 at) {
    const auto start = clip["startMs"].toInteger();
    if (at <= start || at >= start + clip["durationMs"].toInteger() || clip["disabled"].toBool()) return false;
    const auto track = clip["track"].toString();
    return track != "audio" || clip["libraryAudioKind"] != "music";
}
QString resource() {
    const auto configured = qEnvironmentVariable("ANT_MOTION_RUNTIME");
    if (!configured.isEmpty() && QFileInfo(configured + "/render.mjs").isFile()) return configured;
    const QDir bin(QCoreApplication::applicationDirPath());
    for (const auto &path : {bin.filePath("../Resources/Motion"), bin.filePath("Motion")})
        if (QFileInfo(path + "/render.mjs").isFile()) return path;
    return {};
}
QString browser(const QString &runtime) {
    const auto configured = qEnvironmentVariable("ANT_MOTION_CHROME");
    if (!configured.isEmpty() && QFileInfo(configured).isExecutable()) return configured;
#ifdef Q_OS_WIN
    return runtime + "/browser/chrome-headless-shell.exe";
#else
    return runtime + "/browser/chrome-headless-shell";
#endif
}
bool hasPictureAt(const QJsonArray &clips, qint64 at, qint64 length) {
    QList<QPair<qint64,qint64>> picture;
    for (const auto &entry : clips) {
        const auto clip = entry.toObject();
        if (clip["track"] != "video" || clip["disabled"].toBool() || clip["opacity"].toDouble(1) <= 0) continue;
        const auto start = clip["startMs"].toInteger();
        picture.append({start,start + clip["durationMs"].toInteger()});
    }
    std::sort(picture.begin(), picture.end());
    auto covered = at;
    for (const auto &range : picture) {
        if (range.first > covered) break;
        covered = qMax(covered, range.second);
        if (covered >= at + length) return true;
    }
    return false;
}
}

QJsonObject design(const QJsonObject &spec) {
    const auto kind = enumField(spec, "kind", "chapter", {"chapter", "quote", "metric", "bars", "table", "steps"});
    const auto mode = enumField(spec, "mode", "overlay", {"overlay", "insert"});
    const auto title = textField(spec["title"], mode == "insert" ? 38 : 30, "标题", true);
    const auto subtitle = textField(spec["subtitle"], mode == "insert" ? 66 : 50, "副标题");
    auto result = QJsonObject{{"kind",kind},{"mode",mode},{"title",title},{"subtitle",subtitle},
        {"theme",enumField(spec,"theme","editorial",{"documentary","editorial","technical","playful","cinematic","minimal"})},
        {"placement",enumField(spec,"placement","center",{"left","center","right"})},
        {"animation",enumField(spec,"animation","rise",{"rise","wipe","step"})},
        {"unit",textField(spec["unit"],10,"单位")}};
    if (spec.contains("verticalPlacement"))
        result["verticalPlacement"] = enumField(spec,"verticalPlacement","bottom",{"top","bottom"});
    if (spec.contains("pattern"))
        result["pattern"] = enumField(spec,"pattern","none",{"none","grid","lines","dots"});
    if (spec.contains("fontScale")) {
        const auto scale = spec["fontScale"].toDouble();
        require(scale>=.85 && scale<=1.25, "动效文字缩放需在 85% 到 125% 之间");
        result["fontScale"] = scale;
    }
    const auto isNumber = [](const QJsonValue &value) {
        return value.isDouble() && std::isfinite(value.toDouble()) && qAbs(value.toDouble()) <= 1e9;
    };
    QString unit = result["unit"].toString();
    const auto numeric = [&unit,isNumber](QJsonValue value, QString itemUnit = {}) {
        if (value.isString()) {
            static const QRegularExpression number(QStringLiteral(
                R"(^([+-]?(?:[0-9]{1,3}(?:,[0-9]{3})+|[0-9]+)(?:\.[0-9]+)?)\s*([^0-9<>]{0,10})$)"));
            const auto match = number.match(value.toString().trimmed());
            if (match.hasMatch()) {
                auto digits = match.captured(1);
                value = digits.remove(',').toDouble();
                if (itemUnit.isEmpty()) itemUnit = match.captured(2).trimmed();
            }
        }
        require(isNumber(value), "数字卡和柱形图必须使用明确数值");
        require(unit.isEmpty() || itemUnit.isEmpty() || unit==itemUnit, "同一图表中的数值必须使用统一单位");
        if (unit.isEmpty()) unit = itemUnit;
        return value;
    };
    QJsonArray items;
    if (kind == "bars" || kind == "table" || kind == "steps") {
        const auto entries = spec["items"].toArray();
        require(entries.size() >= 2 && entries.size() <= (mode == "overlay" ? 5 : 6), "图表、表格和步骤需提供两到六项有效内容");
        for (const auto &entry : entries) {
            const auto item = entry.toObject();
            QJsonValue value = item["value"];
            if (kind == "bars")
                value = numeric(value,textField(item["unit"],10,"单位"));
            else if (!isNumber(value) || kind == "steps") {
                value = textField(value, 24, "说明", true);
            }
            items.append(QJsonObject{{"label",textField(item["label"],14,"条目",true)},{"value",value}});
        }
    } else if (kind == "metric") {
        result["value"] = numeric(spec["value"]);
    }
    result["unit"] = unit;
    result["items"] = items;
    return result;
}

QString themeForSkill(const QString &id) {
    if (id == "tutorial" || id == "explainer" || id == "showcase") return "technical";
    if (id == "interview" || id == "vlog") return "documentary";
    if (id == "action") return "playful";
    if (id == "story") return "cinematic";
    return "editorial";
}

qint64 duration(const QJsonObject &command) {
    const qint64 ms = command["durationMs"].toInteger(3200);
    require(ms >= 1100 && ms <= 12000, "动效时长需在 1.1 到 12 秒之间");
    return qRound64(qRound64(ms * fps / 1000.) * 1000. / fps);
}

QJsonArray insertionPoints(const QJsonObject &document) {
    const auto clips = document["clips"].toArray();
    QSet<qint64> candidates{0};
    for (const auto &entry : clips) {
        const auto clip = entry.toObject();
        if (clip["track"] != "video" || !clip["videoLane"].toString().isEmpty() ||
            clip["disabled"].toBool() || clip["opacity"].toDouble(1) <= 0) continue;
        candidates.insert(clip["startMs"].toInteger());
        candidates.insert(endOf(QJsonArray{clip}));
    }
    auto times = candidates.values();
    std::sort(times.begin(),times.end());
    QJsonArray result;
    for (auto at : times) {
        if (std::any_of(clips.begin(),clips.end(),[at](const auto &v){return blocksInsertion(v.toObject(),at);})) continue;
        if (at > 0 && !hasPictureAt(clips,at-1,1)) continue;
        result.append(at);
    }
    return result;
}

QJsonObject plan(const QJsonObject &document, const QJsonObject &command) {
    auto spec = command["motion"].toObject();
    const auto clips = document["clips"].toArray();
    const auto clipId = command["clipId"].toString();
    qint64 length = duration(command), at = command["atMs"].toInteger(-1);
    if (!clipId.isEmpty()) {
        const int index = indexOfId(clips,clipId);
        require(index >= 0, "要修改的动效片段已移除");
        const auto clip = clips.at(index).toObject();
        const auto assets = document["assets"].toArray();
        const int source = indexOfId(assets,clip["assetId"].toString());
        require(source >= 0 && assets.at(source).toObject()["motion"].isObject(), "请选择时间线中的生成动效");
        const auto asset = assets.at(source).toObject();
        auto previous = asset["motion"].toObject();
        if (spec.contains("itemChanges")) {
            auto rows = previous["items"].toArray();
            const auto patches = spec.take("itemChanges").toObject();
            require(!patches.isEmpty() && !spec.contains("items"), "请指定要修改的动效数据行");
            for (auto patch = patches.begin(); patch != patches.end(); ++patch) {
                bool ok = false;
                const int index = patch.key().toInt(&ok);
                require(ok && index >= 0 && index < rows.size(), "找不到动效数据行");
                auto row = rows[index].toObject();
                const auto fields = patch.value().toObject();
                require(!fields.isEmpty(), "缺少动效数据行修改");
                for (auto field = fields.begin(); field != fields.end(); ++field) {
                    require(field.key() == "label" || field.key() == "value", "动效数据行只支持名称和数值");
                    row[field.key()] = field.value();
                }
                rows[index] = row;
            }
            spec["items"] = rows;
        }
        for (auto it=spec.constBegin();it!=spec.constEnd();++it) {
            if (it.key() == "pattern" && it.value().isString() && it.value().toString().isEmpty())
                previous.remove("pattern");
            else
                previous[it.key()]=it.value();
        }
        previous["mode"]=asset["motion"].toObject()["mode"];
        spec=previous;
        at=clip["startMs"].toInteger();
        length=asset["durationMs"].toInteger();
    }
    spec=design(spec);
    require(at >= 0 && at < 43200000, "动效位置无效");
    if (clipId.isEmpty()) {
        if (spec["mode"] == "insert") {
            const auto cuts=insertionPoints(document);
            require(cuts.contains(at), "章节卡需要放在安全切点，旁白或字幕跨切点时请选另一个切点");
        } else {
            require(hasPictureAt(clips,at,length), "叠层动效需要位于已有画面范围内");
        }
    }
    return {{"motion",spec},{"clipId",clipId},{"startMs",at},{"durationMs",length}};
}

QJsonObject placeholder(const QJsonObject &document, const QJsonObject &command, const QString &id) {
    const auto spec=command["motion"].toObject();
    const auto size=canvas(document);
    return {{"id",id},{"kind","video"},{"name",spec["title"]},{"motion",spec},{"path",QDir::temp().filePath(id + ".mov")},
        {"durationMs",command["durationMs"]},{"width",size.width()},{"height",size.height()},{"fps",fps},
        {"hasAudio",false},{"alpha",spec["mode"]=="overlay"}};
}

QJsonObject render(const QJsonObject &document, const QJsonObject &command, const QString &directory,
                   const std::shared_ptr<std::atomic_bool> &cancel) {
    const auto library=resource(), chrome=browser(library);
    const auto node=AudioTiming::executable("node"), ffmpeg=AudioTiming::executable("ffmpeg");
    require(!library.isEmpty() && QFileInfo(library+"/node_modules/@hyperframes/producer/package.json").isFile() &&
        QFileInfo(chrome).isExecutable() && !node.isEmpty() && !ffmpeg.isEmpty(), "当前安装包缺少 HyperFrames 动效运行组件");
    const auto size=canvas(document);
    const auto spec=command["motion"].toObject();
    const int frames=qRound(command["durationMs"].toDouble()*fps/1000.);
    require(frames>=30 && frames<=360, "动效帧数超出范围");
    auto input=QJsonObject{{"spec",spec},{"fps",fps},{"frames",frames},{"width",size.width()},{"height",size.height()}};
    const auto hash=QCryptographicHash::hash("antcut-hyperframes-v3\n"+QJsonDocument(input).toJson(QJsonDocument::Compact),QCryptographicHash::Sha256).toHex();
    QDir location(directory + "/generated/motion");
    require(QDir().mkpath(location.absolutePath()), "无法创建动效缓存");
    const auto path=location.filePath(QString::fromLatin1(hash)+(spec["mode"]=="overlay"?".mov":".mp4"));
    QTemporaryDir work(location.filePath("render-XXXXXX"));
    require(work.isValid(), "无法建立动效工作目录");
    if (!QFileInfo(path).isFile()) {
        QFile request(work.filePath("request.json"));
        input["chrome"]=chrome;
        input["ffmpeg"]=ffmpeg;
        const auto json=QJsonDocument(input).toJson(QJsonDocument::Compact);
        require(request.open(QIODevice::WriteOnly) && request.write(json)==json.size(), "无法保存动效渲染参数");
        request.close();
        const auto staged=work.filePath(QFileInfo(path).fileName());
        QProcess process;
        auto environment=QProcessEnvironment::systemEnvironment();
        environment.remove("NODE_OPTIONS");
        environment.insert("PATH", QFileInfo(ffmpeg).absolutePath() + QDir::listSeparator() + environment.value("PATH"));
        process.setProcessEnvironment(environment);
        process.start(node,{library+"/render.mjs",request.fileName(),staged},QIODevice::ReadOnly);
        require(process.waitForStarted(5000), "无法启动 HyperFrames 动效渲染");
        QElapsedTimer clock;
        clock.start();
        while (!process.waitForFinished(150)) {
            if (cancel->load() || clock.elapsed()>180000) {
                process.terminate();
                if (!process.waitForFinished(2000)) {process.kill();process.waitForFinished(2000);}
                require(false, cancel->load()?"动效渲染已取消":"动效渲染超时");
            }
        }
        const auto detail=QString::fromUtf8(process.readAllStandardError()).trimmed().right(420);
        require(process.exitCode()==0 && process.exitStatus()==QProcess::NormalExit && QFileInfo(staged).size()>500,
            QStringLiteral("动效未能渲染 · ")+detail);
        require(QFile::rename(staged,path) || QFileInfo(path).isFile(), "无法保存渲染后的动效");
    }
    auto asset=MediaEngine::probe(path);
    require(asset["kind"]=="video" && asset["width"].toInt()==size.width() && asset["height"].toInt()==size.height() &&
        qAbs(asset["durationMs"].toInteger()-command["durationMs"].toInteger())<=35, "动效视频的画幅或时长与设计不符");
    asset["durationMs"]=command["durationMs"];
    asset["name"]=spec["title"];
    asset["motion"]=spec;
    asset["alpha"]=spec["mode"]=="overlay";
    return asset;
}
}
