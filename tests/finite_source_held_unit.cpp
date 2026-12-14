#include "typedproposalproof.h"
#include "core/analysisinput.h"
#include "common.h"
#include <QCoreApplication>
#include <QTemporaryDir>
#include <QFile>
#include <QFileInfo>
#include <QCryptographicHash>
#include <cstdio>
#include <thread>
#include <atomic>
namespace {
using namespace ProposalSourceProof;
QString sha(const QString&p){QFile f(p);require(f.open(QIODevice::ReadOnly),"actual file");QCryptographicHash h(QCryptographicHash::Sha256);require(h.addData(&f),"sha");return QString::fromLatin1(h.result().toHex());}
void make(const QString&p,int miB,char fill){QFile f(p);require(f.open(QIODevice::WriteOnly|QIODevice::Truncate),"new synthetic file");QByteArray block(1024*1024,fill);for(int i=0;i<miB;++i)require(f.write(block)==block.size(),"fixture byte count");}
QJsonObject desc(const QString&p){return{{"path",p},{"signature",analysisFileSignature(p)},{"objectStamp",nativeFileStamp(p)},{"bytes",QFileInfo(p).size()},{"sha256",sha(p)}};}
bool mutate(const QString&p,const QDateTime&old){
    QFile f(p);if(!f.open(QIODevice::ReadWrite))return false;
    return f.seek(f.size()-1)&&f.write("Z",1)==1&&f.flush()&&f.setFileTime(old,QFileDevice::FileModificationTime);
}
}
int main(int argc,char**argv){QCoreApplication a(argc,argv);try{
    QTemporaryDir tmp;require(tmp.isValid(),"temporary synthetic dir");
    const auto p=tmp.filePath("related.bin"),other=tmp.filePath("other.bin");
    make(p,40,'A');make(other,2,'B');
    const auto d=desc(p);const auto unrelated=sha(other);require(!d.value("objectStamp").toString().isEmpty(),"native object identity");
    auto monitor=std::make_shared<Monitor>();auto result=hashHeld(d,monitor);
    require(result.file&&result.result.value("ok")==true&&result.result.value("sha256")==d.value("sha256")&&result.result.value("bytes")==d.value("bytes")&&monitor->bytesRead.load()==QFileInfo(p).size()&&sha(other)==unrelated,"full actual related bytes only");
    require(nativeFileCurrent(result.file,p,d.value("objectStamp").toString()),"same held identity current");
    const auto mtime=QFileInfo(p).lastModified();const auto size=QFileInfo(p).size();
    const auto written=mutate(p,mtime);
#ifdef Q_OS_WIN
    // Actual read sharing must refuse write while our held object lives.
    // Do not assume this from source review; assert on the real Windows run.
    require(!written&&nativeFileCurrent(result.file,p,d.value("objectStamp").toString()),"Windows actual write exclusion");
    result.file.reset();require(mutate(p,mtime),"released Windows handle");
#else
    require(written&&!nativeFileCurrent(result.file,p,d.value("objectStamp").toString()),"POSIX same-held stamp detected mutation");
    result.file.reset();
#endif
    require(QFileInfo(p).size()==size&&QFileInfo(p).lastModified()==mtime&&sha(p)!=d.value("sha256"),"actual same size/mtime changed");
    require(!hashHeld(d,std::make_shared<Monitor>()).file,"old stamp rejected");
    auto d2=desc(p);d2["sha256"]=d.value("sha256");monitor=std::make_shared<Monitor>();
    require(!hashHeld(d2,monitor).file&&monitor->bytesRead.load()==size,"same current metadata but stale digest forces real SHA rejection");
    d2=desc(p);monitor=std::make_shared<Monitor>();monitor->cancelled.store(true);
    require(hashHeld(d2,monitor).result.value("cancelled")==true&&monitor->bytesRead.load()==0,"cancel before read");
    monitor=std::make_shared<Monitor>();require(!hashHeld(d2,monitor,size-1).file&&monitor->bytesRead.load()==0,"real size budget");
    make(p,128,'C');d2=desc(p);monitor=std::make_shared<Monitor>();std::atomic_bool done=false;
    HeldHash interrupted;std::thread worker([&]{interrupted=hashHeld(d2,monitor);done.store(true);});
    while(!done.load()&&monitor->bytesRead.load()==0)std::this_thread::yield();
    monitor->cancelled.store(true);worker.join();
    require(!interrupted.file&&interrupted.result.value("cancelled")==true&&monitor->bytesRead.load()>0&&monitor->bytesRead.load()<QFileInfo(p).size(),"real mid-read cancellation");
    const auto d3=desc(p);monitor=std::make_shared<Monitor>();result=hashHeld(d3,monitor);require(bool(result.file),"fresh held large object");
    const auto replacement=tmp.filePath("replacement.bin"),retired=tmp.filePath("retired.bin");make(replacement,128,'D');
    {QFile f(replacement);require(f.open(QIODevice::ReadWrite)&&f.setFileTime(QFileInfo(p).lastModified(),QFileDevice::FileModificationTime),"replacement timestamp");}
#ifdef Q_OS_WIN
    require(!QFile::rename(p,retired),"Windows held read share excludes rename");result.file.reset();require(QFile::rename(p,retired),"Windows handle released");
#else
    require(QFile::rename(p,retired),"POSIX actual path replaced");
#endif
    require(QFile::rename(replacement,p),"replacement installed");
#ifndef Q_OS_WIN
    require(!nativeFileCurrent(result.file,p,d3.value("objectStamp").toString()),"hashed object path replacement detected");
#endif
    require(QFileInfo(p).size()==d3.value("bytes").toInteger()&&sha(p)!=d3.value("sha256")&&sha(other)==unrelated,"actual peer untouched");
    std::puts("finite held-source exact real bytes, cancellation and object controls");return 0;
}catch(const std::exception&e){std::fprintf(stderr,"finite held-source: %s\n",e.what());return 1;}}
