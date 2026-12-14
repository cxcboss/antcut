// W62C-d fixture-only test proposal. A positive needs the independent R5
// terminal correction. The fixture never invokes any approval or popup API.
#ifndef Q_MOC_RUN
#define main w62c_existing_source_fixture_not_invoked
#include "../source_understanding_host_actual.cpp"
#undef main
#include "../native_acceptance_capture.h"
#include "normaldraftintentwire.h"
#include "rolecompositionsemanticowner.h"
#include "rolecompositioncommit.h"
#include "sourceunderstandingrecognitionview.h"
#include <QtEndian>
#include <QCryptographicHash>
#include <QRegularExpression>
#include <QMap>
#include "strictwire.h"
#include <cmath>

namespace {
void writeSynthetic(const QString &path,const QByteArray &bytes) {
    QFile f(path);
    require(f.open(QIODevice::WriteOnly|QIODevice::NewOnly)&&f.write(bytes)==bytes.size()&&f.flush(),"synthetic fixture bytes");
}
QByteArray tone(int ms,int hz,int amp) {
    constexpr int rate=16000;
    const int n=ms*16;
    QByteArray b;
    auto u32=[&](quint32 a){char v[4];qToLittleEndian(a,v);b.append(v,4);};
    auto u16=[&](quint16 a){char v[2];qToLittleEndian(a,v);b.append(v,2);};
    b.append("RIFF");u32(36+n*2);b.append("WAVEfmt ");u32(16);u16(1);u16(1);u32(rate);u32(rate*2);u16(2);u16(16);
    b.append("data");u32(n*2);
    for(int i=0;i<n;++i)u16(quint16(qint16(amp*std::sin(2*3.141592653589793*hz*i/rate))));
    return b;
}
// Read-only synthetic oracle independent of the role commit implementation.
bool exactSavedRows(const QJsonArray &rows,const QJsonObject &receipt,const QStringList &ids,const QString &srtSha) {
    if(ids.size()!=5||rows.size()!=6)return false;
    const auto rowMatches=[](QJsonObject r,const QString &asset,const QString &track,int at,int in,int duration,double volume) {
        return r.value("assetId")==asset&&r.value("track")==track&&r.value("startMs")==at&&
            r.value("inMs")==in&&r.value("durationMs")==duration&&r.value("volume")==volume;
    };
    if(!rowMatches(rows.at(0).toObject(),ids.at(1),"video",0,900,2500,1)||
       !rowMatches(rows.at(1).toObject(),ids.at(0),"video",2500,900,2500,1)||
       !rowMatches(rows.at(2).toObject(),ids.at(2),"voice",0,0,5000,1)||
       !rowMatches(rows.at(3).toObject(),ids.at(3),"audio",0,0,3000,.25))return false;
    const auto associations=receipt.value("authoredAssociations").toObject();
    if(associations.size()!=2)return false;
    QSet<QString> fresh;
    for(int i=0;i<6;++i){
        const auto r=rows.at(i).toObject();
        const auto id=r.value("id").toString();
        if(id.isEmpty()||ids.contains(id)||fresh.contains(id))return false;
        fresh.insert(id);
        if(i<4)continue;
        const int n=i-3,at=n==1?400:3000,end=n==1?1100:4500;
        const auto cue=associations.value(id).toObject();
        // Subtitle clips use empty assetId; their source linkage is the sealed
        // authored association, not a synthetic clip row invented by this QA.
        const auto cueText=n==1?QStringLiteral("W62C-PRIVATE-CAPTION-ONE"):QStringLiteral("W62C-PRIVATE-CAPTION-TWO");
        if(!rowMatches(r,{},"subtitle",at,0,end-at,1)||r.value("text")!=cueText||
            !W62CRawWire::keys(cue,{"assetId","authoredIndex","contentId","ordinal","receipt","rowHash","sourceEndMs",
                "sourceStartMs","timelineOffsetMs","timelineStartMs"})||cue.value("assetId")!=ids.at(4)||
            cue.value("contentId")!=srtSha||cue.value("ordinal")!=n||cue.value("authoredIndex")!=n||
            cue.value("sourceStartMs")!=at||cue.value("sourceEndMs")!=end||
            cue.value("timelineStartMs")!=at||cue.value("timelineOffsetMs")!=0||
            !SourceUnderstanding::fingerprint(cue.value("receipt").toString())||
            !SourceUnderstanding::fingerprint(cue.value("rowHash").toString()))return false;
    }
    return true;
}
// Same deterministic synthetic role/offset oracle as the independently
// proven B2 native harness. Only actual opaque aliases in this wire are used.
QJsonObject proposal(const QJsonObject &p) {
    QJsonArray pictures;QString voice,music,srt;
    for(auto v:p.value("sources").toArray()){
        const auto row=v.toObject();const auto alias=row.value("source").toString();
        if(row.value("kind")=="video")pictures.append(alias);
        else if(row.value("kind")=="subtitle")srt=alias;
        else if(row.value("kind")=="audio"&&row.value("durationMs")==5000)voice=alias;
        else if(row.value("kind")=="audio"&&row.value("durationMs")==3000)music=alias;
    }
    require(pictures.size()==2&&!voice.isEmpty()&&!music.isEmpty()&&!srt.isEmpty(),"distinct actual opaque role candidates");
    return {{"version",2},{"turn",p.value("turn")},{"kind","draft"},
        {"goal",QJsonObject{{"purpose","coherent_sequence"},{"pace","delegated"},{"visualPriority","coherence"}}},
        {"picture",QJsonObject{{"policy","delegate_bounded"},{"sources",pictures}}},
        {"duration",QJsonObject{{"mode","fixed"},{"minMs",5000},{"maxMs",5000}}},
        {"voice",QJsonObject{{"state","use"},{"source",voice},{"placement","whole_at_zero"},{"gainBp",10000}}},
        {"music",QJsonObject{{"state","use"},{"source",music},{"placement","whole_at_zero"},{"gainBp",2500}}},
        {"captions",QJsonObject{{"state","use"},{"source",srt},{"placement","authored_clock_at_zero"}}},
        {"protections",QJsonObject{{"preserveVideoAudio",true},{"currentCanvas",true},{"noGenerated",true},{"noExport",true}}},
        {"unknowns",QJsonArray{}}};
}
QJsonObject picturePlan(const QJsonObject &p) {
    QJsonArray result;
    const auto slotRows=p.value("slots").toArray(),videos=p.value("videos").toArray();
    require(slotRows.size()==2&&videos.size()==2,"actual bounded two-picture projection");
    for(const auto &scene:QStringList{"azure backdrop","crimson backdrop"}){
        bool found=false;
        for(auto v:videos){
            const auto video=v.toObject();
            for(auto o:video.value("observations").toArray()){
                const auto obs=o.toObject();
                if(obs.value("semantic").toObject().value("scene")!=scene)continue;
                const auto at=obs.value("sampleMs").toInteger(-1);
                require(at>=0&&!obs.value("observation").toString().isEmpty()&&
                        !video.value("source").toString().isEmpty(),"actual already observed image");
                result.append(QJsonObject{{"slot",slotRows.at(result.size()).toObject().value("slot")},
                    {"source",video.value("source")},{"sourceInMs",qBound<qint64>(qint64(0),at-100,qint64(3500))},
                    {"durationMs",2500},{"timelineStartMs",result.isEmpty()?0:2500},{"observation",obs.value("observation")}});
                found=true;break;
            }
            if(found)break;
        }
        require(found,"picture choice must come from real image observations");
    }
    return {{"version",1},{"dispatch",p.value("dispatch")},{"segments",result}};
}
}
#endif

