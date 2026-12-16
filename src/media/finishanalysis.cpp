#include "finishanalysis.h"
#include "audiotiming.h"
#include "common.h"
#include "core/edits.h"
#include "core/transitions.h"
#include "mediaengine.h"
#include <QBuffer>
#include <QElapsedTimer>
#include <QImage>
#include <QPainter>
#include <QProcess>
#include <QSet>
#include <algorithm>
#include <array>
#include <cmath>
#include <map>

#ifdef Q_OS_MACOS
#include <crt_externs.h>
#include <fcntl.h>
#include <spawn.h>
#include <signal.h>
#include <poll.h>
#include <sys/wait.h>
#include <unistd.h>
QList<QRectF> finishFaceRects(const QImage &frame);
#endif

namespace {
using FinishAnalysis::Cancelled;
QString seconds(qint64 ms) {
    return QString::number(ms / 1000., 'f', 3);
}
QJsonObject errorResult(const QString &code, const QString &message) {
    return {{"status", "failed"}, {"reason", code}, {"message", message}};
}

// Consume logs while FFmpeg is running. Never expose the source path or raw stream metadata in diagnostics.
QString ffmpeg(const QString &program, const QStringList &args, int timeout, const Cancelled &cancelled,
               QByteArray *image, const std::function<void(const QByteArray &)> &line = {}) {
#ifdef Q_OS_MACOS
    // FFmpeg can finish before Qt receives SIGCHLD. Reap this specific
    // decoder even if another framework installed a signal handler.
    int fd[2];
    if(pipe(fd)!=0)return "tool_start_failed";
    fcntl(fd[0],F_SETFD,FD_CLOEXEC);fcntl(fd[1],F_SETFD,FD_CLOEXEC);
    fcntl(fd[0],F_SETFL,O_NONBLOCK);
    posix_spawn_file_actions_t actions;
    posix_spawn_file_actions_init(&actions);
    posix_spawn_file_actions_addopen(&actions,STDIN_FILENO,"/dev/null",O_RDONLY,0);
    posix_spawn_file_actions_addopen(&actions,image?STDERR_FILENO:STDOUT_FILENO,"/dev/null",O_WRONLY,0);
    posix_spawn_file_actions_adddup2(&actions,fd[1],image?STDOUT_FILENO:STDERR_FILENO);
    QList<QByteArray> bytes{QFile::encodeName(program)};
    for(const auto &arg:args)bytes.append(arg.toUtf8());
    QList<char*> argv;for(auto &b:bytes)argv.append(b.data());argv.append(nullptr);
    pid_t child=0;
    const int error=posix_spawn(&child,argv[0],&actions,nullptr,argv.data(),*_NSGetEnviron());
    posix_spawn_file_actions_destroy(&actions);close(fd[1]);
    if(error){close(fd[0]);return "tool_start_failed";}
    QElapsedTimer timer;timer.start();
    int status=0;QByteArray pending;
    auto readData=[&]{
        char chunk[16384];
        for(;;){
            auto n=read(fd[0],chunk,sizeof(chunk));
            if(n<0&&errno==EINTR)continue;
            if(n<=0)break;
            if(image){if(image->size()+n<=1024*1024)image->append(chunk,n);continue;}
            if(!line)continue;
            pending.append(chunk,n);
            qsizetype end;
            while((end=pending.indexOf('\n'))>=0){
                if(end<4096)line(pending.left(end).trimmed());
                pending.remove(0,end+1);
            }
            if(pending.size()>8192)pending.clear();
        }
    };
    for(;;){
        readData();
        auto result=waitpid(child,&status,WNOHANG);
        if(result==child)break;
        if(result<0&&errno!=EINTR){close(fd[0]);return "decode_failed";}
        if(cancelled()||timer.elapsed()>timeout){
            kill(child,SIGKILL);
            while(waitpid(child,&status,0)<0&&errno==EINTR){}
            close(fd[0]);return cancelled()?"cancelled":"timeout";
        }
        pollfd poller{fd[0],POLLIN,0};poll(&poller,1,40);
    }
    readData();close(fd[0]);
    if(line&&!pending.isEmpty())line(pending.trimmed());
    return WIFEXITED(status)&&!WEXITSTATUS(status)?QString():QStringLiteral("decode_failed");
#else
    QProcess p;
    p.start(program, args);
    if (!p.waitForStarted(3000)) return "tool_start_failed";
    QElapsedTimer timer;
    timer.start();
    QByteArray pending;
    auto drain = [&] {
        const auto bytes = p.readAllStandardOutput();
        if (image && image->size() + bytes.size() <= 1024 * 1024) image->append(bytes);
        const auto messages = p.readAllStandardError();
        if (!line) return;
        pending += messages;
        qsizetype end;
        while ((end = pending.indexOf('\n')) >= 0) {
            if (end < 4096) line(pending.left(end).trimmed());
            pending.remove(0, end + 1);
        }
        if (pending.size() > 8192) pending.clear();
    };
    while (p.state() != QProcess::NotRunning) {
        p.waitForFinished(100);
        drain();
        if (cancelled() || timer.elapsed() >= timeout) {
            p.kill();
            p.waitForFinished(2000);
            return cancelled() ? "cancelled" : "timeout";
        }
    }
    drain();
    if (line && !pending.isEmpty()) line(pending.trimmed());
    return p.exitStatus() == QProcess::NormalExit && !p.exitCode() ? QString{} : QStringLiteral("decode_failed");
#endif
}

QSize canvas(const QJsonObject &doc) {
    int w = doc["width"].toInt(1920), h = doc["height"].toInt(1080);
    if (w > 0 && h > 0 && w * 16 == h * 9) return {w, h};
    int unit = qBound(1, qRound(qMax(w, h) / 32.), 256);
    return {unit * 18, unit * 32};
}

bool activeMain(const QJsonObject &clip) {
    return clip["track"] == "video" && clip["videoLane"].toString().isEmpty() && !clip["disabled"].toBool() &&
           clip["opacity"].toDouble(1) > 0 && clip["durationMs"].toInteger() > 0;
}

bool framed(const QJsonObject &clip) {
    for (auto key : {"scaleX", "scaleY", "positionX", "positionY", "rotation", "flipX"})
        if (clip.contains(key)) return true;
    return false;
}

struct Subject {
    QRectF bounds;
    QString method;
};

Subject movement(const QList<QImage> &frames) {
    if (frames.size() < 2) return {};
    constexpr int w = 96, h = 54;
    std::array<double, w> columns{};
    std::array<double, h> rows{};
    double mass = 0;
    QImage previous;
    for (const auto &frame : frames) {
        auto gray = frame.scaled(w, h, Qt::IgnoreAspectRatio, Qt::SmoothTransformation)
                        .convertToFormat(QImage::Format_Grayscale8);
        if (!previous.isNull()) {
            for (int y = 1; y < h - 1; ++y) {
                auto old = previous.constScanLine(y), next = gray.constScanLine(y);
                for (int x = 1; x < w - 1; ++x) {
                    const auto diff = std::abs(int(old[x]) - int(next[x]));
                    if (diff < 20) continue;
                    const double weight = qMin(diff - 19, 100);
                    columns[x] += weight;
                    rows[y] += weight;
                    mass += weight;
                }
            }
        }
        previous = std::move(gray);
    }
    if (mass < 2200. * (frames.size() - 1)) return {};
    auto quantile = [mass](const auto &weights, double fraction) {
        double sum = 0;
        for (size_t i = 0; i < weights.size(); ++i) {
            sum += weights[i];
            if (sum >= mass * fraction) return (i + .5) / weights.size();
        }
        return 1.;
    };
    return {QRectF(QPointF(quantile(columns, .035), quantile(rows, .035)),
                   QPointF(quantile(columns, .965), quantile(rows, .965))),
            "motion"};
}

Subject subject(const QList<QImage> &frames) {
#ifdef Q_OS_MACOS
    QRectF group;
    int votes = 0;
    bool sawGroup = false;
    for (const auto &frame : frames) {
        auto faces = finishFaceRects(frame);
        if (!faces.isEmpty()) ++votes;
        if (faces.size() > 1) sawGroup = true;
        for (const auto &r : faces) group = group.united(r);
    }
    if (sawGroup || (votes && votes * 2 >= frames.size())) {
        // Keep another moving subject when a face and a separate action share the shot.
        const auto motion = movement(frames);
        if (!motion.method.isEmpty() && !group.adjusted(-.12, -.12, .12, .12).intersects(motion.bounds))
            group = group.united(motion.bounds);
        return {group, "face"};
    }
#endif
    return movement(frames);
}

QString thumbnail(const QImage &frame, const QSize &target, const QJsonObject &transform) {
    if (frame.isNull()) return {};
    const QSize thumb(90, 160);
    QImage preview(thumb, QImage::Format_RGB32);
    preview.fill(Qt::black);
    QPainter painter(&preview);
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    const double fit = qMin(90. / frame.width(), 160. / frame.height());
    QSizeF picture(frame.width() * fit * transform["scaleX"].toDouble(1),
                   frame.height() * fit * transform["scaleY"].toDouble(1));
    const auto center = QPointF(45 + transform["positionX"].toDouble() * 90 / target.width(),
                                80 + transform["positionY"].toDouble() * 160 / target.height());
    painter.drawImage(QRectF(center - QPointF(picture.width() / 2, picture.height() / 2), picture), frame);
    painter.end();
    QByteArray data;
    QBuffer buffer(&data);
    buffer.open(QIODevice::WriteOnly);
    preview.save(&buffer, "JPEG", 75);
    return "data:image/jpeg;base64," + QString::fromLatin1(data.toBase64());
}

struct ScanLog {
    qint64 duration = 0, freeze = -1, silent = -1;
    QJsonArray stills, findings;
    bool summary = false, truncated = false;
    QString loudness, peak;
    void add(const QString &kind, qint64 a, qint64 b, const QString &label, bool expected = false) {
        a = qBound<qint64>(0, a, duration);
        b = qBound<qint64>(0, b, duration);
        if (b <= a) return;
        if (findings.size() >= 2000) {
            truncated = true;
            return;
        }
        findings.append(
            QJsonObject{{"kind", kind}, {"startMs", a}, {"endMs", b}, {"label", label}, {"expected", expected}});
    }
    void endFreeze(qint64 end) {
        if (freeze < 0) return;
        const bool known = std::any_of(stills.begin(), stills.end(), [&](const QJsonValue &v) {
            const auto seg = v.toObject();
            return freeze >= seg["startMs"].toInteger() - 45 && end <= seg["endMs"].toInteger() + 45;
        });
        add("freeze", freeze, end,
            known ? QStringLiteral("图片镜头 · 正常静帧") : QStringLiteral("画面静止 · 复看是否卡帧"), known);
        freeze = -1;
    }
    void read(const QByteArray &line) {
        const auto text = QString::fromLatin1(line);
        // Only parse messages emitted by the selected filters.
        static const QRegularExpression black(R"(\] black_start:([\d.eE+-]+) black_end:([\d.eE+-]+))");
        static const QRegularExpression values(
            R"((freeze_start|freeze_end|silence_start|silence_end):\s*([\d.eE+-]+))");
        static const QRegularExpression metric(R"(^(I|Peak):\s+(-?(?:[\d.]+|inf))\s+(?:LUFS|dBFS)$)");
        auto ms = [](const QString &s) { return qRound64(s.toDouble() * 1000); };
        if (line.startsWith("[Parsed_blackdetect_")) {
            const auto m = black.match(text);
            if (m.hasMatch())
                add("black", ms(m.captured(1)), ms(m.captured(2)), QStringLiteral("近黑画面 · 复看片头、转场或缺帧"));
        } else if (line.startsWith("[Parsed_freezedetect_") || line.startsWith("[silencedetect @") ||
                   line.startsWith("[Parsed_silencedetect_")) {
            const auto m = values.match(text);
            if (!m.hasMatch()) return;
            const auto key = m.captured(1);
            const auto at = ms(m.captured(2));
            if (key == "freeze_start") freeze = at;
            else if (key == "freeze_end") endFreeze(at);
            else if (key == "silence_start") silent = at;
            else if (silent >= 0) {
                add("silence", silent, at, QStringLiteral("安静超过 2 秒 · 复看声音"));
                silent = -1;
            }
        } else if (line.startsWith("[Parsed_ebur128_") && line.endsWith("Summary:")) summary = true;
        else if (summary) {
            auto m = metric.match(text);
            if (m.hasMatch()) {
                if (m.captured(1) == "I") loudness = m.captured(2);
                else peak = m.captured(2);
            }
        }
    }
};
} // namespace

