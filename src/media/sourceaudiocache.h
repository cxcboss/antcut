#pragma once
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMessageAuthenticationCode>
#include <QMutex>
#include <QHash>
#include <QSaveFile>
#include <QUuid>
#include <functional>
#include <algorithm>
#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <sys/stat.h>
#endif

namespace SourceAudioCache {
inline constexpr int version = 1;
inline constexpr qint64 maxEntryBytes = 16 * 1024 * 1024;
inline constexpr qint64 maxCacheBytes = 128 * 1024 * 1024;
inline QString hash(const QByteArray &data) {
    return QString::fromLatin1(QCryptographicHash::hash(data,QCryptographicHash::Sha256).toHex());
}
inline QString hash(const QJsonObject &data) { return hash(QJsonDocument(data).toJson(QJsonDocument::Compact)); }
inline bool digestValid(const QString &digest) {
    if(digest.size()!=64)return false;
    return std::all_of(digest.cbegin(),digest.cend(),[](QChar c){return (c>='0'&&c<='9')||(c>='a'&&c<='f');});
}
inline QString signature(const QString &path) {
    const QFileInfo f(path);
    if(!f.isFile())return {};
    return QString::number(f.size())+"/"+QString::number(f.lastModified().toMSecsSinceEpoch())+
        "/"+QString::number(f.metadataChangeTime().toMSecsSinceEpoch());
}
// File identity and native full-resolution modification/change clock. A
// failed native query disables runtime hash memoization; no mtime-only hit.
inline QString strongFileStamp(const QString &path) {
#ifdef Q_OS_WIN
    if(path.isEmpty())return {};
    const auto native=QDir::toNativeSeparators(QFileInfo(path).absoluteFilePath());
    const HANDLE handle=CreateFileW(reinterpret_cast<LPCWSTR>(native.utf16()),FILE_READ_ATTRIBUTES,
        FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
    if(handle==INVALID_HANDLE_VALUE)return {};
    BY_HANDLE_FILE_INFORMATION info{};
    FILE_BASIC_INFO basic{};
    const bool ok=GetFileInformationByHandle(handle,&info)&&GetFileInformationByHandleEx(handle,FileBasicInfo,&basic,sizeof(basic));
    CloseHandle(handle);
    if(!ok||basic.ChangeTime.QuadPart<=0||(!info.nFileIndexHigh&&!info.nFileIndexLow))return {};
    return QString("%1/%2/%3/%4/%5/%6/%7/%8").arg(info.dwVolumeSerialNumber).arg(info.nFileIndexHigh)
        .arg(info.nFileIndexLow).arg(info.nFileSizeHigh).arg(info.nFileSizeLow).arg(basic.LastWriteTime.QuadPart)
        .arg(basic.ChangeTime.QuadPart).arg(basic.CreationTime.QuadPart);
#else
    struct stat info{};
    if(path.isEmpty()||::stat(QFile::encodeName(path).constData(),&info)!=0||!S_ISREG(info.st_mode))return {};
#ifdef Q_OS_MACOS
    const auto m=info.st_mtimespec,c=info.st_ctimespec;
#else
    const auto m=info.st_mtim,c=info.st_ctim;
#endif
    if(!m.tv_nsec&&!c.tv_nsec)return {}; // No trustworthy sub-second change clock.
    return QString("%1/%2/%3/%4/%5/%6/%7").arg(qulonglong(info.st_dev)).arg(qulonglong(info.st_ino))
        .arg(qlonglong(info.st_size)).arg(qlonglong(m.tv_sec)).arg(qlonglong(m.tv_nsec))
        .arg(qlonglong(c.tv_sec)).arg(qlonglong(c.tv_nsec));
#endif
}
inline QString fileDigest(const QString &path,const std::function<bool()> &cancelled={}) {
    const auto before=signature(path),strong=strongFileStamp(path);
    QFile file(path);
    if(before.isEmpty()||!file.open(QIODevice::ReadOnly))return {};
    QCryptographicHash sha(QCryptographicHash::Sha256);
    while(!file.atEnd()) {
        if(cancelled&&cancelled())return {};
        const auto chunk=file.read(1024*1024);
        if(chunk.isEmpty())return {};
        sha.addData(chunk);
    }
    if(file.error()!=QFileDevice::NoError||before!=signature(path)||strong!=strongFileStamp(path)||(cancelled&&cancelled()))return {};
    return QString::fromLatin1(sha.result().toHex());
}
// A stable runtime binary/model SHA can be reused in-process only while
// native file identity and both full-resolution clocks match exactly. Source
// media never uses this memo; each candidate hashes all original bytes.
inline QString stableRuntimeDigest(const QString &path,const std::function<bool()> &cancelled={}) {
    if(cancelled&&cancelled())return {};
    static QMutex mutex;
    static QHash<QString,QString> verified;
    const auto stamp=strongFileStamp(path);
    if(stamp.isEmpty())return fileDigest(path,cancelled);
    {
        QMutexLocker lock(&mutex);
        const auto hit=verified.value(stamp);
        if(!hit.isEmpty()&&stamp==strongFileStamp(path))return hit;
    }
    const auto digest=fileDigest(path,cancelled);
    if(digest.isEmpty()||stamp!=strongFileStamp(path))return {};
    QMutexLocker lock(&mutex);
    if(verified.size()>=128)verified.clear();
    verified.insert(stamp,digest);
    return digest;
}
inline bool validRanges(const QJsonArray &ranges) {
    if(ranges.isEmpty())return false;
    for(const auto &entry:ranges) {
        const auto r=entry.toObject();
        if(!r["startMs"].isDouble()||!r["endMs"].isDouble()||
           r["startMs"].toInteger(-1)<0||r["startMs"].toInteger(-1)!=r["startMs"].toDouble()||
           r["endMs"].toInteger(-1)!=r["endMs"].toDouble()||r["endMs"].toInteger(-1)<=r["startMs"].toInteger(-1))return false;
    }
    return true;
}
inline QJsonObject identity(const QString &digest,const QJsonArray &ranges,const QJsonObject &runtime) {
    if(!digestValid(digest)||!validRanges(ranges)||runtime.isEmpty())return {};
    return {{"version",version},{"source",digest},{"ranges",ranges},{"runtime",runtime}};
}
inline QDir directory(const QString &root) { return QDir(QDir(root).filePath("source-audio-v1")); }
inline QString alias(const QJsonObject &identity) {return hash(identity)+".json";}
inline QJsonObject read(const QString &root,const QJsonObject &expected) {
    if(root.isEmpty()||expected.isEmpty())return {};
    const auto cache=directory(root);
    if(QFileInfo(cache.absolutePath()).isSymLink())return {};
    QFile f(cache.filePath(alias(expected)));
    const QFileInfo info(f);
    if(!info.isFile()||info.isSymLink()||info.size()<=0||info.size()>maxEntryBytes||!f.open(QIODevice::ReadOnly))return {};
    QJsonParseError error{};
    const auto doc=QJsonDocument::fromJson(f.read(maxEntryBytes+1),&error);
    if(error.error!=QJsonParseError::NoError||!doc.isObject()||f.error()!=QFileDevice::NoError)return {};
    const auto saved=doc.object();
    const auto evidence=saved["evidence"].toObject();
    if(saved["identity"]!=expected||evidence.isEmpty()||saved["evidenceHash"]!=hash(evidence))return {};
    return evidence;
}
inline bool write(const QString &root,const QJsonObject &id,const QJsonObject &evidence,
                  const std::function<bool()> &cancelled={}) {
    if(root.isEmpty()||id.isEmpty()||evidence.isEmpty()||(cancelled&&cancelled()))return false;
    const auto cache=directory(root);
    if(!QDir().mkpath(cache.absolutePath())||QFileInfo(cache.absolutePath()).isSymLink())return false;
    const auto bytes=QJsonDocument(QJsonObject{{"identity",id},{"evidence",evidence},{"evidenceHash",hash(evidence)}}).toJson(QJsonDocument::Compact);
    if(bytes.size()>maxEntryBytes||QFileInfo(cache.filePath(alias(id))).isSymLink())return false;
    QSaveFile out(cache.filePath(alias(id)));
    out.setDirectWriteFallback(false);
    if(!out.open(QIODevice::WriteOnly))return false;
    out.setPermissions(QFileDevice::ReadOwner|QFileDevice::WriteOwner);
    if(out.write(bytes)!=bytes.size()||(cancelled&&cancelled())){out.cancelWriting();return false;}
    if(!out.commit())return false;
    // Cache-owned entries only. Keep the just-written key even on timestamp ties.
    const auto entries=cache.entryInfoList({"*.json"},QDir::Files|QDir::NoSymLinks,QDir::Time|QDir::Reversed);
    qint64 size=0;
    const auto owned=[](const QFileInfo &f){return digestValid(f.completeBaseName());};
    for(const auto &f:entries)if(owned(f))size+=f.size();
    for(const auto &f:entries) {
        if(size<=maxCacheBytes)break;
        if(!owned(f)||f.fileName()==alias(id))continue;
        if(QFile::remove(f.absoluteFilePath()))size-=f.size();
    }
    return true;
}
// In-process proof validates a completed observation retained by a still
// active job without hashing model files on the GUI thread. Across restart,
// new jobs always revalidate the persisted envelope and full current identity.
inline QByteArray secret() {
    static const QByteArray key=QUuid::createUuid().toRfc4122()+QUuid::createUuid().toRfc4122();
    return key;
}
inline QString stamp(QJsonObject receipt) {
    receipt.remove("stamp");
    return QString::fromLatin1(QMessageAuthenticationCode::hash(
        QJsonDocument(receipt).toJson(QJsonDocument::Compact),secret(),QCryptographicHash::Sha256).toHex());
}
inline QJsonObject seal(QJsonObject receipt) {receipt["stamp"]=stamp(receipt);return receipt;}
inline bool validReceipt(const QJsonObject &receipt) {
    return digestValid(receipt["stamp"].toString())&&receipt["stamp"]==stamp(receipt);
}
}
