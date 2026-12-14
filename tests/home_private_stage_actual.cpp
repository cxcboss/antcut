// Actual native filesystem semantics on a new synthetic scratch only.
// This does not qualify the MediaEngine audiovisual path; that is still
// required by unchanged Home directory batch oracle.
#include "homeprivatestage.h"
#include "common.h"
#include "core/files.h"
#include <QCoreApplication>
#include <QTemporaryDir>
#include <QDebug>
namespace {
using Move=HomePrivateStage::PublishResult;
void write(const QString&p,const QByteArray&b){
    QFile f(p);require(f.open(QIODevice::WriteOnly|QIODevice::NewOnly)&&f.write(b)==b.size()&&f.flush(),"fresh synthetic local bytes");
}
QByteArray read(const QString&p){QFile f(p);require(f.open(QIODevice::ReadOnly),"read exact synthetic local bytes");return f.readAll();}
QJsonObject job(const QString&root){
    return {{"id","native-private-stage-synthetic"},{"homeDirectoryInput",QJsonObject{{"outputDirectory",root}}}};
}
void mainProof(const QString&root){
    auto j=job(root);
    require(HomePrivateStage::allocate(j),"actual native private dir");
    const auto p=j.value("stageFile").toString(),dir=QFileInfo(p).absolutePath(),out=QDir(root).filePath("ordinary output.mp4");
    require(HomePrivateStage::stageNamespace(j,p)&&QFileInfo(dir).isHidden()&&!QFileInfo::exists(p),"actual hidden owned namespace");
#ifdef Q_OS_WIN
    const auto d=QDir::toNativeSeparators(dir);
    const auto attr=GetFileAttributesW(reinterpret_cast<LPCWSTR>(d.utf16()));
    require(attr!=INVALID_FILE_ATTRIBUTES&&(attr&FILE_ATTRIBUTE_HIDDEN)&&(attr&FILE_ATTRIBUTE_DIRECTORY)&&!(attr&FILE_ATTRIBUTE_REPARSE_POINT),"actual Windows hidden directory attribute");
#endif
    {
        const auto lease=HomePrivateStage::rendererLease(j);
        require(bool(lease),"actual pre-render directory lease");
        // The directory lease must not obstruct the encoder's own actual
        // child create/rename/unlink. This is independent of final no-clobber.
        const auto inner=QDir(dir).filePath(".ant-encoder-child.mp4"),movedInner=QDir(dir).filePath("encoder-child-moved.mp4");
        write(inner,"temporary actual encoder child");
        require(QFile::rename(inner,movedInner)&&read(movedInner)=="temporary actual encoder child"&&QFile::remove(movedInner),
            "native held directory allows owned child create rename delete");
#ifdef Q_OS_WIN
        require(!QDir().rename(dir,dir+"-unexpected"),"native held directory prevents replacement while encoder owns it");
#endif
    }
    const auto a=j.value(HomePrivateStage::key()).toObject();auto forged=j;auto f=a;f["jobId"]="unrelated";forged[HomePrivateStage::key()]=f;
    require(!HomePrivateStage::stageNamespace(forged,p),"foreign job rejected");
    write(p,"stage media bytes");
    const auto stamp=ProposalSourceProof::nativeFileStamp(p);
    require(!stamp.isEmpty()&&QDir(root).entryList({"*.mp4"},QDir::Files|QDir::Hidden).isEmpty(),"neither visible nor hidden top-level stage");
    j["outputPath"]=out;
    write(out,"foreign existing final");
#ifdef Q_OS_WIN
    const auto foreign=QDir::toNativeSeparators(out);
    require(SetFileAttributesW(reinterpret_cast<LPCWSTR>(foreign.utf16()),FILE_ATTRIBUTE_HIDDEN)&&QFileInfo(out).isHidden(),
        "actual foreign hidden final conflict");
    require(HomePrivateStage::destinationNamespace(j,out)&&!HomePrivateStage::finalNamespace(j,out),
        "authorized spelling remains eligible for non-overwriting alternate even if foreign hidden");
#endif
    // The helper intentionally delegates existing regular-file collision
    // rejection to the actual native no-replace primitive.
    require(HomePrivateStage::publishNoClobber(j,p,out,stamp)==Move::NotMoved&&read(out)=="foreign existing final"&&read(p)=="stage media bytes","actual native no overwrite");
    const auto extra=freeExportPath(root,QStringLiteral("ordinary output"));
    require(extra!=out&&HomePrivateStage::destinationNamespace(j,extra)&&!QFileInfo(extra).fileName().startsWith('.'),
        "actual automatic collision alternative is visible spelling");
    j["outputPath"]=extra;
    // Real stale stamp, while exact old bytes stay retained below.
    require(HomePrivateStage::publishNoClobber(j,p,extra,stamp+"-stale")==Move::NotMoved&&!QFileInfo::exists(extra)&&read(p)=="stage media bytes","stale native proof cannot publish");
    // Native rename succeeds only for same directory identities. Reconstruct
    // the durable record exactly as cold open does; do not regenerate it.
    const auto cold=QJsonDocument::fromJson(QJsonDocument(j).toJson(QJsonDocument::Compact)).object();
    require(HomePrivateStage::stageNamespace(cold,p)&&HomePrivateStage::sealIdentity(cold)==HomePrivateStage::sealIdentity(j),"cold exact identity");
    require(HomePrivateStage::publishNoClobber(cold,p,extra,stamp)==Move::MovedVerifiedIdentity&&!QFileInfo::exists(p)&&read(extra)=="stage media bytes"&&HomePrivateStage::finalNamespace(j,extra),"actual native move visible final");
    require(QDir(root).entryList({"*.mp4"},QDir::Files|QDir::Hidden).size()==2&&!QFileInfo(extra).isHidden()&&
        read(out)=="foreign existing final","collision retained and own final visible; no extra top-level stage");

    auto retained=job(root);retained["id"]="native-tamper-synthetic";
    require(HomePrivateStage::allocate(retained),"fresh tamper dir");
    const auto old=retained.value("stageFile").toString(),oldDir=QFileInfo(old).absolutePath(),newOut=QDir(root).filePath("must not publish.mp4");
    retained["outputPath"]=newOut;
    write(old,"original");
    const auto oldStamp=ProposalSourceProof::nativeFileStamp(old);
    QFile mutation(old);require(mutation.open(QIODevice::Append)&&mutation.write("x",1)==1&&mutation.flush(),"real stage byte mutation");mutation.close();
    require(ProposalSourceProof::nativeFileStamp(old)!=oldStamp&&HomePrivateStage::publishNoClobber(retained,old,newOut,oldStamp)==Move::NotMoved&&
        !QFileInfo::exists(newOut)&&read(old)=="originalx"&&QFileInfo(oldDir).isHidden(),"retained real damaged stage remains private");
    const auto parked=oldDir+"-parked";
    require(QDir().rename(oldDir,parked),"actual directory identity replacement fixture");
    require(QDir().mkdir(oldDir),"actual different directory same spelling");
#ifdef Q_OS_WIN
    const auto n=QDir::toNativeSeparators(oldDir);require(SetFileAttributesW(reinterpret_cast<LPCWSTR>(n.utf16()),FILE_ATTRIBUTE_HIDDEN),"actual foreign hidden directory");
#endif
    write(old,"foreign");
    require(!HomePrivateStage::stageNamespace(retained,old)&&HomePrivateStage::publishNoClobber(retained,old,newOut,ProposalSourceProof::nativeFileStamp(old))==Move::NotMoved&&
        read(old)=="foreign"&&read(QDir(parked).filePath("render.mp4"))=="originalx"&&!QFileInfo::exists(newOut),"actual replaced directory rejected without deleting either");
#ifndef Q_OS_WIN
    // Explicit synthetic symlink to another directory: no traversal in
    // the actual host path validator, no rename/publish and no byte change.
    auto aliased=job(root);aliased["id"]="symlink-synthetic";
    require(HomePrivateStage::allocate(aliased),"fresh symlink dir");
    const auto aliasStage=aliased.value("stageFile").toString(),aliasDir=QFileInfo(aliasStage).absolutePath(),aliasPark=aliasDir+"-parked";
    require(QDir().rename(aliasDir,aliasPark)&&QFile::link(oldDir,aliasDir),"actual directory symlink fixture");
    aliased["outputPath"]=newOut;
    require(!HomePrivateStage::stageNamespace(aliased,aliasStage)&&HomePrivateStage::publishNoClobber(aliased,aliasStage,newOut,ProposalSourceProof::nativeFileStamp(old))==Move::NotMoved&&
        read(old)=="foreign"&&!QFileInfo::exists(newOut),"actual directory symlink rejected");
#endif
    // Direct held native stamp must distinguish separately opened real
    // objects even when the paths/bytes otherwise look compatible.
    auto replaced=job(root);replaced["id"]="held-file-synthetic";require(HomePrivateStage::allocate(replaced),"actual held replacement dir");
    const auto replacementPath=replaced.value("stageFile").toString(),archived=QFileInfo(replacementPath).absolutePath()+"/original-archived.mp4";
    replaced["outputPath"]=newOut;write(replacementPath,"same bytes");
    const auto expectedOld=ProposalSourceProof::nativeFileStamp(replacementPath);
    require(!expectedOld.isEmpty(),"original held native stamp");
    require(QFile::rename(replacementPath,archived),"actual own-file replacement fixture");
    write(replacementPath,"same bytes");
#ifdef Q_OS_WIN
    const auto rep=QDir::toNativeSeparators(replacementPath);
    HomePrivateStage::NativeHandle wrong(CreateFileW(reinterpret_cast<LPCWSTR>(rep.utf16()),DELETE|FILE_READ_ATTRIBUTES,
        FILE_SHARE_READ,nullptr,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,nullptr));
#else
    HomePrivateStage::NativeHandle wrong(::open(QFile::encodeName(replacementPath).constData(),O_RDONLY|O_NOFOLLOW|O_NONBLOCK|O_CLOEXEC));
#endif
    const auto current=ProposalSourceProof::nativeFileStamp(replacementPath);
    require(!current.isEmpty()&&current!=expectedOld&&HomePrivateStage::heldStampMatches(wrong.value,current)&&
        !HomePrivateStage::heldStampMatches(wrong.value,expectedOld)&&
        HomePrivateStage::publishNoClobber(replaced,replacementPath,newOut,expectedOld)==Move::NotMoved&&
        read(archived)=="same bytes"&&!QFileInfo::exists(newOut),"replacement actual held object cannot reuse original stamp");

    require(!HomePrivateStage::visibleAutomaticStem(QStringLiteral(".generated")).startsWith('.')&&
        HomePrivateStage::visibleAutomaticStem(QStringLiteral("normal"))==QStringLiteral("normal"),"only new automatic dot-name policy");
    // A new explicitly chosen leading-dot destination retains its spelling;
    // no automatic normalization is applied to an existing or explicit name.
    auto explicitDot=job(root);explicitDot["id"]="explicit-dot-synthetic";
    const auto explicitOut=QDir(root).filePath(".explicit requested.mp4");
    explicitDot["outputPath"]=explicitOut;
    require(HomePrivateStage::allocate(explicitDot,false)&&!HomePrivateStage::visibilityRequired(explicitDot),"explicit dot naming policy");
    const auto explicitStage=explicitDot.value("stageFile").toString();
    write(explicitStage,"explicit choice");
    require(HomePrivateStage::publishNoClobber(explicitDot,explicitStage,explicitOut,ProposalSourceProof::nativeFileStamp(explicitStage))==
        Move::MovedVerifiedIdentity&&HomePrivateStage::finalNamespace(explicitDot,explicitOut)&&read(explicitOut)=="explicit choice",
        "explicit leading dot new output exact spelling retained");
    // Old sealed direct-root stage remains recognizable. This does not
    // pretend historical Windows leaves were hidden by a dot prefix.
    auto legacy=job(root);legacy["id"]="legacy-synthetic";
    const auto legacyPath=QDir(root).filePath(".ant-legacy-synthetic.mp4"),legacyOut=QDir(root).filePath(".legacy final.mp4");
    legacy["stageFile"]=legacyPath;legacy["outputPath"]=legacyOut;write(legacyPath,"legacy retained old bytes");
    require(HomePrivateStage::stageNamespace(legacy,legacyPath)&&HomePrivateStage::publishNoClobber(legacy,legacyPath,legacyOut,
        ProposalSourceProof::nativeFileStamp(legacyPath))==Move::MovedVerifiedIdentity&&HomePrivateStage::finalNamespace(legacy,legacyOut)&&read(legacyOut)=="legacy retained old bytes"&&!QFileInfo::exists(legacyPath),"old direct-root sealed path still publishes exact bytes");
    qInfo()<<"HOME_PRIVATE_STAGE_NATIVE_ACTUAL: hidden namespace, no overwrite, stale proof, cold, retained damage, replaced directory, old direct-root compatibility";
}

#ifdef Q_OS_WIN
// Additional independent owned scratch cases, all original predicates above
// remain unchanged. The separate Win32 experiment already covered the actual
// no-clobber syscall with a destination inserted after directory pinning;
// this tests the integrated production chain and actual retained media bytes.
void winPublicationControls(const QString&scratch){
    using HomePrivateStage::NativeHandle;
    const auto makeRoot=[&](const QString&name){
        const auto outer=QDir(scratch).filePath(name),root=QDir(outer).filePath("output");
        require(QDir().mkdir(outer)&&QDir().mkdir(root),"owned nested publication fixture");
        require(QFileInfo(root).canonicalFilePath()==root,"canonical owned output parent");
        return root;
    };
    const auto configure=[&](const QString&root,const QString&owner){
        auto j=job(root);j["id"]=owner;j["outputPath"]=QDir(root).filePath("actual output.mp4");
        require(HomePrivateStage::allocate(j),"fresh hidden native stage");write(j.value("stageFile").toString(),"exact synthetic stage");
        return j;
    };
    {
        const auto root=makeRoot("ancestor-held");auto j=configure(root,"ancestor-held-synthetic");
        const auto p=j.value("stageFile").toString(),dest=j.value("outputPath").toString(),dir=QFileInfo(p).absolutePath();
        const auto stamp=ProposalSourceProof::nativeFileStamp(p);
        bool published=false;
        {
            NativeHandle r(HomePrivateStage::openDirectory(root)),d(HomePrivateStage::openDirectory(dir));
            qulonglong rv=0,dv=0;const auto ri=HomePrivateStage::directoryIdentity(r.value,false,&rv),
                di=HomePrivateStage::directoryIdentity(d.value,true,&dv);
            HomePrivateStage::WinPublicationChain chain;
            require(!ri.isEmpty()&&!di.isEmpty()&&chain.prepare(root,dir,r.value,d.value,ri,di,rv,dv)&&chain.current(),
                "actual integrated ancestor chain admitted");
            const auto ancestor=QFileInfo(root).absolutePath(),moved=ancestor+"-parked";
            const auto na=HomePrivateStage::native(ancestor),nm=HomePrivateStage::native(moved);
            const bool movedAncestor=MoveFileExW(reinterpret_cast<LPCWSTR>(na.utf16()),
                reinterpret_cast<LPCWSTR>(nm.utf16()),0)!=FALSE;
            const DWORD error=movedAncestor?0:GetLastError();
            require(!movedAncestor&&(error==ERROR_SHARING_VIOLATION||error==ERROR_ACCESS_DENIED)&&
                !QFileInfo::exists(moved)&&chain.current(),"actual held ancestor rename refused");
            // A real conflicting output inserted after the independently held
            // chain is established must retain both byte identities.
            write(dest,"synthetic foreign destination");
            require(HomePrivateStage::publishNoClobber(j,p,dest,stamp)==Move::NotMoved&&
                read(dest)=="synthetic foreign destination"&&read(p)=="exact synthetic stage"&&chain.current(),
                "actual collision retains both files under native ancestor lease");
            const auto alternative=QDir(root).filePath("visible next output.mp4");j["outputPath"]=alternative;
            published=HomePrivateStage::publishNoClobber(j,p,alternative,stamp)==Move::MovedVerifiedIdentity&&
                !QFileInfo::exists(p)&&read(alternative)=="exact synthetic stage"&&
                HomePrivateStage::finalNamespace(j,alternative)&&read(dest)=="synthetic foreign destination";
        }
        require(published,"actual integrated publication with held ancestors");
        // With all independently held handles released, the exact same
        // owned ancestor must actually move and restore; otherwise earlier
        // refusal may be ACL/environment rather than a pinned chain.
        const auto ancestor=QFileInfo(root).absolutePath(),moved=ancestor+"-parked";
        const auto na=HomePrivateStage::native(ancestor),nm=HomePrivateStage::native(moved);
        require(MoveFileExW(reinterpret_cast<LPCWSTR>(na.utf16()),reinterpret_cast<LPCWSTR>(nm.utf16()),0)&&
            !QFileInfo::exists(ancestor)&&QFileInfo::exists(moved),"actual released ancestor can move");
        require(MoveFileExW(reinterpret_cast<LPCWSTR>(nm.utf16()),reinterpret_cast<LPCWSTR>(na.utf16()),0)&&
            !QFileInfo::exists(moved)&&QFileInfo::exists(ancestor),"actual released ancestor restored");
        require(read(QDir(root).filePath("visible next output.mp4"))=="exact synthetic stage"&&
            read(dest)=="synthetic foreign destination","actual ancestor move and restore preserve both exact final bytes");
    }
    {
        const auto root=makeRoot("replaced-output-parent");auto j=configure(root,"replaced-root-synthetic");
        const auto p=j.value("stageFile").toString(),dest=j.value("outputPath").toString(),stamp=ProposalSourceProof::nativeFileStamp(p);
        const auto parked=root+"-old",leaf=QFileInfo(QFileInfo(p).absolutePath()).fileName();
        require(QDir().rename(root,parked)&&QDir().mkdir(root)&&QDir().mkdir(QDir(root).filePath(leaf)),
            "actual same-spelling parent replacement");
        const auto dir=HomePrivateStage::native(QDir(root).filePath(leaf));
        require(SetFileAttributesW(reinterpret_cast<LPCWSTR>(dir.utf16()),FILE_ATTRIBUTE_HIDDEN),"owned replacement hidden folder");
        write(p,"replacement synthetic");
        require(!HomePrivateStage::stageNamespace(j,p)&&HomePrivateStage::publishNoClobber(j,p,dest,stamp)==Move::NotMoved&&
            !QFileInfo::exists(dest)&&read(p)=="replacement synthetic"&&
            read(QDir(QDir(parked).filePath(leaf)).filePath("render.mp4"))=="exact synthetic stage",
            "actual replaced output root rejected and both source bytes retained");
    }
    {
        const auto root=makeRoot("stale-source-bytes");auto j=configure(root,"stale-source-synthetic");
        const auto p=j.value("stageFile").toString(),dest=j.value("outputPath").toString(),stamp=ProposalSourceProof::nativeFileStamp(p);
        const auto np=HomePrivateStage::native(p);FILE_BASIC_INFO old{};
        {
            NativeHandle f(CreateFileW(reinterpret_cast<LPCWSTR>(np.utf16()),FILE_READ_ATTRIBUTES,
                FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,nullptr));
            require(f.value!=INVALID_HANDLE_VALUE&&GetFileInformationByHandleEx(f.value,FileBasicInfo,&old,sizeof(old)),
                "actual original native clock");
        }
        Sleep(15); // independent true same-size modification, restore mtime only
        { QFile f(p);require(f.open(QIODevice::ReadWrite)&&f.write("X",1)==1&&f.flush(),"actual own-stage byte modification"); }
        {
            NativeHandle f(CreateFileW(reinterpret_cast<LPCWSTR>(np.utf16()),FILE_WRITE_ATTRIBUTES,FILE_SHARE_READ,
                nullptr,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,nullptr));
            FILETIME writeTime{old.LastWriteTime.LowPart,DWORD(old.LastWriteTime.HighPart)};
            require(f.value!=INVALID_HANDLE_VALUE&&SetFileTime(f.value,nullptr,nullptr,&writeTime),"actual restore old mtime only");
        }
        FILE_BASIC_INFO now{};
        {
            NativeHandle f(CreateFileW(reinterpret_cast<LPCWSTR>(np.utf16()),FILE_READ_ATTRIBUTES,
                FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,nullptr));
            require(f.value!=INVALID_HANDLE_VALUE&&GetFileInformationByHandleEx(f.value,FileBasicInfo,&now,sizeof(now)),
                "actual changed source native clock");
        }
        require(now.LastWriteTime.QuadPart==old.LastWriteTime.QuadPart&&now.ChangeTime.QuadPart!=old.ChangeTime.QuadPart&&
            read(p)=="Xxact synthetic stage"&&ProposalSourceProof::nativeFileStamp(p)!=stamp&&
            HomePrivateStage::publishNoClobber(j,p,dest,stamp)==Move::NotMoved&&
            !QFileInfo::exists(dest)&&read(p)=="Xxact synthetic stage","same-size/mtime-restored actual stale bytes denied");
    }
    {
        const auto root=makeRoot("multiply-linked-stage");auto j=configure(root,"multiply-linked-synthetic");
        const auto p=j.value("stageFile").toString(),dest=j.value("outputPath").toString(),
            peer=QDir(QFileInfo(p).absolutePath()).filePath("peer linked stage.mp4");
        const auto np=HomePrivateStage::native(p),nl=HomePrivateStage::native(peer);
        require(CreateHardLinkW(reinterpret_cast<LPCWSTR>(nl.utf16()),reinterpret_cast<LPCWSTR>(np.utf16()),nullptr),
            "actual owned synthetic multiple-link file");
        {
            const auto linkedHandle=[](const QString&n){
                return CreateFileW(reinterpret_cast<LPCWSTR>(n.utf16()),FILE_READ_ATTRIBUTES,
                    FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
            };
            NativeHandle a(linkedHandle(np)),b(linkedHandle(nl));FILE_ID_INFO ia{},ib{};
            FILE_STANDARD_INFO sa{},sb{};
            require(a.value!=INVALID_HANDLE_VALUE&&b.value!=INVALID_HANDLE_VALUE&&
                GetFileInformationByHandleEx(a.value,FileIdInfo,&ia,sizeof(ia))&&
                GetFileInformationByHandleEx(b.value,FileIdInfo,&ib,sizeof(ib))&&
                GetFileInformationByHandleEx(a.value,FileStandardInfo,&sa,sizeof(sa))&&
                GetFileInformationByHandleEx(b.value,FileStandardInfo,&sb,sizeof(sb))&&
                HomePrivateStage::sameWinFileId(ia,ib)&&sa.NumberOfLinks==2&&sb.NumberOfLinks==2&&
                !sa.Directory&&!sb.Directory&&!sa.DeletePending&&!sb.DeletePending&&
                read(p)=="exact synthetic stage"&&read(peer)=="exact synthetic stage",
                "actual two owned aliases same volume/file ID and nlinks before deny");
        }
        const auto stamp=ProposalSourceProof::nativeFileStamp(p); // after creation, not stale by construction
        require(!stamp.isEmpty()&&HomePrivateStage::stageNamespace(j,p)&&
            HomePrivateStage::publishNoClobber(j,p,dest,stamp)==Move::NotMoved&&!QFileInfo::exists(dest)&&
            read(p)=="exact synthetic stage"&&read(peer)=="exact synthetic stage","current multi-link stage denied and both aliases retained");
    }
    qInfo()<<"HOME_WIN_GUID_ADDITIONAL_ACTUAL: pinned ancestor, real collision, root replacement, restored mtime drift, multiple-link stage";
}
#endif

}
int main(int argc,char**argv){
    QCoreApplication app(argc,argv);
    try{
        QTemporaryDir t;require(t.isValid(),"fresh private stage scratch");
        mainProof(QFileInfo(t.path()).canonicalFilePath());
#ifdef Q_OS_WIN
        winPublicationControls(QFileInfo(t.path()).canonicalFilePath());
#endif
        return 0;
    }catch(const std::exception&e){qCritical().noquote()<<e.what();return 1;}
}
