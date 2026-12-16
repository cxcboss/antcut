#include "reference_model_fixture.h"
#include "media/mediaengine.h"
#include "core/edits.h"
#include "studio.h"
#include "sticker_media_fixture.h"

#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QMediaPlayer>
#include <QProcess>
#include <QStandardPaths>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QThread>
#include <QtEndian>
#include <climits>
#include <cmath>
#include <cstdio>
#include <stdexcept>

namespace {
void check(bool pass, const QString &message) {
    if (!pass) throw std::runtime_error(message.toUtf8().toStdString());
}

QByteArray run(const QString &program, const QStringList &args) {
    const auto executable = QStandardPaths::findExecutable(program);
    check(!executable.isEmpty(), "找不到 " + program);
    QProcess process;
    process.start(executable, args);
    check(process.waitForStarted() && process.waitForFinished(45000) &&
              process.exitStatus() == QProcess::NormalExit && process.exitCode() == 0,
          program + " 失败：" + QString::fromUtf8(process.readAllStandardError()));
    return process.readAllStandardOutput();
}

void waitFor(const QString &label, const std::function<bool()> &ready, int timeoutMs = 20000) {
    QElapsedTimer clock;
    clock.start();
    while (!ready() && clock.elapsed() < timeoutMs) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
        QThread::msleep(8);
    }
    check(ready(), "等待超时：" + label);
}

// Decode in presentation order without seeking, frame-rate conversion or a
// near-tail fallback. Check timestamps separately: rawvideo carries no PTS.
constexpr int clockWidth = 160, clockHeight = 96, clockStride = clockWidth * clockHeight * 3;
QByteArray clockFrames(const QString &path, int fps, int count, bool source = false) {
    const auto info = QJsonDocument::fromJson(run("ffprobe", {"-v", "error", "-select_streams", "v:0",
        "-show_frames", "-show_entries", "stream=time_base,width,height:frame=pts", "-of", "json", path})).object();
    const auto streams = info["streams"].toArray(), frames = info["frames"].toArray();
    check(streams.size() == 1 && frames.size() == count, "帧数错误：" + path);
    const auto stream = streams.first().toObject();
    const auto tb = stream["time_base"].toString().split('/');
    check(stream["width"] == clockWidth && stream["height"] == clockHeight &&
          tb.size() == 2 && tb[0].toInt() > 0 && tb[1].toInt() > 0, "输出画幅或时基错误");
    if (source) check(stream["time_base"] == "1/1000", "测试源必须使用毫秒时基");
    for (int n = 0; n < count; ++n) {
        const auto pts = frames.at(n).toObject()["pts"].toInteger(-1);
        const auto correct = source ? pts == (1000 * n + 12) / 24 + (n ? 7 : 0)
                                    : pts * tb[0].toInt() * fps == qint64(n) * tb[1].toInt();
        check(correct, QString("时间戳错误：%1 n=%2 pts=%3").arg(path).arg(n).arg(pts));
    }
    auto rgb = run("ffmpeg", {"-nostdin", "-v", "error", "-xerror", "-i", path, "-map", "0:v:0",
        "-fps_mode", "passthrough", "-pix_fmt", "rgb24", "-f", "rawvideo", "pipe:1"});
    check(rgb.size() == count * clockStride, "逐帧解码长度错误：" + path);
    return rgb;
}

QImage clockFrame(const QByteArray &rgb, int n) {
    return QImage(reinterpret_cast<const uchar *>(rgb.constData() + n * clockStride),
                  clockWidth, clockHeight, clockWidth * 3, QImage::Format_RGB888);
}

void checkClockPicture(const QImage &image, int n, int expected) {
    const auto corner = image.pixelColor(8, 8);
    const auto label = QString("n=%1 预期源帧=%2").arg(n).arg(expected);
    if (expected < 0) {
        check(corner.red() > 200 && corner.blue() < 40 && corner.green() < 40, "底图错误：" + label);
        return;
    }
    check(corner.blue() > 200 && corner.red() < 40 && corner.green() < 40, "插片错误：" + label);
    int actual = 0;
    for (int bit = 0; bit < 7; ++bit) {
        const auto g = image.pixelColor(24 + bit * 16, 8).green();
        check(g < 40 || g > 200, "源帧编码不清：" + label);
        if (g > 200) actual |= 1 << bit;
    }
    check(actual == expected, label + QString(" 实际源帧=%1").arg(actual));
}

void checkClockCaption(const QImage &image, int n) {
    int green = 0, yellow = 0;
    for (int y = clockHeight / 2; y < clockHeight; ++y) {
        for (int x = 0; x < clockWidth; ++x) {
            const auto pixel = image.pixelColor(x, y);
            if (pixel.green() > 200 && pixel.blue() < 60) {
                green += pixel.red() < 60;
                yellow += pixel.red() > 200;
            }
        }
    }
    const bool left = n >= 225 && n < 264, right = n >= 264 && n < 303;
    check((left ? green > 10 : green == 0) && (right ? yellow > 10 : yellow == 0),
          QString("字幕错帧：n=%1 绿=%2 黄=%3").arg(n).arg(green).arg(yellow));
}

void exportClock(const QJsonObject &doc, const QString &path, const QString &expectedError = {}) {
    bool done = false;
    QString output, error;
    MediaEngine media;
    QObject::connect(&media, &MediaEngine::exportFinished, &media, [&](const QString &file, const QString &reason) {
        output = file;
        error = reason;
        done = true;
    });
    media.exportProject(doc, path);
    waitFor("导出帧时钟样本", [&] { return done; });
    check(error == expectedError, "帧时钟导出结果错误：" + error);
    if (expectedError.isEmpty())
        check(output == QFileInfo(path).absoluteFilePath() && QFileInfo(path).isFile(), "导出结果缺失");
    else
        check(output.isEmpty() && !QFileInfo::exists(path), "无效时间范围写入了成片");
}