QJsonObject FinishAnalysis::portrait(const QJsonObject &doc, const Cancelled &cancelled) {
    const QString program = AudioTiming::executable("ffmpeg");
    if (program.isEmpty()) return errorResult("tool_missing", "找不到本地 FFmpeg，请检查安装包后重试。");
    const auto target = canvas(doc);
    QHash<QString, QJsonObject> assets;
    for (auto v : doc["assets"].toArray()) assets.insert(v.toObject()["id"].toString(), v.toObject());
    QList<QJsonObject> proposals;
    int protectedCount = 0, unavailable = 0, cropped = 0, fitCount = 0;
    QElapsedTimer clock;
    clock.start();
    for (auto v : doc["clips"].toArray()) {
        if (cancelled()) return errorResult("cancelled", "分析已取消。");
        if (clock.elapsed() >= 300000) return errorResult("timeout", "构图分析超过五分钟，请缩短草稿后重试。");
        const auto clip = v.toObject();
        if (!activeMain(clip)) continue;
        const auto asset = assets.value(clip["assetId"].toString());
        const auto path = asset["path"].toString();
        QJsonObject row{{"clipId", clip["id"]},
                        {"name", asset["name"].toString(QFileInfo(path).fileName())},
                        {"startMs", clip["startMs"]},
                        {"durationMs", clip["durationMs"]}};
        const auto info = QFileInfo(path);
        if (framed(clip)) {
            row["message"] = "保留已调的位置、旋转和比例";
            row["method"] = "protected";
            ++protectedCount;
        } else if (!info.isFile() || (asset["kind"] != "image" && asset["kind"] != "video")) {
            row["message"] = "无法读取原片，保留当前构图";
            row["method"] = "unavailable";
            ++unavailable;
        } else {
            bool image = asset["kind"] == "image";
            const qint64 in = clip["inMs"].toInteger();
            const qint64 span = clip["sourceDurationMs"].toInteger(
                qRound64(clip["durationMs"].toInteger() * clip["speed"].toDouble(1)));
            const qint64 available = asset["durationMs"].toInteger();
            QList<QImage> frames;
            qint64 last = -1;
            const bool valid = image || (in >= 0 && available > in && span > 0 && span <= available - in);
            if (valid) {
                for (int percent : {12, 36, 60, 84}) {
                    qint64 at = image ? 0 : in + (span - 1) * percent / 100;
                    if (at == last) continue;
                    last = at;
                    QStringList args{"-nostdin", "-v", "error", "-protocol_whitelist", "file,pipe"};
                    if (!image) args << "-ss" << seconds(at);
                    args << "-i" << "file:" + info.absoluteFilePath();
                    if (!image) args << "-t" << seconds(in + span - at);
                    args << "-map" << "0:v:0" << "-an" << "-frames:v" << "1" << "-vf"
                         << "scale=288:288:force_original_aspect_ratio=decrease" << "-threads" << "1"
                         << "-c:v" << "bmp" << "-pix_fmt" << "bgr24" << "-f" << "image2pipe" << "pipe:1";
                    QByteArray bytes;
                    auto err = ffmpeg(program, args, 10000, cancelled, &bytes);
                    if (err == "cancelled") return errorResult(err, "分析已取消。");
                    if (!err.isEmpty()) break;
                    auto frame = QImage::fromData(bytes, "BMP");
                    if (!frame.isNull()) frames.append(frame);
                    if (image) break;
                }
            }
            if (frames.isEmpty()) {
                row["method"] = "unavailable";
                row["message"] = valid ? "镜头取帧失败，保留当前构图" : "原片时间区间无效，保留当前构图";
                ++unavailable;
            } else {
                const QSize source(asset["width"].toInt(), asset["height"].toInt());
                const auto sample = frames.at(frames.size() / 2);
                double aspect = source.isEmpty() ? double(sample.width()) / sample.height()
                                                 : double(source.width()) / source.height();
                const double targetAspect = double(target.width()) / target.height();
                const double cropW = qMin(1., targetAspect / aspect), cropH = qMin(1., aspect / targetAspect);
                auto detected = subject(frames);
                const auto rect = detected.bounds;
                const double scale = 1 / qMin(cropW, cropH);
                QJsonObject transform;
                if (scale <= 1.015) {
                    row["method"] = "native";
                    row["message"] = "原片已匹配竖屏比例";
                } else if (detected.method.isEmpty() || scale > 10 || rect.width() > cropW * .95 ||
                           rect.height() > cropH * .95) {
                    row["method"] = "fit";
                    ++fitCount;
                    row["message"] = detected.method.isEmpty() ? "主体位置不明确，保留完整画面"
                                                               : "主体分散或移动范围较大，保留完整画面";
                } else {
                    const auto x = qBound(cropW / 2, rect.center().x(), 1 - cropW / 2);
                    const auto y = qBound(cropH / 2, rect.center().y(), 1 - cropH / 2);
                    transform = {{"clipId", clip["id"]},
                                 {"scaleX", scale},
                                 {"scaleY", scale},
                                 {"positionX", (.5 - x) * target.width() / cropW},
                                 {"positionY", (.5 - y) * target.height() / cropH}};
                    row["method"] = detected.method;
                    row["message"] = detected.method == "face" ? "按镜头内人脸位置裁切" : "按运动区域裁切";
                    row["transform"] = transform;
                    row["fileSize"] = info.size();
                    row["fileTime"] = info.lastModified().toMSecsSinceEpoch();
                    ++cropped;
                }
                row["thumbnail"] = thumbnail(sample, target, transform);
            }
        }
        proposals.append(row);
    }
    if (proposals.isEmpty()) return errorResult("no_picture", "时间线上没有启用的主轨画面。");
    if (unavailable == proposals.size())
        return errorResult("source_unavailable", "所有镜头的原片均不可读，请检查素材位置和源区间。");
    std::stable_sort(proposals.begin(), proposals.end(), [](const QJsonObject &a, const QJsonObject &b) {
        return a["startMs"].toInteger() < b["startMs"].toInteger();
    });
    QJsonArray rows;
    for (const auto &row : proposals) rows.append(row);
    return {{"status", "ready"},
            {"projectId", doc["id"]},
            {"revision", doc["revision"]},
            {"width", target.width()},
            {"height", target.height()},
            {"rows", rows},
            {"cropped", cropped},
            {"fit", fitCount},
            {"unavailable", unavailable},
            {"protected", protectedCount},
            {"changeCanvas", target.width() != doc["width"].toInt() || target.height() != doc["height"].toInt()}};
}

