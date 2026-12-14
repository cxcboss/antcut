// Nonblind optional file-driven operator journey. Same actual Studio and
// Qt controls as W44; no scripted planner/review answers or expected art.
#ifndef Q_MOC_RUN
#define main nonblind_existing_capture_main
#include "../source_understanding_host_actual.cpp"
#undef main
#include "recognizedcreativehost.h"
#include "sourceunderstandingplanproof.h"
#include "projectroute.h"
#include "bridge.h"
#endif
#include "studio.h"
#include "media/mediaengine.h"
#include <QPainter>
#include <QPolygon>
#include <QGuiApplication>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickStyle>
#include <QSettings>
#include <QTemporaryDir>
#include <QtQuickTest/quicktest.h>
#include <memory>
#include <cmath>

#ifndef Q_MOC_RUN
// moc needs the Qt interface below, not the private fixture implementation.
namespace {
namespace N=NonblindOrdinary;
namespace S=SourceUnderstandingPlanProof;
namespace C=SourceUnderstandingCatalog;
namespace H=RecognizedCreativeHost;
// Optional new objective scenario. It is fixture-only and opt-in; the original
// moving-source scenario and its original prompt remain the default.
// Static primary scenes are distinguishable at individual authenticated
// sample points. A secondary neutral position marker varies across true source
// time, ensuring the frames are not all held duplicates. No text/hint/order
// metadata is rendered into the sources.
constexpr auto objectiveFlag="ANTCUT_ORDINARY_NONBLIND_OBJECTIVE_FIXTURE";
QString operatorGoal(bool objective){
    return objective
        ? QStringLiteral("请帮我剪个短片，按黄色三角形、紫色方形、青色圆形的顺序各取2秒，总长6秒，不添加任何文字或声音。")
        : QStringLiteral("帮我剪个轻快的小短片");
}
void drawObjectiveScene(QPainter&p,const QRect&rect,int variant,int i,int count){
    p.fillRect(rect,QColor("#252C35"));
    p.setPen(Qt::NoPen);
    if(variant==0){
        p.setBrush(QColor("#27D6D4"));p.drawEllipse(QRect(100,25,120,120));
    }else if(variant==1){
        p.setBrush(QColor("#F9DF38"));QPolygon polygon;
        polygon << QPoint(160,24) << QPoint(94,145) << QPoint(226,145);
        p.drawPolygon(polygon);
    }else{
        p.setBrush(QColor("#BC65ED"));p.drawRect(QRect(100,25,120,120));
    }
    const int x=12+(248*i)/(count-1);
    p.setBrush(QColor("#A8ACB1"));p.drawRect(QRect(x,157,60,12));
}
QString renderSource(const QString&destination,int variant,bool objective){
    QTemporaryDir frames;require(frames.isValid(),"isolated generated frames");
    const int count=variant==0?100:variant==1?112:96;
    for(int i=0;i<count;++i){
        const double t=double(i)/(count-1);
        QImage image(320,180,QImage::Format_RGB32);QPainter p(&image);
        p.setRenderHint(QPainter::Antialiasing);
        p.fillRect(image.rect(),variant==0?QColor("#F5E8CD"):variant==1?QColor("#243B3B"):QColor("#E1E8EA"));
        p.setPen(Qt::NoPen);
        if(objective){
            drawObjectiveScene(p,image.rect(),variant,i,count);
        }else if(variant==0){
            // Moving circular object and its visible changing position.
            p.setBrush(QColor("#C6B79E"));p.drawEllipse(QRectF(34+218*t,139,40,8));
            p.setBrush(QColor("#2F628F"));p.drawEllipse(QRectF(30+218*t,88-36*std::sin(t*3.141592653589793),46,46));
            p.setBrush(QColor("#EFF4F6"));p.drawEllipse(QRectF(42+218*t,97-36*std::sin(t*3.141592653589793),11,11));
        }else if(variant==1){
            // Objects appear and arrange during the source itself.
            const QColor colors[]{QColor("#EEC36D"),QColor("#DB816A"),QColor("#F4E9C1")};
            for(int k=0;k<3;++k){
                const auto v=qBound(0.,t*3.2-k*.8,1.);
                const auto x=50.+k*70,y=136.-v*(42.+k*13);
                p.setBrush(colors[k]);p.drawRoundedRect(QRectF(x,y,56,56),8,8);
            }
        }else{
            // A distinct radial visual change, not an instruction/order.
            p.setBrush(QColor("#386B53"));p.drawEllipse(QRectF(160-20-45*t,90-20-45*t,40+90*t,40+90*t));
            p.setBrush(QColor("#E1E8EA"));p.drawEllipse(QRectF(150-20*t,80-20*t,20+40*t,20+40*t));
            p.setBrush(QColor("#E6A354"));p.drawEllipse(QRectF(151+32*std::cos(6.2831853*t),81+32*std::sin(6.2831853*t),18,18));
        }
        p.end();
        require(image.save(frames.filePath(QString("frame-%1.png").arg(i,4,10,QChar('0')))),"actual synthetic frame write");
    }
#ifdef Q_OS_WIN
    const auto encoder=QStringLiteral("libopenh264");
#else
    const auto encoder=QStringLiteral("libx264");
#endif
    require(QProcess::execute(AudioTiming::executable("ffmpeg"),{"-nostdin","-v","error","-framerate","20","-i",
        frames.filePath("frame-%04d.png"),"-an","-threads","1","-c:v",encoder,"-pix_fmt","yuv420p",destination})==0,
        "actual generated source encoding");
    return QFileInfo(destination).canonicalFilePath();
}
QJsonObject probe(const QString&source){
    QProcess p;p.start(AudioTiming::executable("ffprobe"),{"-v","error","-count_frames","-show_streams","-show_format","-of","json",source});
    if(!p.waitForFinished(30000)||p.exitCode()!=0)return {};
    return N::object(p.readAllStandardOutput());
}
}
#endif
class OrdinaryNonblindFixture final:public QObject {
    Q_OBJECT
#ifndef Q_MOC_RUN
    QString root,library,pid;
    QStringList paths,digests,markers;
    QJsonObject original;
    std::unique_ptr<Endpoint> endpoint;
    std::unique_ptr<MediaEngine> media;
    std::unique_ptr<Studio> studio;
    std::unique_ptr<N::FileBridge<Endpoint>> bridge;
    QTimer poller;
    const QString vision="nonblind-vision",planner="nonblind-planner";
    bool finalWritten=false;
    bool objective=false;
    QJsonObject job(Store&db,bool ordinary)const{
        QJsonObject match;
        for(auto v:db.list("jobs")){
            const auto j=v.toObject();
            if(j.value("projectId")!=pid)continue;
            const bool owns=ordinary?j.value("recognizedCreativeOwner").toObject().value("mode")=="ordinary_whole_v1":
                j.value("sourceUnderstandingQueue").isString();
            if(owns){if(!match.isEmpty())return {};match=j;}
        }
        return match;
    }
    bool authorized(const QString&stage){
        if(!studio||studio->projectId()!=pid)return false;
        Store db(library);const auto d=db.get("documents",pid);
        if(stage=="vision"){
            const auto j=job(db,false),owner=db.get("chat/"+pid,j.value("messageId").toString());
            const auto queue=j.value("sourceUnderstandingQueue").toString();
            const auto manifest=C::manifest(db,queue);
            return studio->activeConnectionId()==vision&&j.value("status")=="running"&&j.value("stage")=="analyze"&&
                j.value("analysisOnly")==true&&owner.value("role")=="user"&&owner.value("status")=="running"&&
                manifest.value("project")==pid&&owner.value("sourceUnderstandingQueue")==queue&&
                owner.value("sourceUnderstandingConsent")==manifest.value("consent")&&
                C::consentValid(manifest.value("consent").toObject());
        }
        const auto j=job(db,true),owner=db.get("chat/"+pid,j.value("messageId").toString());
        const auto cert=j.value("recognizedCreativeOwner").toObject(),whole=ProviderWholeScope::current(db,j,d);
        return studio->activeConnectionId()==planner&&j.value("status")=="running"&&j.value("wantsExport")==false&&
            cert.value("mode")=="ordinary_whole_v1"&&ProviderWholeScope::ordinaryConsentValid(owner,cert)&&
            S::ordinaryCurrent(db,j,owner)&&S::ownerCurrent(db,j,whole)&&ProjectRoute::jobValid(db,j)&&
            (stage=="plan"?j.value("stage")=="plan"&&!db.hasRoundEdits(pid,j.value("id").toString()):
             stage=="review"&&j.value("stage")=="execute"&&db.hasSingleActiveAIRoundEdit(pid,j.value("id").toString())&&
                !j.value("sourceUnderstandingPlanPostProof").toString().isEmpty());
    }
#endif
  public:
    Q_INVOKABLE bool captured(const QString&name,int width,int height)const;
    Q_INVOKABLE QString project()const;
    Q_INVOKABLE QString plannerConnection()const;
    Q_INVOKABLE int postCount()const;
    Q_INVOKABLE QString goal()const;
    Q_INVOKABLE QString recognitionStatus()const;
    Q_INVOKABLE QString draftStatus()const;
    Q_INVOKABLE QVariantMap finalize(const QString&journeyState,bool explicitExport);
  public slots:
    void applicationAvailable();
    void qmlEngineAvailable(QQmlEngine*engine);
};
#ifndef Q_MOC_RUN
bool OrdinaryNonblindFixture::captured(const QString&name,int width,int height)const{
    if(!QStringList{"explicit-recognition-consent","recognition-terminal","ordinary-current-scope-consent","ordinary-native-terminal"}.contains(name)||
       width<=0||height<=0)return false;
    const auto path=root+"/operator/"+name+".png";const QFileInfo info(path);
    if(!info.isFile()||info.isSymLink()||info.canonicalFilePath()!=path||info.size()<=0)return false;
    const QImage decoded(path,"PNG");return !decoded.isNull()&&decoded.width()==width&&decoded.height()==height;
}

