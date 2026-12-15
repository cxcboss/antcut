#pragma once
#include "providerrequest.h"
#include <QUuid>

// The grant is private host state, captured by value in the one live worker
// callback. Never store it in the provider request or expose its digest to the
// model. It grants no new operation; LegacyScoped still validates and commits.
namespace ProviderOpaqueFinite {
struct Grant {
    QJsonObject binding, nativeCommand;
    QString projectId, messageId, jobId, owner, alias, assetAlias, assetId;
    QString snapshot;
    quint64 epoch=0;
    bool consumed=false;
    bool valid() const {return !nativeCommand.isEmpty()&&!alias.isEmpty()&&snapshot.size()==64;}
};
struct Dispatch { Grant grant; ProviderRequest::Result wire; };

inline QString randomAlias(QChar prefix){
    return QString(prefix)+QUuid::createUuid().toString(QUuid::Id128).toUpper();
}
inline QString orderedAlias(const QJsonArray &rows,const QString &id,QChar prefix){
    QSet<QString> seen;QString alias;
    for(qsizetype i=0;i<rows.size();++i){
        const auto k=rows.at(i).toObject().value("id").toString();
        if(k.isEmpty()||seen.contains(k))return {};
        seen.insert(k);if(k==id)alias=randomAlias(prefix);
    }
    return alias;
}
inline bool containsPrivateIdentity(const QJsonValue &value,const QJsonObject &doc){
    QSet<QString> identities;
    identities.insert(doc.value("id").toString());
    for(auto key:{"assets","clips"})for(auto v:doc.value(key).toArray())
        for(auto field:{"id","assetId","videoLane","paragraphVoiceId","voiceClipId","captionClipId",
                        "separatedFrom","transcribedFrom","pairId","contentId","contentSignature"})
            identities.insert(v.toObject().value(field).toString());
    for(auto v:doc.value("assets").toArray())for(auto k:{"path","sourcePath","proxyPath","filePath"})
        identities.insert(v.toObject().value(k).toString());
    identities.remove(QString{});
    const auto sensitive=[&](const QString&s){
        if(ProviderRequest::privateText(s))return true;
        for(const auto &id:identities)
            if(s==id||(id.size()>=8&&s.contains(id,Qt::CaseInsensitive)))return true;
        return false;
    };
    // Inspect keys as well as string values. Never search serialized JSON,
    // where escaping can disguise the actual path/identifier.
    QList<QJsonValue> todo{value};
    while(!todo.isEmpty()){
        const auto v=todo.takeLast();
        if(v.isString()&&sensitive(v.toString()))return true;
        if(v.isObject()){
            const auto object=v.toObject();
            for(auto i=object.begin();i!=object.end();++i){
                if(sensitive(i.key()))return true;
                todo.append(i.value());
            }
        }
        if(v.isArray())for(auto child:v.toArray())todo.append(child);
    }
    return false;
}
inline Dispatch prepare(const QJsonObject &request,const ProviderRequest::Context &ctx,quint64 epoch){
    const auto &job=ctx.job;const auto &doc=ctx.document;
    const auto binding=job.value("scopeAtSend").toObject();
    const auto cmd=binding.value("exactLegacyPlan").toObject().value("command").toObject();
    const auto owner=request.value("prompt").toString(),pid=doc.value("id").toString();
    const auto mid=job.value("messageId").toString(),jid=job.value("id").toString();
    const auto deny=[](){return Dispatch{{},{{},QStringLiteral("当前精确编辑范围待核对。")}};};
    if(!ctx.ownerProjectVerified||!ctx.currentBinding||!doc.value("revision").isDouble()||request.value("project").toObject().value("revision")!=doc.value("revision")||!binding.value("exactLegacyRequired").toBool()||
       !QStringList{"trim","split","volume","setFade","subtitle","remove"}.contains(cmd.value("type").toString())||
       pid.isEmpty()||mid.isEmpty()||jid.isEmpty()||job.value("projectId")!=pid||job.value("scope")!=pid||
       request.value("project").toObject().value("id")!=pid||job.value("prompt")!=owner||
       job.value("stage")!="plan"||request.value("executionMode").toString("plan")!="plan"||
       job.value("checkingCompletion").toBool()||job.contains("creativeIntentKey")||job.contains("typedIntentKey")||
       job.value("reviewRevision").isObject()||job.value("retryBinding").isObject()||job.value("executionFeedback").isObject()||
       job.value("manager").toBool()||job.value("batch").toBool()||job.value("wantsExport").toBool()||
       !job.value("commands").toArray().isEmpty()||!job.value("attachments").toArray().isEmpty()||
       !job.value("sourcePaths").toArray().isEmpty()||!request.value("guidance").toArray().isEmpty()||
       !ScopeEvidence::matches(binding,pid,mid,owner,doc)||!LegacyScoped::beforeMatches(binding,doc,owner))return deny();
    const auto cid=cmd.value("clipId").toString();const auto row=ScopeEvidence::referenceRow(doc,cid);
    const auto alias=orderedAlias(doc.value("clips").toArray(),cid,QChar('C'));
    if(row.isEmpty()||alias.isEmpty()||owner.isEmpty()||owner.size()>20000)return deny();
    const auto aid=row.value("assetId").toString();
    QString aAlias;QJsonArray assets;
    if(!aid.isEmpty()){
        aAlias=orderedAlias(doc.value("assets").toArray(),aid,QChar('A'));
        if(aAlias.isEmpty())return deny();
        for(auto v:doc.value("assets").toArray())if(v.toObject().value("id")==aid){
            const auto av=v.toObject();QJsonObject a;
            if(QStringList{"video","audio","image"}.contains(av.value("kind").toString()))a["kind"]=av.value("kind");
            if(av.value("durationMs").isDouble()&&std::isfinite(av.value("durationMs").toDouble()))a["durationMs"]=av.value("durationMs");
            if(av.value("hasAudio").isBool())a["hasAudio"]=av.value("hasAudio");
            a["id"]=aAlias;a["editRef"]=aAlias;assets.append(a);
        }
        if(assets.size()!=1)return deny();
    }
    QJsonObject c;
    if(!QStringList{"video","audio","voice","subtitle","sticker"}.contains(row.value("track").toString()))return deny();
    c["track"]=row.value("track");
    for(auto k:{"startMs","inMs","durationMs","sourceDurationMs","speed","volume","fadeInMs","fadeOutMs"})
        if(row.value(k).isDouble()&&std::isfinite(row.value(k).toDouble()))c[k]=row.value(k);
    const auto manual = ctx.manualFields.value(cid).toArray();
    if (!manual.isEmpty()) c["manualFields"] = manual;
    c["id"]=alias;c["editRef"]=alias;if(!aAlias.isEmpty())c["assetId"]=aAlias;
    const QJsonObject project{{"id",randomAlias(QChar('P'))},{"clips",QJsonArray{c}},{"assets",assets}};
    const QJsonObject payload{{"prompt",owner},{"project",project},{"executionMode","plan"},{"requiresTimelineEdit",true}};
    if(containsPrivateIdentity(payload,doc)||owner.contains(mid)||owner.contains(jid))return deny();
    Grant g{binding,cmd,pid,mid,jid,owner,alias,aAlias,aid,ScopeEvidence::snapshotHash(doc),epoch,false};
    if(!g.valid())return deny();
    return {g,ProviderRequest::envelope(payload)};
}

// This reads the fresh actual job and document BEFORE any general resolver,
// native validation, derived command production or persistence can run.
// An absent or empty candidate never creates native edit authority.
inline bool resolve(Grant&g,const QJsonObject &job,const QJsonObject &doc,quint64 epoch,
                    const QJsonArray &candidate,QJsonArray &resolved){
    resolved={};
    if(g.consumed)return false;
    g.consumed=true;
    if(!g.valid()||epoch!=g.epoch||job.value("stage")!="plan"||job.value("id")!=g.jobId||job.value("messageId")!=g.messageId||
       job.value("scope")!=g.projectId||job.value("projectId")!=g.projectId||job.value("prompt")!=g.owner||
       job.value("scopeAtSend")!=g.binding||ScopeEvidence::snapshotHash(doc)!=g.snapshot||
       !ScopeEvidence::matches(g.binding,g.projectId,g.messageId,g.owner,doc)||
       !LegacyScoped::beforeMatches(g.binding,doc,g.owner))return false;
    if(candidate.isEmpty())return false;
    if(candidate.size()!=1||!candidate.first().isObject())return false;
    auto command=candidate.first().toObject();
    if(command.value("clipId")!=g.alias||command.value("type")!=g.nativeCommand.value("type"))return false;
    // Disallow nested identity-bearing extras even if a subsequent generic
    // normalizer would erase them. Exact native fields only.
    for(auto i=command.begin();i!=command.end();++i)
        if(!g.nativeCommand.contains(i.key())||i.value().type()!=g.nativeCommand.value(i.key()).type())return false;
    command["clipId"]=g.nativeCommand.value("clipId");
    if(!LegacyScoped::candidateMatches(command,g.nativeCommand,doc))return false;
    resolved.append(command);return true;
}
}
