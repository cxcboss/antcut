#pragma once
#include "core/store.h"
#include "core/analysisinput.h"
#include "scopeevidence.h"
#include "editplan.h"
#include <QRegularExpression>
#include <QJsonDocument>

// An explicit bare retry is new authorization to plan the preceding failed
// owner request, not authorization to replay any old command or receipt.
namespace RetryBinding {
inline QString styleHash(const QJsonObject&style){
    return ScopeEvidence::promptHash(QString::fromUtf8(QJsonDocument(style).toJson(QJsonDocument::Compact)));
}
inline bool bare(const QString&text){
    static const QRegularExpression re(QStringLiteral(R"(^(?:重试|再试一次|再试一遍|重新试一次|重试一下|重新执行刚才的任务|继续刚才失败的剪辑|retry)[。！!\s]*$)"),QRegularExpression::CaseInsensitiveOption);
    return re.match(text.trimmed()).hasMatch();
}
// Explicit continuation of editing, not a generic "continue" or future topic.
inline bool filmContinuation(const QString&text){
    static const QRegularExpression re(QStringLiteral(
        R"(^(?:你倒是剪(?:啊|呀)?|(?:(?:那就|请|帮我|现在|那你)?(?:继续|接着))(?:剪辑|剪)(?:吧|啊|呀)?|(?:就|请)?按(?:刚才|前面|之前|上面)(?:(?:的)?(?:需求|要求|方案))?继续(?:剪辑|剪))[。！!\s]*$)"));
    return re.match(text.trimmed()).hasMatch();
}
// Freeze the already studied current native assets, not an inferred source
// list from conversation. Existing contentId records and live media stat
// signatures must still match, and each required source interval is explicit.
inline QJsonObject studiedSources(const QJsonObject&job,const QJsonObject&doc,bool requireCurrentRanges){
    const auto ranges=job["analysisRanges"].toObject();
    if(ranges.isEmpty()||!job["failedLibraryAnalysis"].toArray().isEmpty()||(requireCurrentRanges&&requiredVideoRanges(job,doc)!=ranges))return {};
    QJsonObject result;
    for(auto it=ranges.constBegin();it!=ranges.constEnd();++it){
        QJsonObject asset,ref;
        for(auto v:doc["assets"].toArray()){
            auto a=v.toObject();if(a["id"]!=it.key())continue;
            if(!asset.isEmpty())return {};asset=a;
        }
        for(auto v:job["analysis"].toArray()){
            auto r=v.toObject();if(r["assetId"]!=it.key())continue;
            if(!ref.isEmpty())return {};ref=r;
        }
        const auto path=asset["path"].toString(),signature=analysisFileSignature(path);
        if(asset.isEmpty()||ref.isEmpty()||signature.isEmpty()||ref["path"]!=path||ref["signature"]!=signature||
            ref["sourceRanges"]!=it.value()||ref["contentId"].toString().size()!=64||
            ref["ref"].toString().isEmpty())return {};
        result[it.key()]=QJsonObject{{"signature",signature},{"contentId",ref["contentId"]},{"ranges",it.value()}};
    }
    return result;
}
inline bool latestOwnerRelation(const Store&db,const QString&project,const QString&current,const QString&prior){
    QStringList turns;const auto messages=db.latestMessages(project,32);
    for(qsizetype i=messages.size();i>0&&turns.size()<2;--i){
        auto row=messages.at(i-1).toObject();
        if(row["role"]=="user")turns.append(row["id"].toString());
    }
    return turns==QStringList{current,prior};
}
inline bool possiblePublicWrite(const Store&db,const QString&project,const QJsonObject&job){
    const auto id=job["id"].toString();
    if(id.isEmpty()||db.hasRoundEdits(project,id)||db.applied("creative/publish/"+id)||
        !db.get("creativePublicationReceipts",id).isEmpty()||job["outcomePartial"].toBool()||job["legacyUnconfirmedStep"].toBool())return true;
    // An isolated scratch action never writes the visible draft. For an
    // ordinary public operation, even an unverifiable old applied marker
    // must not authorize replay.
    if(!job["timelineRebuildPublished"].toBool()&&
        (job.contains("creativeIntentKey")||(job["timelineRebuildTarget"]==project&&job["projectId"]!=project)))return false;
    if(job["savedTimelineEdit"].toBool())return true;
    for(auto v:job["commands"].toArray()){
        const auto op=v.toObject();const auto sid=op["stepId"].toString();
        if(!sid.isEmpty()&&EditPlan::timelineCommand(op["type"].toString())&&
            (db.applied(id+"/"+sid)||db.applied("delta/"+project+"/"+id+"/"+sid)))return true;
    }
    return false;
}
inline bool valid(const Store&db,const QJsonObject&job){
    const auto b=job["retryBinding"].toObject();
    if(b.isEmpty())return true;
    const auto project=b["projectId"].toString(),priorId=b["sourceJobId"].toString(),priorTurn=b["sourceMessageId"].toString();
    if(project.isEmpty()||priorId.isEmpty()||priorTurn.isEmpty()||b["version"]!=1||
        job["scope"]!=project||job["messageId"]!=b["messageId"]||b["promptHash"]!=ScopeEvidence::promptHash(job["prompt"].toString()))return false;
    const auto currentOwner=db.get("chat/"+project,b["messageId"].toString()),priorOwner=db.get("chat/"+project,priorTurn),prior=db.get("jobs",priorId);
    const bool film=b["relation"]=="film_continue";
    if(currentOwner["role"]!="user"||!(film?filmContinuation(currentOwner["rawUserText"].toString()):bare(currentOwner["rawUserText"].toString()))||
        currentOwner["retryBinding"].toObject()!=b||
        priorOwner["role"]!="user"||priorOwner["text"]!=job["prompt"]||prior["messageId"]!=priorTurn||prior["scope"]!=project||
        !QStringList{"failed","cancelled"}.contains(prior["status"].toString())||possiblePublicWrite(db,project,prior)||
        b["styleHash"]!=styleHash(prior["style"].toObject()))return false;
    if(film||b["studiedSources"].isObject()){
        const auto priorProject=prior["timelineRebuildTarget"].toString(prior["projectId"].toString());
        const auto doc=db.get("documents",project);
        if(priorProject!=project||currentOwner["text"]!=job["prompt"]||prior["prompt"]!=job["prompt"]||prior["status"]!="failed"||!prior["sourceStudy"].toBool()||
            priorOwner["retryBinding"].isObject()||priorOwner["rawUserText"].isString()||prior["continuedFrom"].isString()||
            prior["retryBinding"].isObject()||!latestOwnerRelation(db,project,b["messageId"].toString(),priorTurn)||
            b["studiedSources"].toObject().isEmpty()||studiedSources(prior,doc,false)!=b["studiedSources"].toObject())return false;
    }
    if(job["guides"].toArray().isEmpty()&&job["acceptedGuides"].toArray().isEmpty()&&
        b["styleHash"]!=styleHash(job["style"].toObject()))return false;
    // Once our own new round has committed a real public edit, the initial
    // frozen snapshot has legitimately advanced. Each later provider plan
    // must instead bind its actual current document at request time.
    if(db.hasRoundEdits(project,job["id"].toString()))return true;
    const auto doc=db.get("documents",project);
    return !doc.isEmpty()&&doc["revision"]==b["revision"]&&b["snapshotHash"].toString().size()==64&&b["snapshotHash"]==ScopeEvidence::snapshotHash(doc);
}
}
