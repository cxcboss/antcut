// Independent Qt Quick operator fixture for the real native Create Draft
// UI. All assets are fresh synthetic files. No user library or provider.
#ifndef Q_MOC_RUN
#define main ordinary_ui_existing_source_fixture_main
#include "../source_understanding_host_actual.cpp"
#undef main
#include "recognizedcreativehost.h"
#include "sourceunderstandingplanproof.h"
#endif
#include "studio.h"
#include "media/mediaengine.h"
#include <QGuiApplication>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickStyle>
#include <QSettings>
#include <QTemporaryDir>
#include <QtQuickTest/quicktest.h>
#include <memory>
#include <algorithm>

class OrdinaryNativeUiFixture final:public QObject {
    Q_OBJECT
    QTemporaryDir sandbox;
    std::unique_ptr<Endpoint> endpoint;
    std::unique_ptr<MediaEngine> media;
    std::unique_ptr<Studio> studio;
    QString root,eligible,missing;
    QStringList paths,digests,privateMarkers;
    QJsonObject eligibleBefore;
    bool feature=false;
    const QString planId="ordinary-ui-planner",visionId="ordinary-ui-vision";
    QString scene(const QImage&im)const{
        require(!im.isNull(),"actual decoded UI recognition frame");
        const auto pixel=im.pixelColor(im.width()/2,im.height()/2);
        if(pixel.red()>150&&pixel.red()>pixel.green()+70&&pixel.red()>pixel.blue()+70)return "red scene";
        if(pixel.blue()>150&&pixel.blue()>pixel.red()+70&&pixel.blue()>pixel.green()+70)return "blue scene";
        if(pixel.green()>75&&pixel.green()>pixel.red()+45&&pixel.green()>pixel.blue()+45)return "green scene";
        require(false,"actual synthetic recognition color");return {};
    }
    void recognizeFrames(){
        require(endpoint->pending&&endpoint->models.last()=="image-model"&&endpoint->imageCount>0,"actual recognition before UI consent");
        const auto rows=endpoint->lastPlan.value("frames").toArray();
        require(rows.size()==endpoint->lastImages.size(),"actual frame clock and image parity");
        for(const auto&marker:privateMarkers)require(!endpoint->lastRaw.contains(marker.toUtf8()),"private marker must not reach recognition");
        QJsonArray observations;
        for(qsizetype i=0;i<rows.size();++i)
            observations.append(QJsonObject{{"frameId",rows.at(i).toObject().value("frameId")},
                {"scene",scene(endpoint->lastImages.at(i))},{"events",QJsonArray{}},{"visibleText",QJsonArray{}}});
        endpoint->answer(3,0,QString::fromUtf8(QJsonDocument(QJsonObject{{"frames",observations}}).toJson(QJsonDocument::Compact)));
    }
    QJsonObject scalarPayload() const{
        if(!endpoint||!endpoint->pending||endpoint->models.last()!="edit-model"||endpoint->imageCount!=0)return {};
        const auto raw=QJsonDocument::fromJson(endpoint->lastRaw).object();const auto messages=raw.value("messages").toArray();
        if(messages.size()!=2||raw.value("stream")!=false||
           messages.first().toObject().value("role")!="system"||messages.last().toObject().value("role")!="user"||
           !messages.first().toObject().value("content").isString()||!messages.last().toObject().value("content").isString())return {};
        for(const auto&marker:privateMarkers)if(endpoint->lastRaw.contains(marker.toUtf8()))return {};
        const auto parsed=QJsonDocument::fromJson(messages.last().toObject().value("content").toString().toUtf8()).object();
        return parsed.value("version")==1&&parsed.size()==5?parsed:QJsonObject{};
    }
    QJsonObject nativeJob(Store&db)const{
        QJsonObject found;
        for(auto v:db.list("jobs")){
            const auto j=v.toObject();
            if(j.value("projectId")==eligible&&j.value("recognizedCreativeOwner").toObject().value("mode")=="ordinary_whole_v1"){
                if(!found.isEmpty())return {};found=j;
            }
        }
        return found;
    }
  public:
    Q_INVOKABLE bool enabledFixture()const{return feature;}
    Q_INVOKABLE QString eligibleProject()const{return eligible;}
    Q_INVOKABLE QString missingProject()const{return missing;}
    Q_INVOKABLE QString plannerConnection()const{return planId;}
    Q_INVOKABLE QString visionConnection()const{return visionId;}
    Q_INVOKABLE QString actualEndpoint()const{return endpoint?endpoint->url().section('?',0,0):QString{};}
    Q_INVOKABLE int postCount()const{return endpoint?endpoint->models.size():0;}
    Q_INVOKABLE QString pendingPurpose()const{
        const auto payload=scalarPayload();
        return payload.contains("dispatch")?"plan":payload.contains("review")?"review":QString{};
    }
    Q_INVOKABLE QVariantMap snapshot(const QString&pid)const{
        Store db(root);QStringList ids;
        for(auto v:db.list("jobs"))if(v.toObject().value("projectId")==pid)ids.append(v.toObject().value("id").toString());
        std::sort(ids.begin(),ids.end());
        return {{"document",db.get("documents",pid).toVariantMap()},{"head",db.get("projects",pid).toVariantMap()},
            {"history",db.history(pid).toVariantList()},{"chat",db.list("chat/"+pid).toVariantList()},{"jobIds",ids},
            {"ordinaryLatches",db.count(SourceUnderstandingPlanProof::ordinarySubmitSpace)}};
    }
    Q_INVOKABLE bool respondPlan(){
        const auto p=scalarPayload(),hard=p.value("hardConstraints").toObject(),brief=p.value("brief").toObject();
        if(p.value("dispatch").toString().isEmpty()||brief.value("goal")!="好看的短片"||
           hard.value("noExport")!=true||hard.value("noAdditions").toArray().size()!=6||
           !brief.value("slots").toArray().isEmpty())return false;
        const auto sources=p.value("projection").toObject().value("sources").toArray();
        if(sources.size()!=3)return false;
        QMap<QString,QJsonObject> choices;
        for(auto v:sources){
            const auto src=v.toObject(),observations=src.value("observations").toObject();
            for(auto f:observations.value("frames").toArray()){
                const auto row=f.toObject();const auto name=row.value("scene").toString();
                const auto at=row.value("sampleMs").toInteger(-1);
                if(!QStringList{"red scene","green scene","blue scene"}.contains(name)||at<0||at>=6000)continue;
                const auto in=qBound<qint64>(qint64(0),at-1000,qint64(4000));
                if(at<in||at>=in+2000)continue;
                choices[name]={{"sourceAlias",src.value("source")},{"inMs",in},{"durationMs",2000},
                    {"evidenceUses",QJsonArray{QJsonObject{{"kind","frame"},{"ordinal",row.value("id")}}}}};break;
            }
        }
        if(choices.size()!=3)return false;
        // Choose from actual decoded observations, not a fabricated source
        // or fixture-specific native ID. Output only the existing contract.
        const QJsonObject response{{"version",1},{"dispatch",p.value("dispatch")},
            {"segments",QJsonArray{choices.value("blue scene"),choices.value("red scene")}}};
        endpoint->answer(3,0,QString::fromUtf8(QJsonDocument(response).toJson(QJsonDocument::Compact)));return true;
    }
    Q_INVOKABLE bool respondReview(){
        const auto p=scalarPayload();const auto clips=p.value("clips").toArray();
        if(p.value("review").toString().isEmpty()||clips.size()!=2||p.value("coverage")!="sampled_observations_not_rendered")return false;
        const QStringList expected{"blue scene","red scene"};QJsonArray rows;
        for(qsizetype i=0;i<clips.size();++i){
            const auto clip=clips.at(i).toObject();QJsonArray refs;
            for(auto v:clip.value("observations").toArray()){
                const auto item=v.toObject(),ref=item.value("reference").toObject();
                if(ref.value("kind")=="frame"&&item.value("observation").toObject().value("scene")==expected.at(i))refs.append(ref);
            }
            if(refs.isEmpty())return false;
            rows.append(QJsonObject{{"clip",clip.value("clip")},{"verdict","supported"},{"evidenceUses",refs}});
        }
        const QJsonObject response{{"version",1},{"review",p.value("review")},{"goal","supported"},{"clips",rows}};
        endpoint->answer(3,0,QString::fromUtf8(QJsonDocument(response).toJson(QJsonDocument::Compact)));return true;
    }
    Q_INVOKABLE QVariantMap outcome()const{
        Store db(root);const auto j=nativeJob(db),d=db.get("documents",eligible);
        const auto id=j.value("id").toString(),mid=j.value("messageId").toString();
        const auto cmd=j.value("commands").toArray().isEmpty()?QJsonObject{}:j.value("commands").toArray().first().toObject();
        const auto step=id+"/"+cmd.value("stepId").toString();
        const auto owner=db.get("chat/"+eligible,mid);
        const auto receipt=db.get("wholeStyleWriteReceipts",step),binding=db.get(RecognizedCreativeHost::bindingSpace,step),
            review=db.get(RecognizedCreativeHost::reviewSpace,step);
        bool original=true;for(qsizetype i=0;i<paths.size();++i)original&=sha(paths.at(i))==digests.at(i);
        return {{"status",j.value("status").toString()},{"ownerText",owner.value("text").toString()},
            {"verified",j.value("outcomeVerified")==true},{"qualityClaim",j.value("creativeGoalVerified")==true},
            {"noExport",j.value("wantsExport")==false&&studio->exportTasks().isEmpty()},
            {"receipt",!receipt.isEmpty()&&!binding.isEmpty()&&!review.isEmpty()&&db.applied(step)&&db.hasSingleActiveAIRoundEdit(eligible,id)},
            {"clipCount",int(d.value("clips").toArray().size())},
            {"revisionDelta",d.value("revision").toInteger()-eligibleBefore.value("revision").toInteger()},
            {"originals",original}};
    }
  public slots:
    void applicationAvailable(){
        feature=qEnvironmentVariableIntValue("ANTCUT_ORDINARY_UI_TEST_ENABLE")==1;
        for(auto key:{"ANTCUT_RECOGNIZED_CREATIVE_DELEGATION_ENABLE","ANTCUT_PROMPT_CREATIVE_INTERPRETATION_ENABLE",
            "ANTCUT_SOURCE_UNDERSTANDING_RECOGNIZE_COMPOSE_ENABLE"})qunsetenv(key);
        for(auto key:{"ANTCUT_ORDINARY_WHOLE_SUBMIT_ENABLE","ANTCUT_ORDINARY_WHOLE_ADMISSION_ENABLE",
            "ANTCUT_SOURCE_UNDERSTANDING_ENABLE","ANTCUT_SOURCE_AUDIO_CACHE_ENABLE","ANTCUT_SOURCE_UNDERSTANDING_PLAN_ENABLE",
            "ANTCUT_RECOGNIZED_WHOLE_VISUAL_ROUTE_ENABLE","ANTCUT_RECOGNIZED_CREATIVE_TRANSPORT_ENABLE",
            "ANTCUT_RECOGNIZED_CREATIVE_NATIVE_QUALIFICATION_ENABLE"}){
            if(feature)qputenv(key,"1");else qunsetenv(key);
        }
        QCoreApplication::setOrganizationName("AntCutOrdinaryNativeUiTest");
        QCoreApplication::setApplicationName("ordinary-native-ui");
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat,QSettings::UserScope,sandbox.path());
        QQuickStyle::setStyle("Basic");registerMediaTypes();
    }
    void qmlEngineAvailable(QQmlEngine*engine){
        try{
            require(sandbox.isValid(),"fresh isolated UI sandbox");
            for(const auto&color:QStringList{"red","green","blue"}){
                const auto path=makeVideo(sandbox,"ui-"+color,color);paths.append(path);digests.append(sha(path));
            }
            root=sandbox.filePath("studio");endpoint=std::make_unique<Endpoint>();endpoint->captureImages=true;
            media=std::make_unique<MediaEngine>();studio=std::make_unique<Studio>(root,media.get());Store db(root);
            const auto url=actualEndpoint();
            require(studio->saveConnection({{"id",planId},{"name","UI planner"},{"kind","api"},{"model","edit-model"},
                {"visionAuto",false},{"endpoint",url}}),studio->error());
            require(studio->saveConnection({{"id",visionId},{"name","UI vision"},{"kind","api"},{"model","image-model"},
                {"vision",true},{"visionModel","image-model"},{"visionAuto",false},{"endpoint",url}}),studio->error());
            QVariantList urls;for(const auto&p:paths)urls.append(QUrl::fromLocalFile(p));
            studio->newProject("UI missing recognition");missing=studio->projectId();studio->importBinUrls(urls);
            wait([&]{return db.get("documents",missing).value("assets").toArray().size()==3&&!studio->busy();},"actual missing-project imported inventory");
            studio->newProject("UI ordinary recognized");eligible=studio->projectId();studio->importBinUrls(urls);
            wait([&]{return db.get("documents",eligible).value("assets").toArray().size()==3&&!studio->busy();},"actual eligible imported inventory");
            privateMarkers=paths+digests+QStringList{eligible,missing};
            for(auto v:db.get("documents",eligible).value("assets").toArray())privateMarkers.append(v.toObject().value("id").toString());
            for(auto v:db.get("documents",missing).value("assets").toArray())privateMarkers.append(v.toObject().value("id").toString());
            if(feature){
                studio->setActiveConnectionId(visionId);const auto old=jobIds(db);
                studio->reidentifyAllSource(true);
                QString id;wait([&]{for(auto v:db.list("jobs")){const auto j=v.toObject();if(!old.contains(j.value("id").toString())&&j.contains("sourceUnderstandingQueue")){
                    id=j.value("id").toString();return true;}}return false;},"actual native prior recognition job");
                wait([&]{if(endpoint->pending)recognizeFrames();return terminal(db.get("jobs",id));},"actual prior explicit recognition completed");
                require(db.get("jobs",id).value("status")=="completed"&&endpoint->models.size()==3,"three genuine prior observations");
                // Leave current vision config for actual recognition-list
                // navigation; the UI test explicitly selects the planner.
            }else studio->setActiveConnectionId(planId);
            eligibleBefore=db.get("documents",eligible);
            engine->rootContext()->setContextProperty("studio",studio.get());
            engine->rootContext()->setContextProperty("media",media.get());
            engine->rootContext()->setContextProperty("ordinaryUiFixture",this);
            const auto capture=qEnvironmentVariable("ANTCUT_ORDINARY_UI_CAPTURE");
            if(!capture.isEmpty())require(QDir().mkpath(capture),"isolated operator screenshot directory");
            engine->rootContext()->setContextProperty("ordinaryUiCaptureDirectory",capture);
        }catch(const std::exception&e){qFatal("Ordinary UI setup: %s",e.what());}
    }
};
QUICK_TEST_MAIN_WITH_SETUP(ordinary_whole_native_ui,OrdinaryNativeUiFixture)
#include "driver.moc"