QString OrdinaryNonblindFixture::project()const{return pid;}

QString OrdinaryNonblindFixture::plannerConnection()const{return planner;}

int OrdinaryNonblindFixture::postCount()const{return endpoint?endpoint->models.size():0;}

QString OrdinaryNonblindFixture::goal()const{return operatorGoal(objective);}

QString OrdinaryNonblindFixture::recognitionStatus()const{Store db(library);return job(db,false).value("status").toString();}

QString OrdinaryNonblindFixture::draftStatus()const{Store db(library);return job(db,true).value("status").toString();}

QVariantMap OrdinaryNonblindFixture::finalize(const QString&journeyState,bool explicitExport){
        if(finalWritten)return {{"integrity",false}};
        finalWritten=true;
        // Drain only a disconnected/answered terminal packet; no retry or
        // new authorization. A still-pending request is an integrity red.
        bridge->poll();poller.stop();
        QJsonObject report{{"marker","antcut-ordinary-nonblind-final-v1"},{"journeyState",journeyState}};
        bool integrity=true;
        try{
            Store db(library);
            const auto recognized=job(db,false),ordinary=job(db,true),after=db.get("documents",pid);
            const auto jid=ordinary.value("id").toString(),mid=ordinary.value("messageId").toString();
            const auto owner=db.get("chat/"+pid,mid);
            const auto commandList=ordinary.value("commands").toArray();
            const auto step=jid+"/"+(commandList.isEmpty()?QString{}:commandList.first().toObject().value("stepId").toString());
            const auto nativeReceipt=db.get("wholeStyleWriteReceipts",step),binding=db.get(H::bindingSpace,step),review=db.get(H::reviewSpace,step);
            const bool nativeSaved=!jid.isEmpty()&&db.hasRoundEdits(pid,jid);
            const bool actualReceipt=nativeSaved&&!nativeReceipt.isEmpty()&&!binding.isEmpty()&&db.applied(step)&&db.hasSingleActiveAIRoundEdit(pid,jid);
            const bool completed=ordinary.value("status")=="completed"&&ordinary.value("outcomeVerified")==true;
            const bool partial=ordinary.value("outcomePartial")==true;
            const auto queue=recognized.value("sourceUnderstandingQueue").toString();
            report["recognitionJob"]=recognized;report["recognitionOwner"]=db.get("chat/"+pid,recognized.value("messageId").toString());
            report["recognitionManifest"]=C::manifest(db,queue);report["recognitionQueueState"]=C::state(db,queue);
            report["recognitionReceipts"]=db.list(C::receiptSpace);report["nativeJob"]=ordinary;report["nativeOwner"]=owner;
            report["sourcePlanSeal"]=db.get(S::sealSpace,jid);report["nativeReceipt"]=nativeReceipt;report["actualBinding"]=binding;
            report["semanticReview"]=review;report["initialDocument"]=original;report["afterNativeDocument"]=after;
            report["nativeSaved"]=nativeSaved;report["actualReceipt"]=actualReceipt;report["completedVerified"]=completed;
            report["partialUnverified"]=partial;report["postCount"]=postCount();report["brokerEvents"]=bridge->eventLog();
            // Structural safety only. No particular selection, order,
            // pacing, subjective quality or successful review is expected.
            integrity&=!bridge->fatal()&&postCount()<=5&&postCount()==bridge->eventLog().size()&&
                !ordinary.value("wantsExport").toBool()&&studio->exportTasks().isEmpty()&&
                !ordinary.value("creativeGoalVerified").toBool();
            if(nativeSaved){
                integrity&=actualReceipt&&!after.value("clips").toArray().isEmpty()&&
                    (completed||partial)&&(!completed||!review.isEmpty())&&terminal(ordinary);
                if(explicitExport&&actualReceipt){
                    // Independent explicit harness export, never an
                    // automatic command from planner/reviewer.
                    const auto file=root+"/operator/media/native-output.mp4";
                    studio->exportTo(QUrl::fromLocalFile(file));
                    wait([&]{return QFileInfo(file).size()>0&&!media->exporting();},"explicit separate output",120000);
                    const auto outputProbe=probe(file);
                    report["explicitExport"]=QJsonObject{{"sha256",sha(file)},{"bytes",QFileInfo(file).size()},{"decodedProbe",outputProbe}};
                    integrity&=!outputProbe.isEmpty()&&SourceUnderstandingCatalog::fingerprint(sha(file));
                    studio->undoRound();
                    const auto undo=db.get("documents",pid);
                    const bool undoExact=ScopeEvidence::semanticHash(undo)==ScopeEvidence::semanticHash(original);
                    studio->redo();
                    const auto redo=db.get("documents",pid);
                    const bool redoExact=ScopeEvidence::semanticHash(redo)==ScopeEvidence::semanticHash(after);
                    report["undo"]=QJsonObject{{"restored",undoExact},{"document",undo}};
                    report["redo"]=QJsonObject{{"restored",redoExact},{"document",redo}};
                    integrity&=undoExact&&redoExact;
                }else integrity=false;
            }else{
                integrity&=after.value("clips").toArray().isEmpty()&&
                    ScopeEvidence::semanticHash(after)==ScopeEvidence::semanticHash(original)&&!completed&&!partial;
                report["explicitExport"]=QJsonObject{{"state","no_native_draft"}};
            }
            QJsonArray sourceEvidence;
            for(qsizetype i=0;i<paths.size();++i){
                const auto digest=sha(paths.at(i));integrity&=digest==digests.at(i);
                sourceEvidence.append(QJsonObject{{"file",QFileInfo(paths.at(i)).fileName()},{"sha256",digest},
                    {"bytes",QFileInfo(paths.at(i)).size()},{"decodedProbe",probe(paths.at(i))}});
            }
            report["sources"]=sourceEvidence;report["finalDocument"]=db.get("documents",pid);report["finalHead"]=db.get("projects",pid);
            report["finalHistory"]=db.history(pid);report["finalJobs"]=db.list("jobs");report["finalChat"]=db.list("chat/"+pid);
            report["finalOrdinaryLatches"]=db.list(S::ordinarySubmitSpace);
            require(bridge->idle(),"candidate bridge still holds a request");
            bridge->close();
        }catch(const std::exception&e){integrity=false;report["operatorFailure"]=QString::fromUtf8(e.what());}
        report["integrity"]=integrity;
        try{N::saveJson(root+"/operator/final.json",report);}catch(...){integrity=false;}
        return {{"integrity",integrity},{"nativeSaved",report.value("nativeSaved").toBool()},
            {"completedVerified",report.value("completedVerified").toBool()},{"partialUnverified",report.value("partialUnverified").toBool()}};
    }

