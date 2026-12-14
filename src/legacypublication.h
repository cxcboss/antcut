#pragma once

#include "providerrebuildscope.h"
#include "editplan.h"
#include "projectroute.h"
#include "core/sourceanalysis.h"

// A legacy isolated recut writes native history in its private scratch.
// Publication is one different native transaction on the public project.
// The receipt authenticates that transaction; it never turns a scratch
// delta index into a public per-step edit or grants fresh edit authority.
namespace LegacyPublication {
inline const QString basisSpace=QStringLiteral("legacyRebuildPublicationBases");
inline const QString receiptSpace=QStringLiteral("legacyRebuildPublicationReceipts");
inline QString appliedKey(const QString&id){return QStringLiteral("legacy-rebuild/publish/")+id;}
inline QString hash(const QJsonObject&o){return ScopeEvidence::snapshotHash(o);}
inline QString arrayHash(const QJsonArray&a){return hash(QJsonObject{{"items",a}});}
inline bool sha(const QJsonValue&v){
    static const QRegularExpression re(QStringLiteral("^[a-f0-9]{64}$"));
    return v.isString()&&re.match(v.toString()).hasMatch();
}
inline QJsonValue historyHead(const Store&db,const QString&pid){
    const auto rows=db.history(pid,1,false);
    return rows.isEmpty()?QJsonValue(0):rows.first().toObject().value("seq");
}
inline bool published(const QJsonObject&job){
    return !job.contains("creativeIntentKey")&&!job.value("timelineRebuildTarget").isString()&&
        (job.value("timelineRebuildPublished").toBool()||job.value("timelineRebuild").toBool()||
         job.value("legacyPublicationBasisHash").isString());
}

// This is the existing OS file identity/signature evidence (size, mtime,
// metadata change time, canonical path), NOT another full-byte hash pass.
// Captured analysis content digests are separately retained below, but
// they too are observations at read-time, not a rehash at publication.
inline QJsonObject sourceStamps(const QJsonObject&doc,bool includeRendered){
    QSet<QString> seen,referenced,requiredFiles;
    if(includeRendered)for(auto v:doc.value("clips").toArray()){
        const auto row=v.toObject();const auto aid=row.value("assetId").toString();
        if(aid.isEmpty())continue;
        referenced.insert(aid);
        if(!row.value("disabled").toBool()&&
           QStringList{"video","audio","voice"}.contains(row.value("track").toString()))
            requiredFiles.insert(aid);
    }
    QJsonObject out;
    for(auto v:doc.value("assets").toArray()){
        const auto asset=v.toObject();const auto aid=asset.value("id").toString();
        if(aid.isEmpty()||seen.contains(aid))return {};seen.insert(aid);
        if(!Edit::isImportedAsset(asset)&&!referenced.contains(aid))continue;
        const auto path=asset.value("path").toString();const QFileInfo f(path);
        const auto sig=analysisFileSignature(path),canonical=f.canonicalFilePath();
        if(path.isEmpty()||(requiredFiles.contains(aid)&&(sig.isEmpty()||canonical.isEmpty())))return {};
        out[aid]=QJsonObject{{"kind",asset.value("kind")},{"path",path},{"canonical",canonical},
            {"signature",sig},{"available",f.isFile()},{"durationMs",asset.value("durationMs")}};
    }
    for(const auto&aid:referenced)if(!out.contains(aid))return {};
    return out;
}

inline QJsonObject freeze(const Store&db,const QJsonObject&job,const QJsonObject&scratch){
    const auto in=ProviderRebuild::inputs(db,job);
    const auto sourceProof=ProviderRebuild::current(job,scratch,in);
    const auto id=job.value("id").toString(),pid=in.original.value("id").toString();
    const auto beforeHash=hash(in.original),beforeSemantic=ScopeEvidence::semanticHash(in.original);
    const auto scratchSemantic=ScopeEvidence::semanticHash(scratch);
    const auto stamps=sourceStamps(in.original,false);
    if(sourceProof.isEmpty()||id.isEmpty()||pid.isEmpty()||job.value("status")!="running"||
       job.value("stage")!="prepare"||!db.get("documents",id).isEmpty()||
       !db.get(basisSpace,id).isEmpty()||!db.get(receiptSpace,id).isEmpty()||db.applied(appliedKey(id))||
       db.hasRoundEdits(pid,id)||!db.history(id,1,false).isEmpty()||
       scratch.value("revision").toInteger(-1)!=0||!scratch.value("clips").toArray().isEmpty()||
       beforeHash.size()!=64||beforeSemantic.size()!=64||scratchSemantic.size()!=64||stamps.isEmpty())return {};
    return {{"version",1},{"jobId",id},{"projectId",pid},{"scratchId",id},
        {"turnId",job.value("messageId")},{"ownerHash",ScopeEvidence::promptHash(job.value("prompt").toString())},
        {"beforeRevision",in.original.value("revision")},{"beforeUpdatedAt",in.original.value("updatedAt")},
        {"beforeHash",beforeHash},{"beforeSemanticHash",beforeSemantic},{"historyHead",historyHead(db,pid)},
        {"scratchInitialSemanticHash",scratchSemantic},{"sourceProofHash",hash(sourceProof)},
        {"importedStampHash",hash(stamps)},{"sourceStampMode","canonical_size_mtime_metadata_change"}};
}
inline bool basisIdentity(const QJsonObject&job,const QJsonObject&basis){
    const auto id=job.value("id").toString(),pid=job.value("scope").toString();
    return basis.value("version")==1&&!id.isEmpty()&&!pid.isEmpty()&&id!=pid&&
        basis.value("jobId")==id&&basis.value("scratchId")==id&&basis.value("projectId")==pid&&
        basis.value("turnId")==job.value("messageId")&&
        basis.value("ownerHash")==ScopeEvidence::promptHash(job.value("prompt").toString())&&
        sha(basis.value("beforeHash"))&&sha(basis.value("beforeSemanticHash"))&&
        sha(basis.value("scratchInitialSemanticHash"))&&sha(basis.value("importedStampHash"))&&
        sha(basis.value("sourceProofHash"))&&basis.value("sourceProofHash")==hash(job.value("providerRebuildScope").toObject())&&
        basis.value("beforeRevision").toInteger(-1)>=0&&
        job.value("timelineRebuildBaseRevision")==basis.value("beforeRevision")&&
        sha(job.value("legacyPublicationBasisHash"))&&job.value("legacyPublicationBasisHash")==hash(basis);
}
inline bool exactPatch(const QJsonObject&before,const QJsonObject&after,const QJsonArray&patch){
    const auto ah=ScopeEvidence::semanticHash(after),bh=ScopeEvidence::semanticHash(before);
    if(patch.isEmpty()||ah.size()!=64||bh.size()!=64||ah==bh)return false;
    auto backwards=after,forwards=before;
    return Edit::replay(backwards,patch,true)==0&&ScopeEvidence::semanticHash(backwards)==bh&&
        Edit::replay(forwards,patch,false)==0&&ScopeEvidence::semanticHash(forwards)==ah;
}
inline QJsonArray stepLedger(const Store&db,const QJsonObject&job,const QString&scratch){
    const auto id=job.value("id").toString();
    const auto commands=job.value("commands").toArray(),excluded=job.value("outcomeExcludedSteps").toArray();
    if(id.isEmpty()||scratch!=id||commands.isEmpty()||commands.size()>150||
       job.value("index").toInt(-1)!=commands.size())return {};
    QJsonArray out;QSet<QString> seen;
    for(auto v:commands){
        const auto command=v.toObject();const auto sid=command.value("stepId").toString();
        const auto type=command.value("type").toString();
        if(sid.isEmpty()||type.isEmpty()||seen.contains(sid))return {};seen.insert(sid);
        if(excluded.contains(sid)||!EditPlan::timelineCommand(type))continue;
        const auto step=id+"/"+sid;
        if(db.applied(step)&&db.applied("delta/"+scratch+"/"+step)){
            const auto digest=hash(command);if(digest.size()!=64)return {};
            out.append(QJsonObject{{"stepId",sid},{"type",type},{"commandHash",digest}});
        }
    }
    return out;
}
inline QString commandsHash(const QJsonObject&job){
    return hash(QJsonObject{{"commands",job.value("commands")},{"index",job.value("index")},
        {"excluded",job.value("outcomeExcludedSteps").toArray()},{"expected",job.value("expectedOutcomeEffects").toArray()}});
}
inline QJsonArray observations(const Store&db,const QJsonObject&job){
    const auto scope=job.value("providerRebuildScope").toObject();
    const auto allowed=scope.value("sources").toObject();
    QJsonObject unique;QSet<QString> seen;
    for(auto v:job.value("analysis").toArray()){
        const auto e=v.toObject();const auto aid=e.value("assetId").toString();
        if(!allowed.contains(aid))continue;
        if(seen.contains(aid)){unique.remove(aid);continue;}
        seen.insert(aid);
        if(!ProviderRebuild::record(scope,e))continue;
        const auto data=db.get(SourceAnalysis::dataSpace,e.value("ref").toString());
        const auto dataHash=hash(data);if(dataHash.size()!=64)continue;
        unique[aid]=QJsonObject{{"assetId",aid},{"contentId",e.value("contentId")},{"ref",e.value("ref")},
            {"ranges",e.value("sourceRanges")},{"signature",e.value("signature")},{"recordHash",dataHash}};
    }
    QJsonArray results;for(auto it=unique.constBegin();it!=unique.constEnd();++it)results.append(it.value());
    return results;
}

// Require this exact native scratch round. The revision increments once
// per nonempty native history patch; no older, manual, undone or unrelated
// entry (including an unjournalled scratch change) can establish completion.
inline QJsonObject scratchProof(const Store&db,const QJsonObject&job,const QJsonObject&scratch,const QJsonObject&basis){
    const auto id=job.value("id").toString(),pid=job.value("scope").toString();
    const auto in=ProviderRebuild::inputs(db,job);
    if(!basisIdentity(job,basis)||db.get(basisSpace,id)!=basis||
       !ProviderRebuild::pending(job)||ProviderRebuild::current(job,scratch,in).isEmpty()||
       !ProjectRoute::jobValid(db,job)||job.value("status")!="running"||job.value("stage")!="execute"||
       in.original.value("revision")!=basis.value("beforeRevision")||hash(in.original)!=basis.value("beforeHash")||
       historyHead(db,pid)!=basis.value("historyHead")||db.hasRoundEdits(pid,id)||
       db.applied(appliedKey(id))||!db.get(receiptSpace,id).isEmpty()||
       hash(sourceStamps(in.original,false))!=basis.value("importedStampHash"))return {};
    const auto ledger=stepLedger(db,job,id);
    const auto entries=db.undoEntries(id,false,true);
    const auto scratchRevision=scratch.value("revision").toInteger(-1);
    if(ledger.isEmpty()||entries.isEmpty()||entries.size()>150||scratchRevision!=entries.size())return {};
    const auto history=db.history(id,int(entries.size()+1),false);
    if(history.size()!=entries.size())return {};
    QJsonArray patches;auto initial=scratch;
    for(qsizetype i=0;i<entries.size();++i){
        const auto e=entries.at(i).toObject(),h=history.at(i).toObject();
        const auto patch=e.value("patch").toArray();
        if(e.value("seq")!=h.value("seq")||h.value("actor")!="AI"||h.value("roundId")!=id||
           h.value("undone").toBool()||patch.isEmpty()||Edit::replay(initial,patch,true)!=0)return {};
        const auto digest=arrayHash(patch);if(digest.size()!=64)return {};
        patches.append(QJsonObject{{"seq",e.value("seq")},{"patchHash",digest}});
    }
    if(ScopeEvidence::semanticHash(initial)!=basis.value("scratchInitialSemanticHash")||
       !initial.value("clips").toArray().isEmpty())return {};
    for(qsizetype i=entries.size();i>0;--i){
        if(Edit::replay(initial,entries.at(i-1).toObject().value("patch").toArray(),false)!=0)return {};
    }
    if(ScopeEvidence::semanticHash(initial)!=ScopeEvidence::semanticHash(scratch))return {};
    const auto scratchHash=hash(scratch),semantic=ScopeEvidence::semanticHash(scratch),commandHash=commandsHash(job);
    const auto observed=observations(db,job);QJsonObject observedRanges;
    for(auto v:observed){const auto o=v.toObject();observedRanges[o.value("assetId").toString()]=o.value("ranges");}
    // The actual current scoped record must exist for every observed range;
    // an orphaned ref/digest-shaped JSON value is not an observed source.
    if(observedRanges!=ProviderRebuild::recordRanges(job.value("providerRebuildScope").toObject(),job)||
       scratchHash.size()!=64||semantic.size()!=64||commandHash.size()!=64)return {};
    return {{"version",1},{"scratchId",id},{"revision",scratch.value("revision")},{"snapshotHash",scratchHash},
        {"semanticHash",semantic},{"commandsHash",commandHash},{"steps",ledger},{"nativePatches",patches},
        {"observedSources",observed}};
}

// Call after the *actual* public history record has been written in the
// same transaction, before deleting scratch; caller must roll back on {}.
inline QJsonObject receipt(const Store&db,const QJsonObject&job,const QJsonObject&basis,const QJsonObject&scratch,
                           const QJsonObject&before,const QJsonObject&after,const QJsonArray&patch){
    const auto id=job.value("id").toString(),pid=job.value("scope").toString();
    const auto history=db.history(pid,2,false),undo=db.undoEntries(pid,false,true);
    const auto h=history.isEmpty()?QJsonObject{}:history.first().toObject();
    const auto stamps=sourceStamps(after,true);
    if(!basisIdentity(job,basis)||scratch.isEmpty()||scratch.value("scratchId")!=id||
       before.value("id")!=pid||after.value("id")!=pid||
       hash(before)!=basis.value("beforeHash")||after.value("revision").toInteger(-1)!=before.value("revision").toInteger(-3)+1||
       stamps.isEmpty()||!exactPatch(before,after,patch)||undo.size()!=1||history.isEmpty()||h.value("actor")!="AI"||
       h.value("roundId")!=id||h.value("undone").toBool()||undo.first().toObject().value("seq")!=h.value("seq")||
       undo.first().toObject().value("patch")!=patch||
       (history.size()==1?QJsonValue(0):history.at(1).toObject().value("seq"))!=basis.value("historyHead")||
       hash(db.get("documents",pid))!=hash(after))return {};
    return {{"version",1},{"jobId",id},{"projectId",pid},{"turnId",job.value("messageId")},
        {"ownerHash",basis.value("ownerHash")},{"basisHash",hash(basis)},
        {"beforeRevision",before.value("revision")},{"afterRevision",after.value("revision")},
        {"beforeHash",hash(before)},{"afterHash",hash(after)},
        {"beforeSemanticHash",ScopeEvidence::semanticHash(before)},{"afterSemanticHash",ScopeEvidence::semanticHash(after)},
        {"publicHistorySeq",h.value("seq")},{"publicPatchHash",arrayHash(patch)},
        {"renderedStampHash",hash(stamps)},{"sourceStampMode",basis.value("sourceStampMode")},
        {"scratch",scratch},{"exportAllowed",job.value("wantsExport").toBool()}};
}

// A real publication is a retained current native save, not just a
// historical write. Reconstruct the original from the actual latest undo
// patch, then replay forwards and verify full document/order and sources.
inline bool current(const Store&db,const QJsonObject&job){
    const auto id=job.value("id").toString(),pid=job.value("projectId").toString();
    const auto basis=db.get(basisSpace,id),r=db.get(receiptSpace,id);
    const auto doc=db.get("documents",pid),owner=db.get("chat/"+pid,job.value("messageId").toString()),head=db.get("projects",pid);
    if(!published(job)||!job.value("timelineRebuildPublished").toBool()||!basisIdentity(job,basis)||pid!=job.value("scope")||
       !ProjectRoute::jobValid(db,job)||owner.value("role")!="user"||owner.value("id")!=job.value("messageId")||
       owner.value("text")!=job.value("prompt")||head.value("id")!=pid||head.value("revision")!=doc.value("revision")||
       !head.value("trashedAt").toString().isEmpty()||doc.value("internalTimelineDraft").toBool()||
       !db.get("documents",id).isEmpty()||!db.history(id,1,false).isEmpty()||!db.applied(appliedKey(id))||
       r.value("version")!=1||r.value("jobId")!=id||r.value("projectId")!=pid||r.value("turnId")!=job.value("messageId")||
       r.value("ownerHash")!=basis.value("ownerHash")||r.value("basisHash")!=hash(basis)||
       r.value("beforeRevision")!=basis.value("beforeRevision")||r.value("beforeHash")!=basis.value("beforeHash")||
       r.value("beforeSemanticHash")!=basis.value("beforeSemanticHash")||!sha(r.value("afterHash"))||
       r.value("afterRevision").toInteger(-1)!=r.value("beforeRevision").toInteger(-3)+1||
       r.value("afterRevision")!=doc.value("revision")||r.value("afterHash")!=hash(doc)||
       r.value("afterSemanticHash")!=ScopeEvidence::semanticHash(doc)||r.value("sourceStampMode")!=basis.value("sourceStampMode")||
       r.value("exportAllowed").toBool()!=job.value("wantsExport").toBool()||
       !sha(r.value("renderedStampHash"))||r.value("renderedStampHash")!=hash(sourceStamps(doc,true)))return false;
    const auto scratch=r.value("scratch").toObject();
    const auto steps=stepLedger(db,job,id);
    if(scratch.value("version")!=1||scratch.value("scratchId")!=id||!sha(scratch.value("snapshotHash"))||
       !sha(scratch.value("semanticHash"))||scratch.value("commandsHash")!=commandsHash(job)||
       steps.isEmpty()||scratch.value("steps")!=steps||scratch.value("observedSources")!=observations(db,job)||
       scratch.value("nativePatches").toArray().isEmpty()||
       scratch.value("revision").toInteger(-1)!=scratch.value("nativePatches").toArray().size())return false;
    const auto history=db.history(pid,2,false),undo=db.undoEntries(pid,false,true);
    const auto h=history.isEmpty()?QJsonObject{}:history.first().toObject();
    if(undo.size()!=1||history.isEmpty()||h.value("actor")!="AI"||h.value("roundId")!=id||h.value("undone").toBool()||
       h.value("seq")!=r.value("publicHistorySeq")||undo.first().toObject().value("seq")!=h.value("seq")||
       (history.size()==1?QJsonValue(0):history.at(1).toObject().value("seq"))!=basis.value("historyHead"))return false;
    const auto patch=undo.first().toObject().value("patch").toArray();
    if(patch.isEmpty()||r.value("publicPatchHash")!=arrayHash(patch))return false;
    auto before=doc;
    if(Edit::replay(before,patch,true)!=0)return false;
    before.insert("revision",basis.value("beforeRevision"));before.insert("updatedAt",basis.value("beforeUpdatedAt"));
    if(hash(before)!=basis.value("beforeHash")||ScopeEvidence::semanticHash(before)!=basis.value("beforeSemanticHash")||
       hash(sourceStamps(before,false))!=basis.value("importedStampHash"))return false;
    return Edit::replay(before,patch,false)==0&&ScopeEvidence::semanticHash(before)==ScopeEvidence::semanticHash(doc);

}
}
