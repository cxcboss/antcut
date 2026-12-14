// Independent actual decoded-video and QML scene pixels. Fixture-only.
// Never activates a native desktop window or reads a user library.
#include "core/store.h"
#include "media/mediaengine.h"
#include "studio.h"
#include <QColor>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QGuiApplication>
#include <QImage>
#include <QHash>
#include <QRegularExpression>
#include <QUrl>
#include <QDebug>
#include <QJsonDocument>
#include <QPainter>
#include <QProcess>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickItemGrabResult>
#include <QQuickStyle>
#include <QSettings>
#include <QTemporaryDir>
#include <QThread>
#include <QtQuickTest/quicktest.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <memory>
#ifdef Q_OS_MACOS
#include <CoreFoundation/CoreFoundation.h>
#endif

namespace {
QSize dimensions(const QString &orientation) {
    return orientation=="portrait"?QSize(180,320):orientation=="landscape"?QSize(320,180):QSize{};
}
// Strongly separated fixed source colours. The outer cells are edge/crop
// markers; asymmetric indexed pattern detects flips, swaps and stretching.
QColor cell(int phase,int col,int row) {
    const std::array<QColor,8> palette={QColor("#ef3030"),QColor("#28db45"),
        QColor("#3049ef"),QColor("#e5d62a"),QColor("#dd32de"),QColor("#24dce0"),
        QColor("#e58b25"),QColor("#dedede")};
    return palette.at((col*3+row*5+phase*4+(row==4?2:0))%8);
}
void pump() {
#ifdef Q_OS_MACOS
    // Only test-side main-thread event pumping. Offscreen Qt need not service
    // Apple's main dispatch queue while AVFoundation asynchronous seek/play
    // callbacks are pending. Do not use this to simulate frame publication.
    CFRunLoopRunInMode(kCFRunLoopDefaultMode,0.002,true);
#endif
    QCoreApplication::processEvents(QEventLoop::AllEvents,10);
}
QByteArray digest(const QString &path) {
    QFile f(path);if(!f.open(QIODevice::ReadOnly))return {};
    QCryptographicHash h(QCryptographicHash::Sha256);
    return h.addData(&f)?h.result().toHex():QByteArray{};
}
QImage grab(QQuickItem *item) {
    if(!item||!item->isVisible()||item->width()<1||item->height()<1)return {};
    auto result=item->grabToImage(QSize(qRound(item->width()),qRound(item->height())));
    if(!result)return {};
    bool ready=false;
    const auto connection=QObject::connect(result.get(),&QQuickItemGrabResult::ready,[&]{ready=true;});
    QElapsedTimer clock;clock.start();
    while(!ready&&clock.elapsed()<3000){pump();QThread::msleep(2);}
    QObject::disconnect(connection);
    return ready?result->image():QImage{};
}
QRectF fitted(const QSize &source,const QSize &view) {
    const double scale=std::min(double(view.width())/source.width(),double(view.height())/source.height());
    const QSizeF shape(source.width()*scale,source.height()*scale);
    return QRectF((view.width()-shape.width())/2,(view.height()-shape.height())/2,shape.width(),shape.height());
}
double colourError(const QColor &a,const QColor &b) {
    return (std::abs(a.red()-b.red())+std::abs(a.green()-b.green())+std::abs(a.blue()-b.blue()))/3.0;
}
QVariantMap gridCheck(const QImage &img,const QSize &size,int phase,bool inspectFit) {
    if(img.isNull()||size.isEmpty()||(phase!=0&&phase!=1))return {{"ok",false}};
    const QRectF target=inspectFit?fitted(size,img.size()):QRectF(QPointF{},img.size());
    if(!inspectFit&&std::abs(double(img.width())/img.height()-double(size.width())/size.height())>.015)
        return {{"ok",false},{"aspectMismatch",true}};
    double sum=0,peak=0;int count=0,opaque=0;
    for(int y=0;y<5;++y)for(int x=0;x<5;++x) {
        // Sampling centres of all 25 independently known source cells
        // (including both edge rows and columns) catches crop/stretch/flip.
        const int sx=qBound(0,qRound(target.left()+target.width()*(x+.5)/5),img.width()-1);
        const int sy=qBound(0,qRound(target.top()+target.height()*(y+.5)/5),img.height()-1);
        const auto p=img.pixelColor(sx,sy);
        if(p.alpha()>200)++opaque;
        const double error=colourError(p,cell(phase,x,y));sum+=error;peak=std::max(peak,error);++count;
    }
    bool bars=true;int barSamples=0;
    if(inspectFit) {
        QList<QPointF> samples;
        if(target.left()>4) samples<<QPointF(target.left()/2,img.height()/2.0)
                                  <<QPointF(img.width()-target.left()/2,img.height()/2.0);
        if(target.top()>4) samples<<QPointF(img.width()/2.0,target.top()/2)
                                 <<QPointF(img.width()/2.0,img.height()-target.top()/2);
        for(const auto &pt:samples) {
            const auto p=img.pixelColor(qBound(0,qRound(pt.x()),img.width()-1),qBound(0,qRound(pt.y()),img.height()-1));
            bars &= p.alpha()<25||std::max({p.red(),p.green(),p.blue()})<45;
            ++barSamples;
        }
    }
    return {{"ok",opaque==25&&sum/count<25&&peak<50&&bars},
            {"samples",count},{"opaqueSamples",opaque},{"meanColourError",sum/count},{"maxColourError",peak},
            {"bars",barSamples},{"barsDarkOrTransparent",bars},
            {"targetX",target.x()},{"targetY",target.y()},{"targetWidth",target.width()},{"targetHeight",target.height()}};
}
// Layouts and repeaters can give visual items a different QObject owner.
// Geometry is a visual-tree contract, not QObject ownership.
QList<QQuickItem *> visualDescendants(QQuickItem *root) {
    QList<QQuickItem *> items;
    for(auto *child:root->childItems()) {
        items.append(child);
        items.append(visualDescendants(child));
    }
    return items;
}
QQuickItem *visualNamed(QQuickItem *root,const QString &name) {
    for(auto *i:visualDescendants(root))if(i->objectName()==name)return i;
    return nullptr;
}
QQuickItem *visibleLabel(QQuickItem *root,const QString &text) {
    for(auto *i:visualDescendants(root))
        if(i->isVisible()&&i->property("text").toString()==text&&i->width()>0&&i->height()>0)return i;
    return nullptr;
}
bool inside(const QRectF &r,const QRectF &outer) {
    return !r.isEmpty()&&outer.adjusted(-1,-1,1,1).contains(r);
}
QQuickItem *surface(QQuickItem *phone) {
    for(auto *i:phone->findChildren<QQuickItem *>())
        if(i->metaObject()->indexOfProperty("nativeTextureActive")>=0&&i->metaObject()->indexOfProperty("engine")>=0)
            return i;
    return nullptr;
}
}
class DouyinGridFixture final : public QObject {
    Q_OBJECT
    QTemporaryDir scratch;
    std::unique_ptr<MediaEngine> media;
    std::unique_ptr<Studio> studio;
    QHash<QString,QByteArray> sourceHashes;
    QString file(const QString &name) const {return scratch.filePath(name);}
    QString source(const QString &orientation) const {return file(orientation+".mp4");}
    void build(const QString &orientation) {
        const auto size=dimensions(orientation);
        QStringList stills;
        for(int phase=0;phase<2;++phase){
            QImage img(size,QImage::Format_RGB32);QPainter p(&img);
            for(int y=0;y<5;++y)for(int x=0;x<5;++x) {
                const int left=x*size.width()/5,top=y*size.height()/5;
                p.fillRect(left,top,(x+1)*size.width()/5-left,(y+1)*size.height()/5-top,cell(phase,x,y));
            }
            p.end();
            const auto png=file(orientation+QString::number(phase)+".png");
            if(!img.save(png))qFatal("Synthetic grid image write failed");
            stills<<png;
        }
        QProcess ff;
        ff.start("ffmpeg",{"-v","error","-y","-loop","1","-framerate","25","-t","2","-i",stills[0],
            "-loop","1","-framerate","25","-t","2","-i",stills[1],"-filter_complex","[0:v][1:v]concat=n=2:v=1:a=0",
            "-c:v","mpeg4","-q:v","2","-pix_fmt","yuv420p",source(orientation)});
        if(!ff.waitForFinished(30000)||ff.exitStatus()!=QProcess::NormalExit||ff.exitCode()!=0)
            qFatal("Synthetic grid video encode failed");
        sourceHashes.insert(orientation,digest(source(orientation)));
        if(sourceHashes.value(orientation).isEmpty())qFatal("Grid video SHA unavailable");
    }
public:
    Q_INVOKABLE QUrl video(const QString &orientation) const {
        return dimensions(orientation).isEmpty()?QUrl{}:QUrl::fromLocalFile(source(orientation));
    }
    Q_INVOKABLE void pumpNative(){pump();}
    Q_INVOKABLE bool nativeGrid(const QString &orientation,int phase) {
        pump();const auto result=gridCheck(media->previewFrame(),dimensions(orientation),phase,false);
        return result.value("ok").toBool();
    }
    Q_INVOKABLE QVariantMap captureGrid(QQuickItem *phone,const QString &orientation,int phase,const QString &tag) {
        if(!phone||!QRegularExpression("^[a-z0-9-]+$").match(tag).hasMatch())return {};
        auto *view=surface(phone);if(!view)return {{"ok",false},{"surfaceFound",false}};
        const auto img=grab(view),composite=grab(phone);
        const auto native=gridCheck(media->previewFrame(),dimensions(orientation),phase,false);
        auto result=gridCheck(img,dimensions(orientation),phase,true);
        const bool screens=!img.isNull()&&!composite.isNull()&&img.save(file(tag+"-surface.png"))&&composite.save(file(tag+"-phone.png"));
        result["ok"]=result.value("ok").toBool()&&native.value("ok").toBool()&&screens;
        result["native"]=native;result["screenshots"]=screens;
        qInfo()<<"DOUYIN_REAL_GRID"<<tag<<result;
        return result;
    }
    Q_INVOKABLE bool chrome(QQuickItem *phone,bool wide) {
        if(!phone)return false;
        auto *rail=visualNamed(phone,"douyinActionRail");
        const auto ratio=phone->width()/phone->height(),expect=wide?19.5/9:9/19.5;
        if(std::abs(ratio-expect)>.012||!rail)return false;
        const auto outer=phone->boundingRect();
        const QStringList labels={"首页","朋友","发布","消息","我"};
        auto *top=visibleLabel(phone,"推荐");
        if(wide) {
            if(top||rail->isVisible())return false;
            for(const auto &name:labels)if(visibleLabel(phone,name))return false;
        }else{
            if(!top||!rail->isVisible())return false;
            const auto topRect=top->mapRectToItem(phone,top->boundingRect());
            if(!inside(topRect,outer)||topRect.center().y()>phone->height()*.18)return false;
            double previous=-1,bottomY=phone->height();
            for(const auto &name:labels){
                auto *i=visibleLabel(phone,name);if(!i)return false;
                const auto r=i->mapRectToItem(phone,i->boundingRect());
                if(!inside(r,outer)||r.center().y()<phone->height()*.80||r.center().x()<=previous)return false;
                previous=r.center().x();bottomY=std::min(bottomY,r.top());
            }
            const auto rr=rail->mapRectToItem(phone,rail->boundingRect());
            if(!inside(rr,outer)||rr.center().x()<phone->width()*.83||rr.bottom()>bottomY+3)return false;
            double prior=-1;
            for(const auto &name:QStringList{"douyinFollow","douyinLike","douyinComment","douyinSave","douyinShare"}){
                auto *i=visualNamed(rail,name);if(!i||!i->isVisible())return false;
                const auto rect=i->mapRectToItem(phone,i->boundingRect());
                if(!inside(rect,outer)||rect.center().y()<=prior)return false;
                prior=rect.center().y();
            }
        }
        qInfo()<<"DOUYIN_CHROME_GEOMETRY"<<wide<<ratio;
        return true;
    }
    Q_INVOKABLE bool safeOverlay(QQuickItem *phone,bool wide,const QString &baseTag,const QString &safeTag) {
        if(!phone||!QRegularExpression("^[a-z0-9-]+$").match(baseTag).hasMatch()||
           !QRegularExpression("^[a-z0-9-]+$").match(safeTag).hasMatch())return false;
        auto *safe=phone->findChild<QQuickItem *>("douyinSafeArea");
        if(!safe||!safe->isVisible())return false;
        QImage before(file(baseTag+"-phone.png")),after=grab(phone);
        if(before.isNull()||after.isNull()||before.size()!=after.size()||!after.save(file(safeTag+"-phone.png")))return false;
        int guides=0;
        for(auto *i:safe->childItems())if(i->isVisible()){
            ++guides;const auto r=i->mapRectToItem(phone,i->boundingRect());
            if(!inside(r,phone->boundingRect()))return false;
            const double sx=double(before.width())/phone->width(),sy=double(before.height())/phone->height();
            const QRect pixels=QRectF(r.x()*sx,r.y()*sy,r.width()*sx,r.height()*sy).toAlignedRect().intersected(before.rect());
            int changed=0;
            for(int y=pixels.top();y<=pixels.bottom();y+=2)for(int x=pixels.left();x<=pixels.right();x+=2)
                if(colourError(before.pixelColor(x,y),after.pixelColor(x,y))>8)++changed;
            if(changed<5)return false;
        }
        qInfo()<<"DOUYIN_SAFE_OVERLAY_PIXELS"<<wide<<guides;
        return guides==3;
    }
    Q_INVOKABLE QQuickItem *progress(QObject *dialog) const {
        if(!dialog)return nullptr;
        for(auto *i:dialog->findChildren<QQuickItem *>())
            if(i->isVisible()&&i->metaObject()->indexOfProperty("from")>=0&&
                i->metaObject()->indexOfProperty("to")>=0&&i->metaObject()->indexOfProperty("pressed")>=0&&
                i->property("to").toDouble()>=media->durationMs()-1)return i;
        return nullptr;
    }
    Q_INVOKABLE QString protectedDoc(const QString &pid) const {
        Store db(file("studio"),Store::Access::ReadOnly);auto doc=db.get("documents",pid);
        doc.remove("openedAt");doc.remove("updatedAt");
        return QString::fromLatin1(QCryptographicHash::hash(QJsonDocument(doc).toJson(QJsonDocument::Compact),QCryptographicHash::Sha256).toHex());
    }
    Q_INVOKABLE bool sourceIntact(const QString &orientation) const {
        return !sourceHashes.value(orientation).isEmpty()&&digest(source(orientation))==sourceHashes.value(orientation);
    }
public slots:
    void applicationAvailable() {
        if(QGuiApplication::platformName()!="offscreen"||!scratch.isValid())qFatal("Isolated offscreen fixture required");
        scratch.setAutoRemove(false);qInfo()<<"DOUYIN_SYNTHETIC_EVIDENCE_ROOT"<<scratch.path();
        QCoreApplication::setOrganizationName("AntCutDouyinGridTest");QCoreApplication::setApplicationName("douyin-grid");
        QSettings::setDefaultFormat(QSettings::IniFormat);QSettings::setPath(QSettings::IniFormat,QSettings::UserScope,file("settings"));
        QQuickStyle::setStyle("Basic");registerMediaTypes();
        build("portrait");build("landscape");
    }
    void qmlEngineAvailable(QQmlEngine *engine) {
        media=std::make_unique<MediaEngine>();studio=std::make_unique<Studio>(file("studio"),media.get());
        auto *c=engine->rootContext();c->setContextProperty("studio",studio.get());c->setContextProperty("media",media.get());
        c->setContextProperty("gridFixture",this);
    }
};
QUICK_TEST_MAIN_WITH_SETUP(native_douyin_pixels_ui,DouyinGridFixture)
#include "driver.moc"
