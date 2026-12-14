#pragma once

#include "core/store.h"
#include "scopeevidence.h"
#include <QRegularExpression>
#include <QSet>

// Current workspace history belongs to the person in this native UI. This
// is a read-only local route; it is never a provider's memory lookup, a
// workspace selector, or authority to reinterpret an old edit.
namespace LocalConversationHistory {
enum class Kind { None, Summary, Search, Continue, Ambiguous };
struct Request { Kind kind=Kind::None; QString literal; };
inline Request parse(QString text){
    text=text.trimmed();
    const QString lead=QStringLiteral(R"((?:(?:请你|请您|请|帮我|麻烦你|麻烦|先|只|仅)\s*)*)");
    const QString current=QStringLiteral(R"((?:本|当前|这个|现在的)(?:项目|工程|草稿)(?:的)?)");
    const QString verb=QStringLiteral(R"((?:查看|查询|查一下|查下|看看|看一下|看下|回顾|汇总|列出|统计))");
    const QString object=QStringLiteral(R"((?:历史(?:记录)?|会话(?:历史|记录)?|对话(?:历史|记录)?|(?:剪辑|编辑|修改)记录))");
    const auto base=lead+verb+QStringLiteral("\\s*")+current+QStringLiteral("\\s*")+object;
    const QString end=QStringLiteral(R"(\s*[。？?！!]?\s*$)");
    if(QRegularExpression("^"+base+end).match(text).hasMatch())return {Kind::Summary,{}};
    const auto search=QRegularExpression("^"+base+QStringLiteral(
        R"RX(\s*[,，]?\s*(?:查找|搜索|是否包含|包含)\s*(?:「([^」\r\n]{1,80})」|『([^』\r\n]{1,80})』|“([^”\r\n]{1,80})”|"([^"\r\n]{1,80})"))RX")+end).match(text);
    if(search.hasMatch()){
        for(int i=1;i<=4;++i)if(!search.captured(i).trimmed().isEmpty())return {Kind::Search,search.captured(i)};
        return {Kind::Ambiguous,{}};
    }
    const auto cont=lead+QStringLiteral(R"((?:继续|接着)\s*)")+current+QStringLiteral(R"(\s*(?:会话|对话))");
    if(QRegularExpression("^"+cont+end).match(text).hasMatch())return {Kind::Continue,{}};
    // Only a whole anchored local history request is admitted. An unknown
    // residual cannot trigger broader remote consultation or authorize a
    // different action. A separately expressed continuation edit does not
    // enter this history route unless it explicitly begins with this noun.
    if(QRegularExpression("^"+base).match(text).hasMatch()||
       QRegularExpression("^"+cont+QStringLiteral(R"(\s*[,，；;。])")).match(text).hasMatch())return {Kind::Ambiguous,{}};
    return {};
}
inline bool current(const Store& db,const QString& pid){
    if(pid.isEmpty()||pid=="home")return false;
    const auto p=db.get("projects",pid),d=db.get("documents",pid);
    return p.value("id")==pid&&d.value("id")==pid&&p.value("trashedAt").toString().isEmpty()&&!d.isEmpty();
}
inline bool ownerMessage(const QJsonObject& row){
    return row.value("role")=="user"&&row.value("status")=="done"&&row.value("text").isString()&&
        !row.value("credentialSetup").toBool()&&!row.value("retryBinding").isObject()&&
        row.value("attachments").toArray().isEmpty()&&!row.value("rawUserText").isString();
}
inline QString category(const QString& label){
    static const QSet<QString> allowed{"导入素材","添加素材到时间线","连续编排主轨镜头","添加片段","修剪片段",
        "删除片段","分割片段","移动片段","调整音量","编辑字幕","添加字幕","添加音乐","添加音效","更换配音",
        "字幕朗读","分离音频","调整画面","调整画面色彩","常规变速","音频淡入淡出","设置淡入淡出","添加贴纸",
        "调整贴纸","插入动效片段","用原片重剪时间线","应用待确认剪辑方案","启用片段","停用片段"};
    return allowed.contains(label)?label:QStringLiteral("其他编辑");
}
inline QString answer(const Store& db,const QString&pid,const Request& r){
    if(!current(db,pid)||(r.kind!=Kind::Summary&&r.kind!=Kind::Search))return {};
    // Fixed bounded window; do not imply complete archival coverage.
    const auto messages=db.latestMessages(pid,32),edits=db.history(pid,20,false);
    int users=0,assistants=0,matched=0,undone=0;
    for(auto v:messages){const auto row=v.toObject();
        if(ownerMessage(row)){++users;if(r.kind==Kind::Search&&parse(row.value("text").toString()).kind==Kind::None&&row.value("text").toString().contains(r.literal,Qt::CaseSensitive))++matched;}
        else if(row.value("role")=="assistant"&&row.value("status")=="done")++assistants;
    }
    if(r.kind==Kind::Search)return QStringLiteral("本项目最近32条消息中，有%1条已完成的用户消息匹配。").arg(matched);
    QStringList actions;
    for(auto v:edits){const auto row=v.toObject();const bool removed=row.value("undone").toBool();undone+=removed;
        if(actions.size()<5)actions.append(category(row.value("label").toString())+
            (removed?QStringLiteral("（已撤销）"):QStringLiteral("（已记录）")));
    }
    QString result=QStringLiteral("本项目最近32条消息中，用户%1条、回复%2条。最近20项编辑中记录%3项，撤销%4项。")
        .arg(users).arg(assistants).arg(edits.size()).arg(undone);
    if(!actions.isEmpty())result+=QStringLiteral("\n最近编辑（从新到旧）：")+actions.join(QStringLiteral("、"))+QStringLiteral("。");
    return result;
}
// Only the exact host terminal from a complete local summary may be
// crossed by an independently explicit *past edit* locator. Never skip
// search/clarification/continue or any generic pronoun, receipt or write.
inline bool targetFreeSummary(const Store&db,const QString&pid,const QJsonObject&owner,const QJsonObject&job){
    const auto id=job.value("id").toString(),mid=owner.value("id").toString();
    if(id.isEmpty()||mid.isEmpty()||job.value("scope")!=pid||job.value("projectId")!=pid||job.value("messageId")!=mid||
       job.value("prompt")!=owner.value("text")||!ownerMessage(owner)||parse(owner.value("text").toString()).kind!=Kind::Summary||
       job.value("status")!="completed"||job.value("stage")!="dialogue_answer"||job.value("localConversationHistory")!="summary"||
       !job.value("commands").toArray().isEmpty()||job.value("savedTimelineEdit").toBool()||job.value("outcomePartial").toBool()||
       !db.applied("dialogue-terminal/"+id)||db.hasRoundEdits(pid,id))return false;
    const auto reply=db.get("chat/"+pid,"dialogue/"+id);
    return reply.value("role")=="assistant"&&reply.value("status")=="done"&&reply.value("terminalKind")=="answer"&&
        reply.value("jobId")==id&&reply.value("replyTo")==mid&&reply.value("text")==job.value("reply");
}
}