void verifyClockSelection(const QString &directory, QJsonObject doc) {
    const auto wav = directory + "/clock.wav";
    run("ffmpeg", {"-nostdin", "-v", "error", "-f", "lavfi", "-i",
        "aevalsrc=0.2*sin(2*PI*997*t)+0.2*sin(2*PI*1733*t)+0.15*sin(2*PI*3137*t):s=48000:d=13",
        "-c:a", "pcm_s16le", wav});
    auto assets = doc["assets"].toArray(), clips = doc["clips"].toArray();
    assets.append(QJsonObject{{"id","tone"},{"kind","audio"},{"path",wav},{"hasAudio",true}});
    clips.append(QJsonObject{{"id","sound"},{"track","audio"},{"assetId","tone"},{"durationMs",13000}});
    doc["assets"] = assets;
    doc["clips"] = clips;
    doc["exportRange"] = QJsonObject{{"inMs",9345},{"outMs",12595}};
    const auto path = directory + "/clock-selection.mp4";
    exportClock(doc, path);
    const auto rgb = clockFrames(path, 24, 78);
    for (int n = 0; n < 78; ++n) {
        const auto image = clockFrame(rgb, n);
        checkClockPicture(image, n + 225, n + 36);
        checkClockCaption(image, n + 225);
    }
    // The first video sample is at 9375ms. Moving the audio cut there would
    // lose 1440 requested samples. Check the actual AAC timeline and phase.
    constexpr int first = 9345 * 48, samples = 3250 * 48;
    const auto streams = QJsonDocument::fromJson(run("ffprobe", {"-v","error","-select_streams","a:0",
        "-show_entries","stream=codec_name,time_base,start_pts,duration_ts","-of","json",path}))
                             .object()["streams"].toArray();
    check(streams.size() == 1, "选区音轨缺失");
    const auto audio = streams.first().toObject();
    check(audio["codec_name"] == "aac" && audio["time_base"] == "1/48000" &&
          audio["start_pts"].toInteger(-1) == 0 && audio["duration_ts"].toInteger() == samples,
          "选区音频时间戳错误");
    const auto pcm = [](const QString &file) {
        return run("ffmpeg", {"-nostdin","-v","error","-xerror","-i",file,"-map","0:a:0",
                              "-ac","1","-f","s16le","pipe:1"});
    };
    const auto reference = pcm(wav), decoded = pcm(path);
    check(reference.size() == 13000 * 48 * 2 && decoded.size() >= samples * 2 &&
          decoded.size() < (samples + 1024) * 2, "选区音频长度错误");
    for (const int offset : {2048, samples - 2048 - 4096}) {
        double xy = 0, xx = 0, yy = 0;
        for (int i = offset; i < offset + 4096; ++i) {
            const double x = qFromLittleEndian<qint16>(reference.constData() + 2 * (first + i));
            const double y = qFromLittleEndian<qint16>(decoded.constData() + 2 * i);
            xy += x * y;
            xx += x * x;
            yy += y * y;
        }
        check(xx > 0 && yy > 0 && xy / std::sqrt(xx * yy) > .995, "选区音频起止相位错误");
    }
    doc["exportRange"] = QJsonObject{{"inMs",9376},{"outMs",9377}};
    exportClock(doc, directory + "/clock-empty.mp4", "选区内没有画面采样点");
    qInfo("Verified range n225..302, independent 9345ms/12595ms AAC cut and empty-grid rejection.");
}

void verifyExportFrameClock(const QString &directory) {
    const auto red = directory + "/clock-red.png", blue = directory + "/clock-blue.mkv";
    QImage base(clockWidth, clockHeight, QImage::Format_RGB32);
    base.fill(Qt::red);
    check(base.save(red), "无法生成帧时钟底图");
    // Seven white/blue blocks encode each actual source frame. Keep frame 0
    // at zero so input timestamp normalization cannot erase the +7ms phase.
    QStringList filters;
    for (int bit = 0; bit < 7; ++bit)
        filters << QString("drawbox=x=%1:y=0:w=16:h=16:color=white:t=fill:enable='bitand(n,%2)'")
                       .arg(16 + 16 * bit).arg(1 << bit);
    filters << "settb=expr=1/1000" << "setpts='PTS+7*gt(N,0)'";
    run("ffmpeg", {"-nostdin", "-v", "error", "-f", "lavfi", "-i", "color=blue:s=160x96:r=24:d=5",
        "-vf", filters.join(','), "-fps_mode", "passthrough", "-enc_time_base:v", "1:1000",
        "-c:v", "mpeg4", "-bf", "0", "-q:v", "2", blue});
    const auto source = clockFrames(blue, 24, 120, true);
    for (int n = 0; n < 120; ++n) checkClockPicture(clockFrame(source, n), n, n);
    const QJsonObject a{{"id","a"},{"kind","image"},{"path",red}};
    const QJsonObject b{{"id","b"},{"kind","video"},{"path",blue},{"hasAudio",false}};
    const QJsonObject background{{"id","base"},{"track","video"},{"assetId","a"},{"durationMs",13000}};
    const auto insert = [](const QString &id, int start, int length, int in) {
        return QJsonObject{{"id",id},{"track","video"},{"assetId","b"},{"videoLane","B"},{"videoLaneOrder",1},
                           {"startMs",start},{"durationMs",length},{"inMs",in}};
    };
    const QJsonObject empty{{"id","empty"},{"track","video"},{"assetId","a"},{"videoLane","C"},
                            {"videoLaneOrder",2},{"startMs",9376},{"durationMs",1}};
    const QJsonArray clips{background, insert("left",95,250,500), insert("right",345,250,1000),
                           insert("B",9345,3250,1500), empty};
    QJsonObject doc{{"width",clockWidth},{"height",clockHeight},{"fps",24},
                    {"assets",QJsonArray{a,b}},{"clips",clips}};
    const auto whole = directory + "/clock-full.mp4";
    exportClock(doc, whole);
    const auto frames = clockFrames(whole, 24, 312);
    for (int n = 0; n < 312; ++n) {
        // Independent integer oracle: adjacent [3,9), [9,15); B36..113
        // at [225,303), including n264=B75, n301=B112 and n302=B113.
        const int expected = n >= 3 && n < 9 ? 12 + n - 3 : n >= 9 && n < 15 ? 24 + n - 9 :
                             n >= 225 && n < 303 ? 36 + n - 225 : -1;
        checkClockPicture(clockFrame(frames, n), n, expected);
    }
    // Leave the bare video oracle above independent of the subtitle path.
    auto withCaptions = doc;
    auto layers = clips;
    const auto caption = [](const QString &id, int at, int length, const QString &color) {
        return QJsonObject{{"id",id},{"track","subtitle"},{"text","MM"},{"fontSize",24},{"backplate",false},
                           {"color",color},{"startMs",at},{"durationMs",length}};
    };
    layers.append(caption("tiny",9292,1,"#00ff00")); // No project sample.
    layers.append(caption("green",9345,1655,"#00ff00"));
    layers.append(caption("yellow",11000,1595,"#ffff00"));
    withCaptions["clips"] = layers;
    const auto captioned = directory + "/clock-captioned.mp4";
    exportClock(withCaptions, captioned);
    const auto burned = clockFrames(captioned, 24, 312);
    for (int n = 0; n < 312; ++n) {
        const auto image = clockFrame(burned, n);
        if (n >= 224) checkClockPicture(image, n, n >= 225 && n < 303 ? 36 + n - 225 : -1);
        checkClockCaption(image, n);
    }
    qInfo("Verified caption and picture ownership at 224/225, 263/264 and 301/302/303.");
    verifyClockSelection(directory, withCaptions);
    for (int fps : {30, 60, 120}) {
        // n=111 lies exactly on the millisecond boundary, even if n*(1/fps)
        // is slightly below 3.7, 1.85 or 0.925 in floating point.
        auto clip = background;
        clip["startMs"] = 111000 / fps;
        clip["durationMs"] = 100;
        doc["fps"] = fps;
        doc["clips"] = QJsonArray{clip};
        const auto path = directory + QString("/clock-%1.mp4").arg(fps);
        exportClock(doc, path);
        const auto rgb = clockFrames(path, fps, 111 + fps / 10);
        for (int n = 0; n < 111 + fps / 10; ++n) {
            const auto corner = clockFrame(rgb, n).pixelColor(8, 8);
            check(n < 111 ? corner.red() < 40 : corner.red() > 200,
                  QString("精确入点错误：%1fps n=%2").arg(fps).arg(n));
        }
    }
    // Only stills and the pre-existing transition freeze path intentionally
    // hold a frame. Each 85ms span below owns three project samples, not two.
    auto still = background, single = background, tail = background;
    still["durationMs"] = 85;
    single["id"] = "single";
    single["startMs"] = 375;
    single["durationMs"] = 1;
    tail["id"] = "tail";
    tail["startMs"] = 500;
    tail["durationMs"] = 250;
    auto hold = insert("hold",125,85,500);
    hold["transitionHold"] = true;
    hold["sourceDurationMs"] = 76; // Only B12 and B13 are in the retained interval.
    hold["audioDetached"] = true;
    doc["fps"] = 24;
    doc["clips"] = QJsonArray{still,hold,single,tail};
    const auto holds = directory + "/clock-holds.mp4";
    exportClock(doc, holds);
    const auto held = clockFrames(holds, 24, 18);
    for (int n = 0; n < 18; ++n) {
        const auto image = clockFrame(held, n);
        if (n < 3 || n == 9 || n >= 12) checkClockPicture(image, n, -1);
        else if (n >= 3 && n < 6) checkClockPicture(image, n, n == 3 ? 12 : 13);
        else check(qGray(image.pixel(8, 8)) < 16, QString("定格超界：n=%1").arg(n));
    }
    qInfo("Verified short stills, a one-sample still and the existing transition freeze path.");
    auto invalid = background;
    invalid["startMs"] = qint64(LLONG_MAX);
    doc["clips"] = QJsonArray{invalid};
    exportClock(doc, directory + "/clock-overflow.mp4", "片段时间超出范围");
    qInfo("Verified 312 presentation frames, source IDs, adjacency and exact n=111 at 30/60/120 fps.");
}

