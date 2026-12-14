#pragma once
#include "editrequest.h"
#include <QStringList>

// Independent, conservative *completion* expectation. It never grants new
// planner permissions. Unknown/readonly utterances retain the existing route;
// a confidently requested action cannot be marked completed merely because
// a local model returned text without a durable effect.
namespace EditOutcome {
inline bool any(const QString&s,const QStringList&tokens){for(const auto&t:tokens)if(s.contains(t))return true;return false;}
inline bool starts(const QString&s,const QStringList&tokens){for(const auto&t:tokens)if(s.startsWith(t))return true;return false;}
inline bool all(const QString&s,const QStringList&tokens){for(const auto&t:tokens)if(!s.contains(t))return false;return true;}
inline int earliest(const QString&s,const QStringList&words){
    int p=-1;for(const auto&w:words){const int i=s.indexOf(w);if(i>=0&&(p<0||i<p))p=i;}return p;
}
inline QSet<QString> expected(QString prompt,bool hasMaterial) {
    if(EditRequest::exportOnly(prompt)||EditRequest::splitExportCount(prompt)>1)return {};
    static const QRegularExpression literals(QStringLiteral(R"re(「[^」]*」|“[^”]*”|"[^"]*"|『[^』]*』)re"));
    static const QRegularExpression separators(QStringLiteral("[，,。；;！？!?\\n]+"));
    const auto original=prompt;
    // A request-form question explicitly containing “帮我/替我” asks to
    // perform the operation; its ability-prefix is not a prohibition.
    static const QRegularExpression executeQuestion(QStringLiteral(R"(^\s*(?:请问)?(?:能不能|可不可以|能否|可以不可以|可以|能)(?:帮我|替我))"));
    prompt.replace(executeQuestion,QStringLiteral("帮我"));
    prompt.replace(literals,QStringLiteral(" 引文 "));
    for(auto &c:prompt)if(c>=QChar(0xff10)&&c<=QChar(0xff19))c=QChar(ushort(c.unicode()-0xff10+'0'));
    const QStringList globalHold{"先别动","先不要动","先不要做","先不执行","别执行","不要实际执行","先不要实际执行","不要实际修改","不要修改草稿","不要动时间线","不改时间线","不修改时间线","不改草稿","别改草稿","仅预览","只看","只给建议","只给方案","只告诉我怎么做","不要执行","不要操作","别动","不执行","先不要改动","先别操作","先别改草稿","不要改动"};
    const QStringList questionPrefix{"怎么","如何","怎样","为什么","想知道","请问","请告诉","先告诉","先说说","教我","讲讲","解释","说明","能否告诉","你觉得","可以不可以","可不可以","是否","会不会","有没有","给我提","请给我建议","只演示","演示","假如","假设","如果","若是","预览","能不能","我能","我可以","我想问","我想知道","我觉得","只看","只说","只对我","只需要","只需","仅需","只讲","删不删"};
    const QStringList negatives{"不是","不要","不用","不需要","不必","无需","不能","不可以","先别","别","不再","不删","不剪","不静音","不改","不动","不调整","不删除","不添加","不加","不换"};
    const QStringList editVerbs{"删除","移除","移走","删掉","剪掉","剪去","删头","删尾","去掉","拿掉","裁掉","裁去","剪短","裁短","截短","截掉","缩短","裁成","剪成","直接剪","截取","保留","只留","留下","静音","关掉","关了","调低","调高","降成","降低","调到","调成","降到","设为","调整为","淡入","淡出","改成","改为","变成","写成","写为","换成","替换","修改","编辑","生成","添加","加上","调整","挪","加速","减速","分割","切开","剪辑","裁剪","紧凑点","紧凑一点","再短","再快","再慢","清理","修复"};
    const QStringList sourceAudio{"原声","原音","声音","音量","音轨","背景声","配乐","音乐","旁白"};
    const QStringList picture{"视频","镜头","片段","画面","素材","时间线","剪辑","节奏","时长","转场","贴纸"};
    const QStringList captions{"字幕","现有文字","字幕文字","文案"};
    static const QRegularExpression ordinal(QStringLiteral(R"(第[零一二两三四五六七八九十百0-9]+(?:个|段|条|行))"));
    const auto clauses=prompt.split(separators,Qt::SkipEmptyParts);
    QSet<QString> result;
    bool context=false,read=false,prohibit=false;
    for(auto part:clauses){
        auto c=part.trimmed();
        if(c.isEmpty())continue;
        if(globalHold.contains(c)){prohibit=true;continue;}
        if(starts(c,{"只回答","只解释","只给","仅回答","仅解释","仅需告诉","只需要建议","先给我方案","先说","只做方案"})){
            prohibit=true;continue;
        }
        bool query=starts(c,questionPrefix);
        if(starts(c,{"能不能","可不可以","可以不可以"})&&any(c,{"帮我","替我","请你","直接"}))query=false;
        if(query||c.endsWith("前")||c.endsWith("之前")||
           any(c,{"操作步骤","操作方法","剪辑教程","怎么做","是否可行","比较好","效果怎么样","效果如何","只看效果","效果预览","的利弊","会不会","能不能恢复","删不删","怎么","如何"}) ||
           ((any(c,{"给我","向我","提个","提几个"})&&any(c,{"剪辑方案","建议","方案"}))&&!any(c,{"直接执行","按方案剪","照方案剪"}))){
            read=true;continue;
        }
        // Object scope, not generic project management, model settings, or
        // deletion of source files. An ordinal alone can be a timeline object
        // only when this is existing material.
        const bool clipObject=any(c,picture)||any(c,sourceAudio)||any(c,captions)||
            (hasMaterial&&(ordinal.match(c).hasMatch()||any(c,{"它","这段","那段","刚才","最前","秒","半段","开头","结尾","末尾"})));
        const bool concreteOutside=any(c,{"项目名称","文件夹","源文件","账号","连接配置","模型列表","素材库编号"});
        if(clipObject&&!concreteOutside)context=true;
        if(concreteOutside||(!clipObject&&!context&&!(hasMaterial&&starts(c,{"直接剪","帮我剪","再改","继续剪"}))))continue;
        int verb=earliest(c,editVerbs);const int negative=earliest(c,negatives);
        // Bare colloquial verbs at the beginning of an imperative clause,
        // plus explicit ordinal predicates; not arbitrary noun substrings.
        const bool colloquialDelete=starts(c,{"删","剪去","裁去","把它删","把这段删","直接删"});
        if(verb<0&&colloquialDelete)verb=0;
        if(verb<0)continue;
        if(negative>=0&&negative<=verb){read=true;continue;}
        if(starts(c,{"了解","看看","检查","查看","查询","分析","统计","学习","研究","推荐","展示","列出"})&&
           !any(c,{"然后","并","直接","帮我"})){read=true;continue;}
        const bool mentionsText=any(c,captions)||(ordinal.match(c).hasMatch()&&any(c,{"文字","引文"}));
        if(mentionsText&&any(c,{"改","变成","写成","写为","换成","替换","生成","添加","加上","编辑"})){
            result.insert("caption");continue;
        }
        if(any(c,{"淡入","淡出"})){result.insert("fade");continue;}
        const bool deletion=colloquialDelete||any(c,{"删除","移除","移走","删掉","剪掉","剪去","去掉","拿掉","裁掉","裁去","删头","删尾","截掉"});
        const bool range=any(c,{"秒","帧","时长","前半","后半","开头","末尾","最后","结尾","头上","头一","前面"});
        const bool sound=any(c,sourceAudio)||any(c,{"静音"});
        if(sound&&(deletion||any(c,{"静音","关掉","关了","音量","调低","调高","降成","降低","降到","调到","调成","设为","调整为"}))){
            result.insert("sound");continue;
        }
        if((deletion&&range)||any(c,{"剪短","裁短","截短","缩短","裁成","剪成","截取","再短"})||
           (range&&any(c,{"保留","只留","留下"}))){result.insert("trim");continue;}
        if(!deletion&&!range&&any(c,{"保留","保持","留下"})&&
           any(c,{"画面","原声","原音","音频","音轨","字幕","空位","原位置","其他","就这样","原样","不变"})){
            // Retention language without an explicit changed range is a
            // preservation constraint, not a new demand for a timeline delta.
            read=true;continue;
        }
        if(deletion){result.insert("remove");continue;}
        if(clipObject||hasMaterial)result.insert("timeline");
    }
    if(prohibit)return {};
    if(!result.isEmpty())return result;
    if(!read&&EditRequest::classify(original,hasMaterial)==EditRequest::Kind::Edit)return {"timeline"};
    return {};
}
// Deterministic read-only guidance when the local helper cannot answer
// an explicit how-to. These are existing editor controls, never edit plans.
inline QString localHowTo(const QString&prompt){
    if(!any(prompt,{"怎么","如何","怎样","教程","操作步骤","操作方法","做法"}))return {};
    if(any(prompt,{"淡入","淡出"}))
        return QStringLiteral("选中目标片段，在转场属性设置淡入或淡出时长。草稿未改动。");
    if(any(prompt,{"原声","原音","静音","声音","音量"}))
        return QStringLiteral("在音频属性调低音量；完全无声可分离音频，再移除分离出的音频片段。");
    if(any(prompt,{"字幕","字幕文字"}))
        return QStringLiteral("选中对应字幕，在文本属性里编辑；也可拖动字幕片段调整时间。");
    if(any(prompt,{"开头","开场","结尾","末尾","秒","裁剪","剪去","剪短","修剪"}))
        return QStringLiteral("选中目标片段，打开「修剪片段…」精确调整，或拖动对应边缘。草稿未改动。");
    if(any(prompt,{"删除","删掉","移除","怎么删"}))
        return QStringLiteral("选中目标片段，按 Delete 或退格键；可撤销。草稿未改动。");
    return {};
}
inline bool satisfies(const QString&family,const QString&type) {
    if(family=="trim")return QStringList{"trim","trimLeft","trimRight","assembleVideo"}.contains(type);
    if(family=="remove")return QStringList{"remove","removeClips"}.contains(type);
    if(family=="sound")return QStringList{"volume","setAudioFade","setAudioEffects","setTrackEnabled","setClipEnabled","detachAudio","cleanSpeech","autoMixAudio","separateVocals"}.contains(type);
    if(family=="fade")return QStringList{"setFade","setAudioFade"}.contains(type);
    if(family=="caption")return QStringList{"subtitle","narrate","readClip"}.contains(type);
    return family=="timeline";
}
}
