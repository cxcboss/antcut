#include "mediaengine.h"
#include "edits.h"
#include "sticker_media_fixture.h"
#include <QElapsedTimer>
#include <QUrl>
#include <QDir>
#include <QSet>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QProcess>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QThread>
#include <cmath>
#include <functional>
#include <stdexcept>

// FFmpeg is an independent fixture generator and decoder for this test.
// The shipping media engine uses AVFoundation for all playback and encoding.
namespace {
void check(bool ok, const QString &message) {
    if (!ok)
        throw std::runtime_error(message.toStdString());
}
QByteArray run(const QString &name, const QStringList &args) {
    QProcess process;
    process.start(name, args);
    const bool finished = process.waitForStarted() && process.waitForFinished(45000);
    check(finished && process.exitCode() == 0,
          QStringLiteral("%1 %2 failed: %3 %4")
              .arg(name, args.join(' '), process.errorString(), QString::fromUtf8(process.readAllStandardError())));
    return process.readAllStandardOutput();
}
QByteArray ff(QStringList args) {
    args.prepend("error");
    args.prepend("-v");
    args.prepend("-nostdin");
    return run("ffmpeg", args);
}
qint64 waitFor(const std::function<bool()> &ready, int timeout = 15000) {
    QElapsedTimer watch;
    watch.start();
    while (!ready() && watch.elapsed() < timeout) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
        QThread::msleep(2);
    }
    check(ready(), "timeout waiting for native media callback");
    return watch.elapsed();
}
QImage frameAt(const QString &path, double seconds, QSize canvas = {}) {
    QStringList args{"-ss", QString::number(seconds), "-i", path, "-frames:v", "1"};
    if (canvas.isValid())
        args << "-vf"
             << QString(
                    "scale=%1:%2:force_original_aspect_ratio=decrease,pad=%1:%2:(ow-iw)/2:(oh-ih)/2:black")
                    .arg(canvas.width())
                    .arg(canvas.height());
    args << "-f" << "image2pipe" << "-vcodec" << "png" << "-";
    auto image = QImage::fromData(ff(args), "PNG").convertToFormat(QImage::Format_RGB32);
    check(!image.isNull(), "independent frame decode failed");
    return image;
}
double difference(const QImage &left, const QImage &right, bool skipCaption = false) {
    check(left.size() == right.size(), "frame size mismatch");
    double sum = 0;
    int samples = 0;
    int bottom = skipCaption ? left.height() * 3 / 4 : left.height();
    for (int y = 2; y < bottom; y += 3)
        for (int x = 2; x < left.width(); x += 3) {
            QColor a = left.pixelColor(x, y), b = right.pixelColor(x, y);
            sum +=
                std::abs(a.red() - b.red()) + std::abs(a.green() - b.green()) + std::abs(a.blue() - b.blue());
            samples += 3;
        }
    return sum / samples;
}
double tone(const QByteArray &pcm, double start, double frequency) {
    constexpr int rate = 48000;
    constexpr int count = 4800;
    int first = qRound(start * rate);
    check((first + count) * int(sizeof(float)) <= pcm.size(), "missing audio samples");
    const auto *samples = reinterpret_cast<const float *>(pcm.constData());
    double sine = 0, cosine = 0;
    for (int i = 0; i < count; ++i) {
        double angle = 2 * std::acos(-1.0) * frequency * i / rate;
        sine += samples[first + i] * std::sin(angle);
        cosine += samples[first + i] * std::cos(angle);
    }
    return 2 * std::hypot(sine, cosine) / count;
}
} // namespace

