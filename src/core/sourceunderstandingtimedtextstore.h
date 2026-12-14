#pragma once
#include "sourceunderstandingtimedtext.h"
#include "sourceunderstandingcatalog.h"
#include "media/sourceaudiocache.h"
#include <QTemporaryDir>
#include <memory>
#include <algorithm>

// Host-private namespace, no timeline writes, no provider payloads.
// Grant must be written by the explicit native owner action, never a model.
// Store access stays on its owning thread; source preparation is independently worker-safe.
namespace AuthoredTimedTextStore {
using namespace AuthoredTimedText;
inline const QString grantSpace="authoredTimedText/v2/nativeGrants";
inline const QString receiptSpace="authoredTimedText/v1/receipts", indexSpace="authoredTimedText/v1/current";
using SourceUnderstanding::hash;
struct Permit {
    QString project,asset,owner,rowHash;
    qint64 revision=-1;
    quint64 generation=0;
    // Trusted host binds active owner/lease/generation, cancellation and operation.
    std::function<Currentness()> current;
};
inline QJsonObject grant(const Permit&p,const std::optional<Request>&req={}) {
    QJsonObject g{{"schema",Receipt::schema()},{"project",p.project},{"asset",p.asset},{"owner",p.owner},
        {"rowHash",p.rowHash},{"revision",p.revision},{"generation",QString::number(p.generation)},
        {"mode",req?"query":"recognize"}};
    if(req) {
        g["allowed"]=QJsonObject{{"startMs",req->allowed.start},{"endMs",req->allowed.end}};
        g["requested"]=QJsonObject{{"startMs",req->requested.start},{"endMs",req->requested.end}};
        g["lexical"]=req->lexical;
    }
    return g;
}
namespace Detail {
inline Status live(const Permit&p) {
    if(!p.current)return Status::InvalidScope;
    const auto s=p.current();
    return s==Currentness::Current?Status::Ok:s==Currentness::Cancelled?Status::Cancelled:Status::Stale;
}
inline QJsonObject importedRow(Store&db,const Permit&p,const std::optional<Request>&req) {
    if(live(p)!=Status::Ok||!SourceUnderstandingCatalog::id(p.project)||!SourceUnderstandingCatalog::id(p.asset)||
        !SourceUnderstandingCatalog::id(p.owner)||!SourceUnderstanding::fingerprint(p.rowHash))return {};
    const auto doc=SourceUnderstandingCatalog::actualDocument(db,p.project,p.revision);
    const auto owner=SourceUnderstandingCatalog::ownerRow(db,p.project,p.owner);
    if(doc.isEmpty()||owner.isEmpty()||owner["analysisOnly"]!=true||(owner["authoredTimedTextGrant"]!=grant(p,req)&&db.get(grantSpace,hash(grant(p,req)))!=grant(p,req)))return {};
    const auto row=SourceUnderstandingCatalog::assetRow(doc,p.asset);
    const auto path=row["path"].toString();
    if(row.isEmpty()||row["imported"]!=true||row["kind"]!="subtitle"||hash(row)!=p.rowHash||
       !SourceUnderstanding::fingerprint(row["contentId"].toString())||
       row["size"].toInteger()<=0||row["size"].toInteger()>maxFileBytes||
       !QFileInfo(path).isAbsolute()||!QFileInfo(path).isFile()||QFileInfo(path).isSymLink()||
       QFileInfo(path).canonicalFilePath().isEmpty()||
       QFileInfo(path).suffix().compare("srt",Qt::CaseInsensitive)!=0)return {};
    return row;
}
inline QString digest(const QByteArray&bytes) {
    return QString::fromLatin1(QCryptographicHash::hash(bytes,QCryptographicHash::Sha256).toHex());
}
struct Snapshot {
    QString original,staged,originalStamp,stagedStamp;
    qint64 size=0;
    QByteArray bytes;
    bool stamps() const {
        return !originalStamp.isEmpty()&&!stagedStamp.isEmpty()&&
            SourceAudioCache::strongFileStamp(original)==originalStamp&&
            SourceAudioCache::strongFileStamp(staged)==stagedStamp;
    }
};
// Full exact digest, bounded read, strong native identity checks around each read.
inline QByteArray readExact(const QString&path,const QString&stamp,qint64 size) {
    if(stamp.isEmpty()||size<=0||size>maxFileBytes||SourceAudioCache::strongFileStamp(path)!=stamp)return {};
    QFile f(path);
    if(!f.open(QIODevice::ReadOnly)||f.size()!=size)return {};
    const auto data=f.read(size+1);
    if(data.size()!=size||!f.atEnd()||f.error()!=QFileDevice::NoError||
       SourceAudioCache::strongFileStamp(path)!=stamp)return {};
    return data;
}
inline bool exact(const Snapshot&s,const QString&sha) {
    return s.stamps()&&digest(readExact(s.original,s.originalStamp,s.size))==sha&&
        digest(readExact(s.staged,s.stagedStamp,s.size))==sha&&digest(s.bytes)==sha&&s.stamps();
}
inline Status stage(const QJsonObject&row,QTemporaryDir&scratch,Snapshot&s) {
    s.original=row["path"].toString();s.size=row["size"].toInteger();
    s.originalStamp=SourceAudioCache::strongFileStamp(s.original);
    s.bytes=readExact(s.original,s.originalStamp,s.size);
    if(s.bytes.size()!=s.size||digest(s.bytes)!=row["contentId"].toString())return Status::DigestMismatch;
    if(!scratch.isValid())return Status::Stale;
    s.staged=scratch.filePath("authored.srt");
    QFile f(s.staged);
    if(!f.open(QIODevice::WriteOnly|QIODevice::NewOnly)||!f.setPermissions(QFileDevice::ReadOwner|QFileDevice::WriteOwner)||
       f.write(s.bytes)!=s.size||!f.flush()||f.error()!=QFileDevice::NoError)return Status::Stale;
    f.close();
    if(!QFile::setPermissions(s.staged,QFileDevice::ReadOwner))return Status::Stale;
    s.stagedStamp=SourceAudioCache::strongFileStamp(s.staged);
    if(s.stagedStamp==s.originalStamp||!exact(s,row["contentId"].toString()))return Status::DigestMismatch;
    return Status::Ok;
}
inline Currentness fresh(const Permit&p,const Snapshot&s) {
    const auto status=live(p);
    if(status==Status::Cancelled)return Currentness::Cancelled;
    return status==Status::Ok&&s.stamps()?Currentness::Current:Currentness::Stale;
}
inline Binding binding(const Permit&p,const QJsonObject&row) {
    return {p.project,p.asset,p.rowHash,p.generation,QByteArray::fromHex(row["contentId"].toString().toLatin1())};
}
inline QJsonObject evidence(const Receipt&r,const Binding&b,const Permit&p,const Snapshot&s) {
    // Internal full-context query only within an explicit whole-file recognize grant,
    // or local re-verification of an existing private receipt. Never returned to caller.
    const Request all{{0,maxClockMs},{0,maxClockMs},{}};
    const auto q=AuthoredTimedText::query(r,b,all,[&](const Binding&,const Request&){
        return fresh(p,s)==Currentness::Current?Status::Ok:Status::Stale;
    });
    if(q.status!=Status::Ok||q.cues.size()!=r.cueCount())return {};
    QJsonArray cues;
    for(const auto&c:q.cues)cues.append(QJsonObject{{"ordinal",qint64(c.ordinal)},{"authoredIndex",qint64(c.authoredIndex)},
        {"startMs",c.interval.start},{"endMs",c.interval.end},{"literal",c.literal},
        {"byteBegin",qint64(c.byteBegin)},{"byteEnd",qint64(c.byteEnd)}});
    return {{"schema",Receipt::schema()},{"project",b.projectId},{"asset",b.assetId},{"rowHash",b.rowId},
        {"sourceSha256",QString::fromLatin1(b.expectedSha256.toHex())},{"maxCueEndMs",r.maxCueEndMs()},
        {"overlapPresent",q.overlapPresent},{"cues",cues}};
}
inline QString key(const Permit&p) {
    return hash(QJsonObject{{"project",p.project},{"asset",p.asset},{"rowHash",p.rowHash}});
}
inline Status recheck(Store&db,const Permit&p,const std::optional<Request>&req,const QJsonObject&row,const Snapshot&s) {
    if(auto st=live(p);st!=Status::Ok)return st;
    if(importedRow(db,p,req)!=row||!exact(s,row["contentId"].toString()))return Status::Stale;
    if(auto st=live(p);st!=Status::Ok)return st;
    return importedRow(db,p,req)==row&&s.stamps()?Status::Ok:Status::Stale;
}
}
// Only a native caller with a caller-held transaction may use this seam.
// If PublicationAborted escapes after any write, let Store::transaction roll
// back; catching it inside that transaction would violate receipt atomicity.
// Any enclosing queue must revalidate its exact owner lease in finalize and
// either update its private item to this receipt or throw to roll back all rows.
struct PublicationAborted {Status status;};
struct CommitResult {Status status=Status::InvalidScope;QString receiptId;};
using Finalize=std::function<Status(const QString&receiptId)>;
// Prepared evidence holds the immutable staged copy until the actual native
// owner-thread transaction. It cannot be constructed by a provider. The
// caller freezes the authorized actual row on the owning thread, then passes
// only this row and an independently cancellable thread-safe permit to the
// worker. No SQLite writes/locks or UI access occur during staging/parsing.
struct Preparation;
class PreparedRecognition {
    QJsonObject row_,record_,grant_;
    QString idx_,receiptId_;
    std::shared_ptr<QTemporaryDir> scratch_;
    Detail::Snapshot snapshot_;
    PreparedRecognition(QJsonObject row,QJsonObject record,QJsonObject savedGrant,QString idx,
                        std::shared_ptr<QTemporaryDir> scratch,Detail::Snapshot snapshot):
        row_(std::move(row)),record_(std::move(record)),grant_(std::move(savedGrant)),idx_(std::move(idx)),
        receiptId_(hash(record_)),scratch_(std::move(scratch)),snapshot_(std::move(snapshot)){}
    friend struct Preparation;
    friend Preparation prepareFrozenRecognition(const QJsonObject&,const Permit&);
    friend CommitResult commitPreparedInsideTransaction(Store&,const Permit&,const PreparedRecognition&,const Finalize&);
public:
    qint64 clockEnd()const{return record_.value("evidence").toObject().value("maxCueEndMs").toInteger();}
    qint64 cueCount()const{return record_.value("evidence").toObject().value("cues").toArray().size();}
    qint64 unionMs()const{
        QList<QPair<qint64,qint64>> intervals;
        for(auto v:record_.value("evidence").toObject().value("cues").toArray()){
            const auto cue=v.toObject();intervals.append({cue.value("startMs").toInteger(),cue.value("endMs").toInteger()});
        }
        std::sort(intervals.begin(),intervals.end());
        qint64 total=0,end=0;
        for(const auto &interval:intervals){total+=qMax<qint64>(0,interval.second-qMax(end,interval.first));end=qMax(end,interval.second);}
        return total;
    }
    PreparedRecognition(const PreparedRecognition&)=default;
    PreparedRecognition(PreparedRecognition&&)=default;
};
struct Preparation { Status status=Status::InvalidScope; std::optional<PreparedRecognition> prepared; };
inline QJsonObject authorizedRecognitionRow(Store&db,const Permit&p) {
    return Detail::importedRow(db,p,{});
}
inline Preparation prepareFrozenRecognition(const QJsonObject&row,const Permit&p) {
    using namespace AuthoredTimedTextStore::Detail;
    if(auto st=live(p);st!=Status::Ok)return {st,{}};
    const auto path=row.value("path").toString(),digest=row.value("contentId").toString();
    if(row.isEmpty()||row.value("id")!=p.asset||hash(row)!=p.rowHash||row.value("imported")!=true||
       row.value("kind")!="subtitle"||!SourceUnderstanding::fingerprint(digest)||
       row.value("size").toInteger()<=0||row.value("size").toInteger()>maxFileBytes||
       !QFileInfo(path).isAbsolute()||!QFileInfo(path).isFile()||QFileInfo(path).isSymLink()||
       QFileInfo(path).canonicalFilePath().isEmpty()||QFileInfo(path).suffix().compare("srt",Qt::CaseInsensitive)!=0)
        return {Status::InvalidScope,{}};
    auto scratch=std::make_shared<QTemporaryDir>();Snapshot snapshot;
    if(auto st=stage(row,*scratch,snapshot);st!=Status::Ok)return {st,{}};
    const auto b=binding(p,row);
    const auto parsed=parse(snapshot.bytes,b,[&](const Binding&x){return x==b?fresh(p,snapshot):Currentness::Stale;});
    if(!parsed.receipt)return {parsed.status,{}};
    const auto ev=evidence(*parsed.receipt,b,p,snapshot);
    if(ev.isEmpty())return {live(p)==Status::Cancelled?Status::Cancelled:Status::Stale,{}};
    if(auto st=live(p);st!=Status::Ok)return {st,{}};
    if(!exact(snapshot,digest))return {Status::DigestMismatch,{}};
    const QJsonObject record{{"evidence",ev},{"recognitionGrant",grant(p)}};
    return {Status::Ok,PreparedRecognition(row,record,grant(p),key(p),std::move(scratch),std::move(snapshot))};
}
inline CommitResult commitPreparedInsideTransaction(Store&db,const Permit&p,const PreparedRecognition&prepared,
                                                   const Finalize&finalize={}) {
    using namespace AuthoredTimedTextStore::Detail;
    if(!db.writeTransactionActive()||grant(p)!=prepared.grant_||key(p)!=prepared.idx_||!SourceUnderstanding::fingerprint(prepared.receiptId_)||
       hash(prepared.record_)!=prepared.receiptId_||!prepared.scratch_||!prepared.scratch_->isValid())
        return {Status::InvalidScope,{}};
    if(auto st=recheck(db,p,{},prepared.row_,prepared.snapshot_);st!=Status::Ok)return {st,{}};
    db.put(receiptSpace,prepared.receiptId_,prepared.record_);
    db.put(indexSpace,prepared.idx_,QJsonObject{{"schema",Receipt::schema()},{"receiptId",prepared.receiptId_}});
    if(finalize)if(auto st=finalize(prepared.receiptId_);st!=Status::Ok)throw PublicationAborted{st};
    if(auto st=recheck(db,p,{},prepared.row_,prepared.snapshot_);st!=Status::Ok)throw PublicationAborted{st};
    return {Status::Ok,prepared.receiptId_};
}
inline Status recognize(Store&db,const Permit&p) {
    const auto row=authorizedRecognitionRow(db,p);
    if(row.isEmpty())return Detail::live(p)==Status::Cancelled?Status::Cancelled:Status::InvalidScope;
    const auto pre=prepareFrozenRecognition(row,p);
    if(!pre.prepared)return pre.status;
    CommitResult result;
    try {
        db.transaction([&]{result=commitPreparedInsideTransaction(db,p,*pre.prepared);});
    } catch(const PublicationAborted&r){return r.status;}
    return result.status;
}
inline QueryResult query(Store&db,const Permit&p,const Request&req) {
    using namespace AuthoredTimedTextStore::Detail;
    const auto row=importedRow(db,p,req);
    if(row.isEmpty())return {live(p)==Status::Cancelled?Status::Cancelled:Status::InvalidScope,{},false};
    if(!AuthoredTimedText::Detail::validInterval(req.allowed)||!AuthoredTimedText::Detail::validInterval(req.requested)||
       !AuthoredTimedText::Detail::contains(req.allowed,req.requested)||
       req.lexical.size()>maxLexicalUnits||req.lexical.contains(QChar(0)))return {};
    const auto idx=db.get(indexSpace,key(p));
    const auto receiptId=idx["receiptId"].toString();
    if(idx.size()!=2||idx["schema"]!=Receipt::schema()||!SourceUnderstanding::fingerprint(receiptId))return {};
    const auto stored=db.get(receiptSpace,receiptId),oldGrant=stored["recognitionGrant"].toObject();
    const auto oldOwner=oldGrant["owner"].toString();
    // Cold reuse needs a separate native user turn; past recognition is not a query grant.
    if(stored.size()!=2||hash(stored)!=receiptId||oldOwner==p.owner||
       oldGrant["schema"]!=Receipt::schema()||oldGrant["mode"]!="recognize"||oldGrant["project"]!=p.project||
       oldGrant["asset"]!=p.asset||oldGrant["rowHash"]!=p.rowHash)return {};
    const auto oldRow=SourceUnderstandingCatalog::ownerRow(db,p.project,oldOwner);
    const auto oldGrantKey=hash(oldGrant);
    const auto oldPrivateGrant=db.get(grantSpace,oldGrantKey);
    if(oldRow.isEmpty()||oldRow["analysisOnly"]!=true||
       (oldRow["authoredTimedTextGrant"]!=oldGrant&&oldPrivateGrant!=oldGrant))return {};
    QTemporaryDir scratch;Snapshot s;
    if(auto st=stage(row,scratch,s);st!=Status::Ok)return {st,{},false};
    const auto b=binding(p,row);
    const auto parsed=parse(s.bytes,b,[&](const Binding&x){return x==b?fresh(p,s):Currentness::Stale;});
    if(!parsed.receipt)return {parsed.status,{},false};
    const auto ev=evidence(*parsed.receipt,b,p,s);
    if(ev.isEmpty()||ev!=stored["evidence"].toObject())return {Status::Stale,{},false};
    auto out=AuthoredTimedText::query(*parsed.receipt,b,req,[&](const Binding&x,const Request&locked){
        if(!(x==b)||grant(p,locked)!=grant(p,req))return Status::InvalidScope;
        return recheck(db,p,req,row,s);
    });
    // A different publication must not silently substitute a pointer during query.
    if(db.get(indexSpace,key(p))!=idx||db.get(receiptSpace,receiptId)!=stored||
       SourceUnderstandingCatalog::ownerRow(db,p.project,oldOwner)!=oldRow||
       db.get(grantSpace,oldGrantKey)!=oldPrivateGrant)return {Status::Stale,{},false};
    if(auto st=recheck(db,p,req,row,s);st!=Status::Ok)return {st,{},false};
    return out;
}
}
