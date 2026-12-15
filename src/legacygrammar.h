#pragma once
#include "scopeevidence.h"
#include "clausecertificate.h"

// A small, fully consuming grammar for finite existing-video operations.
// Words identify semantic slots; slot composition, not a list of complete
// example sentences, determines whether an owner clause is executable.
namespace LegacyGrammar {
enum class Reference { None, Selection, History };
enum class PriorAction { None, CompletedEdit, Trim, Gain, Split };
enum class ContextAssertion { None, CurrentProject, SamePriorProject };
enum class Operation { None, Keep, Cut, Split, Shorten, Gain, VisualFade, CaptionText, Remove, Move };
enum class GainMode { None, Set, SetDown, SetUp, Decrease, Increase, Scale, PointsDown, PointsUp };
enum class Edge { None, Head, Tail };
enum class Domain { Unspecified, Timeline, Clip, Source };
struct Locator {
    int ordinal=0;
    bool reverse=false,homogeneous=false;
    Reference ref=Reference::None;
    QString role; // explicit row role; an unnamed historical owner only supplies the stable ID
    bool bare=false; // a bare deictic/pronoun cannot override conflicting live selection/history
    PriorAction prior=PriorAction::None; // an asserted completed action, never current authority
    QString referenceRole; // independent role restriction in a historical apposition
    QString exactName; // opaque original visible-name literal, never positional
    bool uniqueRole=false; // generic reflexive role must resolve exactly one actual current row
    bool valid()const{return ordinal>0||ref!=Reference::None||!exactName.isEmpty()||(uniqueRole&&!role.isEmpty());}
    bool conjunct()const{return ordinal>0&&ref==Reference::History;}
};
inline bool same(const Locator&a,const Locator&b){
    return a.ordinal==b.ordinal&&a.reverse==b.reverse&&a.homogeneous==b.homogeneous&&a.ref==b.ref&&a.role==b.role&&
        a.prior==b.prior&&a.referenceRole==b.referenceRole&&a.exactName==b.exactName&&a.uniqueRole==b.uniqueRole;
}
enum class ProtectionKind { Invalid, NonTarget, Specific, ExceptTarget, TargetFields, RoleHold };
enum ProtectedField { NoField=0, GainField=1, PictureField=2, TimeField=4, OtherField=8, SoundField=16, AllField=32, FadeInField=64, FadeOutField=128, TextField=256 };
struct Protection {
    ProtectionKind kind=ProtectionKind::Invalid;
    Locator target;
    int fields=NoField;
    QStringList heldRoles;
    bool valid()const{return kind!=ProtectionKind::Invalid;}
};
struct Syntax {
    Locator target;
    Operation operation=Operation::None;
    Edge edge=Edge::None;
    Domain domain=Domain::Unspecified;
    qint64 ms=0;
    GainMode gainMode=GainMode::None;
    qint64 percentMilli=0; // exact thousandths of a percentage point, not milliseconds
    QString gainProperty;
    bool originalNominalGain=false; // explicit unaltered source-unity basis, never prior edit history
    QList<Protection> protections;
    Reference reference=Reference::None;
    ContextAssertion context=ContextAssertion::None;
    bool valid=false,bareReference=false;
    qint64 fadeIn=-1,fadeOut=-1; // -1: preserve independently existing edge
    QString captionText;
};
inline QString normalize(QString s){
    for(auto &c:s){if(c>=QChar(0xff10)&&c<=QChar(0xff19))c=QChar(ushort(c.unicode()-0xff10+'0'));else if(c==u'．')c=u'.';else if(c==u'％')c=u'%';}
    s.remove(QRegularExpression(QStringLiteral("[\\t \\x{3000}]+")));return s;
}
inline int chineseInteger(QString s){
    s.replace(u'两',u'二').replace(u'零',u'〇');
    auto digit=[](QChar c){return int(QStringLiteral("〇一二三四五六七八九").indexOf(c));};
    if(s.size()==1)return s=="十"?10:digit(s.front());
    // Standard positional Chinese numerals; reject colloquial omissions
    // such as 一百二 (120 or 102) instead of guessing a value.
    int n=0,largest=10000,pending=-1;bool zero=false;
    for(qsizetype i=0;i<s.size();++i){
        const auto c=s.at(i);const int d=digit(c);
        if(d>=0){
            if(d==0){if(n==0||pending>=0||zero)return -1;zero=true;continue;}
            if(pending>=0)return -1;pending=d;continue;
        }
        const int u=c==u'十'?10:c==u'百'?100:c==u'千'?1000:0;
        if(!u||u>=largest)return -1;
        if(pending<0){if(u!=10||i!=0)return -1;pending=1;}
        if(zero&&u>=largest/10)return -1;
        if(!zero&&n&&u<largest/10)return -1;
        n+=pending*u;largest=u;pending=-1;zero=false;
    }
    if(zero&&pending<0)return -1;
    if(pending>=0){
        if(largest>10&&!zero&&n)return -1;
        n+=pending;
    }
    return n;
}
inline qint64 milliseconds(const QString &raw,const QString &unit,bool halfAfter=false){
    if(raw=="半"){
        if(halfAfter)return -1;
        return unit=="秒"||unit=="秒钟"?500:unit=="分钟"?30000:-1;
    }
    bool ok=false;double n=raw.toDouble(&ok);
    if(!ok)n=chineseInteger(raw);
    if(n<0)return -1;
    if(halfAfter)n+=0.5;
    const double multiplier=unit=="分钟"?60000.:unit=="毫秒"?1.:1000.;
    const auto ms=n*multiplier;
    if(!std::isfinite(ms)||ms<1||ms>2147483647.||std::abs(ms-std::round(ms))>1e-7)return -1;
    return qRound64(ms);
}
// Locator vocabulary is independent of the current operation. Role words
// restrict the actual row; a receipt is never license to infer a different
// lane, asset or role merely because the user mentions sound.
inline const QString &mediaRoles(){
    static const QString p=QStringLiteral("视频片段|视频|镜头|画面|片段|音频片段|音频|音轨|旁白片段|配音片段|旁白|配音|背景音乐|配乐|音乐|原声音轨|原声轨|音效轨|音效");
    return p;
}
inline QString roleOf(QString media){
    if(QStringList{"视频片段","视频","镜头","画面"}.contains(media))return "video";
    if(QStringList{"音频片段","音频","音轨"}.contains(media))return "audio";
    if(QStringList{"旁白片段","配音片段","旁白","配音"}.contains(media))return "voice";
    if(QStringList{"背景音乐","配乐","音乐"}.contains(media))return "music";
    if(QStringList{"原声音轨","原声轨"}.contains(media))return "original";
    if(QStringList{"音效轨","音效"}.contains(media))return "effect";
    return {};
}
inline QString explicitRoleSuffix(const QString&s){
    static const QRegularExpression suffix("("+mediaRoles()+")$");
    const auto m=suffix.match(s);return m.hasMatch()?roleOf(m.captured(1)):QString();
}
inline const QString &ordinalPattern(){
    static const QString numbers=QStringLiteral("[0-9零〇一二两三四五六七八九十百千]+");
    static const QString p="(?:倒数)?第"+numbers+"(?:个|段)(?:的)?(?:"+mediaRoles()+")?|(?:倒数)?第"+numbers+
        "条(?:的)?(?:"+mediaRoles()+")|(?:首段|首个|第一段|最后(?:一)?(?:段|个)|末段)(?:的)?(?:"+mediaRoles()+")";
    return p;
}
inline const QString &selectionPattern(){
    static const QString p="(?:当前)?(?:选中|所选|已选)(?:的)?(?:"+mediaRoles()+")|当前片段|这(?:一)?段(?:"+
        mediaRoles()+")?|这个(?:"+mediaRoles()+")";
    return p;
}
// A historical predicate is a typed root plus a permitted result
// complement, surrounded by a past relation and completed aspect. The
// exact same productions drive the locator lexer and action-class AST.
// A result is not a second current edit operation and cannot carry a
// numeric/time claim whose evidence this grammar does not verify.
struct PastVerbRule { QString root,result; PriorAction action; bool legacySurface=false; };
struct PastPredicate {
    QString temporal,root,result,completion;
    PriorAction action=PriorAction::None;
    bool valid()const{return action!=PriorAction::None;}
};
inline const QList<PastVerbRule>&pastVerbRules(){
    static const QList<PastVerbRule> rules{
        // Property-specific predicates take precedence by full consumption,
        // not the presence of a word anywhere in an unrelated action.
        {QStringLiteral("(?:调整|修改|调节|调)"),QStringLiteral("(?:过|了)?音量"),PriorAction::Gain},
        {QStringLiteral("音量"),QStringLiteral("(?:调整|修改|调节|调)"),PriorAction::Gain},
        {QStringLiteral("(?:分割|切分|切开)"),{},PriorAction::Split},
        // A cut/geometry root may combine with a directional result. Within
        // one typed production, longest root first canonicalizes equivalent
        // spellings (剪裁+短 and 剪+裁短 have the same exact class). Bare
        // generic roots below do not claim a concrete operation class.
        {QStringLiteral("(?:修剪|裁剪|剪裁|剪|裁|截)"),QStringLiteral("(?:缩短|剪短|裁短|截短|修短|短|掉|去)"),PriorAction::Trim},
        {QStringLiteral("(?:截取|修整|修|改|调)"),QStringLiteral("(?:缩短|剪短|裁短|截短|修短|短)"),PriorAction::Trim},
        {QStringLiteral("缩"),QStringLiteral("短"),PriorAction::Trim},
        {QStringLiteral("(?:编辑|剪辑|处理|操作|调整|修改|改动|整理)"),QStringLiteral("(?:缩短|剪短|裁短|截短|修短)"),PriorAction::Trim},
        {QStringLiteral("修剪"),{},PriorAction::Trim,true},
        {QStringLiteral("(?:裁剪|剪裁|截取|保留)"),{},PriorAction::Trim},
        {QStringLiteral("(?:修改|改动|调整|编辑|处理|操作|剪辑|改|剪)"),{},PriorAction::CompletedEdit,true},
        // Bare 修/修整/调/整理 are generic editing relations only. A
        // completion aspect such as 好 does not make them trim evidence.
        {QStringLiteral("(?:修整|修|调|整理|裁|截)"),{},PriorAction::CompletedEdit}
    };
    return rules;
}
inline QString pastVerbPattern(bool legacyOnly=false){
    QStringList forms;
    for(const auto &r:pastVerbRules())if(!legacyOnly||r.legacySurface)forms.append("(?:"+r.root+r.result+")");
    return "(?:"+forms.join('|')+")";
}
inline const QString&pastTemporal(){
    static const QString p=QStringLiteral("(?:(?:刚才|刚刚|刚|上一轮|上轮|上一次|上次|上一回|上回|此前|之前|先前)(?:已经|已)?|已经|已)");
    return p;
}
inline const QString&pastCompletion(){
    static const QString p=QStringLiteral("(?:过了|好了|完了|完成|下来|过|完|好|了)?");
    return p;
}
inline const QString &completedQualifier(){
    static const QString p=pastTemporal()+pastVerbPattern()+pastCompletion()+"的";
    return p;
}
inline PastPredicate completedPredicate(const QString&s){
    struct Pattern {PriorAction action;QRegularExpression expression;};
    static const QList<Pattern> patterns=[](){QList<Pattern> out;
        for(const auto&r:pastVerbRules())out.append({r.action,QRegularExpression("^("+pastTemporal()+")("+r.root+")("+r.result+")("+pastCompletion()+")的$")});
        return out;
    }();
    PastPredicate result;
    for(const auto&r:patterns){const auto m=r.expression.match(s);if(!m.hasMatch())continue;
        const PastPredicate candidate{m.captured(1),m.captured(2),m.captured(3),m.captured(4),r.action};
        // Canonicalize equivalent root splits only within the same typed
        // operation (e.g. 修剪+短 and 修+剪短). Competing classes are
        // semantic ambiguity and cannot choose a plausible authority.
        if(result.valid()){
            if(result.action!=candidate.action)return {};
            if(candidate.root.size()<result.root.size())continue;
            if(candidate.root.size()==result.root.size()&&(candidate.root!=result.root||candidate.result!=result.result||
                candidate.temporal!=result.temporal||candidate.completion!=result.completion))return {};
        }
        result=candidate;
    }
    return result;
}
inline const QString &legacyHistoryTemporal(){
    static const QString p=QStringLiteral("(?:刚才|刚刚|刚|上一轮|上次|上一回)");return p;
}
inline const QString &historyPattern(){
    // Retain the exact older atomic reference surface; use the same
    // typed verb production for its optional completed qualifier.
    static const QString done=pastVerbPattern(true)+"(?:过|完)?(?:的)?";
    static const QString demonstrative=QStringLiteral("(?:那(?:一)?(?:段|个|条))");
    static const QString object="(?:"+mediaRoles()+")";
    static const QString p=legacyHistoryTemporal()+"(?:"+done+"(?:"+demonstrative+object+"?|"+object+")|(?:的)?"+demonstrative+object+
        "?|的"+object+")|同一(?:段|个|条)"+object+"?|它";
    return p;
}
inline bool priorMatches(PriorAction prior,const QString&proof){
    if(prior==PriorAction::None||prior==PriorAction::CompletedEdit)return true;
    return (prior==PriorAction::Trim&&proof=="trim")||(prior==PriorAction::Gain&&proof=="volume")||
        (prior==PriorAction::Split&&proof=="split");
}
inline const QString &historyObjectPattern(){
    static const QString p="(?:"+completedQualifier()+"(?:那(?:一)?(?:段|个|条)(?:"+mediaRoles()+")?|(?:"+mediaRoles()+"))|"+historyPattern()+")";
    return p;
}
inline const QString &conjunctPattern(){
    // These are exact grammatical appositions, never two arbitrary targets.
    // Parenthesized history-first or ordinal-first requires both locators.
    const auto joined=[](const QString&first,const QString&second){
        return "(?:"+first+")(?:（(?:"+second+")）|\\((?:"+second+")\\)|(?:也就是|即)(?:"+second+"))";
    };
    static const QString p="(?:"+completedQualifier()+"(?:"+ordinalPattern()+")|"+
        joined(ordinalPattern(),historyObjectPattern())+"|"+joined(historyObjectPattern(),ordinalPattern())+")";
    return p;
}
inline const QString &locatorPattern(){
    static const QString p="(?:"+OwnerLocator::tokenPattern()+"|"+OwnerLocator::reflexiveRolePattern()+"|"+conjunctPattern()+"|"+ordinalPattern()+"|"+selectionPattern()+"|"+historyObjectPattern()+")";
    return p;
}
inline Locator atomicLocator(const QString &s){
    const auto generic=OwnerLocator::reflexiveRole(s);
    if(!generic.isEmpty()){Locator l;l.role=generic;l.uniqueRole=true;return l;}
    static const QRegularExpression ordinal("^((?:倒数)?)第([0-9零〇一二两三四五六七八九十百千]+)(个|段|条)(?:的)?("+mediaRoles()+")?$");
    const auto m=ordinal.match(s);
    if(m.hasMatch()){
        bool ok=false;auto n=m.captured(2).toInt(&ok);if(!ok)n=chineseInteger(m.captured(2));
        const auto media=m.captured(4);
        if(n<1||n>999||(m.captured(3)=="条"&&media.isEmpty()))return {};
        return {n,!m.captured(1).isEmpty(),media=="片段",Reference::None,media.isEmpty()?QStringLiteral("video"):roleOf(media)};
    }
    static const QRegularExpression end("^(首段|首个|最后(?:一)?(?:段|个)|末段)(?:的)?("+mediaRoles()+")$");
    const auto em=end.match(s);
    if(em.hasMatch())return {1,em.captured(1).startsWith("最后")||em.captured(1)=="末段",em.captured(2)=="片段",Reference::None,roleOf(em.captured(2))};
    static const QRegularExpression selection("^"+selectionPattern()+"$"),history("^"+historyPattern()+"$");
    static const QRegularExpression completed("^("+completedQualifier()+")(.+)$");
    const auto done=completed.match(s);
    // Record the asserted past predicate independently of the locator.
    // Specific classes require real action proof even without an ordinal.
    if(done.hasMatch()&&QRegularExpression("^"+historyObjectPattern()+"$").match(s).hasMatch()){
        const auto past=completedPredicate(done.captured(1));if(!past.valid())return {};
        return {0,false,false,Reference::History,explicitRoleSuffix(s),false,past.action};
    }
    if(selection.match(s).hasMatch())return {0,false,false,Reference::Selection,explicitRoleSuffix(s),s.startsWith("这")};
    if(history.match(s).hasMatch()){
        // Older atomic forms may omit 的. Preserve their existing surface,
        // but an explicit past verb still uses the same typed classifier.
        static const QRegularExpression oldDone("^("+legacyHistoryTemporal()+pastVerbPattern(true)+"(?:过|完)?)(?:的)?(?:那(?:一)?(?:段|个|条)(?:"+mediaRoles()+")?|(?:"+mediaRoles()+"))$");
        const auto m=oldDone.match(s);
        if(m.hasMatch()){
            const auto past=completedPredicate(m.captured(1)+"的");if(!past.valid())return {};
            return {0,false,false,Reference::History,explicitRoleSuffix(s),false,past.action};
        }
        return {0,false,false,Reference::History,explicitRoleSuffix(s),s=="它"};
    }
    return {};
}
inline Locator intersect(Locator a,Locator b){
    if(!a.valid()||!b.valid())return {};
    if(same(a,b)){a.bare|=b.bare;return a;}
    if(!a.ordinal)std::swap(a,b);
    if(a.ordinal<=0||a.ref!=Reference::None||b.ordinal||b.ref!=Reference::History||b.bare)return {};
    a.ref=Reference::History;a.prior=b.prior==PriorAction::None?PriorAction::CompletedEdit:b.prior;
    a.referenceRole=b.role;return a;
}
inline Locator locator(const QString &s){
    if(s.startsWith(u'\ue000')){
        const auto name=OwnerLocator::decodeToken(s);if(name.label.isEmpty())return {};
        Locator l;l.exactName=name.label;l.role=name.role;return l;
    }
    static const QRegularExpression prefix("^("+completedQualifier()+")("+ordinalPattern()+")$");
    const auto apposition=[](const QString&first,const QString&second){
        return QRegularExpression("^("+first+")(?:（("+second+")）|\\(("+second+")\\)|(?:也就是|即)("+second+"))$");
    };
    static const QRegularExpression ordinalFirst=apposition(ordinalPattern(),historyObjectPattern()),historyFirst=apposition(historyObjectPattern(),ordinalPattern());
    auto m=prefix.match(s);
    if(m.hasMatch()){
        auto l=atomicLocator(m.captured(2));const auto past=completedPredicate(m.captured(1));
        if(!l.valid()||!past.valid())return {};
        l.ref=Reference::History;l.prior=past.action;return l;
    }
    for(const auto*r:{&ordinalFirst,&historyFirst}){
        m=r->match(s);if(!m.hasMatch())continue;
        auto other=m.captured(2);if(other.isEmpty())other=m.captured(3);if(other.isEmpty())other=m.captured(4);
        return intersect(atomicLocator(m.captured(1)),atomicLocator(other));
    }
    auto l=atomicLocator(s);
    // Preserve existing generic history grammar. A newly recognized
    // standalone completed qualifier must actually assert a specific
    // operation class; all such classes subsequently need real v2 proof.
    if(l.ref==Reference::History&&!QRegularExpression("^"+historyPattern()+"$").match(s).hasMatch()&&
       (l.prior==PriorAction::None||l.prior==PriorAction::CompletedEdit))return {};
    return l;
}
inline bool roleMatches(const QJsonObject&doc,const QJsonObject&row,const QString&role){
    if(role.isEmpty())return !row.isEmpty();
    if(role=="music")return ScopeEvidence::musicRole(doc,row)==1;
    if(role=="original"||role=="effect")return ScopeEvidence::independentAudioRole(row,role)==1;
    return row["track"]==role;
}
inline QString resolve(const QJsonObject &doc,const Locator &loc,const QString &reference,const QString&priorAction={}){
    if(!loc.valid())return {};
    if(!loc.exactName.isEmpty()){
        if(loc.ordinal||loc.ref!=Reference::None)return {};
        return OwnerLocator::resolveVisible(doc,{0,0,OwnerLocator::Kind::ExplicitName,loc.exactName,loc.role,false}).id;
    }
    if(loc.uniqueRole){
        if(loc.ordinal||loc.ref!=Reference::None||loc.role.isEmpty())return {};
        if(loc.role=="subtitle"){
            QString id;int count=0;
            for(auto v:doc.value("clips").toArray()){
                const auto row=v.toObject();if(row.value("track")!="subtitle")continue;
                ++count;if(!row.value("disabled").toBool())id=row.value("id").toString();
            }
            return count==1?id:QString();
        }
        QString candidate;int possible=0;
        for(auto v:doc["clips"].toArray()){
            const auto row=v.toObject();
            const auto certainty=OwnerLocator::roleCertainty(row,loc.role);
            if(!certainty)continue;
            ++possible;
            if(certainty==1&&!row["disabled"].toBool())candidate=row["id"].toString();
        }
        return possible==1?candidate:QString();
    }
    QString ordinal;
    if(loc.ordinal>0){
        const bool music=loc.role=="music",otherAudio=loc.role=="original"||loc.role=="effect";
        const auto track=loc.homogeneous?QStringLiteral("homogeneous"):(music||otherAudio)?QStringLiteral("audio"):
            loc.role.isEmpty()?QStringLiteral("video"):loc.role;
        ordinal=ScopeEvidence::resolve(doc,{loc.ordinal,track,loc.reverse,false,music,otherAudio?loc.role:QString()});
        if(ordinal.isEmpty())return {};
    }
    if(loc.ref!=Reference::None){
        const auto row=ScopeEvidence::referenceRow(doc,reference);
        if(!roleMatches(doc,row,loc.role)||!roleMatches(doc,row,loc.referenceRole)||!priorMatches(loc.prior,priorAction))return {};
        // Both independent selectors must authenticate the very same row.
        if(loc.ordinal>0&&ordinal!=reference)return {};
        return reference;
    }
    return ordinal;
}
enum class Kind { Target,Keep,Cut,Split,Shorten,Head,Tail,Timeline,Clip,Source,Time,
    Courtesy,Limit,Bind,Continue,Scope,Of,At,From,Anchor,Point,Duration,Nominal,Ending,
    GainProperty,GainSet,GainSetDown,GainSetUp,GainDown,GainUp,GainScale,GainCurrent,GainOriginal,GainTo,Percent,PercentPoints,Mute };
struct Token {Kind kind;QString text;Locator target;qint64 amount=0;};
struct Lex {QList<Token> tokens;bool complete=false;};
inline qint64 percentMilli(const QString&raw){
    bool ok=false;double n=raw.toDouble(&ok);if(!ok)n=chineseInteger(raw);
    const auto milli=n*1000.;
    if(!std::isfinite(milli)||milli<0||milli>400000||std::abs(milli-std::round(milli))>1e-7)return -1;
    return qRound64(milli);
}
inline Lex scan(const QString &s){
    // Longest recognized lexeme wins. Meaningful units, reference forms
    // and operation classes are kept separate from grammatical particles.
    struct Rule{Kind kind;QRegularExpression pattern;};
    static const QList<Rule> rules{
        {Kind::Target,QRegularExpression("^"+locatorPattern())},
        {Kind::Time,QRegularExpression(QStringLiteral(R"(^(?:第)?([0-9]+(?:\.[0-9]+)?|[零〇一二两三四五六七八九十百千]+|半)(毫秒|秒钟|秒|分钟)(半)?)"))},
        {Kind::Percent,QRegularExpression(QStringLiteral(R"(^(?:百分之([0-9]+(?:\.[0-9]+)?|[零〇一二两三四五六七八九十百千]+)|([0-9]+(?:\.[0-9]+)?|[零〇一二两三四五六七八九十百千]+)%))"))},
        {Kind::PercentPoints,QRegularExpression(QStringLiteral(R"(^([0-9]+(?:\.[0-9]+)?|[零〇一二两三四五六七八九十百千]+)个百分点)"))},
        {Kind::Mute,QRegularExpression(QStringLiteral(R"(^(?:设置为静音|设为静音|静音|关闭原声|关掉原声|关闭声音|关掉声音))"))},
        {Kind::GainProperty,QRegularExpression(QStringLiteral(R"(^(?:原声音量|原音音量|音频音量|声音音量|音轨音量|音量|增益|原声|原音|声音))"))},
        {Kind::GainSetDown,QRegularExpression(QStringLiteral(R"(^(?:调低到|调低至|降低到|降低至|减少到|下调到|下调至|降到|降至|降为|降成))"))},
        {Kind::GainSetUp,QRegularExpression(QStringLiteral(R"(^(?:调高到|调高至|提高到|提高至|提升到|提升至|增加到|上调到|上调至|升到|升至|升为))"))},
        {Kind::GainSet,QRegularExpression(QStringLiteral(R"(^(?:调整到|调整为|调节到|调节为|设置为|设置成|设定为|改为|改成|调到|调为|调成|设为|设成|设到|设定到|变为))"))},
        {Kind::GainDown,QRegularExpression(QStringLiteral(R"(^(?:调低|降低|减少|下调|减低|降))"))},
        {Kind::GainUp,QRegularExpression(QStringLiteral(R"(^(?:调高|提高|提升|增加|上调|升))"))},
        {Kind::GainScale,QRegularExpression(QStringLiteral(R"(^(?:乘以|乘上))"))},
        {Kind::GainCurrent,QRegularExpression(QStringLiteral(R"(^(?:当前音量的|现在音量的|目前音量的|现有音量的|原有音量的|当前的|现在的|目前的|现有的))"))},
        // Explicit native unaltered-source nominal gain is not an older
        // timeline value. Ambiguous “原来/之前的音量” stays unrecognized.
        {Kind::GainOriginal,QRegularExpression(QStringLiteral(R"(^(?:未经(?:调整|调节|修改|处理)的(?:原始|源素材)?(?:音量|增益)的|未(?:调整|调节|修改|处理)(?:过)?的(?:原始)?(?:音量|增益)的|(?:原素材|原片|原视频|源素材|源音频)(?:的)?(?:未经调整的|未调整的|原始)?(?:音量|增益)的|原始音量的|原始增益的|原始的))"))},
        {Kind::GainTo,QRegularExpression(QStringLiteral(R"(^(?:到|为|至))"))},
        {Kind::Keep,QRegularExpression(QStringLiteral(R"(^(?:缩短(?:到|为|至|成)|剪短(?:到|为|至|成)|裁短(?:到|为|至|成)|截短(?:到|为|至|成)|裁剪(?:到|为|至|成)|剪到|缩至|裁成|剪成|截成|截取|保留|留下|留取|留))"))},
        {Kind::Cut,QRegularExpression(QStringLiteral(R"(^(?:剪掉|裁掉|截掉|删掉|删除|移除|去掉|删去|裁去|剪去|切掉|切去|减掉))"))},
        {Kind::Split,QRegularExpression(QStringLiteral(R"(^(?:切成两段|分成两段|一分为二|分割|切开|切分|切一刀))"))},
        {Kind::Shorten,QRegularExpression(QStringLiteral(R"(^(?:缩短|剪短|裁短|截短|短))"))},
        {Kind::Timeline,QRegularExpression(QStringLiteral(R"(^(?:工程时间线|项目时间线|时间线|工程时间|项目时间|工程|项目)(?:上|里的|中的|内)?)"))},
        {Kind::Source,QRegularExpression(QStringLiteral(R"(^(?:原素材|原视频|原片|素材|源时间)(?:的?源时间|的?时间|内|里|中)?)"))},
        {Kind::Clip,QRegularExpression(QStringLiteral(R"(^(?:当前片段内|片段内部|片段内|片段里|片段中|片段时间|片段从起点|片段从开头|片段开始后|从片段起点|从片段开头|从片段开始|从起点|从开头)(?:起|算|开始计时)?)"))},
        {Kind::Head,QRegularExpression(QStringLiteral(R"(^(?:开头|片头|起头|起点|最前面|最前|前面|前))"))},
        {Kind::Tail,QRegularExpression(QStringLiteral(R"(^(?:末尾|结尾|片尾|尾部|最后面|最后|后面|后))"))},
        {Kind::Courtesy,QRegularExpression(QStringLiteral(R"(^(?:请你|请您|帮我|替我|麻烦你|麻烦您|麻烦|请|直接|现在|立刻|马上|先))"))},
        {Kind::Limit,QRegularExpression(QStringLiteral(R"(^(?:只针对|仅针对|只对|仅对|只在|仅在|仅仅|单独|只|仅))"))},
        {Kind::Bind,QRegularExpression(QStringLiteral(R"(^(?:把|将|对|针对))"))},
        {Kind::Continue,QRegularExpression(QStringLiteral(R"(^(?:继续|再|接着))"))},
        {Kind::Scope,QRegularExpression(QStringLiteral(R"(^(?:修改|调整|处理|操作|编辑|调节|改|动|调))"))},
        {Kind::Of,QRegularExpression(QStringLiteral(R"(^(?:的))"))},
        {Kind::At,QRegularExpression(QStringLiteral(R"(^(?:在|于))"))},
        {Kind::From,QRegularExpression(QStringLiteral(R"(^(?:从|自))"))},
        {Kind::Anchor,QRegularExpression(QStringLiteral(R"(^(?:开始计时|开始算|起算|开始|算起|起))"))},
        {Kind::Point,QRegularExpression(QStringLiteral(R"(^(?:的位置上|的位置|位置上|位置|处|点))"))},
        {Kind::Duration,QRegularExpression(QStringLiteral(R"(^(?:的时长|的长度|时长|长度))"))},
        {Kind::Nominal,QRegularExpression(QStringLiteral(R"(^(?:的画面|的部分|这部分|画面|部分))"))},
        {Kind::Ending,QRegularExpression(QStringLiteral(R"(^(?:就可以|就够了|即可|就好|就行))"))}
    };
    Lex out;
    for(qsizetype i=0;i<s.size();){
        QRegularExpressionMatch best;const Rule* rule=nullptr;const auto tail=QStringView(s).mid(i);
        for(const auto &r:rules){auto m=r.pattern.matchView(tail);
            if(m.hasMatch()&&m.capturedLength()>0&&(!rule||m.capturedLength()>best.capturedLength())){best=m;rule=&r;}}
        if(!rule||out.tokens.size()>=32)return {};
        Token t{rule->kind,best.captured(),{},0};
        if(t.kind==Kind::Target){t.target=locator(t.text);if(!t.target.valid())return {};}
        if(t.kind==Kind::Time){t.amount=milliseconds(best.captured(1),best.captured(2),!best.captured(3).isEmpty());if(t.amount<=0)return {};}
        if(t.kind==Kind::Percent||t.kind==Kind::PercentPoints){
            t.amount=percentMilli(best.captured(1).isEmpty()?best.captured(2):best.captured(1));if(t.amount<0)return {};
        }
        out.tokens.append(t);i+=best.capturedLength();
    }
    out.complete=!out.tokens.isEmpty();return out;
}
struct Clause {
    Locator target;Operation op=Operation::None;Edge edge=Edge::None;Domain domain=Domain::Unspecified;
    qint64 ms=0,percentMilli=0;GainMode gainMode=GainMode::None;
    QString gainProperty;
    bool originalNominalGain=false;
    bool topic=false,continuation=false,valid=false,mute=false;
};
inline Clause compose(const QString &s){
    Clause c;const auto lex=scan(s);if(!lex.complete)return c;
    const auto &ts=lex.tokens;int targetAt=-1,opAt=-1,timeAt=-1,edgeAt=-1,domainAt=-1,scopeAt=-1;
    bool limit=false,haveDuration=false,explicitFrom=false,explicitLocation=false;
    auto opFor=[](Kind k){return k==Kind::Keep?Operation::Keep:k==Kind::Cut?Operation::Cut:k==Kind::Split?Operation::Split:k==Kind::Shorten?Operation::Shorten:Operation::None;};
    for(int i=0;i<ts.size();++i){
        const auto &t=ts.at(i);const auto k=t.kind;
        const auto prev=i?ts.at(i-1).kind:Kind::Ending,next=i+1<ts.size()?ts.at(i+1).kind:Kind::Ending;
        const auto op=opFor(k);
        if(op!=Operation::None){if(opAt>=0)return {};opAt=i;c.op=op;continue;}
        if(k==Kind::Target){if(targetAt>=0)return {};targetAt=i;c.target=t.target;continue;}
        if(k==Kind::Time){if(timeAt>=0)return {};timeAt=i;c.ms=t.amount;continue;}
        if(k==Kind::Head||k==Kind::Tail){if(edgeAt>=0)return {};edgeAt=i;c.edge=k==Kind::Head?Edge::Head:Edge::Tail;continue;}
        if(k==Kind::Timeline||k==Kind::Clip||k==Kind::Source){
            if(domainAt>=0)return {};domainAt=i;c.domain=k==Kind::Timeline?Domain::Timeline:k==Kind::Clip?Domain::Clip:Domain::Source;continue;}
        if(k==Kind::Courtesy){
            if(timeAt>=0||opAt>=0||edgeAt>=0||domainAt>=0)return {};continue;
        }
        if(k==Kind::Continue){
            // “把最后一段视频的结尾再剪短一秒” has a concrete
            // target, so 再 here never supplies an implicit history reference.
            if(prev==Kind::Tail&&targetAt>=0&&t.text=="再"&&next==Kind::Shorten)continue;
            if(c.continuation||timeAt>=0||opAt>=0||edgeAt>=0||domainAt>=0)return {};c.continuation=true;continue;
        }
        if(k==Kind::Limit){
            if(limit||timeAt>=0||opAt>=0||edgeAt>=0||domainAt>=0)return {};limit=true;continue;
        }
        if(k==Kind::Bind){if(next!=Kind::Target||targetAt>=0)return {};continue;}
        if(k==Kind::Scope){
            // Generic “只改/仅处理” declares positive scope; it is
            // never an operation by itself nor permission for a second write.
            if(!limit||scopeAt>=0||opAt>=0||timeAt>=0||next!=Kind::Target)return {};
            scopeAt=i;continue;
        }
        if(k==Kind::Of){
            if(!(prev==Kind::Target||prev==Kind::Timeline||prev==Kind::Source||prev==Kind::Clip||prev==Kind::Time||prev==Kind::Head||prev==Kind::Tail)||
                !(next==Kind::Head||next==Kind::Tail||next==Kind::Timeline||next==Kind::Clip||next==Kind::Source||next==Kind::Time||
                  next==Kind::Duration||next==Kind::Point||next==Kind::Nominal||opFor(next)!=Operation::None))return {};
            continue;
        }
        if(k==Kind::At||k==Kind::From){
            if(timeAt>=0||!(next==Kind::Target||next==Kind::Timeline||next==Kind::Clip||next==Kind::Source||next==Kind::Head||next==Kind::Tail||next==Kind::Time))return {};
            explicitFrom|=k==Kind::From;explicitLocation=true;continue;
        }
        if(k==Kind::Anchor){
            if(!(prev==Kind::Head||prev==Kind::Tail||prev==Kind::Clip)||timeAt>=0)return {};continue;
        }
        if(k==Kind::Point){if(prev!=Kind::Time)return {};continue;}
        if(k==Kind::Duration){
            if(haveDuration||timeAt>=0||next!=Kind::Time)return {};haveDuration=true;continue;
        }
        if(k==Kind::Nominal){
            if(prev!=Kind::Time&&prev!=Kind::Point&&prev!=Kind::Of)return {};continue;
        }
        if(k==Kind::Ending){if(i+1!=ts.size()||opAt<0||timeAt<0)return {};continue;}
        return {};
    }
    // Chinese transitive split clauses may place the complete cut-time
    // adjunct first: [at/domain time] [split target] or [bind target split].
    // This is a distinct grammar production, not a general reordering of
    // numeric/trim arguments. A bare number before an arbitrary target is
    // insufficient, and the domain still resolves independently below.
    if(targetAt>=0&&timeAt>=0&&targetAt>timeAt&&
        !(c.op==Operation::Split&&opAt>timeAt&&(explicitLocation||domainAt>=0)))return {};
    if(edgeAt>=0&&timeAt>=0&&edgeAt>timeAt)return {};
    if(domainAt>=0&&timeAt>=0&&domainAt>timeAt)return {};
    if(opAt<0&&timeAt<0&&targetAt>=0&&domainAt<0&&!haveDuration&&!c.continuation){c.topic=true;c.valid=true;return c;}
    if(opAt<0||timeAt<0||c.ms<=0)return {};
    if(c.op==Operation::Split){
        if(haveDuration)return {};
        // “从头/从片段开头” is clip-relative; a tail distance
        // requires a distinct explicit domain and is intentionally rejected.
        if(c.edge==Edge::Tail)return {};
        if(c.edge==Edge::Head){
            if(c.domain!=Domain::Unspecified&&c.domain!=Domain::Clip)return {};
            c.domain=Domain::Clip;c.edge=Edge::None;
        }
        if(explicitFrom&&c.domain==Domain::Unspecified)return {};
    }else{
        // Domain is distinct from the trim edge. Only a clip-start anchor
        // can express the head edge; absolute source/project times do not.
        if(c.domain==Domain::Clip){
            const auto d=domainAt>=0?ts.at(domainAt).text:QString();
            if(c.edge!=Edge::None||!d.contains("开头")&&!d.contains("起点")&&!d.contains("开始"))return {};
            c.edge=Edge::Head;c.domain=Domain::Unspecified;
        }else if(c.domain!=Domain::Unspecified)return {};
        if(c.op==Operation::Shorten&&ts.at(opAt).text=="短"&&!c.continuation)return {};
        if(haveDuration&&c.op==Operation::Cut)return {};
    }
    c.valid=true;return c;
}
inline Clause composeGain(const QString&s){
    Clause c;const auto lex=scan(s);if(!lex.complete)return {};
    const auto &ts=lex.tokens;int locAt=-1,propertyAt=-1,actionAt=-1,valueAt=-1,baseAt=-1,adjustAt=-1;
    bool limit=false,points=false;
    auto mode=[](Kind k){
        if(k==Kind::GainSet)return GainMode::Set;
        if(k==Kind::GainSetDown)return GainMode::SetDown;
        if(k==Kind::GainSetUp)return GainMode::SetUp;
        if(k==Kind::GainDown)return GainMode::Decrease;
        if(k==Kind::GainUp)return GainMode::Increase;
        if(k==Kind::GainScale)return GainMode::Scale;
        return GainMode::None;
    };
    for(int i=0;i<ts.size();++i){
        const auto &t=ts.at(i);const auto k=t.kind;
        const auto prev=i?ts.at(i-1).kind:Kind::Ending,next=i+1<ts.size()?ts.at(i+1).kind:Kind::Ending;
        const auto op=mode(k);
        if(op!=GainMode::None){if(actionAt>=0||valueAt>=0)return {};
            actionAt=i;c.gainMode=op;continue;}
        if(k==Kind::Target){if(locAt>=0||valueAt>=0)return {};locAt=i;c.target=t.target;continue;}
        if(k==Kind::GainProperty){if(propertyAt>=0||valueAt>=0)return {};propertyAt=i;c.gainProperty=t.text;continue;}
        if(k==Kind::Percent||k==Kind::PercentPoints){if(valueAt>=0||actionAt<0||propertyAt<0)return {};
            valueAt=i;c.percentMilli=t.amount;points=k==Kind::PercentPoints;continue;}
        if(k==Kind::GainCurrent||k==Kind::GainOriginal){
            if(baseAt>=0||valueAt>=0||actionAt<0||next!=Kind::Percent)return {};
            baseAt=i;c.originalNominalGain=k==Kind::GainOriginal;continue;
        }
        if(k==Kind::Courtesy){if(actionAt>=0||valueAt>=0)return {};continue;}
        if(k==Kind::Continue){if(c.continuation||actionAt>=0||valueAt>=0)return {};c.continuation=true;continue;}
        if(k==Kind::Limit){if(limit||actionAt>=0||valueAt>=0)return {};limit=true;continue;}
        if(k==Kind::Bind){if(valueAt>=0||!(next==Kind::Target||next==Kind::GainProperty))return {};continue;}
        if(k==Kind::Of){if(prev!=Kind::Target||next!=Kind::GainProperty)return {};continue;}
        if(k==Kind::Scope){
            // Generic scope modification only qualifies a later exact
            // gain verb, or creates an explicit "adjust ... to VALUE"
            // production. Never treat a bare topic as a mutation.
            if(adjustAt>=0||actionAt>=0||valueAt>=0||!(next==Kind::Target||next==Kind::GainProperty))return {};
            adjustAt=i;continue;
        }
        if(k==Kind::GainTo){
            if(adjustAt<0||propertyAt<0||actionAt>=0||valueAt>=0)return {};
            actionAt=i;c.gainMode=GainMode::Set;continue;
        }
        if(k==Kind::Ending){if(i+1!=ts.size()||valueAt<0)return {};continue;}
        return {};
    }
    if(actionAt<0||valueAt<0||propertyAt<0||c.gainMode==GainMode::None)return {};
    if(adjustAt>=0){
        const auto w=ts.at(adjustAt).text;
        if(!QStringList{"调整","调节","调","修改","改"}.contains(w)&&!limit)return {};
    }
    if(points){
        if(baseAt>=0)return {};
        if(c.gainMode==GainMode::Decrease)c.gainMode=GainMode::PointsDown;
        else if(c.gainMode==GainMode::Increase)c.gainMode=GainMode::PointsUp;
        else return {};
    }else if(baseAt>=0){
        if(c.gainMode!=GainMode::Set&&c.gainMode!=GainMode::SetDown&&c.gainMode!=GainMode::SetUp)return {};
        if(c.originalNominalGain){
            // Absolute target relative to the unaltered source's unit
            // gain. Keep the absolute directional contract, and require
            // separate native source-unity proof in LegacyScoped.
        }else{
            // "set to X% of current" denotes a multiplier.
            if(c.gainMode==GainMode::SetDown&&c.percentMilli>100000)return {};
            if(c.gainMode==GainMode::SetUp&&c.percentMilli<100000)return {};
            c.gainMode=GainMode::Scale;
        }
    }
    c.op=Operation::Gain;c.valid=true;return c;
}
inline Clause composeMute(const QString&s){
    Clause c;const auto lex=scan(s);if(!lex.complete)return {};const auto&ts=lex.tokens;
    bool action=false,property=false,limit=false;QString gainProperty;
    for(qsizetype i=0;i<ts.size();++i){
        const auto&t=ts.at(i);const auto k=t.kind,prev=i?ts.at(i-1).kind:Kind::Ending,next=i+1<ts.size()?ts.at(i+1).kind:Kind::Ending;
        if(k==Kind::Target){if(c.target.valid())return {};c.target=t.target;continue;}
        if(k==Kind::Mute){if(action)return {};action=true;if(t.text.contains("原声"))gainProperty="原声";continue;}
        if(k==Kind::GainProperty){if(property||action)return {};property=true;gainProperty=t.text;continue;}
        if(k==Kind::Courtesy){if(action)return {};continue;}
        if(k==Kind::Limit){if(limit||action)return {};limit=true;continue;}
        if(k==Kind::Bind){if(next!=Kind::Target)return {};continue;}
        if(k==Kind::Of){if(prev!=Kind::Target||(next!=Kind::GainProperty&&next!=Kind::Mute))return {};continue;}
        if(k==Kind::Ending){if(!action||i+1!=ts.size())return {};continue;}
        return {};
    }
    if(!action)return {};
    c.op=Operation::Gain;c.gainMode=GainMode::Set;c.percentMilli=0;c.gainProperty=gainProperty.isEmpty()?QStringLiteral("音量"):gainProperty;
    c.mute=true;c.valid=true;return c;
}
inline const QString &holdPattern(){
    static const QString p=QStringLiteral(R"((?:不要动|不动|保持不变|保持原样|保持原位置|原样保留|完整保留|不修改|不改|别动|不要改|不要修改|别碰|不变|保留原样))");
    return p;
}
inline bool generalProtection(const QString &s){
    static const QRegularExpression other(QStringLiteral(R"(^(?:但|不过)?(?:当前|现有|已有)?(?:其他|其余|别的|剩下的|其它)(?:的)?(?:所有|全部)?(?:片段|视频片段|视频|镜头|内容|素材|画面|轨道|音轨|字幕|配音|音乐|东西|其他内容)?(?:都|一律|全部|均)?(?:不要动|不动|保持不变|保持原样|保持原位置|原样保留|完整保留|不修改|不改|别动|不要改|不要修改|别碰|不变|保留原样)$)"));
    static const QRegularExpression arrangement(QStringLiteral(R"(^(?:不|不要|不用|别)(?:自动)?(?:重排|重新排列)(?:时间线|片段|镜头)?$|^(?:不|不要|不用|别)(?:自动)?(?:移动|挪动|挪|往前移动)(?:其他|其余|后面|后续|任何其他|别的)(?:的)?(?:片段|视频|镜头|时间线)?$|^(?:不|不要|不用|别)(?:自动)?(?:填补|补齐|填满)(?:空位|空隙|间隙|空白)$|^(?:保持|保留)(?:原位置|原时间线布局|原时间线|其他片段原位置|其他镜头原位置)$|^(?:不|不要|不用)导出$|^只(?:保留|保存)草稿$)"));
    static const QRegularExpression relative(QStringLiteral(R"(^(?:前面|后面|之前|之后|后续)(?:的)?(?:片段|视频|镜头|轨道)(?:都|均)?(?:不要动|不动|保持不变|保持原样|保持原位置|不修改|不改|别动|不要改|别碰|不变)$)"));
    // A hold of a whole named track/role is NOT a non-target promise.
    // Only transitions remain here: the exact native operations already
    // exclude transition-mutating geometry and verify every other field.
    static const QRegularExpression transitionHold(QStringLiteral(R"(^(?:现有|已有|原来的|原有)?转场(?:保持不变|保持原样|不改|别动|不动|不要改|不变|原样保留)$)"));
    static const QRegularExpression noAdd(QStringLiteral(R"(^(?:开头|末尾|结尾|片头|片尾)?(?:不|不要|不用|别|禁止)(?:(?:再|额外|新增|添加|增加|加上|加|生成|配上|配|新))*?(?:背景音乐|配乐|音乐|BGM|字幕|旁白|配音|转场)$)"));
    // Unspecified no-addition is a protection, never an operation. The
    // exact finite compiler already forbids any extra row/material.
    static const QRegularExpression noExtra(QStringLiteral(R"(^(?:不|不要|不用|不必|禁止|别)(?:再|额外|另外)?(?:任何)?(?:新增|添加|增加|加上|加)(?:任何)?(?:额外)?(?:东西|内容|素材|元素|片段)$)"));
    return other.match(s).hasMatch()||arrangement.match(s).hasMatch()||relative.match(s).hasMatch()||
        transitionHold.match(s).hasMatch()||noAdd.match(s).hasMatch()||noExtra.match(s).hasMatch();
}
inline Locator specificProtection(const QString&s){
    static const QRegularExpression suffix("^("+locatorPattern()+")(?:都|一律)?"+holdPattern()+"$");
    static const QRegularExpression head("^(?:不要(?:动|改|修改)|别(?:动|碰|改)|不(?:改|动|修改)|保留)("+locatorPattern()+")(?:原样|保持原样)?$");
    auto m=suffix.match(s);if(!m.hasMatch())m=head.match(s);return m.hasMatch()?locator(m.captured(1)):Locator{};
}
// Complete protected-object grammar, independent of the verb's position.
// A "non-target" certificate promises the entire remainder of the actual
// document unchanged, not merely the named property.
inline int fieldMask(const QString&s){
    const auto parts=s.split(QRegularExpression(QStringLiteral("[、和及与]+")),Qt::SkipEmptyParts);
    if(parts.isEmpty())return NoField;
    int mask=NoField;
    for(const auto &f:parts){
        if(QStringList{"音量","增益","原声音量","原音音量","声音音量"}.contains(f))mask|=GainField;
        else if(QStringList{"画面","视频画面","画质","颜色","构图","画面位置","尺寸","画幅","视觉效果"}.contains(f))mask|=PictureField;
        else if(QStringList{"时长","长度","位置","原位置","开始时间","结束时间","入点","出点","起止时间","时间范围","速度","倍速","播放速度","片段顺序"}.contains(f))mask|=TimeField;
        else if(QStringList{"原声","原音","声音","声音内容","音频","音轨"}.contains(f))mask|=SoundField;
        else if(QStringList{"参数","属性","设置"}.contains(f))mask|=AllField;
        else if(f=="淡入")mask|=FadeInField;
        else if(f=="淡出")mask|=FadeOutField;
        else if(QStringList{"字幕文字","文字","文本","内容"}.contains(f))mask|=TextField;
        else if(QStringList{"字幕","转场","配乐","配音","旁白","音效"}.contains(f))mask|=OtherField;
        else return -1;
    }
    return mask;
}
// Role words that expressly name an independent medium/role, rather
// than a property of the positive row (for example bare "画面" or "原声").
// An ambiguous generic field cannot silently acquire another scope.
inline QString independentHeldRole(const QString&word){
    if(word=="提示音")return "effect";
    const auto role=OwnerLocator::role(word);
    if(QStringList{"music","voice","original","effect"}.contains(role)||
       word=="独立音轨"||word=="字幕")return role;
    return {};
}
struct RoleObject {bool seen=false;Protection hold;};
inline RoleObject protectedRoleObject(QString s){
    static const QRegularExpression existing(QStringLiteral("^(?:现有|已有|原来的|原有)"));
    s.remove(existing);
    const auto parts=s.split(QRegularExpression(QStringLiteral("以及|、|和|及|与")),Qt::KeepEmptyParts);
    RoleObject out;QStringList roles;int fields=NoField;bool complete=true;
    for(const auto &part:parts){
        const auto role=independentHeldRole(part);
        if(!role.isEmpty()){
            out.seen=true;if(!roles.contains(role))roles.append(role);
        }else{
            const auto mask=fieldMask(part);
            if(mask<=0)complete=false;else fields|=mask;
        }
    }
    // A mixed role/property protection still carries both obligations.
    // Never collapse a recognized role to "OtherField" or omit unknown
    // tokens: either would turn the owner's hold into write authority.
    if(out.seen&&complete)out.hold={ProtectionKind::RoleHold,{},fields,roles};
    return out;
}
inline Protection protectedObject(QString s){
    static const QRegularExpression trailing(QStringLiteral("(?:都|均|一律|全部)$"));
    s.remove(trailing);
    // "except X" must later resolve to the actual positive target;
    // no string-level complement can protect the wrong row.
    static const QRegularExpression except("^(?:除|除了)("+locatorPattern()+")(?:外|以外|之外)(?:的)?(.*)$");
    const auto ex=except.match(s);
    if(ex.hasMatch()){
        const auto l=locator(ex.captured(1));const auto tail=ex.captured(2);
        if(!l.valid())return {};
        if(tail.isEmpty())return {ProtectionKind::ExceptTarget,l,NoField};
        // Only the independently parsed complement may follow an exception.
        static const QRegularExpression rest(QStringLiteral(R"(^(?:(?:任何|所有|全部|一切)(?:的)?)*(?:(?:其他|其它|其余|剩余|剩下的)(?:的)?)?(?:任何|所有|全部|一切)?(?:内容|东西|地方|区域|部分|片段|视频|视频片段|镜头|轨道|音轨|素材|帧|参数|属性|设置|调整|改动|修改|操作|变化)?$)"));
        return rest.match(tail).hasMatch()?Protection{ProtectionKind::ExceptTarget,l,NoField}:Protection{};
    }
    static const QRegularExpression other(QStringLiteral(R"(^(?:(?:任何|所有|全部|一切)(?:的)?)*(?:其他|其它|其余|别的|剩余|剩下的)(?:的)?(?:(?:任何|所有|全部|一切)(?:的)?)*(?:视频片段|片段|视频|镜头|画面|内容|东西|地方|区域|部分|素材|原片|轨道|音轨|字幕|配音|旁白|音乐|音效|转场|参数|属性|设置|调整|改动|修改|操作|变化)?(?:的)?(.*)$)"));
    const auto m=other.match(s);
    if(m.hasMatch()){
        const auto rest=m.captured(1);
        if(rest.isEmpty()||fieldMask(rest)>0)return {ProtectionKind::NonTarget,{},NoField};
        return {};
    }
    static const QRegularExpression named("^(?:把|将)?("+locatorPattern()+")(?:的)?(.*)$");
    const auto n=named.match(s);
    if(n.hasMatch()){
        const auto l=locator(n.captured(1));const auto suffix=n.captured(2);
        const auto fields=suffix.isEmpty()?NoField:fieldMask(suffix);
        if(l.valid()&&fields>=0)return {ProtectionKind::Specific,l,fields};
        return {};
    }
    const auto role=protectedRoleObject(s);
    if(role.seen)return role.hold;
    const auto fields=fieldMask(s);
    if(fields>0)return {ProtectionKind::TargetFields,{},fields};
    return {};
}
inline Protection protection(QString s){
    static const QRegularExpression courtesy(QStringLiteral("^(?:(?:请你|请您|请|麻烦你|麻烦您|麻烦))*"));
    s.remove(courtesy);
    // Protect all captions, including the user's manually edited rows.
    static const QRegularExpression manualCaptions(QStringLiteral(
        R"(^(?:保留)?(?:我)?(?:手工|手动|人工)(?:加|添加|修改|改)(?:过)?的字幕(?:不动|不改|保持原样|保持不变)$)"));
    if(manualCaptions.match(s).hasMatch())return {ProtectionKind::RoleHold,{},NoField,{"subtitle"}};
    // Keep the previously certified no-addition/placement forms; the
    // following compositional grammar covers general pre/postposed holds.
    const auto old=specificProtection(s);
    if(old.valid())return {ProtectionKind::Specific,old,NoField};
    // A complete list of independently identified protected audio roles
    // is not an assertion that the positive target is unrelated. The
    // compiler must verify the target does not belong to any listed role.
    static const QString roleWord=QStringLiteral("(?:")+OwnerLocator::rolePattern()+QStringLiteral("|提示音)");
    static const QRegularExpression roleHold(QStringLiteral("^(?:现有|已有|原来的|原有)?(")+roleWord+
        QStringLiteral("(?:(?:、|和|及|与|以及)")+roleWord+
        QStringLiteral(")*)(?:都|均|全部)?(?:维持|保持|保留)(?:原来的设置|原有设置|现有设置|原样|不变|原状)$"));
    const auto held=roleHold.match(s);
    if(held.hasMatch()){
        QStringList roles;
        for(const auto &word:held.captured(1).split(QRegularExpression(QStringLiteral("以及|、|和|及|与")),Qt::SkipEmptyParts)){
            const auto role=word=="提示音"?QStringLiteral("effect"):OwnerLocator::role(word);
            if(role.isEmpty())return {};
            if(!roles.contains(role))roles.append(role);
        }
        if(!roles.isEmpty())return {ProtectionKind::RoleHold,{},NoField,roles};
    }
    // These are the short hold forms that formerly fell into
    // generalProtection as NonTarget. Resolve the actual whole-role
    // operand before considering any generic protection fallback.
    static const QRegularExpression shortRoleHold(QStringLiteral(
        R"(^(.*?)(?:都|均|全部)?(?:不改|别动|不动|不要改|不变|原样保留|保持不变|保持原样)$)"));
    const auto shortHeld=shortRoleHold.match(s);
    if(shortHeld.hasMatch()){
        const auto role=protectedRoleObject(shortHeld.captured(1));
        if(role.seen)return role.hold;
    }
    if(generalProtection(s))return {ProtectionKind::NonTarget,{},NoField};
    static const QString polarity=QStringLiteral("(?:不要|不用|不必|无需|禁止|别|不)");
    static const QString modifiers=QStringLiteral("(?:(?:再|去|额外|另外|随意|自动))*?");
    static const QString change=QStringLiteral("(?:调整|修改|更改|改动|改变|移动|挪动|挪|处理|操作|重排|重新排列|删除|变更|改|动|碰)");
    static const QString neg=polarity+modifiers+"(?:(?:做|作|进行)(?:任何|额外)?"+change+"?|"+change+")";
    static const QRegularExpression prefix("^"+neg+"(.+)$"),suffix("^(.+?)"+neg+"$");
    static const QRegularExpression boundNeg("^"+polarity+modifiers+"(?:对|给|把|将)(.+?)(?:(?:做|作|进行)(?:任何|额外)?)?"+change+"$");
    static const QRegularExpression keepFront(QStringLiteral(R"(^(?:保持|保留|维持)(.+?)(?:不变|不动|原样|原状|原位|原位置)$)"));
    static const QRegularExpression keepBack(QStringLiteral(R"(^(.+?)(?:保持不变|保持不动|保持原样|保持原状|保持原位|保持原位置|原样保留|完整保留|原封不动|不变)$)"));
    for(const auto *r:{&prefix,&suffix,&boundNeg,&keepFront,&keepBack}){
        const auto m=r->match(s);if(!m.hasMatch())continue;
        const auto p=protectedObject(m.captured(1));if(p.valid())return p;
    }
    return {};
}
inline ContextAssertion contextAssertion(const QString&s){
    // Neutral current-project declarations/locative scope adjuncts. They
    // cannot contain edit verbs, negated/conditional/query or foreign names.
    static const QString subject=QStringLiteral("(?:(?:现在|目前|当前|本次|这次)(?:我|我们)?|(?:我|我们)(?:现在|目前|当前|本次|这次)?|(?:工程|项目|草稿|时间线)(?:现在|目前|当前)?|这)?");
    static const QString relation=QStringLiteral("(?:(?:仍然|仍旧|依旧|仍|还|就)?(?:是在|是|在|处于)|还是|仍然处在|仍处在)");
    static const QString project=QStringLiteral("(?:工程|项目|草稿|时间线)");
    static const QString place=QStringLiteral("(?:里面|之中|里|内|中|上)?");
    static const QString currentScope=QStringLiteral("(?:(?:当前|现有|现在)(?:的)?(?:这个|该|本)?|这个|该|本)");
    static const QString previousScope=QStringLiteral("(?:同一个|同一|原|(?:原来|原先|之前|刚才|刚刚|上次|上一轮)(?:的)?(?:那个|这个)?)");
    static const QRegularExpression current("^"+subject+relation+currentScope+project+place+"$");
    static const QRegularExpression prior("^"+subject+relation+previousScope+project+place+"$");
    if(prior.match(s).hasMatch())return ContextAssertion::SamePriorProject;
    if(current.match(s).hasMatch())return ContextAssertion::CurrentProject;
    return ContextAssertion::None;
}
inline ContextAssertion contextOnly(const QString&raw){
    auto s=normalize(raw);
    if(s.isEmpty()||s.size()>1000||s.contains(QRegularExpression(QStringLiteral("[?？\"“”‘’「」『』]"))))return ContextAssertion::None;
    // Only one fully consumed neutral declaration; no query or directive
    // is swallowed even if the first clause happens to describe a project.
    s.remove(QRegularExpression(QStringLiteral("[。！!]+$")));
    const auto speech=ClauseCertificate::classify(raw);
    using A=ClauseCertificate::Act;
    if(!speech.complete||speech.spans.size()!=1||speech.spans.first().act==A::QueryNow||
       speech.spans.first().act==A::Deferred||speech.spans.first().act==A::GlobalHold||
       speech.spans.first().act==A::LocalHold||speech.spans.first().act==A::EditNow)return ContextAssertion::None;
    return contextAssertion(s);
}
// Endpoint/length names compose into one preserved timing field. A
// hold is accepted only when the complete object list and predicate are
// consumed; it cannot conceal a second target or another action.
inline bool propertyTimingHold(QString s){
    static const QRegularExpression prefix(QStringLiteral(R"rx(^(?:保持|保留)(?:原有|现有|原来的|原来|原)?(?:字幕(?:的)?)?(?<fields>.+)$)rx"));
    static const QRegularExpression suffix(QStringLiteral(R"rx(^(?:现有|原有|原来的|原来|原)?(?:字幕(?:的)?)?(?<fields>.+?)(?:保持原样|保持不变|保持|不改动|不修改|不调整|原样保留|不变|不改|不动)$)rx"));
    auto m=suffix.match(s);if(!m.hasMatch())m=prefix.match(s);if(!m.hasMatch())return false;
    const auto fields=m.captured("fields").split(QRegularExpression(QStringLiteral("以及|、|和|及|与")),Qt::KeepEmptyParts);
    if(fields.isEmpty()||fields.size()>4)return false;
    static const QRegularExpression field(QStringLiteral(R"rx(^(?:(?:开始|起始|起点|入点|结束|终止|终点|出点|起止|起讫)(?:时间|时刻)?|时长|长度|时间范围|时间|原位置|位置|时间点)$)rx"));
    for(const auto &f:fields)if(!field.match(f).hasMatch())return false;
    return true;
}
inline bool transcriptionHold(const QString&s){
    static const QRegularExpression hold(QStringLiteral(
        R"rx(^(?:不要|不用|无需|不必|别|不)(?:重新|再次|再)?(?:听写|转录|识别)(?:原片的?|原视频的?|视频的?)?(?:原声|原音|声音|语音|台词|口播|录音)$)rx"));
    return hold.match(s).hasMatch();
}
// Complete property operations: keep literal text out of normalization,
// and use the existing independent target resolver and hold grammar.
inline Syntax propertyParse(const QString&raw){
    Syntax out;const auto turn=ClauseCertificate::classify(raw);
    using A=ClauseCertificate::Act;
    if(!turn.complete||raw.size()>1000)return {};
    static const QString prefix=QStringLiteral("(?:(?:请你|请您|请|帮我|替我|麻烦你|麻烦|先|直接|只|仅|给|对|把|将))*");
    static const QString amount=QStringLiteral("([0-9]+(?:\\.[0-9]+)?|[零〇一二两三四五六七八九十百]+|半)(毫秒|秒钟|秒)");
    static const QString edge=QStringLiteral("(淡入|淡出)");
    static const QString verb=QStringLiteral("(?:(?:加上|加入|加个|加|设置|设定|设为|设成|设|改为|改成|调成|调为|做|使用|添加))*");
    static const QRegularExpression edgeFirst("^"+verb+edge+"(?:为|成|到|时长为|时长)?" +amount);
    static const QRegularExpression valueFirst("^"+verb+amount+"(?:的)?"+edge);
    static const QString captionLocator=QStringLiteral("(?:(?:倒数)?第([0-9零〇一二两三四五六七八九十百]+)(?:条|行|段|个)(?:的)?字幕(?:文字)?|((?:当前)?(?:选中|所选)的?字幕(?:文字)?)|((?:现有的?|已有的?|当前的?)?(?:唯一(?:一条)?字幕)|(?:现有|已有)的?字幕)(?:文字)?)");
    static const QRegularExpression capTarget("^"+prefix+captionLocator+"(?:的文字|的文本|的内容|文字|文本|内容)?(?:只|仅)?(?:修改为|修改成|改为|改成|变为|变成|更新为|更新成|替换为|替换成|换为|换成|写为|写成|设为|设成|设置为|设置成)$");
    bool wrote=false,onlyText=false;
    for(const auto&span:turn.spans){
        const auto clause=ClauseCertificate::text(raw,span).trimmed();
        if(span.act==A::QueryNow||span.act==A::Deferred||span.act==A::GlobalHold)return {};
        const auto text=normalize(clause);
        // Keep the entire original literal exact (including whitespace and punctuation).
        qsizetype q=-1;for(qsizetype i=0;i<clause.size();++i)if(!ClauseCertificate::quoteEnd(clause.at(i)).isNull()){q=i;break;}
        if(!wrote&&q>=0){
            auto head=normalize(clause.left(q));const auto m=capTarget.match(head);
            const auto end=ClauseCertificate::quoteEnd(clause.at(q));
            if(!m.hasMatch()||end.isNull()||clause.back()!=end||clause.indexOf(end,q+1)!=clause.size()-1)return {};
            const auto literal=clause.mid(q+1,clause.size()-q-2);
            if(literal.isEmpty()||literal.trimmed()!=literal||literal.size()>512||literal.contains(QChar::Null))return {};
            Locator loc;loc.role="subtitle";
            if(!m.captured(2).isEmpty())loc.ref=Reference::Selection;
            else if(!m.captured(3).isEmpty())loc.uniqueRole=true;
            else{bool ok=false;auto n=m.captured(1).toInt(&ok);if(!ok)n=chineseInteger(m.captured(1));
                if(n<=0||n>999)return {};loc.ordinal=n;loc.reverse=head.contains("倒数");}
            out.target=loc;out.reference=loc.ref;out.captionText=literal;out.operation=Operation::CaptionText;wrote=true;continue;
        }
        if(!wrote){
            // Only a complete video locator and independent visual edges.
            // No implicit transition, audio fade or general picture effect.
            const QRegularExpression target("^"+prefix+"("+locatorPattern()+")(?:的)?(画面|视觉)?");
            const auto m=target.match(text);
            if(m.hasMatch()){
                auto loc=locator(m.captured(1));
                if(loc.role=="video"&&loc.valid()&&loc.ref!=Reference::History&&!loc.homogeneous&&!loc.uniqueRole&&
                   (!m.captured(2).isEmpty()||explicitRoleSuffix(m.captured(1))=="video")){
                    auto remaining=text.mid(m.capturedLength());
                    qint64 fi=-1,fo=-1;
                    for(int i=0;i<2&&!remaining.isEmpty();++i){
                        auto e=edgeFirst.match(remaining);QString name,n,u;
                        if(e.hasMatch()){name=e.captured(1);n=e.captured(2);u=e.captured(3);}
                        else{e=valueFirst.match(remaining);if(!e.hasMatch())break;n=e.captured(1);u=e.captured(2);name=e.captured(3);}
                        const auto ms=n=="0"?0:milliseconds(n,u);
                        if(ms<0||(name=="淡入"?fi:fo)>=0)return {};
                        (name=="淡入"?fi:fo)=ms;remaining.remove(0,e.capturedLength());
                        if(!remaining.isEmpty()){
                            const auto sep=QRegularExpression(QStringLiteral("^(?:和|及|与|以及|、)")).match(remaining);
                            if(!sep.hasMatch())break;remaining.remove(0,sep.capturedLength());
                            if(remaining.isEmpty())return {};
                        }
                    }
                    if(remaining.isEmpty()&&(fi>=0||fo>=0)){
                        out.target=loc;out.reference=loc.ref;out.operation=Operation::VisualFade;
                        out.fadeIn=fi;out.fadeOut=fo;wrote=true;continue;
                    }
                }
            }
        }
        // A second bare edge in the immediately following clause has
        // the same explicit video subject only if it is a complete scalar
        // edge predicate, never a separate target or an unknown suffix.
        if(wrote&&out.operation==Operation::VisualFade&&out.protections.isEmpty()&&q<0){
            auto e=edgeFirst.match(text);QString name,n,u;
            if(e.hasMatch()){name=e.captured(1);n=e.captured(2);u=e.captured(3);}
            else{e=valueFirst.match(text);if(e.hasMatch()){name=e.captured(3);n=e.captured(1);u=e.captured(2);}}
            if(e.hasMatch()&&e.capturedLength()==text.size()){
                const auto ms=n=="0"?0:milliseconds(n,u);auto&slot=name=="淡入"?out.fadeIn:out.fadeOut;
                if(ms<0||slot>=0)return {};slot=ms;continue;
            }
        }
        // Context/holds are parsed independently, never treated as a source
        // of replacement text or an additional active command.
        const auto context=contextAssertion(text);
        if(context==ContextAssertion::CurrentProject&&out.context==ContextAssertion::None){out.context=context;continue;}
        if(context!=ContextAssertion::None)return {};
        if(text=="淡入不变"||text=="淡入保持不变"){out.protections.append({ProtectionKind::TargetFields,{},FadeInField});continue;}
        if(text=="淡出不变"||text=="淡出保持不变"){out.protections.append({ProtectionKind::TargetFields,{},FadeOutField});continue;}
        if(QRegularExpression(QStringLiteral("^(?:现有|已有|原有|原来的)?(?:字幕|字幕文字|文字)(?:保持不变|保持原样|不变|不改|不要改|别动|不动)$")).match(text).hasMatch()){
            out.protections.append({ProtectionKind::TargetFields,{},TextField});continue;
        }
        if(transcriptionHold(text)){
            out.protections.append({ProtectionKind::TargetFields,{},SoundField});continue;
        }
        if(propertyTimingHold(text)||text=="只改文字"||text=="只改字幕文字"||text=="仅修改文字"){
            if(text.startsWith("只")||text.startsWith("仅"))onlyText=true;
            out.protections.append({ProtectionKind::TargetFields,{},TimeField});continue;
        }
        const auto hold=protection(text);
        if(!hold.valid()||hold.target.ref!=Reference::None)return {};
        out.protections.append(hold);
    }
    if(!wrote||(onlyText&&out.operation!=Operation::CaptionText))return {};
    out.valid=true;return out;
}
// Delete one existing timeline row, never an asset, file, project,
// multiple targets, or ripple edit. All clauses must be consumed.
inline Syntax removalParse(const QString&raw){
    const auto owner=OwnerLocator::inspect(raw);
    if(owner.hasLiteral&&(!owner.complete||owner.literals.isEmpty()))return {};
    const auto structural=owner.hasLiteral?OwnerLocator::rewrite(raw,owner):raw;
    const auto turn=ClauseCertificate::classify(owner.hasLiteral?OwnerLocator::mask(raw,owner):raw);
    using A=ClauseCertificate::Act;
    if(!turn.complete||raw.size()>1000)return {};
    // Only explicit requests for help can take the polite question form.
    // Capability questions and conditional clauses still fail the turn guard.
    static const QString pref=QStringLiteral("(?:(?:能不能|可不可以|能否)(?:帮我|替我))?(?:(?:请你|请您|请|帮我|替我|麻烦你|麻烦|先|直接|只|仅))*");
    static const QString op=QStringLiteral("(?:删除|删掉|删去|移除|去掉|移出时间线)");
    static const QString captions=QStringLiteral("(?:(?:倒数)?第[0-9零〇一二两三四五六七八九十百]+(?:条|行|段|个)(?:的)?字幕|(?:当前)?(?:选中|所选)的?字幕|(?:现有的?|已有的?|当前的?)?唯一(?:一条)?字幕)");
    static const QString noun="(?:"+locatorPattern()+"|"+captions+")";
    static const QRegularExpression before("^"+pref+"(?:从(?:当前)?时间线(?:中|上|里)?|在(?:当前)?时间线(?:中|上|里)?)?"+op+"("+noun+")$");
    static const QRegularExpression after("^"+pref+"(?:把|将)?("+noun+")(?:整段|整条|整块)?"+op+"$");
    static const QRegularExpression clipOrdinal(QStringLiteral("^((?:倒数)?)第([0-9零〇一二两三四五六七八九十百]+)(?:条|行|段|个)(?:的)?字幕$"));
    Syntax out; bool wrote=false,decision=false;
    // Mask/rewrite may shorten offsets; split structural text itself.
    const auto structuralTurn=ClauseCertificate::classify(structural);
    if(!structuralTurn.complete||structuralTurn.spans.size()!=turn.spans.size())return {};
    for(qsizetype i=0;i<turn.spans.size();++i){
        const auto act=turn.spans.at(i).act;
        if(act==A::QueryNow||act==A::Deferred||act==A::GlobalHold)return {};
        auto text=normalize(ClauseCertificate::text(structural,structuralTurn.spans.at(i)));
        if(act==A::Topic&&ClauseCertificate::decidedDiscourse(text)){
            if(wrote||decision)return {};decision=true;continue;
        }
        auto m=before.match(text);if(!m.hasMatch())m=after.match(text);
        if(m.hasMatch()){
            if(wrote||act==A::LocalHold)return {};
            const auto target=m.captured(1);auto l=locator(target);
            if(!l.valid()){
                const auto c=clipOrdinal.match(target);
                if(c.hasMatch()){bool ok=false;auto n=c.captured(2).toInt(&ok);if(!ok)n=chineseInteger(c.captured(2));
                    if(n<1||n>999)return {};l.ordinal=n;l.reverse=!c.captured(1).isEmpty();l.role="subtitle";}
                else if(QRegularExpression("^"+captions+"$").match(target).hasMatch()){
                    l.role="subtitle";
                    if(target.contains("选中")||target.contains("所选"))l.ref=Reference::Selection;else l.uniqueRole=true;
                }
            }
            if(!l.valid()||l.ref==Reference::History)return {};
            // Bare section ordinals are only homogeneous-timeline
            // locators. Explicit video/audio/voice/role remains distinct.
            if(l.ordinal&&!l.uniqueRole&&l.exactName.isEmpty()&&explicitRoleSuffix(target).isEmpty()&&l.role!="subtitle")
                l.homogeneous=true;
            if(l.ref==Reference::Selection&&l.role.isEmpty()&&!target.contains("选中")&&!target.contains("所选"))return {};
            out.target=l;out.reference=l.ref;out.operation=Operation::Remove;wrote=true;continue;
        }
        const auto context=contextAssertion(text);
        if(context==ContextAssertion::CurrentProject&&out.context==ContextAssertion::None){out.context=context;continue;}
        if(context!=ContextAssertion::None)return {};
        if(QRegularExpression(QStringLiteral("^(?:原素材|原文件|源文件|原片|素材库|源素材)(?:保留|保持原样|保持不变|不动|不删|不删除|不要删除)$")).match(text).hasMatch()||
           QRegularExpression(QStringLiteral("^(?:不|不要|别)(?:删除|移除)(?:源文件|原文件|原素材|素材库|源素材|原片)$")).match(text).hasMatch()||
           QRegularExpression(QStringLiteral("^(?:不|不要|别)(?:联动|波纹删除|磁吸|自动补齐|自动收拢)$")).match(text).hasMatch()){
            out.protections.append({ProtectionKind::NonTarget,{},NoField});continue;
        }
        // Broad role hold applies to the target too; cannot silently
        // reinterpret "字幕保持原样" when deleting a subtitle.
        const auto roleHold=QRegularExpression(QStringLiteral("^(?:现有|已有|原有|原来的)?(")+OwnerLocator::rolePattern()+
            QStringLiteral(")(?:保持不变|保持原样|保持原状|不变|不改|不要改|别动|不动|原样保留)$")).match(text);
        if(roleHold.hasMatch()){
            const auto role=OwnerLocator::role(roleHold.captured(1));
            if(role.isEmpty())return {};
            out.protections.append({ProtectionKind::RoleHold,{},NoField,{role}});continue;
        }
        const auto hold=protection(text);
        if(!hold.valid()||hold.target.ref!=Reference::None)return {};
        out.protections.append(hold);
    }
    if(!wrote)return {};
    out.valid=true;return out;
}
inline Syntax parse(const QString &raw){
    static const QRegularExpression selectedMove(QStringLiteral(
        R"(^(?:请|帮我)?(?:把|将)?(?:当前)?(?:选中|所选)的?视频(?:片段)?(?:移动到|移到|移至)(?:时间线)?([0-9]{1,5})(?:[.．]([0-9]{1,3}))?秒(?:处)?[。！!]?$)"));
    const auto move=selectedMove.match(raw.trimmed());
    if(move.hasMatch()){
        Syntax s;s.valid=true;s.operation=Operation::Move;
        s.reference=s.target.ref=Reference::Selection;s.target.role="video";
        s.ms=move.captured(1).toLongLong()*1000+move.captured(2).leftJustified(3,'0').toInt();
        return s;
    }
    if(const auto removal=removalParse(raw);removal.valid)return removal;
    if(const auto property=propertyParse(raw);property.valid)return property;
    Syntax out;
    const auto owner=OwnerLocator::inspect(raw);
    if(owner.hasLiteral&&(!owner.complete||owner.literals.isEmpty()))return {};
    const auto structural=owner.hasLiteral?OwnerLocator::rewrite(raw,owner):raw;
    const auto text=normalize(structural);
    if(text.isEmpty()||text.size()>1000||text.contains(QRegularExpression(QStringLiteral("[?？\"“”‘’「」『』]"))))return {};
    const auto speech=ClauseCertificate::classify(owner.hasLiteral?OwnerLocator::mask(raw,owner):raw);
    using A=ClauseCertificate::Act;
    if(!speech.complete||std::any_of(speech.spans.cbegin(),speech.spans.cend(),[](const auto&s){
        return s.act==A::QueryNow||s.act==A::Deferred||s.act==A::GlobalHold;}))return {};
    // Connectors separate independently complete finite predicates or
    // protections. Unknown clauses are never silently omitted.
    static const QRegularExpression delim(QStringLiteral("[，,。；;！!：:\\n]+|(?:但是|不过|但|而且|并且|同时|然后|随后|接着)"));
    const auto parts=text.split(delim,Qt::SkipEmptyParts);
    if(parts.isEmpty()||parts.size()>12)return {};
    Clause pending;bool action=false;
    auto reference=[&](const Locator &l){
        if(l.ref==Reference::None)return true;
        if(out.reference!=Reference::None&&out.reference!=l.ref)return false;
        out.reference=l.ref;out.bareReference|=l.bare;return true;
    };
    for(const auto &part:parts){
        const auto context=contextAssertion(part);
        if(context!=ContextAssertion::None){
            if(pending.valid||(out.context!=ContextAssertion::None&&out.context!=context))return {};
            out.context=context;continue;
        }
        const auto protectedScope=protection(part);
        if(protectedScope.valid()){
            if(pending.valid||((protectedScope.kind==ProtectionKind::Specific||protectedScope.kind==ProtectionKind::ExceptTarget)&&
                !reference(protectedScope.target)))return {};
            out.protections.append(protectedScope);continue;
        }
        if(action)return {};
        QString predicate=part;
        const bool identity=pending.valid&&(part.startsWith("即")||part.startsWith("也就是"));
        if(identity)predicate.remove(0,part.startsWith("即")?1:3);
        auto c=compose(predicate);if(!c.valid)c=composeGain(predicate);if(!c.valid&&owner.hasLiteral)c=composeMute(predicate);if(!c.valid)return {};
        if(c.topic){
            if(pending.valid){
                if(!identity||c.edge!=Edge::None||pending.edge!=Edge::None)return {};
                const auto combined=intersect(c.target,pending.target);if(!combined.conjunct())return {};
                pending.target=combined;continue;
            }
            pending=c;continue;
        }
        if(identity&&!c.target.valid())return {};
        if(pending.valid){
            if(c.target.valid()){
                const auto combined=intersect(c.target,pending.target);if(!combined.valid())return {};
                c.target=combined;
            }else c.target=pending.target;
            if(pending.edge!=Edge::None){
                if(c.edge!=Edge::None&&c.edge!=pending.edge)return {};
                if(c.op==Operation::Split){
                    if(pending.edge!=Edge::Head||c.domain!=Domain::Unspecified&&c.domain!=Domain::Clip)return {};
                    c.domain=Domain::Clip;
                }else if(c.op==Operation::Gain)return {}; // a time-limited gain is not whole-target volume
                else c.edge=pending.edge;
            }
            pending={};
        }
        if(c.op==Operation::Cut&&c.edge==Edge::None)return {}; // deletion is not trim-by-distance
        if(!c.target.valid()&&c.continuation)c.target={0,false,false,Reference::History,{},true};
        if(!c.target.valid()||!reference(c.target)||(c.mute&&c.target.exactName.isEmpty()))return {};
        if(c.target.uniqueRole&&c.op!=Operation::Gain)return {};
        out.target=c.target;out.operation=c.op;out.edge=c.edge;out.domain=c.domain;out.ms=c.ms;
        out.gainMode=c.gainMode;out.percentMilli=c.percentMilli;out.gainProperty=c.gainProperty;out.originalNominalGain=c.originalNominalGain;action=true;
    }
    if(!action||pending.valid||(out.context==ContextAssertion::SamePriorProject&&out.target.ref!=Reference::History))return {};
    out.valid=true;return out;
}
// Recognition is only a refusal boundary. It never grants write authority
// when the fully-consuming syntax above failed.
inline bool candidate(const QString &prompt){
    const auto owner=OwnerLocator::inspect(prompt);
    const auto text=normalize(prompt);
    const auto speech=ClauseCertificate::classify(owner.hasLiteral?OwnerLocator::mask(prompt,owner):prompt);
    using A=ClauseCertificate::Act;
    bool query=false,edit=false;
    for(const auto &span:speech.spans){query|=span.act==A::QueryNow;edit|=span.act==A::EditNow;}
    if(speech.complete&&query&&!edit)return false; // genuine inquiry is not an exact write candidate
    if(owner.hasLiteral)return true; // a malformed/missing literal must not become planner authority
    // An explicit generic qualified role must not fall back to a broad
    // planner merely because the finite operation/amount was unsupported.
    static const QRegularExpression roleLocator(QStringLiteral("^(?:(?:请你|请|帮我|麻烦|先|直接|再|继续|只|仅|把|将|对|针对))*")+
        OwnerLocator::reflexiveRolePattern());
    for(const auto &span:speech.spans)
        if((span.act==A::EditNow||span.act==A::Unknown)&&roleLocator.match(normalize(ClauseCertificate::text(prompt,span))).hasMatch())return true;

    static const QRegularExpression loc(QStringLiteral(R"((?:^|[，,。；;：:\n])(?:(?:请你|请|帮我|麻烦|先|直接|再|继续|只|仅|仅在|只对|针对|仅处理|只修改|把|将|从|在|对|保留|剪掉|裁掉|删除|分割|切开))*)")+locatorPattern());
    static const QRegularExpression cont(QStringLiteral(R"((?:^|[，,。；;：:\n])(?:再|继续)(?:短|缩短|剪短|裁短|保留|留|剪掉|裁掉|切开|分割|把音量|将音量|调低|降低|调高|提高|调整音量|音量))"));
    const auto old=ScopeEvidence::inspect(prompt,true);
    const bool anchored=loc.match(text).hasMatch(),implicit=cont.match(text).hasMatch();
    if(!anchored&&!implicit&&!old.scoped)return false;
    if(EditOutcome::any(text,{"删除","删掉","删去","移除","去掉","移出时间线"})&&
       !EditOutcome::any(text,{"秒","毫秒","分钟","帧"}))return true;
    if(EditOutcome::any(text,{"淡入","淡出"})&&EditOutcome::any(text,{"秒","毫秒","设置","添加","改成"}))return true;
    if(old.existingCaption&&EditOutcome::any(text,{"改成","改为","换成","替换","写成"}))return true;
    if(EditOutcome::any(text,{"分割","切开","切成两段","分成两段","一分为二","切分","切一刀"}))return true;
    const bool percent=EditOutcome::any(text,{"%","百分之","个百分点"});
    const bool gain=EditOutcome::any(text,{"音量","原声","原音","增益","声音"})&&
        EditOutcome::any(text,{"调整","调整到","调低","降低","调高","提高","减少","增加","调到","降到","设为","设成","改成","乘以","升到"});
    if(percent&&gain)return true;
    const auto precision=[](const QString &clause){
        return EditOutcome::any(clause,{"秒","分钟","帧"})&&EditOutcome::any(clause,
            {"保留","留下","只留","剪成","裁成","截成","截取","剪掉","裁掉","截掉","删除","移除","去掉","缩短","剪短","裁短","再短"});
    };
    if((implicit||(!old.scoped&&anchored))&&precision(text))return true;
    // Preserve the older independently bounded multi-target duration/mute
    // path. A valid single exact duration still uses parse(); malformed
    // edge/time requirements cannot fall back to a discretionary subrange.
    for(const auto &clause:text.split(QRegularExpression(QStringLiteral("[，,。；;！!\n]+")),Qt::SkipEmptyParts))
        if(precision(clause)&&EditOutcome::any(clause,{"前","后","开头","片头","起头","末尾","结尾","尾部","片尾","最后","从头","从尾"}))return true;
    return false;
}
}
