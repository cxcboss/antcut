#pragma once

#include <QList>
#include <QRegularExpression>
#include <QString>
#include <QStringView>
#include <QtGlobal>

// Owner utterance boundaries, not write authority. All offsets address the
// immutable original UTF-16 text. The same clauses can drive separate edit
// and observation verifiers without interpreting a verb inside a literal.
namespace ClauseCertificate {
// Shared profile also consumes CJK book-title quote delimiters as literal
// data; role labels cannot become an unrelated speech act.
inline bool ownerArbitrationEnabled(){return qEnvironmentVariableIntValue("ANTCUT_OWNER_TURN_ARBITRATION_ENABLE")==1;}
enum class Act { EditNow, LocalHold, GlobalHold, QueryNow, Deferred, Topic, Unknown };
struct Span { qsizetype start=0,length=0; Act act=Act::Unknown; };
struct Turn { QList<Span> spans; bool complete=false; };
inline QString text(const QString &s,const Span &span) { return s.mid(span.start,span.length); }
inline QChar quoteEnd(QChar c){
    if(c==u'《'&&ownerArbitrationEnabled())return u'》';
    if(c==u'「')return u'」';
    if(c==u'『')return u'』';
    if(c==u'“')return u'”';
    if(c==u'‘')return u'’';
    if(c==u'"')return u'"';
    return {};
}
inline QString masked(const QString &s,const Span &span) {
    auto result=text(s,span);QChar quote;
    for(auto &c:result){
        if(!quote.isNull()){
            const bool closes=c==quote;c=u' ';if(closes)quote=QChar();continue;
        }
        quote=quoteEnd(c);if(!quote.isNull())c=u' ';
    }
    return result;
}
inline bool has(const QString &s,const QRegularExpression &r){return r.match(s).hasMatch();}
inline QString speechHead(QString s){
    static const QRegularExpression prefix(QStringLiteral(
        R"(^(?:(?:而且|不过|但是|但|并且|同时|然后|随后|接着|并|也|请你|麻烦您|麻烦你|麻烦|请|现在|目前|当前|这次|本次|马上|立刻|先|再)\s*)+)"));
    s=s.trimmed();s.remove(prefix);return s.trimmed();
}
inline bool explicitNoAddition(const QString&clause){
    auto s=speechHead(clause);s.remove(QRegularExpression(QStringLiteral("\\s+")));
    static const QRegularExpression noNew(QStringLiteral(
        R"(^(?:不要|不用|不需要|不必|禁止|别|不)(?:(?:再|额外|新增|添加|增加|加上|加|生成|配上|配|使用|新))*?(?:背景音乐|配乐|音乐|BGM|字幕|旁白|配音|转场)(?:都不要|也不要|即可|就行)?$)"));
    return noNew.match(s).hasMatch();
}
// Answer delivery is a speech act, not a document operation. Require a
// bounded observed-content object and a reply destination; neither arbitrary
// "给我" nor a quoted replacement string can qualify.
inline bool observedAnswerDelivery(const QString&raw){
    const auto s=speechHead(raw);
    static const QRegularExpression answer(QStringLiteral(
        R"(^(?:(?:请|帮我|替我|把|将|直接|只|仅|原样|逐字|完整|准确|听写|识别|读出|抄出|整理一下)\s*)*(?:(?:你)?(?:听到|听见|听清|看到|看见|识别到|读到|听出来|看出来)的(?:那句|那段|这些|那些)?(?:原话|话|内容|台词|文字|字|字样|句子|词语)|(?:原声|录音|音频)(?:里的|中的|的)?(?:原话|台词|话|内容|文字)|(?:画面|屏幕|字卡|招牌)(?:上的|里的|中的|的)?(?:文字|字样|字|内容)|(?:原话|听写结果|转录结果|识别结果|文字内容|听到的话|听到的原话))(?:原样|逐字|完整|准确|直接)?(?:发|给|告诉|回复|回答|说|念|提供|返回)(?:给)?我(?:就好|就行|即可)?$|^(?:只|仅|直接)?(?:给我|提供给我|返回给我|发给我|告诉我|回复我)(?:你)?(?:听到|听见|看到|看见|识别到|读到|听出来|看出来)的(?:那句|那段|这些|那些)?(?:原话|话|内容|台词|文字|字|字样|句子|词语)(?:就好|就行|即可)?$|^(?:只|仅|直接)(?:返回|提供|回复|输出|回答)(?:你)?(?:听到|听见|看到|看见|识别到|读到)的(?:原话|话|文字|内容|字样)(?:就好|就行|即可)?$)"));
    return answer.match(s).hasMatch();
}
// A request for options/ideas is an answer request even when the subject
// discusses an editing operation. Consume the full delivery phrase; an
// independent imperative or deferred condition cannot hide inside it.
inline bool adviceDelivery(const QString&raw){
    auto t=speechHead(raw);
    static const QRegularExpression delivery(QStringLiteral(
        R"(^(?:(?:帮我|替我|请您|请你|请|麻烦你|麻烦)\s*)*(?:给(?:我)?|提供(?:给我)?|列出|提出|推荐)\s*((?:[0-9０-９一二两三四五六七八九十]+(?:个|种|份|条|套))?[^，。；！？!?\n]{0,64}?)(?:建议|方案|思路|选项|方向)(?:供我选择|让我选|先看看|就好|就行|即可)?$)"));
    auto m=delivery.match(t);if(!m.hasMatch())return false;
    const auto subject=m.captured(1);
    static const QRegularExpression secondAction(QStringLiteral(
        R"((?:然后|随后|接着|同时|并且|顺便|(?:并|再)(?:给|提供|列出|提出|删除|修改|添加|执行|导出|剪|做)|确认后|批准后|等我|直接执行|实际应用))"));
    return !secondAction.match(subject).hasMatch();
}
// Discussion is a speech-act wrapper, never current effect authority.
// Only fully consumed abstract editing topics are non-source consultation.
// A concrete target/action discussed inside the wrapper is unresolved until
// the owner supplies an independent answer request or actual imperative.
inline bool discussionEnabled(){return qEnvironmentVariableIntValue("ANTCUT_OWNER_DISCUSSION_CONTRACT_ENABLE")==1;}
inline bool discussionHeadSyntax(const QString&raw){
    static const QRegularExpression head(QStringLiteral(
        R"(^(?:(?:(?:我|我们)(?:想|希望)?|咱们|跟我|和我|帮我|替我|先|只|仅|只想|仅想|先只|先仅|一起|简单|深入)\s*)*(?:讨论|探讨|聊聊|聊一聊|谈谈|谈一谈|交流)(?:一下|下)?(?:关于|有关|一下关于)?\s*)"));
    return head.match(speechHead(raw)).hasMatch();
}
inline bool discussionHead(const QString&raw){return discussionEnabled()&&discussionHeadSyntax(raw);}
// Identify the head of an advisory speech act independently of the
// subject it evaluates. A bare owner desiderative and polite variants are
// treated uniformly; these are not positive editor operation heads.
inline QString advisoryVerb(const QString &raw){
    if(!ownerArbitrationEnabled())return {};
    const auto t=speechHead(raw);
    static const QRegularExpression head(QStringLiteral(
        R"(^(?:(?:我|我们|你|您|咱们|帮我|替我|给我|和我|跟我|想|希望|只|仅|一起|简单|认真|仔细|深入|能否|能不能|可以)\s*)*(?<verb>讨论|探讨|聊聊|聊一聊|谈谈|谈一谈|交流|评价|评估|点评|审阅|审视|复盘|回顾|分析|检查|看看|看一看|反馈一下)(?:一下|下)?(?:关于|有关|一下关于)?\s*(?=\S))"));
    return head.match(t).captured("verb");
}
inline bool advisoryReviewHead(const QString&raw){return !advisoryVerb(raw).isEmpty();}
inline bool advisoryDiscussionHead(const QString&raw){
    const auto v=advisoryVerb(raw);
    return QStringList{"讨论","探讨","聊聊","聊一聊","谈谈","谈一谈","交流"}.contains(v);
}
inline bool discussionAnswerSubject(const QString &raw){
    if(!ownerArbitrationEnabled()||(!discussionHead(raw)&&!advisoryReviewHead(raw)))return false;
    const auto s=speechHead(raw);
    // A conversational wrapper with no independent affirmative command may
    // carry an advisory objective. It must not hide an embedded second
    // operation or deferred action; a separate source scope decides reads.
    static const QRegularExpression embeddedAct(QStringLiteral(
        R"((?:但是|不过|而且|然后|接着|随后|同时|并且|顺便|(?:直接|马上|立即|实际|顺便|再)(?:执行|应用|导出|保存|删除|修改|裁剪|静音|生成|添加)|确认后|批准后|等我|待我|未经确认|[；;]))"));
    return s.size()<=256&&!embeddedAct.match(s).hasMatch()&&s!=QStringLiteral("讨论")&&
        !s.endsWith(QStringLiteral("一下"));
}
inline bool generalDiscussionSyntax(const QString&raw){
    const auto text=speechHead(raw);
    static const QRegularExpression subject(QStringLiteral(
        R"(^(?:(?:(?:我|我们)(?:想|希望)?|咱们|跟我|和我|帮我|替我|先|只|仅|只想|仅想|先只|先仅|一起|简单|深入)\s*)*(?:讨论|探讨|聊聊|聊一聊|谈谈|谈一谈|交流)(?:一下|下)?(?:关于|有关|一下关于)?\s*(?:视频(?:的)?剪辑|剪辑(?:思路|方案|方法|原则|技巧|策略|节奏|风格|工作流)?|叙事结构|镜头衔接|转场选择|画面风格|字幕设计|声音设计|配乐选择|色彩搭配|(?:如何|怎么|怎样)(?:剪辑视频|剪辑|安排镜头|设计字幕|选配乐|选择转场))(?:的话题|的问题|就好|即可|吧)?$)"));
    return subject.match(text).hasMatch();
}
inline bool generalDiscussion(const QString&raw){return discussionEnabled()&&generalDiscussionSyntax(raw);}
// A completed statement of decision is neutral discourse. It cannot grant
// a native action on its own, and the exact subsequent clause still has
// to independently supply its operation and target.
inline bool decidedDiscourse(const QString&raw){
    static const QRegularExpression decided(QStringLiteral(
        R"(^(?:我|我们)?(?:现在|已经|终于|刚刚)?(?:想(?:好|清楚|明白)了|决定(?:好)?了|确定(?:好)?了|选(?:定|好)了)$)"));
    return decided.match(raw.trimmed()).hasMatch();
}
// Negative polarity belongs to a bounded current operation. Distinguish
// the whole editable document from an individual target/property. Do not
// recognize "not only", hypothetical language, or another positive clause
// as a hold; a hold grants no native command or source access.
inline Act negativeMutation(const QString &text){
    static const QRegularExpression operation(QStringLiteral(
        R"rx(^(?:(?:我|我们|只|仅|暂时|还|先|实际|直接|真正|任何|再)\s*)*(?:不要|不用|无需|不必|不想|不打算|不允许|别|禁止|不)\s*(?:(?:实际|直接|真正|立刻|马上|再|重新|再次)\s*)*(?<verb>调整|编辑|处理|重排|重剪|修整|修剪|裁剪|剪短|缩短|移除|删除|更换|替换|降低|提高|增加|新增|添加|插入|设置|生成|合成|修改|改动|更改|变更|执行|操作|应用|写入|导出|动手|剪辑|关掉|静音|动|改|删|剪|做)(?<object>[^，。；！？!?\n]*)$)rx"));
    const auto m=operation.match(text);if(!m.hasMatch())return Act::Unknown;
    const auto object=m.captured("object").trimmed();
    static const QRegularExpression global(QStringLiteral(
        R"rx(^(?:现有|当前|原有|原来|原|这个|本|整个|全部|任何|的)*(?:草稿|时间线|项目|工程|视频|片子|内容|东西)?$)rx"));
    // Additive component and export holds protect that activity, not
    // every other independently affirmed edit in the same owner turn.
    static const QRegularExpression globalVerb(QStringLiteral(
        R"rx(^(?:调整|编辑|处理|修整|修改|改动|更改|变更|执行|操作|应用|写入|动手|剪辑|动|改|剪|做)$)rx"));
    if(global.match(object).hasMatch())return globalVerb.match(m.captured("verb")).hasMatch()?Act::GlobalHold:Act::LocalHold;
    static const QRegularExpression additionalAct(QStringLiteral(
        R"rx((?:但是|不过|而且|然后|接着|随后|同时|并且|顺便|但|却|而|并|再)\s*(?:把|将|给|对|实际|直接|要)?[^，。；！？!?\n]{0,28}(?:调整|编辑|处理|重排|重剪|修整|修剪|裁剪|剪短|缩短|移除|删除|更换|替换|降低|提高|增加|新增|添加|插入|设置|生成|合成|修改|改动|更改|变更|执行|操作|应用|写入|导出|静音|剪辑))rx"));
    if(additionalAct.match(object).hasMatch())return Act::Unknown;
    static const QRegularExpression target(QStringLiteral(
        R"rx((?:片段|镜头|视频|画面|原片|素材|字幕|文字|音轨|原声|声音|配乐|音乐|音效|旁白|配音|音量|转场|贴纸|时长|长度|起止|时间|位置|比例|色彩|颜色|速度|淡入|淡出))rx"));
    return target.match(object).hasMatch()?Act::LocalHold:Act::Unknown;
}
inline Act classifySpan(const QString &raw,bool question){
    const auto s=speechHead(raw);
    if(s.isEmpty())return Act::Unknown;
    static const QRegularExpression conditional(QStringLiteral(
        R"(^(?:如果|假如|假设|若是|要是|等到|等我|待我|等我们|待我们|确认后|批准后|确认之前|批准之前|未经确认))"));
    static const QRegularExpression future(QStringLiteral(
        R"(^(?:(?:我|我们)(?:会|将|准备|打算|计划|考虑|想)?(?:自己)?(?:稍后|晚点|之后|以后|回头|过会儿|下次|明天|到时候)|(?:稍后|晚点|待会儿?|以后|未来|回头|过一会儿?|下次|下一轮|明天|到时候)(?:我|我们|你|您)?|(?:我|我们)(?:自己)?(?:会|将|打算|准备|计划|考虑|决定)|(?:由我|由我们)(?:自己|来)?)(?:再|才|会|将|自己|准备|打算|考虑|决定|确认|处理)*)"));
    static const QRegularExpression guard(QStringLiteral(
        R"(^(?:(?:我|我们|只|暂时|目前|当前|先|还|实际|直接|真正|任何|再)\s*)*(?:不要|不用|无需|不必|不想|不打算|不允许|别|禁止|不)(?:(?:实际|直接|真正|任何|立刻|马上|再)\s*)*(?:动手|执行|操作|应用|写入|改动|修改|更改|动|改|剪辑|剪|做)(?:现有|当前|原来|原|这个|本|整个|全部|任何|的)*(?:草稿|时间线|项目|视频|片子|内容|东西)?$)"));
    static const QRegularExpression onlyRead(QStringLiteral(
        R"(^(?:(?:我|我们)(?:现在|当前|这次)?)?(?:只|仅)(?:想|需|需要|要)?(?:给(?:我)?(?:建议|方案)|提供(?:建议|方案)|做方案|预览|看|查|听|问|解释|说明|告诉我|回答))"));
    static const QRegularExpression readHead(QStringLiteral(
        R"(^(?:(?:请问|我想知道|我想问|想知道|想了解|你觉得|我能|我可以)|(?:(?:我|我们)(?:想|希望)|(?:帮我|替我|给我|请问|能否|你能|可以|能不能|可不可以|只|仅|先|再))*\s*(?:怎么|如何|怎样|为什么|问一下|告诉我|说说|讲讲|教我|解释|说明|查询|查一下|查下|查看|看一下|看下|看看|看一看|听一下|听听|听一听|听下|了解|列出|统计|汇总|核查|核对|检查|确认一下|提(?:个|几个)?(?:建议|方案))))"));
    static const QRegularExpression questionWord(QStringLiteral(
        R"(怎么|如何|怎样|为什么|何时|何地|何处|何故|何人|何物|谁|什么|啥|哪(?:个|些|一|段|条|行|儿|里|边)|多(?:少|长|久|大|宽|高)|几(?:秒|毫秒|个|段|条|行|分钟|种|处|轨)|是否|有没有|有无|是不是|能否|可否|会不会|能不能|可不可以|要不要|(?:吗|么)$)"));
    static const QRegularExpression directRequest(QStringLiteral(
        R"(^(?:(?:你|您)?(?:能不能|可不可以|可以不可以|能否|可以|能|是否能)(?:帮我|替我|请你|直接|为我)|帮我|替我|给我|把|将|只把|仅把|只让|让|使))"));
    static const QRegularExpression negative(QStringLiteral(
        R"(^\s*(?:(?:我|我们|帮我|把|将|只|仅|暂时|还|先)\s*)*(?:不要|不用|无需|不必|不想|不打算|不允许|别|禁止|不是|不改|不删|不剪|不静音|不动|不听|不看|不读|不重排|不导出|跳过|保留原|保持))"));
    static const QRegularExpression negativeSuffix(QStringLiteral(
        R"((?:别碰|别动|别(?:再)?变|不要(?:动|改|删|听|看|读|处理|删除|静音|变)|不用(?:动|改|听|看|删|处理|变)|不(?:动|改|变|删|听|读|看|处理|修改)|原样|保持(?:原样|不变|原状)?)\s*$)"));
    static const QRegularExpression operation(QStringLiteral(
        R"(静音|无声|关掉|关了|关闭|剪短|缩短|截短|裁短|裁剪|修剪|剪掉|剪去|裁去|删掉|删去|删除|移除|去掉|拿掉|调(?:低|高|整|大|小|到|为|成)|(?:音量|淡入|淡出)(?:设置|设|调|改)?|降(?:低|成|到|为|一半)|减少|提高|减半|增加|改(?:写|为|成|掉)|替换|换(?:为|成)|写(?:成|为)|生成|新增|添加|插入|设置|制作|导出|重排|重剪|剪辑|(?:先|只)?留(?:下|前|后|最后|最前|\d|半)|保留(?:前|后|最后|最前|半|\d|一|二|两|三|四|五|六|七|八|九|十)|(?:剪|做|整理)(?:成|出|为))"));
    static const QRegularExpression ordinalTopic(QStringLiteral(
        R"(^(?:(?:把|将|给|对|关于|对于)?\s*)(?:(?:倒数)?第[0-9０-９零〇一二两三四五六七八九十百]+(?:个|段|条|行|首)(?:的)?(?:视频片段|视频|镜头|字幕|文字|音频|音轨|配乐|音乐|背景音乐|旁白|配音|原声|音效|片段|素材|原片)?|(?:当前)?(?:选中|所选)(?:的)?(?:片段|视频|字幕|音频|旁白|配音|音轨)?|这段|那段|刚才那段|它|原片|原声|原视频|视频|素材|画面|字幕|音频|音乐|时间线)$)"));
    static const QRegularExpression protectedProperty(QStringLiteral(
        R"(^(?:(?:把|将)?(?:倒数)?第[0-9０-９零〇一二两三四五六七八九十百]+(?:个|段|条|行|首)[^，。；！？!?]{0,16}|(?:价格|售价|原价|时长|长度|开始和结束时刻|起止时间|入点|出点|原声|音量|画面|字幕|背景声轨))(?:不要|不用|别|不必)(?:再)?(?:改成|改为|改|变成|变|静音|调低|调高|删除|处理|重新)[^，。；！？!?]*$)"));
    static const QRegularExpression boundedTopic(QStringLiteral(
        R"(^(?:(?:倒数)?第[0-9０-９零〇一二两三四五六七八九十百]+(?:个|段|条|行|首)(?:的)?(?:视频片段|视频|镜头|画面|字幕|音频|片段)?|(?:最后|首|中间)(?:一(?:个|条|段))?(?:视频|镜头|画面|字幕|片段)|(?:刚才|刚刚|刚改|刚编辑|上次)(?:改过的|编辑过的|的)?(?:那条|那段|价格|售价)?(?:视频|字幕|片段))(?:(?:开场|开头|头上|前面)(?:有点|稍微|太|比较)?(?:拖沓|拖|慢|长)|我留着|留着|我保留|要保留|加一个空格|加空格|加个空格|整理文字)$)"));
    static const QRegularExpression shortLiteralEdit(QStringLiteral(
        R"((?:字幕|文字|第[0-9０-９零〇一二两三四五六七八九十百]+行)(?:只)?(?:改|写|换)\s*$|^(?:改|写|换)\s*$)"));
    const auto negated=negativeMutation(s);
    if(!question&&negated!=Act::Unknown)return negated;
    if(has(s,guard))return Act::GlobalHold;
    if(has(s,onlyRead)||observedAnswerDelivery(s)||adviceDelivery(s))return Act::QueryNow;
    if(has(s,conditional))return (question||has(s,questionWord))?Act::QueryNow:Act::Deferred;
    if(!question&&decidedDiscourse(s))return Act::Topic;
    if(has(s,future))return Act::Deferred;
    if(generalDiscussion(s))return Act::QueryNow;
    // Do not let embedded effect vocabulary fall through to the generic
    // lexical mutation classifier. This does not open the source bin.
    if(discussionHead(s)||(advisoryReviewHead(s)&&!has(s,readHead)))
        return question&&discussionAnswerSubject(s)?Act::QueryNow:Act::Unknown;
    // Negative scopes are protections, unless the owner asks whether a
    // negated state/action is possible. A literal is already masked.
    if(has(s,readHead)||((question||has(s,questionWord))&&!has(s,directRequest)))return Act::QueryNow;
    if((qEnvironmentVariable("ANTCUT_OWNER_ROUTE_ENABLE")=="1"&&qEnvironmentVariable("ANTCUT_CLAUSE_AUTHORITY_ENABLE")=="1"&&qEnvironmentVariable("ANTCUT_TYPED_INTENT_ENABLE")=="1"&&explicitNoAddition(s))||
       has(s,negative)||has(s,negativeSuffix)||has(s,protectedProperty))return Act::LocalHold;
    if(has(s,boundedTopic))return Act::Topic;
    if(has(s,shortLiteralEdit))return Act::EditNow;
    if(has(s,operation)||has(s,directRequest)||has(s,QRegularExpression(QStringLiteral(R"(^(?:只)?(?:删|剪|裁|改|挪|移|缩|截|调|加)(?:第|选|这|那|刚才|名为|名称|[0-9０-９]))"))))return Act::EditNow;
    if(has(s,ordinalTopic))return Act::Topic;
    return Act::Unknown;
}
// A complete current-locator shortening request may express an observed
// problem and desired pace in two clauses, without an explicit edit verb.
// Recognize the whole speech act, not either fragment in isolation. This
// parser never resolves a timeline row or grants a write/source range.
inline bool directionalShortenSpeech(const QString &prompt){
    const auto text=prompt.trimmed();
    if(text.isEmpty()||text.size()>256)return false;
    // A single ordinal video locator (bare 段/个 are existing shorthand)
    // or an explicit current selection. Historical/future/conditional,
    // quoted data, questions, new actions and precise time/speed amounts
    // are deliberately outside this grammar.
    static const QString lead=QStringLiteral(R"((?:(?:请你|请|帮我|麻烦你|麻烦|现在|这次)\s*)*(?:把|将)?\s*)");
    static const QString locator=QStringLiteral(R"((?:(?:倒数)?第[0-9０-９零〇一二两三四五六七八九十百]+(?:(?:段|个)(?:的)?(?:视频片段|视频|镜头|画面)?|条(?:的)?(?:视频片段|视频|镜头|画面))|(?:当前)?(?:选中的视频|选中片段|所选片段|当前片段|这一段|这个片段)))");
    static const QString diagnosis=QStringLiteral(R"((?:太长|有点长|过长|(?:有点|有些|太|比较)?拖沓)(?:了)?)");
    static const QString action=QStringLiteral(R"((?:节奏(?:快一点|快一些|更快)|更紧凑|短一点|短一些|(?:剪短|缩短)(?:一点|一些)?))");
    // Keep an explicit unchanged-peer reminder as protection, not an
    // extra active operation. No free-form suffix is silently consumed.
    static const QString hold=QStringLiteral(R"((?:\s*[，,]\s*(?:其他|其余)(?:所有)?(?:片段|视频|镜头|轨道)?(?:保持原样|保持不变|不动|不变|别动))?)");
    static const QRegularExpression combined(QStringLiteral("^")+lead+locator+QStringLiteral("\\s*")+
        diagnosis+QStringLiteral(R"(\s*[，,]\s*)")+action+hold+QStringLiteral(R"(\s*[。！!]?\s*$)"));
    static const QRegularExpression direct(QStringLiteral("^")+lead+locator+QStringLiteral(R"(\s*(?:剪短|缩短)(?:一点|一些)?)")+
        hold+QStringLiteral(R"(\s*[。！!]?\s*$)"));
    static const QRegularExpression actionFirst(QStringLiteral("^")+lead+QStringLiteral(R"((?:剪短|缩短)\s*)")+locator+
        QStringLiteral(R"((?:一点|一些)?)")+hold+QStringLiteral(R"(\s*[。！!]?\s*$)"));
    if(combined.match(text).hasMatch()||direct.match(text).hasMatch()||actionFirst.match(text).hasMatch())return true;
    if(!ownerArbitrationEnabled())return false;
    // The same existing one-row discretionary trim can be stated as a
    // locator topic followed by its present operation. Partition exact
    // non-mutating peer constraints before binding; their ordering cannot
    // turn them into an edit. A clip, guard or operation remains mandatory.
    static const QRegularExpression topic(QStringLiteral("^")+lead+locator+QStringLiteral("$"));
    static const QRegularExpression diagnosed(QStringLiteral("^")+lead+locator+QStringLiteral("\\s*")+diagnosis+QStringLiteral("$"));
    static const QRegularExpression operation(QStringLiteral("^(?:帮我|替我|请)?(?:剪短|缩短)(?:一点|一些|点)?$"));
    static const QRegularExpression inPlace(QStringLiteral(R"(^(?:其他|其余)(?:所有)?(?:片段|视频|镜头|轨道)?(?:保持原样|保持不变|不动|不变|别动)$)"));
    const auto parts=text.split(QRegularExpression(QStringLiteral("[，,；;。！!]")),Qt::SkipEmptyParts);
    if(parts.size()<2||parts.size()>5)return false;
    QStringList core;for(const auto&part:parts){const auto t=part.trimmed();if(!inPlace.match(t).hasMatch())core.append(t);}
    if(core.size()==1)return direct.match(core.first()).hasMatch()||actionFirst.match(core.first()).hasMatch();
    if(core.size()!=2)return false;
    return (topic.match(core.first()).hasMatch()&&operation.match(core.last()).hasMatch())||
        (diagnosed.match(core.first()).hasMatch()&&(operation.match(core.last()).hasMatch()||
             QRegularExpression(QStringLiteral("^")+action+QStringLiteral("$")).match(core.last()).hasMatch()));
}
// A repeat-direction action explicitly relates to a prior trim. Optional
// protection clauses name existing fields/roles only; they confer no new
// write targets. Numeric, conditional, reference-to-selection, conflicting
// new actions, and questions are deliberately not this grammar.
inline bool priorDirectionalShortenSpeech(const QString&prompt) {
    const auto text=prompt.trimmed();
    if(text.isEmpty()||text.size()>256)return false;
    static const QString repeat=QStringLiteral(R"((?:(?:请|帮我|麻烦你)\s*)*(?:再|继续)\s*(?:(?:剪短|缩短|裁短|修短|短)(?:一点|一些|点)?))");
    static const QString role=QStringLiteral(R"((?:(?:刚才|刚刚|现有|原有|已有|原来|当前)(?:的)?)?(?:字幕|字幕文字|全部字幕|其他片段|其余片段|其他视频|其余视频|其他轨道|其余轨道))");
    static const QString protect=QStringLiteral(R"((?:(?:保留|保持)\s*)%1(?:原样|不变)?|%1(?:保持原样|保持不变|不动|不改|不变|别动))").arg(role);
    static const QRegularExpression complete(QStringLiteral("^")+repeat+
        QStringLiteral("(?:\\s*[，,；;]\\s*(?:")+protect+QStringLiteral("))?\\s*[。！!]?\\s*$"));
    return complete.isValid()&&complete.match(text).hasMatch();
}
inline Turn classify(const QString &prompt){
    Turn result;
    if(prompt.isEmpty()||prompt.size()>4096)return result;
    QChar quote;qsizetype start=0;bool conditional=false;
    auto appendSpan=[&](qsizetype end,bool question,bool hard){
        auto lo=start,hi=end;
        while(lo<hi&&prompt.at(lo).isSpace())++lo;
        while(hi>lo&&prompt.at(hi-1).isSpace())--hi;
        if(lo<hi){
            Span span{lo,hi-lo};const auto m=masked(prompt,span);
            span.act=classifySpan(m,question);
            // An antecedent must never authorize its consequent. A chain
            // of conditionals can still end in a present question.
            static const QRegularExpression antecedent(QStringLiteral(R"(^(?:如果|假如|假设|要是|若是|等到|等我|待我|等我们|待我们|未经确认|确认后|批准后))"));
            conditional|=has(speechHead(m),antecedent);
            if(conditional&&span.act==Act::EditNow)span.act=Act::Deferred;
            result.spans.append(span);
        }
        if(hard)conditional=false;
    };
    for(qsizetype i=0;i<prompt.size();++i){
        const auto c=prompt.at(i);
        if(!quote.isNull()){if(c==quote)quote=QChar();continue;}
        quote=quoteEnd(c);if(!quote.isNull())continue;
        if(QStringLiteral("，,；;。！!？?\n").contains(c)){
            // Numeric thousands separators must not divide the value.
            if(c==u','&&i>0&&i+1<prompt.size()&&prompt.at(i-1).isDigit()&&prompt.at(i+1).isDigit())continue;
            const bool question=c==u'？'||c==u'?';
            appendSpan(i,question,QStringLiteral("；;。！!？?\n").contains(c));start=i+1;continue;
        }
        // Connectors introduce a new clause only when the suffix actually
        // starts with a directive/hold/read predicate, not merely a noun.
        // "淡入和淡出", literal names and ranges remain indivisible.
        static const QRegularExpression connector(QStringLiteral(
            R"(^(?:但是|不过|并且|随后|然后|接着|同时|但|(?:以及|和)(?=(?:把|将))|并(?=(?:把|将|再|让|别|不要|不动|只|静音|删|剪|调|改|留|保留|设置|告诉|说明))))"));
        const auto tail=QStringView(prompt).mid(i);
        const auto connection=connector.matchView(tail);
        if(i>start&&connection.hasMatch()){
            const auto prefix=masked(prompt,{start,i-start}).trimmed();
            // Avoid treating conjunctions inside a question or a
            // conditional as a new independent action.
            const auto p=classifySpan(prefix,false);
            const auto suffix=masked(prompt,{i+connection.capturedLength(),prompt.size()-i-connection.capturedLength()});
            if(p==Act::EditNow||p==Act::LocalHold||p==Act::GlobalHold||p==Act::Topic||(p==Act::QueryNow&&classifySpan(suffix,false)==Act::EditNow)){
                appendSpan(i,false,false);i+=connection.capturedLength()-1;start=i+1;
            }
        }
        if(result.spans.size()>16)return {};
    }
    if(!quote.isNull())return {};
    appendSpan(prompt.size(),false,true);
    result.complete=!result.spans.isEmpty()&&result.spans.size()<=16;
    if(result.complete&&ownerArbitrationEnabled()){
        // Resolve discussion only in the context of the complete utterance:
        // an independent present query or explicit document-wide hold makes
        // the wrapper advisory. Never turn a mixed affirmative task into read.
        bool answer=false,edit=false,unresolved=false;
        for(const auto&span:result.spans){
            answer|=span.act==Act::QueryNow||span.act==Act::GlobalHold;
            edit|=span.act==Act::EditNow;
            unresolved|=span.act==Act::Unknown&&!discussionAnswerSubject(masked(prompt,span));
        }
        if(answer&&!edit&&!unresolved)for(auto&span:result.spans)
            if(span.act==Act::Unknown&&discussionAnswerSubject(masked(prompt,span)))span.act=Act::QueryNow;
    }
    return result;
}
// Conservative terminal-only evidence of an owner imperative where the
// ordinary speech classifier left the predicate Unknown. Recognize an
// explicit recipient/target followed by a mutation head, not an effect
// vocabulary. This is an obligation to prove a result, never permission to
// grant a native command, inspect additional footage, or expand scope.
inline bool terminalEditSyntax(const QString &prompt){
    const auto turn=classify(prompt);
    if(!turn.complete)return false;
    static const QRegularExpression predicate(QStringLiteral(
        R"rx(^(?:给|为|对)\s*(?:(?:倒数)?第[0-9０-９零〇一二两三四五六七八九十百]+(?:个|段|条|行|首)(?:的)?|(?:当前|现有|所选|选中|这段|那段|这条|那条)(?:的)?)(?:视频片段|视频|影片|镜头|画面|时间线|素材|片段|字幕文字|字幕|音轨|音频|原声|旁白|配音|配乐)\s*(?:加(?:上|入)?|套(?:上)?|换(?:成|为|掉)?|改(?:成|为)?|调(?:成|到|高|低)?|设(?:为|成)?|移(?:到)?|做(?:成|个)?|删(?:掉)?|去掉)\s*[^，。；！？!?\n]{1,80}$)rx"));
    static const QRegularExpression nonCurrent(QStringLiteral(
        R"rx((?:已经|曾经|之前|上次|以后|未来|等我|确认后|如果|假如|是否|会不会|应该不应该|能否|怎么|如何|怎样|做法|教程|方案|建议|(?:加(?:上|入)?|套(?:上)?|换|改|调|设|移|做(?:成)?|删)(?:了|过)))rx"));
    // An unrelated question, past statement or deferred clause must not
    // erase a distinct present imperative. Only a genuine global hold
    // cancels the write obligation. Track conditional antecedent scope
    // separately across soft boundaries, matching classify()'s hard
    // sentence boundaries; an unrecognized conditional consequent must
    // not be mistaken for a present action.
    static const QRegularExpression antecedent(QStringLiteral(
        R"rx(^(?:如果|假如|假设|若是|要是|等到|等我|待我|等我们|待我们|未经确认|确认后|批准后|确认之前|批准之前))rx"));
    static const QRegularExpression hardBoundary(QStringLiteral("[；;。！!？?\n]"));
    bool found=false,conditional=false;qsizetype cursor=0;
    for(const auto &span:turn.spans){
        if(hardBoundary.match(prompt.mid(cursor,span.start-cursor)).hasMatch())conditional=false;
        cursor=span.start+span.length;
        if(span.act==Act::GlobalHold)return false;
        const auto raw=text(prompt,span),m=masked(prompt,span);
        const auto h=speechHead(m);
        conditional|=antecedent.match(h).hasMatch();
        if(span.act!=Act::Unknown||conditional||raw!=m)continue;
        if(predicate.match(h).hasMatch()&&!nonCurrent.match(h).hasMatch())found=true;
    }
    return found;
}

}
