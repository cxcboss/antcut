#include "typedproposalproof.h"
#include "core/analysisinput.h"
#include "core/sourceanalysis.h"
#include <QCoreApplication>
#include <QFile>
#include <QTemporaryDir>
#include <QThread>
#include <QElapsedTimer>
#include <QtConcurrentRun>
#include <iostream>
#include <stdexcept>

int main(int argc,char**argv){
    QCoreApplication app(argc,argv);
    try{
        auto require=[](bool ok,const char*text){if(!ok)throw std::runtime_error(text);};
        QTemporaryDir d;require(d.isValid(),"scratch unavailable");
        auto descriptor=[](const QString&path){return QJsonObject{{"fixture",QJsonObject{{"path",path},{"signature",analysisFileSignature(path)}}}};};
        const auto small=d.filePath("small.dat");{QFile f(small);require(f.open(QIODevice::WriteOnly),"small file");require(f.write(QByteArray(2*1024*1024,'a'))==2*1024*1024,"small bytes");}
        const auto smallDesc=descriptor(small);
        auto complete=std::make_shared<ProposalSourceProof::Monitor>();
        auto result=ProposalSourceProof::hash(smallDesc,complete);
        require(result["ok"].toBool()&&complete->bytesRead.load()==2*1024*1024&&
            result["proof"].toObject()["fixture"].toObject()["sha256"].toString()==SourceAnalysis::fileDigest(small,analysisFileSignature(small)),"complete full hash mismatch");
        auto pre=std::make_shared<ProposalSourceProof::Monitor>();pre->cancelled.store(true);
        result=ProposalSourceProof::hash(smallDesc,pre);
        require(result["cancelled"].toBool()&&!result["ok"].toBool()&&pre->bytesRead.load()==0,"pre-cancel read bytes");
        const auto big=d.filePath("large-sparse.dat");constexpr qint64 size=256LL*1024*1024;
        {QFile f(big);require(f.open(QIODevice::WriteOnly)&&f.resize(size),"sparse synthetic fixture");}
        const auto bigDesc=descriptor(big);
        auto live=std::make_shared<ProposalSourceProof::Monitor>();
        auto work=QtConcurrent::run([bigDesc,live]{return ProposalSourceProof::hash(bigDesc,live);});
        QElapsedTimer clock;clock.start();
        while(live->bytesRead.load()==0&&!work.isFinished()&&clock.elapsed()<3000)QThread::usleep(200);
        require(live->bytesRead.load()>0,"actual IO worker did not start");
        live->cancelled.store(true);work.waitForFinished();result=work.result();
        require(result["cancelled"].toBool()&&!result["ok"].toBool()&&live->bytesRead.load()<size,"actual cancelled worker read all bytes");
        std::cerr<<"actual mid-IO cancellation: "<<live->bytesRead.load()<<" of "<<size<<" bytes, "<<clock.elapsed()<<" ms\n";
        {QFile f(small);require(f.open(QIODevice::Append)&&f.write("drift")==5,"mutate synthetic file");}
        auto stale=std::make_shared<ProposalSourceProof::Monitor>();result=ProposalSourceProof::hash(smallDesc,stale);
        require(!result["ok"].toBool()&&stale->bytesRead.load()==0,"stale source signature read");
        std::cerr<<"full-byte digest parity; pre-cancel; real mid-read cancel; signature drift: 4/4\n";return 0;
    }catch(const std::exception&e){std::cerr<<"pending source proof: "<<e.what()<<"\n";return 1;}
}
