// Standalone local IPC fixture; no actual media/helper/provider invocation.
// Mock child is a physical copied test executable, not a product bypass.
#include "selectedreviewframeprocess.h"
#include <QCoreApplication>
#include <QEventLoop>
#include <QFile>
#include <QTemporaryDir>
#include <QThread>
#include <cstdio>
#include <iostream>
#include <stdexcept>

namespace R=SelectedReviewFrameProcess;
static void require(bool b,const char*s){if(!b)throw std::runtime_error(s);}
static QByteArray data(const QJsonObject&o){return QJsonDocument(o).toJson(QJsonDocument::Compact);}
static QString fileHash(const QString&path){QFile f(path);require(f.open(QIODevice::ReadOnly),"file hash");QCryptographicHash h(QCryptographicHash::Sha256);require(h.addData(&f),"digest");return QString::fromLatin1(h.result().toHex());}
static QJsonObject response(const QJsonObject&req){
    QImage image(24,16,QImage::Format_RGB888);image.fill(Qt::red);
    QByteArray jpeg;QBuffer buffer(&jpeg);require(buffer.open(QIODevice::WriteOnly)&&image.save(&buffer,"JPEG",80),"synthetic JPEG");
    const auto cell=req.value("cells").toArray().first().toObject();
    const auto at=cell.value("targetMs").toInteger();
    QJsonObject row{{"index",0},{"cell",cell},{"status","exact"},{"sampleMs",at},
        {"timestamp",QJsonObject{{"status","exact"},{"pts",at},{"timeBaseNumerator",1},{"timeBaseDenominator",1000}}},
        {"jpegSha256",R::sha(jpeg)},{"jpegBase64",QString::fromLatin1(jpeg.toBase64())}};
    return {{"version",1},{"coverage","sample_points_only"},{"frames",QJsonArray{row}}};
}
static void output(const QByteArray&b){std::fwrite(b.constData(),1,size_t(b.size()),stdout);std::fflush(stdout);}
static int child(const QString&mode){
    QFile input;require(input.open(stdin,QIODevice::ReadOnly),"mock stdin");
    const auto req=QJsonDocument::fromJson(input.readAll()).object();
    require(R::keys(req,{"op","version","path","selectedRange","cells"})&&req.value("op")=="selectedReviewFrames","exact local request");
    require(qgetenv("ANTCUT_SELECTED_REVIEW_FRAMES_ENABLE")=="1"&&qgetenv("PRIVATE_TEST_API_KEY").isEmpty(),"minimal environment");
    const auto raw=data(response(req));
    if(mode=="mock-valid"){output(raw);return 0;}
    if(mode=="mock-duplicate"){auto bad=raw;bad.replace("\"status\":\"exact\"","\"status\":\"exact\",\"st\\u0061tus\":\"exact\"");output(bad);return 0;}
    if(mode=="mock-nonzero"){output(raw);return 3;}
    if(mode=="mock-trailing"){output(raw+"junk");return 0;}
    if(mode=="mock-large"){output(QByteArray(R::maxRaw+1,'x'));return 0;}
    if(mode=="mock-stderr"){std::fwrite(QByteArray(R::maxErr+1,'x').constData(),1,size_t(R::maxErr+1),stderr);std::fflush(stderr);output(raw);return 0;}
    if(mode=="mock-cancel"||mode=="mock-timeout"||mode=="mock-stale"){
        output(raw);
        QFile marker(QDir::current().filePath(mode+".prefix"));require(marker.open(QIODevice::WriteOnly)&&marker.write("1")==1,"actual mock prefix marker");marker.close();
        QThread::msleep(10000);return 0;
    }
    return 4;
}
int main(int argc,char**argv){
    QCoreApplication app(argc,argv);
    const auto mode=QFileInfo(QCoreApplication::applicationFilePath()).completeBaseName();
    try{
        if(mode.startsWith("mock-"))return child(mode);
        QTemporaryDir temp;require(temp.isValid(),"isolated synthetic runtime");
        const auto root=QFileInfo(temp.path()).canonicalFilePath();
        const auto source=QDir(root).filePath("synthetic.mp4");
        QFile media(source);require(media.open(QIODevice::WriteOnly)&&media.write("mock source only")==16,"synthetic parser-only file");media.close();
        const R::Batch batch{source,1000,3000,{{1000,1500,1200}}};
        const auto req=R::request(batch);require(!req.isEmpty(),"closed request");
        for(const auto &bounds:QList<QPair<qint64,qint64>>{
            {1000,std::numeric_limits<qint64>::min()},
            {1000,std::numeric_limits<qint64>::max()},
            {std::numeric_limits<qint64>::min(),3000},
            {std::numeric_limits<qint64>::max(),3000},
            {3000,1000},{1000,1000},{1000,1249},{1000,31001}}){
            auto bad=batch;bad.begin=bounds.first;bad.end=bounds.second;
            require(R::request(bad).isEmpty(),"invalid/inverted/overflow extreme range denied");
        }
        auto parsed=R::parse(batch,data(response(req)));require(parsed.valid&&parsed.points.size()==1&&parsed.points.first().exact,"valid JPEG/rational parse");
        const auto good=response(req);
        auto change=[&](const QString&field,QJsonValue value){
            auto o=good;auto rows=o.value("frames").toArray();auto row=rows.first().toObject();row[field]=value;rows[0]=row;o["frames"]=rows;return data(o);
        };
        require(!R::parse(batch,change("sampleMs",1500)).valid,"exclusive boundary");
        require(!R::parse(batch,change("jpegSha256",QString(64,'a'))).valid,"wrong JPEG SHA");
        require(!R::parse(batch,change("jpegBase64","not jpeg")).valid,"invalid image");
        require(!R::parse(batch,change("timestamp",QJsonObject{{"status","exact"},{"pts",1201},{"timeBaseNumerator",1},{"timeBaseDenominator",1000}})).valid,"mismatched rational");
        require(!R::parse(batch,change("path","private")).valid,"extra sensitive field");
        require(!R::parse(batch,data(good)+"{}").valid,"valid prefix not sufficient");
        require(!R::parse(batch,QByteArray(R::maxRaw+1,'x')).valid,"raw bound");
        QJsonObject missed{{"version",1},{"coverage","sample_points_only"},{"frames",QJsonArray{
            QJsonObject{{"index",0},{"cell",R::cellJson(batch.cells.first())},{"status","missing"}}}}};
        parsed=R::parse(batch,data(missed));require(parsed.valid&&!parsed.points.first().exact&&parsed.points.first().jpeg.isEmpty(),"honest missing");
        qputenv("PRIVATE_TEST_API_KEY","never inherited");
        for(const auto&entry:QList<QPair<QString,R::Status>>{
            {"valid",R::Status::Ready},{"duplicate",R::Status::InvalidResponse},{"nonzero",R::Status::ChildFailed},
            {"trailing",R::Status::InvalidResponse},{"large",R::Status::OutputLimit},{"stderr",R::Status::OutputLimit},
            {"cancel",R::Status::Cancelled},{"timeout",R::Status::Timeout},{"stale",R::Status::Stale}}){
#ifdef Q_OS_WIN
            const QString suffix=".exe";
#else
            const QString suffix;
#endif
            const auto helper=QDir(root).filePath("mock-"+entry.first+suffix);
            require(QFile::copy(QCoreApplication::applicationFilePath(),helper),"physical mock child copy");
            require(QFile(helper).setPermissions(QFileDevice::ReadOwner|QFileDevice::WriteOwner|QFileDevice::ExeOwner),"mock executable permissions");
            R::Config config;config.helperPath=helper;config.privateRuntimeRoot=root;config.trustedToolDirs={root,QFileInfo(QCoreApplication::applicationDirPath()).canonicalFilePath()};
#ifdef Q_OS_WIN
            config.systemRoot=QFileInfo(qEnvironmentVariable("SystemRoot")).canonicalFilePath();
#endif
            config.remainingMs=entry.first=="timeout"?150:5000;
            R::Lease lease;lease.project="project";lease.job="job";lease.owner="owner";lease.step="step";lease.revision=2;lease.epoch=1;
            lease.actualBindingHash=QString(64,'a');lease.nativeReceiptHash=QString(64,'b');lease.profileHash=QString(64,'c');
            lease.sourceDigest=fileHash(source);lease.stagedDigest=lease.sourceDigest;lease.helperHash=fileHash(helper);
            lease.stagedPath=source;lease.helperPath=helper;lease.requestHash=R::sha(data(req));
            bool live=true;QEventLoop loop;int callbacks=0;R::Outcome got;
            auto session=new R::Session(&loop,batch,config,lease,[&]()->std::optional<R::Lease>{
                if(!live||fileHash(source)!=lease.stagedDigest||fileHash(helper)!=lease.helperHash)return {};
                return lease;
            },[&]{return live;},[&](R::Outcome result){callbacks++;got=std::move(result);loop.quit();});
            bool prefixObserved=false;
            QTimer marker;marker.setInterval(5);
            if(entry.first=="cancel"||entry.first=="stale"){
                QObject::connect(&marker,&QTimer::timeout,&loop,[&]{
                    if(!QFileInfo::exists(QDir(root).filePath("mock-"+entry.first+".prefix")))return;
                    marker.stop();prefixObserved=true;
                    if(entry.first=="cancel")session->cancel();else live=false;
                });
                marker.start();
            }
            QTimer::singleShot(8000,&loop,&QEventLoop::quit);loop.exec();
            marker.stop();
            require(callbacks==1&&got.status==entry.second,"actual child terminal disposition");
            if(entry.first=="cancel"||entry.first=="stale")require(prefixObserved,"actual valid prefix existed before cancellation/stale");
            require((got.status==R::Status::Ready&&got.points.size()==1)||got.points.isEmpty(),"no prefix/late points on failure");
            require(fileHash(source)==lease.stagedDigest,"unchanged synthetic source");
        }
        qunsetenv("PRIVATE_TEST_API_KEY");
        std::cout<<"selected-review-frame private local IPC mock child qualification\n";
        return 0;
    }catch(const std::exception&e){std::cerr<<e.what()<<"\n";return 1;}
}
