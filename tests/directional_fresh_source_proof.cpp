// Independent strict-object primitive gate. Existing pending_source_proof
// remains untouched: this checks only newly opted-in object identity.
#include "typedproposalproof.h"
#include "directionalfreshproof.h"
#include "core/analysisinput.h"
#include <QCoreApplication>
#include <QCryptographicHash>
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
        auto need=[](bool ok,const char*reason){if(!ok)throw std::runtime_error(reason);};
        QTemporaryDir tmp;need(tmp.isValid(),"synthetic scratch");
        const auto path=tmp.filePath("target.bin"),other=tmp.filePath("unrelated.bin");
        const QByteArray bytes(2*1024*1024,'a');
        for(const auto&file:{path,other}){QFile f(file);need(f.open(QIODevice::WriteOnly)&&f.write(bytes)==bytes.size(),"synthetic input");}
        const auto strictDescriptor=[](const QString&file){return QJsonObject{{"target",QJsonObject{{"path",file},
            {"signature",analysisFileSignature(file)},{"objectStamp",ProposalSourceProof::nativeFileStamp(file)},{"bytes",QFileInfo(file).size()}}}};};
        const auto descriptor=[&]{return strictDescriptor(path);};
        const auto sha=QString::fromLatin1(QCryptographicHash::hash(bytes,QCryptographicHash::Sha256).toHex());
        const auto stamp=ProposalSourceProof::nativeFileStamp(path);
        need(!stamp.isEmpty()&&stamp!=ProposalSourceProof::nativeFileStamp(other),"native object identity");
        auto read=std::make_shared<ProposalSourceProof::Monitor>();
        auto accepted=ProposalSourceProof::hash(descriptor(),read,DirectionalFreshProof::byteBudget,true);
        const auto exact=accepted.value("proof").toObject().value("target").toObject();
        need(accepted.value("ok")==true&&read->bytesRead.load()==bytes.size()&&exact.value("sha256")==sha&&
            exact.value("objectStamp")==stamp&&exact.value("bytes")==bytes.size(),"strict exact bytes/object stamp");
        const QJsonObject binding{{"assetId","target"},{"sha256",sha},{"signature",analysisFileSignature(path)},
            {"objectStamp",stamp},{"bytes",bytes.size()}};
        need(DirectionalFreshProof::matchesWorker(binding,accepted,read->bytesRead.load()),"accepted worker binding");
        auto forged=binding;forged["sha256"]=QString(64,'0');
        need(!DirectionalFreshProof::matchesWorker(forged,accepted,read->bytesRead.load()),"wrong bytes rejected");
        forged=binding;forged["objectStamp"]=ProposalSourceProof::nativeFileStamp(other);
        need(!DirectionalFreshProof::matchesWorker(forged,accepted,read->bytesRead.load()),"wrong object rejected");
        auto legacy=std::make_shared<ProposalSourceProof::Monitor>();
        const auto old=ProposalSourceProof::hash(descriptor(),legacy).value("proof").toObject().value("target").toObject();
        need(old==QJsonObject{{"signature",analysisFileSignature(path)},{"sha256",sha}},"legacy result shape unchanged");
        const auto heldPath=tmp.filePath("held.bin"),moved=tmp.filePath("held-original.bin");
        need(QFile::copy(other,heldPath),"held object fixture");
        const auto heldStamp=ProposalSourceProof::nativeFileStamp(heldPath);
        auto held=ProposalSourceProof::holdNativeFile(heldPath,heldStamp);
        need(held&&ProposalSourceProof::nativeFileCurrent(held,heldPath,heldStamp),"actual held object current");
#ifdef Q_OS_WIN
        // Native Windows qualification must prove actual sharing, not merely
        // build this branch: no delete/rename or write sharing while held.
        need(!QFile::rename(heldPath,moved),"Windows held file permits rename");
        QFile writer(heldPath);
        need(!writer.open(QIODevice::ReadWrite),"Windows held file permits write");
        need(ProposalSourceProof::nativeFileCurrent(held,heldPath,heldStamp),"Windows held object changed");
#else
        need(QFile::rename(heldPath,moved)&&QFile::copy(other,heldPath),"replace path with identical bytes");
        need(!ProposalSourceProof::nativeFileCurrent(held,heldPath,heldStamp),"held original differs from replaced path");