#include "studio.h"
#include "media/mediaengine.h"
#include <QCryptographicHash>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickStyle>
#include <QSettings>
#include <QTemporaryDir>
#include <QTimer>
#include <QtQuickTest/quicktest.h>
#include <memory>

class NormalRoleConsentUiFixture final:public QObject {
    Q_OBJECT
    QTemporaryDir sandbox;
    std::unique_ptr<Endpoint> endpoint;
    std::unique_ptr<MediaEngine> media;
    std::unique_ptr<Studio> studio;
    QTimer responseTimer;
    QString mode_, root, pid, peer, parentJob, capture, wireError;
    const QString goal_=QStringLiteral("帮我剪一个自然的小片");
    QStringList originalPaths,originalHashes,originalIds,originalNames,privateMarkers;
    QSet<QString> priorJobs, scenes;
    QJsonObject beforeDocument,beforeHead,beforePeer,beforePeerHead;
    QJsonArray beforeHistory;
    QJsonArray wireObserved;
    bool baselineSet=false, sawAuthorization=false, pendingBodyClean=false, sawPrivateBody=false;
    int responses=0;
    bool noDecodedPrivateMarker(const QJsonObject &body,const QStringList &extra={}) {
        const bool clean=W62CRawWire::clean(body,privateMarkers+extra);
        sawPrivateBody|=!clean;
        return clean;
    }
    void respondToActualRequest(){
        if(!endpoint->pending||!wireError.isEmpty())return;
        try{
            const int post=int(endpoint->models.size());
            const auto model=endpoint->models.last();
            // Raw body hash is retained even when strict admission rejects.
            QJsonObject projection{{"number",post},
                {"model",QStringList{"text-plan","image-model"}.contains(model)?model:QStringLiteral("unexpected")},
                {"bodySha256",QString::fromLatin1(W62CRawWire::digest(endpoint->lastRaw))}};
            wireObserved.append(projection);
            require(post==responses+1&&!sawAuthorization&&pendingBodyClean&&
                (post==1||(mode_=="positive"&&post>=2&&post<=4)),
                "real request order / no credentials or private fields");
            const auto actualUser=W62CRawWire::userMessage(endpoint->lastRaw,post);
            QJsonObject answer;
            if(post==1){
                const auto req=W62CRawWire::object(actualUser.toString().toUtf8());
                const auto shape=NormalDraftIntentWire::inspect(req);
                require(bool(shape)&&req.value("intentText")==goal_&&noDecodedPrivateMarker(req)&&
                    shape.kinds.size()==5,"same typed goal and exact first text-only source projection");
                QMap<QString,int> byKindClock;
                for(auto it=shape.kinds.begin();it!=shape.kinds.end();++it)
                    ++byKindClock[it.value()+u':'+QString::number(shape.durations.value(it.key()))];
                require(byKindClock==QMap<QString,int>{{"video:6000",2},{"audio:5000",1},{"audio:3000",1},{"subtitle:0",1}},
                    "first disclosure exact source types and known clocks, no extra source");
                projection.insert("images",0);
                answer=proposal(req);
            }else if(post==2||post==3){
                const auto markers=privateMarkers+QStringList{goal_};
                const bool clean=W62CRawWire::clean(actualUser,markers);
                sawPrivateBody|=!clean;
                require(clean,"no private decoded visual content marker");
                const auto actual=W62CRawWire::visual(actualUser,markers);
                const auto &frames=actual.frames;
                projection.insert("images",int(actual.images.size()));
                projection.insert("jpegSha256",actual.imageHashes);
                QJsonArray observed;QString scene;
                for(qsizetype i=0;i<frames.size();++i){
                    const auto request=frames.at(i).toObject();const auto &img=actual.images.at(i);
                    require(!img.isNull(),"nonempty actual JPEG");
                    const auto px=img.pixelColor(img.width()/2,img.height()/2);
                    const auto measured=px.blue()>px.red()+60&&px.blue()>px.green()+60?QStringLiteral("azure backdrop"):
                        (px.red()>px.blue()+60&&px.red()>px.green()+60?QStringLiteral("crimson backdrop"):QString{});
                    const auto start=request.value("startMs").toInteger(-1),end=request.value("endMs").toInteger(-1),
                        at=request.value("sampleMs").toInteger(-1);
                    require(!measured.isEmpty()&&(scene.isEmpty()||scene==measured)&&request.size()==4&&
                        !request.value("frameId").toString().isEmpty()&&start>=0&&at>=start&&at<end&&end<=6000,
                        "one actual scoped source, monotone bounded sample clock");
                    scene=measured;
                    observed.append(QJsonObject{{"frameId",request.value("frameId")},{"scene",scene},
                        {"events",QJsonArray{"stationary view"}},{"visibleText",QJsonArray{}}});
                }
                require(!scenes.contains(scene),"two distinct actual synthetic picture sources");
                scenes.insert(scene);
                answer={{"frames",observed}};
            }else{
                const auto req=W62CRawWire::object(actualUser.toString().toUtf8());
                Store db(root);const auto q=SourceRecognitionView::currentQueue(db,pid);
                require(baselineSet&&db.get("documents",pid)==beforeDocument&&
                    !q.active&&q.job.value("status")=="completed"&&q.manifest.value("assets").toObject().size()==5&&
                    noDecodedPrivateMarker(req,QStringList{goal_})&&W62CRawWire::pictureOnlyPlanner(req,scenes),
                    "strict picture-only planner after durable recognition, before any native edit");
                projection.insert("images",0);
                answer=picturePlan(req);
            }
            wireObserved.replace(wireObserved.size()-1,projection);
            ++responses;
            endpoint->answer(1,0,QString::fromUtf8(QJsonDocument(answer).toJson(QJsonDocument::Compact)));
        }catch(const std::exception &e){
            wireError=QString::fromUtf8(e.what());
            responseTimer.stop();
            if(endpoint->pending){endpoint->pending->abort();endpoint->pending=nullptr;}
        }
    }
public:
    Q_INVOKABLE QString mode()const{return mode_;}
    Q_INVOKABLE QString project()const{return pid;}
    Q_INVOKABLE QString goal()const{return goal_;}
    Q_INVOKABLE QString recipient()const{return QStringLiteral("127.0.0.1:%1").arg(endpoint->server.serverPort());}
    Q_INVOKABLE QStringList fixtureSourceNames()const{return originalNames;}
    Q_INVOKABLE int posts()const{return endpoint?int(endpoint->models.size()):0;}
    Q_INVOKABLE QString error()const{return wireError;}
    Q_INVOKABLE bool holdBaseline(){
        if(baselineSet||posts()!=0||studio->projectId()!=pid||studio->busy())return false;
        Store db(root);
        beforeDocument=db.get("documents",pid);beforeHead=db.get("projects",pid);
        beforePeer=db.get("documents",peer);beforePeerHead=db.get("projects",peer);beforeHistory=db.history(pid);
        priorJobs=jobIds(db);
        baselineSet=beforeDocument.value("id")==pid&&beforeHead.value("id")==pid&&beforePeer.value("id")==peer&&
            beforePeerHead.value("id")==peer&&beforeDocument.value("assets").toArray().size()==5&&
            beforeDocument.value("clips").toArray().isEmpty()&&studio->exportTasks().isEmpty();
        return baselineSet;
    }
    Q_INVOKABLE bool observeReviewOwner(){
        if(!baselineSet||!parentJob.isEmpty()||posts()!=1)return false;
        Store db(root);QString id;
        for(auto v:db.list("jobs")){
            const auto job=v.toObject();const auto next=job.value("id").toString();
            if(job.value("projectId")!=pid||priorJobs.contains(next))continue;
            if(next.isEmpty()||!id.isEmpty()||job.value("status")!="awaiting_input"||
               job.value("stage")!="readonly_intent_review"||job.value("messageId").toString().isEmpty())return false;
            id=next;
        }
        parentJob=id;
        return !parentJob.isEmpty();
    }
    Q_INVOKABLE QVariantMap observation()const{
        if(!baselineSet||parentJob.isEmpty())return {};
        Store db(root);
        const auto after=db.get("documents",pid),head=db.get("projects",pid),job=db.get("jobs",parentJob),
            receipt=db.get(RoleCompositionCommit::receiptSpace,parentJob),child=db.get("normalDraftRoleHandoff/v1/child",parentJob);
        const auto q=SourceRecognitionView::currentQueue(db,pid);
        const auto parentOwner=job.value("messageId").toString();
        const bool applied=db.applied(RoleCompositionCommit::appliedKey(parentJob)),round=db.hasRoundEdits(pid,parentJob);
        int newJobs=0;
        for(auto v:db.list("jobs")){
            const auto row=v.toObject();
            if(row.value("projectId")==pid&&!priorJobs.contains(row.value("id").toString()))++newJobs;
        }
        const bool exactReceipt=receipt.value("version")==2&&receipt.value("projectId")==pid&&
            receipt.value("jobId")==parentJob&&!parentOwner.isEmpty()&&receipt.value("ownerId")==parentOwner&&
            receipt.value("beforeHash")==ScopeEvidence::snapshotHash(beforeDocument)&&receipt.value("afterHash")==ScopeEvidence::snapshotHash(after)&&
            receipt.value("beforeRevision")==beforeDocument.value("revision")&&receipt.value("afterRevision")==after.value("revision")&&
            job.value("roleCompositionV2Receipt")==SourceUnderstanding::hash(receipt);
        return QJsonObject{{"status",job.value("status")},{"stage",job.value("stage")},{"phase",job.value("phase")},
            {"pendingAv",job.value("status")=="failed"&&job.value("phase")=="部分已保存"&&
                job.value("error")=="草稿已保存，画面与声音待核对。"&&job.value("outcomePartial")==true&&
                job.value("outcomeNotVerified")==true&&job.value("outcomeVerified")!=true&&job.value("wantsExport")==false},
            {"newJobs",newJobs},{"child",!child.isEmpty()},{"queue",!q.key.isEmpty()},
            {"recognized",!q.key.isEmpty()&&!q.active&&q.job.value("status")=="completed"&&q.manifest.value("assets").toObject().size()==5},
            {"documentUnchanged",after==beforeDocument},{"headUnchanged",head==beforeHead},{"historyUnchanged",db.history(pid)==beforeHistory},
            {"assetRowsUnchanged",after.value("assets")==beforeDocument.value("assets")},
            {"revisionDelta",after.value("revision").toInteger()-beforeDocument.value("revision").toInteger()},
            {"exactSavedRows",exactSavedRows(after.value("clips").toArray(),receipt,originalIds,originalHashes.value(4))},
            {"clipCount",int(after.value("clips").toArray().size())},{"oneAiRound",db.hasSingleActiveAIRoundEdit(pid,parentJob)},
            {"noNativeWrite",!applied&&!round&&receipt.isEmpty()},{"exactReceipt",exactReceipt},{"applied",applied},
            {"peerUnchanged",db.get("documents",peer)==beforePeer&&db.get("projects",peer)==beforePeerHead},
            {"exportsEmpty",studio->exportTasks().isEmpty()&&db.get("app","manualExport").isEmpty()}}.toVariantMap();
    }
    Q_INVOKABLE bool originalsUnchanged()const{
        for(qsizetype i=0;i<originalPaths.size();++i)if(sha(originalPaths.at(i))!=originalHashes.at(i))return false;
        return originalPaths.size()==5;
    }
    // Evidence contains only fixed UI events, booleans and actual synthetic
    // request digests. No raw body, path, token, source alias or Store ID.
    Q_INVOKABLE bool record(const QStringList &events,bool reachedFinalChecks,bool displayedScope,bool actualScroll){
        try{
            const bool intact=originalsUnchanged();
            const bool completeWire=wireError.isEmpty()&&!sawAuthorization&&!sawPrivateBody&&wireObserved.size()==posts();
            const QStringList allowed{"text-opened","text-closed","review-opened","create-click","review-about-to-hide",
                "review-closed","recognition-about-to-show","recognition-opened","recognition-approve-click",
                "recognition-reject-click","recognition-closed","review-reject-click"};
            for(const auto &e:events)require(allowed.contains(e),"known test event");
            NativeAcceptanceCapture::json(capture,"ui-fixture.json",
                {{"case",mode_},{"events",QJsonArray::fromStringList(events)},{"wire",wireObserved},
                 {"actualPosts",posts()},{"repliesIssued",responses},{"wireCheckError",!wireError.isEmpty()},
                 {"authorizationHeaderSeen",sawAuthorization},{"privateWireFieldsObserved",sawPrivateBody},
                 {"reachedFinalChecks",reachedFinalChecks},{"originalsUnchanged",intact},
                 {"displayedNativeScopeVerified",displayedScope},{"genuineScopeWheelObserved",actualScroll},
                 {"observation",QJsonObject::fromVariantMap(observation())}});
            return completeWire&&intact&&(!reachedFinalChecks||displayedScope==(mode_!="reject-create"));
        }catch(const std::exception &e){wireError=QString::fromUtf8(e.what());return false;}
    }
public slots:
    void applicationAvailable(){
        mode_=qEnvironmentVariable("ANTCUT_W62C_QML_FIXTURE_CASE");
        require(QStringList{"positive","reject-create","reject-recognition"}.contains(mode_),"one registered fixture case per process");
        qunsetenv("ANTCUT_SOURCE_UNDERSTANDING_CAPTURE");
        for(auto key:{"ANTCUT_READONLY_INTENT_PROPOSAL_ENABLE","ANTCUT_ORDINARY_WHOLE_SUBMIT_ENABLE",
                      "ANTCUT_ORDINARY_WHOLE_ADMISSION_ENABLE"})qunsetenv(key);
        for(auto key:{"ANTCUT_NORMAL_DRAFT_INTENT_V2_ENABLE","ANTCUT_NORMAL_DRAFT_ROLE_HANDOFF_ENABLE","ANTCUT_NORMAL_DRAFT_ROLE_UI_ENABLE",
            "ANTCUT_SOURCE_UNDERSTANDING_ENABLE","ANTCUT_SOURCE_UNDERSTANDING_LOCAL_KINDS_ENABLE","ANTCUT_SOURCE_AUDIO_CACHE_ENABLE",
            "ANTCUT_SOURCE_UNDERSTANDING_RECOGNIZE_COMPOSE_ENABLE","ANTCUT_ROLE_COMPOSITION_V2_ENABLE","ANTCUT_ROLE_COMPOSITION_UNIVERSE_ENABLE",
            "ANTCUT_ROLE_COMPOSITION_OPTIONAL_ROLES_ENABLE","ANTCUT_ROLE_COMPOSITION_SEMANTIC_ENABLE"})qputenv(key,"1");
        QCoreApplication::setOrganizationName("AntCutW62CRoleConsentUiFixture");
        QCoreApplication::setApplicationName("w62c-role-consent-ui-fixture");
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat,QSettings::UserScope,sandbox.path());
        QQuickStyle::setStyle("Basic");
        registerMediaTypes();
    }
    void qmlEngineAvailable(QQmlEngine *engine){
        try{
            require(sandbox.isValid(),"isolated W62C UI fixture");
            capture=NativeAcceptanceCapture::folder("w62c-qml-role-"+mode_);
            const auto voice=sandbox.filePath("w62c-private-narration.wav"),music=sandbox.filePath("w62c-private-music.wav"),
                original=sandbox.filePath("w62c-private-source-audio.wav"),srt=sandbox.filePath("w62c-private-original-captions.srt");
            writeSynthetic(voice,tone(5000,1000,7000));writeSynthetic(music,tone(3000,370,8000));writeSynthetic(original,tone(6000,640,7000));
            writeSynthetic(srt,"1\n00:00:00,400 --> 00:00:01,100\nW62C-PRIVATE-CAPTION-ONE\n\n2\n00:00:03,000 --> 00:00:04,500\nW62C-PRIVATE-CAPTION-TWO\n");
            originalPaths=QStringList{makeVideo(sandbox,"w62c-private-red","red"),makeVideo(sandbox,"w62c-private-blue","blue",original),
                QFileInfo(voice).canonicalFilePath(),QFileInfo(music).canonicalFilePath(),QFileInfo(srt).canonicalFilePath()};
            for(const auto &path:originalPaths){
                const auto h=sha(path);
                require(!path.isEmpty()&&includesPath(QFileInfo(sandbox.path()).canonicalFilePath(),path)&&SourceUnderstanding::fingerprint(h),
                    "the exact five owned synthetic originals");
                originalHashes.append(h);
            }
            root=sandbox.filePath("library");endpoint=std::make_unique<Endpoint>();
            endpoint->captureImages=false; // intentionally do not use lossy inherited image parsing
            endpoint->authorizationCheck=[this](const QByteArray&){sawAuthorization=true;return false;};
            endpoint->privateBodyCheck=[this](const QByteArray &raw){
                pendingBodyClean=!raw.contains("W62C-PRIVATE-CAPTION");
                for(const auto &x:privateMarkers)if(!x.isEmpty()&&raw.contains(x.toUtf8()))pendingBodyClean=false;
                sawPrivateBody|=!pendingBodyClean;
                return true; // record a deterministic failure without throwing across the socket signal
            };
            media=std::make_unique<MediaEngine>();studio=std::make_unique<Studio>(root,media.get());
            require(studio->saveConnection({{"id","w62c-synthetic-loopback"},{"name","W62C synthetic loopback"},{"kind","api"},
                {"model","text-plan"},{"vision",true},{"visionModel","image-model"},{"visionAuto",false},
                {"endpoint",endpoint->url().section('?',0,0)}}),studio->error());
            studio->newProject("W62C independent synthetic peer");peer=studio->projectId();
            studio->newProject("W62C private current fixture");pid=studio->projectId();
            require(!peer.isEmpty()&&!pid.isEmpty()&&peer!=pid,"distinct fixture projects");
            studio->setActiveConnectionId("w62c-synthetic-loopback");
            QVariantList urls;for(const auto &p:originalPaths)urls.append(QUrl::fromLocalFile(p));studio->importBinUrls(urls);
            Store db(root);
            wait([&]{return db.get("documents",pid).value("assets").toArray().size()==5&&!studio->busy();},"actual native five source imports",30000);
            require(RoleCompositionSemanticOwner::compile(goal_,db.get("documents",pid)).isEmpty(),"ordinary language, not old role grammar");
            privateMarkers=originalPaths+originalHashes+QStringList{pid,peer,QStringLiteral("W62C private current fixture"),
                QStringLiteral("W62C-PRIVATE-CAPTION"),QStringLiteral("w62c-private-"),sandbox.path(),root};
            const auto rows=db.get("documents",pid).value("assets").toArray();
            for(const auto &path:originalPaths){
                int matches=0;
                for(auto v:rows){
                    const auto row=v.toObject();
                    if(row.value("path")!=path)continue;
                    const auto id=row.value("id").toString(),name=QFileInfo(path).fileName();
                    require(!id.isEmpty()&&!name.isEmpty()&&row.value("name")==name,"fixture source identity and exact synthetic basename");
                    originalIds.append(id);originalNames.append(name);++matches;
                }
                require(matches==1,"one native source identity per exact imported file");
            }
            for(auto v:rows)
                for(const auto &k:QStringList{"id","name","path","contentId"})privateMarkers.append(v.toObject().value(k).toString());
            require(posts()==0,"fixture setup must not submit");
            connect(&responseTimer,&QTimer::timeout,this,[this]{respondToActualRequest();});
            // Respond at the earliest real timer turn, including the ordinary
            // text modal exit transition (never synthesize a late reply event).
            responseTimer.start(1);
            engine->rootContext()->setContextProperty("studio",studio.get());
            engine->rootContext()->setContextProperty("media",media.get());
            engine->rootContext()->setContextProperty("roleUiFixture",this);
        }catch(const std::exception &e){qFatal("W62C synthetic fixture setup: %s",e.what());}
    }
};
QUICK_TEST_MAIN_WITH_SETUP(normal_role_consent_native_ui,NormalRoleConsentUiFixture)
#include "driver.moc"
