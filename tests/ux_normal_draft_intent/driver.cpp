// Actual native QML composer and selected read-only proposal pilot.
// Synthetic local loopback only. No source recognition or editing claim.
#ifndef Q_MOC_RUN
#define main selection_ui_existing_source_fixture_main
#include "../source_understanding_host_actual.cpp"
#undef main
#include "normaldraftintentwire.h"
#include "selectionintentproposal.h"
QJsonObject response(const QJsonObject&p,bool ambiguous){
    QJsonArray pictures;QString voice,music,srt;
    for(auto v:p.value("sources").toArray()){
        const auto row=v.toObject();const auto id=row.value("source").toString(),kind=row.value("kind").toString();
        if(kind=="video")pictures.append(id);
        else if(kind=="audio"){if(voice.isEmpty())voice=id;else music=id;}
        else if(kind=="subtitle")srt=id;
    }
    const QJsonValue null(QJsonValue::Null);
    return {{"version",2},{"turn",p.value("turn")},{"kind",ambiguous?"clarify":"draft"},
        {"goal",QJsonObject{{"purpose","coherent_sequence"},{"pace","delegated"},{"visualPriority",ambiguous?null:QJsonValue("coherence")}}},
        {"picture",QJsonObject{{"policy","delegate_bounded"},{"sources",pictures}}},
        {"duration",QJsonObject{{"mode","fixed"},{"minMs",5000},{"maxMs",5000}}},
        {"voice",QJsonObject{{"state","use"},{"source",voice},{"placement","whole_at_zero"},{"gainBp",10000}}},
        {"music",QJsonObject{{"state","use"},{"source",music},{"placement","whole_at_zero"},{"gainBp",2500}}},
        {"captions",QJsonObject{{"state","use"},{"source",srt},{"placement","authored_clock_at_zero"}}},
        {"protections",QJsonObject{{"preserveVideoAudio",true},{"currentCanvas",true},{"noGenerated",true},{"noExport",true}}},
        {"unknowns",ambiguous?QJsonArray{"visualPriority"}:QJsonArray{}}};
}
#endif
#include "studio.h"
#include "media/mediaengine.h"
#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickStyle>
#include <QSettings>
#include <QTimer>
#include <QTemporaryDir>
#include <QtQuickTest/quicktest.h>
#include <memory>
class NormalDraftIntentUiFixture final:public QObject {
    Q_OBJECT
    QTemporaryDir sandbox;
    std::unique_ptr<Endpoint> endpoint;
    std::unique_ptr<MediaEngine> media;
    std::unique_ptr<Studio> studio;
    QString root,pid;
    QStringList paths,hashes,markers;
    bool feature=false;
    bool autoResponseOk=false;
    QTimer fastReply;
  public:
    Q_INVOKABLE bool enabledFixture()const{return feature;}
    Q_INVOKABLE QString project()const{return pid;}
    Q_INVOKABLE int postCount()const{return endpoint?endpoint->models.size():0;}
    Q_INVOKABLE bool responded()const{return autoResponseOk;}
    Q_INVOKABLE bool pending()const{return endpoint&&endpoint->pending;}
    Q_INVOKABLE QVariantMap snapshot()const{
        Store store(root);return {{"doc",store.get("documents",pid).toVariantMap()},
          {"project",store.get("projects",pid).toVariantMap()},{"history",store.history(pid).toVariantList()}};
    }
    Q_INVOKABLE bool respond(){
        if(!pending())return false;
        const auto wrapper=QJsonDocument::fromJson(endpoint->lastRaw).object();const auto messages=wrapper.value("messages").toArray();
        if(messages.size()!=2||!messages.at(1).toObject().value("content").isString()||endpoint->imageCount!=0)return false;
        const auto body=QJsonDocument::fromJson(messages.at(1).toObject().value("content").toString().toUtf8()).object();
        const auto shape=NormalDraftIntentWire::inspect(body);
        if(!shape||body.value("sources").toArray().size()!=5)return false;
        for(auto x:markers)if(!x.isEmpty()&&endpoint->lastRaw.contains(x.toUtf8()))return false;
        endpoint->answer(1,0,QString::fromUtf8(QJsonDocument(response(body,false)).toJson(QJsonDocument::Compact)));return true;
    }
    Q_INVOKABLE QVariantMap outcome()const{
        Store db(root);QJsonObject job;
        for(auto v:db.list("jobs")){auto j=v.toObject();if(j.value("authorityMode")==SelectionIntentProposal::mode){if(!job.isEmpty())return {};job=j;}}
        if(job.isEmpty())return {};
        auto id=job.value("id").toString();auto receipt=db.get(SelectionIntentProposal::space,"terminal/"+id);
        bool unchanged=true;for(qsizetype i=0;i<paths.size();++i)unchanged&=sha(paths.at(i))==hashes.at(i);
        return {{"status",job.value("status").toString()},{"noWrite",job.value("readonlyIntentNoWrite")==true&&!db.hasRoundEdits(pid,id)},
            {"notVerified",job.value("outcomeVerified")!=true},{"receipt",receipt.value("writeAuthority")==false&&receipt.value("sourceEvidence")=="not_qualified"},
            {"sourcesUnchanged",unchanged},{"exportsEmpty",studio->exportTasks().isEmpty()}};
    }
  public slots:
    void applicationAvailable(){
        feature=true; qputenv("ANTCUT_NORMAL_DRAFT_INTENT_V2_ENABLE","1");qunsetenv("ANTCUT_READONLY_INTENT_PROPOSAL_ENABLE");
        for(auto key:{"ANTCUT_ORDINARY_WHOLE_SUBMIT_ENABLE","ANTCUT_ORDINARY_WHOLE_ADMISSION_ENABLE"})qunsetenv(key);
        QCoreApplication::setOrganizationName("AntCutNormalDraftIntentUiTest");
        QCoreApplication::setApplicationName("normal-draft-intent-native-ui");
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat,QSettings::UserScope,sandbox.path());
        QQuickStyle::setStyle("Basic");registerMediaTypes();
    }
    void qmlEngineAvailable(QQmlEngine*engine){
        try{
            require(sandbox.isValid(),"isolated selection UI");
            paths.append(makeVideo(sandbox,"selected-private-picture","red"));
            paths.append(makeVideo(sandbox,"unselected-private-picture","blue"));
            const auto audio=sandbox.filePath("selected-private-sound.wav");
            require(QProcess::execute(AudioTiming::executable("ffmpeg"),{"-nostdin","-v","error","-f","lavfi","-i",
                "sine=frequency=660:sample_rate=48000:duration=4","-ac","1","-c:a","pcm_s16le",audio})==0,"actual synthetic audio");
            paths.append(QFileInfo(audio).canonicalFilePath());
            const auto music=sandbox.filePath("native-ui-music.wav");
            require(QProcess::execute(AudioTiming::executable("ffmpeg"),{"-nostdin","-v","error","-f","lavfi","-i",
                "sine=frequency=900:sample_rate=16000:duration=3","-ac","1","-c:a","pcm_s16le",music})==0,"actual synthetic music");
            paths.append(QFileInfo(music).canonicalFilePath());
            const auto subtitle=sandbox.filePath("native-ui-subtitle.srt");QFile f(subtitle);
            const QByteArray cue="1\n00:00:00,200 --> 00:00:01,500\nSynthetic authored cue.\n\n";
            require(f.open(QIODevice::WriteOnly|QIODevice::NewOnly)&&f.write(cue)==cue.size(),"actual subtitle");
            f.close();paths.append(QFileInfo(subtitle).canonicalFilePath());
            for(auto path:paths)hashes.append(sha(path));
            root=sandbox.filePath("studio");endpoint=std::make_unique<Endpoint>();
            media=std::make_unique<MediaEngine>();studio=std::make_unique<Studio>(root,media.get());Store db(root);
            require(studio->saveConnection({{"id","selection-ui-local"},{"name","Selection UI local"},{"kind","api"},{"model","edit-model"},
                {"visionAuto",false},{"endpoint",endpoint->url().section('?',0,0)}}),studio->error());
            studio->newProject("Private selection UI project");pid=studio->projectId();studio->setActiveConnectionId("selection-ui-local");
            QVariantList urls;for(auto path:paths)urls.append(QUrl::fromLocalFile(path));studio->importBinUrls(urls);
            wait([&]{return db.get("documents",pid).value("assets").toArray().size()==5&&!studio->busy();},"actual selected fixture import",30000);
            markers=paths+hashes+QStringList{pid};for(auto v:db.get("documents",pid).value("assets").toArray()){
                auto a=v.toObject();markers.append(a.value("id").toString());markers.append(a.value("name").toString());}
            connect(&fastReply,&QTimer::timeout,this,[this]{
                if(!pending())return;fastReply.stop();autoResponseOk=respond();
            });
            fastReply.start(1);
            engine->rootContext()->setContextProperty("studio",studio.get());engine->rootContext()->setContextProperty("media",media.get());
            engine->rootContext()->setContextProperty("selectionUiFixture",this);
            const auto capture=qEnvironmentVariable("ANTCUT_SELECTION_INTENT_UI_CAPTURE");
            if(!capture.isEmpty())require(QDir().mkpath(capture),"isolated screenshot directory");
            engine->rootContext()->setContextProperty("selectionUiCaptureDirectory",capture);
        }catch(const std::exception&e){qFatal("Selection UI setup: %s",e.what());}
    }
};
QUICK_TEST_MAIN_WITH_SETUP(normal_draft_intent_native_ui,NormalDraftIntentUiFixture)
#include "driver.moc"