void verifyPausedFrameIdentity(const QString &directory) {
    const auto layer = [&](const QString &id, Qt::GlobalColor fill) {
        QImage image(320, 180, QImage::Format_RGB32);
        image.fill(fill);
        const auto path = directory + "/" + id + ".png";
        check(image.save(path), "无法生成暂停预览素材");
        return QJsonObject{{"id", id}, {"kind", "image"}, {"path", path}};
    };
    const auto base = layer("base", Qt::red);
    auto insert = layer("insert", Qt::blue);
    const QJsonObject a{{"id","a"},{"track","video"},{"assetId","base"},{"durationMs",15000}};
    const QJsonObject b{{"id","b"},{"track","video"},{"assetId","insert"},{"videoLane","B"},
                        {"videoLaneOrder",1},{"startMs",9345},{"durationMs",3250}};
    QJsonObject caption{{"id","s"},{"track","subtitle"},{"text","TEST"},{"fontSize",32},
                        {"color","#00ff00"},{"backplate",false},{"startMs",9345},{"durationMs",3250}};
    QJsonObject doc{{"id","paused"},{"width",320},{"height",180},{"fps",25},
                    {"assets",QJsonArray{base,insert}},{"clips",QJsonArray{a,b,caption}}};
    QList<qint64> arrivals;
    MediaEngine media;
    const auto pixels = [&](bool upper, bool text) {
        const auto &frame = media.previewFrame();
        if (frame.size() != QSize(320,180) || frame.pixelColor(8,8) != QColor(upper ? Qt::blue : Qt::red))
            return false;
        for (int y = 0; y < frame.height(); ++y)
            for (int x = 0; x < frame.width(); ++x)
                if (qGreen(frame.pixel(x,y)) > 200) return text;
        return !text;
    };
    // No event turn between the final move and release: do not promote the previous hover.
    media.setTimeline(doc);
    media.seek(14000);
    waitFor("红底停靠", [&] {
        const auto value = media.property("pausedFramePositionMs");
        return (!value.isValid() || value.toLongLong() == 14000) && pixels(false,false);
    });
    media.beginScrub();
    media.scrubTo(10640);
    waitFor("蓝色插片及字幕", [&] { return media.hoverPositionMs() == 10640 && pixels(true,true); });
    media.scrubTo(13938);
    media.endScrub();
    check(media.positionMs() == 13938 && media.hoverPositionMs() < 0 && pixels(false,false),
          "旧插片悬停帧被错误提交为新的停靠画面");
    const auto shown = [&] {
        const auto value = media.property("pausedFramePositionMs");
        return value.isValid() ? value.toLongLong() : qint64(-1);
    };
    check(shown() == 14000 || shown() == 13938, "保留帧丢失时间身份");
    waitFor("精确提交", [&] { return shown() == 13938; });
    const auto seek = [&](qint64 at) {
        media.seek(at);
        check(media.positionMs() == at, "播放头没有立即定位");
        waitFor("暂停合成时间", [&] { return shown() == qMin(at,media.durationMs()-1); });
        const bool upper = at >= 9345 && at < 12595;
        check(pixels(upper,upper), "时间戳、画层或字幕不匹配");
    };
    // A direct seek must not count the retained red buffer as arrival at blue.
    seek(14000);
    media.seek(10644);
    check(media.positionMs() == 10644 && shown() == 14000 && pixels(false,false),
          "新游标把上一张红底图冒充为蓝片已经到位");
    waitFor("停靠蓝色插片及字幕", [&] { return shown() == 10644 && pixels(true,true); });
    seek(14000);
    media.beginScrub();
    media.scrubTo(13938);
    media.scrubTo(10644);
    media.endScrub();
    check(media.positionMs() == 10644 && media.hoverPositionMs() < 0 &&
              shown() == 14000 && pixels(false,false),
          "快速往返后松手没有保留正确的过渡画面");
    waitFor("松手保留最终蓝色及字幕", [&] { return shown() == 10644 && pixels(true,true); });
    for (int at : {13938,9344,9345,12594,12595,15000}) seek(at);
    QObject::connect(&media, &MediaEngine::hoverFrameReady, &media, [&](qint64 at) { arrivals << at; });
    media.hoverPreview(10640);
    media.clearHoverPreview();
    media.hoverPreview(13920);
    waitFor("退出后重新悬停", [&] { return media.hoverPositionMs() == 13920; });
    check(arrivals == QList<qint64>{13920} && pixels(false,false), "旧悬停任务越过退出边界");
    seek(9345);
    arrivals.clear();
    media.hoverPreview(9345); // ruler release: 9320 would be the wrong side of this cut
    media.hoverPreview(10640);
    waitFor("精确悬停", [&] { return shown() == 10640 && pixels(true,true); });
    check(arrivals == QList<qint64>{10640}, "松手后悬停回退到剪点前");
    const auto key = media.previewFrame().cacheKey();
    media.beginScrub();
    media.scrubTo(10640);
    media.endScrub();
    check(shown() == 10640 && media.hoverPositionMs() < 0 && media.previewFrame().cacheKey() == key,
          "同时间、同代际、同质量的悬停帧未复用");
    media.setPreviewLimit(0);
    seek(14000);
    media.hoverPreview(10640);
    waitFor("原画质下的代理悬停", [&] { return shown() == 10640 && pixels(true,true); });
    const auto proxyKey = media.previewFrame().cacheKey();
    media.seek(10640);
    check(media.previewFrame().cacheKey() != proxyKey, "代理策略不同仍复用了悬停帧");
    waitFor("原画质精确提交", [&] { return shown() == 10640 && pixels(true,true); });
    caption["disabled"] = true;
    doc["clips"] = QJsonArray{a,b,caption};
    media.setTimeline(doc, true);
    check(shown() == -1 || pixels(true,false), "旧字幕冒充新一代停靠画面");
    waitFor("同时间刷新字幕", [&] { return shown() == 10640 && pixels(true,false); });
    insert["path"] = directory + "/missing-layer.png";
    doc["assets"] = QJsonArray{base,insert};
    media.setTimeline(doc, true);
    waitFor("缺失上层保留可解码底层", [&] { return pixels(false,false); });
    check(shown() == -1, "缺层预览冒充完整画面");
}

