#pragma once
#include "wholemultiroleprep.h"
#include "core/sourceunderstandingmultirole.h"
#include "typedproposalproof.h"
#include "common.h"
#include "core/diagnostics.h"
#include <QDateTime>
#include <QFile>
#include <QMutex>
#include <QScopedValueRollback>

// Actual Store-native publication seam. The Studio router must issue and
// persist both distinct grants *before* dispatch; never synthesize them from
// a model response. No new provider routing, source discovery, or command.
namespace WholeMultiroleCommit {
namespace M=SourceUnderstandingMultiRole;
namespace U=SourceUnderstanding;
namespace C=SourceUnderstandingCatalog;
namespace PP=ProposalSourceProof;
namespace W=WholeMultirolePrep;
inline const QString grantKey="sourceUnderstandingMultiRoleCommitGrant",
    receiptSpace="sourceUnderstandingMultiRole/v1/nativeReceipts";
inline QString appliedKey(const QString&job){return "sourceUnderstandingMultiRole/native/"+job;}
inline QSet<QString> sourceIds(const M::Authority&a){
    if(!M::validTrackProfile(a))return {};
    const bool wavOnly=M::wavOnly(a);
    if(wavOnly&&(a.videos.size()!=2||a.audio.role!="external_audio"||a.audio.startMs!=0||a.audio.inMs!=0||
       a.audio.durationMs<=0||a.audio.durationMs>M::B::maxTotalMs||a.audio.gain!=1||
       a.audio.cueScope!=M::T::Interval{}||!U::fingerprint(a.audio.queueReceipt)||!U::fingerprint(a.ordinaryBatch)))return {};
    QSet<QString> out{a.audio.asset};
    if(!wavOnly)out.insert(a.caption.asset);
    for(const auto&v:a.videos)out.insert(v.asset);
    if(out.contains(QString{})||out.size()!=a.videos.size()+(wavOnly?1:2)||out.size()>10)return {};
    return out;
}
// The independent native consent fixes the clocks and, when present, the
// exact pairing. The model receives none of this second authority.
inline QJsonObject commitGrant(const M::Authority&a,const QString&track){
    if((track!="voice"&&track!="audio")||sourceIds(a).isEmpty())return {};
    if(M::wavOnly(a))return {{"version",1},{"authorityHash",U::hash(M::identity(a))},
        {"trackProfile",M::wavOnlyProfile},{"audioAssetId",a.audio.asset},{"audioTrack",track},
        {"audioSourceStartMs",0},{"timelineStartMs",0},{"durationMs",a.audio.durationMs}};
    return {{"version",1},{"authorityHash",U::hash(M::identity(a))},
        {"audioAssetId",a.audio.asset},{"captionAssetId",a.caption.asset},{"audioTrack",track},
        {"audioSourceStartMs",0},{"captionSourceStartMs",0},{"timelineStartMs",0},{"offsetMs",0},
        {"durationMs",a.audio.durationMs}};
}
struct Result;
class HeldSources {
    // The files alone are not authority. Copies of a held bundle share one
    // process-local lease, bound immutably to the exact turn and initial head.
    // Only a durable native commit can move it to the exact resulting head.
    struct Lease {
        Lease(QJsonObject exactAuthority,QJsonObject initial)
            :authority(std::move(exactAuthority)),before(std::move(initial)){}
        const QJsonObject authority,before;
        QMutex mutex;
        QJsonObject after; // set once, after Store::transaction returns
    };
    // The ordinary host's final live callback reads back the new head while
    // still in the transaction. It may see just this verified candidate,
    // and only synchronously on this transaction's thread.
    struct PendingHead {
        const Lease* lease;
        const Store* store;
        const QJsonObject* document;
    };
    static const PendingHead*& pendingHead(){
        static thread_local const PendingHead* pending=nullptr;
        return pending;
    }
    QJsonObject rows_,descriptors_,proof_;
    QHash<QString,std::shared_ptr<PP::LiveFile>> files_;
    std::shared_ptr<PP::Monitor> monitor_;
    std::shared_ptr<Lease> lease_;
    QByteArray srt_;
    static bool sameSnapshot(const QJsonObject&doc,const QJsonObject&exact){
        // Same sole exception as ScopeEvidence::snapshotHash. Comparing
        // held Qt snapshots avoids serializing/hashing a document under CAS.
        return doc==exact||(doc["openedAt"]!=exact["openedAt"]&&
            without(doc,{"openedAt"})==without(exact,{"openedAt"}));
    }
    bool noteCommitted(const QJsonObject&before,const QJsonObject&after,const M::Authority&a)const{
        if(!lease_||M::identity(a)!=lease_->authority||!sameSnapshot(before,lease_->before)||
           after["id"]!=a.project||a.revision>=std::numeric_limits<qint64>::max()||
           after["revision"]!=a.revision+1||after["assets"]!=before["assets"])return false;
        const QMutexLocker lock(&lease_->mutex);
        if(!lease_->after.isEmpty())return false;
        lease_->after=after;
        return true;
    }
    friend inline Result commit(Store&,M::Frozen&,const QByteArray&,const QList<M::P::QualifiedSource>&,
        const HeldSources&,const QJsonObject&,const std::function<bool()>&);
public:
    HeldSources()=default;
    // Execute only in a bounded source worker, before entering Store write
    // transaction. All authorized sources (even unselected video) are held.
    static HeldSources prepare(const QJsonObject&doc,const M::Authority&a,std::shared_ptr<PP::Monitor>monitor){
        HeldSources h;h.monitor_=std::move(monitor);
        if(!h.monitor_||h.monitor_->cancelled.load()||
           !M::T::safeId(a.project)||!M::T::safeId(a.owner)||!M::T::safeId(a.job)||
           a.epoch<0||a.epoch>9007199254740991LL||a.revision<0||a.revision>=std::numeric_limits<qint64>::max()||
           doc["id"]!=a.project||doc["revision"]!=a.revision||!U::fingerprint(a.documentHash)||
           a.documentHash!=ScopeEvidence::snapshotHash(doc))return {};
        const auto ids=sourceIds(a);if(ids.isEmpty())return {};
        const auto identity=M::identity(a);if(identity.isEmpty())return {};
        const bool wavOnly=M::wavOnly(a);
        if(wavOnly&&(h.monitor_->ownerProject!=a.project||h.monitor_->ownerAdmissionHash!=U::hash(identity)))return {};
        h.lease_=std::make_shared<Lease>(identity,doc);
        qint64 total=0;
        for(const auto&id:ids){
            const auto row=C::assetRow(doc,id);const auto path=row["path"].toString();const QFileInfo f(path);
            if(wavOnly&&(id==a.audio.asset?
               (row["kind"]!="audio"||row["durationMs"]!=a.audio.durationMs||f.suffix().compare("wav",Qt::CaseInsensitive)!=0):
               (row["kind"]!="video"||!row["hasAudio"].isBool())))return {};
            const auto size=f.size();const auto stamp=PP::nativeFileStamp(path),sig=analysisFileSignature(path);
            const auto sha=row["contentId"].toString();
            if(row.isEmpty()||!f.isAbsolute()||!f.isFile()||f.isSymLink()||!U::fingerprint(sha)||stamp.isEmpty()||sig.isEmpty()||
                size<=0||size>C::maxSourceBytes||total>2*C::maxSourceBytes-size)return {};
            total+=size;
            const QJsonObject d{{"path",path},{"sha256",sha},{"signature",sig},{"objectStamp",stamp},{"bytes",size}};
            auto actual=PP::hashHeld(d,h.monitor_,C::maxSourceBytes);
            if(!actual.file||actual.result["ok"]!=true)return {};
            h.rows_[id]=row;h.descriptors_[id]=d;h.proof_[id]=actual.result;h.files_[id]=actual.file;
        }
        if(wavOnly)return h.current(doc,a)?h:HeldSources{};
        const auto srt=h.rows_.value(a.caption.asset).toObject(),d=h.descriptors_.value(a.caption.asset).toObject();
        if(d["bytes"].toInteger()>AuthoredTimedText::maxFileBytes)return {};
        QFile f(srt["path"].toString());if(!f.open(QIODevice::ReadOnly))return {};
        h.srt_=f.read(AuthoredTimedText::maxFileBytes+1);
        if(!f.atEnd()||f.error()!=QFileDevice::NoError||h.srt_.size()!=d["bytes"].toInteger()||
           QCryptographicHash::hash(h.srt_,QCryptographicHash::Sha256).toHex()!=srt["contentId"].toString().toLatin1()||
           !h.current(doc,a))return {};
        return h;
    }
    // Short native stamp checks under same held exact objects. POSIX does
    // not lock out concurrent writers; verify strong stamp immediately
    // before COMMIT and after it. Windows sharing semantics separately QA.
    bool current(const QJsonObject&doc,const M::Authority&a)const{
        if(!lease_||!monitor_||monitor_->cancelled.load()||doc["id"]!=a.project||M::identity(a)!=lease_->authority)return false;
        const auto staged=pendingHead();
        const bool checkingPending=staged&&staged->lease==lease_.get()&&staged->store->writeTransactionActive();
        bool committed;
        QJsonObject exact;
        {
            const QMutexLocker lock(&lease_->mutex);
            committed=!lease_->after.isEmpty();
            exact=committed?lease_->after:checkingPending?*staged->document:lease_->before;
        }
        if(!sameSnapshot(doc,exact))return false;
        const auto ids=sourceIds(a);
        if(ids.isEmpty()||files_.size()!=ids.size()||rows_.size()!=ids.size()||
           srt_.isEmpty()!=M::wavOnly(a)||rows_.keys()!=descriptors_.keys()||rows_.keys()!=proof_.keys())return false;
        for(const auto&id:ids){
            const auto row=C::assetRow(doc,id),d=descriptors_.value(id).toObject(),p=proof_.value(id).toObject();
            if(row.isEmpty()||rows_.value(id)!=row||p["ok"]!=true||
               p["sha256"]!=row["contentId"]||p["sha256"]!=d["sha256"]||
               p["objectStamp"]!=d["objectStamp"]||p["bytes"]!=d["bytes"]||p["signature"]!=d["signature"]||
               !PP::nativeFileCurrent(files_.value(id),d["path"].toString(),d["objectStamp"].toString())||
               analysisFileSignature(d["path"].toString())!=d["signature"])return false;
        }
        const QMutexLocker lock(&lease_->mutex);
        return !monitor_->cancelled.load()&&committed==!lease_->after.isEmpty()&&
            (!checkingPending||(pendingHead()==staged&&staged->store->writeTransactionActive()));
    }
    QByteArray sha(const QJsonObject&row)const{
        const auto id=row["id"].toString();
        if(rows_.value(id)!=row)return {};
        return QByteArray::fromHex(proof_.value(id).toObject()["sha256"].toString().toLatin1());
    }
    QByteArray srt()const{return srt_;}
    QString proofHash()const{return U::hash(proof_);}
};
inline QJsonObject sourceGrant(const QJsonObject&row,const QString&role,const QJsonArray&ranges){
    return {{"role",role},{"rowHash",U::hash(row)},{"sha256",row["contentId"]},{"ranges",ranges}};
}
inline QJsonObject range(qint64 a,qint64 b){return {{"startMs",a},{"endMs",b}};}
inline QJsonObject compileNativeGrant(const QJsonObject&doc,const QJsonObject&job,const QJsonObject&owner,
        const M::Authority&a,const QJsonObject&candidate,const QJsonObject&consent){
    if(!M::validTrackProfile(a)||
       !(a.ordinary?W::keys(candidate,{"version","videoSegments","localRoles","totalVideoMs","ordinaryNativeReview"}):
          W::keys(candidate,{"version","videoSegments","localRoles","totalVideoMs"}))||candidate["version"]!=M::version||
       owner["id"]!=a.owner||owner["role"]!="user"||owner["text"].toString().isEmpty()||owner["text"]!=job["prompt"]||
       job["id"]!=a.job||job["messageId"]!=a.owner||job["projectId"]!=a.project||job["scope"]!=a.project||
       job["stage"]!="plan"||job["status"]!="running"||
       owner[grantKey]!=consent||job[grantKey]!=consent||owner["sourceUnderstandingMultiRoleGrant"]!=M::identity(a)||
       job["sourceUnderstandingMultiRoleGrant"]!=M::identity(a)||!M::B::emptyDraft(doc)||
       a.revision>=std::numeric_limits<qint64>::max()||doc["id"]!=a.project||doc["revision"]!=a.revision||ScopeEvidence::snapshotHash(doc)!=a.documentHash)return {};
    const auto track=consent["audioTrack"].toString();
    if(consent.isEmpty()||consent!=commitGrant(a,track))return {};
    const bool wavOnly=M::wavOnly(a);
    const auto total=candidate["totalVideoMs"].toInteger(-1);
    if(total<=0||total!=a.audio.durationMs)return {};
    const auto roles=candidate["localRoles"].toArray();
    if(roles.size()!=(wavOnly?1:2))return {};
    const auto audio=roles.at(0).toObject();
    if(!W::keys(audio,{"assetId","role","startMs","inMs","durationMs","gain"})||
       audio["assetId"]!=a.audio.asset||audio["role"]!="external_audio"||audio["startMs"]!=0||
       audio["inMs"]!=0||audio["durationMs"]!=total||audio["gain"]!=a.audio.gain)return {};
    if(!wavOnly){
        const auto caption=roles.at(1).toObject();
        if(total!=a.caption.durationMs||a.caption.cueScope.start!=0||a.caption.cueScope.end!=total||
           caption["assetId"]!=a.caption.asset||caption["role"]!="authored_caption"||
           caption["startMs"]!=0||caption["inMs"]!=0||caption["durationMs"]!=total||
           caption["cueScope"]!=M::T::json(a.caption.cueScope)||caption["cues"].toArray().isEmpty())return {};
    }
    const auto localReview=candidate["ordinaryNativeReview"].toObject();
    QSet<QString> zeroGain;
    if(a.ordinary){
        if(!W::validOrdinaryReview(localReview,wavOnly)||localReview["authorityHash"]!=U::hash(M::identity(a))||
           localReview["batch"]!=a.ordinaryBatch||localReview["project"]!=a.project||localReview["revision"]!=a.revision||
           localReview["epoch"]!=a.epoch||localReview["audioAsset"]!=a.audio.asset||localReview["audioReceipt"]!=a.audio.queueReceipt||
           (!wavOnly&&(localReview["subtitleAsset"]!=a.caption.asset||localReview["subtitleReceipt"]!=a.caption.queueReceipt))||
           (localReview["audioMode"]=="selected_wav_zero_video_gain"&&a.audio.gain<=0))return {};
        for(auto v:localReview["sourceAudioAssets"].toArray()){
            const auto id=v.toString();bool exact=false;
            for(const auto&p:a.videos)exact|=p.asset==id;
            if(!exact||zeroGain.contains(id))return {};
            zeroGain.insert(id);
        }
    }
    QJsonObject sources;QJsonArray pictures;qint64 at=0;
    for(auto v:candidate["videoSegments"].toArray()){
        const auto s=v.toObject();const auto id=s["assetId"].toString();const auto in=s["inMs"].toInteger(-1),n=s["durationMs"].toInteger(-1);
        if(!W::keys(s,{"assetId","inMs","durationMs"})||in<0||in>W::maxMs||n<=0||n>W::maxMs||at>total-n)return {};
        QJsonArray allowed;for(const auto&p:a.videos)if(p.asset==id)for(const auto&r:p.ranges)allowed.append(range(r.start,r.end));
        if(!W::covers(allowed,in,in+n))return {};
        const auto row=C::assetRow(doc,id);if(row.isEmpty())return {};
        if(wavOnly&&(row["kind"]!="video"||!row["hasAudio"].isBool()||row["hasAudio"].toBool()!=zeroGain.contains(id)))return {};
        sources[id]=sourceGrant(row,"picture",allowed);
        QJsonObject picture{{"assetId",id},{"startMs",at},{"inMs",in},{"durationMs",n}};
        if(a.ordinary)picture["sourceGain"]=zeroGain.contains(id)?0:1;
        pictures.append(picture);at+=n;
    }
    if(pictures.isEmpty()||at!=total||sources.contains(a.audio.asset)||
       (wavOnly?sources.size()!=2:sources.contains(a.caption.asset)))return {};
    const QJsonArray all{range(0,total)};
    const auto audioRow=C::assetRow(doc,a.audio.asset);
    if(wavOnly&&(audioRow["kind"]!="audio"||audioRow["durationMs"]!=total||
       QFileInfo(audioRow["path"].toString()).suffix().compare("wav",Qt::CaseInsensitive)!=0))return {};
    sources[a.audio.asset]=sourceGrant(audioRow,"audio",all);
    if(!wavOnly)sources[a.caption.asset]=sourceGrant(C::assetRow(doc,a.caption.asset),"text",all);
    const auto epoch=QString::number(a.epoch);
    QJsonObject grant{{"version",wavOnly?3:(a.ordinary?2:1)},{"project",a.project},{"job",a.job},{"turn",a.owner},
        {"ownerHash",ScopeEvidence::promptHash(owner["text"].toString())},{"epoch",epoch},{"revision",a.revision},
        {"beforeHash",a.documentHash},{"sources",sources},{"picture",pictures},
        {"audio",QJsonObject{{"assetId",a.audio.asset},{"track",track},{"startMs",0},{"inMs",0},{"durationMs",total},{"volume",a.audio.gain}}}};
    if(wavOnly)grant["trackProfile"]=M::wavOnlyProfile;
    else grant["text"]=QJsonObject{{"assetId",a.caption.asset},{"pairedAudioAssetId",a.audio.asset},{"offsetMs",0}};
    if(a.ordinary)grant["ordinaryReview"]=localReview;
    return grant;
}
// Read-only native shadow. A selected SRT is parsed/compared for every
// preview and publication. An absent SRT never produces a text receipt.
inline W::Prepared prepareCandidate(const QJsonObject&doc,const M::Authority&a,const QJsonObject&candidate,
        const QJsonObject&grant,const HeldSources&held,const std::function<bool()>&unchanged,
        const std::function<bool()>&parseCurrent){
    if(!M::validTrackProfile(a)||grant.isEmpty()||!unchanged||!parseCurrent)return {};
    const W::Hooks hooks{[&](const auto&g,const auto&d){return g==grant&&d==doc&&unchanged();},
        [&](const auto&r){return held.current(doc,a)?held.sha(r):QByteArray{};}};
    if(M::wavOnly(a)){
        if(!held.srt().isEmpty()||!parseCurrent()||!held.current(doc,a))return {};
        return W::prepareWavOnly(doc,grant,hooks);
    }
    const auto sr=C::assetRow(doc,a.caption.asset);
    const AuthoredTimedText::Binding b{a.project,a.caption.asset,U::hash(sr),quint64(a.epoch),held.sha(sr)};
    const auto parsed=AuthoredTimedText::parse(held.srt(),b,[&](const auto&){
        return parseCurrent()&&held.current(doc,a)?AuthoredTimedText::Currentness::Current:AuthoredTimedText::Currentness::Stale;
    });
    if(parsed.status!=AuthoredTimedText::Status::Ok||!parsed.receipt)return {};
    const auto cues=AuthoredTimedText::query(*parsed.receipt,b,{{0,a.audio.durationMs},{0,a.audio.durationMs},{}},
        [&](const auto&,const auto&){return unchanged()?AuthoredTimedText::Status::Ok:AuthoredTimedText::Status::Stale;});
    QJsonArray nativeCues;
    for(const auto&cue:cues.cues)nativeCues.append(QJsonObject{{"startMs",cue.interval.start},
        {"durationMs",cue.interval.end-cue.interval.start},{"text",cue.literal}});
    const auto roles=candidate.value("localRoles").toArray();
    if(roles.size()!=2||cues.status!=AuthoredTimedText::Status::Ok||
       nativeCues!=roles.at(1).toObject().value("cues").toArray())return {};
    return W::prepare(doc,grant,*parsed.receipt,hooks);
}
// Local, non-consuming candidate preview. Host must render this exact
// shadow with the current held media; it is not a proof of what was seen
// and neither creates an edit grant nor saves the shadow.
inline W::Prepared previewOrdinary(Store&db,const M::Frozen&f,const QByteArray&raw,
        const QList<M::P::QualifiedSource>&proofs,const HeldSources&held,const QJsonObject&expectedConsent,
        const QJsonObject&provisional,const std::function<bool()>&live){
    const auto auth=f.authority();if(!auth||!auth->ordinary||!live||!live()||db.writeTransactionActive())return {};
    const auto&a=*auth;const auto doc=db.get("documents",a.project),job=db.get("jobs",a.job),owner=db.get("chat/"+a.project,a.owner);
    const auto history=db.history(a.project,1,false);
    const auto unchanged=[&]{
        return live()&&db.get("documents",a.project)==doc&&db.get("jobs",a.job)==job&&
            db.get("chat/"+a.project,a.owner)==owner&&db.history(a.project,1,false)==history&&
            db.get("projects",a.project)["revision"]==a.revision&&
            db.get("projects",a.project)["trashedAt"].toString().isEmpty()&&
            !db.applied(appliedKey(a.job))&&!db.hasRoundEdits(a.project,a.job)&&held.current(doc,a);
    };
    if(!unchanged()||expectedConsent.isEmpty()||job[grantKey]!=expectedConsent||owner[grantKey]!=expectedConsent)return {};
    const auto candidate=f.ordinaryPreviewCandidate(db,raw,proofs,provisional);
    if(candidate.isEmpty()||!unchanged())return {};
    const auto grant=compileNativeGrant(doc,job,owner,a,candidate,expectedConsent);
    const auto staged=prepareCandidate(doc,a,candidate,grant,held,unchanged,unchanged);
    return staged&&f.current(db,proofs)&&unchanged()?staged:W::Prepared{};
}
enum class Status { Rejected,Committed,CommittedUnverified };
struct Result{Status status=Status::Rejected;QJsonObject document,receipt;};
// Local replay metadata, NOT an approval, clock lease or evidence that
// rendering or a later edit succeeded. History timestamps are not the
// document clock. Carry only the two verified document values: edit
// deltas intentionally omit them, while snapshotHash binds both.
inline QJsonObject ordinaryReplayClock(const QJsonObject &before,
                                       const QJsonObject &after,
                                       const QJsonObject &reverse,
                                       const QJsonObject &receipt) {
    // Called solely while constructing this receipt from the exact two
    // snapshots inside commit; a reader MUST recompute both snapshot hashes
    // and the complete receipt digest before using either time.
    const auto canonical = [](const QJsonValue &v) {
        if (!v.isString()) return false;
        const auto s = v.toString();
        if (s.size() != 24 || !s.endsWith(QLatin1Char('Z'))) return false;
        const auto dt = QDateTime::fromString(s, Qt::ISODateWithMs);
        return dt.isValid() && dt.toUTC().toString(Qt::ISODateWithMs) == s;
    };
    const auto first = before.value("updatedAt"), second = after.value("updatedAt");
    const auto revision = before.value("revision").toInteger(-1);
    if (!canonical(first) || !canonical(second) || revision < 0 ||
        revision == std::numeric_limits<qint64>::max() ||
        after.value("revision").toInteger(-1) != revision + 1 ||
        receipt.value("beforeRevision") != before.value("revision") ||
        receipt.value("afterRevision") != after.value("revision") ||
        !C::id(receipt.value("projectId").toString()) ||
        receipt.value("projectId") != before.value("id") ||
        receipt.value("projectId") != after.value("id") ||
        !U::fingerprint(receipt.value("ordinaryReviewHash").toString()) ||
        !U::fingerprint(receipt.value("beforeHash").toString()) ||
        !U::fingerprint(receipt.value("afterHash").toString())) return {};

    auto exact = reverse;
    exact["revision"] = revision;
    exact["updatedAt"] = first;
    // Open/switch is display history, deliberately not authority-bearing.
    exact.remove("openedAt");
    auto original = before;
    original.remove("openedAt");
    if (exact != original) return {};
    return {{"version", 1}, {"before", first}, {"after", second}};
}
// Native caller keeps this route exclusive. Callback checks actual Studio
// active project/job, epoch, cancellation, connection and route, both before
// and inside transaction; after write it must remain independent of stage.
inline Result commit(Store&db,M::Frozen&f,const QByteArray&raw,const QList<M::P::QualifiedSource>&proofs,
        const HeldSources&held,const QJsonObject&expectedConsent,const std::function<bool()>&live){
    const auto auth=f.authority();if(!auth||!live||!live()||db.writeTransactionActive())return {};
    const auto&a=*auth;const auto doc=db.get("documents",a.project),job=db.get("jobs",a.job),owner=db.get("chat/"+a.project,a.owner);
    const auto history=db.history(a.project,1,false);
    const auto unchanged=[&](){
        return live()&&db.get("documents",a.project)==doc&&db.get("jobs",a.job)==job&&
            db.get("chat/"+a.project,a.owner)==owner&&db.history(a.project,1,false)==history&&
            db.get("projects",a.project)["revision"]==a.revision&&
            db.get("projects",a.project)["trashedAt"].toString().isEmpty()&&
            !db.applied(appliedKey(a.job))&&!db.hasRoundEdits(a.project,a.job)&&db.get(receiptSpace,a.job).isEmpty()&&held.current(doc,a);
    };
    if(!unchanged()||expectedConsent.isEmpty()||job[grantKey]!=expectedConsent||owner[grantKey]!=expectedConsent)return {};
    // Full producer proof revalidation and one-shot response analysis before
    // locking SQLite. Frozen owns the alias->native resolution.
    const auto candidate=f.validate(db,raw,proofs);
    if(candidate.isEmpty()||!f.basisCurrent(db,proofs)||!unchanged())return {};
    const auto grant=compileNativeGrant(doc,job,owner,a,candidate,expectedConsent);
    if(grant.isEmpty())return {};
    const auto staged=prepareCandidate(doc,a,candidate,grant,held,unchanged,live);
    if(!staged||!unchanged())return {};
    auto after=staged.shadow;after["revision"]=a.revision+1;after["updatedAt"]=nowISO();
    const auto delta=Edit::diff(doc,after);
    if(delta.isEmpty())return {};
    auto reverse=after;if(Edit::replay(reverse,delta,true)!=0||ScopeEvidence::semanticHash(reverse)!=ScopeEvidence::semanticHash(doc))return {};
    QJsonObject receipt{{"version",1},{"projectId",a.project},{"jobId",a.job},{"ownerId",a.owner},
        {"authorityHash",U::hash(M::identity(a))},{"nativeConsentHash",U::hash(expectedConsent)},
        {"beforeHash",ScopeEvidence::snapshotHash(doc)},{"afterHash",ScopeEvidence::snapshotHash(after)},
        {"sourceGuardHash",held.proofHash()},{"patchHash",U::hash(QJsonObject{{"patch",delta}})},
        {"beforeRevision",a.revision},{"afterRevision",a.revision+1},{"authoredAssociations",staged.sourceAssociations}};
    if(a.ordinary){
        receipt["ordinaryReviewHash"]=U::hash(grant.value("ordinaryReview").toObject());
        // The existing receipt hash binds this local-only field in the same
        // transaction. Never issue a missing clock for an old draft.
        const auto clock=ordinaryReplayClock(doc,after,reverse,receipt);
        if(!clock.isEmpty())receipt["ordinaryReplayClock"]=clock;
    }
    auto next=job;next["stage"]="multirole_native_committed";next["savedTimelineEdit"]=true;
    next["verifiedEditing"]=true;next["verifiedRevision"]=a.revision+1;next["updatedAt"]=nowISO();
    next["sourceUnderstandingMultiRoleNativeReceipt"]=U::hash(receipt);next["wantsExport"]=false;
    try{
        db.transaction([&]{
            if(!unchanged())throw StoreError("mixed source CAS failed");
            // Recheck actual catalog/index/producer pointers with held guard
            // callbacks; never repeat heavyweight decode or content hashing here.
            auto guarded=proofs;
            for(auto&p:guarded){const auto row=C::assetRow(doc,p.assetId);p.currentActualContentId=[&,row](){
                return held.current(doc,a)?QString::fromLatin1(held.sha(row).toHex()):QString{};};}
            if(!f.basisCurrentGuarded(db,guarded,[&](const auto&row,const auto&record){
                return held.current(doc,a)&&!held.sha(row).isEmpty()?U::hash(record):QString{};})||!unchanged())throw StoreError("mixed evidence CAS failed");
            db.saveDocument(after);
            db.record(a.project,"AI",M::wavOnly(a)?QStringLiteral("编排原片和音频"):QStringLiteral("编排原片、音频和字幕"),a.job,delta);
            db.put(receiptSpace,a.job,receipt);db.markApplied(appliedKey(a.job));
            db.put("jobs",a.job,next);auto head=jobSummary(next);head.remove(grantKey);head.remove("sourceUnderstandingMultiRoleGrant");db.put("jobHeads",a.job,head);
            if(after["assets"]!=doc["assets"]||db.get("documents",a.project)!=after)
                throw StoreError("mixed native head mismatch");
            // Change neither the lease nor the saved receipt here. Scope
            // provisional readback authority to this exact pending head.
            const HeldSources::PendingHead pending{held.lease_.get(),&db,&after};
            const QScopedValueRollback pendingScope(HeldSources::pendingHead(),&pending);
            if(!live()||!held.current(after,a)||db.get("documents",a.project)!=after||
                db.get("chat/"+a.project,a.owner)!=owner||db.get("jobs",a.job)!=next||
                db.get(receiptSpace,a.job)!=receipt||!db.hasSingleActiveAIRoundEdit(a.project,a.job)||
                !db.applied(appliedKey(a.job)))throw StoreError("mixed native verification failed");
        });
    }catch(const std::exception&){Diagnostics::record("edit.multirole_native",{{"status","rejected"}},Diagnostics::Level::Warning);return {};}
    // No implicit rollback or duplicate public edit after successful COMMIT.
    // Report committed-unverified if an external file races the POSIX guard.
    const bool moved=held.noteCommitted(doc,after,a);
    const bool verified=moved&&live()&&held.current(after,a)&&db.get("documents",a.project)==after&&
        db.get(receiptSpace,a.job)==receipt&&db.hasSingleActiveAIRoundEdit(a.project,a.job)&&db.applied(appliedKey(a.job));
    Diagnostics::record("edit.multirole_native",{{"status",verified?"committed":"committed_unverified"},
        {"roleCount",M::wavOnly(a)?2:3},{"clipCount",after["clips"].toArray().size()}});
    return {verified?Status::Committed:Status::CommittedUnverified,after,receipt};
}
}
