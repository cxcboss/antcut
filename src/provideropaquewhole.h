#pragma once
#include "provideropaquefinite.h"

// Only the independently bound empty creative whole route. No generic alias
// resolver, raw-ID fallback, or persisted mapping enters this transaction.
namespace ProviderOpaqueWhole {
inline bool enabled(){return qEnvironmentVariableIntValue("ANTCUT_OPAQUE_WHOLE_ENABLE")==1;}
struct Grant {
    QString project, job, turn, owner, snapshot;
    QJsonObject proof,spec;
    QHash<QString,QString> native;
    quint64 epoch=0;
    bool consumed=false;
};
struct Dispatch {Grant grant;ProviderRequest::Result wire;};
inline Dispatch prepare(Store&db,const QJsonObject&request,const ProviderRequest::Context&ctx,quint64 epoch){
    const auto &j=ctx.job,&d=ctx.document;
    const auto deny=[](){return Dispatch{{},{{},QStringLiteral("当前素材方案待核对。")}};};
    const auto spec=ProviderWholeScope::nativeConstraints(db,j,d);
    if(!ctx.ownerProjectVerified||!ProviderWholeScope::emptyCreative(j)||spec.value("emptyCreativeV2")!=true||
       SourceUnderstandingPlanProof::marked(db,j)||j.value("stage")!="plan"||j.value("scope")!=d.value("id")||
       j.value("projectId")!=d.value("id")||j.value("prompt")!=request.value("prompt")||
       !j.value("commands").toArray().isEmpty()||j.value("index").toInt()!=0||j.value("wantsExport").toBool()||
       j.contains("typedIntentKey")||j.contains("creativeIntentKey")||j.value("manager").toBool()||
       j.value("reviewRevision").isObject()||j.value("retryBinding").isObject()||j.value("checkingCompletion").toBool())return deny();
    auto wire=ProviderRequest::project(request,ctx);
    if(!wire)return {{},wire};
    auto payload=QJsonDocument::fromJson(wire.envelope.value("payloadJson").toString().toUtf8()).object();
    auto project=payload.value("project").toObject();
    Grant g{d.value("id").toString(),j.value("id").toString(),j.value("messageId").toString(),j.value("prompt").toString(),
        ScopeEvidence::snapshotHash(d),ctx.wholeScope,spec,{},epoch,false};
    if(g.snapshot.size()!=64||g.project.isEmpty()||g.job.isEmpty()||g.turn.isEmpty()||
       ProviderWholeScope::current(db,j,d)!=g.proof||db.hasRoundEdits(g.project,g.job))return deny();
    QHash<QString,QString> aliases;
    QJsonArray assets,observations;
    const auto sources=g.proof.value("sources").toObject();
    for(auto v:project.value("assets").toArray()){
        auto row=v.toObject();const auto id=row.value("id").toString();
        if(id.isEmpty()||!sources.contains(id)||aliases.contains(id))return deny();
        const auto alias=ProviderOpaqueFinite::randomAlias(QChar('A'));
        if(g.native.contains(alias))return deny();
        aliases[id]=alias;g.native[alias]=id;
        row["id"]=alias;row["editRef"]=alias;assets.append(row);
    }
    QSet<QString> seen;
    for(auto v:payload.value("analysis").toArray()){
        auto row=v.toObject();const auto id=row.value("assetId").toString();
        if(!aliases.contains(id)||seen.contains(id))return deny();
        seen.insert(id);row["assetId"]=aliases.value(id);
        // Provenance checked on the persisted source before serialization.
        // Do not expose connection/provider names or arbitrary free-form tone.
        auto data=row.value("analysis").toObject();
        data.remove("source");
        // Only a fixed provenance category, never connection/provider names.
        data["source"]="native_sampled_visual_candidate";
        QJsonArray pieces;
        for(auto z:data.value("segments").toArray()){
            auto piece=z.toObject();
            if(!NativeVisualEvidence::knownTone(piece.value("tone").toString()))piece.remove("tone");
            auto description=piece.value("description").toString();
            // Provider-generated visual prose is not metadata authority.
            // If it includes a local asset label, discard that prose while
            // retaining real native measured color and sample times.
            for(auto av:d.value("assets").toArray()){
                const auto a=av.toObject();
                const auto name=a.value("name").toString(),filename=QFileInfo(a.value("path").toString()).fileName();
                if((name.size()>=4&&description.contains(name,Qt::CaseInsensitive))||
                   (filename.size()>=4&&description.contains(filename,Qt::CaseInsensitive))){
                    description.clear();break;
                }
            }
            if(description.isEmpty())piece.remove("description");
            pieces.append(piece);
        }
        data["segments"]=pieces;row["analysis"]=data;observations.append(row);
    }
    if(aliases.size()!=sources.size()||seen.size()!=aliases.size()||aliases.isEmpty())return deny();
    project["id"]=ProviderOpaqueFinite::randomAlias(QChar('P'));project["assets"]=assets;
    payload["project"]=project;payload["analysis"]=observations;
    // User's unrelated literal UUID remains legitimate, but native IDs,
    // paths, hashes, and peer data are not emitted from local state.
    if(ProviderOpaqueFinite::containsPrivateIdentity(payload,d)||g.owner.contains(g.turn)||g.owner.contains(g.job))return deny();
    return {g,ProviderRequest::envelope(payload)};
}
inline bool resolve(Store&db,Grant&g,const QJsonObject&j,const QJsonObject&d,quint64 epoch,
                    const QJsonArray&candidate,QJsonArray&resolved){
    resolved={};
    if(g.consumed)return false;g.consumed=true;
    if(g.native.isEmpty()||g.epoch!=epoch||j.value("id")!=g.job||j.value("messageId")!=g.turn||j.value("prompt")!=g.owner||
       j.value("scope")!=g.project||j.value("projectId")!=g.project||j.value("stage")!="plan"||
       ScopeEvidence::snapshotHash(d)!=g.snapshot||db.hasRoundEdits(g.project,g.job)||
       ProviderWholeScope::current(db,j,d)!=g.proof||ProviderWholeScope::nativeConstraints(db,j,d)!=g.spec||
       candidate.size()!=1||!candidate.first().isObject())return false;
    auto c=candidate.first().toObject();
    if(c.size()!=2||c.value("type")!="assembleVideo"||!c.value("segments").isArray())return false;
    auto raw=c.value("segments").toArray();QJsonArray segments;
    if(raw.isEmpty()||raw.size()>120)return false;
    for(auto v:raw){
        auto s=v.toObject();const auto id=s.value("assetId").toString();
        const auto a=s.value("inMs").toInteger(-1),n=s.value("durationMs").toInteger(-1);
        if(!v.isObject()||s.size()!=3||!g.native.contains(id)||a<0||n<=0||n>std::numeric_limits<qint32>::max()||a>std::numeric_limits<qint32>::max()-n)return false;
        s["assetId"]=g.native.value(id);segments.append(s);
    }
    c["segments"]=segments;
    if(!WholePurpose::selectedStyleCommand(g.spec,c))return false;
    resolved.append(c);return true;
}
}