void verifyPlaybackObserverHandoff(const QString &directory) {
    const auto make = [&](const QString &color, int hz) {
        const auto path = directory + "/sequence-" + color + ".mp4";
        run("ffmpeg", {"-nostdin", "-v", "error", "-f", "lavfi", "-i",
            "color=" + color + ":s=320x180:r=25:d=3", "-f", "lavfi", "-i",
            QString("sine=f=%1:sample_rate=48000:duration=3").arg(hz),
            "-c:v", "mpeg4", "-c:a", "aac", "-shortest", path});
        return path;
    };
    const auto red = make("red", 440), blue = make("blue", 660);
    const QJsonObject a{{"id","red"},{"kind","video"},{"path",red},{"hasAudio",true},{"durationMs",3000}};
    const QJsonObject b{{"id","blue"},{"kind","video"},{"path",blue},{"hasAudio",true},{"durationMs",3000}};
    const QJsonObject x{{"id","x"},{"track","video"},{"assetId","red"},{"durationMs",1200}};
    const QJsonObject y{{"id","y"},{"track","video"},{"assetId","blue"},{"startMs",1200},{"durationMs",2400}};
    const QJsonObject cap{{"id","s"},{"track","subtitle"},{"text","BLUE"},{"fontSize",32},
                          {"color","#00ff00"},{"backplate",false},{"startMs",1200},{"durationMs",2400}};
    const QJsonObject doc{{"id","observer-handoff"},{"width",320},{"height",180},{"fps",25},
                          {"assets",QJsonArray{a,b}},{"clips",QJsonArray{x,y,cap}}};
    MediaEngine media;
    const auto shown = [&] { return media.property("pausedFramePositionMs").toLongLong(); };
    const auto pixels = [&](bool upper) {
        const auto &frame = media.previewFrame();
        if (frame.size() != QSize(320,180)) return false;
        const auto corner = frame.pixelColor(8,8);
        if (upper ? corner.blue() < 200 || corner.red() > 40 : corner.red() < 200 || corner.blue() > 40)
            return false;
        for (int row = 0; row < frame.height(); ++row)
            for (int col = 0; col < frame.width(); ++col)
                if (qGreen(frame.pixel(col,row)) > 200) return upper;
        return !upper;
    };
    media.setTimeline(doc);
    media.seek(800);
    waitFor("跨剪点前红片到位", [&] { return shown() == 800 && pixels(false); });
    qint64 pauseAt = -1;
    const auto pause = QObject::connect(&media, &MediaEngine::positionChanged, &media, [&] {
        if (media.playing() && pauseAt < 0 && media.positionMs() >= 1280) {
            pauseAt = media.positionMs();
            media.playPause();
        }
    });
    media.playPause();
    waitFor("跨剪点同步暂停", [&] { return pauseAt >= 0 && !media.playing(); });
    check(pauseAt < media.durationMs() && media.positionMs() == pauseAt &&
          media.findChildren<QMediaPlayer *>().isEmpty(), "中段停后旧 tick 仍创建音频播放器");
    waitFor("跨剪点暂停后蓝片和字幕", [&] { return shown() == pauseAt && pixels(true); });
    QObject::disconnect(pause);

    media.beginScrub();
    for (const int position : {200, 1700, 480, 1520}) {
        media.scrubTo(position);
        check(media.positionMs() == position, "连续拖动没有即时跟随");
    }
    media.endScrub();
    check(media.positionMs() == 1520 && media.hoverPositionMs() < 0 && !media.playing(),
          "连续拖动最终位置/模式不正确");
    waitFor("快速拖动松手蓝片和字幕", [&] { return shown() == 1520 && pixels(true); });

    // Synchronous position observer issues a new, playing seek across the cut.
    // Existing parented audio players expose deterministic last-tick state
    // without waiting for a backend's asynchronous seek completion.
    media.seek(1600);
    waitFor("同步跳转前蓝片", [&] { return shown() == 1600 && pixels(true); });
    bool redirected = false;
    const auto seek = QObject::connect(&media, &MediaEngine::positionChanged, &media, [&] {
        if (media.playing() && !redirected && media.positionMs() >= 1640) {
            redirected = true;
            media.seek(200);
        }
    });
    media.playPause();
    waitFor("跨剪点同步跳转", [&] { return redirected; });
    const auto players = media.findChildren<QMediaPlayer *>();
    check(media.playing() && media.positionMs() >= 200 && media.positionMs() < 1200 &&
              players.size() == 1 && players.first()->source().toLocalFile() == red,
          "重新定位后旧 tick 覆盖了新音频源");
    QObject::disconnect(seek);
    media.playPause();
    const auto parked = media.positionMs();
    waitFor("同步跳转暂停有正确红片", [&] { return shown() == parked && pixels(false); });

    bool observedEnd = false;
    int startsAtEnd = 0;
    const auto playCount = QObject::connect(&media, &MediaEngine::playingChanged, &media, [&] {
        if (media.playing()) ++startsAtEnd;
    });
    const auto end = QObject::connect(&media, &MediaEngine::positionChanged, &media, [&] {
        if (media.playing() && !observedEnd && media.positionMs() == media.durationMs()) {
            observedEnd = true;
            media.playPause(); // same synchronous pattern as FinishTools
        }
    });
    media.seek(media.durationMs() - 90);
    media.playPause();
    waitFor("片尾同步暂停", [&] { return observedEnd; });
    check(!media.playing() && media.positionMs() == media.durationMs() && startsAtEnd == 1 &&
          media.findChildren<QMediaPlayer *>().isEmpty(), "片尾暂停后外层 tick 又从头播放");
    QObject::disconnect(end);
    QObject::disconnect(playCount);
    // At the exclusive timeline end the existing FFmpeg -ss pipeline may use
    // its near-tail fallback. Do not turn that sample into proof of exact PTS.
}

