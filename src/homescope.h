#pragma once

#include "common.h"
#include "clausecertificate.h"
#include "derivedaudioauthority.h"
#include "ownerroute.h"
#include "core/store.h"
#include "core/managercontext.h"
#include "providerrequest.h"
#include "homebatchlocal.h"
#include <QSet>
#include <QMap>

// Home certificates are stored natively, never in provider JSON. They bind
// a single actual Home user turn to the inputs and locally resolved scope.
// An older queued job cannot acquire new authority from a model answer.
namespace HomeScope {
inline QJsonObject freeze(const QJsonObject &job, const QJsonObject &owner, const QJsonArray &focus) {
    if (owner.value("id")!=job.value("messageId") || owner.value("role")!="user" ||
        owner.value("text")!=job.value("prompt") ||
        owner.value("attachments").toArray()!=job.value("attachments").toArray()||
        !owner.value("homeScopeAtSend").isObject()||owner.value("homeScopeAtSend")!=job.value("homeScopeAtSend")) return {};
    QJsonObject result{{"version",1},{"jobId",job.value("id")},{"turnId",owner.value("id")},
        {"ownerText",owner.value("text")},{"attachments",job.value("attachments").toArray()},
        {"sourcePaths",job.value("sourcePaths").toArray()},{"focus",focus},
        {"connectionId",job.value("connectionId")},{"model",job.value("requestedModel")},
        {"editorConnectionId",job.value("editorConnectionId")},{"editorModel",job.value("editorModel")},
        {"organization",job.value("homeOrganizationBasis").toArray()},{"revisions",job.value("homeScopeRevisions").toObject()},
        {"sendScope",job.value("homeScopeAtSend")}};
    if(job.value("homeScopeAtSend").toObject().contains("localDirectoryBatch"))
        result["directoryProof"]=job.value("homeDirectoryProof");
    return result;
}
inline bool ownerCurrent(const Store &db,const QJsonObject &job) {
    if(job.value("scope")!="home"||!job.value("manager").toBool()) return false;
    const auto basis=job.value("homeScopeBasis").toObject();
    const auto owner=db.get("chat/home",job.value("messageId").toString());
    if(basis.isEmpty()||owner.isEmpty()||owner.value("status")=="stopped"||owner.value("status")=="error")return false;
    return freeze(job,owner,basis.value("focus").toArray())==basis;
}
inline QJsonObject projectRevisions(const Store&db,const QJsonArray&focus){
    QJsonObject revisions;
    for(auto v:focus){const auto id=v.toObject().value("id").toString();revisions[id]=db.get("documents",id).value("revision");}
    return revisions;
}
inline bool revisionsCurrent(const Store&db,const QJsonObject&job){
    const auto basis=job.value("homeScopeBasis").toObject();
    return job.value("homeScopeRevisions").isObject()&&projectRevisions(db,basis.value("focus").toArray())==job.value("homeScopeRevisions").toObject();
}
inline bool focusCurrent(const Store &db,const QJsonArray &focus,bool allowTrashed=false) {
    QSet<QString> ids;
    for(auto v:focus){
        const auto row=v.toObject();const auto id=row.value("id").toString();
        if(id.isEmpty()||ids.contains(id)) return false;
        ids.insert(id);
        const auto p=db.get("projects",id),d=db.get("documents",id);
        if(p.value("id")!=id||d.value("id")!=id||
            (!allowTrashed&&!p.value("trashedAt").toString().isEmpty())||
            p.value("name")!=row.value("name")||p.value("folderId")!=row.value("folderId"))return false;
    }
    return true;
}
inline QJsonArray unfiled(const Store &db){
    QMap<QString,QJsonObject> sorted;
    for(auto v:db.list("projects")){
        const auto p=v.toObject();const auto id=p.value("id").toString();
        if(id.isEmpty()||!p.value("trashedAt").toString().isEmpty()||!p.value("folderId").toString().isEmpty())continue;
        const auto d=db.get("documents",id);
        if(d.value("id")!=id)continue;
        sorted[id]=QJsonObject{{"id",id},{"name",p.value("name")},{"revision",d.value("revision")}};
    }
    QJsonArray out;for(const auto &row:sorted)out.append(row);
    return out;
}
inline bool unfiledCurrent(const Store&db,const QJsonObject&job){
    return job.value("homeOrganizationBasis").isArray()&&unfiled(db)==job.value("homeOrganizationBasis").toArray();
}
inline bool containsProject(const QJsonArray &focus,const QString&id){
    for(auto v:focus)if(v.toObject().value("id")==id)return true;
    return false;
}
// The existing resolver may look back for UI continuity. A write/read
// scope is authorized only by current attachments/name, or the immediately
// preceding actually bound interaction and an explicit current reference.
// Old unbound records stay readable locally, but do not mint a target.
inline bool focusProven(const Store&db,const QJsonObject&job,const QJsonArray&focus){
    if(focus.isEmpty())return true;
    const auto prompt=job.value("prompt").toString();
    const auto attachments=job.value("attachments").toArray();
    QJsonArray previous;
    qsizetype before=0;
    const auto history=db.chatContext("home",job.value("messageId").toString(),{},2,before);
    for(qsizetype i=before;i>0;--i){
        const auto prior=history.at(i-1).toObject();
        if(prior.value("role")!="user"||prior.value("credentialSetup").toBool())continue;
        if(prior.value("status")!="done")break;
        for(auto v:db.jobsForMessages({prior.value("id").toString()})){
            const auto head=v.toObject();
            if(!head.value("manager").toBool()||head.value("scope")!="home")continue;
            const auto old=db.get("jobs",head.value("id").toString());
            if((old.value("status")=="completed"||old.value("status")=="awaiting_input")&&ownerCurrent(db,old)){
                previous=old.value("homeScopeBasis").toObject().value("focus").toArray();break;
            }
        }
        break;
    }
    const bool refers=containsAny(prompt,{"这个","那个","这些","那些","它","其","前一个","后一个","最后一个","刚才",
        "第一个","第二个","第三个","第四个","第五个","全部","这些都","都要","继续"});
    for(auto v:focus){
        const auto row=v.toObject();const auto pid=row.value("id").toString();
        bool allowed=false;
        for(auto item:attachments){
            const auto a=item.toObject();
            if(a.value("role")=="reference")continue;
            allowed|=(a.value("kind")=="project"&&a.value("projectId")==pid)||
                (a.value("kind")=="folder"&&!a.value("folderId").toString().isEmpty()&&a.value("folderId")==row.value("folderId"));
        }
        const auto name=row.value("name").toString();
        if(!name.isEmpty()&&(prompt.contains(name)||prompt.contains(pid)))allowed=true;
        if(name=="未命名项目"&&containsAny(prompt,{"未命名的项目","未命名草稿","未命名的草稿"}))allowed=true;
        for(auto v:previous){
            const auto old=v.toObject();const auto oldName=old.value("name").toString();
            if(old.value("id")==pid&&(refers||(!oldName.isEmpty()&&prompt.contains(oldName))))allowed=true;
        }
        if(!allowed)return false;
    }
    return true;
}
inline bool allNormal(const QString &p){
    static const QRegularExpression all(QStringLiteral(R"((?:全部|所有|每个|整个)(?:的)?(?:正常|未删除|有效)?(?:的)?(?:项目|草稿)|(?:项目库|草稿库)(?:中的)?(?:全部|所有))"));
    const auto turn=ClauseCertificate::classify(p);
    if(!turn.complete)return false;
    for(auto span:turn.spans)if(all.match(ClauseCertificate::masked(p,span)).hasMatch())return true;
    return false;
}
inline bool explicitPlural(const QString &p,const QJsonArray &attachments){
    return allNormal(p)||containsAny(p,{"这些","这几个","这两","这三","这四","这五","它们","全部","所有","每个","分别","都"})||
        (attachments.size()==1&&attachments.first().toObject().value("kind")=="folder");
}
inline bool negated(const QString &p,const QString &action){
    const QRegularExpression negative(QStringLiteral("(?:不要|不用|无需|先不|暂不|禁止|取消|停止|别|不必)[^，。；！？,;!?]{0,12}(?:")+action+QStringLiteral(")"));
    return negative.match(p).hasMatch();
}
inline bool advice(const QString&p){
    return containsAny(p,{"怎么","如何","是否","能否","可以吗","可不可以","建议","方案","看看是否","要不要"});
}
inline bool readLead(const QString&p){
    static const QRegularExpression re(QStringLiteral(R"(^\s*(?:(?:请你|请您|请|帮我|麻烦你|麻烦|先|只|仅)\s*)*(?:查看|查询|查一下|查下|看看|看一下|看下|回顾|汇总|总结|列出|统计|告诉我|汇报|报告|分析))"));
    return re.match(p).hasMatch()&&!containsAny(p,{"然后","顺便","同时","接着","并且"});
}
inline QString projectTarget(const QJsonArray&focus);
inline QString ownerHead(const QString&s);
inline bool full(const QString&s,const QString&pattern);
struct Read {bool history=false,visual=false,projectNames=false,freshVisual=false,libraryList=false;};
inline Read read(const QString&p,const QJsonArray&focus={}){
    const auto turn=ClauseCertificate::classify(p);
    if(!turn.complete)return {};
    // Library-wide reads require an explicit inventory question. A follow-up
    // about the selected project must stay limited to that selection.
    static const QRegularExpression inventory(QStringLiteral(
        R"(^(?:请|帮我)?(?:列出|查看|告诉我|看看)?(?:我|当前|项目库里)?(?:都)?有哪些(?:项目|草稿)(?:[，,]?(?:并)?(?:告诉我|标出|标注)(?:哪个|哪些)?(?:是|已|已经)?收藏(?:的|了)?)?[。？！!?]?$)"));
    if(inventory.match(p.trimmed()).hasMatch()){
        Read r;r.projectNames=true;r.libraryList=true;return r;
    }
    if(turn.spans.size()!=1)return {};
    const auto span=turn.spans.first();const auto raw=ClauseCertificate::text(p,span);
    using A=ClauseCertificate::Act;
    if(span.act!=A::QueryNow&&span.act!=A::Unknown)return {};
    auto t=ownerHead(raw);
    t.remove(QRegularExpression(QStringLiteral("^(?:只|仅)")));
    const auto target=projectTarget(focus);
    const auto look=QStringLiteral(R"((?:查看|查询|查一下|查下|看看|看一下|看下|回顾|汇总|总结|列出|统计|告诉我|汇报|报告|分析))");
    const auto prefix=look+QStringLiteral("(?:")+target+QStringLiteral("(?:的)?)?");
    const auto recent=QStringLiteral(R"((?:(?:以前|之前|最近|当前)(?:的)?)?)");
    Read r;
    r.history=full(t,prefix+recent+QStringLiteral(R"((?:剪辑记录|剪辑历史|剪辑任务|编辑记录|修改记录|项目历史|剪辑和画面))"));
    r.visual=full(t,prefix+recent+QStringLiteral(R"((?:画面分析|视频分析|视频画面|视频内容|哪些画面|剪辑和画面))"));
    r.projectNames=full(t,look+QStringLiteral(R"((?:(?:全部|所有)(?:正常|未删除|有效)?(?:的)?(?:项目|草稿)(?:的)?(?:名称|名字|名单)?|项目(?:名称|名|的名称)?))"))||
        full(t,look+target+QStringLiteral("(?:的)?(?:名称|名字|项目名)"));
    r.freshVisual=r.visual&&!r.history&&!containsAny(t,{"已有","已分析","已保存","历史","记录","以前","之前","是否","有没有","不要分析","不用分析","别分析"})&&
        containsAny(t,{"看看","看一下","查看","分析"});
    return r;
}
inline bool safeProposalText(const QString&p){return ProviderRequest::validText(p,20000);}
inline QString projectTarget(const QJsonArray&focus){
    // Exact native names are patterns only as escaped literal data. No
    // arbitrary words between an imperative and its project target.
    QStringList refs;
    refs<<QStringLiteral(R"((?:(?:这个|那个|当前|当前所选|所选|本)(?:的)?(?:项目|草稿)|(?:后一个|前一个|最后一个|第[0-9一二三四五六七八九十两]+个)(?:项目|草稿)?|它|这些项目|这些草稿|它们|未命名的?项目))");
    for(auto v:focus){
        const auto row=v.toObject();
        for(const auto&name:{row.value("name").toString(),row.value("id").toString()}){
            if(name.isEmpty()||name.size()>100)continue;
            const auto exact=QRegularExpression::escape(name);
            refs<<QStringLiteral("(?:项目|草稿)?(?:")+exact+QStringLiteral("|「")+exact+QStringLiteral("」|“")+exact+QStringLiteral("”|\"")+exact+QStringLiteral("\")(?:项目|草稿)?");
        }
    }
    return QStringLiteral("(?:")+refs.join('|')+QStringLiteral(")");
}
inline bool full(const QString&s,const QString&pattern){
    const QRegularExpression re(QStringLiteral("^(?:")+pattern+QStringLiteral(")$"));
    return re.isValid()&&re.match(s).hasMatch();
}
inline QString ownerLiteral(){
    return QStringLiteral(R"rx((?:「[^」\r\n]{1,180}」|『[^』\r\n]{1,180}』|“[^”\r\n]{1,180}”|"[^"\r\n]{1,180}"|[\p{L}\p{N}_ ·.-]{1,70}))rx");
}
inline QString ownerHead(const QString&s){
    auto t=ClauseCertificate::speechHead(s);
    t.remove(QRegularExpression(QStringLiteral(R"(^(?:(?:帮我|替我|给我|为我|麻烦你|请你|请)\s*)+)")));
    return t.trimmed();
}
inline bool knownProtection(const QString&raw){
    const auto t=ownerHead(raw);
    // Consume only the full, known protection clause; unlike a substring
    // scan this cannot hide an unrelated second action.
    return OwnerRoute::noExport(t)||ClauseCertificate::explicitNoAddition(t)||
        DerivedAudioAuthority::visualProtection(t).consumed||
        full(t,QStringLiteral(R"((?:现有|已有|原有|原来的)?(?:字幕|旁白|配音|配乐|背景音乐|原声|贴纸|其他内容)(?:保持原样|保持不变|原样保留|不动|不变|不改|不要改))"));
}
inline bool root(const QString&raw,const QString&type,const QJsonArray&focus){
    const auto t=ownerHead(raw);
    const auto project=projectTarget(focus),literal=ownerLiteral();
    const auto target=QStringLiteral("(?:")+project+QStringLiteral(R"(|(?:这|当前|所选|当前所选|上述|这些|这一组|这批)(?:[0-9一二三四五六七八九十两]+)?(?:个|条|段)?(?:视频|素材|原片|片段)|它们|这组|这批))");
    const auto action=QStringLiteral(R"((?:(?:剪辑|剪|编辑|处理|混剪|裁剪|制作)(?:一下|一遍|好)?|(?:剪|制作|做)成(?:一条|一个)?(?:完整|连贯)?(?:短片|视频|成片)|(?:生成|添加|加)字幕|(?:添加|加|生成)旁白|配音))");
    const auto brief=QStringLiteral(R"((?:(?:剪|制作|做)成(?:一条|一个)?(?:完整|连贯)?(?:短片|视频|成片)|剪好|剪辑好))");
    const auto style=QStringLiteral(R"((?:(?:用|使用|按|按照|照|依照|根据)(?:[\p{L}\p{N} _.-]{1,30}风格|儿童解说|儿童手工|儿童手作|参考样片的风格|选定风格|所选风格)\s*)?)");
    if(type=="delegateEdits"){
        const auto request=QStringLiteral(R"((?:(?:安排|让|交给|请)(?:AI)?剪辑助手(?:来|帮我)?)?)");
        if(full(t,request+QStringLiteral("(?:把|将)")+target+QStringLiteral(R"(剪得(?:更|再)?(?:紧凑|流畅|快)(?:一点|一些|点))")))return true;
        return full(t,request+QStringLiteral(R"((?:第[0-9一二三四五六七八九十两]+组(?:请|也)?\s*)?(?:分别|一起|合并|统一)?\s*)")+style+
            QStringLiteral("(?:")+action+target+QStringLiteral("?|(?:把|将)")+target+QStringLiteral("(?:")+action+QStringLiteral("|")+brief+QStringLiteral(")|")+brief+QStringLiteral(")"));
    }
    if(type=="learnStyle")return full(t,QStringLiteral(R"((?:学习|提炼|提取)(?:一下)?(?:这个|这段|这些|这几个|当前|所选|参考)?(?:参考)?(?:视频|样片|风格|剪辑风格)(?:的)?(?:剪辑)?(?:风格)?(?:并保存)?|学习这个参考视频的风格)"));
    if(type=="openProject")return full(t,QStringLiteral("打开")+project);
    if(type=="favorite")return full(t,QStringLiteral("(?:收藏|取消收藏)")+project+QStringLiteral("(?:起来)?|(?:把|将)")+project+QStringLiteral("(?:收藏起来|收藏|取消收藏)"));
    if(type=="renameProject")return full(t,QStringLiteral("(?:把|将)")+project+QStringLiteral("(?:改名为|重命名为|更名为|命名为|改成|改为)")+literal+
        QStringLiteral("|(?:给|为)")+project+QStringLiteral("(?:命名为|改名为|取名为)")+literal);
    if(type=="moveProject")return full(t,QStringLiteral("(?:把|将)")+project+QStringLiteral("(?:移到|移入|移至|放到)(?:文件夹)?")+literal+QStringLiteral("(?:文件夹)?"));
    if(type=="trashProject")return full(t,QStringLiteral("(?:删除|移到最近删除)")+project+QStringLiteral("|(?:把|将)")+project+QStringLiteral("(?:移到最近删除|放进回收站)"));
    if(type=="restoreProject")return full(t,QStringLiteral("(?:恢复|从回收站恢复|从最近删除恢复)")+project+QStringLiteral("|(?:把|将)")+project+QStringLiteral("(?:从回收站恢复|恢复)"));
    if(type=="newProject")return full(t,QStringLiteral("(?:新建|创建)(?:一个|个)?(?:项目|草稿)(?:(?:叫作?|名为|名称为)?")+literal+QStringLiteral(")?"));
    if(type=="addFolder")return full(t,QStringLiteral("(?:新建|创建)(?:一个|个)?(?:项目)?文件夹(?:叫作?|名为|名称为)?")+literal);
    if(type=="setAutoMemory")return full(t,QStringLiteral(R"((?:开启|启用|打开|关闭|停用|禁用)自动记忆(?:功能)?)"));
    if(type=="setAppearance")return full(t,QStringLiteral(R"((?:切换到|切换为|改为|设为|设置为|开启|启用)(?:浅色模式|深色模式|跟随系统))"));
    if(type=="setSpeechMode")return full(t,QStringLiteral(R"((?:把|将)?语音处理(?:模式)?(?:设为|设置为|改为|改成|切换为|切换到)(?:极速模式|性能模式))"));
    if(type=="setPreviewQuality")return full(t,QStringLiteral(R"((?:把|将)?(?:预览画质|预览分辨率)(?:设为|设置为|改为|改成|切换为)(?:480p?|720p?|原画|原始))"));
    if(type=="setProjectSort")return full(t,QStringLiteral(R"((?:把|将)?项目(?:的)?排序(?:设为|设置为|改为|改成)?(?:按名称|按修改时间|按打开时间|手动)(?:排序)?)"));
    if(type=="setOutputDirectory")return full(t,QStringLiteral("(?:把|将)?(?:导出目录|导出位置)(?:设置为|设为|改为|改成|设置到)")+literal);
    if(type=="manageExport")return full(t,QStringLiteral("(?:把|将)(?:刚导出的成品|刚才导出的成品|最新成品|上次导出的成品)(?:移动到|移到|移至|改名为|重命名为)")+literal);
    if(type=="exportProjects")return full(t,QStringLiteral("(?:导出|输出成品)")+project);
    return false;
}
inline bool desired(const QString&p,const QString&type,const QJsonArray&focus={}){
    if(type=="checkForUpdates")return full(ownerHead(p.trimmed()),QStringLiteral(R"((?:检查更新|查看更新)[。！!]?)"));
    const auto turn=ClauseCertificate::classify(p);
    if(!turn.complete||turn.spans.size()>6)return false;
    using A=ClauseCertificate::Act;
    if(type=="setExportPreferences"){
        if(turn.spans.size()>2)return false;
        auto first=ownerHead(ClauseCertificate::text(p,turn.spans.first()));
        if(!full(first,QStringLiteral("(?:以后|今后|默认|每次)(?:都|默认)?(?:导出到|导出目录设为|导出位置设为)")+ownerLiteral()))return false;
        return turn.spans.size()==1||full(ownerHead(ClauseCertificate::text(p,turn.spans.last())),
            QStringLiteral("(?:文件名用|文件名为|命名格式用|命名格式为)")+ownerLiteral());
    }
    bool found=false,named=false;
    for(auto span:turn.spans){
        const auto raw=ClauseCertificate::text(p,span);
        // A protection is not a second edit. Do not allow arbitrary
        // deferred/topic/query/unknown clauses to piggyback on a root.
        if(found&&type=="delegateEdits"&&(knownProtection(raw)||
            full(ownerHead(raw),QStringLiteral(R"(保留开头|(?:时长)?控制在(?:大约|约)?[0-9一二三四五六七八九十百两]{1,4}秒(?:左右)?)"))))continue;
        if(found&&type=="learnStyle"&&!named&&full(ownerHead(raw),
             QStringLiteral("(?:并)?(?:保存为|命名为|取名为)")+ownerLiteral())){
            named=true;continue;
        }
        if(found&&type=="manageExport"&&full(ownerHead(raw),QStringLiteral("(?:改名为|重命名为)")+ownerLiteral()))continue;
        if(found)return false;
        const bool cancellation=type=="favorite"&&ownerHead(raw).contains("取消收藏");
        if((span.act==A::EditNow||span.act==A::Unknown||(span.act==A::LocalHold&&cancellation))&&root(raw,type,focus)){
            found=true;continue;
        }
        return false;
    }
    return found;
}
// A split batch is its own current owner scope, not a direct project turn.
// The complete batch directive, each current video attachment and the
// locally resolved explicit style are frozen in the owner-message txn.
inline bool selectedVideoBatch(const QString&prompt,const QJsonArray&attachments,const QJsonObject&style){
    if(style.isEmpty()||style.value("id").toString().isEmpty()||
       !desired(prompt,"delegateEdits")||
       attachments.size()<2||attachments.size()>40)return false;
    QSet<QString>paths;
    for(auto v:attachments){const auto a=v.toObject();
        const auto path=QFileInfo(a.value("path").toString()).canonicalFilePath();
        if(a.value("kind")!="video"||!QStringList{"auto","source"}.contains(a.value("role").toString())||
           path.isEmpty()||paths.contains(path))return false;
        paths.insert(path);
    }
    const auto spans=ClauseCertificate::classify(prompt);
    const auto clause=ownerHead(ClauseCertificate::text(prompt,spans.spans.first()));
    static const QRegularExpression explicitStyle(QStringLiteral(R"rx(^(?:第[0-9一二三四五六七八九十两]+组(?:请|也)?\s*)?(?:分别|统一)?\s*(?:用|使用|按|按照|照|依照|根据)([^，。；！？]{1,32}?)(?:风格)?\s*(?:剪辑|剪|编辑|处理)(?:一下|一遍|好)?(?:(?:这|这些|这批|上述)([0-9一二三四五六七八九十两]+)?(?:个|条|段)?(?:视频|素材|原片)|它们)?$)rx"));
    const auto match=explicitStyle.match(clause);if(!match.hasMatch())return false;
    const auto label=match.captured(1).trimmed();
    if(label!=style.value("name").toString()&&!(style.value("id")=="kids-craft"&&
        QStringList{"儿童解说","儿童手工","儿童手作"}.contains(label)))return false;
    if(!match.captured(2).isEmpty()){
        auto n=match.captured(2);bool ok=false;int count=n.toInt(&ok);
        if(!ok){count=int(QStringLiteral("一二三四五六七八九十").indexOf(n))+1;if(n=="两")count=2;}
        if(count!=attachments.size())return false;
    }
    if(!style.value("captionStyle").isObject())return false;
    const auto notes=style.value("editNotes").toString();
    const auto requirements=ClauseCertificate::classify(notes);
    if(!requirements.complete||containsAny(notes,{"不出字幕","不加字幕","不要字幕","不要添加字幕","不生成字幕","禁止新增字幕","无需字幕","不需要字幕","无字幕"}))return false;
    bool captionConfigured=false;
    for(auto span:requirements.spans){
        using A=ClauseCertificate::Act;
        if(span.act==A::Deferred||span.act==A::GlobalHold||span.act==A::LocalHold||span.act==A::QueryNow)continue;
        const auto requirement=ownerHead(ClauseCertificate::text(notes,span));
        captionConfigured|=full(requirement,QStringLiteral(R"((?:(?:按|按照)(?:步骤|动作|画面|镜头|内容))?(?:出|生成|添加|制作)字幕|字幕(?:一句一屏|逐句呈现|按步骤呈现))"));
    }
    return captionConfigured;
}
inline bool contentNaming(const QString&p,const QJsonArray&focus){
    const auto turn=ClauseCertificate::classify(p);
    if(!turn.complete||turn.spans.size()!=1)return false;
    auto span=turn.spans.first();using A=ClauseCertificate::Act;
    if(span.act!=A::EditNow&&span.act!=A::Unknown)return false;
    const auto t=ownerHead(ClauseCertificate::text(p,span)),project=projectTarget(focus);
    const auto by=QStringLiteral(R"((?:按照|按|根据)(?:视频|画面|素材)(?:的)?内容?)");
    return full(t,QStringLiteral("(?:给|为|把|将)?")+project+by+QStringLiteral("(?:命名|重命名|重新命名)|")+by+QStringLiteral("(?:给|为|把|将)?")+project+QStringLiteral("(?:命名|重命名|重新命名)|")+by+QStringLiteral("(?:进行)?命名"));
}
inline bool organizationDesired(const QString&p){
    const auto turn=ClauseCertificate::classify(p);
    if(!turn.complete||turn.spans.size()>4)return false;
    using A=ClauseCertificate::Act;bool found=false;
    for(auto span:turn.spans){
        const auto t=ownerHead(ClauseCertificate::text(p,span));
        if(span.act==A::Deferred||span.act==A::QueryNow||span.act==A::GlobalHold||span.act==A::LocalHold)return false;
        if(!found&&full(t,QStringLiteral(R"((?:把|将)?(?:全部|所有|每个)(?:的)?(?:正常)?(?:项目|草稿|视频)(?:按题材|按用途|按类别)?(?:整理|归类|分类)(?:一下|整理|存好)?|(?:整理|归类|分类)(?:全部|所有|每个)(?:的)?(?:正常)?(?:项目|草稿|视频))"))){
            found=true;continue;
        }
        if(found&&full(t,QStringLiteral(R"((?:分类存好|分文件夹管理|测试的作为测试|测试的单独分类|测试项目单独分类))")))continue;
        return false;
    }
    return found;
}
inline QJsonArray selectorAttachments(const QJsonArray&attachments){
    QJsonArray out;
    for(auto v:attachments){
        const auto a=v.toObject();const auto kind=a.value("kind").toString();
        if(kind=="folder"||kind=="project")out.append(a);
    }
    return out;
}
inline QJsonObject atSend(const Store&db,const QJsonObject&owner){
    const auto mid=owner.value("id").toString();
    if(mid.isEmpty()||owner.value("role")!="user")return {};
    const QJsonObject candidate{{"messageId",mid},{"prompt",owner.value("text")},{"attachments",owner.value("attachments")}};
    const auto focus=owner.value("credentialSetup").toBool()?QJsonArray{}:
        ManagerContext::dialogue(db,candidate,db.list("projects")).projects;
    QJsonObject result{{"version",1},{"turnId",mid},{"ownerText",owner.value("text")},
        {"selectors",selectorAttachments(owner.value("attachments").toArray())},
        {"focus",focus},{"revisions",projectRevisions(db,focus)}};
    if(organizationDesired(owner.value("text").toString()))result["organization"]=unfiled(db);
    return result;
}
inline bool sendCurrent(const Store&db,const QJsonObject&job,const QJsonArray&focus,bool organization){
    const auto owner=db.get("chat/home",job.value("messageId").toString());
    const auto sent=owner.value("homeScopeAtSend").toObject();
    if(sent.value("version")!=1||sent.value("turnId")!=job.value("messageId")||sent.value("ownerText")!=job.value("prompt")||
       sent.value("selectors").toArray()!=selectorAttachments(job.value("attachments").toArray())||
       sent.value("focus").toArray()!=focus||sent.value("revisions").toObject()!=projectRevisions(db,focus))return false;
    return !organization||(sent.value("organization").isArray()&&sent.value("organization").toArray()==unfiled(db));
}
inline bool memoryWrite(const QString&prompt,const QString&preference){
    if(preference.isEmpty())return false;
    const auto turn=ClauseCertificate::classify(prompt);
    if(!turn.complete||turn.spans.size()!=1)return false;
    const auto raw=ownerHead(ClauseCertificate::text(prompt,turn.spans.first()));
    // A present request to save a named preference is itself an explicit
    // local configuration action. Its literal value is never executable.
    const QRegularExpression exact(QStringLiteral(R"(^记住[：:]?\s*(.{2,400})$)"));
    if(exact.match(raw).hasMatch())return exact.match(raw).captured(1).trimmed()==preference;
    const QRegularExpression automatic(QStringLiteral(R"(^我(?:平时|一般|通常|一直)?(?:习惯|喜欢|不喜欢)([^。；;？！!?\n]{2,120})$)"));
    return automatic.match(raw).hasMatch()&&!advice(raw)&&raw==preference;
}

inline bool singleTargetAction(const QString&type){
    return QStringList{"openProject","renameProject","moveProject","favorite","trashProject","restoreProject"}.contains(type);
}
inline bool localAction(const QString&p,const QString&type,const QJsonArray&focus={}) {
    if(type.startsWith("list")||type=="reportSettings"||type=="usage"){
        const auto turn=ClauseCertificate::classify(p);
        if(!turn.complete||turn.spans.size()!=1)return false;
        auto t=ownerHead(ClauseCertificate::text(p,turn.spans.first()));
        const auto prefix=QStringLiteral(R"((?:查看|查询|列出|汇报|报告|统计|告诉我)(?:当前|全部|所有)?(?:的)?)");
        if(type=="listMemory")return full(t,prefix+QStringLiteral("(?:长期记忆|记忆|长期偏好)"));
        if(type=="listSources")return full(t,prefix+QStringLiteral("素材目录"));
        if(type=="listStyles")return full(t,prefix+QStringLiteral("(?:剪辑风格|风格)"));
        if(type=="listConnections")return full(t,prefix+QStringLiteral("(?:模型|模型连接|连接)"));
        if(type=="listExports")return full(t,prefix+QStringLiteral("(?:导出记录|已导出的成品|成品)"));
        if(type=="reportSettings")return full(t,prefix+QStringLiteral("(?:设置|应用设置|导出设置)"));
        if(type=="usage")return full(t,prefix+QStringLiteral("(?:用量|模型用量)"));
        return false; // project lists handled by HomeScope::read only
    }
    return desired(p,type,focus);
}
inline bool equalIds(const QJsonArray&a,const QJsonArray&b){
    if(a.size()!=b.size())return false;
    QJsonArray seen;for(auto v:a){if(!b.contains(v)||seen.contains(v))return false;seen.append(v);}
    return true;
}
inline bool remoteCandidate(const QJsonArray&expected,const QJsonArray&candidate,const QJsonObject&job,
                            const QString&explicitStyle,QJsonArray &bound){
    if(expected.size()!=candidate.size()||expected.isEmpty())return false;
    const auto paths=job.value("sourcePaths").toArray(),focus=job.value("focusProjects").toArray();
    QJsonArray videoIds,projectIds;
    for(qsizetype i=0;i<paths.size();++i)videoIds.append(qint64(i+1));
    for(auto v:focus)projectIds.append(v.toObject().value("id"));
    const auto prompt=job.value("prompt").toString();
    const bool together=containsAny(prompt,{"合成一条","合并成一条","合成一个","拼成一条","拼成一个","剪成一条","剪成一个"});
    for(qsizetype i=0;i<expected.size();++i){
        auto native=expected.at(i).toObject();
        const auto proposal=candidate.at(i).toObject();
        const auto type=native.value("type").toString();
        if(proposal.value("type")!=type||!desired(prompt,type,focus))return false;
        if(type=="delegateEdits"){
            for(auto key:proposal.keys())if(!QStringList{"type","videos","projects","styleId","mode","instruction","editorConnectionId"}.contains(key))return false;
            if(proposal.contains("videos")&&(!proposal.value("videos").isArray()||!equalIds(proposal.value("videos").toArray(),videoIds)))return false;
            if(proposal.contains("projects")&&(!proposal.value("projects").isArray()||!equalIds(proposal.value("projects").toArray(),projectIds)))return false;
            if(proposal.contains("mode")&&proposal.value("mode")!=(together?"together":"separate"))return false;
            if(proposal.contains("styleId")&&(!proposal.value("styleId").isString()||
                (!proposal.value("styleId").toString().isEmpty()&&proposal.value("styleId")!=explicitStyle)))return false;
            // An advisory string is not a second owner instruction.
            if(proposal.contains("instruction")&&proposal.value("instruction")!=prompt)return false;
            if(proposal.contains("editorConnectionId")&&(!proposal.value("editorConnectionId").isString()||
                proposal.value("editorConnectionId")!=native.value("editorConnectionId")))return false;
            if(!explicitStyle.isEmpty())native["styleId"]=explicitStyle;
        }else if(type=="learnStyle"){
            for(auto key:proposal.keys())if(!QStringList{"type","name","referenceOnly"}.contains(key))return false;
            if(proposal.contains("referenceOnly")&&(!proposal.value("referenceOnly").isBool()||
                proposal.value("referenceOnly").toBool()!=native.value("referenceOnly").toBool()))return false;
            const auto name=proposal.value("name").toString();
            if(proposal.contains("name")&&(!proposal.value("name").isString()||!ProviderRequest::validText(name,80)))return false;
            const auto ownerName=native.value("name").toString();
            if(!ownerName.isEmpty()&&!name.isEmpty()&&name!=ownerName)return false;
            if(ownerName.isEmpty()&&!name.isEmpty())native["name"]=name;
        }else return false;
        bound.append(native);
    }
    return true;
}
// A delegated native child is not a second owner message. Its origin is
// the parent's exact committed dispatch step, including its job kind and
// local source/target subset. No inferred old Home child may acquire this.
inline QJsonObject acceptedStep(const QJsonObject&parent,const QString&dispatch,const QString&type){
    if(parent.value("homeAcceptedCommands")!=parent.value("commands"))return {};
    for(auto v:parent.value("homeAcceptedCommands").toArray()){
        const auto c=v.toObject();
        if(c.value("type")==type&&!c.value("stepId").toString().isEmpty()&&
           dispatch==parent.value("id").toString()+"/"+c.value("stepId").toString()) return c;
    }
    return {};
}
inline QJsonObject childShape(const Store&db,const QJsonObject&child,const QString&dispatch,bool createdHere){
    const auto parent=db.get("jobs",child.value("homeManagerId").toString());
    const auto pid=child.value("projectId").toString();
    if(parent.isEmpty()||!ownerCurrent(db,parent)||parent.value("status")=="failed"||parent.value("status")=="cancelled"||
       child.value("scope")!="home"||pid.isEmpty()||child.value("messageId")!=parent.value("messageId")||
       child.value("prompt")!=parent.value("prompt")||dispatch.isEmpty())return {};
    const auto focus=parent.value("homeScopeBasis").toObject().value("focus").toArray();
    const auto p=db.get("projects",pid),d=db.get("documents",pid);
    if(p.value("id")!=pid||d.value("id")!=pid||!p.value("trashedAt").toString().isEmpty())return {};
    const auto source=child.value("sourcePaths").toArray(),attachments=child.value("attachments").toArray();
    if(child.value("sourcePath").toString()!=(source.isEmpty()?QString{}:source.first().toString()))return {};
    const auto allowedSource=parent.value("sourcePaths").toArray(),allowedAttach=parent.value("attachments").toArray();
    for(auto v:source)if(!v.isString()||!allowedSource.contains(v))return {};
    bool actualInput=!source.isEmpty();
    for(auto v:attachments){
        const auto row=v.toObject();
        const auto kind=row.value("kind").toString();
        if(kind=="project"){
            if(!containsProject(focus,row.value("projectId").toString()))return {};
        }else{
            if(kind=="folder"||!allowedAttach.contains(v))return {};
            if(row.value("role")!="reference"&&QStringList{"audio","image","subtitle","video","directory"}.contains(kind))actualInput=true;
        }
    }
    QString kind;
    QJsonObject operation;
    if(child.value("analysisOnly").toBool()){
        if(createdHere||!containsProject(focus,pid)||!source.isEmpty()||child.value("nameFromContent").toBool())return {};
        const auto request=child.value("analysisRequest").toObject();
        const auto aid=request.value("assetId").toString();
        if(aid.isEmpty()||request.value("projectId")!=pid||!parent.value("analysisDispatched").toArray().contains(request)||
            dispatch!=parent.value("id").toString()+"/analyze/"+pid+"/"+aid)return {};
        bool currentAsset=false;
        for(auto v:d.value("assets").toArray())if(v.toObject().value("id")==aid&&v.toObject().value("kind")=="video")currentAsset=true;
        if(!currentAsset)return {};
        operation=request;kind="analysis";
    }else if(child.value("nameFromContent").toBool()){
        operation=acceptedStep(parent,dispatch,"nameProjectsFromVideo");
        if(operation.isEmpty()||createdHere||!source.isEmpty()||!containsProject(operation.value("targets").toArray(),pid))return {};
        kind="title";
    }else{
        operation=acceptedStep(parent,dispatch,"delegateEdits");
        if(operation.isEmpty()||(!containsProject(focus,pid)&&!(createdHere&&actualInput))||
            (createdHere&&!actualInput)||!child.value("exportPlan").toArray().isEmpty())return {};
        if(operation.contains("localDirectoryBatch")){
            const auto b=HomeDirectoryBatch::sent(parent);
            if(!createdHere||!focus.isEmpty()||source.size()!=1||attachments!=QJsonArray{b.value("attachment")}||
               operation.value("localDirectoryBatch")!=b||b.isEmpty()||b.value("intent")!=HomeDirectoryBatch::intent(parent.value("prompt").toString())||
               child.value("connectionId")!="local"||child.value("style")!=HomeDirectoryBatch::style()||
               child.value("homeDirectoryInput")!=HomeDirectoryBatch::childInput(parent,source.first().toString())||
               child.value("homeDirectoryInput").toObject().isEmpty()||
               child.value("wantsExport")!=b.value("intent").toObject().value("export")||
               child.value("exportOptions")!=QJsonObject{{"directory",child.value("homeDirectoryInput").toObject().value("outputDirectory")}})return {};
        }else if(child.value("wantsExport").toBool()||child.contains("homeDirectoryInput"))return {};
        // A future compound edit+export needs a separately authenticated
        // owner output certificate; an editing dispatch alone is not one.
        kind="edit";
    }
    return {{"version",1},{"parentId",parent.value("id")},{"turnId",parent.value("messageId")},
        {"childId",child.value("id")},{"projectId",pid},{"kind",kind},{"dispatchStep",dispatch},
        {"createdHere",createdHere},{"operation",operation},{"prompt",child.value("prompt")},
        {"sourcePaths",source},{"attachments",attachments},{"connectionId",child.value("connectionId")},
        {"model",child.value("requestedModel")}};
}
inline QJsonObject mintChild(const Store&db,const QJsonObject&child,const QString&dispatch,bool createdHere){
    auto basis=childShape(db,child,dispatch,createdHere);
    if(basis.isEmpty())return {};
    basis["initialRevision"]=db.get("documents",child.value("projectId").toString()).value("revision");
    return basis;
}
inline bool delegatedEdit(const QJsonObject&child){
    return child.value("homeChildBasis").toObject().value("kind")=="edit"&&
        !child.value("homeManagerId").toString().isEmpty()&&child.value("scope")=="home";
}
inline bool childCurrent(const Store&db,const QJsonObject&child){
    const auto parentId=child.value("homeManagerId").toString();
    if(parentId.isEmpty()){
        // A missing parent must not convert a durable delegated child
        // into an ordinary editor operation or a direct export.
        const bool childMarker=child.contains("homeChildBasis")||child.contains("homeParentDispatchStep")||
            (child.value("scope")=="home"&&!child.value("manager").toBool()&&
             !child.value("projectId").toString().isEmpty());
        return !childMarker;
    }
    if(child.value("exportOnly").toBool()){
        const auto parent=db.get("jobs",parentId);
        if(!ownerCurrent(db,parent)||parent.value("status")=="failed"||parent.value("status")=="cancelled"||
           child.value("messageId")!=parent.value("messageId")||suppressExport(parent.value("prompt").toString()))return false;
        const auto dispatch=child.value("homeParentDispatchStep").toString();
        if(!dispatch.isEmpty()){
            return db.applied(dispatch)&&!acceptedStep(parent,dispatch,"exportProjects").isEmpty()&&
                containsProject(parent.value("homeScopeBasis").toObject().value("focus").toArray(),child.value("projectId").toString());
        }
        const auto origin=db.get("jobs",child.value("exportParentJobId").toString());
        // A derived export is independently checked by the existing native
        // export snapshot proof. Its editing parent must also be a bound
        // Home child; do not follow arbitrary chains of exports.
        return !origin.isEmpty()&&!origin.value("exportOnly").toBool()&&origin.value("homeManagerId")==parentId&&
            origin.value("projectId")==child.value("projectId")&&origin.value("messageId")==child.value("messageId")&&
            origin.value("wantsExport").toBool()&&childCurrent(db,origin);
    }
    const auto basis=child.value("homeChildBasis").toObject();
    const auto dispatch=child.value("homeParentDispatchStep").toString();
    if(basis.isEmpty()||!db.applied(dispatch)||childShape(db,child,dispatch,basis.value("createdHere").toBool())!=without(basis,{"initialRevision"}))return false;
    // Before the first write/observation validate the frozen actual project.
    // A later native job may have imported or edited its own material; the
    // existing editor's separate per-step receipt/CAS still governs that.
    const auto pid=child.value("projectId").toString(),id=child.value("id").toString();
    return db.get("documents",pid).value("revision")==basis.value("initialRevision")||
        (basis.value("kind")=="edit"&&db.hasRoundEdits(pid,id));
}

}