int main(int argc, char **argv) {
    QGuiApplication app(argc, argv);
    if (QStandardPaths::findExecutable("ffmpeg").isEmpty() ||
        QStandardPaths::findExecutable("ffprobe").isEmpty()) {
        qWarning() << "media_smoke fixtures require ffmpeg and ffprobe";
        return 77;
    }
    try {
        QTemporaryDir dir;
        check(dir.isValid(), "temporary directory unavailable");
        QString original = dir.filePath("original.mp4"), rotated = dir.filePath("rotated.mp4");
        QString landscape = dir.filePath("landscape.mp4"), audio = dir.filePath("music.wav"),
                output = dir.filePath("export.mp4");
        ff({"-f",
            "lavfi",
            "-i",
            "testsrc2=size=320x180:rate=30:duration=4",
            "-f",
            "lavfi",
            "-i",
            "sine=frequency=220:duration=4",
            "-vf",
            "drawbox=x=90:y=45:w=140:h=90:color=black:t=fill,drawbox=x=90:y=45:w=140:h=90:color=white:t=fill:"
            "enable='between(t,1.95,2.15)',select='not(eq(mod(n,5),2))'",
            "-fps_mode",
            "vfr",
            "-c:v",
            "libx264",
            "-g",
            "120",
            "-keyint_min",
            "120",
            "-sc_threshold",
            "0",
            "-colorspace",
            "smpte170m",
            "-color_primaries",
            "bt709",
            "-color_trc",
            "iec61966-2-1",
            "-c:a",
            "aac",
            original});
        ff({"-display_rotation", "90", "-i", original, "-c", "copy", rotated});
        ff({"-f", "lavfi", "-i", "testsrc2=size=256x144:rate=25:duration=2", "-c:v", "libx264", "-colorspace",
            "smpte170m", "-color_primaries", "bt709", "-color_trc", "iec61966-2-1", landscape});
        ff({"-f", "lavfi", "-i", "sine=frequency=770:duration=2", audio});
        auto frames =
            QJsonDocument::fromJson(
                run("ffprobe", {"-v", "error", "-select_streams", "v:0", "-show_frames", "-show_entries",
                                "frame=key_frame,best_effort_timestamp", "-of", "json", rotated}))
                .object()["frames"]
                .toArray();
        QSet<qint64> spacings;
        qint64 previous = -1;
        int keyframes = 0;
        for (const auto v : frames) {
            auto f = v.toObject();
            qint64 t = f["best_effort_timestamp"].toInteger();
            if (previous >= 0)
                spacings.insert(t - previous);
            previous = t;
            keyframes += f["key_frame"].toInt();
        }
        check(frames.size() > 80 && keyframes == 1 && spacings.size() > 1,
              "fixture must exercise VFR with one long GOP");
        auto v = MediaEngine::probe(rotated), l = MediaEngine::probe(landscape),
             a = MediaEngine::probe(audio);
        check(v["width"] == 180 && v["height"] == 320 && v["fps"].toDouble() > 0, "rotated source metadata");
        check(l["width"] == 256 && l["height"] == 144 && a["kind"] == "audio",
              "landscape and audio metadata");
        check(v["hasAudio"].toBool() && !l["hasAudio"].toBool() && a["hasAudio"].toBool(), "source audio track metadata");
        v["id"] = "portrait";
        l["id"] = "landscape";
        a["id"] = "music";
        check(MediaEngine::thumbnail(rotated, dir.filePath("thumb.png")), "thumbnail generation");
        auto thumbnail = QImage(dir.filePath("thumb.png"));
        check(thumbnail.height() > thumbnail.width(), "thumbnail rotation");
        auto artwork = MediaEngine::timelineArtwork(rotated, dir.path());
        check(artwork["filmstrip"].toArray().size() == 4, "rotated filmstrip extraction");
        const QString firstTile = QUrl(artwork["filmstrip"].toArray()[0].toString()).toLocalFile();
        QImage tile(firstTile);
        check(!tile.isNull() && tile.height() > tile.width(), "filmstrip URI or transform");
        double waveformPeak = 0;
        for (auto peak : artwork["waveform"].toArray())
            waveformPeak = std::max(waveformPeak, peak.toDouble());
        check(waveformPeak > .06 && waveformPeak < .4, "waveform does not match fixture tone");
        auto modified = QFileInfo(firstTile).lastModified();
        check(MediaEngine::timelineArtwork(rotated, dir.path()) == artwork &&
                  QFileInfo(firstTile).lastModified() == modified,
              "cached timeline artwork should not rewrite frames");
        QString proxy = MediaEngine::makeProxy(rotated, dir.path());
        check(!proxy.isEmpty() && MediaEngine::makeProxy(rotated, dir.path()) == proxy,
              "encoded proxy cache");
        auto proxyMeta = MediaEngine::probe(proxy);
        check(proxyMeta["width"] == v["width"] && proxyMeta["height"] == v["height"] &&
                  proxyMeta["durationMs"] == v["durationMs"],
              "rotated proxy lost display geometry or duration");
        auto pts = [&](const QString &file) {
            return QJsonDocument::fromJson(
                       run("ffprobe",
                           {"-v", "error", "-select_streams", "v:0", "-show_frames", "-show_entries",
                            "frame=key_frame,best_effort_timestamp_time", "-of", "json", file}))
                .object()["frames"]
                .toArray();
        };
        auto originalTimes = pts(rotated), proxyTimes = pts(proxy);
        check(originalTimes.size() == proxyTimes.size(), "proxy dropped VFR samples");
        for (int i = 0; i < originalTimes.size(); ++i) {
            double x = originalTimes.at(i).toObject()["best_effort_timestamp_time"].toString().toDouble();
            double y = proxyTimes.at(i).toObject()["best_effort_timestamp_time"].toString().toDouble();
            check(std::abs(x - y) < .0001 && proxyTimes.at(i).toObject()["key_frame"] == 1,
                  "proxy changed original PTS or random-access frame");
        }
        v["proxyPath"] = proxy;
        QJsonArray clips;
        auto add = [&](QString track, QString asset, int start, int length, int trim, QString text = {}) {
            clips.append(QJsonObject{{"id", QString::number(clips.size())},
                                     {"track", track},
                                     {"assetId", asset},
                                     {"startMs", start},
                                     {"durationMs", length},
                                     {"inMs", trim},
                                     {"text", text}});
        };
        add("video", "portrait", 0, 1000, 1600);
        add("video", "landscape", 1400, 600, 400);
        add("subtitle", {}, 200, 1000, 0, "实拍字幕");
        add("audio", "music", 450, 800, 150);
        add("voice", "music", 1450, 400, 500);
        QJsonObject doc{
            {"width", 180}, {"height", 320}, {"fps", 25}, {"assets", QJsonArray{v, l, a}}, {"clips", clips}};
        MediaEngine engine;
        int updates = 0;
        QString runtimeError;
        QObject::connect(&engine, &MediaEngine::frameChanged, [&] {
            if (!engine.previewFrame().isNull())
                ++updates;
        });
        QObject::connect(&engine, &MediaEngine::mediaError,
                         [&](const QString &text) { runtimeError = text; });
        QElapsedTimer startup;
        startup.start();
        engine.setTimeline(doc);
        waitFor([&] { return updates > 0 || !runtimeError.isEmpty(); });
        check(runtimeError.isEmpty(), runtimeError);
        qint64 firstFrameMs = startup.elapsed();
        auto seekFrame = [&](qint64 ms) {
            int previousUpdates = updates;
            engine.seek(ms);
            auto latency = waitFor([&] { return updates > previousUpdates; });
            check(engine.positionMs() == ms, "paused scrub playhead drift");
            return latency;
        };
        qint64 warmSeek = seekFrame(400);
        auto preview = engine.previewFrame().copy();
        auto source = frameAt(rotated, 2.0, {180, 320});
        double error = difference(preview, source, true);
        qInfo() << "rotated source vs preview mean channel error" << error;
        check(error < 12, "rotated video orientation, color or framing differs");
        check(qGray(preview.pixel(90, 160)) > 230, "long-GOP seek missed the source timestamp marker");
        auto before = engine.previewFrame().cacheKey();
        doc["name"] = "新名称";
        engine.setTimeline(doc);
        check(engine.positionMs() == 400 && before == engine.previewFrame().cacheKey(),
              "renaming rebuilt the native player");
        auto edited = doc;
        auto editedClips = clips;
        auto caption = editedClips.at(2).toObject();
        caption["text"] = "即时更新字幕";
        editedClips.replace(2, caption);
        edited["clips"] = editedClips;
        const auto decodedVideo = engine.nativePreviewBuffer();
        engine.setTimeline(edited, true);
        check(engine.positionMs() == 400 && engine.nativePreviewBuffer() == decodedVideo &&
                  !engine.previewFrame().isNull() && engine.previewFrame().cacheKey() != before,
              "editing captions did not update the paused frame in place");
        engine.setTimeline(doc, true);
        auto graded = doc;
        auto gradedClips = clips;
        auto basePicture = gradedClips.first().toObject();
        basePicture["opacity"] = .35;
        gradedClips.replace(0, basePicture);
        graded["clips"] = gradedClips;
        engine.setTimeline(graded);
        check(!engine.previewFrame().isNull() && engine.positionMs() == 400,
              "changing a visual effect cleared the paused preview or moved the playhead");
        waitFor([&] { return qGray(engine.previewFrame().pixel(90, 160)) < 210; });
        engine.setTimeline(doc);
        waitFor([&] { return qGray(engine.previewFrame().pixel(90, 160)) > 230; });
        qint64 otherSeek = seekFrame(1600);
        auto widePreview = engine.previewFrame().copy();
        auto wideSource = frameAt(landscape, .6, {180, 320});
        check(difference(widePreview, wideSource) < 14,
              "landscape source failed aspect fit or original trim");
        seekFrame(1080);
        auto gap = engine.previewFrame().copy();
        int white = 0;
        for (int y = 0; y < gap.height(); ++y)
            for (int x = 0; x < gap.width(); ++x) {
                if (qGray(gap.pixel(x, y)) > 160) {
                    ++white;
                    check(y > gap.height() * 3 / 4, "gap contains non-caption pixels");
                }
            }
        check(white > 20, "subtitle missing inside video gap");
        const auto framesBeforePlayback = updates;
        engine.playPause();
        qint64 playback = waitFor([&] { return engine.positionMs() >= 1300; });
        engine.playPause();
        check(!engine.playing(), "pause did not stop playback");
        check(updates >= framesBeforePlayback + 2, "playback clock moved without delivering preview frames");
        qInfo() << "Native media benchmark, ms: setTimeline to first decoded frame" << firstFrameMs
                << ", paused seek to same-source frame" << warmSeek << ", paused seek across source"
                << otherSeek << ", play until timeline advanced 220 ms" << playback;
        QString result, message;
        int completions = 0;
        QObject::connect(&engine, &MediaEngine::exportFinished, [&](QString path, QString err) {
            result = path;
            message = err;
            ++completions;
        });
        engine.exportProject(doc, dir.filePath("export.mp4"));
        waitFor([&] { return completions == 1; });
        check(result == output && message.isEmpty(), message);
        auto streams =
            QJsonDocument::fromJson(run("ffprobe", {"-v", "error", "-show_streams", "-of", "json", output}))
                .object()["streams"]
                .toArray();
        bool h264 = false, aac = false;
        for (auto entry : streams) {
            auto s = entry.toObject();
            if (s["codec_name"] == "h264")
                h264 = s["width"] == 180 && s["height"] == 320 && s["avg_frame_rate"] == "25/1" &&
                       std::abs(s["duration"].toString().toDouble() - 2) < .01;
            if (s["codec_name"] == "aac")
                aac = true;
        }
        check(h264 && aac, "output codec, geometry, fps or duration mismatch");
        check(difference(gap, frameAt(output, 1.08)) < 8, "exported caption differs from preview");
        check(difference(widePreview, frameAt(output, 1.6)) < 12,
              "exported visual framing differs from preview");
        QByteArray pcm = ff({"-i", output, "-vn", "-ac", "1", "-ar", "48000", "-f", "f32le", "-"});
        check(tone(pcm, .22, 220) > .04 && tone(pcm, .22, 770) < .005,
              "source audio missing or premature music");
        check(tone(pcm, .55, 220) > .04 && tone(pcm, .55, 770) > .04, "simultaneous source and music mix");
        check(tone(pcm, 1.5, 770) > .04, "voice track missing");
        QFile existing(output);
        check(existing.open(QIODevice::ReadOnly), "cannot read export");
        auto originalBytes = existing.readAll();
        existing.close();
        engine.exportProject(doc, output);
        check(completions == 2 && !message.isEmpty(), "accepted existing export destination");
        check(existing.open(QIODevice::ReadOnly) && existing.readAll() == originalBytes,
              "existing export overwritten");
        QString cancelled = dir.filePath("cancelled.mp4");
        engine.exportProject(doc, cancelled);
        engine.cancelExport();
        waitFor([&] { return completions == 3; });
        check(!message.isEmpty() && !QFileInfo::exists(cancelled), "cancelled export left destination");
        check(QDir(dir.path()).entryList({"*.mp4"}, QDir::Hidden | QDir::Files).filter(".ant-").isEmpty(),
              "staging file remained after cancellation");
        QString contested = dir.filePath("contested.mp4");
        engine.exportProject(doc, contested);
        QFile newcomer(contested);
        check(newcomer.open(QIODevice::WriteOnly | QIODevice::NewOnly), "conflict fixture");
        newcomer.write("created by another process");
        newcomer.close();
        waitFor([&] { return completions == 4; });
        check(!message.isEmpty() && newcomer.open(QIODevice::ReadOnly) &&
                  newcomer.readAll() == "created by another process",
              "late destination race overwrote file");

        auto detail = doc;
        detail["width"] = 3840;
        detail["height"] = 2160;
        auto picture = clips.at(1).toObject();
        picture["startMs"] = 0;
        picture["durationMs"] = 400;
        auto title = clips.at(2).toObject();
        title["startMs"] = 0;
        title["durationMs"] = 400;
        detail["clips"] = QJsonArray{picture, title};
        engine.setTimeline(detail);
        engine.seek(200);
        waitFor([&] { return engine.previewSize() == QSize(1920, 1080); });
        auto working = engine.previewFrame().copy();
        auto fourK = dir.filePath("4k.mp4");
        engine.exportProject(detail, fourK);
        waitFor([&] { return completions == 5; });
        check(message.isEmpty(), message);
        auto full = MediaEngine::probe(fourK);
        check(full["width"] == 3840 && full["height"] == 2160, "editing proxy reduced export quality");
        check(difference(working, frameAt(fourK, .2, {1920, 1080})) < 12,
              "4K export/caption diverged from smaller edit canvas");

        QString longAudio = dir.filePath("long.wav");
        ff({"-f", "lavfi", "-i", "sine=frequency=330:duration=40", "-af", "volume=0:enable='lt(t,20)'", "-ar",
            "8000", longAudio});
        auto sparse = MediaEngine::timelineArtwork(longAudio, dir.path())["waveform"].toArray();
        check(sparse.size() == 64 && sparse.at(10).toDouble() < .005 && sparse.at(54).toDouble() > .05,
              "sparse waveform windows must represent their positions in long files");
        auto effectsDoc = doc;
        auto effected = clips.first().toObject();
        effected["look"] = QJsonObject{{"preset", "mono"}, {"contrast", 1.1}};
        effected["fadeInMs"] = 400;
        effected["fadeOutMs"] = 200;
        effectsDoc["clips"] = QJsonArray{effected};
        engine.setTimeline(effectsDoc);
        seekFrame(400);
        auto mono = engine.previewFrame().copy();
        QColor center = mono.pixelColor(36, 40);
        check(std::max({center.red(), center.green(), center.blue()}) -
                      std::min({center.red(), center.green(), center.blue()}) <
                  5,
              "monochrome effect not applied");
        seekFrame(0);
        auto black = engine.previewFrame().copy();
        check(qGray(black.pixel(60, 80)) < 5, "visual fade did not start at black");
        QString effectFile = dir.filePath("effects.mp4");
        engine.exportProject(effectsDoc, effectFile);
        waitFor([&] { return completions == 6; });
        check(message.isEmpty(), message);
        check(difference(mono, frameAt(effectFile, .4)) < 12, "exported color effect differs from preview");
        auto fadedPcm = ff({"-i", effectFile, "-vn", "-ac", "1", "-ar", "48000", "-f", "f32le", "-"});
        check(tone(fadedPcm, .02, 220) < tone(fadedPcm, .5, 220) * .45 &&
                  tone(fadedPcm, .88, 220) < tone(fadedPcm, .5, 220) * .8,
              "original audio fade envelope missing");
        auto adjusted = clips.first().toObject();
        adjusted["durationMs"] = 2000;
        adjusted["inMs"] = 0;
        adjusted["sourceDurationMs"] = 4000;
        adjusted["speed"] = 2;
        adjusted["scaleX"] = .6;
        adjusted["scaleY"] = .6;
        adjusted["positionX"] = 30;
        adjusted["rotation"] = 90;
        adjusted["flipX"] = true;
        adjusted["opacity"] = .75;
        adjusted["temperature"] = 40;
        adjusted["highlights"] = -20;
        adjusted["sharpness"] = 50;
        adjusted["volume"] = 2;
        adjusted["audioFadeInMs"] = 800;
        effectsDoc["clips"] = QJsonArray{adjusted};
        engine.setTimeline(effectsDoc);
        seekFrame(1000);
        auto transformed = engine.previewFrame().copy();
        check(qGray(transformed.pixel(120, 160)) > 120 && qGray(transformed.pixel(20, 40)) < 4,
              "retimed white source marker or rotated bounds missing");
        QString retimed = dir.filePath("retimed.mp4");
        engine.exportProject(effectsDoc, retimed);
        waitFor([&] { return completions == 7; });
        check(message.isEmpty(), message);
        check(MediaEngine::probe(retimed)["durationMs"].toInteger() == 2000,
              "incorrect retimed output duration");
        check(difference(transformed, frameAt(retimed, 1)) < 10,
              "adjusted preview and retimed export differ");
        auto retimedPcm = ff({"-i", retimed, "-vn", "-ac", "1", "-ar", "48000", "-f", "f32le", "-"});
        auto rawPcm = ff({"-i", rotated, "-vn", "-ac", "1", "-ar", "48000", "-f", "f32le", "-"});
        double boosted = tone(retimedPcm, 1.3, 220), rawTone = tone(rawPcm, 1.3, 220);
        qInfo() << "2x speed output (ms), +6 dB measured gain, preview/export pixel error"
                << MediaEngine::probe(retimed)["durationMs"] << boosted / rawTone
                << difference(transformed, frameAt(retimed, 1));
        check(boosted > 1.6 * rawTone && boosted < 2.4 * rawTone &&
                  tone(retimedPcm, .03, 220) < boosted * .35,
              "retiming lost pitch, gain or independent audio fade");
        auto disabledVideo = adjusted;
        disabledVideo["disabled"] = true;
        auto disabledCaption = clips.at(2).toObject();
        disabledCaption["disabled"] = true;
        auto disabledSound = adjusted;
        disabledSound["track"] = "audio";
        disabledSound["disabled"] = true;
        auto enabledSound = QJsonObject{{"id","enabled"},{"track","audio"},{"assetId","music"},
                                        {"startMs",0},{"durationMs",1200},{"inMs",0}};
        effectsDoc["clips"] = QJsonArray{disabledVideo,disabledCaption,disabledSound,enabledSound};
        engine.setTimeline(effectsDoc);
        seekFrame(1000);
        auto disabledPreview = engine.previewFrame().copy();
        QImage empty(disabledPreview.size(),QImage::Format_RGB32);
        empty.fill(Qt::black);
        check(difference(disabledPreview,empty)<1,"disabled clip or subtitle visible in preview");
        QString disabledExport = dir.filePath("disabled.mp4");
        engine.exportProject(effectsDoc,disabledExport);
        waitFor([&] { return completions == 8; });
        check(message.isEmpty(),message);
        check(MediaEngine::probe(disabledExport)["durationMs"].toInteger()==2000 &&
              difference(frameAt(disabledExport,1.7),empty)<1 && difference(frameAt(disabledExport,.5),empty)<1,
              "disabled trailing clip shortened export or leaked picture/caption");
        auto disabledPCM=ff({"-i",disabledExport,"-vn","-ac","1","-ar","48000","-f","f32le","-"});
        check(tone(disabledPCM,.4,220)<.001 && tone(disabledPCM,.4,770)>.05,
              "disabled audio leaked or muted another track");
        // Test each clip in one export with independent tone measurements and a silent tail.
        const auto fxSource = dir.filePath("fx-source.wav");
        ff({"-f", "lavfi", "-i",
            "aevalsrc=if(lt(t\\,0.48)\\,0.14*sin(2*PI*400*t)+0.06*sin(2*PI*4000*t)+0.04*sin(2*PI*80*t)\\,0):s=48000:d=1",
            fxSource});
        auto fxAsset = MediaEngine::probe(fxSource);
        fxAsset["id"] = "fx";
        QJsonArray fxClips;
        auto fxClip = [&](QString timbre, QJsonArray fx = {}) {
            fxClips.append(QJsonObject{{"id", QString::number(fxClips.size())}, {"track", "audio"},
                {"assetId", "fx"}, {"startMs", fxClips.size() * 1000}, {"durationMs", 1000},
                {"audioTimbre", timbre}, {"audioEffects", fx}});
        };
        fxClip("original");
        fxClip("deep");
        fxClip("chipmunk");
        fxClip("robot");
        fxClip("original", {"echo"});
        fxClip("original", {"room"});
        fxClip("original", {"phone"});
        fxClip("original", {"tremolo"});
        fxClip("original", {"underwater"});
        fxClip("robot", {"echo", "underwater"});
        auto shortEcho = fxClips.at(4).toObject();
        shortEcho["id"] = "cut-echo";
        shortEcho["startMs"] = 10000;
        shortEcho["durationMs"] = 480;
        fxClips.append(shortEcho);
        fxClips.append(QJsonObject{{"id", "silence"}, {"track", "audio"}, {"assetId", "fx"},
                                   {"startMs", 10480}, {"inMs", 480}, {"durationMs", 520}});
        QJsonObject fxDoc{{"width", 96}, {"height", 64}, {"fps", 25},
                          {"assets", QJsonArray{fxAsset}}, {"clips", fxClips}};
        engine.setTimeline(fxDoc);
        engine.seek(3000);
        engine.playPause();
        waitFor([&] { return engine.positionMs() > 3200 || !runtimeError.isEmpty(); });
        engine.stop();
        check(runtimeError.isEmpty(), runtimeError);
        const auto fxOutput = dir.filePath("sound-effects.mp4");
        engine.exportProject(fxDoc, fxOutput);
        waitFor([&] { return completions == 9; });
        check(message.isEmpty(), message);
        const auto fxPcm = ff({"-i", fxOutput, "-vn", "-ac", "1", "-ar", "48000", "-f", "f32le", "-"});
        const double plain = tone(fxPcm, .16, 400);
        check(plain > .08 && tone(fxPcm, 1.16, 317.48) > .08 && tone(fxPcm, 2.16, 565.69) > .08,
              "duration-preserving pitch change lost its expected spectral peak");
        check(tone(fxPcm, 3.16, 442) > .035 && tone(fxPcm, 3.16, 400) < .06,
              "robot modulation sideband missing");
        check(tone(fxPcm, .55, 400) < .002 && tone(fxPcm, 4.55, 400) > .035 && tone(fxPcm, 5.50, 400) > .002,
              "delay or room reverb missing from silent tail");
        check(tone(fxPcm, 6.16, 80) / tone(fxPcm, 6.16, 400) < .18 && tone(fxPcm, 6.16, 400) > .08,
              "telephone filter failed to attenuate bass");
        double tremoloLow = 1, tremoloHigh = 0;
        for (int i = 0; i < 18; ++i) {
            const double level = tone(fxPcm, 7.10 + .01 * i, 400);
            tremoloLow = std::min(tremoloLow, level);
            tremoloHigh = std::max(tremoloHigh, level);
        }
        check(tremoloHigh > 1.4 * tremoloLow, "tremolo depth missing");
        check(tone(fxPcm, 8.16, 4000) < .005 && tone(fxPcm, 8.16, 400) > .055,
              "underwater filter failed to attenuate high frequencies");
        check(tone(fxPcm, 9.55, 442) > .004 && tone(fxPcm, 9.55, 4042) < .002,
              "combined timbre, filter and delay missing from export");
        check(MediaEngine::probe(fxOutput)["durationMs"].toInteger() == 11000, "effects changed edit duration");
        check(tone(fxPcm, 10.55, 400) < .001, "trimmed echo spilled into the following gap");
        qInfo() << "Audio FX exported: deep/bright pitch and robot sideband amplitudes"
                << tone(fxPcm, 1.16, 317.48) << tone(fxPcm, 2.16, 565.69) << tone(fxPcm, 3.16, 442)
                << "echo/reverb tail amplitudes" << tone(fxPcm, 4.55, 400) << tone(fxPcm, 5.50, 400);
        // Phone/screen captures can have a leading blank MP4 edit-list entry.
        // The editor must show a real first picture and reject delayed frames when
        // a user scrubs before AVPlayer has completed its initial positioning.
        auto delayedPath = dir.filePath("delayed.mp4");
        ff({"-i", landscape, "-map", "0:v", "-c", "copy", "-output_ts_offset", "0.033", delayedPath});
        auto delayed = MediaEngine::probe(delayedPath);
        delayed["id"] = "delayed";
        auto testClip = QJsonObject{{"id", "delayedClip"}, {"track", "video"}, {"assetId", "delayed"},
                                    {"startMs", 0},        {"inMs", 0},        {"durationMs", 1900}};
        QJsonObject early{{"width", 256},
                          {"height", 144},
                          {"fps", 25},
                          {"assets", QJsonArray{delayed}},
                          {"clips", QJsonArray{testClip}}};
        MediaEngine cold;
        cold.setTimeline(early);
        waitFor([&] { return !cold.previewFrame().isNull(); });
        check(difference(cold.previewFrame(), frameAt(landscape, 0)) < 12,
              "container lead-in painted empty frame");
        MediaEngine rushing;
        rushing.setTimeline(early);
        rushing.seek(60);
        rushing.seek(1033);
        waitFor([&] { return !rushing.previewFrame().isNull(); });
        auto expected = frameAt(landscape, 1);
        check(difference(rushing.previewFrame(), expected) < 12, "first cold scrub returned previous frame");
        QElapsedTimer settle;
        settle.start();
        waitFor([&] { return settle.elapsed() > 250; });
        check(difference(rushing.previewFrame(), expected) < 12, "late initial seek replaced accurate frame");
        MediaEngine hover;
        auto hoverDoc = doc;
        hoverDoc["clips"] = QJsonArray{clips.first()};
        hover.setTimeline(hoverDoc);
        waitFor([&] { return !hover.previewFrame().isNull(); });
        auto parked = hover.previewFrame().copy();
        int readyCount = 0;
        qint64 shown = -1;
        QObject::connect(&hover, &MediaEngine::hoverFrameReady, [&](qint64 ms) {
            ++readyCount;
            shown = ms;
        });
        QElapsedTimer hoverWatch;
        hoverWatch.start();
        for (int i = 0; i <= 400; ++i)
            hover.hoverPreview(i);
        waitFor([&] { return shown == 400; });
        auto hoverLatency = hoverWatch.elapsed();
        check(readyCount == 1 && hover.positionMs() == 0 && qGray(hover.previewFrame().pixel(90, 160)) > 230,
              "hover coalescing, source time or parked playhead incorrect");
        for (int i = 0; i < 40; ++i)
            hover.hoverPreview(401);
        QElapsedTimer idle;
        idle.start();
        waitFor([&] { return idle.elapsed() >= 100; });
        check(readyCount == 1, "same-frame hover triggered redundant decode");
        hoverWatch.restart();
        hover.clearHoverPreview();
        check(difference(parked, hover.previewFrame()) == 0 && hover.positionMs() == 0,
              "hover did not restore original frame");
        qInfo() << "hover 441 requests (401 burst, 40 repeated), output frames" << readyCount
                << "latest target latency ms" << hoverLatency << "restore ms" << hoverWatch.elapsed();
        int beforeMotion = readyCount;
        for (int i = 0; i < 60; ++i) {
            hover.hoverPreview(100 + i * 10);
            QCoreApplication::processEvents(QEventLoop::AllEvents, 5);
            QThread::msleep(6);
        }
        hoverWatch.restart();
        waitFor([&] { return shown == 680; });
        qInfo() << "moving hover: 60 requests every ~6ms, decoded frames" << readyCount - beforeMotion
                << "final target ms after last request" << hoverWatch.elapsed();
        check(readyCount - beforeMotion < 30 && hover.positionMs() == 0,
              "moving hover built a decoder backlog");
        hover.clearHoverPreview();
        auto beforeRepeat = readyCount;
        hover.hoverPreview(680);
        check(readyCount == beforeRepeat + 1 && shown == 680 && hover.positionMs() == 0,
              "returning to a recent hover frame should use the immediate in-memory result");
        hover.hoverPreview(600);
        auto beforePlay = readyCount;
        hover.playPause();
        hover.hoverPreview(850);
        QElapsedTimer hoverPlay;
        hoverPlay.start();
        waitFor([&] { return hoverPlay.elapsed() > 150; });
        check(readyCount == beforePlay && hover.playing(), "hover interrupted playback");
        hover.stop();
        // Spectrally compare a real video before detachment, after it, and with its detached sound muted.
        auto detachedDoc = doc;
        Edit::apply(detachedDoc, "detachAudio", {{"clipId", clips[0].toObject()["id"]}});
        auto render = [&](const QJsonObject &draft, const QString &name) {
            auto path = dir.filePath(name + ".mp4");
            const int next = completions + 1;
            engine.exportProject(draft, path);
            waitFor([&] { return completions == next; });
            check(message.isEmpty(), message);
            return path;
        };
        auto spectrum = [&](const QString &name) {
            return ff({"-i", render(detachedDoc, name), "-vn", "-ac", "1", "-ar", "48000", "-f", "f32le", "-"});
        };
        const auto once = spectrum("detached");
        check(std::abs(tone(once,.55,220) / tone(pcm,.55,220) - 1) < .06, "detached video audio was doubled or lost");
        Edit::apply(detachedDoc, "volume", {{"clipId",detachedDoc["clips"].toArray().last().toObject()["id"]},{"volume",0}});
        const auto muted = spectrum("detached-muted");
        check(tone(muted,.55,220)<.001 && tone(muted,.55,770)>.04, "muted detached audio leaked into output");
        // Two cues on a blank canvas test alignment, spacing, preview composition and export pixels together.
        QJsonObject styled = doc;
        QJsonObject cue{{"id","s"},{"track","subtitle"},{"text","AI\nAI"},{"startMs",0},{"durationMs",850},
                        {"fontFamily","Helvetica"},{"italic",true},{"underline",true},{"fontSize",22},{"color","#ffe000"},
                        {"letterSpacing",3},{"lineSpacing",12},{"verticalAlign","top"},{"horizontalAlign","left"},{"backplate",false}};
        auto right = cue;
        right["id"] = "t"; right["startMs"] = 850; right["horizontalAlign"] = "right";
        styled["clips"] = QJsonArray{cue,right};
        const auto styledOut = render(styled, "caption-layout");
        auto inkStats = [&](const QImage &image) {
            QRect ink;
            QSet<int> lines;
            for (int y=0; y<image.height(); ++y) for (int x=0; x<image.width(); ++x) {
                const auto pixel = image.pixelColor(x,y);
                if (pixel.red()>140 && pixel.green()>110 && pixel.blue()<95) {
                    ink = ink.united(QRect(x,y,1,1)); lines.insert(y);
                }
            }
            return qMakePair(ink, int(lines.size()));
        };
        auto leftInk = inkStats(frameAt(styledOut,.25)), rightInk = inkStats(frameAt(styledOut,1.1));
        check(leftInk.first.width()>12 && leftInk.first.center().x()<65 && rightInk.first.center().x()>115 &&
              leftInk.first.height()>leftInk.second+7, "two-line caption alignment or line spacing lost during export");
        engine.setTimeline(styled);
        seekFrame(1100);
        check(std::abs(inkStats(engine.previewFrame()).first.center().x() - rightInk.first.center().x()) < 3,
              "caption preview alignment differs from exported pixels");
        MediaEngine stickerFileReader;
        QString stickerFile;
        int stickerFileFrames = 0;
        QObject::connect(&stickerFileReader, &MediaEngine::frameChanged, &stickerFileReader, [&] {
            if (!stickerFileReader.previewFrame().isNull()) ++stickerFileFrames;
        });
        verifyStickerFrames(dir.filePath("stickers.mp4"), check,
                            [](const auto &ready) { waitFor(ready); },
                            [&](const QString &path, double position) {
            if (stickerFile != path) {
                stickerFile = path;
                auto asset = MediaEngine::probe(path);
                asset["id"] = "encoded-sticker";
                asset["path"] = path;
                const QJsonObject clip{{"assetId", "encoded-sticker"}, {"track", "video"},
                                       {"startMs", 0}, {"durationMs", asset["durationMs"]}};
                const QJsonObject document{{"width", 320}, {"height", 180}, {"fps", 25},
                                           {"assets", QJsonArray{asset}}, {"clips", QJsonArray{clip}}};
                stickerFileReader.setTimeline(document);
            }
            const auto previous = stickerFileFrames;
            stickerFileReader.seek(qRound64(position * 1000));
            waitFor([&] { return stickerFileFrames > previous; });
            return stickerFileReader.previewFrame().copy();
        });
        auto film = doc;
        auto withTail = clips;
        withTail.append(QJsonObject{{"id", "lateMusic"}, {"assetId", "music"}, {"track", "audio"},
                                   {"startMs", 1700}, {"inMs", 0}, {"durationMs", 900}});
        withTail.append(QJsonObject{{"id", "lateCaption"}, {"track", "subtitle"}, {"text", "不应导出"},
                                   {"startMs", 2050}, {"durationMs", 1200}});
        film["clips"] = withTail;
        film["exportRange"] = QJsonObject{{"inMs", 0}, {"outMs", 4000}};
        const auto boundedFile = dir.filePath("bounded-tail.mp4");
        const auto expectedCompletion = completions + 1;
        engine.exportProject(film, boundedFile);
        waitFor([&] { return completions == expectedCompletion; });
        check(message.isEmpty() && result == boundedFile, message);
        const auto bounded = MediaEngine::probe(boundedFile);
        check(bounded["hasAudio"].toBool() && qAbs(bounded["durationMs"].toInteger() - 2000) < 40,
              "a trailing element extended the export beyond the final picture");
        qInfo() << "Native media smoke passed";
        return 0;
    } catch (const std::exception &failure) {
        qCritical() << failure.what();
        return 1;
    }
}