void verifyDetailAdjustments(const QString &directory) {
    QImage fixture(192, 128, QImage::Format_RGB32);
    for (int y = 0; y < fixture.height(); ++y) {
        for (int x = 0; x < fixture.width(); ++x) {
            const int gray = x < 48 ? 24 : x < 96 ? 70 : x < 144 ? 180 : 235;
            fixture.setPixelColor(x, y, QColor(gray, gray, gray));
        }
    }
    const auto path = directory + "/色阶.png";
    check(fixture.save(path), "无法生成调色样本");
    QJsonObject asset{{"id", "image"}, {"kind", "image"}, {"path", path}, {"width", 192}, {"height", 128}};
    QJsonObject doc{{"width", 192}, {"height", 128}, {"fps", 10}, {"assets", QJsonArray{asset}}};
    QJsonArray clips;
    QStringList fields{"neutral", "blacks", "shadows", "highlights", "whites", "sharpness", "vignette"};
    QList<qint64> times;
    for (const auto &field : fields) {
        const auto at = int(clips.size()) * 300;
        QJsonObject clip{{"id", field}, {"assetId", "image"}, {"track", "video"}, {"startMs", at}, {"durationMs", 300}};
        if (field != "neutral") clip[field] = 100;
        clips.append(clip);
        times << at + 100;
    }
    doc["clips"] = clips;
    const auto verify = [&](const QList<QImage> &frames, int margin) {
        check(frames.size() == fields.size() && !frames[0].isNull(), "调色测试缺帧");
        const auto delta = [&](int i, int x, int y) {
            check(!frames[i].isNull(), "调色测试缺帧 " + fields[i]);
            return qGray(frames[i].pixel(x, y)) - qGray(frames[0].pixel(x, y));
        };
        check(delta(1, 20, 64) > margin, "黑色色阶未提亮");
        check(delta(2, 65, 64) > margin, "阴影未提亮");
        check(delta(3, 125, 64) > margin, "高光未提亮");
        check(delta(4, 165, 64) > margin, "白色色阶未提亮");
        check(delta(5, 96, 64) > margin && delta(5, 95, 64) < -margin, "锐化没有增加边缘对比度");
        check(delta(6, 186, 3) < -35 && qAbs(delta(6, 98, 64)) < 8, "暗角没有保留中心亮度");
    };
    verify(MediaEngine::reviewFrames(doc, times, 192), 4);
    const auto out = directory + "/六项调色.mp4";
    MediaEngine media;
    QString error;
    bool done = false;
    QObject::connect(&media, &MediaEngine::exportFinished, &media, [&](QString, QString reason) {
        error = reason;
        done = true;
    });
    media.exportProject(doc, out);
    waitFor("导出六项画面调整", [&] { return done; });
    check(error.isEmpty(), error);
    QList<QImage> frames;
    for (auto ms : times) frames << MediaEngine::sourceVideoFrame(out, ms, 192);
    verify(frames, 3);
}

void verifyAudioPreview(const QString &directory) {
    const auto source = directory + "/预听原声.wav";
    const auto makeTone = [&](int hz) {
        run("ffmpeg", {"-nostdin", "-v", "error", "-y", "-f", "lavfi", "-i",
            QString("sine=f=%1:sample_rate=48000:duration=3").arg(hz), source});
    };
    const auto level = [&](const QString &path) {
        const auto samples = run("ffmpeg", {"-nostdin", "-v", "error", "-ss", "0.3", "-i", path,
            "-t", "0.1", "-vn", "-ac", "1", "-f", "s16le", "pipe:1"});
        double sum = 0;
        for (qsizetype i = 0; i + 1 < samples.size(); i += 2)
            sum += qAbs(int(qFromLittleEndian<qint16>(samples.constData() + i)));
        return sum / qMax<qsizetype>(1, samples.size() / 2);
    };
    makeTone(5000);
    auto doc = Edit::newDocument("声音预听");
    auto asset = MediaEngine::probe(source);
    asset["id"] = "tone";
    Edit::apply(doc, "importAssets", {{"assets", QJsonArray{asset}}});
    auto clip = doc["clips"].toArray().first().toObject();
    const auto id = clip["id"].toString();
    const auto reference = level(source);
    Edit::apply(doc, "volume", {{"clipId", id}, {"volumeDb", 6}});
    MediaEngine media;
    media.setTimeline(doc);
    media.playPause();
    const auto currentPreview = [&](const QString &previous = QString()) {
        QString path;
        waitFor("播放器使用当前片段的预听音频", [&] {
            for (auto *player : media.findChildren<QMediaPlayer *>()) {
                path = player->source().toLocalFile();
                if (path.endsWith("clip.flac") && path != previous && QFileInfo(path).size() > 0) return true;
            }
            return false;
        });
        return path;
    };
    const auto boosted = currentPreview();
    check(level(boosted) > reference * 1.85, "播放预听没有应用正增益");
    Edit::apply(doc, "setAudioEffects", {{"clipId", id}, {"audioEffects", QJsonArray{"underwater"}}});
    media.setTimeline(doc);
    const auto filtered = currentPreview(boosted);
    check(level(filtered) < reference * .2, "新滤镜没有替换播放器的旧预听");
    // The file path and project data are unchanged when an external editor replaces the sound.
    makeTone(150);
    const auto replaced = currentPreview(filtered);
    check(level(replaced) > reference, "原片已替换，播放器仍在使用旧的缓存");
    media.stop();
}

