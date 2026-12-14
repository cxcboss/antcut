#pragma once
#include "turnexecutioncontract.h"
#include "core/readevidence.h"
#include "core/analysisinput.h"
#include "core/nativevisualevidence.h"

// SourceScope is a host-only immutable range/modality certificate. For
// actual source reads, the isolated native evidence path additionally seals
// bytes asynchronously and repeats that check before publishing an answer.
namespace SourceScope {
inline QJsonObject freezeRead(const QJsonObject&turn,const QString&prompt,const QJsonObject&doc,
                              const QJsonArray&selection,qint64 playhead,bool localContent=false){
    if(turn.value("kind")!="source_read"||!TurnExecutionContract::documentCurrent(turn,doc))return {};
    const auto scope=ReadEvidence::scope(prompt,doc,selection,playhead,true,localContent);
    if(scope.isEmpty())return {{"version",1},{"kind","read"},{"turnHash",ScopeEvidence::snapshotHash(turn)},
        {"reason","请明确要核对的原片。"}};
    return {{"version",1},{"kind","read"},{"turnHash",ScopeEvidence::snapshotHash(turn)},
        {"projectId",doc.value("id")},{"ranges",scope.value("ranges")},{"readScope",scope},
        {"reason",scope.value("reason")}};
}
// Whole-film proof is already physically bound by ProviderWholeScope.
// Record a link, not a second, competing source grant.
inline QJsonObject freezeWhole(const QJsonObject&turn,const QJsonObject&whole,bool speech){
    if(whole.value("version")!=1||whole.value("projectId")!=turn.value("projectId")||
        whole.value("turnId")!=turn.value("turnId")||whole.value("ownerHash")!=turn.value("ownerHash"))return {};
    QJsonObject ranges,modes;const auto sources=whole.value("sources").toObject();
    for(auto it=sources.constBegin();it!=sources.constEnd();++it){
        const auto a=it.value().toObject();
        if(!a.value("available").toBool()||!a.value("ranges").isArray())continue;
        ranges[it.key()]=a.value("ranges");
        modes[it.key()]=QJsonObject{{"visual",true},{"speech",speech}};
    }
    return {{"version",1},{"kind","whole"},{"projectId",whole.value("projectId")},
        {"turnHash",ScopeEvidence::snapshotHash(turn)},{"wholeHash",ScopeEvidence::snapshotHash(whole)},
        {"ranges",ranges},{"assetModes",modes}};
}
inline bool wholeCurrent(const QJsonObject&cert,const QJsonObject&job,const QJsonObject&owner,const QJsonObject&whole){
    const auto turn=job.value("turnExecutionContract").toObject();
    return !cert.isEmpty()&&cert.value("kind")=="whole"&&TurnExecutionContract::identity(turn,job,owner)&&
        owner.value("sourceScopeCertificate")==cert&&cert==freezeWhole(turn,whole,job.value("sourceStudy").toBool());
}
// Existing finite content judgment can see the actual retained range of
// its independently bound target, not every other clip or unplaced asset.
// An empty proof is a durable denial of source observation, not permission
// to retry against the media bin. This never authorizes the eventual edit.
inline QJsonObject freezeFinite(const QJsonObject&turn,const QString&prompt,const QJsonObject&doc,
                               const QJsonObject&binding,const QJsonArray&selected){
    // Selected visual-style composition has its own multi-row source
    // proof. A generic finite locator can only describe a single row.
    if(turn.value("kind")!="edit"||TurnExecutionContract::selectedStyle(turn)||
       !TurnExecutionContract::documentCurrent(turn,doc))return {};
    const auto req=ScopeEvidence::inspect(prompt,!doc.value("clips").toArray().isEmpty());
    const auto named=OwnerLocator::inspect(prompt);
    const bool directional=TurnExecutionContract::directional(turn);
    if(!req.scoped&&!req.currentObject&&!named.hasLiteral&&!binding.value("referenceTarget").isString())return {};
    QJsonObject cert{{"version",1},{"kind","finite_visual"},{"projectId",doc.value("id")},
        {"turnHash",ScopeEvidence::snapshotHash(turn)},{"ranges",QJsonObject{}}};
    if(directional)cert["directionalShorten"]=true;
    if(TurnExecutionContract::noMedia(turn)||binding.value("exactLegacyPlan").isObject())return cert;
    const bool priorDirection=directional&&ClauseCertificate::priorDirectionalShortenSpeech(prompt);
    const auto prior= binding.value("referencePriorProof").toObject();
    if(priorDirection&&(binding.value("referenceKind")!="verified_prior"||binding.value("referencePriorAction")!="trim"||
        prior.value("jobId").toString().isEmpty()||prior.value("turnId").toString().isEmpty()||
        prior.value("stepId").toString().isEmpty()||prior.value("receiptHash").toString().size()!=64))return cert;
    if(directional&&(binding.value("exactLegacyRequired").toBool()||binding.value("ownerLocatorRefusal").toBool()||
        named.hasLiteral||(req.historical&&!priorDirection)||!req.shortenDirection||!req.action||req.readOnly||req.explicitNew||
        req.effects!=QSet<QString>{"trim"}))return cert;
    if(!ScopeEvidence::matches(binding,doc.value("id").toString(),turn.value("turnId").toString(),prompt,doc))return cert;
    const auto current=TurnExecutionContract::inspect(prompt);
    if(!req.shortenDirection&&!ObservationNeed::contentJudgment(current.currentActions))return cert;
    auto ids=ScopeEvidence::targets(doc,req,false);
    if(!req.mentions.isEmpty()&&ids.isEmpty())return cert;
    if(named.hasLiteral){
        if(!named.complete)return cert;
        QSet<QString> literalIds;for(const auto&l:named.literals){
            if(l.protectedTarget)continue;
            const auto row=OwnerLocator::resolveVisible(doc,l);
            if(!row.valid())return cert;literalIds.insert(row.id);
        }
        if(!ids.isEmpty()&&!literalIds.isEmpty()&&ids!=literalIds)return cert;
        ids.unite(literalIds);
    }
    if(ids.isEmpty()&&binding.value("referenceTarget").isString())ids.insert(binding.value("referenceTarget").toString());
    if(ids.isEmpty()&&req.currentObject&&selected.size()==1)ids.insert(selected.first().toString());
    if(ids.size()!=1||ScopeEvidence::targets(doc,req,true).contains(*ids.cbegin()))return cert;
    if(directional){
        if(!current.directionalShorten)return cert;
        // An observed speech act and source scope cannot supply a new write
        // target. The independent existing bounded trim allowance must
        // agree. An explicit selected locator needs the same bound selection
        // at owner send; never fall back to a different visible row.
        const auto reference=binding.value("referenceTarget").toString();
        if(req.currentObject&&(selected.size()!=1||selected.first().toString()!=reference||
            binding.value("referenceKind")!="explicit_selection"||reference!=*ids.cbegin()))return cert;
        const auto allowed=ScopeEvidence::legacyAllowances(doc,prompt,reference);
        if(allowed.size()!=1||allowed.first().type!="trim"||allowed.first().duration!=0||
           allowed.first().clipId!=*ids.cbegin())return cert;
    }
    const auto row=ScopeEvidence::referenceRow(doc,*ids.cbegin());
    const auto aid=row.value("assetId").toString();const auto a=ReadEvidence::findAsset(doc,aid);
    if(row.value("track")!="video"||row.value("disabled").toBool()||row.value("opacity").toDouble(1)<=0||
        a.value("kind")!="video"||!Edit::isImportedAsset(a))return cert;
    const auto start=row.value("inMs").toInteger(-1),len=row.value("durationMs").toInteger(-1),duration=a.value("durationMs").toInteger(-1);
    const auto speed=row.value("speed").toDouble(1);
    if(start<0||len<=0||len>std::numeric_limits<qint32>::max()||!std::isfinite(speed)||speed<=0||speed>10)return cert;
    const auto span=row.value("sourceDurationMs").toInteger(qRound64(len*speed));
    if(span<=0||duration<=0||start>duration||span>duration-start)return cert;
    if(directional){
        if(start>std::numeric_limits<qint32>::max()||len<=1||speed!=1||span!=len||row.value("audioDetached").toBool())return cert;
        // Match the current native trim capability; no read of impossible
        // geometry. These are metadata signatures (size/mtime/change-time),
        // not synchronous byte hashes. The analysis worker identifies the
        // actual bytes using the existing asynchronous SourceAnalysis path.
        const auto assetHash=ScopeEvidence::referenceAssetHash(doc,row);
        const auto signature=analysisFileSignature(a.value("path").toString());
        if(assetHash.size()!=64||signature.isEmpty())return cert;
        cert["assetHash"]=assetHash;cert["sourceSignature"]=signature;
    }
    cert["ranges"]=QJsonObject{{aid,QJsonArray{QJsonObject{{"startMs",start},{"endMs",start+span}}}}};
    cert["rowId"]=row.value("id");cert["rowHash"]=ScopeEvidence::snapshotHash(row);
    cert["assetModes"]=QJsonObject{{aid,QJsonObject{{"visual",true},{"speech",false}}}};
    return cert;
}
inline bool finiteDirectional(const QJsonObject&cert,const QJsonObject&turn){
    return TurnExecutionContract::directional(turn)&&cert.value("version")==1&&
        cert.value("kind")=="finite_visual"&&cert.value("directionalShorten")==true&&
        cert.value("projectId")==turn.value("projectId")&&cert.value("turnHash")==ScopeEvidence::snapshotHash(turn);
}
// The native worker's measurement is not a provider suggestion. Require
// the exact single source interval, local observer provenance, and no speech
// or enriched remote frames. The caller separately binds the persisted ref,
// current signature, owner and document.
inline bool directionalObservationCurrent(const QJsonObject&cert,const QString&aid,const QJsonObject&data){
    const auto rangeSet=cert.value("ranges").toObject();
    const auto mode=cert.value("assetModes").toObject();
    const auto ranges=rangeSet.value(aid).toArray();
    if(cert.value("directionalShorten")!=true||rangeSet.size()!=1||mode.size()!=1||ranges.size()!=1||
       mode.value(aid)!=QJsonObject{{"visual",true},{"speech",false}}||(!data.value("audio").isUndefined()&&!data.value("audio").isNull())||
       !NativeVisualEvidence::current(data,ranges))return false;
    const auto source=data.value("source").toString();
    if(source!="Apple Vision · 本地抽帧"&&source!="FFmpeg + SqueezeNet + Tesseract")return false;
    for(const auto&v:data.value("segments").toArray()){
        const auto provider=v.toObject().value("visualProvider");
        if(!provider.isUndefined()&&!provider.isNull()&&(!provider.isString()||!provider.toString().isEmpty()))return false;
    }
    return true;
}
inline bool directionalRecordCurrent(const QJsonObject&cert,const QJsonObject&doc,
                                     const QJsonObject&record,const QJsonObject&data){
    const auto aid=record.value("assetId").toString();
    const auto row=ScopeEvidence::referenceRow(doc,cert.value("rowId").toString());
    const auto asset=ReadEvidence::findAsset(doc,aid);
    static const QRegularExpression digest(QStringLiteral("^[a-f0-9]{64}$"));
    const auto path=asset.value("path").toString();
    return !aid.isEmpty()&&row.value("assetId")==aid&&cert.value("rowHash")==ScopeEvidence::snapshotHash(row)&&
        !path.isEmpty()&&cert.value("assetHash")==ScopeEvidence::referenceAssetHash(doc,row)&&
        !cert.value("sourceSignature").toString().isEmpty()&&cert.value("sourceSignature")==analysisFileSignature(path)&&
        record.value("path")==path&&record.value("signature")==cert.value("sourceSignature")&&
        record.value("sourceRanges")==cert.value("ranges").toObject().value(aid)&&
        !record.value("ref").toString().isEmpty()&&digest.match(record.value("contentId").toString()).hasMatch()&&
        directionalObservationCurrent(cert,aid,data);
}
inline bool finiteCurrent(const QJsonObject&cert,const QJsonObject&turn,const QJsonObject&job,
                          const QJsonObject&owner,const QJsonObject&doc){
    if(!TurnExecutionContract::identity(turn,job,owner)||!TurnExecutionContract::documentCurrent(turn,doc)||
        cert.value("kind")!="finite_visual"||cert!=owner.value("sourceScopeCertificate"))return false;
    if(finiteDirectional(cert,turn)&&job.value("scopeAtSend")!=owner.value("scopeAtSend"))return false;
    auto selected=owner.value("selectedClipIds").toArray();if(selected.isEmpty()&&owner.value("selectedClipId").isString())selected.append(owner.value("selectedClipId"));
    return cert==freezeFinite(turn,job.value("prompt").toString(),doc,job.value("scopeAtSend").toObject(),selected);
}
inline bool readCurrent(const QJsonObject&cert,const QJsonObject&turn,const QJsonObject&job,
                        const QJsonObject&owner,const QJsonObject&doc){
    if(cert.value("version")!=1||cert.value("kind")!="read"||turn.value("kind")!="source_read"||
       cert.value("turnHash")!=ScopeEvidence::snapshotHash(turn)||cert.value("projectId")!=doc.value("id")||
       owner.value("sourceScopeCertificate")!=cert||!TurnExecutionContract::identity(turn,job,owner)||
       !TurnExecutionContract::documentCurrent(turn,doc)||!cert.value("reason").toString().isEmpty()||
       cert.value("ranges").toObject().isEmpty())return false;
    const auto selected=owner.value("selectedClipIds").toArray();
    auto ids=selected;if(ids.isEmpty()&&owner.value("selectedClipId").isString())ids.append(owner.value("selectedClipId"));
    const auto exact=freezeRead(turn,job.value("prompt").toString(),doc,ids,owner.value("playheadMs").toInteger(),cert.value("readScope").toObject().value("localContentLoss").toBool());
    return exact==cert&&job.value("readEvidenceScope")==cert.value("readScope");
}
}
