// Actual product QML dialog, native Studio, real fresh local sources.
// A loopback visual interpretation is synthetic; no claim of real ASR words,
// model quality, physical display or exported mixed output in this fixture.
#define main existing_source_fixture_main
#include "source_understanding_host_actual.cpp"
#undef main
#include "core/sourceunderstandingcatalog.h"
#include "wholemultirolecommit.h"
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickStyle>
#include <QQuickItem>
#include <QQuickWindow>
#include <QJSValue>
#include <QWheelEvent>
#include <QtEndian>
#include <QtTest/QTest>
#include <cmath>
namespace C=SourceUnderstandingCatalog;
namespace N=WholeMultiroleCommit;
namespace {
void put(const QString&path,const QByteArray&bytes){
    QFile f(path);require(f.open(QIODevice::WriteOnly|QIODevice::NewOnly)&&f.write(bytes)==bytes.size()&&f.flush(),
                          "create dedicated mixed GUI source");
}
QByteArray guiWav(){
    constexpr quint32 samples=32000,bytes=samples*2;
    QByteArray b;
    auto u16=[&](quint16 n){char c[2];qToLittleEndian(n,c);b.append(c,2);};
    auto u32=[&](quint32 n){char c[4];qToLittleEndian(n,c);b.append(c,4);};
    b.append("RIFF");u32(36+bytes);b.append("WAVEfmt ");u32(16);u16(1);u16(1);
    u32(16000);u32(32000);u16(2);u16(16);b.append("data");u32(bytes);
    for(quint32 i=0;i<samples;++i)
        u16(quint16(qint16(i<4000||i>=24000?0:std::lround(7500*std::sin(2*3.141592653589793*730*i/16000)))));
    return b;
}
QString asset(const QJsonObject&doc,const QString&file){
    const auto path=QFileInfo(file).canonicalFilePath();
    for(auto v:doc.value("assets").toArray()){
        const auto a=v.toObject();
        if(QFileInfo(a.value("path").toString()).canonicalFilePath()==path)return a.value("id").toString();
    }
    return {};
}
QString newJob(Store&db,const QSet<QString>&before,const QString&pid,bool recognition){
    QString id;
    wait([&]{
        for(auto v:db.list("jobs")){
            const auto j=v.toObject();const auto key=j.value("id").toString();
            if(!before.contains(key)&&j.value("projectId")==pid&&
                (recognition?j.contains("sourceUnderstandingQueue"):j.contains("sourceUnderstandingMultiRoleGrant"))){
                id=key;return true;
            }
        }return false;
    },"actual GUI job creation",30000);
    return id;
}
void settle(int ms=350){
    QElapsedTimer t;t.start();
    while(t.elapsed()<ms){QCoreApplication::processEvents(QEventLoop::AllEvents,20);QThread::msleep(4);}
}
void postCounts(const Endpoint&a,const Endpoint&b,int first,int second){
    settle();require(a.models.size()==first&&b.models.size()==second,"unexpected GUI provider POST");
}
bool accessible(QQuickWindow*w,QQuickItem*i){
    if(!i||!i->isVisible()||i->opacity()<=0||i->width()<=1||i->height()<=1||i->window()!=w)return false;
    const auto at=i->mapToScene(i->boundingRect().center());
    if(!w->contentItem()->contains(w->contentItem()->mapFromScene(at)))return false;
    for(auto *p=i;p;p=p->parentItem())
        if(!p->isVisible()||p->opacity()<=0||(p->clip()&&!p->contains(p->mapFromScene(at))))return false;
    return true;
}
void matching(QQuickItem*i,const QString&name,const QString&text,QList<QQuickItem*>&out,int depth=0){
    if(!i||depth>60||!i->isVisible())return;
    if((name.isEmpty()||i->objectName()==name)&&(text.isEmpty()||i->property("text").toString()==text))
        out.append(i);
    for(auto *child:i->childItems())matching(child,name,text,out,depth+1);
}
struct DialogWindow {
    QQmlEngine engine;std::unique_ptr<QObject> root;
    QQuickWindow *window=nullptr;QObject *dialog=nullptr;
    bool frame(){
        QCoreApplication::processEvents(QEventLoop::AllEvents,20);
        return window->isVisible()&&window->isExposed()&&!window->grabWindow().isNull()&&
            window->contentItem()->boundingRect().size()==QSizeF(window->size());
    }
    DialogWindow(Studio&studio,MediaEngine&media){
        engine.rootContext()->setContextProperty("studio",&studio);engine.rootContext()->setContextProperty("media",&media);
        const auto dir=qEnvironmentVariable("ANTCUT_SOURCE_RECOGNITION_UI_DIR");
        require(QFileInfo(QDir(dir).filePath("SourceRecognitionDialog.qml")).isFile(),"real product QML missing");
        QQmlComponent c(&engine);
        // No duplicate UI: import the actual product popup into a bare small-window
        // harness. Existing manager fixture separately covers Main/Editor entry.
        c.setData("import QtQuick\nimport QtQuick.Controls.Basic\nimport \".\" as Product\n"
                  "ApplicationWindow { width: 640; height: 600; visible: true; Product.SourceRecognitionDialog {} }",
                  QUrl::fromLocalFile(QDir(dir).filePath("whole_multirole_ui_test_harness.qml")));
        root.reset(c.create());require(root!=nullptr,c.errorString());window=qobject_cast<QQuickWindow*>(root.get());
        require(window,"actual fixture QQuickWindow");window->show();
        wait([&]{return frame();},"actual offscreen rendered mixed dialog harness",5000);
        dialog=root->findChild<QObject*>("sourceRecognitionDialog");require(dialog,"actual source recognition popup");
        open();
    }
    QVariant property(const char*name)const {
        auto v=dialog->property(name);if(v.canConvert<QJSValue>())v=v.value<QJSValue>().toVariant();return v;
    }
    void open(){
        require(QMetaObject::invokeMethod(dialog,"open"),"open actual QML popup");
        wait([&]{return property("opened").toBool()&&frame();},"actual dialog render",5000);
    }
    QQuickItem *visible(const QString&name,const QString&text={}){
        QList<QQuickItem*> a;matching(window->contentItem(),name,text,a);
        QQuickItem *found=nullptr;
        for(auto *x:a)if(accessible(window,x)){require(!found,"ambiguous actual rendered control");found=x;}
        return found;
    }
    // Reveal an existing actual item with real wheel input to the clipped
    // scroll region. Never write controls' model, currentIndex or checked.
    QQuickItem *reveal(const QString&name){
        if(auto *x=visible(name))return x;
        QList<QQuickItem*> a;matching(window->contentItem(),name,{},a);
        require(a.size()==1,"unique mounted scroll control required");
        auto *x=a.first();
        for(int attempt=0;attempt<10;++attempt){
            QQuickItem*clip=nullptr;
            for(auto *p=x->parentItem();p;p=p->parentItem())if(p->clip()&&accessible(window,p)){clip=p;break;}
            require(clip,"actual clipped scroll ancestor missing");
            const auto local=clip->mapToScene(clip->boundingRect().center());
            const auto content=x->mapToScene(x->boundingRect().center());
            const int delta=content.y()>local.y()?-120:120;
            QWheelEvent e(local,window->mapToGlobal(local.toPoint()),QPoint(),QPoint(0,delta),
                Qt::NoButton,Qt::NoModifier,Qt::NoScrollPhase,false);
            QCoreApplication::sendEvent(window,&e);settle(100);require(frame(),"scroll rendering unavailable");
            if(auto *now=visible(name))return now;
        }
        throw std::runtime_error("actual control inaccessible after wheel scrolling");
    }
    void click(const QString&name){
        require(frame(),"render before physical click");auto *i=reveal(name);
        require(i->isEnabled(),"attempt to click disabled control: "+name);
        const auto pos=i->mapToScene(i->boundingRect().center()).toPoint();
        QTest::mouseClick(window,Qt::LeftButton,Qt::NoModifier,pos);settle(100);
    }
    void chooseFirst(const QString&name,const char*selection,const QString&expected){
        auto *item=reveal(name);require(item->property("currentIndex").toInt()==0,"unexpected preselected option");
        click(name);
        // Native ComboBox handles keyboard navigation and activated. This
        // does not invoke QML handlers or set an index from the fixture.
        QTest::keyClick(window,Qt::Key_Down);QTest::keyClick(window,Qt::Key_Return);
        wait([&]{return property(selection).toString()==expected&&frame();},"explicit "+name+" selection",5000);
    }
    void enter(){
        click("mixedCompositionEntry");
        wait([&]{return property("composing").toBool()&&frame();},"actual mixed page",5000);
        empty();
    }
    void empty(){
        require(property("pictureIds").toList().isEmpty()&&property("audioId").toString().isEmpty()&&
            property("track").toString().isEmpty()&&property("srtId").toString().isEmpty()&&
            property("goal").toString().isEmpty()&&property("gain").toDouble()==1.0,
            "mixed page selected source or role automatically");
        auto *confirm=visible("mixedConfirm");require(confirm&&!confirm->isEnabled(),"empty role grant enabled confirm");
    }
    void select(const QString&p,const QString&a,const QString&s){
        click("mixedPicture-"+p);
        require(property("pictureIds").toList()==QVariantList{p}&&!property("canCompose").toBool(),"picture selection or missing role guard");
        chooseFirst("mixedAudio","audioId",a);
        chooseFirst("mixedTrack","track","voice");
        require(!property("canCompose").toBool(),"missing authored caption allowed");
        chooseFirst("mixedSubtitle","srtId",s);
        auto *confirm=visible("mixedConfirm");require(property("canCompose").toBool()&&confirm&&confirm->isEnabled(),"complete explicit fields not actionable");
    }
    void disclosure(const QVariantMap&view){
        require(visible({},QStringLiteral("发送所选画面摘要、语音估计及字幕原文"))&&
            visible({},view.value("providerHost").toString()+" · "+view.value("model").toString()),
            "visible exact endpoint/model or estimated speech/authored-text disclosure missing");
    }
};
}
int main(int argc,char**argv){
    QGuiApplication app(argc,argv);QQuickStyle::setStyle("Basic");registerMediaTypes();app.setQuitOnLastWindowClosed(false);
    qputenv("ANTCUT_SOURCE_UNDERSTANDING_ENABLE","1");
    qputenv("ANTCUT_SOURCE_UNDERSTANDING_LOCAL_KINDS_ENABLE","1");
    qputenv("ANTCUT_SOURCE_UNDERSTANDING_PLAN_ENABLE","1");
    qputenv("ANTCUT_SOURCE_AUDIO_CACHE_ENABLE","1");
    qunsetenv("ANTCUT_SOURCE_UNDERSTANDING_MULTIROLE_ENABLE");
    try {
        QTemporaryDir tmp;require(tmp.isValid(),"isolated actual mixed GUI fixture");
        const auto nativeRoot=QFileInfo(tmp.path()).canonicalFilePath();
        const auto v=makeVideo(tmp,"private-gui-picture","blue"),a=nativeRoot+"/private-gui-wave.wav",s=nativeRoot+"/private-gui-cues.srt";
        put(a,guiWav());put(s,"1\n00:00:00,350 --> 00:00:01,650\nGUI ORIGINAL CUE\n");
        const auto videoDigest=sha(v);require(C::fingerprint(videoDigest),"actual source bytes");
        Endpoint ep,other;ep.captureImages=true;
        MediaEngine media;Studio studio(tmp.filePath("library"),&media);Store db(tmp.filePath("library"));
        const auto route=[&](const QString&id,const QString&model,Endpoint&server,bool vision){
            require(studio.saveConnection({{"id",id},{"name",id},{"kind","api"},{"model",model},
                {"vision",vision},{"visionModel",model},{"visionAuto",false},{"endpoint",server.url().section('?',0,0)}}),studio.error());
        };
        route("gui-vision","image-model",ep,true);route("gui-plan-a","edit-model",ep,false);
        route("gui-plan-b","edit-model",other,false);route("gui-plan-c","edit-model-2",other,false);
        studio.newProject("mixed GUI private fixture");const auto pid=studio.projectId();
        studio.setActiveConnectionId("gui-vision");
        studio.importBinUrls({QUrl::fromLocalFile(v),QUrl::fromLocalFile(a),QUrl::fromLocalFile(s)});
        wait([&]{return !studio.busy()&&db.get("documents",pid).value("assets").toArray().size()==3;},"real mixed GUI imports");
        const auto initial=db.get("documents",pid);
        const auto vid=asset(initial,v),aid=asset(initial,a),sid=asset(initial,s);
        require(!vid.isEmpty()&&!aid.isEmpty()&&!sid.isEmpty()&&initial.value("clips").toArray().isEmpty(),"actual fixture identities");
        auto prior=jobIds(db);studio.prepareSourceRecognition("start");
        wait([&]{return studio.sourceRecognitionConsent().value("state").toString()=="ready";},"recognition consent");
        postCounts(ep,other,0,0);
        studio.confirmSourceRecognition(studio.sourceRecognitionConsent().value("token").toString());
        const auto job=newJob(db,prior,pid,true);
        wait([&]{if(ep.pending)answerVisual(ep,"blue",videoDigest,v);return terminal(db.get("jobs",job));},"actual recognition queue");
        require(db.get("jobs",job).value("status")=="completed"&&initial==db.get("documents",pid),"queue recognition not completed or wrote timeline");
        studio.setActiveConnectionId("gui-plan-a");
        const int visualPosts=ep.models.size();
        require(visualPosts>0,"real recognition visual POST missing");
        prior=jobIds(db);
        {
            DialogWindow disabled(studio,media);
            require(!studio.mixedCompositionUiEnabled()&&studio.mixedCompositionView().isEmpty()&&
                !disabled.visible("mixedCompositionEntry"),"default-OFF mixed entry visible");
        }
        qputenv("ANTCUT_SOURCE_UNDERSTANDING_MULTIROLE_ENABLE","1");
        auto view=studio.mixedCompositionView();
        require(view.value("eligible").toBool(),"actual recognized mixed queue not eligible");
        DialogWindow ui(studio,media);
        ui.enter();ui.disclosure(view);ui.select(vid,aid,sid);
        ui.click("mixedCancel");
        require(!ui.property("composing").toBool(),"cancel did not return to recognition");
        postCounts(ep,other,visualPosts,0);require(jobIds(db)==prior&&db.get("documents",pid)==initial,"cancel minted an edit job");
        ui.enter();ui.select(vid,aid,sid);
        studio.setActiveConnectionId("gui-plan-b");
        wait([&]{return ui.property("mixedView").toMap().value("routeFingerprint")!=view.value("routeFingerprint")&&ui.frame();},"same host/different port reset",5000);
        auto changed=studio.mixedCompositionView();
        require(changed.value("eligible").toBool()&&changed.value("providerHost")!=view.value("providerHost"),"new exact endpoint unavailable");
        ui.empty();ui.disclosure(changed);ui.select(vid,aid,sid);
        studio.setActiveConnectionId("gui-plan-c");
        wait([&]{return ui.property("mixedView").toMap().value("routeFingerprint")!=changed.value("routeFingerprint")&&ui.frame();},"same endpoint/new model reset",5000);
        auto modelChange=studio.mixedCompositionView();
        require(modelChange.value("providerHost")==changed.value("providerHost")&&modelChange.value("model")!=changed.value("model"),"new model route not qualified");
        ui.empty();ui.disclosure(modelChange);
        postCounts(ep,other,visualPosts,0);require(jobIds(db)==prior,"scope refresh minted job");
        // The actual dialog must preserve its confirmation controls under a
        // small viewport, and make the offscreen last input reachable by wheel.
        ui.window->resize(420,400);
        wait([&]{return ui.window->size()==QSize(420,400)&&ui.frame();},"small real dialog viewport",5000);
        require(ui.visible("mixedConfirm")&&ui.visible("mixedCancel"),"small dialog hides footer");
        ui.reveal("mixedPicture-"+vid);
        require(!ui.visible("mixedGoal"),"small viewport did not exercise clipped scroll content");
        ui.reveal("mixedGoal");require(ui.visible("mixedGoal"),"small dialog cannot reach goal");
        ui.window->resize(640,600);
        wait([&]{return ui.window->size()==QSize(640,600)&&ui.frame();},"restore viewport",5000);
        ui.select(vid,aid,sid);ui.disclosure(modelChange);ui.click("mixedConfirm");
        const auto mix=newJob(db,prior,pid,false);
        wait([&]{return other.pending||terminal(db.get("jobs",mix));},"actual explicit GUI mixed planner",30000);
        require(other.pending&&other.models.size()==1&&other.models.last()==modelChange.value("model").toString()&&
            other.imageCount==0&&ep.models.size()==visualPosts,"GUI grant sent wrong/duplicate destination");
        const auto wire=QJsonDocument::fromJson(other.lastRaw).object();
        const auto p=QJsonDocument::fromJson(wire.value("messages").toArray().last().toObject().value("content").toString().toUtf8()).object();
        require(p.value("writeAuthority")==false&&p.value("roles").toArray().size()==2&&
            other.lastRaw.contains("GUI ORIGINAL CUE")&&!other.lastRaw.contains(QFileInfo(s).fileName().toUtf8())&&
            !other.lastRaw.contains(vid.toUtf8())&&!other.lastRaw.contains(aid.toUtf8())&&!other.lastRaw.contains(sid.toUtf8()),
            "actual wire missing original authored cue or exposing private selections");
        studio.cancelJob(mix);other.answer(1,0,"{}");
        wait([&]{return terminal(db.get("jobs",mix));},"actual late cancelled GUI reply");
        require(db.get("documents",pid)==initial&&!db.hasRoundEdits(pid,mix)&&db.get(N::receiptSpace,mix).isEmpty()&&
            studio.exportTasks().isEmpty()&&db.get("jobs",mix).value("status")!="completed","cancelled GUI mix wrote receipt/timeline/export");
        postCounts(ep,other,visualPosts,1);
        std::cout<<"MIXED_UI_ACTUAL explicit selection, actual destination, stale route/model, narrow scroll, cancellation passed\n";
        return 0;
    }catch(const std::exception&e){std::cerr<<e.what()<<"\n";return 1;}
}