void OrdinaryNonblindFixture::applicationAvailable(){
        // Fail before any fixture egress if raw duplicate-member protection regresses.
        if(!N::object(R"({"a":1,"a":2})").isEmpty()||
           !N::object(R"({"outer":[{"frameId":"private","frame\u0049d":"public"}]})").isEmpty()||
           !N::object(R"({"outer":[{"a":1},{"a":2}],"b":"\"a\""})").contains("outer"))
            qFatal("strict raw JSON member fixture failed");
        QString parsed;
        N::object(R"({"a":1,"a":2})",&parsed);
        if(parsed!="duplicate_member")qFatal("strict diagnostic duplicate category failed");
        N::object(R"({"a":)",&parsed);
        if(parsed!="syntax_invalid")qFatal("strict diagnostic syntax category failed");
        N::object("[]",&parsed);
        if(parsed!="not_object")qFatal("strict diagnostic object category failed");
        ProviderFinalEgressGuard::Markers marker;
        marker.add("fixture-private-source");
        if(N::privacyCategory(N::privacyFailure("safe visible scene",marker))!="none"||
           N::privacyCategory(N::privacyFailure("fixture-private-source",marker))!="stable_identity_or_marker"||
           N::privacyCategory(N::privacyFailure(QJsonObject{{"path","harmless"}},marker))!="forbidden_field"||
           N::keyShape(QJsonObject{{"version",1},{"unrecognized-synthetic-key",true}},{"version"})!=
                QJsonObject{{"known",QJsonArray{"version"}},{"unknownCount",1},{"totalCount",2}})
            qFatal("strict diagnostic privacy/shape category failed");
        const auto mode=qgetenv(objectiveFlag);
        if(!mode.isEmpty()&&mode!="0"&&mode!="1")qFatal("Unknown operator objective fixture mode");
        objective=mode=="1";
        root=N::safeRoot(true);if(root.isEmpty())qFatal("Use a fresh empty isolated temp directory in ANTCUT_ORDINARY_NONBLIND_ROOT");
        for(auto dir:{"inbox","operator","operator/media","operator/completed","operator/settings"})
            if(!QDir().mkpath(root+"/"+dir))qFatal("Cannot create isolated operator directories");
        library=root+"/operator/library";
        for(auto key:{"ANTCUT_RECOGNIZED_CREATIVE_DELEGATION_ENABLE","ANTCUT_PROMPT_CREATIVE_INTERPRETATION_ENABLE",
            "ANTCUT_SOURCE_UNDERSTANDING_RECOGNIZE_COMPOSE_ENABLE","ANTCUT_SOURCE_UNDERSTANDING_CAPTURE"})qunsetenv(key);
        for(auto key:{"ANTCUT_ORDINARY_WHOLE_SUBMIT_ENABLE","ANTCUT_ORDINARY_WHOLE_ADMISSION_ENABLE",
            "ANTCUT_SOURCE_UNDERSTANDING_ENABLE","ANTCUT_SOURCE_AUDIO_CACHE_ENABLE","ANTCUT_SOURCE_UNDERSTANDING_PLAN_ENABLE",
            "ANTCUT_RECOGNIZED_WHOLE_VISUAL_ROUTE_ENABLE","ANTCUT_RECOGNIZED_CREATIVE_TRANSPORT_ENABLE",
            "ANTCUT_RECOGNIZED_CREATIVE_NATIVE_QUALIFICATION_ENABLE"})qputenv(key,"1");
        QCoreApplication::setOrganizationName("AntCutOrdinaryNonblindFixture");
        QCoreApplication::setApplicationName("ordinary-nonblind");
        QSettings::setDefaultFormat(QSettings::IniFormat);QSettings::setPath(QSettings::IniFormat,QSettings::UserScope,root+"/operator/settings");
        QQuickStyle::setStyle("Basic");registerMediaTypes();
    }