QString FinishAnalysis::applyPortrait(QJsonObject &doc, const QJsonObject &args) {
    require(args["projectId"] == doc["id"] && args["revision"].isDouble() && args["revision"] == doc["revision"],
            "草稿已变化，请重新分析竖屏构图");
    auto updated = doc;
    auto target = canvas(doc);
    require(args["width"].toInt() == target.width() && args["height"].toInt() == target.height(), "竖屏尺寸已变化");
    if (doc["width"].toInt() != target.width() || doc["height"].toInt() != target.height())
        Edit::apply(updated, "resize", {{"width", target.width()}, {"height", target.height()}});
    const auto clips = doc["clips"].toArray(), assets = doc["assets"].toArray();
    QSet<QString> seen;
    for (auto value : args["rows"].toArray()) {
        const auto row = value.toObject();
        const auto transform = row["transform"].toObject();
        if (transform.isEmpty()) continue;
        const auto id = transform["clipId"].toString();
        const int index = indexOfId(clips, id);
        require(!id.isEmpty() && index >= 0 && !seen.contains(id), "选择的镜头已变化");
        seen.insert(id);
        const auto clip = clips.at(index).toObject();
        require(activeMain(clip) && !framed(clip), "镜头已有构图调整，请重新分析");
        const auto mediaIndex = indexOfId(assets, clip["assetId"].toString());
        require(mediaIndex >= 0, "找不到镜头素材");
        QFileInfo media(assets.at(mediaIndex).toObject()["path"].toString());
        require(media.isFile() && row["fileSize"].toInteger(-1) == media.size() &&
                    row["fileTime"].toInteger(-1) == media.lastModified().toMSecsSinceEpoch(),
                "分析后原片已变化，请重新分析");
        Edit::apply(updated, "setTransform",
                    {{"clipId", id},
                     {"scaleX", transform["scaleX"]},
                     {"scaleY", transform["scaleY"]},
                     {"positionX", transform["positionX"]},
                     {"positionY", transform["positionY"]}});
    }
    doc = updated;
    return QStringLiteral("按镜头设置竖屏构图");
}