void verifyFinishing(const QString &directory) {
    const auto mediaPath = [&](const QString &color) {
        const auto path = directory + "/" + color + ".mp4";
        run("ffmpeg", {"-nostdin", "-v", "error", "-f", "lavfi", "-i",
            "color=" + color + ":s=320x180:r=25:d=2", "-f", "lavfi", "-i",
            "sine=f=500:sample_rate=48000:duration=2", "-c:v", "mpeg4", "-c:a", "aac", path});
        return path;
    };
    auto doc = Edit::newDocument("Finishing");
    auto red = MediaEngine::probe(mediaPath("red")), blue = MediaEngine::probe(mediaPath("blue"));
    red["id"] = "red";
    blue["id"] = "blue";
    Edit::apply(doc, "importAssets", {{"assets", QJsonArray{red, blue}}});
    const auto secondId = doc["clips"].toArray().at(1).toObject()["id"].toString();
    Edit::apply(doc, "setAdjustments", {{"clipId", secondId}, {"temperature", 55}});
    Edit::apply(doc, "setTransition", {{"atMs", 2000}, {"transitionId", "dissolve"}, {"durationMs", 500}});
    Edit::apply(doc, "addClip", {{"assetId", "red"}, {"startMs", 4000}});
    Edit::apply(doc, "setTransition", {{"atMs", 4000}, {"transitionId", "camera-move"}, {"durationMs", 320},
        {"motion", QJsonObject{{"zoom", .25}, {"x", -.09}, {"y", -.06}}}});
    Edit::apply(doc, "createGraphic", {{"startMs", 3100}, {"durationMs", 600}, {"graphic",
        QJsonObject{{"kind", "bar"}, {"title", "Test"}, {"data", QJsonArray{
            QJsonObject{{"label", "A"}, {"value", 8}}, QJsonObject{{"label", "B"}, {"value", 6}}}}}}});
    auto clips = doc["clips"].toArray();
    auto first = clips.first().toObject();
    first["mixDb"] = 0;
    QJsonArray curve;
    for (const auto &[at, db] : {qMakePair(0, 0), qMakePair(500, 0), qMakePair(700, -12),
                                 qMakePair(1300, -12), qMakePair(1650, 0), qMakePair(2000, 0)})
        curve.append(QJsonObject{{"atMs", at}, {"db", db}});
    first["mixEnvelope"] = curve;
    clips[0] = first;
    doc["clips"] = clips;
    MediaEngine engine;
    bool done = false;
    QString problem;
    const auto destination = directory + "/finished.mp4";
    QObject::connect(&engine, &MediaEngine::exportFinished, &engine, [&](const QString &, const QString &error) {
        problem = error;
        done = true;
    });
    engine.exportProject(doc, destination);
    waitFor("导出带转场、图表和混音的时间线", [&] { return done; });
    check(problem.isEmpty(), problem);
    const auto frame = [&](const QString &at) {
        return QImage::fromData(run("ffmpeg", {"-nostdin", "-v", "error", "-ss", at, "-i", destination,
                     "-frames:v", "1", "-c:v", "png", "-f", "image2pipe", "pipe:1"}), "PNG");
    };
    const auto transition = frame("2.24");
    check(!transition.isNull() && qRed(transition.pixel(160, 90)) > 65 && qBlue(transition.pixel(160, 90)) > 65,
          "叠化没有混合切点两侧的画面");
    const auto withChart = frame("3.4"), beforeChart = frame("3.02");
    check(!withChart.isNull() && !beforeChart.isNull() && withChart != beforeChart, "导出缺少图表画面");
    check(qRed(beforeChart.pixel(160, 90)) > 15 && qBlue(beforeChart.pixel(160, 90)) > 185,
          "导出没有应用色温调整");
    const auto moving = frame("4.04");
    check(!moving.isNull() && qRed(moving.pixel(160, 90)) > 180, "导出自定义运镜时出现黑场");
    const auto amplitude = [&](const QString &at) {
        const auto samples = run("ffmpeg", {"-nostdin", "-v", "error", "-ss", at, "-i", destination,
            "-t", "0.1", "-vn", "-ac", "1", "-f", "s16le", "pipe:1"});
        double sum = 0;
        for (qsizetype i = 0; i + 1 < samples.size(); i += 2)
            sum += qAbs(int(qFromLittleEndian<qint16>(samples.constData() + i)));
        return sum / qMax<qsizetype>(1, samples.size() / 2);
    };
    check(amplitude("0.25") > 500 && amplitude("0.9") < amplitude("0.25") * .45,
          "导出的混音没有按时间线压低声音");
}

#ifdef Q_OS_WIN
void verifyPackagedAudio(const QString &library, const QString &reference) {
    QString project, voice;
    {
        MediaEngine media;
        Studio studio(library, &media);
        studio.newProject("声音克隆");
        project = studio.project()["id"].toString();
        studio.importVoiceReference("plain", QUrl::fromLocalFile(reference));
        waitFor("导入参考音色", [&] { return studio.referenceTasks()["plain"].toMap()["status"] != "running"; });
        for (const auto &entry : studio.voiceOptions()) {
            const auto option = entry.toMap();
            if (option["backend"] == "learned") voice = option["id"].toString();
        }
        check(voice.startsWith("learned:"), "参考录音未注册成独立音色：" + studio.error());
        check(studio.addCaption("今天我们一起出发。", 0), studio.error());
        studio.readClip(studio.selectedClipId(), voice);
        waitFor("生成已学习音色的旁白", [&] { return studio.speakingClipIds().isEmpty(); }, 180000);
        check(studio.error().isEmpty(), studio.error());
    }
    MediaEngine media;
    Studio studio(library, &media);
    studio.openProject(project);
    QString clipId;
    for (const auto &entry : studio.project()["clips"].toList()) {
        const auto clip = entry.toMap();
        if (clip["speechChoice"] == voice && clip["speechSource"] == "本地 Qwen3-TTS")
            clipId = clip["id"].toString();
    }
    check(!clipId.isEmpty(), "重开后未恢复本地克隆旁白");
    check(studio.stemModelReady(), "缺少随包人声分离组件");
    studio.separateVocals(clipId, "both");
    waitFor("分离克隆旁白", [&] { return studio.stemTasks()[clipId].toMap()["status"] != "running"; }, 90000);
    check(studio.stemTasks()[clipId].toMap()["status"] == "saved", studio.error());
    check(studio.project()["clips"].toList().size() == 3, "双轨分离数量错误");
    studio.undo();
    check(studio.project()["clips"].toList().size() == 2, "无法撤销人声分离");
    qInfo("Restored locally cloned narration and split/undid both stems through Studio.");
}

