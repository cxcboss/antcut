#pragma once
#include "sourcescopecertificate.h"
#include "scopeevidence.h"
#include "legacyscoped.h"
#include "projectroute.h"
#include "core/sourceanalysis.h"
#include "core/store.h"
#include "typedproposalproof.h"
#include <QFileInfo>
#include <QCryptographicHash>
#include <QtGlobal>

// Optional developer pilot. This certificate adds no planning capability;
// only the already validated single directional trim may request fresh bytes.
namespace DirectionalFreshProof {
inline constexpr qint64 byteBudget=2LL*1024*1024*1024;
inline bool enabled(){return qEnvironmentVariableIntValue("ANTCUT_DIRECTIONAL_SOURCE_FRESH_ENABLE")==1;}
inline bool required(const QJsonObject&job){return job.contains("directionalFreshRequired");}
inline bool directional(const QJsonObject&job){return TurnExecutionContract::inspect(job.value("prompt").toString()).directionalShorten;}
inline bool digest(const QString&value){
    static const QRegularExpression hex(QStringLiteral("^[a-f0-9]{64}$"));
    return hex.match(value).hasMatch();
}
inline QString stampHash(const QString&value){
    return value.isEmpty()?QString{}:QString::fromLatin1(QCryptographicHash::hash(value.toUtf8(),QCryptographicHash::Sha256).toHex());
}
inline QJsonObject bind(const Store&db,const QJsonObject&job,const QJsonObject&doc,const QJsonObject&cmd){
    const auto id=job.value("id").toString(),pid=job.value("projectId").toString(),mid=job.value("messageId").toString();
    const auto commands=job.value("commands").toArray(),steps=job.value("scopeBoundSteps").toArray();
    const auto sid=cmd.value("stepId").toString(),stage=job.value("stage").toString();
    if(job.value("directionalFreshRequired")!=true||!directional(job)||id.isEmpty()||pid.isEmpty()||mid.isEmpty()||
       sid.isEmpty()||doc.value("id")!=pid||job.value("scope")!=pid||job.value("status")!="running"||
       (stage!="execute"&&stage!="directional_fresh_proof")||job.value("index")!=0||commands.size()!=1||
       commands.first()!=cmd||steps.size()!=1||cmd.value("type")!="trim"||
       job.value("wantsExport").toBool()||job.value("manager").toBool()||job.value("manualTechnical").toBool()||
       job.value("typedIntentKey").isString()||job.value("creativeIntentKey").isString()||job.value("localProjectCommand").isObject()||
       job.value("timelineRebuildTarget").isString()||job.value("retryBinding").isObject()||!ProjectRoute::jobValid(db,job)||
       db.hasRoundEdits(pid,id)||db.applied(id+"/"+sid)||
       db.applied("delta/"+pid+"/"+id+"/"+sid))return {};
    for(auto key:{"sourcePaths","attachments","guides","handling","acceptedGuides"})
        if(!job.value(key).toArray().isEmpty())return {};
    const auto entry=steps.first().toObject(),head=db.get("projects",pid);
    auto untagged=cmd;untagged.remove("stepId");
    if(entry.value("stepId")!=sid||entry.value("command")!=untagged||
       head.value("id")!=pid||head.value("revision")!=doc.value("revision")||!head.value("trashedAt").toString().isEmpty()||
       !ScopeEvidence::planBeforeMatches(job,entry,0,doc,{}))return {};
    const auto cert=job.value("sourceScopeCertificate").toObject(),turn=job.value("turnExecutionContract").toObject();
    const auto owner=db.get("chat/"+pid,mid);const auto records=job.value("analysis").toArray();
    if(!SourceScope::finiteDirectional(cert,turn)||!SourceScope::finiteCurrent(cert,turn,job,owner,doc)||
       !LegacyScoped::priorDirectionalCurrent(db,job,doc)||cmd.value("clipId")!=cert.value("rowId")||records.size()!=1||job.value("analysisRanges")!=cert.value("ranges"))return {};
    const auto ref=records.first().toObject(),data=db.get(SourceAnalysis::dataSpace,ref.value("ref").toString());
    if(!SourceScope::directionalRecordCurrent(cert,doc,ref,data))return {};
    const auto aid=ref.value("assetId").toString();
    const auto asset=ReadEvidence::findAsset(doc,aid);
    const auto path=asset.value("path").toString(),sig=cert.value("sourceSignature").toString();
    const auto bytes=QFileInfo(path).size();const auto stamp=ProposalSourceProof::nativeFileStamp(path);
    if(path.isEmpty()||stamp.isEmpty()||sig.isEmpty()||bytes<=0||bytes>byteBudget||!digest(ref.value("contentId").toString()))return {};
    // Never store path/stamp here in the durable job or on the provider wire.
    // Full current owner, source record+measurement and command are bound as
    // exact host hashes; existing native scope compiler remains authoritative.
    const auto before=ScopeEvidence::snapshotHash(doc),ownerHash=ScopeEvidence::snapshotHash(owner);
    const auto certHash=ScopeEvidence::snapshotHash(cert),turnHash=ScopeEvidence::snapshotHash(turn);
    const auto commandHash=ScopeEvidence::snapshotHash(cmd),entryHash=ScopeEvidence::snapshotHash(entry);
    const auto recordHash=ScopeEvidence::snapshotHash(ref),observationHash=ScopeEvidence::snapshotHash(data);
    for(const auto &h:{before,ownerHash,certHash,turnHash,commandHash,entryHash,recordHash,observationHash})
        if(!digest(h))return {};
    return {{"version",1},{"jobId",id},{"projectId",pid},{"turnId",mid},{"stepId",sid},
        {"rowId",cmd.value("clipId")},{"assetId",aid},{"revision",doc.value("revision")},{"beforeHash",before},
        {"ownerHash",ownerHash},{"certificateHash",certHash},{"turnHash",turnHash},{"commandHash",commandHash},
        {"entryHash",entryHash},{"recordHash",recordHash},{"observationHash",observationHash},
        {"sha256",ref.value("contentId")},{"signature",sig},{"objectStamp",stamp},{"path",path},{"bytes",bytes}};
}
inline QJsonObject descriptor(const QJsonObject&binding){
    if(binding.isEmpty())return {};
    return {{binding.value("assetId").toString(),QJsonObject{{"path",binding.value("path")},{"signature",binding.value("signature")},
        {"objectStamp",binding.value("objectStamp")},{"bytes",binding.value("bytes")}}}};
}
inline bool matchesWorker(const QJsonObject&binding,const QJsonObject&hashed,qint64 bytes){
    const auto proofs=hashed.value("proof").toObject(),p=proofs.value(binding.value("assetId").toString()).toObject();
    return !binding.isEmpty()&&hashed.value("ok")==true&&proofs.size()==1&&
        p.value("sha256")==binding.value("sha256")&&p.value("signature")==binding.value("signature")&&
        !p.value("objectStamp").toString().isEmpty()&&p.value("objectStamp")==binding.value("objectStamp")&&
        p.value("bytes")==binding.value("bytes")&&bytes>0&&bytes==binding.value("bytes").toInteger(-1);
}
inline QJsonObject receipt(const QJsonObject&binding,const QString&nonce){
    if(binding.isEmpty()||nonce.isEmpty())return {};
    return {{"version",1},{"bindingHash",ScopeEvidence::snapshotHash(binding)},{"permitId",nonce},
        {"jobId",binding.value("jobId")},{"projectId",binding.value("projectId")},{"turnId",binding.value("turnId")},
        {"stepId",binding.value("stepId")},{"rowId",binding.value("rowId")},{"assetId",binding.value("assetId")},
        {"beforeRevision",binding.value("revision")},{"beforeHash",binding.value("beforeHash")},
        {"commandHash",binding.value("commandHash")},{"certificateHash",binding.value("certificateHash")},
        {"turnHash",binding.value("turnHash")},{"entryHash",binding.value("entryHash")},
        {"recordHash",binding.value("recordHash")},{"observationHash",binding.value("observationHash")},{"sha256",binding.value("sha256")},
        {"objectStampHash",stampHash(binding.value("objectStamp").toString())},{"bytes",binding.value("bytes")}};
}
// Historical committed-step readback only. A durable receipt may certify
// the actual saved row but never authorizes a new write or reused worker.
inline bool receiptMatches(const QJsonObject&job,const QJsonObject&cmd,const QJsonObject&native){
    const auto p=native.value("directionalSourceProof").toObject(),cert=job.value("sourceScopeCertificate").toObject();
    const auto refs=job.value("analysis").toArray();const auto ref=refs.size()==1?refs.first().toObject():QJsonObject{};
    const auto b=job.value("scopeAtSend").toObject(),turn=job.value("turnExecutionContract").toObject();
    const auto steps=job.value("scopeBoundSteps").toArray();const auto entry=steps.size()==1?steps.first().toObject():QJsonObject{};
    auto untagged=cmd;untagged.remove("stepId");
    return required(job)&&job.value("directionalFreshRequired")==true&&directional(job)&&
        job.value("scope")==job.value("projectId")&&SourceScope::finiteDirectional(cert,turn)&&cmd.value("type")=="trim"&&
        !entry.isEmpty()&&entry.value("stepId")==cmd.value("stepId")&&entry.value("command")==untagged&&
        p.value("version")==1&&!p.value("permitId").toString().isEmpty()&&digest(p.value("bindingHash").toString())&&
        p.value("bindingHash")==job.value("directionalFreshBindingHash")&&
        p.value("jobId")==job.value("id")&&p.value("projectId")==job.value("projectId")&&p.value("turnId")==job.value("messageId")&&
        p.value("stepId")==cmd.value("stepId")&&p.value("rowId")==cmd.value("clipId")&&p.value("rowId")==cert.value("rowId")&&
        !ref.isEmpty()&&p.value("assetId")==ref.value("assetId")&&p.value("sha256")==ref.value("contentId")&&
        digest(p.value("sha256").toString())&&p.value("recordHash")==ScopeEvidence::snapshotHash(ref)&&
        p.value("certificateHash")==ScopeEvidence::snapshotHash(cert)&&p.value("commandHash")==ScopeEvidence::snapshotHash(cmd)&&
        p.value("turnHash")==ScopeEvidence::snapshotHash(turn)&&p.value("entryHash")==ScopeEvidence::snapshotHash(entry)&&
        digest(p.value("observationHash").toString())&&
        p.value("beforeHash")==native.value("beforeHash")&&p.value("beforeHash")==b.value("snapshotHash")&&
        p.value("beforeRevision")==native.value("beforeRevision")&&p.value("beforeRevision")==b.value("revision")&&
        digest(p.value("objectStampHash").toString())&&p.value("bytes").toInteger(-1)>0&&p.value("bytes").toInteger(-1)<=byteBudget;
}
}