QJsonArray FinishAnalysis::stillRanges(const QJsonObject &doc) {
    const auto range = doc["exportRange"].toObject();
    const auto clips = doc["clips"].toArray();
    const auto from = range["inMs"].toInteger(), to = range["outMs"].toInteger(endOf(clips));
    QSet<QString> images;
    for (auto v : doc["assets"].toArray())
        if (v.toObject()["kind"] == "image") images.insert(v.toObject()["id"].toString());
    struct Delta {
        int image = 0, moving = 0;
    };
    std::map<qint64, Delta> events;
    auto markMoving = [&](qint64 a, qint64 b) {
        a = qMax(a, from);
        b = qMin(b, to);
        if (a >= b) return;
        ++events[a].moving;
        --events[b].moving;
    };
    for (auto v : clips) {
        const auto c = v.toObject();
        const auto track = c["track"].toString();
        if (c["disabled"].toBool() || c["opacity"].toDouble(1) <= 0 ||
            (track != "video" && track != "sticker" && track != "subtitle")) continue;
        const auto at = c["startMs"].toInteger();
        const auto end = at + c["durationMs"].toInteger();
        const auto start = qMax(from, at), stop = qMin(to, end);
        if (start >= stop) continue;
        if (track == "subtitle") {
            // A freeze across a caption appearance or disappearance needs a second look.
            events.try_emplace(start);
            events.try_emplace(stop);
        } else if (track == "video" && images.contains(c["assetId"].toString())) {
            ++events[start].image;
            --events[stop].image;
            markMoving(at, at + c["fadeInMs"].toInteger());
            markMoving(end - c["fadeOutMs"].toInteger(), end);
        } else {
            markMoving(start, stop);
        }
    }
    for (const auto &cut : Transition::cuts(doc))
        if (cut.kind != Transition::Kind::None) markMoving(cut.at - cut.before(), cut.at + cut.after());
    QJsonArray intervals;
    int imageCount = 0, movingCount = 0;
    auto previous = from;
    for (const auto &[at, delta] : events) {
        // Adjacent photographs are separate shots. A single frozen frame spanning their cut is unexpected.
        if (imageCount > 0 && movingCount == 0 && at > previous)
            intervals.append(QJsonObject{{"startMs", previous - from}, {"endMs", at - from}});
        imageCount += delta.image;
        movingCount += delta.moving;
        previous = at;
    }
    return intervals;
}