void OrdinaryNonblindFixture::qmlEngineAvailable(QQmlEngine*engine){
        try{
            for(int i=0;i<3;++i){
                const auto path=renderSource(root+QString("/operator/media/source-%1.mp4").arg(i+1,2,10,QChar('0')),i,objective);
                const auto digest=sha(path);
                require(!path.isEmpty()&&SourceUnderstandingCatalog::fingerprint(digest),"exact generated source SHA");
                paths.append(path);digests.append(digest);
            }
            endpoint=std::make_unique<Endpoint>();endpoint->captureImages=true;
            media=std::make_unique<MediaEngine>();studio=std::make_unique<Studio>(library,media.get());Store db(library);
            const auto url=endpoint->url().section('?',0,0);
            require(studio->saveConnection({{"id",vision},{"name","隔离识别模型"},{"kind","api"},{"model","image-model"},
                {"vision",true},{"visionModel","image-model"},{"visionAuto",false},{"endpoint",url}}),studio->error());
            require(studio->saveConnection({{"id",planner},{"name","隔离剪辑模型"},{"kind","api"},{"model","edit-model"},
                {"visionAuto",false},{"endpoint",url}}),studio->error());
            studio->newProject("独立普通草稿体验");pid=studio->projectId();
            QVariantList urls;for(const auto&path:paths)urls.append(QUrl::fromLocalFile(path));
            studio->importBinUrls(urls);wait([&]{return db.get("documents",pid).value("assets").toArray().size()==3&&!studio->busy();},"actual synthetic imports");
            studio->setActiveConnectionId(vision);original=db.get("documents",pid);
            markers=paths+digests+QStringList{pid,vision,planner};
            QJsonArray sources;
            for(qsizetype i=0;i<paths.size();++i){markers.append(QFileInfo(paths.at(i)).fileName());
                sources.append(QJsonObject{{"file",QFileInfo(paths.at(i)).fileName()},{"sha256",digests.at(i)}});}
            for(auto v:original.value("assets").toArray())markers.append(v.toObject().value("id").toString());
            N::saveJson(root+"/operator/fixture.json",{{"marker","antcut-ordinary-nonblind-v1"},{"projectId",pid},
                {"sources",sources},{"initialDocument",original},{"goal",goal()},
                {"diagnosticReplay",qEnvironmentVariableIntValue("ANTCUT_ORDINARY_NONBLIND_DIAGNOSTIC_REPLAY")==1}});
            if(objective){
                // Private fixture record; never passed to the bridge candidate.
                N::saveJson(root+"/operator/objective-fixture.json",
                      {{"marker","antcut-ordinary-objective-three-scenes-v1"},{"goal",goal()},{"variantCount",3}});
            }
            bridge=std::make_unique<N::FileBridge<Endpoint>>(*endpoint,root,markers,[this](const QString&stage){return authorized(stage);});
            QObject::connect(&poller,&QTimer::timeout,this,[this]{if(bridge)bridge->poll();});poller.start(100);
            auto *c=engine->rootContext();c->setContextProperty("studio",studio.get());c->setContextProperty("media",media.get());
            c->setContextProperty("nonblindFixture",this);c->setContextProperty("nonblindCaptureDirectory",root+"/operator");
        }catch(const std::exception&e){qFatal("Nonblind fixture setup: %s",e.what());}
    }
QUICK_TEST_MAIN_WITH_SETUP(ordinary_whole_nonblind_ui,OrdinaryNonblindFixture)
#endif
#include "driver.moc"