void verifyReference(Studio &studio, const QString &sample) {
    run("ffmpeg", {"-nostdin", "-v", "error", "-f", "lavfi", "-i", "color=black:s=320x180:r=25:d=3",
                   "-vf", "drawbox=x=150:y=131:w=124:h=16:color=0x783566:t=fill,"
                          "drawbox=x=155:y=134:w=114:h=10:color=0xffe063:t=fill", "-c:v", "mpeg4", sample});
    const auto initialCount = studio.styles().size();
    const auto localOnly = studio.learnNewStyleFiles("未配置", {QUrl::fromLocalFile(sample)}, {"writing"}, "offline");
    check(localOnly.isEmpty() && studio.styles().size() == initialCount && studio.error().contains("云端"),
          "云端风格学习不能悄悄切换到本地识别或创建空风格");
    studio.clearError();
    SampleEndpoint endpoint;
    QVariantMap config{{"id", "fixture-model"}, {"name", "本地测试服务"}, {"kind", "api"},
                       {"model", "plan-model"}, {"visionModel", "caption-model"}, {"visionAuto", false},
                       {"endpoint", QString("http://127.0.0.1:%1/v1").arg(endpoint.server.serverPort())}};
    check(studio.saveConnection(config), studio.error());
    studio.setActiveConnectionId("fixture-model");
    const auto url = QUrl::fromLocalFile(sample);
    const auto status = [&studio](const auto &id) {
        return studio.referenceTasks().value(id).toMap();
    };
    const auto learned = studio.learnNewStyle("参考字幕", url, {"caption", "writing", "pace"});
    check(!learned.isEmpty(), "无法创建参考风格");
    waitFor("完成模型识别参考字幕", [&] {
        const auto state = status(learned).value("status");
        return state == "saved" || state == "failed";
    });
    check(status(learned).value("status") == "saved", status(learned).value("phase").toString());
    check(endpoint.captionRequests.size() == 1 && endpoint.studyRequests.size() == 1 &&
              endpoint.captionRequests.first()["model"] == "caption-model" &&
              endpoint.studyRequests.first()["model"] == "caption-model",
          "字幕识别和风格分析未按各自用途发送到指定的视觉模型");
    const auto messages = endpoint.captionRequests.first()["messages"].toArray();
    const auto parts = messages.last().toObject()["content"].toArray();
    check(parts.size() >= 4 && parts[1].toObject()["image_url"].toObject()["url"].toString().startsWith("data:image/jpeg;"),
          "未发送足够的参考抽帧");
    for (const auto &entry : studio.styles()) {
        const auto found = entry.toMap();
        if (found.value("id") != learned) continue;
        const auto style = found.value("captionStyle").toMap();
        check(std::abs(style.value("captionX").toDouble() - .66) < .01 &&
                  std::abs(style.value("captionY").toDouble() - .77) < .01 &&
                  std::abs(style.value("fontSizeRatio").toDouble() - .096) < .01 &&
                  std::abs(style.value("outlineWidthRatio").toDouble() - .012) < .002 &&
                  style.value("outlineEnabled").toBool() && QColor(style.value("color").toString()).isValid() &&
                  QColor(style.value("outlineColor").toString()).isValid() &&
                  found.value("learnedWritingExample").toString().contains("小纸船出发") &&
                  found.value("referenceStudy").toMap()["summary"] == "固定构图的手工演示",
              "模型返回的数据未生成可用的字幕外观、文案和剪辑风格");
        const auto script = QFileInfo(sample).absoluteDir().filePath("参考文稿.txt");
        QFile text(script);
        check(text.open(QIODevice::WriteOnly), "无法生成参考文稿样本");
        text.write("纸船漂过桥洞，镜头跟着它转弯。");
        text.close();
        endpoint.example = "桥洞外，纸船转了个弯。";
        const auto scriptUrl = QUrl::fromLocalFile(script);
        const auto textStyle = studio.learnNewStyleFiles("云端文稿", {scriptUrl}, {"writing", "pace"}, "fixture-model", "plan-model");
        check(!textStyle.isEmpty(), studio.error());
        waitFor("云端学习纯文稿", [&] { return status(textStyle)["status"] != "running"; });
        check(status(textStyle)["status"] == "saved", status(textStyle)["phase"].toString());
        auto getStyle = [&] {
            for (const auto &row : studio.styles()) if (row.toMap()["id"] == textStyle) return row.toMap();
            return QVariantMap{};
        };
        const auto fromCloud = getStyle();
        check(fromCloud["writing"].toString().contains("先说操作再展示结果") &&
              fromCloud["pace"].toString().contains("保持展示画面的可读性") &&
              fromCloud["learnedWritingExample"].toString() == endpoint.example &&
              endpoint.studyRequests.last()["model"] == "plan-model", "纯文稿与节奏未采用指定云模型的输出");
        endpoint.reject = true;
        studio.learnStyleFiles(textStyle, {scriptUrl}, {"writing"}, "fixture-model", "plan-model");
        waitFor("报告云端学习失败", [&] { return status(textStyle)["status"] != "running"; });
        check(status(textStyle)["status"] == "failed" && getStyle() == fromCloud, "云端报错后不应改写原有风格");
        studio.clearError();
        return;
    }
    check(false, "找不到保存的参考风格");
}
#endif
}

