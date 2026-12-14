#include "typedproposalproof.h"
#include "core/analysisinput.h"
#include <QCryptographicHash>
#include <QFile>
#include <QFileInfo>
#include <QDir>
#include <limits>
#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <io.h>
#else
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>
#include <cerrno>
#endif

namespace {
#ifdef Q_OS_WIN
QString fileStamp(HANDLE handle){
    if(handle==INVALID_HANDLE_VALUE||handle==nullptr)return {};
    FILE_ID_INFO id{};FILE_BASIC_INFO basic{};FILE_STANDARD_INFO standard{};
    if(!GetFileInformationByHandleEx(handle,FileIdInfo,&id,sizeof(id))||
       !GetFileInformationByHandleEx(handle,FileBasicInfo,&basic,sizeof(basic))||
       !GetFileInformationByHandleEx(handle,FileStandardInfo,&standard,sizeof(standard))||
       standard.Directory||basic.ChangeTime.QuadPart<=0||standard.EndOfFile.QuadPart<0)return {};
    const QByteArray bytes(reinterpret_cast<const char*>(id.FileId.Identifier),16);
    if(bytes==QByteArray(16,'\0'))return {};
    return QStringLiteral("%1/%2/%3/%4/%5/%6").arg(qulonglong(id.VolumeSerialNumber))
        .arg(QString::fromLatin1(bytes.toHex())).arg(qlonglong(standard.EndOfFile.QuadPart))
        .arg(qlonglong(basic.LastWriteTime.QuadPart)).arg(qlonglong(basic.ChangeTime.QuadPart)).arg(qlonglong(basic.CreationTime.QuadPart));
}
QString openedStamp(QFile &f){
    if(f.handle()<0)return {};
    return fileStamp(reinterpret_cast<HANDLE>(_get_osfhandle(f.handle())));
}
#else
QString fileStamp(const struct stat &info){
    if(!S_ISREG(info.st_mode)||info.st_size<0||!info.st_ino)return {};
#ifdef Q_OS_MACOS
    const auto m=info.st_mtimespec,c=info.st_ctimespec;
#else
    const auto m=info.st_mtim,c=info.st_ctim;
#endif
    // No trustworthy sub-second clock: fail closed for the strict pilot.
    if(!m.tv_nsec&&!c.tv_nsec)return {};
    return QStringLiteral("%1/%2/%3/%4/%5/%6/%7").arg(qulonglong(info.st_dev)).arg(qulonglong(info.st_ino))
        .arg(qlonglong(info.st_size)).arg(qlonglong(m.tv_sec)).arg(qlonglong(m.tv_nsec))
        .arg(qlonglong(c.tv_sec)).arg(qlonglong(c.tv_nsec));
}
struct ScopedInputFd {
    int fd=-1;
    ~ScopedInputFd(){if(fd>=0)::close(fd);}
};
QString openedStamp(QFile &f){
    struct stat info{};
    return f.handle()>=0&&::fstat(f.handle(),&info)==0?fileStamp(info):QString{};
}
#endif
}
QString ProposalSourceProof::nativeHeldFileStamp(qintptr nativeHandle){
#ifdef Q_OS_WIN
    return fileStamp(reinterpret_cast<HANDLE>(nativeHandle));
#else
    struct stat info{};
    return nativeHandle>=0&&nativeHandle<=std::numeric_limits<int>::max()&&
        ::fstat(static_cast<int>(nativeHandle),&info)==0?fileStamp(info):QString{};
#endif
}
QString ProposalSourceProof::nativeFileStamp(const QString &path){
    if(path.isEmpty())return {};
#ifdef Q_OS_WIN
    const auto native=QDir::toNativeSeparators(QFileInfo(path).absoluteFilePath());
    const HANDLE handle=CreateFileW(reinterpret_cast<LPCWSTR>(native.utf16()),FILE_READ_ATTRIBUTES,
        FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
    if(handle==INVALID_HANDLE_VALUE)return {};
    const auto result=fileStamp(handle);CloseHandle(handle);return result;
#else
    struct stat info{};
    return ::stat(QFile::encodeName(path).constData(),&info)==0?fileStamp(info):QString{};
#endif
}

struct ProposalSourceProof::LiveFile {
#ifdef Q_OS_WIN
    HANDLE handle=INVALID_HANDLE_VALUE;
    ~LiveFile(){if(handle!=INVALID_HANDLE_VALUE)CloseHandle(handle);}
    QString stamp()const{return fileStamp(handle);}
    qint64 read(char*buffer,qint64 bytes)const{
        if(handle==INVALID_HANDLE_VALUE||GetFileType(handle)!=FILE_TYPE_DISK||bytes<=0||bytes>1024*1024)return -1;
        DWORD count=0;
        return ReadFile(handle,buffer,DWORD(bytes),&count,nullptr)?qint64(count):-1;
    }
#else
    int fd=-1;
    ~LiveFile(){if(fd>=0)::close(fd);}
    QString stamp()const{
        struct stat info{};
        return fd>=0&&::fstat(fd,&info)==0?fileStamp(info):QString{};
    }
    qint64 read(char*buffer,qint64 bytes)const{
        if(fd<0||bytes<=0||bytes>1024*1024)return -1;
        ssize_t n;do{n=::read(fd,buffer,size_t(bytes));}while(n<0&&errno==EINTR);
        return qint64(n);
    }
#endif
};
bool ProposalSourceProof::nativeFileCurrent(const std::shared_ptr<LiveFile>&file,const QString&path,const QString&expectedStamp){
    return file&&!expectedStamp.isEmpty()&&file->stamp()==expectedStamp&&nativeFileStamp(path)==expectedStamp;
}
std::shared_ptr<ProposalSourceProof::LiveFile> ProposalSourceProof::holdNativeFile(const QString&path,const QString&expectedStamp){
    if(path.isEmpty()||expectedStamp.isEmpty())return {};
    auto file=std::make_shared<LiveFile>();
#ifdef Q_OS_WIN
    const auto native=QDir::toNativeSeparators(QFileInfo(path).absoluteFilePath());
    // No write/delete sharing requested while the validated edit commits.
    // Existing incompatible handles cause a conservative rejection.
    file->handle=CreateFileW(reinterpret_cast<LPCWSTR>(native.utf16()),GENERIC_READ,
        FILE_SHARE_READ,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
#else
    // O_NONBLOCK avoids waiting on a FIFO if a path is swapped; stamp()
    // rejects anything other than the originally observed regular file.
    file->fd=::open(QFile::encodeName(path).constData(),O_RDONLY|O_NONBLOCK|O_CLOEXEC);
#endif
    if(!nativeFileCurrent(file,path,expectedStamp))return {};
    return file;
}

QJsonObject ProposalSourceProof::hash(const QJsonObject&descriptors,const std::shared_ptr<Monitor>&monitor,qint64 maxBytes,bool strictObject){
    QJsonObject proof;
    const auto cancelled=[&]{return monitor&&monitor->cancelled.load(std::memory_order_relaxed);};
    const auto stopped=[](){return QJsonObject{{"ok",false},{"cancelled",true},{"reason","已取消素材核对"}};};
    const auto invalid=[](){return QJsonObject{{"ok",false},{"reason","素材已变，无法核对"}};};
    QByteArray buffer(1024*1024,Qt::Uninitialized);
    qint64 allBytes=0;if(maxBytes<=0)return invalid();
    for(auto it=descriptors.begin();it!=descriptors.end();++it){
        if(cancelled())return stopped();
        const auto d=it.value().toObject();const auto sig=d["signature"].toString(),path=d["path"].toString();
#ifndef Q_OS_WIN
        ScopedInputFd nativeInput;
#endif
        QFile input(path);const auto expectedSize=QFileInfo(path).size();
        const auto stamp=strictObject?d.value("objectStamp").toString():QString{};
        // The expected object identity and byte budget come from the
        // admitted host binding, not a new worker-side path lookup.
        // Reject a replaced object before reading ANY bytes, even if its
        // Qt size/mtime/change-time signature happens to match.
        if(sig.isEmpty()||analysisFileSignature(path)!=sig||expectedSize<0||expectedSize>maxBytes-allBytes||
           (strictObject&&(stamp.isEmpty()||d.value("bytes").toInteger(-1)!=expectedSize||
                           nativeFileStamp(path)!=stamp)))return invalid();
#ifndef Q_OS_WIN
        if(strictObject){
            nativeInput.fd=::open(QFile::encodeName(path).constData(),O_RDONLY|O_NONBLOCK|O_CLOEXEC);
            if(nativeInput.fd<0||!input.open(nativeInput.fd,QIODevice::ReadOnly,QFileDevice::DontCloseHandle))return invalid();
        }else
#endif
        if(!input.open(QIODevice::ReadOnly))return invalid();
        if(strictObject&&(openedStamp(input)!=stamp||nativeFileStamp(path)!=stamp))return invalid();
        QCryptographicHash hash(QCryptographicHash::Sha256);
        qint64 bytes=0;
        while(bytes<expectedSize){
            if(cancelled())return stopped();
            const auto n=input.read(buffer.data(),qMin<qint64>(buffer.size(),expectedSize-bytes));
            if(n<=0)return invalid();
            bytes+=n;allBytes+=n;if(monitor)monitor->bytesRead.fetch_add(n,std::memory_order_relaxed);
            if(cancelled())return stopped();
            hash.addData(QByteArrayView(buffer.constData(),n));
        }
        if(cancelled())return stopped();
        if(input.error()!=QFileDevice::NoError||!input.atEnd()||analysisFileSignature(path)!=sig)return invalid();
        if(strictObject&&(openedStamp(input)!=stamp||nativeFileStamp(path)!=stamp))return invalid();
        QJsonObject entry{{"signature",sig},{"sha256",QString::fromLatin1(hash.result().toHex())}};
        if(strictObject){entry["objectStamp"]=stamp;entry["bytes"]=bytes;}
        proof[it.key()]=entry;
    }
    if(cancelled())return stopped();
    return {{"ok",true},{"proof",proof}};
}

ProposalSourceProof::HeldHash ProposalSourceProof::hashHeld(const QJsonObject&d,const std::shared_ptr<Monitor>&monitor,qint64 maxBytes){
    const auto invalid=[](){return HeldHash{QJsonObject{{"ok",false},{"reason","原片字节或对象已变化"}},{}};};
    const auto stopped=[](){return HeldHash{QJsonObject{{"ok",false},{"cancelled",true},{"reason","已取消原片核对"}},{}};};
    const auto cancelled=[&]{return monitor&&monitor->cancelled.load(std::memory_order_relaxed);};
    if(cancelled())return stopped();
    const auto path=d.value("path").toString(),sig=d.value("signature").toString(),stamp=d.value("objectStamp").toString();
    const auto expected=d.value("bytes").toInteger(-1);const auto sha=d.value("sha256").toString();
    if(path.isEmpty()||sig.isEmpty()||stamp.isEmpty()||expected<=0||expected>maxBytes||
       sha.size()!=64||QString::fromLatin1(QByteArray::fromHex(sha.toLatin1()).toHex())!=sha||
       QFileInfo(path).size()!=expected||analysisFileSignature(path)!=sig)return invalid();
    auto file=holdNativeFile(path,stamp);if(!file)return invalid();
    if(cancelled())return stopped();
    QByteArray buffer(1024*1024,Qt::Uninitialized);qint64 total=0;
    QCryptographicHash hash(QCryptographicHash::Sha256);
    while(total<expected){
        if(cancelled())return stopped();
        if(file->stamp()!=stamp)return invalid();
        const auto count=file->read(buffer.data(),qMin<qint64>(buffer.size(),expected-total));
        if(count<=0||count>expected-total)return invalid();
        total+=count;if(monitor)monitor->bytesRead.fetch_add(count,std::memory_order_relaxed);
        if(cancelled())return stopped();
        hash.addData(QByteArrayView(buffer.constData(),count));
    }
    // Test EOF on the very same object. At most one additional unsuccessful
    // read, no data from any other source and no GUI-thread byte access.
    if(cancelled())return stopped();
    char extra=0;
    if(file->read(&extra,1)!=0||hash.result().toHex()!=sha.toLatin1()||
       analysisFileSignature(path)!=sig||!nativeFileCurrent(file,path,stamp))return invalid();
    if(cancelled())return stopped();
    return {QJsonObject{{"ok",true},{"signature",sig},{"objectStamp",stamp},{"bytes",total},{"sha256",sha}},std::move(file)};
}
