// Test-only two-process native fixture. No user library, foreground activation,
// provider or fabricated speech cues.
#include "core/store.h"
#include "media/mediaengine.h"
#include "studio.h"
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QProcess>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickStyle>
#include <QSaveFile>
#include <QSettings>
#include <QUrl>
#include <QtQuickTest/quicktest.h>
#include <memory>

namespace {
constexpr auto pin = "0df172a90ebcd89d8aab5660ad972b7458b7c7cea380b30749e7f29946279541";
QByteArray digest(const QString &path) {
    QFile f(path);
    if(!f.open(QIODevice::ReadOnly)) return {};
    QCryptographicHash h(QCryptographicHash::Sha256);
    return h.addData(&f)?h.result().toHex():QByteArray{};
}
QByteArray execute(const QString &tool, QStringList args) {
    QProcess p; p.start(tool,args);
    if(!p.waitForFinished(30000)||p.exitStatus()!=QProcess::NormalExit||p.exitCode()!=0)
        return {};
    return p.readAllStandardOutput();
}
void encode(QStringList args, const QString &output) {
    args.prepend("error");args.prepend("-v");args.prepend("-y");args.append(output);
    QProcess p;p.start("ffmpeg",args);
    if(!p.waitForFinished(30000)||p.exitStatus()!=QProcess::NormalExit||p.exitCode()!=0||
       QFileInfo(output).size()<=0) qFatal("Synthetic media setup failed");
}
QJsonObject load(const QString &path) {
    QFile f(path);
    if(!f.open(QIODevice::ReadOnly)) return {};
    return QJsonDocument::fromJson(f.readAll()).object();
}
}
class AlignmentFixture final : public QObject {
    Q_OBJECT
    QString root, phase, input, audio, video, project;
    QByteArray initialAudioSha,initialVideoSha;
    std::unique_ptr<MediaEngine> media;
    std::unique_ptr<Studio> studio;
    QString path(const QString &name) const { return QDir(root).filePath(name); }
    QString studioPath() const { return path("studio"); }
    QString output(const QString &name) const {
        if(name!="baseline"&&name!="final"&&name!="cold") return {};
        return path(name+".mp4");
    }
    QJsonObject saved(const QString &pid) const {
        Store db(studioPath(),Store::Access::ReadOnly);return db.get("documents",pid);
    }
public:
    Q_INVOKABLE QVariantMap snapshot(const QString &pid) const {return saved(pid).toVariantMap();}
    Q_INVOKABLE QUrl outputUrl(const QString &name) const {return QUrl::fromLocalFile(output(name));}
    Q_INVOKABLE QVariantMap probe(const QString &name) const {
        const auto p=output(name);if(p.isEmpty()||QFileInfo(p).size()<=0)return {};
        return QJsonDocument::fromJson(execute("ffprobe",{"-v","error","-show_format","-show_streams","-of","json",p})).object().toVariantMap();
    }
    // Independent decoded frames across actual native exports. Their
    // expected difference is established by the actual persisted cue range,
    // never by the product's subtitle renderer.
    Q_INVOKABLE double frameDifference(const QString &a,const QString &b,int ms) const {
        auto frame=[&](const QString &n) {
            const auto p=output(n);if(p.isEmpty()||ms<0)return QByteArray{};
            return execute("ffmpeg",{"-v","error","-ss",QString::number(ms/1000.0,'f',3),"-i",p,
                "-frames:v","1","-vf","scale=160:90","-f","rawvideo","-pix_fmt","rgb24","pipe:1"});
        };
        const auto x=frame(a),y=frame(b);if(x.size()!=160*90*3||x.size()!=y.size())return -1;
        qint64 sum=0;for(qsizetype i=0;i<x.size();++i)
            sum+=qAbs(int(uchar(x[i]))-int(uchar(y[i])));
        const double mae=double(sum)/x.size();
        qInfo()<<"TRANSCRIPTION_FRAME_COMPARE"<<a<<b<<ms<<mae;
        return mae;
    }
    Q_INVOKABLE bool finishSeed(const QString &pid,const QVariantList &times) {
        if(phase!="seed"||times.size()!=2||QFileInfo::exists(path("proof.json")))return false;
        const auto doc=saved(pid);
        if(doc.isEmpty()||digest(input)!=pin||initialAudioSha.isEmpty()||initialVideoSha.isEmpty()||
           digest(audio)!=initialAudioSha||digest(video)!=initialVideoSha||
           digest(output("final")).isEmpty()) return false;
        QJsonObject p{{"marker","antcut-transcription-alignment-v1"},{"projectId",pid},
            {"clips",doc.value("clips")},{"assets",doc.value("assets")},
            {"times",QJsonArray::fromVariantList(times)},
            {"audioSha",QString::fromLatin1(digest(audio))},{"videoSha",QString::fromLatin1(digest(video))},
            {"finalSha",QString::fromLatin1(digest(output("final")))}};
        QSaveFile f(path("proof.json"));
        return f.open(QIODevice::WriteOnly)&&f.write(QJsonDocument(p).toJson())>0&&f.commit();
    }
    Q_INVOKABLE QVariantList coldTimes() const {return load(path("proof.json")).value("times").toArray().toVariantList();}
    Q_INVOKABLE bool coldMatches() const {
        if(phase!="cold")return false;
        const auto p=load(path("proof.json")),doc=saved(project);
        return !doc.isEmpty()&&doc.value("clips")==p.value("clips")&&doc.value("assets")==p.value("assets")&&
            digest(input)==pin&&digest(audio)==p.value("audioSha").toString().toLatin1()&&
            digest(video)==p.value("videoSha").toString().toLatin1()&&
            digest(output("final"))==p.value("finalSha").toString().toLatin1();
    }
public slots:
    void applicationAvailable() {
        if(QGuiApplication::platformName()!="offscreen")qFatal("Use offscreen Qt only");
        root=QFileInfo(qEnvironmentVariable("ANTCUT_ALIGNMENT_ROOT")).canonicalFilePath();
        phase=qEnvironmentVariable("ANTCUT_ALIGNMENT_PHASE");
        input=QFileInfo(qEnvironmentVariable("ANTCUT_ALIGNMENT_WAV")).canonicalFilePath();
        // Runner creates a unique private test directory and marker. Never
        // accept a pre-existing arbitrary project directory.
        QFile marker(path("marker"));
        if(root.isEmpty()||!QFileInfo(root).fileName().startsWith("antcut-transcription-alignment-")||
           !marker.open(QIODevice::ReadOnly)||marker.readAll()!="antcut-transcription-alignment-v1"||
           (phase!="seed"&&phase!="cold")||digest(input)!=pin)
            qFatal("Invalid isolated alignment fixture or wrong synthetic WAV hash");
        audio=path("padded-audio.wav");video=path("padded-spoken-video.mp4");
        if(phase=="seed"){
            if(QFileInfo::exists(studioPath())||QFileInfo::exists(audio)||QFileInfo::exists(video))
                qFatal("Seed directory must not contain a project or prior media");
            encode({"-i",input,"-af","adelay=1000:all=1,apad=pad_dur=1","-ar","16000","-ac","1","-c:a","pcm_s16le"},audio);
            encode({"-f","lavfi","-i","color=c=blue:s=192x108:r=25","-i",audio,
                    "-c:v","mpeg4","-pix_fmt","yuv420p","-c:a","aac","-shortest"},video);
            initialAudioSha=digest(audio);initialVideoSha=digest(video);
            if(initialAudioSha.isEmpty()||initialVideoSha.isEmpty())qFatal("Cannot hash synthetic media");
        }else{
            const auto proof=load(path("proof.json"));
            project=proof.value("projectId").toString();
            if(proof.value("marker")!="antcut-transcription-alignment-v1"||project.isEmpty()||
               digest(audio)!=proof.value("audioSha").toString().toLatin1()||
               digest(video)!=proof.value("videoSha").toString().toLatin1()||
               !QFileInfo(QDir(studioPath()).filePath("library.sqlite3")).isFile())
                qFatal("No matching synthetic seed proof");
        }
        QCoreApplication::setOrganizationName("AntCutTranscriptionAlignmentTest");
        QCoreApplication::setApplicationName("native-transcription-alignment");
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat,QSettings::UserScope,path("settings"));
        QQuickStyle::setStyle("Basic"); registerMediaTypes();
    }
    void qmlEngineAvailable(QQmlEngine *engine) {
        media=std::make_unique<MediaEngine>();
        studio=std::make_unique<Studio>(studioPath(),media.get());
        if(phase=="cold")studio->openProject(project);
        auto *c=engine->rootContext();
        c->setContextProperty("studio",studio.get());c->setContextProperty("media",media.get());
        c->setContextProperty("alignmentFixture",this);c->setContextProperty("alignmentPhase",phase);
        c->setContextProperty("alignmentProject",project);
        c->setContextProperty("alignmentVideo",QUrl::fromLocalFile(video));
        c->setContextProperty("alignmentAudio",QUrl::fromLocalFile(audio));
    }
};
QUICK_TEST_MAIN_WITH_SETUP(native_transcription_alignment_ui,AlignmentFixture)
#include "driver.moc"