int main(int argc, char **argv) {
    QGuiApplication app(argc, argv);
    try {
        QTemporaryDir temp;
        check(temp.isValid(), "无法创建测试目录");
        check(QDir().mkpath(temp.filePath("带空格的 测试目录")), "无法创建测试子目录");
        const auto directory = temp.filePath("带空格的 测试目录");
        const auto fixture = directory + "/示例输入.mp4";
        const auto exportPath = directory + "/剪辑导出.mp4";
        const auto library = directory + "/资料库";
#ifdef Q_OS_WIN
        if (app.arguments().size() == 3 && app.arguments()[1] == "--packaged-audio") {
            verifyPackagedAudio(library, app.arguments()[2]);
            return 0;
        }
#endif
        verifyExportFrameClock(directory);
        if (app.arguments().size() == 2 && app.arguments()[1] == "--frame-clock") return 0;
        verifyPausedFrameIdentity(directory);
        verifyPlaybackObserverHandoff(directory);
        verifyStickerFrames(directory + "/贴纸输出.mp4", check,
                            [](const auto &ready) { waitFor("贴纸预览或导出", ready); },
                            [](const auto &path, double position) {
            return QImage::fromData(run("ffmpeg", {"-nostdin", "-v", "error", "-ss", QString::number(position),
                "-i", path, "-frames:v", "1", "-c:v", "png", "-f", "image2pipe", "pipe:1"}), "PNG");
        });
        run("ffmpeg", {"-nostdin", "-v", "error", "-f", "lavfi", "-i",
                       "testsrc2=size=320x180:rate=25:duration=3", "-f", "lavfi", "-i",
                       "sine=f=440:sample_rate=48000:duration=3", "-c:v", "mpeg4", "-c:a", "aac", fixture});
        QString projectId;
        {
            MediaEngine media;
            Studio studio(library, &media);
            studio.newProject("剪辑验收");
            projectId = studio.project().value("id").toString();
            check(!projectId.isEmpty(), "新项目未创建");
            studio.importUrls({QUrl::fromLocalFile(fixture)});
            waitFor("导入 Unicode 路径的音视频", [&] { return !studio.assets().isEmpty(); });
            check(studio.error().isEmpty(), studio.error());
            const auto video = studio.project().value("clips").toList().first().toMap();
            const auto clip = video.value("id").toString();
            check(video.value("track") == "video" && MediaEngine::probe(fixture)["hasAudio"].toBool(),
                  "素材丢失视频或音频");
            studio.perform("trim", {{"clipId", clip}, {"inMs", 300}, {"durationMs", 1800}});
            check(studio.error().isEmpty(), studio.error());
            check(studio.addCaption("Sample caption", 200), "无法添加字幕");
            media.seek(550);
            waitFor("生成时间线预览", [&] {
                return media.positionMs() == 550 && media.property("pausedFramePositionMs").toLongLong() == 550;
            });
            const auto frame = media.previewFrame().copy();
            check(frame.size() == QSize(320, 180) && frame.pixelColor(90, 60) != QColor(Qt::black),
                  "预览缺少原始视频画面");
            qInfo("Imported, trimmed and previewed the fixture");
            media.playPause();
            waitFor("播放头随播放推进", [&] { return media.positionMs() >= 850; });
            media.playPause();
            check(!media.playing(), "预览未能暂停");
            qInfo("Played and paused the fixture");
            qint64 scrubPreview = -1;
            QObject::connect(&media, &MediaEngine::hoverFrameReady, &media,
                             [&](qint64 position) { scrubPreview = position; });
            media.beginScrub();
            media.scrubTo(320);
            media.scrubTo(720);
            check(media.positionMs() == 720, "拖动未立即更新播放头");
            waitFor("拖动过程中刷新画面", [&] { return scrubPreview == 720; });
            media.scrubTo(1120);
            media.endScrub();
            check(media.positionMs() == 1120 && media.hoverPositionMs() < 0 && !media.playing(),
                  "松开拖动未提交最终播放位置");
            waitFor("松开后新合成画面到位", [&] {
                return media.property("pausedFramePositionMs").toLongLong() == 1120;
            });
            qInfo("Scrubbed and committed the playhead");

            bool complete = false;
            QString error;
            QObject::connect(&media, &MediaEngine::exportFinished, [&](const QString &, const QString &reason) {
                error = reason;
                complete = true;
            });
            studio.exportTo(QUrl::fromLocalFile(exportPath));
            waitFor("导出 H.264 MP4", [&] { return complete; });
            check(error.isEmpty() && QFileInfo(exportPath).size() > 1000, "导出失败：" + error);
            const auto response = run("ffprobe", {"-v", "error", "-show_streams", "-show_format", "-of", "json", exportPath});
            const auto output = QJsonDocument::fromJson(response).object();
            bool videoOk = false, audioOk = false;
            for (const auto &entry : output["streams"].toArray()) {
                const auto stream = entry.toObject();
                videoOk |= stream["codec_name"] == "h264" && stream["width"] == 320 && stream["height"] == 180;
                audioOk |= stream["codec_name"] == "aac";
            }
            check(videoOk && audioOk, "成片缺少 H.264 视频或 AAC 音轨：" + QString::fromUtf8(response));
            const auto captioned = QImage::fromData(run("ffmpeg", {"-nostdin", "-v", "error", "-ss", "0.6", "-i", exportPath,
                                       "-frames:v", "1", "-c:v", "png", "-f", "image2pipe", "pipe:1"}), "PNG");
            const auto original = QImage::fromData(run("ffmpeg", {"-nostdin", "-v", "error", "-ss", "0.9", "-i", fixture,
                                       "-frames:v", "1", "-c:v", "png", "-f", "image2pipe", "pipe:1"}), "PNG");
            check(!captioned.isNull() && captioned.size() == original.size(), "成片无法解码");
            int overlaid = 0;
            for (int y = 130; y < 175; ++y)
                for (int x = 85; x < 235; ++x)
                    overlaid += qGray(captioned.pixel(x, y)) > 230 && qGray(original.pixel(x, y)) < 190;
            check(overlaid > 10, "成片中没有找到叠加的字幕字形");
            qInfo("Decoded the exported H.264/AAC video and verified burned-in captions");
            check(QFileInfo(fixture).isFile(), "原片被移除");
#ifdef Q_OS_WIN
            verifyReference(studio, directory + "/字幕参考.mp4");
#endif
        }
        {
            MediaEngine media;
            Studio reopened(library, &media);
            reopened.resumeAfterOpen();
            check(reopened.project().isEmpty() && reopened.exportTasks().size() == 1 &&
                  reopened.exportTasks().first().toMap()["status"] == "completed",
                  "启动时应显示项目管理并恢复导出记录");
            reopened.openProject(projectId);
            check(reopened.project().value("name") == "剪辑验收" && reopened.assets().size() == 1,
                  "重开应用未恢复草稿和素材");
        }
        qInfo("Verifying editing effects, shot color and timed audio gain");
        verifyFinishing(directory);
        verifyAudioPreview(directory);
        verifyDetailAdjustments(directory);
        qInfo("Unicode import, trim, caption, preview, H.264/AAC export, and draft reopen passed");
    } catch (const std::exception &error) {
        std::fprintf(stderr, "windows_media: %s\n", error.what());
        return 1;
    }
    return 0;
}
