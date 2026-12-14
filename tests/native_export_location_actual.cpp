// Generated, impossible-place fixtures only. No input path argument, no raw
// tag values, file names, argv or tool stderr in test diagnostics.
#include "core/edits.h"
#include "media/mediaengine.h"
#ifdef Q_OS_WIN
#include "core/store.h"
#include "studio.h"
#include <QDir>
#endif
#include <QColorSpace>
#include <QCryptographicHash>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QProcess>
#include <QTemporaryDir>
#include <QThread>
#include <QUrl>
#include <QtEndian>
#include <cmath>
#include <cstdio>
#include <QStringList>

namespace {
constexpr int W = 192, H = 320, Fps = 25, Rate = 48000, Tone = 523;
constexpr qsizetype Frame = W * H * 3;
struct TestFailure { const char *reason; };
void expect(bool ok, const char *why) {
    if (!ok) throw TestFailure{why};
}
QByteArray invoke(const QString &tool, QStringList args) {
    QProcess worker;
    worker.setStandardErrorFile(QProcess::nullDevice());
    worker.start(tool, args);
    expect(worker.waitForStarted(), "fixture tool unavailable");
    if (!worker.waitForFinished(45000)) {
        worker.kill();
        worker.waitForFinished();
        throw TestFailure{"fixture tool timeout"};
    }
    expect(worker.exitStatus() == QProcess::NormalExit && !worker.exitCode(), "fixture tool failed");
    return worker.readAllStandardOutput();
}
QByteArray ff(QStringList args) {
    return invoke("ffmpeg", QStringList{"-nostdin", "-v", "error"} + args);
}
QByteArray digest(const QString &path) {
    QFile f(path);
    QCryptographicHash hash(QCryptographicHash::Sha256);
    expect(f.open(QIODevice::ReadOnly) && hash.addData(&f), "fixture hash");
    return hash.result();
}
bool sensitiveKey(const QString &key) {
    const auto k = key.toLower();
    return k.contains("location") || k.contains("gps") || k.contains("latitude") ||
           k.contains("longitude") || k == "loci" || k.endsWith("xyz");
}
enum class Kind { LociControl, MdtaControl, Proxy, Export };
void inspect(const QString &path, Kind kind) {
    const auto data = invoke("ffprobe", {"-v", "error", "-show_entries",
        "format=duration:format_tags:stream=codec_type,codec_name,width,height:stream_tags:"
        "stream_side_data=rotation:chapter=id:chapter_tags", "-of", "json", path});
    const auto doc = QJsonDocument::fromJson(data).object();
    const auto format = doc.value("format").toObject();
    const auto tags = format.value("tags").toObject();
    const auto streams = doc.value("streams").toArray();
    const auto chapters = doc.value("chapters").toArray();
    expect(!format.isEmpty() && !streams.isEmpty(), "probe produced no structured media");
    if (kind == Kind::MdtaControl) {
        expect(tags.contains("com.apple.quicktime.location.ISO6709") && tags.contains("GPSLatitude") &&
               data.contains("ANTCUT_PRIVATE_MDTA"), "mdta positive control missing");
        return;
    }
    if (kind == Kind::LociControl) {
        expect(tags.contains("location") && tags.contains("location-eng") &&
               data.contains("ANTCUT_PRIVATE_PLACE") && data.contains("ANTCUT_PRIVATE_TRACK") &&
               !chapters.isEmpty(), "positive fixture not represented by this muxer");
        return;
    }
    expect(chapters.isEmpty() && !data.contains("ANTCUT_PRIVATE_"), "source chapter or private sentinel copied");
    for (const auto &k : tags.keys()) expect(!sensitiveKey(k), "inherited container tag");
    int video = 0, audio = 0;
    for (const auto &entry : streams) {
        const auto stream = entry.toObject();
        for (const auto &k : stream.value("tags").toObject().keys())
            expect(!sensitiveKey(k), "inherited stream tag");
        if (stream.value("codec_type") == "video") {
            ++video;
            expect(stream.value("codec_name") == "h264", "unexpected picture codec");
        } else if (stream.value("codec_type") == "audio") {
            ++audio;
            expect(stream.value("codec_name") == "aac", "unexpected sound codec");
        } else throw TestFailure{"unexpected extra stream"};
    }
    expect(video == 1 && audio == (kind == Kind::Proxy ? 0 : 1), "wrong output stream layout");
}
#ifdef Q_OS_WIN
void recoverProxyQueue(const QString &library, const QString &tagged, const QString &alternate) {
    const auto cache = library + "/proxies";
    const auto now = MediaEngine::proxyFilePath(tagged, cache);
    auto legacy = MediaEngine::proxyFilePath(alternate, cache);
    expect(now.contains("/proxy-windows-v2/") && legacy.contains("/proxy-windows-v2/"), "wrong cache version");
    legacy.replace("/proxy-windows-v2/", "/proxy-windows-v1/");
    const auto other = MediaEngine::proxyFilePath(alternate, cache);
    const auto foreign = MediaEngine::proxyFilePath(alternate, library + "/other-root");
    const auto shadow = now + ".wrong-key";
    const QJsonObject current{{"target", now}, {"source", tagged}};
    const QJsonObject orphan{{"target", foreign}, {"source", alternate}};
    const QJsonObject old{{"target", legacy}, {"source", alternate}};
    expect(QDir().mkpath(QFileInfo(legacy).absolutePath()) && QFile::copy(tagged, legacy), "old fixture");
    const auto original = digest(legacy);
    {
        Store previous(library);
        previous.put("pendingPreviewProxies", legacy, old);
        previous.put("pendingPreviewProxies", now, current);
        previous.put("pendingPreviewProxies", shadow, old);
        previous.put("pendingPreviewProxies", foreign, orphan);
    }
    int starts = 0;
    bool wrong = false;
    MediaEngine media;
    Studio studio(library, &media);
    Store db(library);
    QObject::connect(&studio, &Studio::proxyEncodingChanged, &studio, [&] {
        const auto active = studio.proxyEncoding();
        if (!active.isEmpty()) {
            ++starts;
            wrong |= active.value("source").toString() != tagged;
        }
    });
    studio.resumeAfterOpen();
    expect(db.get("pendingPreviewProxies", legacy).isEmpty() &&
           db.get("pendingPreviewProxies", now) == current &&
           db.get("pendingPreviewProxies", shadow) == old &&
           db.get("pendingPreviewProxies", foreign) == orphan, "queue recovery ownership");
    QElapsedTimer wait;
    wait.start();
    while (db.get("readyPreviewProxies", now).isEmpty() && wait.elapsed() < 40000) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
        QThread::msleep(10);
    }
    expect(!wrong && starts > 0 && !db.get("readyPreviewProxies", now).isEmpty() &&
           db.count("pendingPreviewProxies") == 2 && db.get("pendingPreviewProxies", now).isEmpty() &&
           db.get("pendingPreviewProxies", shadow) == old && db.get("pendingPreviewProxies", foreign) == orphan,
           "unexpected pending proxy replay");
    expect(!QFileInfo::exists(other) && !QFileInfo::exists(foreign) && original == digest(legacy),
           "obsolete proxy unexpectedly decoded, re-keyed or removed");
    inspect(now, Kind::Proxy);
}
#endif
void checkImage(const QString &path) {
    const QImage image(path);
    expect(!image.isNull() && image.height() > image.width(), "preview orientation");
    for (const auto &k : image.textKeys()) expect(!sensitiveKey(k), "preview retained a source tag");
}
QByteArray pixels(const QString &path, int frames) {
    const auto raw = ff({"-i", path, "-map", "0:v:0", "-fps_mode", "passthrough", "-pix_fmt", "rgb24",
                         "-f", "rawvideo", "pipe:1"});
    expect(raw.size() == frames * Frame, "unexpected decoded frame count");
    return raw;
}
void samplePicture(const QByteArray &a, int at, const QByteArray &ref, int refAt) {
    for (int y : {H/4, H*3/4}) {
        const auto pixel = (y * W + W/2) * 3;
        for (int c = 0; c < 3; ++c)
            expect(std::abs(int(uchar(a[at * Frame + pixel + c])) - int(uchar(ref[refAt * Frame + pixel + c]))) < 45,
                   "rotation, colour or edit timing changed");
    }
}
int white(const QByteArray &a, int at) {
    int count = 0;
    for (qsizetype n = at * Frame; n < (at + 1) * Frame; n += 3)
        if (uchar(a[n]) > 190 && uchar(a[n+1]) > 190 && uchar(a[n+2]) > 190) ++count;
    return count;
}
void render(const QJsonObject &doc, const QString &out, int frames, const QByteArray &reference, int first) {
    const auto original = doc;
    bool done = false, success = false;
    MediaEngine engine;
    QObject::connect(&engine, &MediaEngine::exportFinished, &engine, [&](const QString &path, const QString &error) {
        done = true;
        success = path == QFileInfo(out).absoluteFilePath() && error.isEmpty();
    });
    engine.exportProject(doc, out);
    QElapsedTimer timer;
    timer.start();
    while (!done && timer.elapsed() < 60000) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
        QThread::msleep(2);
    }
    expect(done && success && doc == original, "native render or editable snapshot");
    inspect(out, Kind::Export);
    const auto raw = pixels(out, frames);
    const auto meta = MediaEngine::probe(out);
    expect(meta.value("width") == W && meta.value("height") == H && meta.value("hasAudio") == true,
           "display geometry or original sound track missing");
    samplePicture(raw, 2, reference, first + 2);
    samplePicture(raw, frames - 3, reference, first + frames - 3);
    expect(white(raw, 18 - first) > 12 && white(raw, frames - 3) < 8, "authored caption or its timing changed");
    const auto pcm = ff({"-i", out, "-map", "0:a:0", "-ac", "1", "-ar", "48000", "-f", "s16le", "pipe:1"});
    const auto samples = frames * Rate / Fps;
    expect(pcm.size() / 2 >= samples - 2 && pcm.size() / 2 <= samples + 1024, "PCM length");
    double x = 0, y = 0;
    for (int n = 0; n < Rate/2; ++n) {
        const double value = qFromLittleEndian<qint16>(pcm.constData() + 2 * (n + Rate/4)) / 32768.;
        const double phase = 2 * std::acos(-1.) * Tone * n / Rate;
        x += std::sin(phase) * value;
        y += std::cos(phase) * value;
    }
    expect(std::hypot(x,y) / (Rate/2) > .025, "original tone lost");
}
} // namespace

