#pragma once
#include "clausecertificate.h"
#include <QString>
#include <QStringList>

// The owner describes a present task; a separate compiler determines which
// bounded native operation can carry it out. Nothing in this classifier is
// itself write authority, source-read permission, or a model plan.
namespace OwnerRoute {
enum class Kind { Unclassified, Read, Hold, Finite, WholeCandidate, Clarify };
struct Decision {
    Kind kind=Kind::Unclassified;
    QString reason;
    ClauseCertificate::Turn turn;
};
inline bool enabled(){
    return qEnvironmentVariable("ANTCUT_OWNER_ROUTE_ENABLE")==QStringLiteral("1");
}
inline bool wholeForm(const QString&clause) {
    // Require an actual affirmative whole-film output request in its own
    // live clause. The existing whole-film qualifier must separately bind
    // project identity, media scope and independently executable constraints.
    static const QRegularExpression form(QStringLiteral(
        R"(^(?:(?:请(?:你|您)?|麻烦(?:你|您)?|帮我|替我|给我|想要|我想|我希望|(?:你|您)?(?:能不能|能否|可以)(?=帮我|替我))\s*)*(?:(?:把|将|用|拿|利用|根据|基于)?(?:目前|当前|已有|现有)?(?:这些|这批|全部|所有|现有|库里(?:的)?|素材库(?:里|中)?的)?(?:素材|原片|视频|镜头|时间线|片子|影片)(?:一起|重新|再次|精简|整理)?\s*)?(?:直接|认真|简单|精心|重新|一起|帮我)?(?:剪(?:辑)?(?:成|出|为|一条|一部|一个|一支|个)|做(?:成|出|为|一条|一部|一个|一支)|制作(?:成|出|一条|一部|一个|一支)|重剪|重新剪|精剪|整理成)[^，。；！？?!\n]{0,75}(?:短片|成片|影片|视频|片子|作品|vlog|Vlog|宣传片|旅行片|纪录片|开箱片|混剪|小片)[^，。；！？?!\n]{0,28}$)"));
    static const QRegularExpression focused(QStringLiteral(
        R"((?:倒数)?第[0-9０-９零〇一二两三四五六七八九十百]+(?:个|段|条|行)|选中|所选|当前片段|刚才|刚刚|上次|它的|这段|那段|现有字幕|已有字幕|名为|名称为|片段ID|片段id|(?:音量|配乐|字幕|旁白|音效|转场)(?:调|降|删|改|换|移|静音))"));
    static const QRegularExpression secondary(QStringLiteral(
        R"(删除|移除|静音|删掉|替换|改动|修剪|裁剪|缩短|去掉|不要|不用|不必|禁止|别|暂时|如果|假设|等我|将来|下次|以后|之前|昨天|此前|上一次|曾经|具体片段|字幕(?:写|改|内容)|给(?:字幕|配乐|原音)设置)"));
    const auto s=ClauseCertificate::speechHead(clause);
    return form.match(s).hasMatch()&&!focused.match(s).hasMatch()&&!secondary.match(s).hasMatch();
}
inline bool noAddition(const QString&clause){return ClauseCertificate::explicitNoAddition(clause);}
inline bool noExport(const QString&clause){
    const auto s=ClauseCertificate::speechHead(clause);
    return QStringList{"不导出","不要导出","不用导出","先不导出","只保存草稿"}.contains(s);
}
inline bool wholeGuard(const QString&clause) {
    auto s=ClauseCertificate::speechHead(clause);s.remove(QRegularExpression(QStringLiteral("\\s+")));
    // Exact supported obligations only; final host admission checks whether
    // an actual executable protection was created for each such clause.
    static const QRegularExpression sound(QStringLiteral(
        R"(^(?:完整)?(?:保留|留下|保持|维持)(?:所有|全部|每段|每个|每位|每个人的)?(?:完整)?(?:原声|原音|原话|完整发言|发言|现场原话|现场声|口播|对白)(?:完整保留|原样|可听|不变|不剪断|一字不漏)?$|^(?:原声|原音|现场声|完整原话|完整发言)(?:的)?(?:音量|增益|响度|语速|音色|声线|速度|位置|时长|时间范围|起止时间|音轨)(?:(?:、|和|及|与)(?:音量|增益|语速|音色|声线|速度|位置|时长|起止时间))*(?:保持不变|保持原样|保持|不变|不调|不改|不调整|别动|不动|不要改)$|^(?:原声|原音)(?:完整保留|原样保留|不变|不动|不改|保持原样)$|^整段(?:原片|原视频|源音频|音轨)(?:的)?(?:声音|原声|原音|音轨)?(?:全量不剪|完整保留|不剪|不裁|不删减)$)"));
    static const QRegularExpression ordinalHold(QStringLiteral(
        R"(^(?:保留|不要动|不修改|不改|别动)?(?:倒数)?第[0-9０-９零〇一二两三四五六七八九十百]+(?:个|段|条|行)(?:视频|字幕|镜头|片段|画面|音轨)?(?:完整保留|保留原样|保持原样|原样保留|保持不变|不变|不动|别动|不要动|不改|不要改)$)"));
    static const QRegularExpression trackHold(QStringLiteral(
        R"(^(?:现有|已有|原来的|原有)?(?:字幕|旁白|配音|原配乐|背景音乐|背景音轨)(?:保持不变|不动|不变|不改|不要改|原样保留|保持原样)$)"));
    static const QRegularExpression duration(QStringLiteral(
        R"(^(?:总时长|成片时长|整片时长|全片时长|片长|总长|时长|控制在|大约|大概|约|至少|最多|不超过|不少于)(?:控制在|为|是|约|大约|大概|至少|最多|不超过|不少于)?[0-9０-９零〇一二两三四五六七八九十百半.]+(?:到|至|[-–~～])?[0-9０-９零〇一二两三四五六七八九十百半.]*(?:秒钟|秒|分钟)(?:左右|上下|以内|以上)?$)"));
    return noAddition(s)||sound.match(s).hasMatch()||ordinalHold.match(s).hasMatch()||
        trackHold.match(s).hasMatch()||duration.match(s).hasMatch()||noExport(s);
}
// Non-mechanical creative descriptors are objectives within already granted
// full-film editing. They add no new read target or right to mutate a
// distinct existing row, and cannot bypass the native review/commit proof.
inline bool creativeBrief(const QString&clause) {
    const auto s=ClauseCertificate::speechHead(clause);
    static const QRegularExpression shape(QStringLiteral(
        R"(^((?:整体|成片|整片|全片)?(?:的)?(?:风格|节奏|氛围|叙事|观感|画面风格|视觉风格)|整体)(?:尽量|偏向|偏|更|比较|稍微|要|需要|以|保持|统一|呈现|走|采用|有)?[\p{L}\s]{1,30}$)"));
    static const QRegularExpression command(QStringLiteral(
        R"(第[0-9零〇一二两三四五六七八九十]+|选中|当前片段|原片|原声|原音|添加|新增|替换|删除|裁剪|改|关掉|静音|音量|音轨|配乐|字幕|旁白|配音|转场|音效|导出|入点|出点|时长|文件|链接|项目|数据|数字|不要|不能|不必|不可以|不要动|如果|假如|等我|之前|以后|将来)"));
    return shape.match(s).hasMatch()&&!command.match(s).hasMatch();
}
inline Decision inspect(const QString&prompt) {
    using A=ClauseCertificate::Act;
    Decision out;out.turn=ClauseCertificate::classify(prompt);
    if(!out.turn.complete){out.kind=Kind::Clarify;out.reason="请明确完整的当前要求。";return out;}
    bool edit=false,query=false,hold=false,local=false,deferred=false,unknown=false,whole=false;
    int wholeCount=0;bool wholeCompatible=true;
    static const QRegularExpression finiteTarget(QStringLiteral(
        R"((?:倒数)?第[0-9０-９零〇一二两三四五六七八九十百]+(?:个|段|条|行|首)|首段|首个|最后一(?:条|段|个|首)|中间(?:的)?(?:视频|音频|片段|字幕)|选中|所选|当前片段|刚才|刚刚|刚改|刚编辑|上次|它|同一段|那段|这段|那条|现有字幕|已有字幕|名为|名称为|片段ID|片段id|背景音乐|独立伴奏|配乐|原声音轨|音效轨|音量|静音|淡入|淡出|剪短|缩短|字幕(?:文字)?(?:改|换|替换|写)|(?:旁白|配音|音频|音轨|音效)(?:调|降|减|改|静音|删除))"));
    bool focused=false;
    for(const auto&span:out.turn.spans){
        const auto plain=ClauseCertificate::masked(prompt,span);
        edit|=span.act==A::EditNow;query|=span.act==A::QueryNow;
        hold|=span.act==A::GlobalHold;local|=span.act==A::LocalHold;
        deferred|=span.act==A::Deferred;unknown|=span.act==A::Unknown;
        if(span.act==A::EditNow||span.act==A::Topic||span.act==A::LocalHold||span.act==A::Unknown)
            focused|=finiteTarget.match(plain).hasMatch();
        if((span.act==A::EditNow||span.act==A::Unknown)&&wholeForm(plain)){whole=true;edit=true;++wholeCount;continue;}
        wholeCompatible&=span.act!=A::QueryNow&&span.act!=A::Deferred&&span.act!=A::GlobalHold&&(wholeGuard(plain)||creativeBrief(plain));
    }
    const auto clarify=[&](QString why){out.kind=Kind::Clarify;out.reason=why;return out;};
    if(edit&&hold)return clarify("修改与当前不动要求冲突。");
    if(!edit&&query){
        // An actually active recognized edit cannot masquerade as a read.
        // A conditional/deferred hypothetical, topic or local hold does not
        // grant editing authority or independently open media.
        if(unknown)return clarify("请明确当前咨询范围。");
        out.kind=Kind::Read;return out;
    }
    if(whole){
        if(wholeCount!=1||!wholeCompatible)return clarify("请分开整片创作和其他要求。");
        out.kind=Kind::WholeCandidate;return out;
    }
    if(edit&&(focused||local||query||unknown)){
        out.kind=Kind::Finite;return out; // actual bounded parser must prove everything
    }
    if(!edit&&(hold||local||deferred||focused)){
        if(unknown)return clarify("当前要求需要进一步确认。");
        out.kind=Kind::Hold;return out;
    }
    if(edit)return clarify("请明确可核对的操作或整片目标。");
    if(unknown)return clarify("请明确当前要咨询或修改的内容。");
    return out;
}
}
