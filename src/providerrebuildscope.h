#pragma once

#include "common.h"
#include "scopeevidence.h"
#include "ownerroute.h"
#include "core/analysisinput.h"
#include "core/edits.h"
#include "core/store.h"

// Privacy-only proof for the existing isolated legacy rebuild. It grants no
// edit, import, publication, or export authority. The host's actual native
// scratch creation and current owner record remain prerequisites.
namespace ProviderRebuild {
struct Inputs { QJsonObject original, owner, publicHead, scratchHead; };

inline bool pending(const QJsonObject&job){
    return job.value("timelineRebuildTarget").isString()&&!job.contains("creativeIntentKey");
}
inline Inputs inputs(const Store&db,const QJsonObject&job){
    if(!pending(job))return {};
    const auto target=job.value("timelineRebuildTarget").toString();
    if(target.isEmpty()||target!=job.value("scope").toString())return {};
    return {db.get("documents",target),db.get("chat/"+target,job.value("messageId").toString()),
        db.get("projects",target),db.get("projects",job.value("id").toString())};
}

// Clearing is one present imperative on the current timeline, not a mention
// of clearing in narration, a quotation, a future task, or another project.
// Recut itself reuses the existing owner whole-film syntax. Native
// requestsTimelineRebuild must independently admit the *same* current turn.
inline bool clearCurrentTimeline(QString clause){
    clause=ClauseCertificate::speechHead(clause);
    static const QRegularExpression imperative(QStringLiteral(
        R"(^(?:(?:帮我|替我|给我|请你|请您|麻烦你|麻烦您)\s*)*(?:(?:清空|清理|清除|删除|删掉|去掉)(?:(?:当前|现有|原有|原来|本工程的|本项目的|全部|所有|整个)的?)*时间线(?:(?:里|中|上的|中的|的)?(?:全部|所有)?(?:内容|片段))?|(?:把|将)(?:(?:当前|现有|原有|本工程的|本项目的|整个)的?)*时间线(?:(?:里|中|上的|中的|的)?(?:全部|所有)?(?:内容|片段))?(?:全部|所有|整个)?(?:清空|清理|清除|删除|删掉|去掉))$)"));
    return imperative.match(clause).hasMatch();
}
inline bool ownerPurpose(const QString&prompt){
    const auto turn=ClauseCertificate::classify(prompt);
    if(!turn.complete)return false;
    bool clear=false,recut=false;
    using A=ClauseCertificate::Act;
    for(const auto&span:turn.spans){
        const auto text=ClauseCertificate::masked(prompt,span);
        if(span.act==A::Deferred||span.act==A::GlobalHold||span.act==A::QueryNow)return false;
        if(span.act==A::LocalHold){
            // Existing unrelated packaging/creation exclusions remain
            // intact. No reading/clearing restriction is silently ignored.
            if(OwnerRoute::noExport(text)||OwnerRoute::noAddition(text))continue;
            return false;
        }
        if((span.act==A::Unknown||span.act==A::EditNow)&&clearCurrentTimeline(text)){
            if(clear||recut)return false;clear=true;continue;
        }
        if((span.act==A::Unknown||span.act==A::EditNow)&&OwnerRoute::wholeForm(text)){
            if(!clear||recut)return false;recut=true;continue;
        }
        // A direct conjunctive clear+recut can remain one lexical clause.
        if(!clear&&!recut&&(span.act==A::Unknown||span.act==A::EditNow)){
            static const QRegularExpression connector(QStringLiteral(R"((?:并且|然后|接着|并|再))"));
            auto matches=connector.globalMatch(text);
            bool joined=false;
            while(matches.hasNext()){
                const auto m=matches.next();
                if(clearCurrentTimeline(text.left(m.capturedStart()))&&OwnerRoute::wholeForm(text.mid(m.capturedEnd()))){
                    clear=recut=joined=true;break;
                }
            }
            if(joined)continue;
        }
        // These are existing non-mechanical brief/length clauses only. A
        // separate operation or unrelated project cannot broaden the scope.
        if(OwnerRoute::creativeBrief(text)||OwnerRoute::wholeGuard(text))continue;
        return false;
    }
    return clear&&recut;
}

inline QJsonObject importedIdentity(const QJsonObject&asset){
    const auto id=asset.value("id").toString(),kind=asset.value("kind").toString();
    const auto path=asset.value("path").toString();
    if(id.isEmpty()||kind.isEmpty()||path.isEmpty()||!Edit::isImportedAsset(asset))return {};
    return {{"id",id},{"kind",kind},{"path",path},{"durationMs",asset.value("durationMs")},
        {"hasAudio",asset.value("hasAudio")}};
}
inline QJsonObject sourceDescriptor(const QJsonObject&asset){
    const auto identity=importedIdentity(asset);
    const auto kind=asset.value("kind").toString();
    if(identity.isEmpty()||(kind!="video"&&kind!="image"))return {};
    const auto duration=kind=="image"?3000:asset.value("durationMs").toInteger(-1);
    if(duration<=0)return {};
    const auto path=identity.value("path").toString();
    const QFileInfo file(path);
    auto out=identity;
    out["available"]=file.isFile();
    out["canonical"]=file.canonicalFilePath();
    out["signature"]=analysisFileSignature(path);
    out["ranges"]=QJsonArray{QJsonObject{{"startMs",0},{"endMs",duration}}};
    return out;
}
inline bool identities(const QJsonObject&doc,QJsonObject&imports,QJsonObject&sources){
    QSet<QString> seen;
    for(auto v:doc.value("assets").toArray()){
        const auto a=v.toObject();const auto id=a.value("id").toString();
        if(id.isEmpty()||seen.contains(id))return false;seen.insert(id);
        if(!Edit::isImportedAsset(a))continue;
        const auto identity=importedIdentity(a);if(identity.isEmpty())return false;
        imports[id]=identity;
        const auto source=sourceDescriptor(a);if(!source.isEmpty())sources[id]=source;
    }
    return true;
}
inline bool ownerCurrent(const QJsonObject&job,const QJsonObject&scratch,const Inputs&in){
    const auto id=job.value("id").toString(),target=job.value("timelineRebuildTarget").toString(),turn=job.value("messageId").toString();
    return pending(job)&&!id.isEmpty()&&!target.isEmpty()&&id!=target&&!turn.isEmpty()&&
        job.value("timelineRebuild").toBool()&&job.value("projectId")==id&&job.value("scope")==target&&
        !job.value("manager").toBool()&&!job.value("batch").toBool()&&!job.value("analysisOnly").toBool()&&
        !job.value("nameFromContent").toBool()&&job.value("sourceStudy").toBool()&&
        job.value("attachments").toArray().isEmpty()&&job.value("sourcePaths").toArray().isEmpty()&&
        job.value("guides").toArray().isEmpty()&&job.value("handling").toArray().isEmpty()&&job.value("acceptedGuides").toArray().isEmpty()&&
        scratch.value("id")==id&&scratch.value("internalTimelineDraft").toBool()&&in.scratchHead.isEmpty()&&
        in.original.value("id")==target&&!in.original.value("internalTimelineDraft").toBool()&&
        in.original.value("revision").isDouble()&&in.original.value("revision")==job.value("timelineRebuildBaseRevision")&&
        in.publicHead.value("id")==target&&in.publicHead.value("revision")==in.original.value("revision")&&
        in.publicHead.value("trashedAt").toString().isEmpty()&&
        in.owner.value("id")==turn&&in.owner.value("role")=="user"&&in.owner.value("text")==job.value("prompt")&&
        ownerPurpose(job.value("prompt").toString());
}
inline QJsonObject freeze(const QJsonObject&job,const QJsonObject&scratch,const Inputs&in,bool nativeCurrentMatched){
    if(!nativeCurrentMatched||!ownerCurrent(job,scratch,in)||scratch.value("revision").toInteger(-1)!=0||
       !scratch.value("clips").toArray().isEmpty())return {};
    QJsonObject imports,sources,draftImports,draftSources;
    if(!identities(in.original,imports,sources)||!identities(scratch,draftImports,draftSources)||
       imports!=draftImports||sources!=draftSources||sources.isEmpty())return {};
    bool anyAvailable=false;
    for(auto it=sources.constBegin();it!=sources.constEnd();++it)
        anyAvailable|=it.value().toObject().value("available").toBool();
    const auto snapshot=ScopeEvidence::snapshotHash(in.original);
    if(!anyAvailable||snapshot.size()!=64)return {};
    return {{"version",1},{"jobId",job.value("id")},{"target",in.original.value("id")},
        {"turnId",job.value("messageId")},{"ownerHash",ScopeEvidence::promptHash(job.value("prompt").toString())},
        {"originalRevision",in.original.value("revision")},{"originalHash",snapshot},
        {"imports",imports},{"sources",sources}};
}
inline QJsonObject current(const QJsonObject&job,const QJsonObject&scratch,const Inputs&in){
    const auto proof=job.value("providerRebuildScope").toObject();
    if(proof.value("version")!=1||!ownerCurrent(job,scratch,in)||
       proof.value("jobId")!=job.value("id")||proof.value("target")!=in.original.value("id")||
       proof.value("turnId")!=job.value("messageId")||
       proof.value("ownerHash")!=ScopeEvidence::promptHash(job.value("prompt").toString())||
       proof.value("originalRevision")!=in.original.value("revision")||
       proof.value("originalHash").toString().size()!=64||proof.value("originalHash")!=ScopeEvidence::snapshotHash(in.original))return {};
    QJsonObject imports,sources,draftImports,draftSources;
    if(!identities(in.original,imports,sources)||!identities(scratch,draftImports,draftSources)||
       imports!=proof.value("imports")||sources!=proof.value("sources")||sources.isEmpty())return {};
    // Native-generated output is not a new source. Every surviving imported
    // scratch row must be one of the original project's frozen identities.
    for(auto it=draftImports.constBegin();it!=draftImports.constEnd();++it)
        if(imports.value(it.key())!=it.value())return {};
    for(auto it=draftSources.constBegin();it!=draftSources.constEnd();++it)
        if(sources.value(it.key())!=it.value())return {};
    return proof;
}
inline QJsonObject current(const Store&db,const QJsonObject&job,const QJsonObject&scratch){
    return current(job,scratch,inputs(db,job));
}
inline bool sourceRange(const QJsonObject&proof,const QString&aid,const QJsonArray&ranges,
                        const QString&path,const QString&signature,const QString&digest){
    const auto d=proof.value("sources").toObject().value(aid).toObject();
    static const QRegularExpression sha(QStringLiteral("^[a-f0-9]{64}$"));
    if(d.isEmpty()||ranges.isEmpty()||!d.value("available").toBool()||d.value("path")!=path||
       d.value("canonical")!=QFileInfo(path).canonicalFilePath()||signature.isEmpty()||
       d.value("signature")!=signature||analysisFileSignature(path)!=signature||!sha.match(digest).hasMatch())return false;
    const auto allowed=d.value("ranges").toArray();
    for(auto v:ranges){
        const auto r=v.toObject();const auto a=r.value("startMs").toInteger(-1),b=r.value("endMs").toInteger(-1);
        if(a<0||b<=a)return false;
        bool bound=false;
        for(auto x:allowed){const auto w=x.toObject();bound|=w.value("startMs").toInteger(-1)<=a&&b<=w.value("endMs").toInteger(-1);}
        if(!bound)return false;
    }
    return true;
}
inline bool record(const QJsonObject&proof,const QJsonObject&entry){
    const auto digest=entry.value("contentId").toString(),ref=entry.value("ref").toString();
    static const QRegularExpression sha(QStringLiteral("^[a-f0-9]{64}$"));
    return ref.startsWith(digest+"/")&&sha.match(ref.mid(digest.size()+1)).hasMatch()&&
        sourceRange(proof,entry.value("assetId").toString(),entry.value("sourceRanges").toArray(),
            entry.value("path").toString(),entry.value("signature").toString(),digest);
}
inline QJsonObject recordRanges(const QJsonObject&proof,const QJsonObject&job){
    QJsonObject out;QSet<QString> seen;
    for(auto v:job.value("analysis").toArray()){
        const auto entry=v.toObject();const auto aid=entry.value("assetId").toString();
        if(!record(proof,entry))continue;
        if(seen.contains(aid)){out.remove(aid);continue;}
        seen.insert(aid);out[aid]=entry.value("sourceRanges");
    }
    return out;
}
}
