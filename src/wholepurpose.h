#pragma once

#include "common.h"
#include "legacygrammar.h"
#include "clausecertificate.h"
#include "core/edits.h"
#include "core/bingeometry.h"
#include "core/transitions.h"
#include "creativeauthority.h"
#include <algorithm>
#include <limits>

// Typed dependent constraints of an independently proved ordinary current
// composition. This parser cannot open a source or authorize a native write.
namespace WholePurpose {
struct Part {
    bool recognized=false,valid=false;
    QString kind;
    QJsonObject value;
};
inline Part ok(const QString&kind,QJsonObject value={}){return {true,true,kind,value};}
inline Part bad(const QString&kind){return {true,false,kind,{}};}
inline QString normalized(QString s){
    for(auto&c:s){if(c>=QChar(0xff10)&&c<=QChar(0xff19))c=QChar(ushort(c.unicode()-0xff10+'0'));
        else if(c==QChar(0xff0e))c=u'.';}
    return s.trimmed();
}
inline const QString& numberPattern(){static const QString s=QStringLiteral(R"((?:[0-9]+(?:\.[0-9]+)?|[零〇一二两三四五六七八九十百千]+|半))");return s;}
inline const QString& unitPattern(){static const QString s=QStringLiteral("(?:毫秒|秒钟|秒|分钟)");return s;}
inline qint64 time(const QString&n,const QString&u){return LegacyGrammar::milliseconds(normalized(n),u);}
inline QJsonObject bounds(QString text){
    text=normalized(text);if(text.startsWith("不要超过"))text.replace(0,4,"不超过");
    const auto n=numberPattern(),u=unitPattern();
    static const QRegularExpression range("^("+n+")\\s*("+u+")?\\s*(?:到|至|[-–—~～])\\s*("+n+")\\s*("+u+")$");
    static const QRegularExpression single("^(约|大约|大概|至少|不少于|最多|不超过)?\\s*("+n+")\\s*("+u+")(左右|上下|以内|以上)?$");
    constexpr qint64 maxDuration=12LL*60*60*1000;
    const auto r=range.match(text);
    if(r.hasMatch()){
        const auto left=time(r.captured(1),r.captured(2).isEmpty()?r.captured(4):r.captured(2)),right=time(r.captured(3),r.captured(4));
        if(left<1||right<left||right>maxDuration)return {};
        return {{"minMs",left},{"maxMs",right},{"approximate",false}};
    }
    const auto s=single.match(text);if(!s.hasMatch())return {};
    const auto v=time(s.captured(2),s.captured(3));if(v<1||v>maxDuration)return {};
    const auto prefix=s.captured(1),suffix=s.captured(4);
    const bool approximate=containsAny(prefix,{"约","大约","大概"})||suffix=="左右"||suffix=="上下";
    const bool minimum=prefix=="至少"||prefix=="不少于"||suffix=="以上",maximum=prefix=="最多"||prefix=="不超过"||suffix=="以内";
    if((minimum&&maximum)||(approximate&&(minimum||maximum)))return {};
    qint64 lo=v,hi=v;
    if(approximate){const auto tolerance=std::clamp<qint64>(v/10,500,3000);lo=qMax<qint64>(1,v-tolerance);hi=qMin(maxDuration,v+tolerance);}
    if(minimum)hi=maxDuration;if(maximum)lo=1;
    return {{"minMs",lo},{"maxMs",hi},{"approximate",approximate}};
}
inline Part duration(const QString&raw){
    const auto text=normalized(raw);
    // Distinct time domains: a selected source excerpt versus each output
    // picture row versus the complete result. Never reuse one as another.
    static const QRegularExpression source(QStringLiteral(
        R"(^(?:每|各)(?:个|段|条)?(?:原片|源片|视频素材|素材|源视频|视频)(?:都|各)?(?:只)?(?:选取|截取|剪取|取|留|保留|选)(?<bound>.*)$)"));
    static const QRegularExpression shot(QStringLiteral(
        R"(^(?:(?:每|各)(?:个|段|条)?(?:镜头|片段|画面|视频片段)|每段|各段)(?:的)?(?:时长|长度)?(?:控制在|控制为|保持在|保持为|保持|设为|为|是|在|留|保留|剪成|截成)?(?<bound>.*)$)"));
    static const QRegularExpression total(QStringLiteral(
        R"(^(?:总时长|成片时长|整片时长|全片时长|整片长度|成片长度|全片长度|总长度|片长|总长|时长)(?:控制在|控制为|保持在|保持为|保持|设为|为|是|在)?(?<bound>.*)$)"));
    const auto src=source.match(text);
    if(src.hasMatch()&&containsAny(src.captured("bound"),{"秒","分钟"})){
        auto b=bounds(src.captured("bound"));
        if(!b.isEmpty()){b["domain"]="source";b["coverage"]="each";return ok("duration",b);}
    }
    const auto n=numberPattern(),u=unitPattern();
    static const QRegularExpression excerpt(QStringLiteral(
        R"(^(?:从)?(?:每|各)(?:个|段|条)?(?:原片|源片|视频素材|素材|源视频|视频)(?:中|里)?(?:都|各)?(?:只)?(?:选取|截取|剪取|取|留|保留|挑选|选出|选)(?<criterion>[\p{L}\s]{0,40}?)(?<bound>)")+
        "(?:约|大约|大概)?"+n+"(?:\\s*"+u+")?(?:\\s*(?:到|至|[-–—~～])\\s*"+n+")?\\s*"+u+"(?:左右|上下)?)(?:的)?(?:镜头|片段|画面)?$");
    const auto chosen=excerpt.match(text);
    if(chosen.hasMatch()){
        auto b=bounds(chosen.captured("bound"));if(b.isEmpty())return bad("sourceDuration");
        b["domain"]="source";b["coverage"]="each";
        const auto criterion=chosen.captured("criterion").trimmed();
        if(!criterion.isEmpty()){
            if(containsAny(criterion,{"其他","外部","改","删除","静音","字幕","配音","导出","以后","明天"}))return bad("sourceDuration");
            b["criterion"]=criterion;b["semanticReview"]=true;
        }
        return ok("duration",b);
    }
    if(src.hasMatch()&&containsAny(src.captured("bound"),{"秒","分钟"}))return bad("sourceDuration");
    const auto sh=shot.match(text);
    if(sh.hasMatch()&&(containsAny(sh.captured("bound"),{"秒","分钟"})||
        containsAny(text,{"时长","长度","控制在","设为"}))){
        auto b=bounds(sh.captured("bound"));if(b.isEmpty())return bad("shotDuration");
        b["domain"]="shot";return ok("duration",b);
    }
    const auto t=total.match(text);
    if(t.hasMatch()){
        auto b=bounds(t.captured("bound"));if(b.isEmpty())return bad("totalDuration");
        b["domain"]="total";return ok("duration",b);
    }
    // Existing wholeGuard accepts a bare duration directive only if its
    // unit/range is exact; retain it as a total output objective.
    if(text.startsWith("控制在")||text.startsWith("约")||text.startsWith("大约")||text.startsWith("大概")||
       text.startsWith("至少")||text.startsWith("最多")||text.startsWith("不超过")||text.startsWith("不少于")){
        auto tail=text;if(tail.startsWith("控制在"))tail.remove(0,3);
        if(containsAny(tail,{"秒","分钟"})){auto b=bounds(tail);if(b.isEmpty())return bad("totalDuration");
            b["domain"]="total";return ok("duration",b);}
    }
    return {};
}
inline Part inlineTotal(const QString&rawGoal){
    const auto goal=normalized(rawGoal),n=numberPattern(),u=unitPattern();
    static const QRegularExpression prefix("^(?<bound>(?:约|大约|大概)?"+n+"(?:\\s*"+u+")?(?:\\s*(?:到|至|[-–—~～])\\s*"+n+")?\\s*"+u+"(?:左右|上下)?)\\s*(?:的)?[\\p{L}].*$");
    const auto p=prefix.match(goal);
    if(!p.hasMatch())return {};
    auto b=bounds(p.captured("bound"));if(b.isEmpty())return bad("totalDuration");
    b["domain"]="total";return ok("duration",b);
}
inline Part shotCount(const QString&raw){
    const auto text=normalized(ClauseCertificate::speechHead(raw));
    static const QRegularExpression count(QStringLiteral(
        R"(^(?:(?<each>(?:从)?(?:每|各)(?:个|段|条)?(?:素材|原片|视频素材|源片|视频)(?:中|里)?(?:都|各)?)(?:选取|选择|挑选|选|取|留|保留)|(?:成片|最终|总共|一共|合计|共)?(?:选取|选择|挑选|保留|安排|选|取|留)?)(?<first>[0-9零〇一二两三四五六七八九十百千]+)(?:(?:到|至|[-–—~～])(?<last>[0-9零〇一二两三四五六七八九十百千]+))?(?:个|段|条)(?<criterion>[\p{L}\s、·]{0,35})(?:镜头|片段|画面)$)"));
    auto m=count.match(text);
    if(!m.hasMatch()){
        // An omitted media noun is bounded only by the explicit per-source
        // selector plus the segment classifier (not a bare number/ordinal).
        static const QRegularExpression perSource(QStringLiteral(
            R"(^(?<each>(?:从)?(?:每|各)(?:个|段|条)?(?:素材|原片|视频素材|源片|视频)(?:中|里)?(?:都|各)?)(?:选取|选择|挑选|选|取|留|保留)(?<first>[0-9零〇一二两三四五六七八九十百千]+)(?:(?:到|至|[-–—~～])(?<last>[0-9零〇一二两三四五六七八九十百千]+))?段(?<criterion>)$)"));
        m=perSource.match(text);
    }
    if(!m.hasMatch())return {};
    const auto integer=[](const QString&s){bool ok=false;const int n=s.toInt(&ok);return ok?n:LegacyGrammar::chineseInteger(s);};
    const auto lo=integer(m.captured("first")),hi=m.captured("last").isEmpty()?lo:integer(m.captured("last"));
    if(lo<1||hi<lo||hi>300)return bad("shotCount");
    const bool each=!m.captured("each").isEmpty();const auto criterion=m.captured("criterion").trimmed();
    if(containsAny(criterion,{"删除","修改","静音","其他项目","外部","字幕","配音","旁白","配乐","转场","明天"}))return bad("shotCount");
    return ok("count",{{"domain",each?"perSource":"shot"},{"min",lo},{"max",hi},{"criterion",criterion},{"semanticReview",!criterion.isEmpty()},
        {"selects",containsAny(text,{"选","挑","取","留","保留"})}});
}
inline const QMap<QString,QString>& components(){
    static const QMap<QString,QString> c{{"字幕","forbidNewCaption"},{"配乐","forbidNewMusic"},{"音乐","forbidNewMusic"},
        {"背景音乐","forbidNewMusic"},{"背景音","forbidNewMusic"},{"BGM","forbidNewMusic"},{"旁白","forbidNewVoice"},
        {"配音","forbidNewVoice"},{"转场","forbidNewTransition"},{"音效","forbidNewEffect"},{"效果音","forbidNewEffect"},
        {"提示音","forbidNewEffect"},{"贴纸","forbidNewSticker"}};
    return c;
}
inline Part noAddition(const QString&raw,bool dependentList=false){
    const auto text=ClauseCertificate::speechHead(raw).trimmed();
    static const QRegularExpression prefix(QStringLiteral(
        R"(^(?:不要|不用|无需|不必|禁止|别|不)(?:再)?(?<add>新增|添加|加上|加入|加|生成|制作|设置)?(?<list>.*)$)"));
    const auto m=prefix.match(text);
    if(!m.hasMatch()&&!dependentList)return {};
    auto list=(m.hasMatch()?m.captured("list"):text).trimmed();
    if(!m.hasMatch()&&dependentList)list.remove(QRegularExpression(QStringLiteral("^(?:和|及|以及|与)")));
    static const QRegularExpression separators(QStringLiteral("\\s*(?:、|以及|和|及|与|或)\\s*"));
    const auto terms=list.split(separators,Qt::SkipEmptyParts);QStringList flags;
    bool unknown=false;
    for(auto item:terms){
        item=item.trimmed();if(item.compare("bgm",Qt::CaseInsensitive)==0)item="BGM";
        if(components().contains(item)){const auto f=components().value(item);if(!flags.contains(f))flags<<f;}
        else unknown=true;
    }
    if(unknown&&(!flags.isEmpty()||(!m.captured("add").isEmpty()&&!list.isEmpty())))return bad("componentProtection");
    if(flags.isEmpty())return {};
    return ok("forbid",{{"flags",QJsonArray::fromStringList(flags)}});
}
// Explicit "do not ADD" scope is different from "remove/mute" existing
// material. Only the new ordinary-slot UI grammar calls this helper.
// Each term must be a known component (no partial list consumption).
inline Part noNewComponentList(const QString&raw,bool dependentExplicit=false){
    const auto text=ClauseCertificate::speechHead(raw).trimmed();
    static const QRegularExpression prefix(QStringLiteral(
        R"rx(^(?:不要|不用|无需|不必|禁止|别|不)(?:再)?(?:新增|添加|加上|加入|加|生成|制作|设置)(?<list>.+)$)rx"));
    const auto m=prefix.match(text);
    if(!m.hasMatch()&&!dependentExplicit)return {};
    auto list=(m.hasMatch()?m.captured("list"):text).trimmed();
    if(!m.hasMatch())list.remove(QRegularExpression(QStringLiteral("^(?:以及|和|及|与|或)")));
    static const QRegularExpression splitter(QStringLiteral(R"rx(\s*(?:、|以及|和|及|与|或)\s*)rx"));
    static const QRegularExpression qualifier(QStringLiteral("^(?:任何(?:额外|新的)?|额外(?:的)?|新的|新)"));
    QJsonArray flags;
    for(auto term:list.split(splitter,Qt::KeepEmptyParts)){
        term=term.trimmed();term.remove(qualifier);term=term.trimmed();
        if(term.compare("BGM",Qt::CaseInsensitive)==0)term="BGM";
        QStringList values;
        if(components().contains(term))values={components().value(term)};
        else if(term=="文字"||term=="文本")values={"forbidNewCaption"};
        else if(term=="声音"||term=="音频")values={"forbidNewMusic","forbidNewVoice","forbidNewEffect"};
        else return bad("componentProtection");
        for(auto f:values)if(!flags.contains(f))flags.append(f);
    }
    return flags.isEmpty()?bad("componentProtection"):ok("forbid",{{"flags",flags}});
}
inline Part dependentSelection(const QString&raw){
    const auto text=ClauseCertificate::speechHead(raw).trimmed();
    // Explicit current collection or an adjacent dependent predicate.
    static const QRegularExpression each(QStringLiteral(
        R"(^(?:从)?(?:每|各)(?:个|段|条)?(?:视频素材|原片|素材|源视频|视频)(?:的|里|中)?(?:都|各)?(?:只)?(?:选取|选择|挑选|筛选|挑出|选出|截取|取|留|保留|挑|选)(?<criteria>[\p{L}\p{N}\s、·]{0,65})(?:片段|镜头|画面|部分)$)"));
    static const QRegularExpression dependent(QStringLiteral(
        R"(^(?:(?:先|优先|重点|再|接着)\s*)?(?:选取|选择|挑选|筛选|挑出|选出|取出|提取|挑|选)(?<criteria>[\p{L}\p{N}\s、·]{1,65})(?:片段|镜头|画面|部分)(?:出来|来)?$)"));
    static const QRegularExpression badCriterion(QStringLiteral(
        R"(第[0-9０-９零〇一二两三四五六七八九十百]+(?:个|段|条|行)|选中|所选|刚才|上次|这段|那段|删除|移除|静音|改|不要|未来|明天|以后|其他项目|外部|文件夹|导出|秒|分钟|字幕|旁白|配音|音轨|配乐|转场)"));
    const auto e=each.match(text),d=dependent.match(text);const auto m=e.hasMatch()?e:d;
    if(!m.hasMatch())return {};
    const auto criterion=m.captured("criteria").trimmed();
    if(badCriterion.match(criterion).hasMatch())return {};
    const bool one=QRegularExpression(QStringLiteral(R"((?:一|1)(?:段|个|条))")).match(criterion).hasMatch();
    return ok("selection",{{"criterion",criterion},{"coverage",e.hasMatch()?(one?"oneEach":"each"):"unspecified"},
        {"collection",e.hasMatch()?"current_imported":"inherit"},{"semanticReview",!criterion.isEmpty()}});
}
// Explicit semantic subjects are distinct from asset IDs or per-source
// coverage. A bounded distributive selection alone supplies entries.
inline QString slotLabel(QString text){
    text=normalized(text);
    text.remove(QRegularExpression(QStringLiteral("\\s+")));
    static const QRegularExpression syntax(QStringLiteral(R"(^[\p{L}\p{N}]{1,40}$)"));
    static const QRegularExpression forbidden(QStringLiteral(
        R"(第[0-9零〇一二两三四五六七八九十百]+(?:个|段|条)|选中|所选|刚才|上次|这段|那段|删除|移除|静音|修改|不要|未来|明天|以后|其他项目|外部|文件夹|导出|秒|分钟|字幕|旁白|配音|音轨|配乐|转场|密码|密钥)"));
    if(!syntax.match(text).hasMatch()||forbidden.match(text).hasMatch())return {};
    static const QRegularExpression suffix(QStringLiteral(R"((?:的)?(?:镜头|画面|片段|场景|视频)$)"));
    const auto m=suffix.match(text);
    if(m.hasMatch()&&m.capturedStart()>0)text.truncate(m.capturedStart());
    if(text.isEmpty()||containsAny(text,{"素材","原片","所有","全部","每个","每段","未知","随便"}))return {};
    // Only a literal base color noun and its one-character adjective are
    // equivalent. "红色背景"/"暖红色"/named subjects stay distinct.
    static const QStringList colors{"红","橙","黄","绿","青","蓝","紫","黑","白","灰","粉","棕","褐"};
    if(text.size()==2&&text.endsWith("色")&&colors.contains(text.left(1)))text.chop(1);
    return text;
}
inline Part semanticSlots(const QString&raw){
    const auto text=normalized(ClauseCertificate::speechHead(raw));
    static const QRegularExpression lead(QStringLiteral(
        R"(^(?:分别|各自)?(?<verb>选取|选择|挑选|筛选|挑出|选出|截取|找出|保留|挑|选|取|截|留)\s*)"));
    const auto head=lead.match(text);auto body=head.hasMatch()?text.mid(head.capturedEnd()):text;
    static const QRegularExpression dist(QStringLiteral(
        R"(^(?<labels>[\p{L}\p{N}\s、]{2,100}?)(?:各自|各|分别)(?<verb>选取|截取|保留|选|取|剪辑|剪|截|留|占)?(?:的)?(?:时长|长度)?(?:控制在|控制为|为|是|在)?(?<bound>.+?)(?:的)?(?:镜头|片段|画面)?$)"));
    const auto m=dist.match(body);if(!m.hasMatch())return {};
    static const QRegularExpression separator(QStringLiteral("\\s*(?:、|以及|和|与|及|还有)\\s*"));
    const auto list=m.captured("labels").split(separator,Qt::KeepEmptyParts);
    if(list.size()<2)return {};
    if(!head.hasMatch()&&m.captured("verb").isEmpty())return {};
    if(!containsAny(m.captured("bound"),{"秒","分钟"}))return {};
    if(list.size()>8)return bad("semanticSlots");
    auto b=bounds(m.captured("bound"));if(b.isEmpty())return bad("semanticSlots");
    const auto verb=m.captured("verb").isEmpty()?head.captured("verb"):m.captured("verb");
    const auto domain=containsAny(verb,{"截取","截","取","选"})&&!m.captured(0).contains("时长")&&!m.captured(0).contains("长度")?"source":"shot";
    QJsonArray entries;QSet<QString> labels;
    for(auto rawLabel:list){
        const auto label=slotLabel(rawLabel);
        if(label.isEmpty()||labels.contains(label))return bad("semanticSlots");
        labels.insert(label);entries.append(QJsonObject{{"id",QString("slot-%1").arg(entries.size()+1)},
            {"label",label},{"duration",b},{"domain",domain}});
    }
    return ok("semanticSlots",{{"slots",entries},{"semanticReview",true}});
}
// Explicit ordered semantic lists for the separate native scope UI.
// Same noun + duration parser and AST slots, plus a typed adjacency graph.
// Full-clause anchored; no guessing order from an unordered list.
inline Part orderedSemanticSlots(const QString&raw){
    const auto text=normalized(ClauseCertificate::speechHead(raw));
    static const QRegularExpression sequential(QStringLiteral(
        R"rx(^(?:依次|按顺序|按照顺序|按次序|按照次序)(?<body>(?:选取|选择|挑选|筛选|挑出|选出|截取|保留|挑|选|取|截|留).+)$)rx"));
    static const QRegularExpression sequenceNoun(QStringLiteral(
        R"rx(^(?:按照|按|依照)(?<labels>[\p{L}\p{N}\s、]{2,100}?)(?:的)?(?:顺序|次序)(?<tail>(?:各自|各|分别)(?:选取|截取|保留|选|取|剪辑|剪|截|留).+)$)rx"));
    auto m=sequential.match(text);QString body;
    if(m.hasMatch())body=m.captured("body");
    else{
        m=sequenceNoun.match(text);if(m.hasMatch())body=m.captured("labels")+m.captured("tail");
    }
    if(body.isEmpty())return {};
    auto part=semanticSlots(body);
    if(!part.recognized||!part.valid)return bad("semanticSlots");
    part.value["ordered"]=true;
    return part;
}
inline QString knownSlot(const QJsonArray&entries,const QString&text){
    const auto label=slotLabel(text);QString id;
    if(label.isEmpty())return {};
    for(auto v:entries){const auto s=v.toObject();if(s.value("label")==label){
        if(!id.isEmpty())return {};id=s.value("id").toString();
    }}
    return id;
}
inline Part slotOrder(const QString&raw,const QJsonArray&entries){
    if(entries.isEmpty())return {};
    auto text=normalized(raw);
    static const QRegularExpression courtesy(QStringLiteral(R"(^(?:(?:请(?:你|您)?|帮我|替我|给我|让)\s*)+)"));
    text.remove(courtesy);
    const QString label=QStringLiteral(R"([\p{L}\p{N}\s]{1,45}?)");
    const QString verb=QStringLiteral(R"((?:放|放上|用|排|安排|展示|呈现|选择|选)?\s*)");
    static const QList<QRegularExpression> both{
        QRegularExpression("^先"+verb+"(?<a>"+label+")\\s*(?:、|和)?\\s*(?:然后|接着|随后|再|最后|后)"+verb+"(?<b>"+label+")$"),
        QRegularExpression("^(?<a>"+label+")(?:先|在前|在前面|前)\\s*(?:、|和)?\\s*(?<b>"+label+")(?:后|在后|在后面)$"),
        QRegularExpression("^(?<a>"+label+")(?:放在|排在|在)(?<b>"+label+")(?:之前|前面|的前面|前)$")
    };
    const auto slot=[&](const QString&s){return knownSlot(entries,s);};
    const auto edge=[&](const QString&a,const QString&b){const auto first=slot(a),last=slot(b);
        return !first.isEmpty()&&!last.isEmpty()&&first!=last?ok("slotEdge",{{"before",first},{"after",last}}):bad("slotOrder");};
    for(const auto&re:both){const auto m=re.match(text);if(m.hasMatch())return edge(m.captured("a"),m.captured("b"));}
    static const QRegularExpression reverse("^(?<b>"+label+")(?:放在|排在|在)(?<a>"+label+")(?:之后|后面|的后面|后)$");
    auto m=reverse.match(text);if(m.hasMatch())return edge(m.captured("a"),m.captured("b"));
    static const QRegularExpression first("^(?:先"+verb+"(?<front>"+label+")|(?<front2>"+label+")(?:在前|在前面|先|前))$");
    static const QRegularExpression last("^(?:(?:然后|接着|随后|再|最后|后)"+verb+"(?<back>"+label+")|(?<back2>"+label+")(?:在后|在后面|后))$");
    m=first.match(text);if(m.hasMatch()){
        const auto id=slot(m.captured("front").isEmpty()?m.captured("front2"):m.captured("front"));
        return id.isEmpty()?bad("slotOrder"):ok("slotFirst",{{"id",id}});
    }
    m=last.match(text);if(m.hasMatch()){
        const auto id=slot(m.captured("back").isEmpty()?m.captured("back2"):m.captured("back"));
        return id.isEmpty()?bad("slotOrder"):ok("slotLast",{{"id",id}});
    }
    return {};
}
// Kahn topological proof: empty order with valid=true denotes multiple
// possible orders, never a chosen model order as host identity assertion.
inline QJsonArray uniqueSlotOrder(const QJsonArray&entries,const QJsonArray&edges,bool*valid){
    QSet<QString> ids;QMap<QString,QSet<QString>> successors;QMap<QString,int> degree;
    *valid=false;
    for(auto v:entries){const auto id=v.toObject().value("id").toString();if(id.isEmpty()||ids.contains(id))return {};ids.insert(id);degree[id]=0;}
    for(auto v:edges){const auto e=v.toObject();const auto a=e.value("before").toString(),b=e.value("after").toString();
        if(!ids.contains(a)||!ids.contains(b)||a==b||successors.value(a).contains(b))return {};
        successors[a].insert(b);++degree[b];
    }
    bool unique=true;QJsonArray order;
    while(!degree.isEmpty()){
        QStringList zero;for(auto it=degree.constBegin();it!=degree.constEnd();++it)if(!it.value())zero.append(it.key());
        if(zero.isEmpty())return {};if(zero.size()!=1)unique=false;
        const auto id=zero.first();order.append(id);degree.remove(id);
        for(const auto&next:successors.value(id))--degree[next];
    }
    *valid=true;return unique?order:QJsonArray{};
}
inline Part order(const QString&raw){
    auto text=normalized(raw);
    // Preserve actual sequence heads: shared speechHead intentionally
    // strips "先/再/然后" for speech-act classification.
    static const QRegularExpression courtesy(QStringLiteral(R"(^(?:(?:请(?:你|您)?|麻烦(?:你|您)?|帮我|替我|给我)\s*)+)"));
    text.remove(courtesy);
    static const QRegularExpression collection(QStringLiteral(
        R"(^(?:按|按照|保持)(?:当前|现有|这些|本项目的|本工程的|原有|原来)?(?<scope>素材导入|导入素材|素材库|素材|原片|视频素材|源片|时间线|时间线镜头)(?:的)?(?:原始|现有|先后|导入|原有)?顺序(?:编排|排列|播放|剪辑|拼接|组合)?$)"));
    const auto c=collection.match(text);
    if(c.hasMatch()){
        const auto s=c.captured("scope");
        return ok("order",{{"policy",s.contains("时间线")?"timeline":containsAny(s,{"导入","素材库"})?"imported":"collection"}});
    }
    static const QRegularExpression sequence(QStringLiteral(
        R"(^(?<phase>首先|先|随后|然后|再|接着|最后)(?:优先)?(?:用|使用|放|展示|保留|选取|选|安排|呈现)(?<target>[\p{L}\p{N}\s、·]{1,60})$)"));
    const auto m=sequence.match(text);if(!m.hasMatch())return {};
    const auto phase=m.captured("phase"),target=m.captured("target").trimmed();
    const int rank=phase=="首先"||phase=="先"?0:phase=="最后"?2:1;
    static const QRegularExpression ordinal(QStringLiteral(
        R"(^第([0-9零〇一二两三四五六七八九十百千]+)(?:个|段|条)(?:素材|原片|视频素材|源片)$)"));
    const auto i=ordinal.match(target);
    if(i.hasMatch()){
        bool numeric=false;int n=i.captured(1).toInt(&numeric);if(!numeric)n=LegacyGrammar::chineseInteger(i.captured(1));
        return n>0?ok("sequence",{{"phase",rank},{"type","sourceOrdinal"},{"ordinal",n}}):bad("sourceOrder");
    }
    // A semantic sequence is an actual review objective, never exact
    // evidence that a model-named scene exists. Finite row/properties and
    // additional commands cannot be dropped into this dependent structure.
    static const QRegularExpression finite(QStringLiteral(
        R"(第[0-9零〇一二两三四五六七八九十百]+|选中|所选|当前片段|刚才|上次|这段|那段|删除|修改|静音|音量|改|字幕|旁白|配音|配乐|转场|音轨|导出|秒|分钟|不要|未来|明天|以后|其他项目|外部|文件夹)"));
    if(finite.match(target).hasMatch())return {};
    return ok("sequence",{{"phase",rank},{"type","semantic"},{"criterion",target},{"semanticReview",true}});
}
inline Part appearance(const QString&raw){
    const auto text=ClauseCertificate::speechHead(raw);
    static const QRegularExpression match(QStringLiteral(
        R"(^(?:把)?(?:整体|成片|全片|所有镜头|相邻镜头|画面)?(?:的)?(?:统一色调|色调统一|统一画面色调|匹配画面色调|画面色调统一)$)"));
    return match.match(text).hasMatch()?ok("appearanceMatch"):Part{};
}
inline Part completion(const QString&raw){
    const auto text=ClauseCertificate::speechHead(raw).trimmed();
    static const QRegularExpression match(QStringLiteral(
        R"(^(?:(?:剪完|剪好|完成|做完|做好|制作完成|剪辑完成)(?:后|之后)?(?:就|直接|只|仅)?|最后(?:就|直接|只|仅)?)(?<result>保存(?:当前)?草稿|保留(?:当前)?草稿|存为草稿|保存成草稿|告诉我|通知我|就行|即可|完成即可|导出成片|导出视频|导出作品)$)"));
    if(!match.match(text).hasMatch()){
        static const QRegularExpression bare(QStringLiteral(R"(^(?:直接)?(?:剪完|剪好|做好|做完|完成|完成剪辑|剪辑完成|完成成片|保存草稿)$)"));
        return bare.match(text).hasMatch()?ok("completion",{{"mode","draft"},{"bare",true}}):Part{};
    }
    const auto result=match.match(text).captured("result");
    return ok("completion",{{"mode",containsAny(result,{"草稿"})?"draft":result.startsWith("导出")?"export":"ack"}});
}
struct Accumulator {
    QJsonArray nodes,sequence; QJsonObject values;
    bool valid=true;QString pendingSlot;
    void add(const Part&p,qsizetype start,qsizetype length){
        if(!p.recognized||!p.valid||(!pendingSlot.isEmpty()&&p.kind!="slotLast")){valid=false;return;}
        nodes.append(QJsonObject{{"kind",p.kind},{"start",qint64(start)},{"length",qint64(length)},{"value",p.value}});
        if(p.kind=="semanticSlots"){
            if(values.contains("semanticSlots")){valid=false;return;}
            values["semanticSlots"]=p.value.value("slots");values["semanticReview"]=true;
            if(p.value.value("ordered")==true){
                const auto slotRows=p.value.value("slots").toArray();auto edges=values.value("slotBefore").toArray();
                for(qsizetype i=1;i<slotRows.size();++i)edges.append(QJsonObject{{"before",slotRows.at(i-1).toObject().value("id")},
                    {"after",slotRows.at(i).toObject().value("id")}});
                values["slotBefore"]=edges;
            }
        }else if(p.kind=="slotFirst"){
            pendingSlot=p.value.value("id").toString();if(pendingSlot.isEmpty())valid=false;
        }else if(p.kind=="slotLast"||p.kind=="slotEdge"){
            auto edges=values.value("slotBefore").toArray();
            if(p.kind=="slotLast"){
                if(pendingSlot.isEmpty()||pendingSlot==p.value.value("id")){valid=false;return;}
                edges.append(QJsonObject{{"before",pendingSlot},{"after",p.value.value("id")}});pendingSlot.clear();
            }else edges.append(p.value);
            values["slotBefore"]=edges;
        }else if(p.kind=="rootCriterion"){
            values["observableProperty"]=p.value.value("criterion");values["semanticReview"]=true;
        }else if(p.kind=="duration"){
            const auto key=p.value.value("domain").toString()+"Duration";
            const auto previous=values.value(key).toObject();
            auto b=p.value;b.remove("domain");b.remove("coverage");b.remove("criterion");b.remove("semanticReview");
            if(!previous.isEmpty()){
                b["minMs"]=qMax(previous.value("minMs").toInteger(),b.value("minMs").toInteger());
                b["maxMs"]=qMin(previous.value("maxMs").toInteger(),b.value("maxMs").toInteger());
                b["approximate"]=previous.value("approximate").toBool()||b.value("approximate").toBool();
                if(b.value("minMs").toInteger()>b.value("maxMs").toInteger()){valid=false;return;}
            }
            values[key]=b;
            if(p.value.value("coverage")=="each"&&!values.contains("coverage"))values["coverage"]="each";
            if(p.value.value("semanticReview").toBool())values["semanticReview"]=true;
        }else if(p.kind=="count"){
            const auto key=p.value.value("domain").toString()+"Count";
            const auto previous=values.value(key).toObject();auto b=p.value;b.remove("domain");b.remove("criterion");b.remove("semanticReview");b.remove("selects");
            if(!previous.isEmpty()){
                b["min"]=qMax(previous.value("min").toInt(),b.value("min").toInt());
                b["max"]=qMin(previous.value("max").toInt(),b.value("max").toInt());
                if(b.value("min").toInt()>b.value("max").toInt()){valid=false;return;}
            }
            values[key]=b;
            if(p.value.value("domain")=="perSource"&&!values.contains("coverage"))values["coverage"]="each";
            if(p.value.value("semanticReview").toBool())values["semanticReview"]=true;
        }else if(p.kind=="selection"){
            const auto coverage=p.value.value("coverage").toString();
            if(coverage!="unspecified"){
                const auto before=values.value("coverage").toString();
                if(!before.isEmpty()&&before!=coverage&&before!="each"&&coverage!="each"){valid=false;return;}
                values["coverage"]=before=="oneEach"||coverage=="oneEach"?"oneEach":"each";
            }
            if(p.value.value("semanticReview").toBool())values["semanticReview"]=true;
        }else if(p.kind=="order"){
            if(values.contains("orderPolicy")&&values.value("orderPolicy")!=p.value.value("policy")){valid=false;return;}
            values["orderPolicy"]=p.value.value("policy");
        }else if(p.kind=="sequence"){
            if(!sequence.isEmpty()){
                const auto previous=sequence.last().toObject();
                if(previous.value("type")!=p.value.value("type")||previous.value("phase").toInt()>p.value.value("phase").toInt()||
                   previous.value("phase")==2||p.value.value("phase")==0){valid=false;return;}
            }else if(p.value.value("phase")!=0){valid=false;return;}
            sequence.append(p.value);
            if(p.value.value("semanticReview").toBool())values["semanticReview"]=true;
        }else if(p.kind=="selectedStyle"||p.kind=="requiredTransition"){
            if(values.contains(p.kind)){valid=false;return;}
            values[p.kind]=true;
        }else if(p.kind=="forbid"){
            auto flags=values.value("noAdditions").toArray();for(auto v:p.value.value("flags").toArray())if(!flags.contains(v))flags.append(v);
            values["noAdditions"]=flags;
        }else if(p.kind=="appearanceMatch"){
            values["appearanceMatch"]=true;
        }else if(p.kind=="completion"){
            if(p.value.value("mode")=="draft")values["noExport"]=true;
            else if(p.value.value("mode")=="export")values["explicitExport"]=true;
        }else if(p.kind=="noExport")values["noExport"]=true;
    }
    bool finish(){
        if(!pendingSlot.isEmpty())return valid=false;
        if(values.value("semanticSlots").isArray()){
            const auto entries=values.value("semanticSlots").toArray();bool graphValid=false;
            const auto order=uniqueSlotOrder(entries,values.value("slotBefore").toArray(),&graphValid);
            if(!graphValid||entries.size()<2||!sequence.isEmpty())return valid=false;
            if(!order.isEmpty())values["slotOrder"]=order;
            const auto old=values.value("shotCount").toObject();
            if(!old.isEmpty()&&(entries.size()<old.value("min").toInt()||entries.size()>old.value("max").toInt()))return valid=false;
            values["shotCount"]=QJsonObject{{"min",entries.size()},{"max",entries.size()}};
            const auto duration=entries.first().toObject().value("duration").toObject();
            const auto key=entries.first().toObject().value("domain").toString()+"Duration";
            const auto prior=values.value(key).toObject();
            const auto lo=prior.isEmpty()?duration.value("minMs").toInteger():qMax(prior.value("minMs").toInteger(),duration.value("minMs").toInteger());
            const auto hi=prior.isEmpty()?duration.value("maxMs").toInteger():qMin(prior.value("maxMs").toInteger(),duration.value("maxMs").toInteger());
            if(lo>hi)return valid=false;
            values[key]=QJsonObject{{"minMs",lo},{"maxMs",hi},{"approximate",duration.value("approximate").toBool()||prior.value("approximate").toBool()}};
        }
        if(!sequence.isEmpty()){
            if(sequence.size()<2)return valid=false;
            if(sequence.first().toObject().value("type")=="sourceOrdinal"){
                QSet<int> seen;QJsonArray ordinals;
                for(auto v:sequence){const auto n=v.toObject().value("ordinal").toInt();
                    if(n<=0||seen.contains(n))return valid=false;seen.insert(n);ordinals.append(n);}
                values["sourceOrdinals"]=ordinals;
            }else values["semanticOrder"]=sequence;
            if(values.contains("orderPolicy")&&values.contains("semanticOrder"))return valid=false;
        }
        if(values.value("requiredTransition")==true&&values.value("noAdditions").toArray().contains("forbidNewTransition"))return valid=false;
        if(values.value("explicitExport").toBool()&&values.value("noExport").toBool())return valid=false;
        if(!values.value("explicitExport").toBool())values["noExport"]=true;
        if(values.value("coverage")=="oneEach"&&values.value("perSourceCount").isObject()){
            const auto b=values.value("perSourceCount").toObject();
            if(b.value("min").toInt()>1||b.value("max").toInt()<1)return valid=false;
        }
        return valid;
    }
};
inline bool covers(const QJsonArray&allowed,qint64 start,qint64 end){
    if(start<0||end<=start)return false;
    for(auto v:allowed){const auto r=v.toObject();if(r.value("startMs").toInteger(-1)<=start&&end<=r.value("endMs").toInteger(-1))return true;}
    return false;
}
inline bool within(const QJsonObject&b,qint64 ms){
    return b.isEmpty()||(b.value("minMs").toInteger(-1)<=ms&&ms<=b.value("maxMs").toInteger(-1));
}
inline QJsonArray orderedSources(const QJsonObject&doc,const QJsonObject&sources,bool timeline){
    QJsonArray out;QSet<QString> seen;
    if(!timeline){
        for(auto v:doc.value("assets").toArray()){
            const auto aid=v.toObject().value("id").toString();
            if(sources.contains(aid)&&!seen.contains(aid)){seen.insert(aid);out.append(aid);}
        }
        return out;
    }
    QList<QJsonObject> rows;
    for(auto v:doc.value("clips").toArray()){
        const auto c=v.toObject();if(c.value("track")=="video"&&c.value("videoLane").toString().isEmpty()&&!c.value("disabled").toBool()&&c.value("opacity").toDouble(1)>0&&
            sources.contains(c.value("assetId").toString()))rows.append(c);
    }
    std::stable_sort(rows.begin(),rows.end(),[](const auto&a,const auto&b){return a.value("startMs").toInteger()<b.value("startMs").toInteger();});
    for(const auto&c:rows){const auto id=c.value("assetId").toString();if(seen.contains(id))return {};seen.insert(id);out.append(id);}
    return out;
}
inline QJsonObject bind(const QJsonObject&values,const QJsonObject&doc,const QJsonObject&sources,bool timelineCollection){
    auto out=values;
    const auto collection=orderedSources(doc,sources,timelineCollection);
    if(values.contains("coverage")){
        if(collection.size()!=sources.size())return {};
        out["requiredSources"]=collection;
    }
    if(values.value("orderPolicy").isString()){
        const auto p=values.value("orderPolicy").toString();
        const auto order=orderedSources(doc,sources,p=="timeline"||(p=="collection"&&timelineCollection));
        if(order.size()!=sources.size())return {};
        out["sourceOrder"]=order;
    }
    if(values.value("sourceOrdinals").isArray()){
        if(collection.size()!=sources.size())return {};
        QJsonArray ids;
        for(auto v:values.value("sourceOrdinals").toArray()){
            const auto n=v.toInt();if(n<=0||n>collection.size())return {};ids.append(collection.at(n-1));
        }
        if(out.value("sourceOrder").isArray()){
            const auto rank=out.value("sourceOrder").toArray();int prev=-1;
            for(auto v:ids){int next=-1;for(qsizetype k=0;k<rank.size();++k)if(rank.at(k)==v){next=int(k);break;}
                if(next<=prev)return {};prev=next;}
        }
        out["relativeSources"]=ids;
    }
    const auto shots=out.value("shotCount").toObject(),length=out.value("shotDuration").toObject(),total=out.value("totalDuration").toObject();
    const auto each=out.value("perSourceCount").toObject();
    if(out.value("requiredSources").isArray()&&!shots.isEmpty()){
        const auto least=out.value("requiredSources").toArray().size()*qMax(1,each.value("min").toInt());
        if(least>shots.value("max").toInt())return {};
    }
    if(!shots.isEmpty()&&!length.isEmpty()&&!total.isEmpty()){
        const auto low=shots.value("min").toInteger()*length.value("minMs").toInteger(),
                   high=shots.value("max").toInteger()*length.value("maxMs").toInteger();
        if(low>total.value("maxMs").toInteger()||high<total.value("minMs").toInteger())return {};
    }
    out["version"]=1;return out;
}
inline QJsonObject flags(const QJsonObject&spec){
    QJsonObject out;
    for(auto v:spec.value("noAdditions").toArray())out[v.toString()]=true;
    return out;
}
// The structural graph may establish an exact slot-to-position binding.
// The subject still requires independent actual evidence review.
inline QList<QJsonObject> actualPrimaryRows(const QJsonObject&doc){
    QList<QJsonObject> rows;
    for(auto v:doc.value("clips").toArray()){
        const auto c=v.toObject();
        if(c.value("track")=="video"&&c.value("videoLane").toString().isEmpty()&&
           !c.value("disabled").toBool()&&c.value("opacity").toDouble(1)>0)rows.append(c);
    }
    std::stable_sort(rows.begin(),rows.end(),[](const auto&a,const auto&b){
        return a.value("startMs").toInteger()<b.value("startMs").toInteger();});
    return rows;
}
inline QJsonArray hostSlotAssignments(const QJsonObject&spec,const QJsonObject&doc){
    const auto order=spec.value("slotOrder").toArray();const auto rows=actualPrimaryRows(doc);
    if(order.isEmpty()||order.size()!=rows.size())return {};
    QJsonArray assignments;
    for(qsizetype k=0;k<rows.size();++k)assignments.append(QJsonObject{{"slotId",order.at(k)},{"clipId",rows.at(k).value("id")}});
    return assignments;
}
// Only an explicit whole-frame dominant-color objective has the same
// semantics as the existing local measured tone. Never classify arbitrary
// labels by substring, or infer visual subjects from missing observations.
inline bool measuredToneSlots(const QJsonObject&spec){
    const auto property=normalized(spec.value("observableProperty").toString());
    if(!QStringList{"主色","画面主色","整体主色","整体色调","画面整体颜色","画面的主色","画面整体色调"}.contains(property))return false;
    static const QStringList measured{"红","黄","绿","蓝","灰"};
    const auto entries=spec.value("semanticSlots").toArray();
    if(entries.isEmpty())return false;
    for(auto v:entries)if(!measured.contains(v.toObject().value("label").toString()))return false;
    return true;
}
inline QSet<QString> nativeSlotTones(const QJsonObject&spec,const QJsonObject&row){
    const auto in=row.value("inMs").toInteger(-1),length=row.value("sourceDurationMs").toInteger(row.value("durationMs").toInteger(-1));
    QSet<QString> tones;
    if(in<0||length<=0)return tones;
    for(auto v:spec.value("nativeSlotToneFacts").toObject().value(row.value("assetId").toString()).toArray()){
        const auto f=v.toObject();const auto at=f.value("sampleMs").toInteger(-1);
        if(at>=in&&at-in<length&&!f.value("color").toString().isEmpty())tones.insert(f.value("color").toString());
    }
    return tones;
}
inline bool verifySlotAssignments(const QJsonObject&spec,const QJsonObject&doc,const QJsonArray&assignments){
    const auto entries=spec.value("semanticSlots").toArray();const auto rows=actualPrimaryRows(doc);
    if(entries.isEmpty())return assignments.isEmpty();
    if(entries.size()!=rows.size()||entries.size()!=assignments.size())return false;
    QMap<QString,int> positions;QHash<QString,QJsonObject> byId;
    for(qsizetype k=0;k<rows.size();++k){const auto id=rows.at(k).value("id").toString();
        if(id.isEmpty()||byId.contains(id))return false;byId[id]=rows.at(k);positions[id]=int(k);}
    QHash<QString,QJsonObject> expected;
    for(auto v:entries){const auto s=v.toObject();const auto id=s.value("id").toString();if(id.isEmpty()||expected.contains(id))return false;expected[id]=s;}
    QMap<QString,int> slotPositions;QSet<QString> used;
    for(auto v:assignments){
        const auto a=v.toObject();const auto sid=a.value("slotId").toString(),cid=a.value("clipId").toString();
        if(a.size()!=2||!expected.contains(sid)||!byId.contains(cid)||used.contains(cid)||slotPositions.contains(sid))return false;
        const auto s=expected.value(sid),c=byId.value(cid);
        const auto duration=c.value("durationMs").toInteger(-1);
        const auto span=c.value("sourceDurationMs").toInteger(duration);
        if(!within(s.value("duration").toObject(),s.value("domain")=="source"?span:duration))return false;
        if(spec.value("requireNativeSlotTones").toBool()&&measuredToneSlots(spec)){
            const auto tones=nativeSlotTones(spec,c);
            if(tones.size()!=1||!tones.contains(s.value("label").toString()))return false;
        }
        used.insert(cid);slotPositions[sid]=positions.value(cid);
    }
    for(auto v:spec.value("slotBefore").toArray()){
        const auto edge=v.toObject();const auto a=edge.value("before").toString(),b=edge.value("after").toString();
        if(!slotPositions.contains(a)||!slotPositions.contains(b)||slotPositions.value(a)>=slotPositions.value(b))return false;
    }
    const auto order=spec.value("slotOrder").toArray();
    for(qsizetype k=0;k<order.size();++k)if(slotPositions.value(order.at(k).toString(),-1)!=k)return false;
    return used.size()==rows.size();
}
// A current visual style never implicitly authorizes changing another
// timeline lane, imported asset, or a hidden/disabled picture row.
inline QJsonArray selectedStylePeers(const QJsonObject&doc){
    QJsonArray rows;for(auto v:doc.value("clips").toArray()){
        const auto c=v.toObject();
        if(c.value("track")!="video"||!c.value("videoLane").toString().isEmpty()||
           c.value("disabled").toBool()||c.value("opacity").toDouble(1)<=0)rows.append(v);
    }return rows;
}
inline bool selectedStylePeersMatch(const QJsonObject&before,const QJsonObject&after){
    return selectedStylePeers(before)==selectedStylePeers(after)&&before.value("assets")==after.value("assets");
}
inline bool selectedStyleCommand(const QJsonObject&spec,const QJsonObject&command){
    if(spec.value("emptyCreativeV2")==true){
        if(command.value("type")!="assembleVideo")return false;
        for(auto it=command.constBegin();it!=command.constEnd();++it)
            if(!QStringList{"type","segments","stepId"}.contains(it.key()))return false;
        const auto segments=command.value("segments").toArray();const auto observed=spec.value("observedRanges").toObject();
        if(segments.isEmpty()||segments.size()>120)return false;
        for(auto v:segments){
            const auto shot=v.toObject();if(shot.size()!=3||!shot.value("assetId").isString()||
                !shot.value("inMs").isDouble()||!shot.value("durationMs").isDouble())return false;
            const auto a=shot.value("inMs").toInteger(-1),n=shot.value("durationMs").toInteger(-1);
            if(a<0||n<1||n>std::numeric_limits<qint64>::max()-a||
               shot.value("inMs").toDouble()!=double(a)||shot.value("durationMs").toDouble()!=double(n)||
               !covers(observed.value(shot.value("assetId").toString()).toArray(),a,a+n))return false;
        }
        return true;
    }
    if(spec.value("selectedStyle")!=true)return false;
    const auto type=command.value("type").toString();
    if(spec.value("emptyBinStarter")==true){
        const auto segments=command.value("segments").toArray();
        if(type!="assembleVideo"||segments.isEmpty()||segments.size()>150)return false;
        for(const auto &segment:segments){
            const auto shot=segment.toObject();
            if(shot.value("assetId")!=spec.value("emptyBinAssetId")||shot.value("inMs").toInteger(-1)<0||
               shot.value("durationMs").toInteger(-1)<=0)return false;
            for(auto it=shot.constBegin();it!=shot.constEnd();++it)
                if(!QStringList{"assetId","inMs","durationMs"}.contains(it.key()))return false;
        }
        return true;
    }
    static const QSet<QString> visual{"assembleVideo","closeVideoGaps","trim","trimLeft","trimRight",
        "split","move","remove","removeClips","setTransform","setLook","setFade","setAdjustments","framePicture"};
    return visual.contains(type)||(type=="setTransition"&&spec.value("requiredTransition")==true&&
        command.value("transitionId").isString()&&command.value("transitionId")!="none");
}
// Check source intervals and held peers on every actual native operation.
// Intermediate steps may not yet cover total duration or add the final
// transition; those independent requirements remain final/preflight gates.
inline bool selectedStyleStepResult(const QJsonObject&spec,const QJsonObject&before,const QJsonObject&after){
    if(!selectedStylePeersMatch(before,after))return false;
    if(spec.value("emptyCreativeV2")==true){
        if(!before.value("clips").toArray().isEmpty()||after.value("clips").toArray().isEmpty())return false;
        // Native assembly may update only the primary clip collection; it
        // must retain canvas format and all user-owned document fields.
        auto expected=before;expected["clips"]=after.value("clips");
        Edit::updateFrameRate(expected); // existing native automatic FPS only
        if(spec.contains("binGeometry")){
            const auto g=spec.value("binGeometry").toObject();
            QJsonObject resize{{"width",g.value("width")},{"height",g.value("height")}};
            if(g.contains("fps"))resize["fps"]=g.value("fps");
            try{Edit::apply(expected,"resize",resize);}catch(...){return false;}
        }
        if(ScopeEvidence::semanticHash(expected)!=ScopeEvidence::semanticHash(after))return false;
        qint64 at=0;
        for(const auto &row:after.value("clips").toArray()){
            const auto c=row.toObject();const auto n=c.value("durationMs").toInteger(-1);
            if(c.value("track")!="video"||!c.value("videoLane").toString().isEmpty()||
                c.value("disabled").toBool()||c.value("opacity").toDouble(1)<=0||c.value("audioDetached").toBool()||
                c.value("volume").toDouble(1)!=1||c.value("speed").toDouble(1)!=1||c.contains("transition")||
                c.value("startMs").toInteger(-1)!=at||n<1||n>std::numeric_limits<qint64>::max()-at)return false;
            at+=n;
        }
    }

    const auto observed=spec.value("observedRanges").toObject();
    QSet<QString> seen;
    for(const auto&row:actualPrimaryRows(after)){
        const auto id=row.value("id").toString(),aid=row.value("assetId").toString();
        const auto a=row.value("inMs").toInteger(-1),duration=row.value("durationMs").toInteger(-1);
        const auto speed=row.value("speed").toDouble(1);
        if(id.isEmpty()||seen.contains(id)||a<0||duration<=0||!std::isfinite(speed)||speed<=0)return false;
        seen.insert(id);const auto raw=static_cast<long double>(duration)*speed;
        if(raw<1||raw>=static_cast<long double>(std::numeric_limits<qint64>::max()/2))return false;
        const auto n=row.value("sourceDurationMs").toInteger(qint64(std::llround(raw)));
        if(n<=0||n>std::numeric_limits<qint64>::max()-a||!covers(observed.value(aid).toArray(),a,a+n))return false;
    }
    return true;
}
inline bool emptyCreativeResult(const QJsonObject&spec,const QJsonObject&before,const QJsonObject&after,const QJsonObject&command){
    if(spec.value("emptyCreativeV2")!=true||!selectedStyleCommand(spec,command)||
       !selectedStyleStepResult(spec,before,after))return false;
    const auto shots=command.value("segments").toArray(),rows=after.value("clips").toArray();
    if(shots.size()!=rows.size())return false;
    if(spec.contains("binGeometry")&&!Edit::proveBinGeometry(before,shots,spec.value("binGeometry").toObject(),after))return false;
    for(qsizetype i=0;i<rows.size();++i){
        const auto a=shots.at(i).toObject(),b=rows.at(i).toObject();
        if(a.value("assetId")!=b.value("assetId")||a.value("inMs")!=b.value("inMs")||
           a.value("durationMs")!=b.value("durationMs"))return false;
    }
    return true;
}
inline void verifyPicture(const QJsonObject&spec,const QJsonObject&before,const QJsonObject&after){
    if(spec.value("version")!=1)return;
    const auto observed=spec.value("observedRanges").toObject();
    QJsonObject assets;for(auto v:after.value("assets").toArray()){
        const auto id=v.toObject().value("id").toString();require(!id.isEmpty()&&!assets.contains(id),"素材身份重复");assets[id]=v;
    }
    QList<QJsonObject> pictures;
    for(auto v:after.value("clips").toArray()){
        const auto c=v.toObject();if(c.value("track")=="video"&&!c.value("disabled").toBool()&&c.value("opacity").toDouble(1)>0&&
           (spec.value("selectedStyle")!=true||c.value("videoLane").toString().isEmpty()))pictures.append(c);
    }
    std::stable_sort(pictures.begin(),pictures.end(),[](const auto&a,const auto&b){return a.value("startMs").toInteger()<b.value("startMs").toInteger();});
    require(!pictures.isEmpty(),"成片没有实际可见画面");
    QMap<QString,int> count,first,last;QMap<QString,QList<QPair<qint64,qint64>>> sourceSpans;
    int position=0,previousOrder=-1,primaryCount=0;const auto global=spec.value("sourceOrder").toArray();
    QJsonObject priorRows;for(auto v:before.value("clips").toArray())priorRows[v.toObject().value("id").toString()]=v;
    QJsonObject priorAssets;for(auto v:before.value("assets").toArray())priorAssets[v.toObject().value("id").toString()]=v;
    constexpr auto max=std::numeric_limits<qint64>::max();
    qint64 filmEnd=0,cursor=0;QSet<QString> seenPicture;
    for(const auto&c:pictures){
        const auto aid=c.value("assetId").toString(),cid=c.value("id").toString();const auto asset=assets.value(aid).toObject();
        const auto duration=c.value("durationMs").toInteger(-1),in=c.value("inMs").toInteger(-1),start=c.value("startMs").toInteger(-1);
        require(!asset.isEmpty()&&!cid.isEmpty()&&!seenPicture.contains(cid)&&duration>0&&start>=0&&duration<=max-start,"镜头时钟无效");
        seenPicture.insert(cid);
        const bool primary=c.value("videoLane").toString().isEmpty();
        if(primary){
            ++primaryCount;require(within(spec.value("shotDuration").toObject(),duration),"单个成片镜头时长超出明确范围");
            if(!spec.value("placementOnly").toBool()){
                require(start==cursor,"成片主轨镜头有空白或重叠");cursor=start+duration;
            }
            filmEnd=qMax(filmEnd,start+duration);
        }
        if(Edit::isImportedAsset(asset)){
            require(asset.value("kind")=="video"||asset.value("kind")=="image","选材不是当前可核对的画面");
            qint64 sourceLength=-1;
            if(c.contains("sourceDurationMs"))sourceLength=c.value("sourceDurationMs").toInteger(-1);
            else{
                const auto speed=c.value("speed").toDouble(1);
                const auto raw=static_cast<long double>(duration)*speed;
                require(std::isfinite(speed)&&speed>0&&raw>=1&&raw<static_cast<long double>(max/2),"原片时钟无效");
                sourceLength=qint64(std::llround(raw));
            }
            require(sourceLength>0&&in>=0&&sourceLength<=max-in&&covers(observed.value(aid).toArray(),in,in+sourceLength),
                "成片使用了未经本轮实际观察的原片区间");
            if(!primary)continue;
            if(spec.value("semanticSlots").isArray()){
                const auto speed=c.value("speed").isNull()||c.value("speed").isUndefined()?1.:c.value("speed").toDouble(-1);
                require(std::isfinite(speed)&&speed==1.&&sourceLength==duration,"语义选段未授权改变时间倍率");
            }
            if(spec.value("requireFactSamples").toBool()){
                bool sample=false;for(auto v:spec.value("factSamples").toObject().value(aid).toArray()){
                    const auto at=v.toInteger(-1);sample|=at>=in&&at<in+sourceLength;
                }
                require(sample,"所选镜头缺少本轮实际画面观察，请调整选段");
            }
            if(spec.contains("headTrim")){
                const auto length=spec.value("headTrim").toInteger(-1);
                require(length>0&&in==0&&sourceLength==length,"未按明确要求使用原片开头");
            }
            require(within(spec.value("sourceDuration").toObject(),sourceLength),"原片选段时长超出明确范围");
            for(const auto&span:sourceSpans.value(aid))require(in>=span.second||in+sourceLength<=span.first,"主轨重复使用同一原片区间");
            sourceSpans[aid].append({in,in+sourceLength});
            ++count[aid];if(!first.contains(aid))first[aid]=position;last[aid]=position;
            if(!global.isEmpty()){
                int rank=-1;for(qsizetype k=0;k<global.size();++k)if(global.at(k)==aid){rank=int(k);break;}
                require(rank>=0&&rank>=previousOrder,"成片原片顺序与明确要求不符");previousOrder=rank;
            }
        }else{
            // Ordinary current-source selection has no independent grant
            // for newly generated visuals. Preserve a real unchanged manual
            // row, never use a generated/opaque new picture to fake target
            // coverage, shot count or duration.
            require(!primary||!spec.value("semanticSlots").isArray(),"语义选段必须由实际原片组成");
            require(priorRows.value(cid).toObject()==c&&priorAssets.value(aid).toObject()==asset,"新增或替换了未授权的非原片画面");
        }
        if(primary)++position;
    }
    require(primaryCount>0,"成片没有实际主轨镜头");
    const auto countWithin=[](const QJsonObject&b,int n){return b.isEmpty()||(b.value("min").toInt()<=n&&n<=b.value("max").toInt());};
    require(countWithin(spec.value("shotCount").toObject(),primaryCount),"成片镜头数量超出明确范围");
    if(spec.value("requireNativeSlotTones").toBool()&&measuredToneSlots(spec)){
        // The owner's simple main-color slots have an independently
        // measurable meaning. A model's description/mapping is not proof.
        // Bind each actual selected interval to a unique declared color
        // before public execution, even if the owner's order is partial.
        QHash<QString,QString> colorSlotIds;
        for(auto v:spec.value("semanticSlots").toArray()){
            const auto slot=v.toObject();const auto color=slot.value("label").toString();
            require(!colorSlotIds.contains(color),"主色目标不唯一，待核对");
            colorSlotIds[color]=slot.value("id").toString();
        }
        QJsonArray assignments;QSet<QString> used;
        for(const auto &row:actualPrimaryRows(after)){
            const auto tones=nativeSlotTones(spec,row);
            require(tones.size()==1,"实际选段主色缺证或冲突，待核对");
            const auto id=colorSlotIds.value(*tones.cbegin());
            require(!id.isEmpty()&&!used.contains(id),"实际选段主色与明确要求不符");
            used.insert(id);
            assignments.append(QJsonObject{{"slotId",id},{"clipId",row.value("id")}});
        }
        require(verifySlotAssignments(spec,after,assignments),"实际选段主色或明确顺序不符");
    }else if(spec.value("slotOrder").isArray()){
        const auto assignments=hostSlotAssignments(spec,after);
        require(verifySlotAssignments(spec,after,assignments),"实际语义选段时钟或顺序结构不符");
        if(measuredToneSlots(spec)){
            const auto measured=spec.value("nativeSlotToneFacts").toObject();const auto rows=actualPrimaryRows(after);
            QHash<QString,QString> labels;for(auto v:spec.value("semanticSlots").toArray()){
                const auto slot=v.toObject();labels[slot.value("id").toString()]=slot.value("label").toString();}
            for(qsizetype k=0;k<rows.size();++k){
                const auto row=rows.at(k);const auto wanted=labels.value(assignments.at(k).toObject().value("slotId").toString());
                const auto in=row.value("inMs").toInteger(),length=row.value("sourceDurationMs").toInteger(row.value("durationMs").toInteger());
                QSet<QString> tones;
                for(auto v:measured.value(row.value("assetId").toString()).toArray()){
                    const auto f=v.toObject();const auto at=f.value("sampleMs").toInteger(-1);
                    if(at>=in&&at-in<length&&!f.value("color").toString().isEmpty())tones.insert(f.value("color").toString());
                }
                // A conclusive wrong measured category is a deterministic
                // preflight mismatch. Ambiguous/absent samples still need
                // actual independent semantic review, never fabricated.
                if(tones.size()==1)require(tones.contains(wanted),"实际选段主色与明确顺序不符");
            }
        }
    }
    require(within(spec.value("totalDuration").toObject(),filmEnd),"成片总时长超出明确范围");
    for(auto v:spec.value("requiredSources").toArray()){
        const auto n=count.value(v.toString());require(n>0&&(spec.value("coverage")!="oneEach"||n==1)&&
            countWithin(spec.value("perSourceCount").toObject(),n),"未按要求逐个选取当前原片");
    }
    int prev=-1;for(auto v:spec.value("relativeSources").toArray()){
        const auto aid=v.toString();require(first.contains(aid)&&first.value(aid)>prev,"当前原片相对先后不符");
        prev=last.value(aid);
    }
    for(auto field:{"markers","exportSegments","workRange"}){
        const auto prior=before.value(field);
        if((prior.isArray()&&!prior.toArray().isEmpty())||(prior.isObject()&&!prior.toObject().isEmpty()))
            require(prior==after.value(field),"现有手动标记或区间不能被隐式改变");
    }
    if(spec.value("requiredTransition")==true){
        bool actual=false;
        for(const auto&cut:Transition::cuts(after))
            actual|=cut.kind!=Transition::Kind::None&&cut.duration>0;
        require(actual,"成片缺少实际有效转场");
    }
    if(spec.value("selectedStyle")==true){
        require(selectedStylePeersMatch(before,after),"当前所选风格不授权改变其他轨道或素材");
        // Shortening the picture must not newly uncover a protected cue.
        // Already-existing intentional tails remain exact. The final review
        // may not truncate these rows to manufacture a compliant output.
        auto beforePrimary=before,afterPrimary=after;QJsonArray beforeRows,afterRows;
        for(const auto&row:actualPrimaryRows(before))beforeRows.append(row);
        for(const auto&row:actualPrimaryRows(after))afterRows.append(row);
        beforePrimary["clips"]=beforeRows;afterPrimary["clips"]=afterRows;
        for(auto v:selectedStylePeers(before)){
            const auto peer=v.toObject();const auto track=peer.value("track").toString();
            if(peer.value("disabled").toBool()||!QStringList{"audio","voice","subtitle","sticker","video"}.contains(track))continue;
            if(track=="video"&&peer.value("opacity").toDouble(1)<=0)continue;
            const auto start=peer.value("startMs").toInteger(-1),duration=peer.value("durationMs").toInteger(-1);
            require(start>=0&&duration>0&&Edit::videoCueDuration(afterPrimary,start,duration)>=Edit::videoCueDuration(beforePrimary,start,duration),
                "成片不能新增其他轨道的无画面区间");
        }
        if(spec.value("requiredTransition")!=true){
            QJsonObject oldCuts;
            for(auto v:before.value("clips").toArray()){
                const auto c=v.toObject();if(c.value("transition").isObject())oldCuts[c.value("id").toString()]=c.value("transition");
            }
            QJsonObject newCuts;
            for(auto v:after.value("clips").toArray()){
                const auto c=v.toObject();if(c.value("transition").isObject())newCuts[c.value("id").toString()]=c.value("transition");
            }
            require(oldCuts==newCuts,"本轮未明确授权改变转场");
        }
    }
    auto protection=spec.value("nativeProtection").toObject();
    const auto additions=flags(spec);for(auto it=additions.constBegin();it!=additions.constEnd();++it)protection[it.key()]=it.value();
    // Reuse native deterministic no-add guards for existing supported
    // music/caption/voice/transition; the extra exact known component rows
    // are checked by their actual native role, never by a model label.
    CreativeAuthority::verifyProtected(protection,before,after);
    QSet<QString> old;for(auto v:before.value("clips").toArray())old.insert(v.toObject().value("id").toString());
    for(auto v:after.value("clips").toArray()){
        const auto c=v.toObject();if(old.contains(c.value("id").toString()))continue;
        const auto a=assets.value(c.value("assetId").toString()).toObject();
        // A current-source AST has no independent positive grant to add a
        // new audio/voice row. Such requests use their separate native
        // authority paths and never inherit this read certificate.
        require(c.value("track")!="voice"&&c.value("track")!="audio","新增音频需要独立明确要求");
        if(protection.value("forbidNewSticker").toBool())require(c.value("track")!="sticker","新增了明确禁止的贴纸");
        if(protection.value("forbidNewEffect").toBool())require(c.value("track")!="audio"||
            (c.value("libraryAudioKind")!="effect"&&!a.contains("generatedSound")),"新增了明确禁止的音效");
    }
}
}
