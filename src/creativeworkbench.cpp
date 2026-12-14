#include "studio.h"
#include "creativeauthority.h"
#include "typedproposalproof.h"
#include "typedintent.h"
#include "core/edits.h"
#include "scopeevidence.h"
#include "sourcescopecertificate.h"
#include "common.h"
#include <QFutureWatcher>
#include <QtConcurrentRun>

namespace {
const QString basisSpace=QStringLiteral("creativeIntentBases");
const QString proofSpace=QStringLiteral("creativePublicationProofs");
const QString receiptSpace=QStringLiteral("creativePublicationReceipts");
QString firstProofKey(const QString&id){return "creative/prepare/"+id;}
QString finalProofKey(const QString&id){return "creative/publish/"+id;}
}
QJsonObject Studio::creativeBasis(const QJsonObject&job)const{
    const auto key=job["creativeIntentKey"].toString(),jid=job["messageId"].toString();
    if(key.isEmpty()||key!=jid)return {};
    const auto b=db.get(basisSpace,key);
    const auto target=job["timelineRebuildTarget"].toString(job["projectId"].toString());
    if(b["version"]!=1||b["turnId"]!=jid||b["projectId"]!=target||b["projectId"]!=job["scope"]||
       b["promptHash"]!=ScopeEvidence::promptHash(job["prompt"].toString())||
       job["manager"].toBool()||job["batch"].toBool()||job["analysisOnly"].toBool())return {};
    return b;
}
bool Studio::creativeStillCurrent(const QJsonObject&job)const{
    const auto b=creativeBasis(job);
    const auto target=b.value("projectId").toString();
    const auto original=db.get("documents",target);
    const auto owner=db.get("chat/"+target,job.value("messageId").toString());
    const bool certifiedRead=b.value("studyOnly").toBool()&&b.value("readEvidenceScope")==job.value("readEvidenceScope")&&
        SourceScope::readCurrent(job.value("sourceScopeCertificate").toObject(),job.value("turnExecutionContract").toObject(),job,owner,original);
    if((!CreativeAuthority::enabled()&&!certifiedRead)||b["state"]!="sealed"||b["sourceProof"].toObject().isEmpty()||
        job["projectId"]!=job["id"]||!job["creativeDraft"].toBool())return false;
    if(job.value("sourceScopeCertificate").isObject()&&!certifiedRead)return false;
    return CreativeAuthority::matches(b,original,job["messageId"].toString(),job["prompt"].toString())&&
        CreativeAuthority::metadataCurrent(b["sourceDescriptors"].toObject())&&
        db.get("projects",target)["trashedAt"].toString().isEmpty()&&
        db.get("documents",job["id"].toString())["internalTimelineDraft"].toBool();
}
void Studio::stopCreativeDraft(QJsonObject job,const QString&reason){
    const auto id=job["id"].toString();
    cancelPendingProposalProof(firstProofKey(id));cancelPendingProposalProof(finalProofKey(id));cancelPendingProposalProof("creative/read/"+id);
    job["outcomeNotVerified"]=true;
    job["outcomePartial"]=job["timelineRebuildPublished"].toBool()&&db.applied(finalProofKey(id));
    updateJob(job);
    failJob(id,reason);
}
void Studio::prepareCreativeDraft(QJsonObject job){
    const auto id=job["id"].toString(),key=firstProofKey(id);
    if(pendingProposalProofs.contains(key))return;
    auto b=creativeBasis(job);const auto target=b["projectId"].toString();
    const auto original=db.get("documents",target);
    if(b["state"]=="needs_input"&&CreativeAuthority::matches(b,original,job["messageId"].toString(),job["prompt"].toString())){
        completeDialogue(job,b["reason"].toString("请明确整片目标时长。"),true);return;
    }
    const auto owner=db.get("chat/"+target,job.value("messageId").toString());
    const bool certifiedRead=b.value("studyOnly").toBool()&&b.value("readEvidenceScope")==job.value("readEvidenceScope")&&
        SourceScope::readCurrent(job.value("sourceScopeCertificate").toObject(),job.value("turnExecutionContract").toObject(),job,owner,original);
    if((!CreativeAuthority::enabled()&&!certifiedRead)||(job.value("sourceScopeCertificate").isObject()&&!certifiedRead)||b["state"]!="unsealed"||!CreativeAuthority::matches(b,original,job["messageId"].toString(),job["prompt"].toString())||
        !CreativeAuthority::metadataCurrent(b["sourceDescriptors"].toObject())||job["projectId"]!=target){
        stopCreativeDraft(job,b["reason"].toString("原片或原草稿已变，原草稿未改动。"));return;
    }
    job["phase"]="正在核对原片";job["progress"]=.03;updateJob(job);
    const auto epoch=epochs.value(id);
    const auto monitor=std::make_shared<ProposalSourceProof::Monitor>();
    pendingProposalProofs.insert(key,monitor);
    auto watcher=new QFutureWatcher<QJsonObject>(this);
    connect(watcher,&QFutureWatcherBase::finished,this,[this,watcher,monitor,key,id,epoch,b]()mutable{
        const auto hashed=watcher->result();watcher->deleteLater();
        if(pendingProposalProofs.value(key)==monitor)pendingProposalProofs.remove(key);
        if(shuttingDown||epochs.value(id)!=epoch||!activeJobs.contains(id))return;
        auto j=db.get("jobs",id);
        if(j["status"]!="running"||j["stage"]!="creative_prepare_proof")return;
        try{
            const auto target=b["projectId"].toString();
            require(creativeBasis(j)==b&&hashed["ok"].toBool(),"原片核对未完成");
            b["state"]="sealed";b["sourceProof"]=hashed["proof"];
            if(b["speechCoverage"].toBool())b["speechMargins"]=hashed["speechMargins"];
            require(!b["sourceProof"].toObject().isEmpty(),"无可核对的原片");
            db.transaction([&]{
                const auto original=db.get("documents",target);
                require(CreativeAuthority::matches(b,original,j["messageId"].toString(),j["prompt"].toString())&&
                    CreativeAuthority::metadataCurrent(b["sourceDescriptors"].toObject())&&db.get("projects",target)["trashedAt"].toString().isEmpty(),
                    "原草稿或原片已变化");
                if(j.value("sourceScopeCertificate").isObject()){
                    const auto owner=db.get("chat/"+target,j.value("messageId").toString());
                    require(b.value("studyOnly").toBool()&&SourceScope::readCurrent(j.value("sourceScopeCertificate").toObject(),
                        j.value("turnExecutionContract").toObject(),j,owner,original),"原片核对范围已变化");
                }
                require(db.get("documents",id).isEmpty(),"旧隔离草稿待核对");
                auto draft=original;
                if(b["clear"].toBool()){
                    draft=without(original,{"markers","workRange","exportSegments"});
                    QJsonArray imports;for(auto v:original["assets"].toArray())if(Edit::isImportedAsset(v.toObject()))imports.append(v);
                    draft["assets"]=imports;draft["clips"]=QJsonArray{};
                    j["timelineRebuild"]=true;j["sceneNarration"]=true;
                    j["playheadMs"]=0;j.remove("selectedClipId");j.remove("selectedClipIds");
                }else j["timelineRebuild"]=false;
                draft["id"]=id;draft["revision"]=0;draft["internalTimelineDraft"]=true;
                j["projectId"]=id;j["timelineRebuildTarget"]=target;j["timelineRebuildBaseRevision"]=original["revision"];
                j["creativeDraft"]=true;j["sourceStudy"]=true;j["stage"]="prepare";j["phase"]="读取素材";j["progress"]=.04;
                db.put(basisSpace,j["creativeIntentKey"].toString(),b);
                db.saveDocument(draft);db.put("jobs",id,j);db.put("jobHeads",id,jobSummary(j));
            });
            emit jobsChanged();queueAdvance(id);
        }catch(const std::exception&e){stopCreativeDraft(db.get("jobs",id),QString::fromUtf8(e.what())+"，原草稿未改动。");}
    });
    const auto desc=b["sourceDescriptors"].toObject();
    watcher->setFuture(QtConcurrent::run([desc,b,monitor]{
        auto out=ProposalSourceProof::hash(desc,monitor,CreativeAuthority::sourceHashBudget);
        if(out["ok"].toBool()&&b["speechCoverage"].toBool())
            out["speechMargins"]=CreativeAuthority::auditSpeechMargins(b,[monitor]{return monitor->cancelled.load(std::memory_order_relaxed);});
        return out;
    }));
}
void Studio::stageCreativePublication(QJsonObject job){
    try{
        require(creativeStillCurrent(job),"原片或原草稿已变化");
        const auto b=creativeBasis(job);const auto target=b["projectId"].toString(),id=job["id"].toString();
        const auto original=db.get("documents",target),draft=db.get("documents",id);
        require(!b["studyOnly"].toBool(),"只读素材方案未获编辑权限");
        const auto measured=Edit::filmEnd(draft);
        require(b["maxDurationMs"].toInteger()<=0||(measured>=b["minDurationMs"].toInteger()&&measured<=b["maxDurationMs"].toInteger()),
            "实际成片时长未达到明确目标");
        require(CreativeAuthority::speechStudyCurrent(db,b),"发言证据已变化，请重新核对");
        try{CreativeAuthority::verifyProtected(b,original,draft);}
        catch(const std::exception &e){
            if(!b["speechCoverage"].toBool())throw;
            completeDialogue(job,QString::fromUtf8(e.what()),true);return;
        }
        require(!Edit::diff(original,draft).isEmpty(),"草稿没有实际修改");
        const auto descriptors=CreativeAuthority::publicationDescriptors(b,original,draft,directory);
        const auto hash=ScopeEvidence::snapshotHash(draft);
        require(hash.size()==64,"隔离草稿过大，无法核对");
        QJsonObject proof{{"version",1},{"jobId",id},{"projectId",target},{"key",job["creativeIntentKey"]},
            {"baseHash",b["snapshotHash"]},{"draftHash",hash},{"descriptors",descriptors}};
        if(b["speechCoverage"].toBool())proof["speechContractHash"]=b["speechContractHash"];
        job["stage"]="creative_publish_proof";job["phase"]="核对成片与原片";job["progress"]=.94;
        db.transaction([&]{db.put(proofSpace,id,proof);db.put("jobs",id,job);db.put("jobHeads",id,jobSummary(job));});
        emit jobsChanged();queueAdvance(id);
    }catch(const std::exception&e){stopCreativeDraft(job,QString::fromUtf8(e.what())+"，原草稿未改动。");}
}
void Studio::hashCreativePublication(QJsonObject job){
    const auto id=job["id"].toString(),key=finalProofKey(id);
    if(pendingProposalProofs.contains(key))return;
    if(!CreativeAuthority::enabled()||!creativeStillCurrent(job)||db.applied(key)){
        stopCreativeDraft(job,"原片或原草稿已变化，无法发布隔离草稿。");return;
    }
    const auto r=db.get(proofSpace,id),b=creativeBasis(job);
    const auto descriptors=r["descriptors"].toObject();
    if(r["version"]!=1||r["jobId"]!=id||r["key"]!=job["creativeIntentKey"]||r["baseHash"]!=b["snapshotHash"]||
        r["projectId"]!=b["projectId"]||r["draftHash"].toString().size()!=64||
        r["draftHash"]!=ScopeEvidence::snapshotHash(db.get("documents",id))||
        descriptors.isEmpty()||!CreativeAuthority::metadataCurrent(descriptors)){
        stopCreativeDraft(job,"草稿核对记录无效，原草稿未改动。");return;
    }
    const auto epoch=epochs.value(id);const auto monitor=std::make_shared<ProposalSourceProof::Monitor>();
    pendingProposalProofs.insert(key,monitor);
    auto watcher=new QFutureWatcher<QJsonObject>(this);
    connect(watcher,&QFutureWatcherBase::finished,this,[this,watcher,monitor,key,id,epoch,r,b]()mutable{
        const auto hashed=watcher->result();watcher->deleteLater();
        if(pendingProposalProofs.value(key)==monitor)pendingProposalProofs.remove(key);
        if(shuttingDown||epochs.value(id)!=epoch||!activeJobs.contains(id))return;
        auto j=db.get("jobs",id);if(j["status"]!="running"||j["stage"]!="creative_publish_proof")return;
        try{
            require(db.get(proofSpace,id)==r&&creativeBasis(j)==b&&creativeStillCurrent(j)&&hashed["ok"].toBool()&&
                CreativeAuthority::proofMatches(b["sourceProof"].toObject(),hashed["proof"].toObject())&&
                r["draftHash"]==ScopeEvidence::snapshotHash(db.get("documents",id))&&
                CreativeAuthority::metadataCurrent(r["descriptors"].toObject()),"原片或草稿核对不一致");
            // Outer r is const. A copy capture preserves that qualifier;
            // assigning r["proof"] would only change a temporary QJsonValue.
            auto sealed=r;sealed["proof"]=hashed["proof"];db.put(proofSpace,id,sealed);
            publishTimelineRebuild(j);queueAdvance(id);
        }catch(const std::exception&e){
            const auto actual=db.get("jobs",id);
            stopCreativeDraft(actual,QString::fromUtf8(e.what())+(actual["timelineRebuildPublished"].toBool()?"。":"，原草稿未改动。"));
        }
    });
    watcher->setFuture(QtConcurrent::run([descriptors,monitor]{return ProposalSourceProof::hash(descriptors,monitor,CreativeAuthority::sourceHashBudget);}));
}
void Studio::finishCreativePublished(QJsonObject job){
    const auto id=job["id"].toString(),pid=job["projectId"].toString();
    const auto receipt=db.get(receiptSpace,id),actual=db.get("documents",pid);
    if(!job["timelineRebuildPublished"].toBool()||receipt["version"]!=1||receipt["projectId"]!=pid||
        receipt["jobId"]!=id||receipt["key"]!=job["creativeIntentKey"]||!db.applied(finalProofKey(id))){
        stopCreativeDraft(job,"已保存的草稿待核对，不重复应用。");return;
    }
    if(actual["revision"]!=receipt["afterRevision"]||ScopeEvidence::snapshotHash(actual)!=receipt["afterHash"]){
        stopCreativeDraft(job,"本轮已保存，草稿随后发生变化。");return;
    }
    // No implicit file export from model output. A separate explicit owner
    // authorization was captured in the send-time intent.
    job["reply"]=QStringLiteral("剪辑草稿已保存，可整轮撤销。");
    job["wantsExport"]=receipt["exportAllowed"].toBool()&&job["wantsExport"].toBool();
    if(job["wantsExport"].toBool())prepareExportJob(job);else finishJob(job);
}

