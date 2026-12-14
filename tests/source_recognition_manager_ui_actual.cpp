// Real Studio, local synthetic pixels, and actual source-recognition QML
// dialog. Original single-source native fixture remains independently runnable.
#define main prior_manual_recognition_main
#include "source_understanding_host_actual.cpp"
#undef main
#include "core/sourceunderstandingcatalog.h"
#include "sourceunderstandingrecognitionview.h"
#include <QQmlEngine>
#include <QQmlContext>
#include <QQmlComponent>
#include <QQuickWindow>
#include <QQuickItem>
#include <QQuickStyle>
#include <QScreen>
#include <QDateTime>
#include <QJSValue>
#include <QtTest/QSignalSpy>
#include <QtTest/QTest>
namespace C=SourceUnderstandingCatalog;
namespace V=SourceRecognitionView;
namespace {
void noPost(Endpoint&ep,int count,int ms=500){
    QElapsedTimer clock;clock.start();while(clock.elapsed()<ms){QCoreApplication::processEvents(QEventLoop::AllEvents,20);QThread::msleep(4);}
    require(ep.models.size()==count&&!ep.pending,"unexpected automatic source upload");
}
QJsonArray xy(const QPointF&p){return {p.x(),p.y()};}
QJsonArray rect(const QRectF&r){return {r.x(),r.y(),r.width(),r.height()};}
QJsonObject windowGeometry(QQuickWindow*w){
    if(!w)return {};
    const auto *content=w->contentItem();const auto *screen=w->screen();
    return {{"geometry",rect(w->geometry())},{"frameGeometry",rect(w->frameGeometry())},
        {"visible",w->isVisible()},{"exposed",w->isExposed()},{"devicePixelRatio",w->devicePixelRatio()},
        {"contentBounds",content?rect(content->boundingRect()):QJsonArray{}},
        {"contentScene",content?rect(content->mapRectToScene(content->boundingRect())):QJsonArray{}},
        {"screenGeometry",screen?rect(screen->geometry()):QJsonArray{}}};
}
// Keep the original target, predicate, event ordering and physical click.
// Geometry alone is diagnostic: no text, provider fields or source IDs.
void clickGeometry(QQuickWindow*w,QQuickItem*item,const QString&name,const QPoint&pt,bool inWindow,const QString&phase){
    const auto center=QPointF(item->width()/2,item->height()/2);
    const auto scene=item->mapToScene(center);
    const bool hasWindow=item->window()!=nullptr;
    const auto global=hasWindow?item->mapToGlobal(center):QPointF{};
    const auto *content=w->contentItem();
    QJsonArray visual,objects;
    for(auto *ancestor=item;ancestor&&visual.size()<24;ancestor=ancestor->parentItem()){
        visual.append(QJsonObject{{"class",ancestor->metaObject()->className()},
            {"name",ancestor->objectName()},{"localRect",rect(ancestor->boundingRect())},
            {"sceneRect",rect(ancestor->mapRectToScene(ancestor->boundingRect()))},
            {"position",xy(QPointF(ancestor->x(),ancestor->y()))},
            {"visible",ancestor->isVisible()},{"enabled",ancestor->isEnabled()},
            {"clip",ancestor->clip()},{"z",ancestor->z()},{"opacity",ancestor->opacity()},
            {"sameWindow",ancestor->window()==w},
            {"pointLocal",xy(ancestor->mapFromScene(pt))},
            {"pointContained",ancestor->contains(ancestor->mapFromScene(pt))}});
    }
    // Popup QObject ownership can differ from its visual Overlay parent.
    for(auto *owner=static_cast<QObject*>(item);owner&&objects.size()<24;owner=owner->parent()){
        objects.append(QJsonObject{{"class",owner->metaObject()->className()},
            {"name",owner->objectName()}});
    }
    QJsonObject row{{"name",name},{"phase",phase},{"itemWindowMatches",item->window()==w},
        {"mainWindow",windowGeometry(w)},{"itemWindow",windowGeometry(item->window())},
        {"centerLocal",xy(center)},{"mapToScene",xy(scene)},{"clickScene",xy(pt)},
        {"itemMapFromScene",xy(item->mapFromScene(pt))},
        {"contentMapFromScene",xy(content->mapFromScene(pt))},
        {"mapToGlobal",hasWindow?xy(global):QJsonArray{}},{"mainMapToGlobalClick",xy(w->mapToGlobal(pt))},
        {"mainMapFromGlobal",hasWindow?xy(w->mapFromGlobal(global.toPoint())):QJsonArray{}},
        {"itemMapFromGlobal",hasWindow?xy(item->mapFromGlobal(global)):QJsonArray{}},
        {"inWindow",inWindow},{"visualAncestors",visual},{"objectAncestors",objects}};
    std::cerr<<"D1_CLICK_GEOMETRY "<<QJsonDocument(row).toJson(QJsonDocument::Compact).constData()<<"\n";
}
QQuickItem *visualNamed(QQuickItem*item,const QString&name,int depth=0){
    if(!item||depth>=40)return nullptr;
    if(item->objectName()==name)return item;
    for(auto *child:item->childItems())if(auto *match=visualNamed(child,name,depth+1))return match;
    return nullptr;
}
void renderedMatches(QQuickItem*item,const QString&name,QList<QQuickItem*>&matches,int depth=0){
    if(!item||depth>=40||!item->isVisible())return;
    if(item->objectName()==name)matches.append(item);
    for(auto *child:item->childItems())renderedMatches(child,name,matches,depth+1);
}
QJsonObject visibleItem(QQuickItem*item){
    if(!item)return {{"found",false}};
    QJsonArray visualParents;
    for(auto *parent=item;parent&&visualParents.size()<18;parent=parent->parentItem())
        visualParents.append(QJsonObject{{"class",parent->metaObject()->className()},
            {"bounds",rect(parent->boundingRect())},{"sceneBounds",rect(parent->mapRectToScene(parent->boundingRect()))},
            {"clip",parent->clip()},{"visible",parent->isVisible()}});
    return {{"found",true},{"visible",item->isVisible()},{"enabled",item->isEnabled()},
        {"bounds",rect(item->boundingRect())},{"sceneBounds",rect(item->mapRectToScene(item->boundingRect()))},
        {"visualParents",visualParents}};
}
QJsonObject projectViewFacts(QVariant value,const QStringList&ids){
    if(value.canConvert<QJSValue>())value=value.value<QJSValue>().toVariant();
    const auto map=QJsonObject::fromVariantMap(value.toMap());
    QJsonObject safe;for(const auto *key:{"enabled","routeAvailable","active","canStart","canResume","canStop",
        "total","eligible","processed","partial","limitExceeded","scopeStale"})
        if(map.contains(key))safe[key]=map.value(key);
    QJsonArray states;
    for(const auto &value:map.value("rows").toArray()){
        const auto row=value.toObject();const int index=ids.indexOf(row.value("assetId").toString());
        // Only synthetic row ordinal and public enum state. No IDs, names,
        // routes or source bytes are recorded by this diagnostic.
        states.append(QJsonObject{{"fixtureOrdinal",index},{"state",row.value("state")}});
    }
    safe["states"]=states;return safe;
}
struct Window {
    QQmlEngine engine;
    std::unique_ptr<QObject> root;
    QQuickWindow *window=nullptr;
    // Qt's visible flag is not exposure: the actual initial offscreen
    // fixture had a 1000x660 QWindow but a 0x0 contentItem. Synchronize
    // pending layout/render as in project_interaction::present, then
    // independently require the intended logical viewport.
    bool presented(){
        QCoreApplication::processEvents(QEventLoop::AllEvents,1);
        if(!window->isVisible()||window->size()!=QSize(1000,660))return false;
        const auto frame=window->grabWindow();
        const auto *content=window->contentItem();
        return !frame.isNull()&&window->isExposed()&&content&&
            content->boundingRect()==QRectF(0,0,1000,660)&&window->size()==QSize(1000,660);
    }
    explicit Window(Studio&studio,MediaEngine&media){
        engine.rootContext()->setContextProperty("studio",&studio);
        engine.rootContext()->setContextProperty("media",&media);
        const auto dir=qEnvironmentVariable("ANTCUT_SOURCE_RECOGNITION_UI_DIR");
        require(QFileInfo(QDir(dir).filePath("Main.qml")).isFile(),"actual product QML directory required");
        // Real Main -> Editor material bin, not a duplicate fixture button.
        QQmlComponent component(&engine,QUrl::fromLocalFile(QDir(dir).filePath("Main.qml")));
        root.reset(component.create());
        require(root!=nullptr,component.errorString());window=qobject_cast<QQuickWindow*>(root.get());
        require(window,"actual QML window unavailable");window->resize(1000,660);window->show();
        wait([&]{return presented();},"native rendered QML window 1000x660",5000);
    }
    void click(const QString&name){
        QQuickItem *item=nullptr;
        const auto ready=[&]{
            item=root->findChild<QQuickItem*>(name);
            return item&&item->isVisible()&&item->isEnabled()&&item->width()>1&&item->height()>1;
        };
        // Modal visibility/enabled bindings can precede materialization
        // of their actual overlay geometry. Read the same named control
        // again only after a real frame; never wait on containment or
        // retry a physical click when the geometry oracle fails.
        wait([&]{return ready()&&presented()&&ready();},"presented button "+name,5000);
        const auto pt=item->mapToScene(QPointF(item->width()/2,item->height()/2)).toPoint();
        const bool within=window->contentItem()->contains(window->contentItem()->mapFromScene(pt));
        clickGeometry(window,item,name,pt,within,"beforeOriginalClick");
        if(!within){
            // Preserve the original failure and never retry its click.
            // A second read after one completed polish/render discriminates
            // stale startup geometry from a persistently inaccessible item.
            QCoreApplication::processEvents(QEventLoop::AllEvents,1);
            const bool frameAvailable=!window->grabWindow().isNull();
            auto *settled=root->findChild<QQuickItem*>(name);
            if(settled&&settled->width()>1&&settled->height()>1){
                const auto p=settled->mapToScene(QPointF(settled->width()/2,settled->height()/2)).toPoint();
                clickGeometry(window,settled,name,p,window->contentItem()->contains(
                    window->contentItem()->mapFromScene(p)),"afterOriginalFailurePolish");
            }
            std::cerr<<"D1_FAILURE_POLISH frameAvailable="<<frameAvailable<<" itemAvailable="<<bool(settled)<<"\n";
        }
        require(within,"button outside actual window");
        // Observe the actual emitted button signal, not a direct invocation.
        QSignalSpy clicked(item,SIGNAL(clicked()));
        QTest::mouseClick(window,Qt::LeftButton,Qt::NoModifier,pt);
        QCoreApplication::processEvents(QEventLoop::AllEvents,50);
        std::cerr<<"D1_CLICK_SIGNAL "<<name.toStdString()<<" spyValid="<<clicked.isValid()
                 <<" clickedCount="<<clicked.size()<<"\n";
    }
    void recognitionSnapshot(Studio&studio,const QStringList&ids,const QString&phase){
        QObject *dialog=root->findChild<QObject*>("sourceRecognitionDialog");
        auto *list=root->findChild<QQuickItem*>("sourceRecognitionRows");
        if(!list)list=visualNamed(window->contentItem(),"sourceRecognitionRows");
        QJsonObject state{{"phase",phase},{"window",windowGeometry(window)},
            {"nativeView",projectViewFacts(studio.sourceRecognitionView(),ids)}};
        if(dialog){
            QJsonObject popup{{"found",true}};
            for(const auto *key:{"visible","opened","modal","x","y","width","height"})popup[key]=QJsonValue::fromVariant(dialog->property(key));
            auto *content=dialog->property("contentItem").value<QQuickItem*>();
            popup["content"]=visibleItem(content);
            popup["view"]=projectViewFacts(dialog->property("view"),ids);
            state["dialog"]=popup;
        }else state["dialog"]=QJsonObject{{"found",false}};
        auto rows=visibleItem(list);
        if(list)for(const auto *key:{"count","contentX","contentY","contentWidth","contentHeight","currentIndex"})
            rows[key]=QJsonValue::fromVariant(list->property(key));
        state["list"]=rows;
        QJsonArray labels;
        for(qsizetype i=0;i<ids.size();++i){
            const auto name="recognitionAssetState-"+ids.at(i);
            auto *byObject=root->findChild<QQuickItem*>(name);
            auto *byVisual=visualNamed(list?list:window->contentItem(),name);
            auto a=visibleItem(byObject),b=visibleItem(byVisual);
            // Exact labels here are only the known synthetic state labels.
            if(byObject)a["text"]=byObject->property("text").toString();
            if(byVisual)b["text"]=byVisual->property("text").toString();
            labels.append(QJsonObject{{"fixtureOrdinal",int(i)},{"objectLookup",a},{"visualLookup",b},
                {"sameItem",byObject&&byVisual&&byObject==byVisual}});
        }
        state["labels"]=labels;
        std::cerr<<"D1_RECOGNITION_SNAPSHOT "<<QJsonDocument(state).toJson(QJsonDocument::Compact).constData()<<"\n";
    }
    bool label(const QString&name,const QString&text){
        // Native Qt ListView delegates are visually parented to its
        // contentItem, not owned by the Main QObject. Re-resolve exactly
        // one visible named delegate in the actual current dialog on each
        // read (reuseItems may materialize a new delegate).
        if(!name.startsWith("recognitionAssetState-")||!window->isExposed())return false;
        const auto *dialog=root->findChild<QObject*>("sourceRecognitionDialog");
        if(!dialog||!dialog->property("visible").toBool()||!dialog->property("opened").toBool())return false;
        QList<QQuickItem*> lists;
        renderedMatches(window->contentItem(),"sourceRecognitionRows",lists);
        if(lists.size()!=1)return false;
        auto *list=lists.first();
        QList<QQuickItem*> labels;
        renderedMatches(list,name,labels);
        if(labels.size()!=1)return false;
        auto *item=labels.first();
        if(item->window()!=window||item->width()<=0||item->height()<=0||
           item->property("text").toString()!=text)return false;
        const auto center=item->mapToScene(item->boundingRect().center());
        if(!list->contains(list->mapFromScene(center))||
           !window->contentItem()->contains(window->contentItem()->mapFromScene(center)))return false;
        for(auto *ancestor=item;ancestor;ancestor=ancestor->parentItem()){
            if(!ancestor->isVisible()||ancestor->opacity()<=0||
               (ancestor->clip()&&!ancestor->contains(ancestor->mapFromScene(center))))return false;
        }
        return true;
    }
};
QString assetId(const QJsonObject&doc,const QString&file){
    const auto path=QFileInfo(file).canonicalFilePath();
    for(auto v:doc.value("assets").toArray()){
        const auto a=v.toObject();
        if(QFileInfo(a.value("path").toString()).canonicalFilePath()==path)return a.value("id").toString();
    }return {};
}
QString queueJob(Store&db,const QSet<QString>&before,const QString&pid){
    QString id;
    wait([&]{for(auto v:db.list("jobs")){
        const auto j=v.toObject();
        if(!before.contains(j.value("id").toString())&&j.value("projectId")==pid&&
           j.value("sourceUnderstandingQueue").isString()){id=j.value("id").toString();return true;}}
        return false;},"native GUI queue job",30000);
    return id;
}
QString receipt(Store&db,const QString&queue,const QString&asset){
    const auto chunks=C::item(C::state(db,queue),asset).value("chunks").toArray();
    return chunks.size()==1?chunks.first().toObject().value("receiptId").toString():QString{};
}
void consentReady(Studio&studio){
    wait([&]{return studio.sourceRecognitionConsent().value("state").toString()=="ready";},"actual native consent preparation",30000);
    const auto visible=QJsonObject::fromVariantMap(studio.sourceRecognitionConsent());
    require(visible.size()==8&&visible.value("providerHost").toString().startsWith("127.0.0.1:")&&visible.value("sourceCount")==2&&visible.value("model")=="image-model"&&
        visible.value("frameCap").toInt()>0&&visible.value("postCap").toInt()>0&&C::fingerprint(visible.value("token").toString()),
        "consent visible fields incomplete or private");
}
}
int main(int argc,char**argv){
    QGuiApplication app(argc,argv);QQuickStyle::setStyle("Basic");registerMediaTypes();app.setQuitOnLastWindowClosed(false);
    qputenv("ANTCUT_SOURCE_UNDERSTANDING_ENABLE","1");qputenv("ANTCUT_SOURCE_AUDIO_CACHE_ENABLE","1");
    try{
        QTemporaryDir tmp;require(tmp.isValid(),"isolated native GUI fixture");
        const auto wav=qEnvironmentVariable("ANTCUT_OPTIONAL_VOICE_SYNTH_WAV"),wavHash=qEnvironmentVariable("ANTCUT_OPTIONAL_VOICE_SYNTH_SHA");
        require(C::fingerprint(wavHash)&&sha(wav)==wavHash,"pinned synthetic speech required");
        const auto a=makeVideo(tmp,"blue","blue",wav),b=makeVideo(tmp,"red","red"),peer=makeVideo(tmp,"peer","yellow");
        const auto unsupported=tmp.filePath("unsupported.wav");
        require(QFile::copy(wav,unsupported)&&sha(unsupported)==wavHash,"actual unsupported audio fixture");
        const auto aHash=sha(a),bHash=sha(b),peerHash=sha(peer);
        require(aHash!=bHash&&aHash!=peerHash&&bHash!=peerHash,"distinct actual peer/source byte identities");
        const auto library=tmp.filePath("library");
        Endpoint ep;ep.captureImages=true;Endpoint other;other.captureImages=true;
        QString pid,aid,bid,uid,peerPid,queue,firstJob,firstReceipt;QJsonObject original,peerOriginal;
        QJsonArray peerHistoryOriginal;
        int heldPosts=0;
        {
            MediaEngine media;Studio studio(library,&media);Store db(library);
            studio.newProject("peer");peerPid=studio.projectId();studio.importUrls({QUrl::fromLocalFile(peer)});
            wait([&]{return db.get("documents",peerPid).value("assets").toArray().size()==1;},"peer import");
            peerOriginal=db.get("documents",peerPid);
            peerHistoryOriginal=db.history(peerPid,80,true);
            studio.newProject("native recognition manager");pid=studio.projectId();
            studio.importUrls({QUrl::fromLocalFile(a),QUrl::fromLocalFile(b),QUrl::fromLocalFile(unsupported)});
            wait([&]{return db.get("documents",pid).value("assets").toArray().size()==3;},"three actual imported sources");
            original=db.get("documents",pid);aid=assetId(original,a);bid=assetId(original,b);uid=assetId(original,unsupported);
            require(!aid.isEmpty()&&!bid.isEmpty()&&!uid.isEmpty(),"actual asset IDs");
            for(auto pair:{qMakePair(QString("recognition-a"),ep.url()),qMakePair(QString("recognition-b"),other.url())})
                require(studio.saveConnection({{"id",pair.first},{"name",pair.first},{"kind","api"},{"model","image-model"},
                    {"visionModel","image-model"},{"vision",true},{"visionAuto",false},{"endpoint",pair.second.section('?',0,0)}}),studio.error());
            studio.setActiveConnectionId("recognition-a");
            const auto jobsBefore=jobIds(db);noPost(ep,0);noPost(other,0);
            qputenv("ANTCUT_SOURCE_UNDERSTANDING_ENABLE","0");
            {
                Window off(studio,media);
                wait([&]{return off.root->findChild<QQuickItem*>("sourceRecognitionOpen")!=nullptr;},"real default-off workspace");
                require(!off.root->findChild<QQuickItem*>("sourceRecognitionOpen")->isVisible()&&!studio.sourceRecognitionUiEnabled(),
                    "default-off source-recognition UI leaked");
            }
            qputenv("ANTCUT_SOURCE_UNDERSTANDING_ENABLE","1");
            Window ui(studio,media);ui.click("sourceRecognitionOpen");
            const QStringList fixtureRows{aid,bid,uid};
            ui.recognitionSnapshot(studio,fixtureRows,"immediatelyAfterPhysicalOpenClick");
            try{
                wait([&]{return ui.label("recognitionAssetState-"+aid,"待处理")&&ui.label("recognitionAssetState-"+uid,"暂不支持");},"visible real row states");
            }catch(...){
                // Preserve the original 240s timeout. A post-failure frame
                // is diagnostic only and never used to rerun the assertion.
                ui.recognitionSnapshot(studio,fixtureRows,"originalRowWaitFailed");
                const bool rendered=ui.presented();
                std::cerr<<"D1_ROW_FAILURE_POLISH rendered="<<rendered<<"\n";
                ui.recognitionSnapshot(studio,fixtureRows,"afterFailurePolish");
                throw;
            }
            noPost(ep,0);
            ui.click("sourceRecognitionStart");consentReady(studio);noPost(ep,0);
            ui.click("sourceRecognitionDismiss");require(studio.sourceRecognitionConsent().value("state").toString().isEmpty(),"consent cancel did not discard");
            noPost(ep,0);require(jobIds(db)==jobsBefore,"opening/cancelling consent minted job");
            // Actual UI confirmation after route mutation cannot silently
            // broaden to a different endpoint/model.
            ui.click("sourceRecognitionStart");consentReady(studio);
            studio.setActiveConnectionId("recognition-b");ui.click("sourceRecognitionConfirm");
            wait([&]{return studio.sourceRecognitionConsent().value("state").toString()=="stale";},"stale route rejected");
            noPost(ep,0);noPost(other,0);require(jobIds(db)==jobsBefore,"stale route minted job");
            studio.setActiveConnectionId("recognition-a");
            // Change the actual source version between displayed consent
            // and confirm (real bytes; restore before new explicit consent).
            ui.click("sourceRecognitionStart");consentReady(studio);
            QFile f(b);require(f.open(QIODevice::ReadWrite),"owned source fixture writable");
            const auto oldSize=f.size();require(f.seek(oldSize)&&f.write("owned-drift")==11&&f.flush(),"actual source drift");
            f.close();ui.click("sourceRecognitionConfirm");
            wait([&]{return studio.sourceRecognitionConsent().value("state").toString()=="stale";},"actual source version drift rejected");
            noPost(ep,0);require(jobIds(db)==jobsBefore,"source drift minted job");
            require(f.open(QIODevice::ReadWrite)&&f.resize(oldSize),"restore only synthetic source");f.close();
            require(sha(b)==bHash,"owned source restore");
            // Cancel/confirm old project while modal open.
            ui.click("sourceRecognitionStart");consentReady(studio);
            require(db.get("documents",peerPid)==peerOriginal&&db.history(peerPid,80,true)==peerHistoryOriginal&&sha(peer)==peerHash,
                "peer changed before explicit project navigation");
            const auto oldOpened=QDateTime::fromString(peerOriginal.value("openedAt").toString(),Qt::ISODateWithMs);
            const auto navBefore=QDateTime::currentDateTimeUtc();
            studio.openProject(peerPid);
            const auto navAfter=QDateTime::currentDateTimeUtc();
            // This explicit user navigation intentionally persists openedAt
            // in activateProject. Prove that exact one field at the actual
            // navigation boundary, not by dropping it from later comparisons.
            const auto navigatedPeer=db.get("documents",peerPid);
            const auto opened=QDateTime::fromString(navigatedPeer.value("openedAt").toString(),Qt::ISODateWithMs);
            auto expectedPeer=peerOriginal;expectedPeer["openedAt"]=navigatedPeer.value("openedAt");
            const bool clockUpdate=oldOpened.isValid()&&opened.isValid()&&opened>oldOpened&&opened>=navBefore&&opened<=navAfter;
            const bool onlyOpening=navigatedPeer==expectedPeer&&studio.projectId()==peerPid;
            const bool unchangedHistory=db.history(peerPid,80,true)==peerHistoryOriginal;
            const bool unchangedBytes=sha(peer)==peerHash;
            std::cerr<<"D1_EXPLICIT_PEER_NAVIGATION openedAtAdvanced="<<clockUpdate<<" exactOnlyOpenedAt="<<onlyOpening
                <<" historyUnchanged="<<unchangedHistory<<" sourceHashUnchanged="<<unchangedBytes<<"\n";
            require(clockUpdate&&onlyOpening&&unchangedHistory&&unchangedBytes&&
                navigatedPeer.value("revision")==peerOriginal.value("revision")&&navigatedPeer.value("assets")==peerOriginal.value("assets")&&
                navigatedPeer.value("clips")==peerOriginal.value("clips"),"explicit peer navigation changed non-opening state");
            peerOriginal=navigatedPeer;
            ui.click("sourceRecognitionConfirm");
            wait([&]{return studio.sourceRecognitionConsent().value("state").toString()=="stale";},"stale project rejected");
            noPost(ep,0);require(jobIds(db)==jobsBefore,"stale project minted job");
            studio.openProject(pid);studio.setActiveConnectionId("recognition-a");
            ui.click("sourceRecognitionStart");consentReady(studio);noPost(ep,0);
            ui.click("sourceRecognitionConfirm");firstJob=queueJob(db,jobsBefore,pid);
            const auto live=db.get("jobs",firstJob);queue=live.value("sourceUnderstandingQueue").toString();
            require(C::fingerprint(queue)&&db.get(V::pointerSpace,pid).value("queue")==queue,"durable current view pointer");
            const auto owner=db.get("chat/"+pid,live.value("messageId").toString());
            require(owner.value("sourceRecognitionUiVersion")==1&&
                !owner.contains("sourceRecognitionUiSources")&&!V::frozenSources(db,pid,owner.value("id").toString()).isEmpty(),
                "native consent and private source metadata");
            wait([&]{return ep.pending!=nullptr;},"A actual provider");
            answerVisual(ep,"blue",aHash,a);
            wait([&]{firstReceipt=receipt(db,queue,aid);return !firstReceipt.isEmpty()&&ep.pending!=nullptr;},"A committed B provider held");
            wait([&]{return ui.label("recognitionAssetState-"+aid,"已处理")&&ui.label("recognitionAssetState-"+bid,"识别中");},"visible committed/active row states");
            heldPosts=ep.models.size();
            ui.click("sourceRecognitionDismiss");
            wait([&]{const auto *dialog=ui.root->findChild<QObject*>("sourceRecognitionDialog");
                return dialog&&!dialog->property("visible").toBool();},"closed active manager");
            ui.click("sourceRecognitionActiveOpen");
            wait([&]{return ui.label("recognitionAssetState-"+bid,"识别中");},"status strip opens same active manager");
            const bool retryAuthorityExtra=qEnvironmentVariableIntValue("ANTCUT_SOURCE_RECOGNITION_RETRY_AUTHORITY_EXTRA")==1;
            QElapsedTimer stopClock;stopClock.start();
            if(retryAuthorityExtra)std::cerr<<"SOURCE_STOP_HELD actual_before_click_posts="<<heldPosts<<" elapsed_ms=0\n";
            ui.click("sourceRecognitionStop");
            if(retryAuthorityExtra)std::cerr<<"SOURCE_STOP_CLICK returned_posts="<<ep.models.size()<<" elapsed_ms="<<stopClock.elapsed()<<"\n";
            if(ep.pending){ep.pending->disconnectFromHost();ep.pending=nullptr;}
            wait([&]{return db.get("jobs",firstJob).value("status")=="cancelled";},"real native GUI queue cancel");
            require(receipt(db,queue,aid)==firstReceipt&&receipt(db,queue,bid).isEmpty(),"cancel changed existing receipt or fabricated B");
            checkNoWrite(db,pid,firstJob,original,a,aHash);checkNoWrite(db,pid,firstJob,original,b,bHash);
            noPost(ep,heldPosts);noPost(other,0);
            if(retryAuthorityExtra)std::cerr<<"SOURCE_STOP_QUIET actual_posts="<<ep.models.size()<<" elapsed_ms="<<stopClock.elapsed()<<"\n";
        }
        {
            MediaEngine media;Studio studio(library,&media);Store db(library);studio.openProject(pid);studio.resumeAfterOpen();
            noPost(ep,heldPosts,1000);
            Window ui(studio,media);ui.click("sourceRecognitionOpen");
            wait([&]{return ui.label("recognitionAssetState-"+aid,"已处理")&&ui.label("recognitionAssetState-"+uid,"暂不支持");},"durable visible cold states");
            const auto before=jobIds(db);
            ui.click("sourceRecognitionResume");consentReady(studio);noPost(ep,heldPosts);
            ui.click("sourceRecognitionConfirm");const auto job=queueJob(db,before,pid);
            require(db.get("jobs",job).value("sourceUnderstandingQueue")==queue,"cold resume selected wrong native queue");
            wait([&]{if(ep.pending)answerVisual(ep,"red",bHash,b);return terminal(db.get("jobs",job));},"B actual native resume");
            require(db.get("jobs",job).value("status")=="completed"&&receipt(db,queue,aid)==firstReceipt&&
                !receipt(db,queue,bid).isEmpty()&&ep.models.size()==heldPosts+1,"resume did not preserve A and process only B");
            wait([&]{return ui.label("recognitionAssetState-"+aid,"已处理")&&ui.label("recognitionAssetState-"+bid,"已处理")&&
                ui.label("recognitionAssetState-"+uid,"暂不支持");},"actual terminal rendered source rows");
            require(studio.sourceRecognitionView().value("processed").toInt()==2&&!studio.sourceRecognitionView().value("active").toBool(),
                "terminal queue falsely active or wrong count");
            const auto view=QJsonDocument(QJsonObject::fromVariantMap(studio.sourceRecognitionView())).toJson(QJsonDocument::Compact);
            require(!view.contains(a.toUtf8())&&!view.contains(aHash.toUtf8())&&!view.contains(firstReceipt.toUtf8())&&
                !view.contains(queue.toUtf8()),"private source info in native view");
            checkNoWrite(db,pid,job,original,a,aHash);checkNoWrite(db,pid,job,original,b,bHash);
            const bool peerDocumentUnchanged=db.get("documents",peerPid)==peerOriginal;
            const bool peerHistoryUnchanged=db.history(peerPid,80,true)==peerHistoryOriginal;
            const bool peerSourceUnchanged=sha(peer)==peerHash;
            const bool unsupportedSourceUnchanged=sha(unsupported)==wavHash;
            std::cerr<<"D1_PEER_FINAL exactDocument="<<peerDocumentUnchanged<<" history="<<peerHistoryUnchanged
                <<" peerSourceHash="<<peerSourceUnchanged<<" unsupportedSourceHash="<<unsupportedSourceUnchanged<<"\n";
            require(peerDocumentUnchanged&&peerHistoryUnchanged&&peerSourceUnchanged&&unsupportedSourceUnchanged,
                "non-target source or project changed");
        }
        {
            // Source B changes only after a confirmed queue was accepted,
            // while A is in flight. Original B consent cannot authorize a
            // later replacement. No implicit requeue or remote POST to B.
            const auto lateA=makeVideo(tmp,"late-blue","blue"),lateB=tmp.filePath("late-red.mp4");
            require(QFile::copy(b,lateB),"owned late source copy");
            const auto lateAHash=sha(lateA),lateBHash=sha(lateB);
            MediaEngine media;Studio studio(library,&media);Store db(library);studio.newProject("late source proof");
            const auto project=studio.projectId();
            studio.importUrls({QUrl::fromLocalFile(lateA),QUrl::fromLocalFile(lateB)});
            wait([&]{return db.get("documents",project).value("assets").toArray().size()==2;},"late actual imported rows");
            const auto doc=db.get("documents",project);
            const auto first=assetId(doc,lateA),second=assetId(doc,lateB);
            require(!first.isEmpty()&&!second.isEmpty(),"late source IDs");
            studio.setActiveConnectionId("recognition-a");
            const auto before=jobIds(db);const int count=ep.models.size();
            Window ui(studio,media);ui.click("sourceRecognitionOpen");ui.click("sourceRecognitionStart");
            consentReady(studio);ui.click("sourceRecognitionConfirm");
            const auto job=queueJob(db,before,project),key=db.get("jobs",job).value("sourceUnderstandingQueue").toString();
            wait([&]{return ep.pending!=nullptr;},"actual late A pending");
            QFile mut(lateB);require(mut.open(QIODevice::Append),"owned late source writable");const auto size=mut.size();
            require(mut.write("owned-late-drift")==16,"late mutable bytes");mut.close();
            answerVisual(ep,"blue",lateAHash,lateA);
            wait([&]{return terminal(db.get("jobs",job));},"late changed source terminal");
            require(db.get("jobs",job).value("status")=="failed"&&db.get("jobs",job).value("sourceRecognitionOwnerStale")==true&&
                !receipt(db,key,first).isEmpty()&&receipt(db,key,second).isEmpty()&&ep.models.size()==count+1,
                "changed later source sent without reauthorization");
            require(studio.sourceRecognitionView().value("scopeStale").toBool()&&!studio.sourceRecognitionView().value("canResume").toBool(),
                "stale physical queue still offers old owner resume");
            require(mut.open(QIODevice::ReadWrite)&&mut.resize(size),"restore only owned late source");mut.close();
            checkNoWrite(db,project,job,doc,lateA,lateAHash);checkNoWrite(db,project,job,doc,lateB,lateBHash);
            noPost(ep,count+1);noPost(other,0);
        }
        {
            // A real ordinary single-source recognition is also analysisOnly
            // but is not the all-source queue. The shared shield must not
            // offer D1 status entry or replace its ordinary interrupt.
            MediaEngine media;Studio studio(library,&media);Store db(library);studio.openProject(peerPid);
            studio.setActiveConnectionId("recognition-a");
            const auto peerAsset=assetId(peerOriginal,peer);const auto before=jobIds(db);const int count=ep.models.size();
            require(!peerAsset.isEmpty(),"ordinary source ID");
            Window ui(studio,media);const auto ordinary=recognize(studio,db,peerPid,peerAsset);
            wait([&]{return ep.pending!=nullptr;},"ordinary native source analysis");
            require(!db.get("jobs",ordinary).contains("sourceUnderstandingQueue"),"ordinary task changed route");
            wait([&]{const auto *interrupt=ui.root->findChild<QQuickItem*>("assistantInterrupt");
                return interrupt&&interrupt->isVisible();},"ordinary interrupt remains available");
            const auto *open=ui.root->findChild<QQuickItem*>("sourceRecognitionActiveOpen");
            require(open&&!open->isVisible(),"ordinary nonqueue task exposed D1 interrupt");
            studio.cancelJob(ordinary);if(ep.pending){ep.pending->disconnectFromHost();ep.pending=nullptr;}
            wait([&]{return db.get("jobs",ordinary).value("status")=="cancelled";},"ordinary source cancel");
            noPost(ep,count+1);noPost(other,0);checkNoWrite(db,peerPid,ordinary,peerOriginal,peer,peerHash);
            require(before.size()+1==jobIds(db).size(),"ordinary task unexpectedly minted another queue");
        }
        if(qEnvironmentVariableIntValue("ANTCUT_SOURCE_RECOGNITION_RETRY_AUTHORITY_EXTRA")==1){
            // Fresh native consent with a known complete but invalid model
            // response; the actual helper must not self-authorize sending
            // the same visual batch again while running, either.
            const auto freshLibrary=tmp.filePath("retry-authority-library");
            MediaEngine media;Studio studio(freshLibrary,&media);Store db(freshLibrary);
            studio.newProject("native retry authority fixture");
            const auto project=studio.projectId();
            // New isolated library/cache and distinct local paths prevent
            // the prior project's cached visual observations from answering
            // a fresh owner instead of making an actual request.
            const auto firstFile=makeVideo(tmp,"retry-blue","blue",wav),
                       secondFile=makeVideo(tmp,"retry-red","red");
            const auto firstHash=sha(firstFile),secondHash=sha(secondFile);
            studio.importUrls({QUrl::fromLocalFile(firstFile),QUrl::fromLocalFile(secondFile)});
            wait([&]{return db.get("documents",project).value("assets").toArray().size()==2;},"retry fixture actual import");
            const auto document=db.get("documents",project);
            const auto first=assetId(document,firstFile),second=assetId(document,secondFile);
            require(!first.isEmpty()&&!second.isEmpty()&&firstHash!=secondHash,"retry fixture actual isolated assets");
            require(studio.saveConnection({{"id","recognition-a"},{"name","recognition-a"},{"kind","api"},{"model","image-model"},
                {"visionModel","image-model"},{"vision",true},{"visionAuto",false},{"endpoint",ep.url().section('?',0,0)}}),studio.error());
            studio.setActiveConnectionId("recognition-a");
            const auto before=jobIds(db);const int count=ep.models.size();
            Window ui(studio,media);ui.click("sourceRecognitionOpen");ui.click("sourceRecognitionStart");
            consentReady(studio);ui.click("sourceRecognitionConfirm");
            const auto job=queueJob(db,before,project),key=db.get("jobs",job).value("sourceUnderstandingQueue").toString();
            wait([&]{return ep.pending!=nullptr;},"retry fixture A held");
            require(ep.models.size()==count+1,"retry fixture A actual POST");
            answerVisual(ep,"blue",firstHash,firstFile);
            QString committed;
            wait([&]{committed=receipt(db,key,first);return !committed.isEmpty()&&ep.pending!=nullptr;},"retry fixture A durable B held");
            require(ep.models.size()==count+2&&ep.imageCount>0,"retry fixture B actual POST");
            // A complete HTTP envelope with explicit normal model stop;
            // its inner frame structure is intentionally invalid.
            Endpoint::write(ep.pending,{{"choices",QJsonArray{QJsonObject{
                {"finish_reason","stop"},{"message",QJsonObject{{"role","assistant"},{"content","{\"frames\":[]}"}}}}}}});
            ep.pending=nullptr;
            wait([&]{return terminal(db.get("jobs",job));},"retry fixture malformed result terminal");
            require(receipt(db,key,first)==committed&&receipt(db,key,second).isEmpty(),
                "malformed result overwrote A or fabricated B");
            require(C::item(C::state(db,key),second).value("state")!="complete","malformed source reported complete");
            noPost(ep,count+2,1000);noPost(other,0);
            checkNoWrite(db,project,job,document,firstFile,firstHash);checkNoWrite(db,project,job,document,secondFile,secondHash);
            std::cerr<<"SOURCE_OWNER_CORRECTION_DENIED actual_posts="<<(ep.models.size()-count)<<" complete_malformed_B=1 no_B_receipt=1\n";
        }
        if(qEnvironmentVariableIntValue("ANTCUT_SOURCE_RECOGNITION_RETRY_AUTHORITY_EXTRA")==1){
            // A fresh actual owner closes while its B visual POST is
            // held. Do not release/disconnect the server first: the
            // owned child must actually close the transport on shutdown.
            const auto closeLibrary=tmp.filePath("close-held-authority-library");
            const auto firstFile=makeVideo(tmp,"close-held-blue","blue",wav),
                       secondFile=makeVideo(tmp,"close-held-red","red");
            const auto firstHash=sha(firstFile),secondHash=sha(secondFile);
            const int count=ep.models.size();
            QString project,first,second,job,key,committed;
            QJsonObject document;
            QPointer<QTcpSocket> held;
            QElapsedTimer closeClock;
            {
                MediaEngine media;Studio studio(closeLibrary,&media);Store db(closeLibrary);
                studio.newProject("native close-held authority fixture");project=studio.projectId();
                studio.importUrls({QUrl::fromLocalFile(firstFile),QUrl::fromLocalFile(secondFile)});
                wait([&]{return db.get("documents",project).value("assets").toArray().size()==2;},"close fixture actual import");
                document=db.get("documents",project);
                first=assetId(document,firstFile);second=assetId(document,secondFile);
                require(!first.isEmpty()&&!second.isEmpty()&&firstHash!=secondHash,"close fixture actual isolated assets");
                require(studio.saveConnection({{"id","recognition-close"},{"name","recognition-close"},{"kind","api"},{"model","image-model"},
                    {"visionModel","image-model"},{"vision",true},{"visionAuto",false},{"endpoint",ep.url().section('?',0,0)}}),studio.error());
                studio.setActiveConnectionId("recognition-close");
                const auto before=jobIds(db);
                Window ui(studio,media);ui.click("sourceRecognitionOpen");ui.click("sourceRecognitionStart");
                consentReady(studio);ui.click("sourceRecognitionConfirm");
                job=queueJob(db,before,project);key=db.get("jobs",job).value("sourceUnderstandingQueue").toString();
                wait([&]{return ep.pending!=nullptr;},"close fixture A held");
                require(ep.models.size()==count+1,"close fixture A actual POST");
                answerVisual(ep,"blue",firstHash,firstFile);
                wait([&]{committed=receipt(db,key,first);return !committed.isEmpty()&&ep.pending!=nullptr;},"close fixture A durable B held");
                require(ep.models.size()==count+2&&ep.imageCount>0,"close fixture B actual POST");
                require(db.get("jobs",job).value("status")=="running","close fixture owner actually running");
                held=ep.pending;
                require(held&&held->state()==QAbstractSocket::ConnectedState,"close fixture B actual live socket");
                closeClock.start();
            } // Real Window/Studio destruction, not a mock Stop.
            wait([&]{return !held||held->state()==QAbstractSocket::UnconnectedState;},"actual close retired held visual transport",15000);
            require(ep.models.size()==count+2,"close started another visual POST");
            // No new POST may have replaced the now-disconnected held
            // socket; only clear that exact fixture handle.
            require(!ep.pending||ep.pending==held.data(),"close created new pending visual socket");
            ep.pending=nullptr;
            noPost(ep,count+2,1000);noPost(other,0);
            {
                MediaEngine media;Studio studio(closeLibrary,&media);Store db(closeLibrary);
                studio.openProject(project);studio.resumeAfterOpen();
                noPost(ep,count+2,1000);noPost(other,0);
                require(receipt(db,key,first)==committed&&receipt(db,key,second).isEmpty(),
                    "close/cold replay overwrote A or fabricated B");
                require(C::item(C::state(db,key),second).value("state")!="complete","held B incorrectly completed on close");
                checkNoWrite(db,project,job,document,firstFile,firstHash);checkNoWrite(db,project,job,document,secondFile,secondHash);
            }
            std::cerr<<"SOURCE_OWNER_CLOSE_HELD actual_posts="<<(ep.models.size()-count)
                     <<" transport_closed=1 cold_no_replay=1 elapsed_ms="<<closeClock.elapsed()<<"\n";
        }
        std::cerr<<"SOURCE_RECOGNITION_MANAGER_UI_ACTUAL consent/no upload before approval; stale route/source/project; selected native queue; cold resume; late queued source guard; active status reopen; ordinary shield; real rendered status rows\n";
        return 0;
    }catch(const std::exception&e){std::cerr<<e.what()<<"\n";return 1;}
}
