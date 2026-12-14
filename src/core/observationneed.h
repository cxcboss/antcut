#pragma once
#include "../clausecertificate.h"
#include <QJsonArray>
#include <QJsonObject>
#include <QRegularExpression>
#include <QStringList>
#include <algorithm>

// Read necessity alone. No path, edit ID or writer authority is produced.
// A mixed/current edit is handled by the independent host admission gate.
namespace ObservationNeed {
inline bool strict() {
    return qEnvironmentVariable("ANTCUT_READ_EVIDENCE_SELECTION_ENABLE")=="1" &&
        qEnvironmentVariable("ANTCUT_OBSERVATION_NECESSITY_ENABLE")=="1";
}
enum class Kind { Metadata, Help, Simulation, Speech, VisualText, VisualScene, VisualTone, Compare, Unknown };
struct Purpose {
    QString text;
    bool speech=false, visualText=false, visualScene=false, visualTone=false, comparison=false, captionCompare=false, exactFact=false;
    QString query;
    Kind kind=Kind::Unknown;
    bool source() const {return speech||visualText||visualScene||visualTone;}
};
struct Turn {
    QList<Purpose> purposes;
    QStringList exclusions;
    bool complete=false, currentEdit=false, unknown=false;
    bool hasSource() const {
        for(const auto &p:purposes)if(p.source())return true;
        return false;
    }
};
inline bool matches(const QString&s,const char*pattern){return QRegularExpression(QString::fromUtf8(pattern)).match(s).hasMatch();}
// This is a question about the value of the resolved source material,
// not permission to remove it. The named clip has no independent goal
// attached merely because the owner asks what would be lost.
inline bool contentLossQuestion(const QString&s){
    return matches(s,"(?:剪掉|删除|删掉|去掉|移除|不保留)")&&
        matches(s,"会不会|是否|会否|会不会有|会不会少|会损失|会丢失|会少|有什么影响|[吗么？?]")&&
        matches(s,"信息|内容|重点|关键|完整|意思|含义")&&!matches(s,"原声不看|仅看画面|只看画面|仅听原声|只听原声");
}
inline bool sameSentence(const QString&prompt,const ClauseCertificate::Span&lhs,const ClauseCertificate::Span&rhs) {
    return !matches(prompt.mid(lhs.start+lhs.length,rhs.start-lhs.start-lhs.length),"[。；;！？!?\\n]");
}
inline bool negatedRead(const QString&s){
    return matches(s,"(?:不要|不用|无需|不需要|不必|别|不|排除|跳过|不算|除了)(?:再|实际|去|主动|自动|额外)?(?:看|听|读|查|核对|打开|读取|扫描|使用|用|分析)|(?:原片|原声|字幕|画面|素材)[^，。；;！？!?\\n]{0,12}(?:不算|别看|不要看|不读|不听|不看)$");
}
// A read locator is a grammatical slot, not a document substring match.
// Keep domain and role separate from the exact visible label. Bare ASCII
// alphanumeric names are bounded by a Chinese observation predicate.
enum class LocatorDomain { None, Original, Placed, Unqualified };
struct ReadLocator {LocatorDomain domain=LocatorDomain::None;QString label,role;qsizetype start=0,length=0;};
inline QList<ReadLocator> namedReads(const QString&s){
    // First consume only the definite domain, then independently parse the
    // optional generic media role. Adjacent role words may belong to the
    // displayed label. Whitespace, a name marker, or quotes force a boundary.
    static const QString polite=QStringLiteral(R"(^(?:(?:请问|请|帮我|麻烦|先|只|仅|现在|核对|查看|确认|检查|查|看|听|分析)\s*)*)");
    static const QString domains=QStringLiteral(R"((?<domain>素材库(?:里|内|中)?(?:的)?|原始素材|原片|原视频|录音素材|音频素材|素材|时间线(?:上|里|中)?(?:的)?)?)");
    static const QString roles=QStringLiteral(R"((?<role>视频片段|视频|镜头|音频片段|音频|录音|片段|素材))");
    static const QString separator=QStringLiteral(R"((?<sep>\s*(?:的)?(?:名为|名称为|名字为|名叫|叫作|叫做|叫|编号为|标签为)?\s*))");
    static const QString label=QStringLiteral(R"((?<label>[\p{Han}]{0,32}[A-Za-z0-9_-]*[0-9][A-Za-z0-9_-]{0,127}(?:号)?)(?![A-Za-z0-9_.-]))");
    static const QString quoted=QStringLiteral(R"re((?<label>「[^」]+」|“[^”]+”|"[^"]+"|『[^』]+』|‘[^’]+’))re");
    static const QString tail=QStringLiteral(R"((?=\s*(?:的|里|内|中|上|前|后|开头|片头|结尾|片尾|从|在|画面|屏幕|字卡|招牌|原声|原话|声音|说|讲|念|听|提到|提及|谈到|回答|表示|交代|发言|陈述|讲述|解释|写|印|内容|台词|口播|对白|标牌|牌子|卡片|时长|分辨率|帧率|，|,|$)))");
    static const QRegularExpression withRole(polite+domains+roles+separator+label+tail);
    static const QRegularExpression withoutRole(polite+domains+separator+label+tail);
    static const QRegularExpression quotedRole(polite+domains+roles+separator+quoted+tail);
    static const QRegularExpression quotedPlain(polite+domains+separator+quoted+tail);
    static const QRegularExpression bare(polite+label+tail);
    QList<ReadLocator> out;
    bool forcedRole=false,forcedDomain=false,bareOriginal=false;
    for(const auto*rule:{&quotedRole,&quotedPlain,&withRole,&withoutRole,&bare}){
        if(forcedRole&&(rule==&quotedPlain||rule==&withoutRole||rule==&bare))continue;
        if(rule==&bare&&forcedDomain)continue;
        const auto m=rule->match(s);if(!m.hasMatch())continue;
        const auto d=rule==&bare?QString{}:m.captured("domain"),r=(rule==&withRole||rule==&quotedRole)?m.captured("role"):QString{};
        const auto sep=rule==&bare?QString{}:m.captured("sep");
        // A generic domain/role token can itself be part of an adjacent
        // visible name. An explicit bin/timeline locator, a separator or
        // a quote fixes the label boundary and forbids a competing bare
        // interpretation of the entire expression.
        if(rule!=&bare){
            if(d.startsWith("素材库")||d.startsWith("时间线")||!sep.isEmpty())forcedDomain=true;
            if(matches(d,"^原|素材$")&&!forcedDomain)bareOriginal=true;
            if(d.isEmpty()&&r=="素材")continue; // canonical domain parse owns this role
        }
        auto name=m.captured("label");const bool isQuoted=rule==&quotedRole||rule==&quotedPlain;
        if(isQuoted){
            if(d.isEmpty()&&r.isEmpty()&&sep.trimmed().isEmpty())continue;
            name=name.mid(1,name.size()-2);
            // Keep the independent existing exact filename grammar.
            if(matches(name,R"(\.[A-Za-z][A-Za-z0-9]{1,9}$)"))continue;
        }
        if(name.isEmpty()||name.size()>256||name.contains(u'/')||name.contains(u'\\')||name.contains(u'\0'))continue;
        const bool orig=matches(d,"^素材库|^原|素材$")||(rule==&bare&&bareOriginal);
        const bool placed=d.startsWith("时间线")||(!orig&&!r.isEmpty()&&(isQuoted||!sep.isEmpty()));
        if(d.isEmpty()&&r.isEmpty()&&!matches(name,R"([A-Za-z\p{Han}])"))continue;
        // An ordinal is never an unqualified literal; explicit marked
        // labels remain available through the ordinary exact-name grammar.
        if(!isQuoted&&matches(name,"^(?:第|倒数第)[0-9]"))continue;
        const auto role=matches(d+r,"音频|录音")?QStringLiteral("audio"):matches(d+r,"视频|镜头")?QStringLiteral("video"):QString{};
        const ReadLocator candidate{orig?LocatorDomain::Original:placed?LocatorDomain::Placed:LocatorDomain::Unqualified,name,role,m.capturedStart("label"),m.capturedLength("label")};
        if(!std::any_of(out.cbegin(),out.cend(),[&](const auto&prior){return prior.domain==candidate.domain&&prior.label==candidate.label&&prior.role==candidate.role&&prior.start==candidate.start&&prior.length==candidate.length;}))out.append(candidate);
        if(!r.isEmpty()&&(isQuoted||!sep.isEmpty()))forcedRole=true;
        if(isQuoted)break;
    }
    return out;
}
inline ReadLocator namedRead(const QString&s){
    const auto names=namedReads(s);return names.isEmpty()?ReadLocator{}:names.first();
}
inline bool sourceAnchor(const QString&s){
    return namedRead(s).domain!=LocatorDomain::None||matches(s,R"((?:倒数)?第\s*[0-9０-９零〇一二两三四五六七八九十百]+\s*(?:个|条|段|首|行)(?:视频|音频|片段|原片|素材|录音|镜头|字幕)?|素材库|所有原片|全部原片|每个原片|每段原片|未使用素材|没放入|尚未放入|(?:这|那|所选|选中|当前选中)(?:段|个|条|的)?(?:视频|音频|片段|素材|录音|镜头)|[\w\p{Han}-]+\.(?:mp4|mov|mkv|avi|wav|mp3|m4a|aac|flac|jpg|jpeg|png|webp))");
}
inline QString anchorOf(const QString&s){
    const auto named=namedRead(s);if(named.domain!=LocatorDomain::None)return s.left(named.start+named.length);
    static const QRegularExpression target(QStringLiteral(
        R"((?:倒数)?第\s*[0-9０-９零〇一二两三四五六七八九十百]+\s*(?:个|条|段|首)(?:视频|音频|片段|原片|素材|录音|镜头)?(?!字幕)|(?:这|那|所选|选中|当前选中)(?:段|个|条|的)?(?:视频|音频|片段|素材|录音|镜头)|[\w\p{Han}-]+\.(?:mp4|mov|mkv|avi|wav|mp3|m4a|aac|flac|jpg|jpeg|png|webp))"));
    auto m=target.match(s);return m.hasMatch()?m.captured():QString{};
}
// Source-content judgment is deliberately different from existing clip
// geometry/control. This gate never grants source permission by itself.
inline bool contentJudgment(const QString&s){
    return matches(s,"会不会|是否合适|合适|合理|必要信息|关键信息|损失|内容是什么|讲什么|说了什么|台词|原话|内容完整|事实|有用|精彩|最好看|关键画面|选材|挑选|挑出|电影感|故事|剧情|选择哪|哪段|哪一段|哪一个镜头|挑哪|删哪个|是否应该|应不应该|该不该|有什么信息|重要|识别|听写|转录|分析画面|检查画面|理解画面|检测|质量|效果如何|剪短一点|缩短一点|快一点|节奏");
}
// Only explicit whole-frame color questions. Object, OCR, semantic and
// comparative predicates retain their own uncertain evidence path.
inline bool measuredToneOnly(const QString&s){
    if(!strict()||qEnvironmentVariable("ANTCUT_MEASURED_TONE_ENABLE")!="1")return false;
    auto body=s.trimmed();
    const auto anchor=anchorOf(body);
    if(!anchor.isEmpty()&&body.startsWith(anchor))body=body.mid(anchor.size()).trimmed();
    body.remove(QRegularExpression(QStringLiteral(R"(^(?:请问|请|帮我|查看|核对|确认|只看|仅看)\s*)")));
    body.remove(QRegularExpression(QStringLiteral("^(?:的|里|内|中|上)")));
    return matches(body,R"(^(?:(?:所有|全部|每个|每段|当前时间线上的)(?:视频|原片|镜头)(?:的)?)?(?:画面|图像|视频|镜头)?(?:的)?(?:整体|平均|主导|主要)?(?:(?:色调|颜色|色彩)(?:是|为)?(?:什么|哪种|哪一类|哪一种)|(?:是|呈现|呈|偏|以)?(?:什么|哪种|哪一种)(?:颜色|色调|色彩)(?:为主)?)[吗呢么？?。！! ]*$)");
}
// An explicit review of a placed draft is not an all-bin search and
// does not require a writable target. Its independently declared modality
// must be visible; captions, generic creative ideas and technical metadata
// are not permission to decode the whole draft.
inline bool reviewPredicate(const QString&s){
    return QStringList{"评价","评估","点评","审阅","审视","复盘","回顾","反馈一下"}.contains(ClauseCertificate::advisoryVerb(s));
}
inline bool placedVisualReview(const QString&s){
    if(!reviewPredicate(s)&&!(ClauseCertificate::ownerArbitrationEnabled()&&ClauseCertificate::adviceDelivery(s)))return false;
    const bool current=matches(s,R"((?:当前|现有|已有|这版|本项目(?:的)?)(?:的)?(?:时间线|草稿|成片))");
    const bool visible=matches(s,"画面|镜头|构图|视觉|色彩|色调");
    const bool outside=matches(s,"素材库|未使用素材|没放入|尚未放入|全部原片|所有原片|其他项目|别的项目|文件夹|目录|外部|网络|网址");
    const bool timeSpecific=matches(s,"(?:第|前|后|从|在)[^，。；！？]{0,10}(?:秒|帧)|(?:倒数)?第[0-9０-９零〇一二两三四五六七八九十百]+(?:个|段|条)|选中|所选");
    return current&&visible&&!outside&&!timeSpecific;
}
inline Purpose inspectPurpose(QString raw,QString masked){
    Purpose p;p.text=raw;
    const auto s=ClauseCertificate::speechHead(masked);
    if(s.isEmpty()||negatedRead(s))return p;
    const bool scopedVisualReview=reviewPredicate(s)&&
        sourceAnchor(s)&&matches(s,"画面|构图|视觉|色彩|色调")&&!matches(s,"素材库|除外|不看|不要看|其他项目");
    if(placedVisualReview(s)||scopedVisualReview){
        p.kind=Kind::VisualScene;p.visualScene=true;return p;
    }
    if(ClauseCertificate::generalDiscussion(s)||ClauseCertificate::advisoryDiscussionHead(s)){
        // A wrapper alone grants no media. Concrete visual source access
        // above requires an independent current placed-draft scope.
        p.kind=Kind::Help;return p;
    }
    // Asking for alternative techniques or design suggestions is general
    // consultation unless the owner identifies concrete existing source
    // evidence. A subject such as "picture composition" does not itself
    // authorize decoding the current bin.
    const bool referencedExisting=sourceAnchor(s)||matches(s,
        R"rx((?:这个|本|当前|现有|已有|刚才的|这批|这些)(?:项目|工程|草稿|时间线|素材|原片|视频|镜头|画面|录音|音频)|(?:前|后|第|从|到)\s*[0-9０-９一二两三四五六七八九十]+\s*(?:秒|毫秒|分钟)|(?:原片|画面|镜头|视频|录音|音频)(?:里|中|上|内)(?:的)?(?:具体|实际|内容|文字|人物|动作|声音|原话))rx");
    if(ClauseCertificate::adviceDelivery(s)&&!referencedExisting){
        p.kind=Kind::Metadata;return p;
    }

    // Asking how to use a tool and asking what it heard/recognized are
    // distinct observations. No media is needed for a control tutorial.
    if(matches(s,R"(^(?:请问|我想知道)?(?:怎么|如何|怎样)(?:在(?:剪辑蚁|这里|应用里|软件里))?(?:使用|设置|操作|调整|添加|删除|裁剪|剪辑|静音|导出|生成|修改|提取|关闭|打开|切换|选中|转录|听写|识别))")){p.kind=Kind::Help;return p;}
    if(matches(s,R"(^(?:你|您|助手|AI|模型)(?:刚才|之前|上一轮|上次|先前)?(?:说|讲|提|回答|回复))"))return p;
    // Editor controls are existing document facts. Asking whether an
    // original's track is currently enabled/muted or its gain/volume is
    // set to a value does not request decoding that original. A concrete
    // listening/utterance predicate independently overrides this rule.
    const bool audibleContent=matches(s,
        "原话|实际台词|真实台词|原声内容|音频内容|声音内容|录音内容|语音内容|口播内容|听写|转录|听(?:到|见|清|出来|听|一下|一听|起来|上去|着)|只听|仅听|(?:说|讲|念|朗读|念出|读出)(?:了|的|的是|些什么|什么|啥|过)|(?:说|念|读|讲|朗读|念出|读出)(?:了|过|出)?(?:这些|那些|刚才的|同样的|相同的|一样的)(?:字|词|文字|字样|内容)|说话声|说话人|说话内容|人声内容|(?:有没有|是否有|出现|含有)(?:杂音|噪声|噪音|失真|爆音|破音)");
    const bool audioControl=matches(s,
        R"((?:原声|原音|声音|音频|音轨|声道|旁白|配乐)[^，。；！？!?]{0,14}(?:(?:当前|现在|目前|现有|已)(?:的)?[^，。；！？!?]{0,10}状态|(?:当前|现在|目前|已|是否|是不是|有无|有没有|还|尚)(?:处于|处在|保持|被|是)?(?:开启|打开|关闭|禁用|启用|静音|取消静音)|(?:音量|增益|静音开关)(?:值|设置|状态)?))")||
        matches(s,R"((?:当前|现在|目前|现有|已)(?:的)?[^，。；！？!?]{0,12}(?:原声|原音|声音|音频|音轨|声道|旁白|配乐)[^，。；！？!?]{0,12}(?:状态|开启|打开|关闭|禁用|启用|静音|音量|增益|开关))");
    const bool sourceAudio=matches(s,"原声|原音|原话|语音|口播|声音|音频|录音|台词|对白|听到|听见|听写|听清|听出来|听起来|听上去|听着|他说|她说|说的那句|讲的那句");
    const bool named=namedRead(raw).domain!=LocatorDomain::None;
    const bool sourceVisual=matches(s,"画面|屏幕|镜头|原片|原视频|视频里|视频中|字卡|招牌|牌子|标牌|卡片|这一帧|那一帧|截图|开场|片尾|结尾");
    const bool mediaContext=matches(s,"视频|片段|素材|原片|镜头")||sourceAnchor(s);
    const bool temporal=matches(s,"前.{1,6}秒|后.{1,6}秒|从.{1,8}秒|第.{1,6}段|开头|开场|片尾|结尾|最后|那一幕|这段");
    const bool editorCaption=matches(s,"字幕")&&matches(s,"现有|已有|时间线|字幕轨|第一行|第1行|第二行|第2行");
    const bool metadata=matches(s,"帧率|分辨率|编码|文件大小|文件名|文件格式|时长|长度|音量|速度|倍速|音轨|位置|入点|出点|画幅|轨道|项目|草稿|目录")&&
        !matches(s,"说的话|说了什么|讲什么|讲的|原话|真实台词|画面里|画面上|屏幕上|听到|听见|声音内容|语音内容|内容是什么");
    const bool compare=matches(s,"一致|相同|一样|对照|对比|比较|对应|吻合|是否相符|有区别|差别|相符|矛盾");
    const bool speechAct=matches(s,"原话|实际台词|真实台词|口播内容|语音内容|声音内容|原声内容|听写|转录|(?:说|讲|念)(?:了|的|的是|些什么|什么|啥|过)|听(?:到|见|清|出来|听|一下|一听)|只听|仅听|对白|台词内容|原声.{0,10}(?:在讲|在说|句子|几句话)|(?:声音|音频|录音|原声|原音).{0,12}(?:讲|说|什么|含义|意思|内容)|(?:讲|说).{0,8}(?:内容|含义|意思)|人声|说话声|口播|说话人");
    // Content-bearing predicates can take time/location/quantity/reason
    // interrogative objects, not merely the fixed "what did they say".
    // The question remains evidence about the source utterance, so a
    // metadata noun elsewhere must not suppress it.
    const bool utterancePredicate=matches(s,R"((?:说|讲|念|提到|提及|提过|谈到|谈及|回答|表示|交代|描述|发言|陈述|讲述|告知|宣布|解释)(?:了|过|的|有|是|关于|到)?[^，。；！？!?]{0,36}(?:何时|何地|何处|何故|何人|何物|为什么|怎么|怎样|什么时候|什么时间|什么地方|哪个|哪儿|哪里|多少|几(?:个|次|点|时|分|秒|元|块|人|天)|谁|哪天|哪年|什么原因|是否))");
    if(audioControl&&!audibleContent&&!utterancePredicate&&
        !matches(s,"画面里|画面上|画面中|屏幕上|镜头里|看到|看见|拍到|字卡|招牌|颜色|构图")){
        p.kind=Kind::Metadata;return p;
    }
    p.speech=(named||sourceAudio||temporal||sourceVisual||matches(s,"视频|片段|素材|他|她|人物"))&&(speechAct||utterancePredicate||audibleContent)&&
        (!metadata||utterancePredicate||audibleContent||matches(s,"原话|说的话|说了|说什么|讲什么|听到|听见|原声内容|录音内容|语音内容"))&&
        (!editorCaption||sourceAudio);
    if(compare&&sourceAudio&&(sourceVisual||editorCaption))p.speech=true;
    // "画面讲了什么" is visual semantics unless the owner independently
    // asks about a speaker/recorded sound. Figurative narration verbs
    // cannot silently open a video's actual sound track.
    if(p.speech&&!sourceAudio&&matches(s,"画面|屏幕|镜头")&&
        !matches(s,"(?:人物|主角|旁白|说话者|人|他|她).{0,8}(?:说|讲|念)"))p.speech=false;
    const bool actualText=matches(s,"文字内容|字样|哪些字|哪几个字|那几个字|那两字|这几个字|字卡|招牌|牌子|标牌|卡片|印(?:着|了|的)|写(?:着|了|的|的是|上|什么|啥)|读出|字幕内容|字幕是什么|字幕写(?:着|了)?什么|标题|那行字|文字是什么|字是什么|那串数字|这串数字|那个词");
    const bool textProperty=matches(s,"颜色|色彩|字体|位置|大小|字号|排版|对齐|字形|字数|字符数量|清晰|清楚|模糊|可读");
    const bool literal=matches(s,"写(?:着|了|的是|的是什么|的啥|什么|啥)|文字内容|哪些字|哪几个字|读出|文字是什么|招牌写|字卡.{0,6}(?:是什么|内容|含义)|字幕(?:是什么|写(?:着|了)?什么)|标题(?:是什么|写了什么|内容)|文字.{0,8}(?:含义|意思)");
    p.visualText=(sourceVisual||named)&&actualText&&(!metadata||literal)&&(!editorCaption||matches(s,"画面|屏幕|原片|原视频"))&&(!textProperty||literal);
    const bool concreteVisualAdvice=referencedExisting&&ClauseCertificate::adviceDelivery(s)&&sourceVisual&&
        matches(s,"构图|画面结构|色调|镜头表现|画面内容|场景");
    p.visualScene=(sourceVisual||temporal||mediaContext)&&(!metadata||concreteVisualAdvice)&&!p.visualText&&
        (!p.speech||matches(s,"看到|看见|拍到|拍的|画面内容|画面上|画面中|屏幕上|画面里|镜头里|场景|构图|颜色"))&&
        matches(s,"拍到|拍了|拍的|看到|看见|出现|在做|在干|人物|动物|穿着|拿着|物体|场景|颜色|构图|黑屏|模糊|画面内容|原片内容|内容是什么|内容讲|清楚|清晰|是否能看清|有什么|是什么|有哪些|有啥|主题|含义|意思|讲述|讲了什么|讲什么|表达了什么|表达什么|必要信息|关键信息|损失|精彩|清晰|重复|连贯|适合(?:作为|当|用)|合适|内容完整|有没有|是否出现|有无|分析(?:一下)?(?:画面|镜头|素材|原片)|检查(?:一下)?(?:画面|镜头|素材|原片)");
    if((sourceVisual||temporal||mediaContext)&&!metadata&&!p.speech&&!p.visualText&&!compare&&measuredToneOnly(s)){p.visualScene=false;p.visualTone=true;}
    if(editorCaption&&!sourceAudio&&!sourceVisual){p.speech=false;p.visualText=false;p.visualScene=false;p.visualTone=false;}
    if(p.speech)p.kind=Kind::Speech;
    else if(p.visualText)p.kind=Kind::VisualText;
    else if(p.visualScene)p.kind=Kind::VisualScene;
    else if(p.visualTone)p.kind=Kind::VisualTone;
    else if(compare)p.kind=Kind::Compare;
    else if(metadata||editorCaption||matches(s,"^.{0,10}(?:素材(?:有|数量|个数|清单)|视频(?:有|数量|个数)|有多少个|有几个|已有字幕|字幕轨|第一行字幕|第1行字幕|用量|消耗|操作历史|编辑历史|修改记录|模型连接|风格列表)"))
        p.kind=Kind::Metadata;
    if(!p.source()&&matches(s,"^(?:如果|假设|假如|若是|要是)")&&
       matches(s,"会不会|能否|能不能|是否|可以|怎样|如何|多少|多久|哪|什么|[吗么]$"))p.kind=Kind::Simulation;
    if(p.kind==Kind::Unknown&&ClauseCertificate::discussionAnswerSubject(s))p.kind=Kind::Help;
    p.comparison=compare;
    p.captionCompare=compare&&p.speech&&editorCaption&&!p.visualText&&!p.visualScene&&!p.visualTone;
    p.exactFact=compare||utterancePredicate||matches(s,"是否|有没有|有无|是不是|确切|准确|出现|说过|听到|写着|写了|原话");
    static const QRegularExpression quoted(QStringLiteral(R"re(「([^」]*)」|“([^”]*)”|"([^"]*)"|『([^』]*)』|‘([^’]*)’)re"));
    const auto q=quoted.match(raw);
    if(p.exactFact&&q.hasMatch())for(int i=1;i<=5;++i)if(!q.captured(i).trimmed().isEmpty()&&q.captured(i).size()<=96){
        const auto before=raw.left(q.capturedStart(0));
        bool target=false;for(const auto&name:namedReads(raw))target|=name.start==q.capturedStart(0)&&name.length==q.capturedLength(0);
        if(target)break;
        if(matches(q.captured(i),"\\.[A-Za-z][A-Za-z0-9]{1,9}$")&&
            matches(before,"(?:素材库(?:里|内|中)?(?:的)?|原片|素材|文件|视频|音频|录音)(?:名为|叫|是|为)?[：: ]*$"))break;
        p.query=q.captured(i).trimmed();break;
    }
    return p;
}
inline Turn inspect(const QString&prompt) {
    Turn result;
    const auto turn=ClauseCertificate::classify(prompt);result.complete=turn.complete;
    if(!turn.complete)return result;
    using Act=ClauseCertificate::Act;
    QString anchor;ClauseCertificate::Span previous;bool havePrevious=false,canDeliver=false;
    qsizetype previousPurpose=-1;
    for(const auto &span:turn.spans){
        const auto raw=ClauseCertificate::text(prompt,span),masked=ClauseCertificate::masked(prompt,span);
        const bool adjacent=havePrevious&&sameSentence(prompt,previous,span);
        const auto adjacentPurpose=adjacent?previousPurpose:qsizetype(-1);
        previousPurpose=-1;
        if(havePrevious&&!adjacent)anchor.clear();
        previous=span;havePrevious=true;
        if(span.act==Act::EditNow){result.currentEdit=true;anchor.clear();canDeliver=false;continue;}
        if(span.act==Act::Deferred){anchor.clear();canDeliver=false;continue;}
        const auto head=ClauseCertificate::speechHead(masked);
        if(negatedRead(head)){
            result.exclusions.append(raw);anchor.clear();canDeliver=false;continue;
        }
        if(span.act==Act::Topic){anchor=raw;canDeliver=false;continue;}
        const bool explicitOnlyRead=span.act==Act::GlobalHold&&matches(head,"^(?:(?:我|我们)(?:现在|当前|这次)?)?(?:只|仅)(?:想|需|需要|要)?(?:看|听|读|查|核对|检查|确认|问|告诉我)");
        if(span.act!=Act::QueryNow&&!explicitOnlyRead){
            if(span.act==Act::Unknown){result.unknown=true;canDeliver=false;}
            // A guard/unknown doesn't supply source identity to another purpose.
            if(span.act!=Act::GlobalHold){anchor.clear();canDeliver=false;}
            continue;
        }
        if(ClauseCertificate::observedAnswerDelivery(head)&&!result.purposes.isEmpty()){
            const auto&prior=result.purposes.last();
            const bool spoken=matches(head,"听|原话|原声|台词|录音|音频|转录");
            const bool seen=matches(head,"看到|看见|看出来|画面|屏幕|字样|字卡|招牌");
            if(canDeliver&&(!spoken||prior.speech)&&(!seen||prior.visualText||prior.visualScene||prior.visualTone))continue;
            // A reply constraint cannot acquire a different unnamed source.
            result.unknown=true;canDeliver=false;continue;
        }
        auto p=inspectPurpose(raw,masked);
        // A same-utterance anaphoric comparison may relate the immediately
        // preceding visual literal to this already requested oral reading.
        // This only changes the requested relation, never the source
        // anchors, modality permission or byte range of either purpose.
        const bool sameWrittenWords=p.speech&&adjacentPurpose>=0&&
            result.purposes.at(adjacentPurpose).visualText&&
            !sourceAnchor(masked)&&namedRead(raw).domain==LocatorDomain::None&&
            matches(head,R"((?:原声|原音|录音|音频|口播|旁白|对白|说话者|人物|他|她)[^，。；！？!?]{0,18}(?:说|念|读|讲)(?:出|了|过|的|的是)?[^，。；！？!?]{0,8}(?:这些|那些|刚才的|刚看到的|同样的|相同的|一样的)(?:字|词|文字|字样|内容))")&&
            matches(head,"也|同样|相同|一致|是否|是不是|有没有|有无|吗");
        if(sameWrittenWords){p.comparison=true;p.exactFact=true;}
        if(p.source()){
            // A reference-free continuation inherits only the immediately
            // preceding same-sentence source-bearing query/topic, not the
            // whole previous instruction and never a deferred source.
            if(!sourceAnchor(masked)&&namedRead(raw).domain==LocatorDomain::None&&!anchor.isEmpty()&&!matches(masked,"(?:全部|所有|每个|每段|分别)|时间线上的|整个项目")){
                p.text=anchor+"，"+raw;
            }
            if(sourceAnchor(masked)||namedRead(raw).domain!=LocatorDomain::None)anchor=anchorOf(raw);
            result.purposes.append(p);previousPurpose=result.purposes.size()-1;
            canDeliver=(sourceAnchor(p.text)||namedRead(p.text).domain!=LocatorDomain::None)&&std::count_if(result.purposes.cbegin(),result.purposes.cend(),[](const auto&prior){return prior.source();})==1;
        }else if(p.comparison&&!result.purposes.isEmpty()){
            // Comparison of already requested observations never opens a
            // previously unmentioned source.
            result.purposes.append(p);
        }else{
            canDeliver=false;
            if(anchor.isEmpty()&&sourceAnchor(masked)&&p.kind!=Kind::Help&&p.kind!=Kind::Metadata)anchor=anchorOf(raw);
            result.purposes.append(p);
        }
    }
    return result;
}
inline bool knownNonSource(const QString&prompt){
    const auto t=inspect(prompt);if(!t.complete||t.currentEdit||t.unknown||t.hasSource()||t.purposes.isEmpty())return false;
    for(const auto&p:t.purposes)if(p.kind!=Kind::Metadata&&p.kind!=Kind::Help&&p.kind!=Kind::Simulation)return false;
    return true;
}
inline bool hasSource(const QString&prompt){const auto t=inspect(prompt);return t.complete&&!t.currentEdit&&t.hasSource();}
}