QJsonObject FinishAnalysis::scan(const QString &path, const QJsonArray &stills, const Cancelled &cancelled) {
    const QFileInfo input(path);
    if (!input.isFile()) return errorResult("file_missing", "找不到成品文件，请重新选择。");
    const auto fileSize = input.size();
    const auto modified = input.lastModified();
    auto program = AudioTiming::executable("ffmpeg");
    if (program.isEmpty()) return errorResult("tool_missing", "找不到本地 FFmpeg，请检查安装包后重试。");
    auto asset = MediaEngine::probe(input.absoluteFilePath());
    const qint64 duration = asset["durationMs"].toInteger();
    if (asset["kind"] != "video" || duration <= 0) return errorResult("invalid_video", "文件中没有可读取的视频轨。");
    ScanLog log;
    log.duration = duration;
    log.stills = stills;
    const bool audio = asset["hasAudio"].toBool();
    QStringList args{"-nostdin",
                     "-hide_banner",
                     "-nostats",
                     "-loglevel",
                     "info",
                     "-protocol_whitelist",
                     "file,pipe",
                     "-copyts",
                     "-start_at_zero",
                     "-i",
                     "file:" + input.absoluteFilePath(),
                     "-map",
                     "0:v:0",
                     "-map_metadata",
                     "-1",
                     "-vf",
                     "scale=320:320:force_original_aspect_ratio=decrease,blackdetect=d=0.4:pic_th=0.98:pix_th=0.05,"
                     "freezedetect=n=-48dB:d=1"};
    if (audio)
        args << "-map" << QString("0:a:%1").arg(qMax(0, asset["audioStream"].toInt())) << "-af"
             << "aresample=async=1:first_pts=0,silencedetect=n=-50dB:d=2,ebur128=peak=true:framelog=verbose";
    args << "-f" << "null" << "-";
    const auto err = ffmpeg(program, args, int(qBound<qint64>(90000LL, duration + 60000, 45LL * 60 * 1000)), cancelled,
                            nullptr, [&](const QByteArray &line) { log.read(line); });
    if (!err.isEmpty()) {
        auto message = err == "cancelled" ? "扫描已取消。"
                       : err == "timeout" ? "扫描超时，请检查文件所在磁盘后重试。"
                                          : "FFmpeg 未能完整解码成品，请检查文件后重试。";
        return errorResult(err, message);
    }
    if (fileSize != QFileInfo(path).size() || modified != QFileInfo(path).lastModified())
        return errorResult("file_changed", "扫描期间成品已更改，请重新扫描。");
    log.endFreeze(duration);
    if (log.silent >= 0) log.add("silence", log.silent, duration, "安静超过 2 秒 · 复看声音");
    if (!audio) log.add("no_audio", 0, duration, "没有音轨 · 确认是否为无声成片");
    else if (log.loudness.isEmpty() || log.peak.isEmpty())
        return errorResult("audio_measurement_failed", "无法读取完整的响度结果，请检查成品音轨。");
    if (!log.peak.isEmpty() && log.peak != "-inf" && log.peak.toDouble() >= 0)
        log.add("peak", 0, duration, "整片真峰值达到 0 dBTP · 复听是否失真");
    asset["id"] = "finish-preview";
    asset["path"] = input.absoluteFilePath();
    return {{"status", "ready"},        {"asset", asset},   {"rows", log.findings}, {"durationMs", duration},
            {"loudness", log.loudness}, {"peak", log.peak}, {"hasAudio", audio},    {"truncated", log.truncated}};
}
