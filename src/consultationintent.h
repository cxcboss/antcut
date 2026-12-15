#pragma once
#include "core/observationneed.h"
#include <QtGlobal>

namespace ConsultationIntent {
enum class Kind {Unclaimed,Answer,Clarify};
inline bool available(){
    // Explicit preview/developer fixture selection remains compatible.
    // It cannot bypass a previously persisted Standard claim.
    return !qEnvironmentVariableIsSet("ANTCUT_OWNER_DISCUSSION_CONTRACT_ENABLE");
}
inline bool abstractOptions(const QString&raw){
    // A bounded advice delivery wrapper AND abstract editing topic. Avoid
    // swallowing concrete target/project facts through a broad noun match.
    if(!ClauseCertificate::adviceDelivery(raw))return false;
    const auto s=ClauseCertificate::speechHead(raw);
    static const QRegularExpression options(QStringLiteral(
        R"(^(?:(?:帮我|替我)\s*)?(?:给(?:我)?|提供(?:给我)?|列出|提出|推荐)\s*(?:[0-9０-９一二两三四五六七八九十几]+(?:个|种|份|条|套))?(?:关于|有关|对于)?\s*(?:视频剪辑|剪辑(?:节奏|思路|方法|技巧|策略|风格|工作流)?|叙事结构|镜头衔接|转场(?:选择|设计)?|构图|字幕(?:设计|排版)?|配乐(?:选择)?|声音设计|音频处理|色彩搭配|画面风格|混音)(?:的)?(?:建议|方案|思路|选项|方向)(?:供我选择|让我选|先看看|就好|就行|即可)?$)"));
    return options.match(s).hasMatch();
}
inline bool projectFacts(const QString&s){
    return ObservationNeed::sourceAnchor(s)||ObservationNeed::matches(s,
        R"((?:本|这个|当前|现有|已有|刚才的|这批|这些|我的|我们的)(?:项目|工程|草稿|时间线|素材|原片|视频|镜头|画面|录音|音频)|(?:原片|画面|镜头|视频|录音|音频)(?:里|中|上|内)(?:的)?(?:具体|实际|内容|文字|人物|动作|声音|原话)|(?:前|后|第|从|到)\s*[0-9０-９一二两三四五六七八九十]+\s*(?:秒|毫秒|分钟)|历史|记忆|之前的对话)");
}
// A protective or deferred clause may itself contain actual source
// facts/locators. It is not an unconditional licence to expose them in a
// prompt-only abstract consultation. A generic no-edit guard is fine.
inline bool protectionCarriesSource(const QString&s){
    return ObservationNeed::sourceAnchor(s)||ObservationNeed::matches(s,
        R"((?:原片|视频|画面|镜头|音频|录音|素材|字幕)(?:里|中|上|内|里面)(?:的)?[^，。；！？!?]{0,24}(?:有|包含|显示|出现|拍到|写着|说了|讲了|姓名|内容)|(?:当前|现有|已有|这个|这批|我的|我们的)(?:素材|原片|视频|镜头|画面|录音|音频)(?:的)?(?:具体|实际|内容|人物|动作|声音|原话|姓名))");
}
// Fully consumed generic future-operation guard. This is not a named
// project operand, current edit, permission to access a source, or consent
// to execute later. All concrete/foreign/quoted/unknown deferred clauses
// remain unqualified and follow the original project/source checks.
inline bool neutralDeferred(const QString&raw){
    const auto s=raw.trimmed();
    static const QRegularExpression generic(QStringLiteral(
        R"(^(?:(?:等|待)(?:我|我们)(?:确认|决定|批准|准备好|想好)(?:后|以后)?|(?:我|我们)?(?:确认|批准|决定)后|(?:稍后|晚点|之后|以后|回头|下次|明天|待会儿?|过会儿?)(?:我|我们)?)\s*(?:再|才)?\s*(?:由我(?:们)?(?:自己)?\s*)?(?:修改|编辑|调整|剪辑|重剪|处理|操作|执行|导出|改)(?:草稿|项目|工程|时间线|视频)?(?:就好|即可)?$)"));
    return generic.match(s).hasMatch()&&!protectionCarriesSource(s);
}
inline Kind inspect(const QString&prompt){
    using A=ClauseCertificate::Act;
    const auto parsed=ClauseCertificate::classify(prompt);
    if(!parsed.complete)return ClauseCertificate::discussionHeadSyntax(prompt)?Kind::Clarify:Kind::Unclaimed;
    bool answer=false,wrapper=false,ambiguous=false,edit=false,global=false,other=false;
    for(const auto&span:parsed.spans){
        const auto raw=ClauseCertificate::text(prompt,span),masked=ClauseCertificate::masked(prompt,span);
        const auto s=ClauseCertificate::speechHead(masked);
        const bool quoted=raw!=masked||raw.contains(u'《')||raw.contains(u'》');
        const bool head=ClauseCertificate::discussionHeadSyntax(raw);
        const auto observation=ObservationNeed::inspectPurpose(raw,masked);
        const bool abstract=!quoted&&!projectFacts(s)&&!observation.source()&&
            // Preview arbitration may classify a broader wrapper as Help.
            // That does not broaden this installed abstract-discussion class.
            (head?ClauseCertificate::generalDiscussionSyntax(raw):
             (abstractOptions(raw)||(span.act==A::QueryNow&&observation.kind==ObservationNeed::Kind::Help)));
        if(abstract){answer=true;continue;}
        // “只解释” limits the answer. It cannot independently request a
        // consultation, media access or a write.
        if(!quoted&&span.act==A::QueryNow&&
           (s=="只解释"||s=="只说明"||s=="仅解释"||s=="只回答")){global=true;continue;}
        if(head){wrapper=true;ambiguous=true;continue;}
        if(span.act==A::GlobalHold){global=true;other|=protectionCarriesSource(s);continue;}
        if(span.act==A::Deferred){other|=!neutralDeferred(raw);continue;}
        if(span.act==A::LocalHold){other|=protectionCarriesSource(s);continue;}
        if(span.act==A::EditNow&&!quoted){edit=true;continue;}
        other=true;
    }
    if(!answer&&!wrapper)return Kind::Unclaimed;
    // Explicit present edit (with or without local peer protections) stays
    // with its existing independent owner. Contradictory global hold never
    // permits a write. An embedded/quoted proposal doesn't become an edit.
    if(edit)return global?Kind::Clarify:Kind::Unclaimed;
    if(ambiguous||other||!answer)return Kind::Clarify;
    return Kind::Answer;
}
// Only the already-qualified pure abstract Answer may suppress the
// legacy coarse passiveForeign bit for an exact neutral Deferred clause.
// No other project routing check is changed.
inline bool neutralDeferredForPureAdvice(const QString&turn,const QString&clause){
    return available()&&inspect(turn)==Kind::Answer&&neutralDeferred(clause);
}
} // namespace ConsultationIntent