int main(int argc, char **argv) {
    if (argc != 1) return 2;
    QGuiApplication app(argc, argv);
    try {
        QTemporaryDir root;
        expect(root.isValid(), "scratch unavailable");
        const auto clean = root.filePath("clean.mp4"), tagged = root.filePath("synthetic.mp4");
#ifdef Q_OS_WIN
        const auto encoder = "libopenh264";
#else
        const auto encoder = "libx264";
#endif
        ff({"-f","lavfi","-i","color=blue:s=320x192:r=25:d=2",
            "-f","lavfi","-i","sine=frequency=523:sample_rate=48000:duration=2",
            "-vf","drawbox=x=0:y=0:w=iw/2:h=ih:color=red:t=fill,"
                  "drawbox=x=iw/2:y=0:w=iw/2:h=ih:color=yellow:t=fill:enable='gte(t,1)'",
            "-threads","1","-c:v",encoder,"-pix_fmt","yuv420p","-color_primaries","bt709",
            "-color_trc","bt709","-colorspace","bt709","-c:a","aac","-shortest",clean});
        QFile chapters(root.filePath("chapters.ffmeta"));
        const QByteArray body = ";FFMETADATA1\n[CHAPTER]\nTIMEBASE=1/1000\nSTART=0\nEND=2000\ntitle=ANTCUT_PRIVATE_CHAPTER\n";
        expect(chapters.open(QIODevice::WriteOnly | QIODevice::NewOnly) &&
               chapters.write(body) == body.size() && chapters.flush(), "chapter fixture");
        chapters.close();
        // Both components exceed Earth bounds. Match localized and base
        // strings to exercise the MP4 muxer's language-qualified loci atom.
        const auto fiction = QStringLiteral("+%1+%2/ANTCUT_PRIVATE_PLACE").arg(90 + 1).arg(180 + 1);
        ff({"-display_rotation","90","-i",clean,"-f","ffmetadata","-i",chapters.fileName(),
            "-map","0:v:0","-map","0:a:0","-map_chapters","1","-c","copy",
            "-metadata","location=" + fiction,"-metadata","location-eng=" + fiction,
            "-metadata:s:v:0","handler_name=ANTCUT_PRIVATE_TRACK",
            "-metadata:s:a:0","handler_name=ANTCUT_PRIVATE_TRACK",tagged});
        inspect(tagged, Kind::LociControl);
        const auto before = digest(tagged);
        auto asset = MediaEngine::probe(tagged);
        expect(asset.value("width") == W && asset.value("height") == H && asset.value("hasAudio") == true,
               "rotation or audio lost while probing");
        asset["id"] = "one";
        const auto reference = pixels(tagged, 50);
#ifdef Q_OS_WIN
        recoverProxyQueue(root.filePath("recovery"), tagged, clean);
#endif
        const auto proxy = MediaEngine::makeProxy(tagged, root.path());
        inspect(proxy, Kind::Proxy);
        const auto proxyMeta = MediaEngine::probe(proxy);
        expect(proxyMeta.value("width") == W && proxyMeta.value("height") == H, "proxy display geometry");
        const auto proxyPixels = pixels(proxy, 50);
        samplePicture(proxyPixels, 8, reference, 8);
        samplePicture(proxyPixels, 37, reference, 37);
        const auto cover = root.filePath("video-cover.png");
        expect(MediaEngine::thumbnail(tagged, cover), "video cover failed");
        checkImage(cover);
        const auto strip = MediaEngine::timelineArtwork(tagged, root.path()).value("filmstrip").toArray();
        expect(!strip.isEmpty(), "no timeline strip");
        for (const auto &item : strip) checkImage(QUrl(item.toString()).toLocalFile());
        const auto still = root.filePath("text.png"), stillCover = root.filePath("still-cover.png");
        QImage image(64,96,QImage::Format_ARGB32);
        image.fill(qRgba(20,80,160,120));
        image.setColorSpace(QColorSpace::SRgb);
        image.setText("location","ANTCUT_PRIVATE_IMAGE");
        image.setText("GPSLatitude","ANTCUT_PRIVATE_IMAGE");
        expect(image.save(still,"PNG") && QImage(still).textKeys().contains("location"), "PNG positive control");
        expect(MediaEngine::thumbnail(still, stillCover), "still thumbnail failed");
        checkImage(stillCover);
        const QImage recovered(stillCover);
        expect(recovered.colorSpace().isValid() && std::abs(qAlpha(recovered.pixel(5,5))-120) <= 1,
               "thumbnail alpha or colour space changed");
        auto doc = Edit::newDocument("synthetic privacy regression");
        doc["width"] = W; doc["height"] = H; doc["fps"] = Fps;
        doc["formatManual"] = true; doc["fpsAutomatic"] = false;
        doc["assets"] = QJsonArray{asset};
        doc["clips"] = QJsonArray{
            QJsonObject{{"id","v"},{"assetId","one"},{"track","video"},{"startMs",0},{"durationMs",2000},{"inMs",0}},
            QJsonObject{{"id","s"},{"track","subtitle"},{"startMs",560},{"durationMs",520},
                        {"text","GPS TEST"},{"fontSize",24}}};
        render(doc, root.filePath("full.mp4"), 50, reference, 0);
        doc["exportRange"] = QJsonObject{{"inMs",400},{"outMs",1600}};
        render(doc, root.filePath("range.mp4"), 30, reference, 10);
        const auto custom = root.filePath("synthetic-mdta.mp4");
        ff({"-display_rotation","90","-i",clean,"-map","0:v:0","-map","0:a:0","-c","copy",
            "-movflags","+use_metadata_tags",
            "-metadata","com.apple.quicktime.location.ISO6709=" + fiction,
            "-metadata","GPSLatitude=ANTCUT_PRIVATE_MDTA",custom});
        inspect(custom, Kind::MdtaControl);
        const auto customBefore = digest(custom);
        auto alternate = MediaEngine::probe(custom);
        alternate["id"] = "one";
        doc.remove("exportRange");
        doc["assets"] = QJsonArray{alternate};
        render(doc, root.filePath("mdta.mp4"), 50, reference, 0);
        expect(before == digest(tagged) && customBefore == digest(custom), "synthetic original changed");
        std::puts("Location regression: source control, previews, full/range AV and caption passed");
        return 0;
    } catch (const TestFailure &e) {
        std::fprintf(stderr, "Location regression: %s\n", e.reason);
        return 1;
    } catch (...) {
        // MediaEngine::makeProxy can throw a freeform SDK error: never echo it.
        std::fputs("Location regression: engine failure.\n", stderr);
        return 1;
    }
}