#endif
        held.reset();
#ifdef Q_OS_WIN
        need(QFile::rename(heldPath,moved)&&QFile::copy(other,heldPath),"replacement when held Windows handle released");
#endif
        // Deterministic race model: worker sees the replacement's CURRENT
        // Qt signature and equal size, but the admitted object stamp is the
        // original. It must reject before reading even one byte.
        auto replaced=strictDescriptor(heldPath);auto replacedRow=replaced.value("target").toObject();
        replacedRow["objectStamp"]=heldStamp;replaced["target"]=replacedRow;
        auto denied=std::make_shared<ProposalSourceProof::Monitor>();
        const auto refused=ProposalSourceProof::hash(replaced,denied,DirectionalFreshProof::byteBudget,true);
        need(refused.value("ok")!=true&&refused.value("proof").toObject().isEmpty()&&denied->bytesRead.load()==0,"replacement native ID mismatch zero read");
        const auto oldDescriptor=descriptor();const auto mtime=QFileInfo(path).lastModified();
        QThread::msleep(5); // Ensure an actual native clock transition on the synthetic local filesystem.
        {QFile f(path);need(f.open(QIODevice::ReadWrite)&&f.write("b",1)==1&&f.flush()&&
            f.setFileTime(mtime,QFileDevice::FileModificationTime),"same size/mtime source mutation");}
        need(QFileInfo(path).size()==bytes.size()&&QFileInfo(path).lastModified().toMSecsSinceEpoch()==mtime.toMSecsSinceEpoch()&&
            ProposalSourceProof::nativeFileStamp(path)!=stamp,"native change clock/identity detects rewrite");
        auto stale=std::make_shared<ProposalSourceProof::Monitor>();
        need(ProposalSourceProof::hash(oldDescriptor,stale,DirectionalFreshProof::byteBudget,true).value("ok")!=true&&stale->bytesRead.load()==0,
            "expected native stamp rejects rewrite before read even if Qt signature unchanged");
        auto current=std::make_shared<ProposalSourceProof::Monitor>();
        const auto changed=ProposalSourceProof::hash(descriptor(),current,DirectionalFreshProof::byteBudget,true);
        const auto changedEntry=changed.value("proof").toObject().value("target").toObject();
        need(changed.value("ok")==true&&current->bytesRead.load()==bytes.size()&&changedEntry.value("sha256")!=sha&&
            !DirectionalFreshProof::matchesWorker(binding,changed,current->bytesRead.load()),"changed original full-byte digest");
        auto cancelled=std::make_shared<ProposalSourceProof::Monitor>();cancelled->cancelled=true;
        need(ProposalSourceProof::hash(descriptor(),cancelled,DirectionalFreshProof::byteBudget,true).value("cancelled")==true&&
            cancelled->bytesRead.load()==0,"strict pre-cancel no read");
        auto limited=std::make_shared<ProposalSourceProof::Monitor>();
        need(ProposalSourceProof::hash(descriptor(),limited,bytes.size()-1,true).value("ok")!=true&&limited->bytesRead.load()==0,"strict limit no read");
        const auto big=tmp.filePath("sparse.dat");constexpr qint64 bigSize=256LL*1024*1024;
        {QFile f(big);need(f.open(QIODevice::WriteOnly)&&f.resize(bigSize),"sparse synthetic fixture");}
        const auto bigDesc=strictDescriptor(big);
        auto live=std::make_shared<ProposalSourceProof::Monitor>();
        auto work=QtConcurrent::run([bigDesc,live]{return ProposalSourceProof::hash(bigDesc,live,DirectionalFreshProof::byteBudget,true);});
        QElapsedTimer clock;clock.start();
        while(live->bytesRead.load()==0&&!work.isFinished()&&clock.elapsed()<3000)QThread::usleep(200);
        need(live->bytesRead.load()>0,"strict actual worker started");
        live->cancelled=true;work.waitForFinished();
        need(work.result().value("cancelled")==true&&live->bytesRead.load()<bigSize,"strict real mid-read cancellation");
        std::cout<<"strict bytes, object stamp, legacy shape, mutation, bounds and actual cancellation verified\n";return 0;
    }catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}
}
