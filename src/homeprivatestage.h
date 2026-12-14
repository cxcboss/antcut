#pragma once
// Home-directory exports only: real local native namespace and no-clobber publication.
// A hidden directory is a presentation boundary, not an ACL or a secrecy claim.
#include "typedproposalproof.h"
#include <QByteArray>
#include <QCryptographicHash>
#include <QJsonDocument>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonObject>
#include <QRegularExpression>
#include <QUuid>
#include <QtGlobal>
#include <cstddef>
#include <cstring>
#include <memory>
#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <cstdint>
#include <vector>
#else
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>
#include <stdio.h>
#ifdef Q_OS_MACOS
#include <sys/stdio.h>
#endif
#ifdef Q_OS_LINUX
#include <sys/syscall.h>
#include <linux/fs.h>
#endif
#endif

namespace HomePrivateStage {
inline QString key(){return QStringLiteral("homePrivateStageV2");}
inline QString root(const QJsonObject &job){return job.value("homeDirectoryInput").toObject().value("outputDirectory").toString();}
inline QString id(const QJsonObject &job){return job.value("id").toString();}
inline QString stageFile(const QString &dir){return QDir(dir).filePath("render.mp4");}
inline QJsonValue sealIdentity(const QJsonObject &job){
    if(!job.contains(key()))return QJsonValue(QJsonValue::Undefined);
    return QString::fromLatin1(QCryptographicHash::hash(QJsonDocument(job.value(key()).toObject()).toJson(QJsonDocument::Compact),QCryptographicHash::Sha256).toHex());
}
inline bool validLeaf(const QString &name){
    static const QRegularExpression re(QStringLiteral("^\\.ant-stage-[0-9a-f]{8}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{12}$"));
    return re.match(name).hasMatch();
}
inline QString rootDir(const QString&path) {
    const QFileInfo i(path);
    if(path.isEmpty()||!i.isDir()||i.isSymLink()||i.canonicalFilePath()!=path)return {};
    return path;
}
#ifdef Q_OS_WIN
inline QString native(const QString&p){return QDir::toNativeSeparators(p);}
struct NativeHandle {
    HANDLE value=INVALID_HANDLE_VALUE;
    NativeHandle()=default;
    explicit NativeHandle(HANDLE h):value(h){}
    NativeHandle(const NativeHandle&)=delete;
    NativeHandle&operator=(const NativeHandle&)=delete;
    ~NativeHandle(){if(value!=INVALID_HANDLE_VALUE)CloseHandle(value);}
};
inline QString directoryIdentity(HANDLE h,bool hidden,qulonglong *volume=nullptr){
    if(h==INVALID_HANDLE_VALUE)return {};
    FILE_ID_INFO id{};FILE_ATTRIBUTE_TAG_INFO attr{};
    if(!GetFileInformationByHandleEx(h,FileIdInfo,&id,sizeof(id))||
       !GetFileInformationByHandleEx(h,FileAttributeTagInfo,&attr,sizeof(attr))||
       !(attr.FileAttributes&FILE_ATTRIBUTE_DIRECTORY)||(attr.FileAttributes&FILE_ATTRIBUTE_REPARSE_POINT)||
       (hidden&&!(attr.FileAttributes&FILE_ATTRIBUTE_HIDDEN)))return {};
    const QByteArray bytes(reinterpret_cast<const char*>(id.FileId.Identifier),16);
    if(bytes==QByteArray(16,'\0'))return {};
    if(volume)*volume=qulonglong(id.VolumeSerialNumber);
    return QStringLiteral("%1/%2").arg(qulonglong(id.VolumeSerialNumber)).arg(QString::fromLatin1(bytes.toHex()));
}
inline HANDLE openDirectory(const QString&p){
    const auto name=native(p);
    // For the duration of a native operation deny renames/deletes of each
    // validated parent directory. Do not interfere with unrelated handles.
    return CreateFileW(reinterpret_cast<LPCWSTR>(name.utf16()),FILE_READ_ATTRIBUTES|FILE_TRAVERSE,
        FILE_SHARE_READ|FILE_SHARE_WRITE,nullptr,OPEN_EXISTING,
        FILE_FLAG_BACKUP_SEMANTICS|FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
}
inline QString directoryIdentity(const QString&p,bool hidden,qulonglong *volume=nullptr){
    NativeHandle h(openDirectory(p));return directoryIdentity(h.value,hidden,volume);
}

// Windows publication: support only a local fixed NTFS volume, prove the
// authorized canonical drive path resolves to the held GUID namespace, and
// hold every directory identity (no FILE_SHARE_DELETE) through publication
// and readback. Unsupported UNC/reparse/aliases fail closed, never a fallback.
inline bool sameWinPath(QString a,QString b){
    while(a.endsWith('\\'))a.chop(1);
    while(b.endsWith('\\'))b.chop(1);
    return !a.isEmpty()&&!b.isEmpty()&&a.size()<=32767&&b.size()<=32767&&
        CompareStringOrdinal(reinterpret_cast<LPCWCH>(a.utf16()),int(a.size()),
                             reinterpret_cast<LPCWCH>(b.utf16()),int(b.size()),TRUE)==CSTR_EQUAL;
}
inline QString finalGuidPath(HANDLE h){
    if(h==INVALID_HANDLE_VALUE)return {};
    const DWORD flags=FILE_NAME_NORMALIZED|VOLUME_NAME_GUID;
    const DWORD n=GetFinalPathNameByHandleW(h,nullptr,0,flags);
    if(!n||n>32768)return {};
    std::vector<wchar_t> buf(size_t(n)+1);
    const DWORD got=GetFinalPathNameByHandleW(h,buf.data(),DWORD(buf.size()),flags);
    return got&&got<buf.size()?QString::fromWCharArray(buf.data(),int(got)):QString{};
}
inline bool safeWinLeaf(const QString&name){
    if(name.isEmpty()||name.size()>255||name=="."||name==".."||
       name.endsWith(' ')||name.endsWith('.'))return false;
    for(const QChar c:name)
        if(c.unicode()<32||QStringLiteral("<>:\"/\\|?*").contains(c))return false;
    // Extended GUID paths do not perform DOS normalization. Refuse ambiguous
    // device aliases before changing any file, including extension forms.
    const auto stem=name.section('.',0,0).trimmed();
    static const QRegularExpression reserved(QStringLiteral(
        "^(CON|PRN|AUX|NUL|CLOCK\\$|CONIN\\$|CONOUT\\$|COM[1-9\u00b9\u00b2\u00b3]|LPT[1-9\u00b9\u00b2\u00b3])$"),
        QRegularExpression::CaseInsensitiveOption);
    return !reserved.match(stem).hasMatch();
}
inline QString fixedNtfsGuid(const QString&drive){
    static const QRegularExpression drivePattern(QStringLiteral("^[A-Za-z]:\\\\$"));
    if(!drivePattern.match(drive).hasMatch()||
       GetDriveTypeW(reinterpret_cast<LPCWSTR>(drive.utf16()))!=DRIVE_FIXED)return {};
    wchar_t guid[128]{};
    if(!GetVolumeNameForVolumeMountPointW(reinterpret_cast<LPCWSTR>(drive.utf16()),guid,128))return {};
    const auto volume=QString::fromWCharArray(guid);
    const QString prefix=QStringLiteral("\\\\?\\Volume{"),tail=QStringLiteral("}\\");
    static const QRegularExpression uuid(QStringLiteral("^[0-9A-Fa-f]{8}-[0-9A-Fa-f]{4}-[0-9A-Fa-f]{4}-[0-9A-Fa-f]{4}-[0-9A-Fa-f]{12}$"));
    if(!volume.startsWith(prefix,Qt::CaseInsensitive)||!volume.endsWith(tail)||
       volume.size()!=prefix.size()+36+tail.size()||
       !uuid.match(volume.mid(prefix.size(),36)).hasMatch())return {};
    wchar_t fs[32]{};DWORD maxComponent=0;
    if(!GetVolumeInformationW(reinterpret_cast<LPCWSTR>(volume.utf16()),nullptr,0,nullptr,&maxComponent,nullptr,fs,32)||
       QString::fromWCharArray(fs).compare(QStringLiteral("NTFS"),Qt::CaseInsensitive)!=0||
       maxComponent!=255)return {};
    return volume;
}
inline QString guidChild(const QString&parent,const QString&leaf){
    return parent+(parent.endsWith('\\')?QString{}:QStringLiteral("\\"))+leaf;
}
struct WinPublicationChain {
    struct Pin {std::unique_ptr<NativeHandle> handle;QString path,identity;};
    std::vector<Pin> pins;
    QString drive,volume,rootPath,stagePath;
    qulonglong serial=0;
    bool add(const QString&path){
        if(path.isEmpty()||path.size()>32759||pins.size()>=256)return false;
        auto h=std::make_unique<NativeHandle>(openDirectory(path));
        qulonglong v=0;const auto identity=directoryIdentity(h->value,false,&v);
        if(identity.isEmpty()||(!pins.empty()&&v!=serial)||!sameWinPath(finalGuidPath(h->value),path))return false;
        for(const auto&p:pins)if(p.identity==identity)return false;
        if(pins.empty())serial=v;
        pins.push_back(Pin{std::move(h),path,identity});
        return true;
    }
    bool prepare(const QString&target,const QString&stageDir,HANDLE r,HANDLE d,
                 const QString&ri,const QString&di,qulonglong rv,qulonglong dv){
        const auto path=native(target);
        if(path.size()<3||path.size()>32759||!pins.empty())return false;
        drive=path.left(3);volume=fixedNtfsGuid(drive);
        if(volume.isEmpty()||!add(volume)||serial!=rv||rv!=dv)return false;
        QString at=volume;
        const auto suffix=path.mid(3);
        if(!suffix.isEmpty())for(const auto&part:suffix.split('\\')){
            if(!safeWinLeaf(part))return false;
            at=guidChild(at,part);if(!add(at))return false;
        }
        if(pins.back().identity!=ri||!sameWinPath(finalGuidPath(r),at))return false;
        rootPath=finalGuidPath(r);
        if(stageDir==target){
            if(di!=ri||!sameWinPath(finalGuidPath(d),rootPath))return false;
            stagePath=rootPath;
        }else{
            const QFileInfo f(stageDir);const auto leaf=f.fileName();
            if(f.absolutePath()!=target||QDir(target).filePath(leaf)!=stageDir||!safeWinLeaf(leaf))return false;
            at=guidChild(rootPath,leaf);
            if(!add(at)||pins.back().identity!=di||!sameWinPath(finalGuidPath(d),at))return false;
            stagePath=finalGuidPath(d);
        }
        return !rootPath.isEmpty()&&!stagePath.isEmpty()&&current();
    }
    bool current()const{
        if(pins.empty()||!sameWinPath(fixedNtfsGuid(drive),volume))return false;
        for(const auto&p:pins){
            qulonglong a=0,b=0;
            NativeHandle fresh(openDirectory(p.path));
            if(directoryIdentity(p.handle->value,false,&a)!=p.identity||a!=serial||
               directoryIdentity(fresh.value,false,&b)!=p.identity||b!=serial||
               !sameWinPath(finalGuidPath(p.handle->value),p.path)||
               !sameWinPath(finalGuidPath(fresh.value),p.path))return false;
        }
        return true;
    }
};
inline bool regularWinFile(HANDLE h,qulonglong volume,FILE_ID_INFO&identity,bool visible){
    FILE_STANDARD_INFO st{};FILE_ATTRIBUTE_TAG_INFO attr{};
    if(h==INVALID_HANDLE_VALUE||GetFileType(h)!=FILE_TYPE_DISK||
       !GetFileInformationByHandleEx(h,FileIdInfo,&identity,sizeof(identity))||
       !GetFileInformationByHandleEx(h,FileStandardInfo,&st,sizeof(st))||
       !GetFileInformationByHandleEx(h,FileAttributeTagInfo,&attr,sizeof(attr))||
       qulonglong(identity.VolumeSerialNumber)!=volume||st.NumberOfLinks!=1||st.DeletePending||st.Directory||
       (attr.FileAttributes&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT))||
       (visible&&(attr.FileAttributes&FILE_ATTRIBUTE_HIDDEN)))return false;
    const QByteArray bytes(reinterpret_cast<const char*>(identity.FileId.Identifier),16);
    return bytes!=QByteArray(16,'\0');
}
inline bool sameWinFileId(const FILE_ID_INFO&a,const FILE_ID_INFO&b){
    return a.VolumeSerialNumber==b.VolumeSerialNumber&&
        !std::memcmp(a.FileId.Identifier,b.FileId.Identifier,sizeof(a.FileId.Identifier));
}

inline bool createExclusive(const QString&p){
    const auto name=native(p);const auto raw=reinterpret_cast<LPCWSTR>(name.utf16());
    if(!CreateDirectoryW(raw,nullptr))return false; // never mutate existing directory
    // No rendered bytes exist yet: fail closed if native visibility cannot be set.
    const DWORD attr=GetFileAttributesW(raw);
    return attr!=INVALID_FILE_ATTRIBUTES&&(attr&FILE_ATTRIBUTE_DIRECTORY)&&
        !(attr&FILE_ATTRIBUTE_REPARSE_POINT)&&SetFileAttributesW(raw,FILE_ATTRIBUTE_HIDDEN);
}
#else
struct NativeHandle {
    int value=-1;
    NativeHandle()=default;
    explicit NativeHandle(int h):value(h){}
    NativeHandle(const NativeHandle&)=delete;
    NativeHandle&operator=(const NativeHandle&)=delete;
    ~NativeHandle(){if(value>=0)::close(value);}
};
inline QString directoryIdentity(int fd,bool,qulonglong *volume=nullptr){
    struct stat s{};
    if(fd<0||::fstat(fd,&s)||!S_ISDIR(s.st_mode)||!s.st_ino)return {};
    if(volume)*volume=qulonglong(s.st_dev);
    return QStringLiteral("%1/%2").arg(qulonglong(s.st_dev)).arg(qulonglong(s.st_ino));
}
inline int openDirectory(const QString&p){
    return ::open(QFile::encodeName(p).constData(),O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC);
}
inline QString directoryIdentity(const QString&p,bool hidden,qulonglong *volume=nullptr){
    NativeHandle h(openDirectory(p));return directoryIdentity(h.value,hidden,volume);
}
inline bool createExclusive(const QString&p){return ::mkdir(QFile::encodeName(p).constData(),0700)==0;}
#endif
inline bool stageNamespace(const QJsonObject&job,const QString&path,bool requireDirectory=true){
    const auto target=root(job),owner=id(job);
    const auto record=job.value(key()).toObject();
    if(owner.isEmpty()||target.isEmpty()||path.isEmpty()||QFileInfo(path).isSymLink())return false;
    if(!job.contains(key())){
        // Backward compatibility is read/verification of the exact old stage,
        // never a migration of its bytes or a new visible direct-root render.
        return QFileInfo(path).absolutePath()==target&&QRegularExpression(
            "^\\.ant-"+QRegularExpression::escape(owner)+"(?:-[0-9a-fA-F-]{36})?\\.mp4$").match(QFileInfo(path).fileName()).hasMatch();
    }
    if(record.size()!=6||record.value("version")!=2||record.value("jobId")!=owner||!record.value("visibleOutput").isBool()||
       record.value("rootIdentity").toString().isEmpty()||record.value("directoryIdentity").toString().isEmpty())return false;
    const auto leaf=record.value("leaf").toString();if(!validLeaf(leaf))return false;
    const auto dir=QDir(target).filePath(leaf);
    if(path!=stageFile(dir))return false;
    if(!requireDirectory)return true; // names only, e.g. completed legacy-compatible receipt display
    if(rootDir(target)!=target||rootDir(dir)!=dir||!QFileInfo(dir).isHidden())return false;
    qulonglong rv=0,dv=0;
    return directoryIdentity(target,false,&rv)==record.value("rootIdentity").toString()&&
        directoryIdentity(dir,true,&dv)==record.value("directoryIdentity").toString()&&rv==dv;
}
// Only the owner-authorized directory and exact safe destination spelling;
// a foreign hidden/symlink/directory leaf may already occupy this spelling.
// Never treat its type, visibility or bytes as the job's own output receipt.
inline bool destinationNamespace(const QJsonObject&job,const QString&path){
    const auto target=root(job);const QFileInfo f(path);const auto leaf=f.fileName();
    return !target.isEmpty()&&!path.isEmpty()&&f.absolutePath()==target&&path==QDir(target).filePath(leaf)&&
        !leaf.contains(':')&&!leaf.contains('\\')&&f.suffix().compare("mp4",Qt::CaseInsensitive)==0;
}
inline bool visibilityRequired(const QJsonObject&job){
    return job.value(key()).toObject().value("visibleOutput").toBool();
}
inline QString visibleAutomaticStem(QString stem){
    // Home's new default-generated names are visible; never rename an
    // already persisted old output or an explicit naming/pattern choice.
    if(stem.startsWith('.'))stem.prepend(QStringLiteral("成片"));
    return stem;
}
inline bool finalNamespace(const QJsonObject&job,const QString&path){
    const QFileInfo f(path);
    if(!destinationNamespace(job,path)||!f.isFile()||f.isSymLink()||
       (visibilityRequired(job)&&(f.fileName().startsWith('.')||f.isHidden())))return false;
#ifdef Q_OS_WIN
    const auto n=native(path);const DWORD attr=GetFileAttributesW(reinterpret_cast<LPCWSTR>(n.utf16()));
    if(attr==INVALID_FILE_ATTRIBUTES||(attr&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT))||
       (visibilityRequired(job)&&(attr&FILE_ATTRIBUTE_HIDDEN)))return false;
#endif
    return true;
}
inline bool allocate(QJsonObject&job,bool visibleOutput=true){
    const auto target=root(job),owner=id(job);
    if(owner.isEmpty()||rootDir(target)!=target)return false;
    // New owned directory each time; do not reuse or clean a pre-existing leaf.
    const auto leaf=QStringLiteral(".ant-stage-")+QUuid::createUuid().toString(QUuid::WithoutBraces);
    const auto dir=QDir(target).filePath(leaf);
    NativeHandle rootHandle(openDirectory(target));
    const auto r=directoryIdentity(rootHandle.value,false);
    if(r.isEmpty()||rootDir(target)!=target||!createExclusive(dir))return false;
    const auto d=directoryIdentity(dir,true);
    QJsonObject candidate=job;
    candidate[key()]=QJsonObject{{"version",2},{"jobId",owner},{"leaf",leaf},{"rootIdentity",r},{"directoryIdentity",d},{"visibleOutput",visibleOutput}};
    candidate["stageFile"]=stageFile(dir);
    if(d.isEmpty()||!stageNamespace(candidate,stageFile(dir))||QFileInfo::exists(stageFile(dir)))return false;
    job=candidate;return true;
}
struct RendererLease {
    NativeHandle rootHandle,stageHandle;
    explicit RendererLease(const QString&target,const QString&dir):rootHandle(openDirectory(target)),stageHandle(openDirectory(dir)){}
};
inline std::shared_ptr<RendererLease> rendererLease(const QJsonObject&job){
    const auto stage=job.value("stageFile").toString(),target=root(job);
    if(!job.contains(key())||!stageNamespace(job,stage)||QFileInfo::exists(stage))return {};
    auto lease=std::make_shared<RendererLease>(target,QFileInfo(stage).absolutePath());
    qulonglong rv=0,dv=0;
    const auto ri=directoryIdentity(lease->rootHandle.value,false,&rv),di=directoryIdentity(lease->stageHandle.value,true,&dv);
    const auto record=job.value(key()).toObject();
    if(ri.isEmpty()||di.isEmpty()||rv!=dv||ri!=record.value("rootIdentity").toString()||
       di!=record.value("directoryIdentity").toString()||!stageNamespace(job,stage)||QFileInfo::exists(stage))return {};
    return lease;
}
enum class PublishResult { NotMoved, MovedVerifiedIdentity, MovedUnverified };
// Compare directly against the very same open source object, not only its
// pathname. No data or handles are serialized.
#ifdef Q_OS_WIN
inline bool heldStampMatches(HANDLE file,const QString&expected){
    return !expected.isEmpty()&&ProposalSourceProof::nativeHeldFileStamp(reinterpret_cast<qintptr>(file))==expected;
}
#else
inline bool heldStampMatches(int fd,const QString&expected){
    return !expected.isEmpty()&&ProposalSourceProof::nativeHeldFileStamp(qintptr(fd))==expected;
}
#endif
inline PublishResult publishNoClobber(const QJsonObject &job,const QString &staged,const QString &output,const QString &expectedStamp){
    if(expectedStamp.isEmpty()||staged!=job.value("stageFile")||output!=job.value("outputPath")||!stageNamespace(job,staged)||
       !destinationNamespace(job,output)||(visibilityRequired(job)&&QFileInfo(output).fileName().startsWith('.'))||!QFileInfo(staged).isFile()||
       ProposalSourceProof::nativeFileStamp(staged)!=expectedStamp)return PublishResult::NotMoved;
    const auto target=root(job),stageDir=QFileInfo(staged).absolutePath();const auto record=job.value(key()).toObject();
    if(rootDir(target)!=target||rootDir(stageDir)!=stageDir)return PublishResult::NotMoved;
    // Verify opened native parent identities and same actual volume. All
    // path checks occur again under these handles before the native move.
    NativeHandle r(openDirectory(target)),d(openDirectory(stageDir));
    qulonglong rv=0,dv=0;const auto ri=directoryIdentity(r.value,false,&rv),di=directoryIdentity(d.value,job.contains(key()),&dv);
    if(ri.isEmpty()||di.isEmpty()||rv!=dv||
       (job.contains(key())&&(ri!=record.value("rootIdentity").toString()||di!=record.value("directoryIdentity").toString()))||
       !stageNamespace(job,staged)||!destinationNamespace(job,output))return PublishResult::NotMoved;
#ifdef Q_OS_WIN
    // Obtain a normalized volume GUID path from the actual held parent,
    // not from a new mutable device alias. Each ancestor stays pinned and
    // revalidated, not just the final target/stage directory.
    WinPublicationChain pinned;
    const auto leaf=QFileInfo(staged).fileName(),destination=QFileInfo(output).fileName();
    if(!safeWinLeaf(leaf)||!safeWinLeaf(destination)||
       !pinned.prepare(target,stageDir,r.value,d.value,ri,di,rv,dv))return PublishResult::NotMoved;
    const auto source=guidChild(pinned.stagePath,leaf),final=guidChild(pinned.rootPath,destination);
    if(source.size()>32759||final.size()>32759)return PublishResult::NotMoved;
    NativeHandle file(CreateFileW(reinterpret_cast<LPCWSTR>(source.utf16()),DELETE|FILE_READ_ATTRIBUTES,
        FILE_SHARE_READ,nullptr,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,nullptr));
    FILE_ID_INFO before{};
    if(!regularWinFile(file.value,pinned.serial,before,visibilityRequired(job))||
       !sameWinPath(finalGuidPath(file.value),source)||
       !heldStampMatches(file.value,expectedStamp)||ProposalSourceProof::nativeFileStamp(staged)!=expectedStamp||
       directoryIdentity(r.value,false)!=ri||directoryIdentity(d.value,job.contains(key()))!=di||
       !stageNamespace(job,staged)||!destinationNamespace(job,output)||!pinned.current())return PublishResult::NotMoved;
    // Documented FileRenameInfo absolute destination, RootDirectory NULL.
    // Same-volume native rename of the held source; no copy or overwrite.
    // The aligned SDK layout, byte length and terminator were verified in
    // the independent real Windows experiment, including actual collision.
    static_assert(sizeof(wchar_t)==2&&alignof(std::uint64_t)>=alignof(FILE_RENAME_INFO));
    const auto bytes=size_t(final.size())*sizeof(wchar_t);
    const auto total=offsetof(FILE_RENAME_INFO,FileName)+bytes+sizeof(wchar_t);
    if(!bytes||total<sizeof(FILE_RENAME_INFO)||total>MAXDWORD)return PublishResult::NotMoved;
    std::vector<std::uint64_t> buffer((total+sizeof(std::uint64_t)-1)/sizeof(std::uint64_t),0);
    auto *info=reinterpret_cast<FILE_RENAME_INFO*>(buffer.data());
    info->ReplaceIfExists=FALSE;info->RootDirectory=nullptr;info->FileNameLength=DWORD(bytes);
    std::memcpy(info->FileName,final.utf16(),bytes);
    if(!SetFileInformationByHandle(file.value,FileRenameInfo,info,DWORD(total)))return PublishResult::NotMoved;
    // Rename already happened: any readback discrepancy is MovedUnverified;
    // never delete, replay, overwrite or roll back by a resolved pathname.
    NativeHandle actual(CreateFileW(reinterpret_cast<LPCWSTR>(final.utf16()),FILE_READ_ATTRIBUTES,
        FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,nullptr));
    FILE_ID_INFO moved{},at{};
    const auto movedStamp=ProposalSourceProof::nativeHeldFileStamp(reinterpret_cast<qintptr>(file.value));
    return regularWinFile(file.value,pinned.serial,moved,visibilityRequired(job))&&
        regularWinFile(actual.value,pinned.serial,at,visibilityRequired(job))&&sameWinFileId(before,moved)&&sameWinFileId(moved,at)&&
        sameWinPath(finalGuidPath(file.value),final)&&sameWinPath(finalGuidPath(actual.value),final)&&
        pinned.current()&&directoryIdentity(r.value,false)==ri&&directoryIdentity(d.value,job.contains(key()))==di&&
        !movedStamp.isEmpty()&&heldStampMatches(actual.value,movedStamp)&&finalNamespace(job,output)&&
        ProposalSourceProof::nativeFileStamp(output)==movedStamp?PublishResult::MovedVerifiedIdentity:PublishResult::MovedUnverified;
#else
    // Relative directory descriptors prevent an ancestor replacement from
    // selecting a different parent on the native rename. The existing
    // post-rename full digest remains mandatory; POSIX cannot exclude an
    // arbitrary competing writer to an open file.
    const auto from=QFile::encodeName(QFileInfo(staged).fileName()),to=QFile::encodeName(QFileInfo(output).fileName());
    NativeHandle file(::openat(d.value,from.constData(),O_RDONLY|O_NOFOLLOW|O_NONBLOCK|O_CLOEXEC));
    struct stat held{},at{};
    if(file.value<0||::fstat(file.value,&held)||!S_ISREG(held.st_mode)||
       ::fstatat(d.value,from.constData(),&at,AT_SYMLINK_NOFOLLOW)||!S_ISREG(at.st_mode)||
       held.st_dev!=at.st_dev||held.st_ino!=at.st_ino||held.st_size!=at.st_size||
       !heldStampMatches(file.value,expectedStamp)||ProposalSourceProof::nativeFileStamp(staged)!=expectedStamp)return PublishResult::NotMoved;
#if defined(Q_OS_MACOS) && defined(RENAME_EXCL)
    const bool moved=::renameatx_np(d.value,from.constData(),r.value,to.constData(),RENAME_EXCL)==0;
#elif defined(Q_OS_LINUX) && defined(SYS_renameat2) && defined(RENAME_NOREPLACE)
    const bool moved=::syscall(SYS_renameat2,d.value,from.constData(),r.value,to.constData(),RENAME_NOREPLACE)==0;
#else
    const bool moved=false; // no fallback that might copy or overwrite
#endif
    // Independent full output hash remains required at the host. Never
    // delete a path from here if an arbitrary external writer races it.
    if(!moved)return PublishResult::NotMoved;
    const auto movedStamp=ProposalSourceProof::nativeHeldFileStamp(qintptr(file.value));
    return !::fstatat(r.value,to.constData(),&at,AT_SYMLINK_NOFOLLOW)&&S_ISREG(at.st_mode)&&
        held.st_dev==at.st_dev&&held.st_ino==at.st_ino&&held.st_size==at.st_size&&
        !movedStamp.isEmpty()&&finalNamespace(job,output)&&ProposalSourceProof::nativeFileStamp(output)==movedStamp?
            PublishResult::MovedVerifiedIdentity:PublishResult::MovedUnverified;
#endif
}
}