// A bounded native suggestion from a source-study-only planner may become
// the existing genuinely isolated pending preview. The model never gets
// original-project write authority from this conversion; explicit Apply
// still needs the Rust/native proof, fresh full-byte seal and atomic CAS.
bool Studio::offerCreativeBoundedPreview(QJsonObject job,const QJsonObject&basis,const QJsonArray&commands){
    if(!TypedIntent::structuredEnabled()||!basis["studyOnly"].toBool()||commands.isEmpty()||commands.size()>3||
        job["stage"]!="plan"||!job["commands"].toArray().isEmpty()||!creativeStillCurrent(job))return false;
    const auto originalId=basis["projectId"].toString(),jid=job["id"].toString(),turn=job["messageId"].toString();
    const auto original=db.get("documents",originalId);
    const auto prompt=job["prompt"].toString();
    const auto typed=TypedIntent::freeze(prompt,original,turn,job["selectedClipIds"].toArray(),job["playheadMs"].toInteger(),QString(),true);
    if(typed["state"]!="proposal_unbound"||typed["snapshotHash"]!=TypedIntent::fingerprint(original))return false;
    QJsonArray ids,ops,conditions,evidence;
    const auto clips=original["clips"].toArray();
    for(auto v:commands){
        const auto cmd=v.toObject();const auto type=cmd["type"].toString(),id=cmd["clipId"].toString();
        const auto i=indexOfId(clips,id);if(i<0||id.isEmpty())return false;
        const auto row=clips.at(i).toObject();
        QSet<QString> keys{"type","clipId"};QJsonObject op{{"clip_id",id}},fields;QString operation;
        if(type=="trim"){
            if(!cmd["inMs"].isDouble()||!cmd["durationMs"].isDouble())return false;
            operation="trim";keys.unite({"inMs","durationMs"});
            op["in_ms"]=cmd["inMs"];op["duration_ms"]=cmd["durationMs"];fields={{"inMs",cmd["inMs"]},{"durationMs",cmd["durationMs"]}};
        }else if(type=="remove"){
            if(cmd["ripple"].toBool())return false;
            operation="remove";keys.insert("ripple");
        }else if(type=="volume"){
            if(!cmd["volume"].isDouble())return false;
            operation="volume";keys.insert("volume");op["gain"]=cmd["volume"];fields={{"volume",cmd["volume"]}};
        }else if(type=="setFade"){
            operation="fade";keys.unite({"fadeInMs","fadeOutMs"});
            const qint64 a=cmd["fadeInMs"].toInteger(row["fadeInMs"].toInteger()),b=cmd["fadeOutMs"].toInteger(row["fadeOutMs"].toInteger());
            op["fade_in_ms"]=a;op["fade_out_ms"]=b;fields={{"fadeInMs",a},{"fadeOutMs",b}};
        }else if(type=="subtitle"&&row["track"]=="subtitle"&&cmd["text"].isString()){
            operation="caption_text";keys.insert("text");op["text"]=cmd["text"];fields={{"text",cmd["text"]}};
        }else return false;
        const QSet<QString> knownNullDefaults{"clipIds","name","replaceVoiceClipIds","sourceVoice","projectId"};
        for(auto it=cmd.constBegin();it!=cmd.constEnd();++it)
            if(!keys.contains(it.key())&&!(it.value().isNull()&&knownNullDefaults.contains(it.key())))return false;
        op["op"]=operation;ops.append(op);if(!ids.contains(id))ids.append(id);
        evidence.append(QJsonObject{{"clip_id",id},{"op",operation},{"user_text",prompt}});
        conditions.append(operation=="remove"?QJsonObject{{"kind","clip_absent"},{"clip_id",id}}:
            QJsonObject{{"kind","clip_fields"},{"clip_id",id},{"fields",fields}});
    }
    const QJsonObject proposal{{"schema_version",1},{"binding",typed["binding"]},{"kind","edit"},{"objective",prompt},
        {"target_ids",ids},{"commands",ops},{"postconditions",conditions},{"export_ticket_id",QJsonValue::Null},{"clarification",QJsonValue::Null}};
    const auto checked=TypedIntent::prepareProposalPreview(typed,proposal,evidence);
    if(!checked["ok"].toBool())return false;
    job["projectId"]=originalId;job["typedIntentKey"]=turn;job["creativeEvidenceRead"]=true;
    job["sourceStudy"]=false;job["typedProposalOnly"]=true;job.remove("timelineRebuildTarget");job.remove("creativeIntentKey");
    job.remove("creativeDraft");job["adviceOnly"]=false;job["requiresTimelineEdit"]=true;
    db.transaction([&]{
        require(CreativeAuthority::matches(basis,db.get("documents",originalId),turn,prompt),"原草稿已变化");
        auto compact=basis;compact.remove("sourceDescriptors");compact.remove("sourceProof");compact["state"]="proposal_transferred";
        db.put("creativeIntentBases",turn,compact);db.put("typedIntentBases",turn,typed);
        db.discardTimelineDraft(jid);db.put("jobs",jid,job);db.put("jobHeads",jid,jobSummary(job));
    });
    if(!offerTypedProposalPreview(job,typed,proposal,evidence))
        completeDialogue(job,"候选尚未应用，请确认需要调整的片段。",true);
    return true;
}
