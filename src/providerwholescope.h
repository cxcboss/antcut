#pragma once
#ifdef Q_OS_MACOS
#include "media/mediaengine.h"
#endif
#include "bingeometryowner.h"
#include "creativeownerdelegation.h"

#include "providerrebuildscope.h"
#include "wholepurpose.h"
#include "retrybinding.h"
#include "core/nativevisualevidence.h"
#include "core/sourceanalysis.h"
#include "core/timelineunderstanding.h"
#include "sourceunderstandingplanproof.h"

// A privacy-only certificate for an ordinary, current-project composition.
// Neither the language certificate nor the frozen read scope grants a native
// timeline write. The existing host command/outcome/undo contracts still own it.
namespace ProviderWholeScope {
enum class Source { None, CurrentTimeline, CurrentImported, Implicit };
struct Purpose {
    Source source=Source::None;
    QJsonArray parts;QJsonObject constraints;
    bool malformed=false;
    bool valid()const{return source!=Source::None&&!malformed;}
    QJsonObject ast()const{return {{"version",1},{"source",int(source)},{"parts",parts},{"constraints",constraints}};}
};
// This is a scope locator rather than a keyword ban: an active clause
// explicitly naming foreign project/media as its object cannot be resolved
// by the currently open project's cached observations. Literal/negative
// mentions do not assert that locator and do not widen any current task.
inline bool foreignRestriction(const QString&text){
    static const QRegularExpression protect(QStringLiteral(
        R"(^(?:(?:请|先|暂时)?(?:不要|不用|别|禁止|无需|不必|不)(?:再|去|读取|读|用|使用|看|查看|打开|访问|分析|导入|动|修改)*(?:其他|其它|别的|另一个|另一|非当前|外部)(?:的)?(?:项目|工程|草稿|素材库|文件夹)(?:的|里|中)?(?:素材库|素材|原片|镜头|视频|画面|文件|内容)?|(?:其他|其它|别的|另一个|另一|非当前|外部)(?:的)?(?:项目|工程|草稿|素材库|文件夹)(?:的|里|中)?(?:素材库|素材|原片|镜头|视频|画面|文件|内容)?(?:先|暂时)?(?:不动|别动|不要动|不使用|不要用|不用|不读取|不要读取|不访问|不要访问))$)"));
    return protect.match(ClauseCertificate::speechHead(text)).hasMatch();
}
inline bool foreignActiveSource(const QString&prompt){
    const auto turn=ClauseCertificate::classify(prompt);if(!turn.complete)return false;
    using A=ClauseCertificate::Act;
    static const QRegularExpression locator(QStringLiteral(
        R"(^(?:(?:请(?:你|您)?|帮我|替我|给我|麻烦(?:你|您)?|能不能|能否|可以|直接|现在)\s*)*(?:(?:把|将|用|拿|利用|根据|基于|从|在|读|读取|看|查看|分析|核对|访问|打开|导入|选|选择|挑选|剪|剪辑|编辑|比较|处理)\s*)*(?:(?:其他|其它|别的|另一个|另一|另外一个|非当前|外部)(?:的)?(?:项目|工程|草稿|素材库|文件夹)|跨(?:项目|工程)))"));
    static const QRegularExpression mediaAction(QStringLiteral(
        R"(素材|原片|镜头|片段|视频|画面|音频|文件|剪|做|制作|编辑|处理|选择|挑选|读取|查看|分析|打开|导入|访问|比较)"));
    for(const auto&span:turn.spans){
        if(span.act==A::Deferred||span.act==A::LocalHold||span.act==A::GlobalHold)continue;
        const auto text=ClauseCertificate::speechHead(ClauseCertificate::masked(prompt,span));
        if(!foreignRestriction(text)&&locator.match(text).hasMatch()&&mediaAction.match(text).hasMatch())return true;
    }
    return false;
}
inline bool emptyBinStarter(const QString&prompt) {
    // The shipped explicit starter button and identical owner sentence.
    return prompt==QStringLiteral("按照选择的风格剪辑视频");
}
inline Purpose purposeV1(const QString&prompt,bool recognizedCollection=false,bool orderedSlotUi=false){
    if(emptyBinStarter(prompt))
        return {Source::CurrentImported,QJsonArray{QJsonObject{{"kind","emptyBinStarter"}}},
            QJsonObject{{"selectedStyle",true},{"emptyBinStarter",true},{"noExport",true}},false};
    const auto turn=ClauseCertificate::classify(prompt);if(!turn.complete)return {};
    using A=ClauseCertificate::Act;
    // Structural composition grammar: actual subject/input + constructive
    // predicate + complete result noun phrase. The noun phrase is open (not
    // a catalog of film genres or fixture wording). A bare verb, duration
    // adjustment, quote, future intention or finite row action is not this.
    const QString courtesy=QStringLiteral(R"((?:(?:请(?:你|您)?|麻烦(?:你|您)?|帮我|替我|给我|我想要|我想|我希望|现在|直接)\s*)*)");
    const QString legacyInput=QStringLiteral(R"((?:(?:把|将|用|拿|利用|根据|基于)\s*)?(?:(?:本项目|本工程|当前项目|当前工程)(?:里|中|的)?\s*)?(?:(?:目前|当前|现有|已有|已导入|这些|这批|手头|全部|所有|本地)(?:的)?\s*){0,3}(?:素材库(?:里|中)?(?:的)?(?:素材|原片|镜头|视频|画面)?|素材|原片|镜头|视频|画面|时间线)(?:的)?(?:内容)?(?:一起|重新|再次|整理|组合)?\s*)");
    const QString countedInput=QStringLiteral(R"rx((?:把|将|用|使用)\s*(?:(?:本项目|当前项目)(?:里|中|的)?)?(?:已|已经)?导入(?:的)?(?<importedCount>[0-9零〇一二两三四五六七八九十百]+)(?:个|段|条)(?:视频(?:素材)?|原片|素材)(?:一起)?\s*)rx");
    const QString input=recognizedCollection?QStringLiteral("(?:")+countedInput+"|"+legacyInput+")":legacyInput;

    const QString output=QStringLiteral(R"((?:剪(?:辑)?|做|制作|编排|组合|拼接|串联|整理|生成)(?:(?:成|出|为)\s*)?(?:一(?:个|条|支|部|段|版)|1(?:个|条|支|部|段|版)|个|条|支|部|版)\s*(?<goal>[\p{L}\p{N}][\p{L}\p{N}\s、·：:.-]{1,75}))");
    const QRegularExpression composition("^"+courtesy+"("+input+")?"+output+"$");
    // A current collection linked to an observable content/visual property
    // is a complete composition input, not an unknown broad-source action.
    const QString collection=QStringLiteral(R"((?:(?:本项目|本工程|当前项目|当前工程)(?:的|里|中)?\s*)?(?:(?:当前|现有|已有|已导入|这些|这批|手头|全部|所有|本地)(?:的)?\s*){0,3}(?:素材库(?:里|中)?(?:的)?(?:素材|原片|镜头|视频|画面)?|素材|原片|视频素材|视频|镜头|时间线(?:上的|里的|中的)?(?:素材|视频|镜头|画面)?))");
    const QString property=QStringLiteral(R"((?<criterion>[\p{L}\p{N}\s]{1,35}?))");
    const QString relation=QStringLiteral(R"((?:依据|根据|基于|按照|按))");
    const QString redo=QStringLiteral(R"((?:(?:重新|再)?(?:剪(?:辑)?|制作|做|整理剪辑)|重剪|重做)(?:一下|一遍|成片|出片)?)");
    static const QRegularExpression relationalInput("^"+courtesy+"(?:把|将|用|拿|利用)?(?<collection>"+collection+")\\s*"+relation+property+"(?<result>"+redo+"|(?:重新|再)?"+output+")$");
    static const QRegularExpression relationalBasis("^"+courtesy+relation+"(?<collection>"+collection+")(?:的|里|中|里的|中的)?"+property+"(?<result>"+redo+"|(?:重新|再)?"+output+")$");
    static const QRegularExpression observableProperty(QStringLiteral(
        R"((?:内容|画面|镜头|场景|主体|人物|物体|对象|文字|动作|视觉|特征|表现|构图|色彩|颜色|主色|色调|亮度|明暗|冷暖|光线|曝光|景别|清晰度|外观|事件|主题)(?:的)?(?:区别|差异|变化|关系|信息|特征|分别)?$)"));
    static const QRegularExpression unrelatedProperty(QStringLiteral(
        R"((?:文件名|文件夹|路径|元数据|密码|密钥|用户ID|帐号|账户|导出|字幕|旁白|配音|音轨|配乐|转场|删除|修改|静音|音量|秒|分钟|选中|所选|其他项目|外部|不要|不用|不必|禁止|别(?:剪|读|看|用|改|动|重)|暂时|如果|假设|将来|以后|下次|曾经|昨天|明天|之前|待我|等我))"));
    static const QRegularExpression typedUnsafeArtifact(QStringLiteral(
        R"((?:其他|别的|另一个|另一|外部|跨)(?:项目|工程|草稿|素材库|文件夹)|文件夹|硬盘|桌面|网盘|网址|文件路径|密码|密钥|删除|清空|删掉|移除|替换|静音|裁剪|缩短|去掉|修改|不要|不用|不必|禁止|别(?:剪|读|看|用|改|动|重)|暂时|如果|假设|将来|以后|下次|昨天|明天|待我|等我)"));
    const QRegularExpression sourcePrefix("^"+courtesy+"("+input+")");
    const QRegularExpression visualPredicate("^"+courtesy+"(?:"+input+")?"+QStringLiteral(R"((?:剪(?:辑)?|编排|拼接|串联))"));
    static const QRegularExpression selector("^"+courtesy+QStringLiteral(
        R"((?:从|在)(?:(?:本项目|本工程|当前项目|当前工程)(?:的|里|中)?(?:现有)?|当前|现有|已有|这些)?(?:素材库(?:里|中)?|素材(?:里|中)|原片(?:里|中)|视频(?:里|中)|镜头(?:里|中)|片段(?:里|中))(?:的)?\s*(?:选择|挑选|筛选|挑出|选出|选取|找出|挑|选|找)[\p{L}\p{N}\s、·]{0,75}(?:镜头|素材|原片|片段|画面|视频)(?:来|出来)?$)"));
    static const QRegularExpression placeGoal("^"+courtesy+QStringLiteral(
        R"((?:(?:把|将)(?:选出的|选取的|挑出的|这些)(?:镜头|片段|素材|画面|视频)?\s*)?(?:放入|放到|加入|添加到|排进|编排到|串到)(?:本项目的|当前|本工程的)?时间线$)"));
    static const QRegularExpression focused(QStringLiteral(
        R"((?:倒数)?第[0-9０-９零〇一二两三四五六七八九十百]+(?:个|段|条|行|首)|选中|所选|当前片段|这段|那段|上次|刚才|刚刚|原来的|指定文件|名称为|名为|片段ID|片段id|字幕(?:写|改|内容)|(?:配乐|音量|原声|字幕|旁白|配音|音效|转场)(?:调|降|删|改|换|移|静音))"));
    static const QRegularExpression disallow(QStringLiteral(
        R"((?:其他|别的|另一个|另一|任何|跨)(?:项目|工程|草稿|素材库|文件夹)|文件夹|硬盘|桌面|网盘|联网|网址|文件路径|(?:删除|清空|删掉|移除|替换|静音|裁剪|缩短|去掉|修改)|不要|不用|不必|禁止|别|暂时|如果|假设|将来|以后|下次|曾经|昨天|明天|之前|待我|等我)"));
    static const QRegularExpression external(QStringLiteral(
        R"((?:其他|别的|另一个|另一|外部|跨)(?:项目|工程|草稿|素材库|文件夹)|全账户|所有工程|所有项目|网盘|本机文件夹|文件路径)"));
    static const QRegularExpression timeline(QStringLiteral(
        R"(^(?:只|仅|只用|仅用|只使用|仅使用)(?:用|使用)?(?:本项目的|本工程的|当前|现有|已有)?时间线(?:内|里|上的|中的)?(?:素材|视频|镜头|片段|画面)?$|^(?:不要|不用|不使用|别用)(?:本项目的|本工程的|当前|现有)?素材库(?:的)?(?:素材|镜头|画面)?$)"));
    static const QRegularExpression artifact(QStringLiteral(R"([\p{L}])"));
    static const QRegularExpression bareTime(QStringLiteral(R"(^[0-9０-９一二三四五六七八九十百半.]+(?:秒钟|秒|分钟)(?:左右|上下|以内)?$)"));
    static const QRegularExpression visualArtifact(QStringLiteral(R"(片|视频|镜头|画面|影像|混剪|vlog|video|movie|film)"),QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression otherArtifact(QStringLiteral(R"((?:音频|配乐|音乐|BGM|字幕|旁白|配音|文本|文案|脚本|文件|表格|方案|报告|计划)$)"),QRegularExpression::CaseInsensitiveOption);
    // A goal modifier must describe the composition, not independently
    // select a new source, write a finite property or open another project.
    static const QRegularExpression modifier(QStringLiteral(
        R"(^(?:整体|整片|全片|成片|画面风格|视觉风格|风格|叙事|节奏|氛围|观感|开场|开头|结尾|镜头衔接)(?:尽量|偏向|偏|更|比较|稍微|要|需要|以|保持|统一|呈现|走|采用|有)?[\p{L}\s、]{1,42}$)"));
    static const QRegularExpression semanticGoal(QStringLiteral(
        R"(^(?:突出|体现|呈现|展现|展示|围绕|强调|重点表现|重点展示|表现|讲清|适合|适用于|用于|面向|以)[\p{L}\p{N}\s、·]{2,50}$|^(?:开头|开场|过程|中段|结尾|收尾|最后)(?:优先|尽量)?(?:选|挑|选择|用|使用|保留|展示|呈现)[\p{L}\p{N}\s、·]{0,45}(?:镜头|画面|片段|内容)$)"));
    bool whole=false,selected=false,placed=false,aggregate=false,timelineOnly=false,groupNegative=false,groupExplicitNoNew=false;
    qsizetype previousEnd=0;
    WholePurpose::Accumulator ast;
    for(const auto&span:turn.spans){
        const auto masked=ClauseCertificate::masked(prompt,span);
        const auto text=ClauseCertificate::speechHead(masked);
        const auto add=[&](const WholePurpose::Part&p){ast.add(p,span.start,span.length);};
        const auto boundary=prompt.mid(previousEnd,span.start-previousEnd);
        const bool adjacentList=QRegularExpression(QStringLiteral("^[\\s，,]+$")).match(boundary).hasMatch();
        const bool listContinuation=groupNegative&&adjacentList;
        const bool explicitNoNewContinuation=groupExplicitNoNew&&adjacentList;
        previousEnd=span.start+span.length;groupNegative=false;groupExplicitNoNew=false;
        // A completion clause is subordinate to an actual current goal,
        // not a new future request. It cannot grant an export or send.
        const auto completion=WholePurpose::completion(text);
        if(completion.recognized){
            if((!whole&&!selected)||(completion.value.value("bare").toBool()&&!whole))return {};
            add(completion);continue;
        }
        if(span.act==A::QueryNow||span.act==A::Deferred||span.act==A::GlobalHold)return {};
        if(foreignRestriction(text)){add(WholePurpose::ok("sourceProtection",{{"text",text}}));continue;}
        if(external.match(text).hasMatch()||foreignActiveSource(ClauseCertificate::text(prompt,span)))return {};
        if(timeline.match(text).hasMatch()){
            timelineOnly=true;add(WholePurpose::ok("sourceScope",{{"scope","current_timeline"}}));continue;
        }
        auto explicitNoNew=orderedSlotUi?WholePurpose::noNewComponentList(text,explicitNoNewContinuation):WholePurpose::Part{};
        if(explicitNoNew.recognized){
            // A negative adjacent item may start a distinct valid clause.
            // Only consume recognized known component lists; an explicitly
            // prefixed unknown item remains malformed. This prevents a
            // grouped prohibition from swallowing a following duration.
            if(explicitNoNew.valid||WholePurpose::noNewComponentList(text).recognized){
                add(explicitNoNew);groupNegative=explicitNoNew.valid;groupExplicitNoNew=explicitNoNew.valid;continue;
            }
        }
        auto negative=WholePurpose::noAddition(text,listContinuation);
        if(negative.recognized){add(negative);groupNegative=negative.valid;continue;}
        auto entries=orderedSlotUi?WholePurpose::orderedSemanticSlots(text):WholePurpose::Part{};
        if(!entries.recognized)entries=WholePurpose::semanticSlots(text);
        if(entries.recognized){
            if(!whole)return {};
            add(entries);continue;
        }
        if(recognizedCollection&&whole){
            static const QRegularExpression head(QStringLiteral(
                R"rx(^(?:每个(?:素材|原片|视频)|每段(?:素材|原片|视频)|各(?:个(?:素材|原片|视频))?)(?:都)?(?:用|使用|选取|截取|取|保留)(?:原片|视频)?(?:开头|起始|前)(?<len>[0-9零〇一二两三四五六七八九十百.]+(?:秒钟|秒|分钟))$)rx"));
            const auto h=head.match(text);
            if(h.hasMatch()){
                const bool explicitEach=text.startsWith("每")||text.startsWith("各个");
                auto bound=WholePurpose::bounds(h.captured("len"));
                if((!explicitEach&&!ast.values.contains("importedSourceCount"))||bound.isEmpty()||
                   bound.value("minMs")!=bound.value("maxMs")||ast.values.contains("headTrim"))return {};
                ast.values["headTrim"]=bound.value("minMs");
                ast.values["coverage"]="oneEach";
                bound["domain"]="source";bound["coverage"]="each";
                add(WholePurpose::ok("duration",bound));add(WholePurpose::ok("headTrim",{{"durationMs",ast.values["headTrim"]}}));
                continue;
            }
        }
        const auto time=WholePurpose::duration(text);
        if(time.recognized){
            add(time);
            if(time.valid&&time.value.value("domain")=="source"&&time.value.value("coverage")=="each"){aggregate=true;selected=true;}
            continue;
        }
        const auto count=WholePurpose::shotCount(text);
        if(count.recognized){
            add(count);if(count.valid&&count.value.value("domain")=="perSource")aggregate=true;
            if(count.valid&&count.value.value("selects").toBool())selected=true;
            continue;
        }
        auto orderText=masked.trimmed();
        static const QRegularExpression phaseBoundary(QStringLiteral(R"(^[\s，,]*(然后|接着|随后|再)[\s，,]*$)"));
        const auto phase=phaseBoundary.match(boundary);
        if(phase.hasMatch())orderText=phase.captured(1)+orderText;
        const auto slotSequence=WholePurpose::slotOrder(orderText,ast.values.value("semanticSlots").toArray());
        if(slotSequence.recognized){add(slotSequence);continue;}
        const auto sequence=WholePurpose::order(orderText);
        if(sequence.recognized){add(sequence);continue;}
        const auto appearance=WholePurpose::appearance(text);
        if(appearance.recognized){add(appearance);continue;}
        static const QRegularExpression newTransitions(QStringLiteral(
            R"(^(?:(?:合理|适当|适量|适度|自然地|在镜头交界处)\s*)?(?:添加|加入|加上|设置|设计)(?:一些|适当的|合理的|自然的|合适的|适量的)?转场(?:效果)?$)"));
        if(newTransitions.match(text).hasMatch()){
            if(!whole||ast.values.value("selectedStyle")!=true||span.act==A::LocalHold||ClauseCertificate::text(prompt,span)!=masked)return {};
            add(WholePurpose::ok("requiredTransition"));continue;
        }
        if(OwnerRoute::noExport(text)){add(WholePurpose::ok("noExport"));continue;}
        if(OwnerRoute::wholeGuard(text)){add(WholePurpose::ok("protection",{{"text",text}}));continue;}
        if(span.act==A::LocalHold)return {};
        if(OwnerRoute::creativeBrief(text)||((modifier.match(text).hasMatch()||semanticGoal.match(text).hasMatch())&&!focused.match(text).hasMatch()&&!disallow.match(text).hasMatch()&&
            !containsAny(text,{"添加","新增","加入","导出","改","配乐","字幕","配音","旁白","音轨","音量","转场","入点","出点","时长","素材库","文件夹","外部"}))){
            add(WholePurpose::ok("brief",{{"text",text}}));continue;
        }
        if(span.act!=A::EditNow&&span.act!=A::Unknown&&span.act!=A::Topic)return {};
        const auto dependent=WholePurpose::dependentSelection(text);
        if(dependent.recognized){
            if(focused.match(text).hasMatch()||disallow.match(text).hasMatch())return {};
            add(dependent);if(dependent.value.value("collection")=="current_imported")aggregate=true;
            selected=true;continue;
        }
        auto relationMatch=relationalInput.match(text);
        if(!relationMatch.hasMatch())relationMatch=relationalBasis.match(text);
        if(relationMatch.hasMatch()){
            const auto criterion=relationMatch.captured("criterion").trimmed(),source=relationMatch.captured("collection").trimmed();
            const auto result=relationMatch.captured("result").trimmed(),goal=relationMatch.captured("goal").trimmed();
            if(span.act==A::Topic||whole||criterion.isEmpty()||source.isEmpty()||!observableProperty.match(criterion).hasMatch()||
               unrelatedProperty.match(criterion).hasMatch()||(!goal.isEmpty()&&(!artifact.match(goal).hasMatch()||
               bareTime.match(goal).hasMatch()||otherArtifact.match(goal).hasMatch()||focused.match(goal).hasMatch()||
               typedUnsafeArtifact.match(goal).hasMatch()||containsAny(goal,{"导出","输出成品","清空","删除","文件路径"}))))return {};
            // Without an explicit result noun, require the independently
            // complete current edit/re-edit predicate, not bare "做".
            if(goal.isEmpty()&&!containsAny(result,{"剪","成片","出片","重做","重新做","重新制作"}))return {};
            whole=true;
            if(source.contains("时间线"))timelineOnly=true;else aggregate=true;
            add(WholePurpose::ok("root",{{"input",source},{"artifact",goal.isEmpty()?result:goal}}));
            add(WholePurpose::ok("rootCriterion",{{"criterion",criterion},{"semanticReview",true}}));
            const auto inlineTime=WholePurpose::inlineTotal(goal);if(inlineTime.recognized)add(inlineTime);
            continue;
        }
        if(selector.match(text).hasMatch()){
            if(focused.match(text).hasMatch()||disallow.match(text).hasMatch())return {};
            selected=true;aggregate=true;
            add(WholePurpose::ok("selection",{{"criterion",text},{"collection","current_imported"},{"coverage","unspecified"},{"semanticReview",true}}));
            static const QRegularExpression prefix("^"+courtesy+QStringLiteral(
                R"((?:从|在)(?:(?:本项目|本工程|当前项目|当前工程)(?:的|里|中)?(?:现有)?|当前|现有|已有|这些)?(?:素材库(?:里|中)?|素材(?:里|中)|原片(?:里|中)|视频(?:里|中)|镜头(?:里|中)|片段(?:里|中))(?:的)?\s*)"));
            const auto scope=prefix.match(text);if(scope.hasMatch()){
                const auto n=WholePurpose::shotCount(text.mid(scope.capturedEnd()));if(n.recognized)add(n);
            }
            continue;
        }
        if(placeGoal.match(text).hasMatch()){
            if(placed||!selected||focused.match(text).hasMatch()||disallow.match(text).hasMatch())return {};placed=true;add(WholePurpose::ok("placement"));continue;
        }
        // One current constructive goal. Topic alone cannot supply one.
        if(span.act==A::Topic)return {};
        QString rootText=text;
        static const QRegularExpression currentStyle("^"+courtesy+QStringLiteral(
            R"((?:按照|按|依照|根据|使用|用)\s*(?:当前|现在|(?:我)?(?:所选|已选|选定|选中|选择)(?:的)?)(?:剪辑)?风格\s*(?<root>.+)$)"));
        const auto style=currentStyle.match(rootText);
        if(style.hasMatch()){
            if(whole||ClauseCertificate::text(prompt,span)!=masked)return {};
            rootText=style.captured("root").trimmed();
            add(WholePurpose::ok("selectedStyle"));
        }
        if(focused.match(rootText).hasMatch()||disallow.match(rootText).hasMatch())return {};
        auto match=composition.match(rootText);
        if(!match.hasMatch()&&!OwnerRoute::wholeForm(rootText)){
            // Split only where a fully parsed selection predicate/current
            // selected collection noun phrase meets a fully parsed result.
            static const QRegularExpression split(QStringLiteral(R"((?:剪(?:辑)?|做|制作|编排|组合|拼接|串联|整理|生成)(?:(?:成|出|为)\s*)?(?:一(?:个|条|支|部|段|版)|1(?:个|条|支|部|段|版)|个|条|支|部|版))"));
            static const QRegularExpression selectedInput("^"+courtesy+QStringLiteral(
                R"((?:把|将|用|利用)(?:(?:本项目|本工程|当前项目|当前工程)(?:里|中|的)?)?(?:(?:每个|每段|所有|全部|这些|现有|已有|当前|已导入)(?:的)?)*(?:素材|原片|视频素材|视频)(?:的|里|中|里的|中的)?(?<criterion>[\p{L}\p{N}\s、·]{1,50})(?:镜头|片段|画面)$)"));
            auto matches=split.globalMatch(text);
            while(matches.hasNext()){
                const auto splitAt=matches.next().capturedStart();if(splitAt<=0)continue;
                auto left=text.left(splitAt).trimmed();left.remove(QRegularExpression(QStringLiteral("(?:并且|然后|接着|并|再)$")));
                const auto right=text.mid(splitAt).trimmed();const auto rightMatch=composition.match(right);
                if(!rightMatch.hasMatch())continue;
                auto choice=WholePurpose::dependentSelection(left);
                if(selector.match(left).hasMatch())choice=WholePurpose::ok("selection",{{"criterion",left},{"collection","current_imported"},{"coverage","unspecified"},{"semanticReview",true}});
                if(!choice.recognized){
                    const auto noun=selectedInput.match(left);
                    if(noun.hasMatch()&&!focused.match(noun.captured("criterion")).hasMatch()&&!disallow.match(noun.captured("criterion")).hasMatch()&&
                       !containsAny(noun.captured("criterion"),{"秒","分钟","字幕","旁白","配音","配乐","音轨","转场"}))
                        choice=WholePurpose::ok("selection",{{"criterion",noun.captured("criterion")},{"collection","current_imported"},
                            {"coverage",containsAny(left,{"每个","每段"})?"each":"unspecified"},{"semanticReview",true}});
                }
                if(!choice.recognized||!choice.valid)continue;
                add(choice);
                const auto criterion=choice.value.value("criterion").toString();
                static const QRegularExpression namedCount(QStringLiteral(R"(([0-9零〇一二两三四五六七八九十百千]+(?:到|至|[-–—~～])[0-9零〇一二两三四五六七八九十百千]+|[0-9零〇一二两三四五六七八九十百千]+)(?:个|段|条)$)"));
                const auto n=namedCount.match(criterion);
                if(n.hasMatch()){
                    const auto count=WholePurpose::shotCount("选"+n.captured(0)+"镜头");if(count.recognized)add(count);
                }
                selected=true;if(choice.value.value("collection")=="current_imported")aggregate=true;
                rootText=right;match=rightMatch;break;
            }
        }
        const auto goal=match.captured("goal");
        const auto source=match.hasMatch()?match.captured(1):sourcePrefix.match(rootText).captured(1);
        const bool structural=match.hasMatch()&&artifact.match(goal).hasMatch()&&!bareTime.match(goal).hasMatch()&&
            !otherArtifact.match(goal).hasMatch()&&!containsAny(goal,{"导出","输出成品"})&&(!source.isEmpty()||visualPredicate.match(rootText).hasMatch()||visualArtifact.match(goal).hasMatch()||selected);
        if(!structural&&!OwnerRoute::wholeForm(rootText))return {};
        if(whole)return {};whole=true;
        if(source.contains("时间线"))timelineOnly=true;
        else if(containsAny(source,{"素材","原片","视频","镜头","画面"}))aggregate=true;
        add(WholePurpose::ok("root",{{"input",source},{"artifact",goal.isEmpty()?text:goal}}));
        if(recognizedCollection&&match.hasMatch()&&!match.captured("importedCount").isEmpty()){
            const auto rawCount=match.captured("importedCount");bool numeric=false;
            int n=rawCount.toInt(&numeric);if(!numeric)n=LegacyGrammar::chineseInteger(rawCount);
            if(n<1||!SourceUnderstandingPlanProof::boundedSourceCount(n))return {};
            ast.values["importedSourceCount"]=n;
            ast.values["coverage"]="each";
        }
        const auto inlineTime=WholePurpose::inlineTotal(goal);
        if(inlineTime.recognized)add(inlineTime);
    }
    if(!whole&&!(selected&&placed))return {};
    if(aggregate&&timelineOnly)return {Source::None,ast.nodes,{},true};
    if(!ast.finish())return {Source::None,ast.nodes,{},true};
    if(!whole)ast.values["placementOnly"]=true;
    return {timelineOnly?Source::CurrentTimeline:aggregate?Source::CurrentImported:Source::Implicit,ast.nodes,ast.values,false};
}
// Additive, deliberately disabled-by-default current-bin artifact grammar.
// A brief describes taste; it supplies no authority to find new files,
// modify sound/text/format or run additional operations.
// Shared deny-only guard for unparsed executable controls in a visual
// artifact noun. The existing empty-creative route keeps the exact pattern.
inline bool visualArtifactDenied(const QString&artifact){
    static const QRegularExpression denied(QStringLiteral(
        R"rx((?:文件夹|路径|硬盘|桌面|网盘|网址|联网|外部|其他项目|另一个项目|跨项目|所有项目|选中|所选|当前片段|第[0-9零〇一二两三四五六七八九十]+(?:个|段|条)|之前|上次|刚才|如果|假设|等我|待我|明天|下次|以后|未来|暂时|先别|删除|删掉|清空|移除|替换|静音|降低|调高|下载|上传|发布|发送|导出|输出|尺寸|分辨率|帧率|FPS|fps|横屏|竖屏|比例|字幕|文字|旁白|配音|文案|口播|对白|台词|原话|听写|配乐|音乐|音效|原声|声音|音轨|混音|转场|淡入|淡出|倍速|变速|速度|截取|裁剪|缩短|修改|新增|添加|加入|保留|不(?:要|用|需|必)|禁止|别))rx"));
    return denied.match(artifact).hasMatch();
}
inline bool emptyCreativeEnabled(){return qEnvironmentVariableIntValue("ANTCUT_EMPTY_CREATIVE_V2_ENABLE")==1;}
inline Purpose emptyCreativePurpose(const QString&prompt){
    if(!emptyCreativeEnabled())return {};
    using A=ClauseCertificate::Act;
    const auto turn=ClauseCertificate::classify(prompt);if(!turn.complete)return {};
    static const QRegularExpression root(QStringLiteral(
        R"rx(^(?:(?:请(?:你|您)?|帮我|替我|给我|麻烦(?:你|您)?|现在|直接|我想要|我想)\s*)*(?:(?:用|把|将|拿|利用)(?:(?:本项目|当前项目|本工程|当前工程)(?:里|中|的)?)?(?:已经导入|已导入|当前|现有|已有|这些|这批|手头|全部|所有)*(?:的)?(?:素材|原片|视频素材|镜头|画面|视频)(?:来|一起)?\s*)?(?:剪(?:辑)?|做|制作|编排|组合|拼接|串联|生成)(?<result>出|成|为)?\s*(?<classifier>一(?:条|部|段|支|个)|1(?:条|部|段|支|个)|条|部|支|个)?\s*(?<artifact>[\p{L}\p{N}\s.·-]{0,70}(?:短片|电影|影片|视频|影像|vlog|film|movie|video))$)rx"),
        QRegularExpression::CaseInsensitiveOption);

    static const QRegularExpression brief(QStringLiteral(
        R"rx(^(?:整体|整片|成片|氛围|观感|节奏|叙事|故事|情绪|感觉|重点|主题|开场|开头|结尾|收尾|画面|呈现|传达|展现|突出|体现|围绕|讲述|讲好|让(?:人|观众)|希望|想要|有|像)[\p{L}\p{N}\s、·.-]{1,80}$)rx"));
    static const QRegularExpression excluded(QStringLiteral(
        R"rx(^(?:不要|不用|别用|不使用)(?:使用|采用|用)?(?:素材|原片|视频)?[「“"](?<label>[^」”"\r\n]{1,100})[」”"](?:素材|原片|视频)?$)rx"));
    static const QRegularExpression negativeNew(QStringLiteral(
        R"rx(^(?:不要|不用|无需|不必|禁止|别|不)(?:再)?(?:新增|添加|加上|加入|加|生成|制作)(?:任何|额外|新的)?(?:文字|声音|文本|字幕|音乐|背景音乐|配乐|音效|旁白|配音|转场|贴纸)(?:[、和及与或](?:任何|额外|新的)?(?:文字|声音|文本|字幕|音乐|背景音乐|配乐|音效|旁白|配音|转场|贴纸))*$)rx"));
    static const QRegularExpression keepSound(QStringLiteral(R"rx(^(?:保留|保持)(?:素材|原片|视频)?(?:原声|原音)(?:不变|原样)?$)rx"));
    WholePurpose::Accumulator ast;BinGeometryOwner::Geometry geometry;bool artifact=false,groupNegative=false;qsizetype previousEnd=0;
    QJsonArray exclusions;
    for(const auto &span:turn.spans){
        const auto text=ClauseCertificate::speechHead(ClauseCertificate::masked(prompt,span));
        const auto raw=ClauseCertificate::speechHead(ClauseCertificate::text(prompt,span));
        const auto add=[&](const WholePurpose::Part&p){ast.add(p,span.start,span.length);};
        const bool continuation=groupNegative&&QRegularExpression(QStringLiteral("^[\\s，,]+$")).match(prompt.mid(previousEnd,span.start-previousEnd)).hasMatch();
        previousEnd=span.start+span.length;groupNegative=false;
        if(span.act==A::Deferred||span.act==A::QueryNow||span.act==A::GlobalHold)return artifact?Purpose{Source::None,ast.nodes,{},true}:Purpose{};
        QJsonObject inlineGeometry;
        const auto scopedRoot=!artifact&&text==raw?geometry.stripInline(text,inlineGeometry):text;
        const auto r=root.match(scopedRoot);
        if(r.hasMatch()&&!artifact&&span.act!=A::LocalHold&&span.act!=A::Topic&&text==raw&&
           !visualArtifactDenied(r.captured("artifact"))&&
           (!r.captured("result").isEmpty()||!r.captured("classifier").isEmpty()||r.captured("artifact")!="视频")){
            artifact=true;add(WholePurpose::ok("visualArtifact",{{"artifact",r.captured("artifact")}}));
            if(!inlineGeometry.isEmpty())add(WholePurpose::ok("outputGeometry",inlineGeometry));
            const auto t=WholePurpose::inlineTotal(r.captured("artifact"));if(t.recognized)add(t);
            continue;
        }
        if(!artifact)return {};
        QJsonObject geometryPart;
        if(raw==text&&geometry.absorb(text,geometryPart)){add(WholePurpose::ok("outputGeometry",geometryPart));continue;}
        if(foreignRestriction(text)){add(WholePurpose::ok("sourceProtection",{{"text",text}}));continue;}
        if(foreignActiveSource(raw))return {Source::None,ast.nodes,{},true};
        const auto ex=excluded.match(raw);
        if(ex.hasMatch()){
            const auto label=ex.captured("label");
            if(label.contains('/')||label.contains(QChar(92))||label.contains(QChar(0))||exclusions.contains(label))return {Source::None,ast.nodes,{},true};
            exclusions.append(label);add(WholePurpose::ok("excludeImportedLabel",{{"label",label}}));continue;
        }
        if(OwnerRoute::noExport(text)){add(WholePurpose::ok("noExport"));continue;}
        if(negativeNew.match(text).hasMatch()){add(WholePurpose::ok("noNewVisualOrSound",{{"text",text}}));groupNegative=true;continue;}
        const auto n=WholePurpose::noAddition(text,continuation);
        if(n.recognized){if(!n.valid)return {Source::None,ast.nodes,{},true};add(n);groupNegative=true;continue;}
        if(keepSound.match(text).hasMatch()){
            add(WholePurpose::ok("sourceGainProtection"));continue;
        }
        const auto t=WholePurpose::duration(text);
        if(t.recognized){if(!t.valid||t.value.value("domain")!="total")return {Source::None,ast.nodes,{},true};add(t);continue;}
        const auto c=WholePurpose::shotCount(text);
        if(c.recognized){if(!c.valid||c.value.value("domain")!="shot"||c.value.value("semanticReview").toBool())return {Source::None,ast.nodes,{},true};add(c);continue;}
        if(span.act==A::LocalHold||visualArtifactDenied(text)||raw!=text||
           !brief.match(text).hasMatch())return {Source::None,ast.nodes,{},true};
        add(WholePurpose::ok("descriptiveBrief",{{"text",text}}));
    }
    if(!artifact||!ast.finish())return {};
    if(geometry.mentioned){
        const auto result=geometry.result();
        if(result.isEmpty())return {Source::None,ast.nodes,{},true};
        ast.values["binGeometry"]=result;
    }
    ast.values["emptyCreativeV2"]=true;ast.values["noExport"]=true;
    // The only native write is an assembly with original default source
    // gain. No implicit additions even if owner did not say "no".
    auto protections=ast.values.value("noAdditions").toArray();
    for(const QString&f:QStringList{"forbidNewMusic","forbidNewVoice","forbidNewCaption","forbidNewTransition","forbidNewEffect","forbidNewSticker"})
        if(!protections.contains(f))protections.append(f);
    ast.values["noAdditions"]=protections;
    if(!exclusions.isEmpty())ast.values["excludedLabels"]=exclusions;
    return {Source::CurrentImported,ast.nodes,ast.values,false};
}
// A direct editing imperative with no format, length or style constraints.
// Only the locked first-cut route can bind it to an empty project below.
inline bool briefFirstCut(const QString &prompt) {
    static const QRegularExpression direct(QStringLiteral(
        R"(^(?:请|麻烦你)?(?:帮我|给我|替我)?(?:把这些素材|把这些视频|把素材)?(?:剪辑|剪)(?:一下|一版|一条|个片子)[。！!]?$)"));
    return direct.match(prompt.trimmed()).hasMatch();
}
inline Purpose purpose(const QString&prompt){
    if (briefFirstCut(prompt)) return purposeV1(QStringLiteral("剪一条短片"));
    const auto v1=purposeV1(prompt);
    const auto v2=emptyCreativePurpose(prompt);
    if(v2.valid()&&v2.constraints.value("binGeometry").isObject())return v2;
    if(v1.valid())return v1;
    // A stronger complete grammar can consume formerly unsupported
    // descriptive/no-add clauses, never bypass incomplete constraints.
    return v2.valid()?v2:v1.malformed?v1:v2;
}
// Independent opt-in route: only the existing completely parsed whole
// visual AST can grant the current empty bin. No generic model classification,
// source locator guess or broad lexical match may create this authority.
inline bool recognizedWholeRouteEnabled(){
    return SourceUnderstandingPlanProof::enabled()&&
        qEnvironmentVariableIntValue("ANTCUT_RECOGNIZED_WHOLE_VISUAL_ROUTE_ENABLE")==1;
}
inline bool recognizedWholeAttemptSyntax(const QString&prompt){
    const auto turn=ClauseCertificate::classify(prompt);
    if(!turn.complete)return false;
    using A=ClauseCertificate::Act;
    for(const auto &span:turn.spans){
        if(span.act!=A::EditNow&&span.act!=A::Unknown)continue;
        const auto raw=ClauseCertificate::text(prompt,span);
        if(raw!=ClauseCertificate::masked(prompt,span))continue;
        const auto a=purposeV1(raw,true),b=emptyCreativePurpose(raw);
        // Deny/clarification detection only. A single valid root still
        // cannot grant anything unless the full-turn proof below succeeds.
        // A quantified imported-video collection is also an explicit
        // whole-bin attempt. Reserve it even when the following geometry,
        // sequence or trim clause is unsupported by the recognition planner.
        // This is a deny latch, never positive write authority.
        static const QRegularExpression quantifiedRoot(QStringLiteral(
            R"rx(^(?:(?:请|帮我|替我|给我|直接|现在)\s*)*(?:把|将|用|使用)(?:(?:本项目|当前项目)(?:里|中|的)?)?(?:已|已经)?导入(?:的)?[0-9零〇一二两三四五六七八九十百]+(?:个|段|条)(?:视频(?:素材)?|原片|素材)(?:一起)?(?:剪辑?|制作|做|编排|组合|拼接)(?:成|为|出)(?:一(?:条|部|段|支|个)|1(?:条|部|段|支|个))[^，。；！？?!\n]{1,75}(?:短片|视频|影片|电影|影像|成片|混剪)$)rx"));
        if(OwnerRoute::wholeForm(raw)||quantifiedRoot.match(ClauseCertificate::speechHead(raw)).hasMatch())return true;
        for(const auto &parsed:{a,b})for(auto v:parsed.parts){
            const auto kind=v.toObject().value("kind");
            if(kind=="root"||kind=="visualArtifact")return true;
        }
    }
    return false;
}
inline bool recognizedWholeAttempt(const QString&prompt){
    return recognizedWholeRouteEnabled()&&recognizedWholeAttemptSyntax(prompt);
}
inline bool recognizedWholeDraft(const QJsonObject&doc){
    const auto emptyArray=[](const QJsonValue&v){return v.isUndefined()||v.isNull()||(v.isArray()&&v.toArray().isEmpty());};
    const auto emptyObject=[](const QJsonValue&v){return v.isUndefined()||v.isNull()||(v.isObject()&&v.toObject().isEmpty());};
    return doc.value("clips").isArray()&&doc.value("clips").toArray().isEmpty()&&
        emptyArray(doc.value("markers"))&&emptyArray(doc.value("exportSegments"))&&emptyObject(doc.value("workRange"))&&
        (!doc.contains("internalTimelineDraft")||doc.value("internalTimelineDraft").isNull()||doc.value("internalTimelineDraft")==false);
}
inline Purpose recognizedWholePurposeSyntax(const QString&prompt){
    if(!recognizedWholeAttemptSyntax(prompt)||foreignActiveSource(prompt))return {};
    const auto v1=purposeV1(prompt,true),v2=emptyCreativePurpose(prompt);
    // Prefer V2's stricter artifact and negative clauses when it consumes
    // the whole turn. V1 remains a source of fully parsed descriptive
    // whole goals, with independently enforceable trim / coverage bounds.
    for(auto parsed:{v2,v1}){
        if(!parsed.valid()||parsed.source==Source::CurrentTimeline||parsed.parts.isEmpty())continue;
        QSet<QString> allowed{"emptyCreativeV2","noExport","noAdditions","excludedLabels","totalDuration","shotCount",
            "shotDuration","sourceDuration","coverage","perSourceCount","importedSourceCount","headTrim","orderPolicy","sourceOrdinals"};
        bool safe=true,goalCriterion=false;int roots=0;
        // Only the V1 relational root supplies this broad observable goal,
        // and its original AST stays intact. No required fact/target or
        // precise semantic slot is ever downgraded into a taste adjective.
        for(auto v:parsed.parts)goalCriterion|=v.toObject().value("kind")=="rootCriterion";
        if(goalCriterion){
            allowed.insert("observableProperty");allowed.insert("semanticReview");
        }
        for(auto it=parsed.constraints.begin();it!=parsed.constraints.end();++it)
            safe&=allowed.contains(it.key());
        for(auto v:parsed.parts){
            const auto part=v.toObject(),value=part.value("value").toObject();
            const auto kind=part.value("kind").toString();
            if(kind=="root"||kind=="visualArtifact"){
                ++roots;
                // V1 permits generic artifact nouns and implicit actions;
                // accept only a positively stated visual result. Reject
                // embedded independent additions/format/export requests.
                const auto artifact=value.value("artifact").toString();
                static const QRegularExpression visual(QStringLiteral(
                    R"rx((?:短片|成片|影片|视频|片子|电影|影像|宣传片|旅行片|纪录片|混剪|vlog|film|movie|video)$)rx"),QRegularExpression::CaseInsensitiveOption);
                static const QRegularExpression independent(QStringLiteral(
                    R"rx((?:配乐|音乐|配音|旁白|字幕|文字|音效|转场|贴纸|原声|原音|音轨|导出|输出|发布|发送|上传|删除|裁剪|缩短|改动|添加|新增|加入|尺寸|分辨率|帧率|横屏|竖屏|比例|倍速|变速|文件|路径|其他项目|外部|选中|当前片段))rx"));
                const auto input=value.value("input").toString();
                safe&=visual.match(artifact).hasMatch()&&!independent.match(artifact).hasMatch()&&
                    !input.contains("时间线");
            }else{
                const QSet<QString> safeParts{"descriptiveBrief","brief","sourceProtection","noExport","forbid",
                    "noNewVisualOrSound","sourceGainProtection","excludeImportedLabel","duration","count","headTrim","order","sequence"};
                // V1 semantic slots, source selection and ordering are not
                // reinterpreted as vague taste. No unverified factual
                // requirement may be silently removed from the AST.
                if(kind=="order"&&value.value("policy")=="timeline")safe=false;
                if(kind=="sequence"&&value.value("type")!="sourceOrdinal")safe=false;
                safe&=(safeParts.contains(kind)&&!value.value("semanticReview").toBool())||
                    (kind=="completion"&&value.value("mode")=="draft")||
                    (kind=="rootCriterion"&&goalCriterion&&value.value("semanticReview")==true&&
                        !value.value("criterion").toString().isEmpty()&&
                        value.value("criterion")==parsed.constraints.value("observableProperty"));
            }
        }
        if(!safe||roots!=1)continue;
        parsed.source=Source::CurrentImported;
        parsed.constraints["emptyCreativeV2"]=true;
        parsed.constraints["noExport"]=true;
        auto noAdd=parsed.constraints.value("noAdditions").toArray();
        for(const QString&f:QStringList{"forbidNewMusic","forbidNewVoice","forbidNewCaption","forbidNewTransition","forbidNewEffect","forbidNewSticker"})
            if(!noAdd.contains(f))noAdd.append(f);
        parsed.constraints["noAdditions"]=noAdd;
        if(goalCriterion)parsed.constraints["creativeGoalOnly"]=true;
        // Route identity belongs to the AST hash, not provider data.
        parsed.parts.append(QJsonObject{{"kind","recognizedWholeVisualRoute"},{"value",QJsonObject{{"version",1}}}});
        return parsed;
    }
    return {};
}
inline Purpose recognizedWholePurpose(const QString&prompt){
    return recognizedWholeRouteEnabled()?recognizedWholePurposeSyntax(prompt):Purpose{};
}
inline QJsonObject recognizedWholeMarker(const QJsonObject&owner,const QJsonObject&doc){
    if(!recognizedWholeDraft(doc)||!recognizedWholePurpose(owner.value("text").toString()).valid()||
       owner.value("role")!="user"||owner.value("id").toString().isEmpty()||doc.value("id").toString().isEmpty())return {};
    return {{"version",1},{"project",doc.value("id")},{"turn",owner.value("id")},
        {"promptHash",ScopeEvidence::promptHash(owner.value("text").toString())},{"semanticHash",ScopeEvidence::semanticHash(doc)}};
}
// Disabled until dedicated planner+independent reviewer host integration
// has been qualified. Marked owners must never fall through to raw planning.
inline bool recognizedSemanticRouteEnabled(){
    // Isolated native qualification only. Never implied by Standard or
    // the ordinary recognized whole-route flag.
    return qEnvironmentVariableIntValue("ANTCUT_RECOGNIZED_CREATIVE_NATIVE_QUALIFICATION_ENABLE")==1&&
        qEnvironmentVariableIntValue("ANTCUT_RECOGNIZED_CREATIVE_TRANSPORT_ENABLE")==1&&recognizedWholeRouteEnabled();
}
inline bool recognizedSemanticAttempt(const QString&raw){
    const auto parsed=purposeV1(raw,true);
    for(auto v:parsed.parts)if(v.toObject().value("kind")=="semanticSlots")return true;
    // Deny-only reservation independent of successful whole AST parsing:
    // an individually recognized semantic-slot clause may coexist with a
    // malformed/unsupported/governed root. It cannot mint draft authority.
    const auto turn=ClauseCertificate::classify(raw);
    for(const auto&span:turn.spans){
        const auto text=ClauseCertificate::speechHead(ClauseCertificate::masked(raw,span));
        if(WholePurpose::semanticSlots(text).recognized)return true;
    }
    return false;
}
// Shared local owner structure. No model-supplied clause classification.
struct DelegatedPurpose {
    Purpose whole,parsed;
    QJsonArray cells;
    QString goal;
    explicit operator bool()const{return whole.valid()&&parsed.valid()&&!cells.isEmpty()&&!goal.isEmpty();}
};
inline bool delegatedRouteEnabled(){
    return recognizedSemanticRouteEnabled()&&qEnvironmentVariableIntValue("ANTCUT_RECOGNIZED_CREATIVE_DELEGATION_ENABLE")==1;
}
inline DelegatedPurpose delegatedPurpose(const QString&raw){
    // Existing complete precise and slot routes are prior owners.
    if(recognizedWholePurpose(raw).valid()||recognizedSemanticAttempt(raw)||foreignActiveSource(raw))return {};
    const auto turn=ClauseCertificate::classify(raw);if(!turn.complete)return {};
    using A=ClauseCertificate::Act;
    QStringList remainder;QJsonArray cells;QSet<QString> delegated;
    for(const auto&span:turn.spans){
        const auto text=ClauseCertificate::text(raw,span);
        if(text!=ClauseCertificate::masked(raw,span)||span.act==A::GlobalHold||span.act==A::QueryNow||span.act==A::Deferred)return {};
        const auto d=CreativeOwnerDelegation::delegation(text);
        if(d.isEmpty()){remainder.append(text);continue;}
        if(remainder.isEmpty()||span.act==A::LocalHold||span.act==A::Topic)return {};
        QStringList ordered(d.begin(),d.end());std::sort(ordered.begin(),ordered.end());
        for(const auto&field:ordered){
            if(delegated.contains(field))return {};
            delegated.insert(field);
            cells.append(QJsonObject{{"field",field},{"start",qint64(span.start)},{"length",qint64(span.length)}});
        }
    }
    if(delegated.isEmpty()||remainder.isEmpty())return {};
    const auto core=remainder.join(QStringLiteral("，"));
    // The independently parsed nondelegated clauses MUST express current
    // imported source and a current visual composition root. No implicit
    // media access or unsupported semantic constraint is permitted.
    const auto parsed=purposeV1(core,true),whole=recognizedWholePurpose(core);
    if(!parsed.valid()||parsed.source!=Source::CurrentImported||!whole.valid()||
       whole.constraints.contains("creativeGoalOnly")||whole.constraints.contains("excludedLabels"))return {};
    QString goal;int roots=0;
    for(auto v:parsed.parts){
        const auto part=v.toObject();if(part.value("kind")!="root")continue;
        const auto value=part.value("value").toObject();
        const auto input=value.value("input").toString();
        // Scope grammar already parsed the source object. Require an
        // explicitly current/imported collection, not a bare "视频".
        static const QRegularExpression current(QStringLiteral("本项目|本工程|当前|现有|已有|已导入|这些|这批|手头|全部|所有"));
        if(!current.match(input).hasMatch()||input.contains("时间线"))return {};
        ++roots;goal=value.value("artifact").toString();
    }
    if(roots!=1||goal.isEmpty())return {};
    const auto spec=whole.constraints;
    for(auto it=parsed.constraints.constBegin();it!=parsed.constraints.constEnd();++it){
        if(it.key()=="noAdditions"){
            for(auto f:it.value().toArray())if(!spec.value("noAdditions").toArray().contains(f))return {};
        }else if(spec.value(it.key())!=it.value())return {};
    }
    if((delegated.contains("count")&&(spec.contains("shotCount")||spec.contains("perSourceCount")))||
       (delegated.contains("duration")&&(spec.contains("totalDuration")||spec.contains("shotDuration")||spec.contains("sourceDuration")))||
       (delegated.contains("order")&&(spec.contains("orderPolicy")||spec.contains("sourceOrdinals")))||
       (delegated.contains("selection")&&(spec.contains("coverage")||spec.contains("sourceOrdinals"))))return {};
    return {whole,parsed,cells,goal};
}
// The same existing minimal brief field; no second interpretation request.
// Preserve all locally authorized descriptive goal clauses and only locally
// named discretionary fields. A model cannot add delegated/native rights.
inline QJsonObject delegatedBrief(const DelegatedPurpose&d){
    if(!d)return {};
    QStringList goals{d.goal},fields;
    for(auto v:d.parsed.parts){
        const auto row=v.toObject();
        if(row.value("kind")=="brief"||row.value("kind")=="descriptiveBrief"){
            const auto text=row.value("value").toObject().value("text").toString();
            if(text.isEmpty())return {};
            goals.append(text);
        }
    }
    const QHash<QString,QString> names{{"selection","选材"},{"order","镜头顺序"},{"count","镜头数量"},{"duration","时长"},{"pacing","节奏"}};
    for(auto v:d.cells){
        const auto field=v.toObject().value("field").toString();
        if(!names.contains(field))return {};fields.append(names.value(field));
    }
    goals.append(QStringLiteral("在硬性要求内自行决定：")+fields.join(QStringLiteral("、")));
    return {{"version",1},{"goal",goals.join(QStringLiteral("；"))},{"slots",QJsonArray{}},{"before",QJsonArray{}}};
}
// Pure ordinary aesthetic AST. This is shared by qualification and native
// owner revalidation; it does not grant source permission.
struct OrdinaryWholePurpose {
    Purpose exact,whole;
    QJsonObject brief;
    explicit operator bool()const{return exact.valid()&&whole.valid()&&!brief.isEmpty();}
};
// Same quantitative deny-only check shared by the existing aesthetic
// root and the separate slot root. A typed clause remains independently
// enforceable; quantities embedded in a result noun are not a brief.
inline bool visualArtifactHasHardQuantity(const QString&artifact){
    static const QRegularExpression quantity(QStringLiteral(
        R"rx((?:[0-9０-９零〇一二两三四五六七八九十百千半]+(?:[.．][0-9０-９]+)?)(?:\s*)(?:秒|分钟|小时|个镜头|段镜头|个片段|段片段|倍速|帧|像素|%)|(?:每个|每段|每条|全部|所有|仅用|只用|第一|最后)(?:素材|原片|镜头|视频|片段))rx"));
    return quantity.match(artifact).hasMatch();
}
inline OrdinaryWholePurpose ordinaryWholePurpose(const QString&raw){
    if(raw.trimmed().isEmpty()||raw.size()>1024||foreignActiveSource(raw))return {};
    const auto turn=ClauseCertificate::classify(raw);
    if(!turn.complete)return {};
    using A=ClauseCertificate::Act;
    // A typed UI click binds source authority, never overrides speech acts.
    // Deny all literal-bearing spans (even if quote would be ignored by
    // existing parsers). The CJK title pair can be disabled globally.
    if(raw.contains(u'《')||raw.contains(u'》'))return {};
    for(const auto&span:turn.spans)
        if(ClauseCertificate::text(raw,span)!=ClauseCertificate::masked(raw,span)||
           span.act==A::QueryNow||span.act==A::Deferred||span.act==A::GlobalHold)return {};
    const auto exact=purposeV1(raw,true),whole=recognizedWholePurposeSyntax(raw);
    // One fully consumed active positive root, no implicit hard constraints.
    // Source-less positive roots are valid here only after explicit native
    // scope action. No new words or model classification mint authority.
    if(!exact.valid()||exact.source==Source::CurrentTimeline||
       !whole.valid()||whole.constraints.contains("creativeGoalOnly")||whole.constraints.contains("excludedLabels")||
       recognizedSemanticAttempt(raw))return {};
    // Conservative deny-only guard: the root/brief is an aesthetic goal,
    // not a container for mechanically enforceable but unparsed numbers,
    // source locators, independent operations or required factual predicates.
    // Prefer clarification over silently turning such text into taste.

    static const QRegularExpression independentGoal(QStringLiteral(
        R"rx((?:必须|一定要|保证|不得|不能|不许|务必|需要包含|需要保留|增加|加上|加入|插入|贴上|配上|换成|替换|删除|移除|剪掉|上传|发送|发布|导出|成品文件|文件夹|分辨率|帧率|人声|画外音|背景音乐|文字|字幕|旁白|配音|转场|音轨|特效|贴纸|其他项目|所选素材|选中素材))rx"));
    QStringList goals;
    int roots=0;
    const QSet<QString> allowed{"root","brief","descriptiveBrief","sourceProtection","noExport","forbid","noNewVisualOrSound",
                               "sourceGainProtection","duration","count","headTrim","order","sequence","completion"};
    for(auto v:exact.parts){
        const auto part=v.toObject(),value=part.value("value").toObject();const auto kind=part.value("kind").toString();
        if(!allowed.contains(kind))return {};
        if(kind=="root"){
            ++roots;
            const auto goal=value.value("artifact").toString();
            // Inline duration belongs to an exact AST; for this admission
            // pilot require a separate recognized duration clause instead.
            if(goal.isEmpty()||visualArtifactHasHardQuantity(goal)||independentGoal.match(goal).hasMatch())return {};
            goals.prepend(goal);
        }else if(kind=="brief"||kind=="descriptiveBrief"){
            const auto goal=value.value("text").toString();
            if(goal.isEmpty()||visualArtifactHasHardQuantity(goal)||independentGoal.match(goal).hasMatch())return {};
            goals.append(goal);
        }
    }
    if(roots!=1||goals.isEmpty())return {};
    const auto native=whole.constraints;
    // Exact original parsed constraints cannot be lost by the alternate
    // visual parser's normalization.
    for(auto it=exact.constraints.constBegin();it!=exact.constraints.constEnd();++it){
        if(it.key()=="noAdditions"){
            for(auto f:it.value().toArray())if(!native.value("noAdditions").toArray().contains(f))return {};
        }else if(native.value(it.key())!=it.value())return {};
    }
    return {exact,whole,{{"version",1},{"goal",goals.join(QStringLiteral("；"))},{"slots",QJsonArray{}},{"before",QJsonArray{}}}};
}
// Separate, default-OFF UI admission for the existing exact semantic-slot
// grammar. A recognized slot AST is not aesthetic text and cannot fall back
// to that route. This compiles no new source, effect or export authority.
inline bool ordinarySemanticSlotsEnabled(){
    return qEnvironmentVariableIntValue("ANTCUT_ORDINARY_SEMANTIC_SLOTS_ENABLE")==1;
}
inline const QString ordinarySlotGoalKind="semantic_slots_v1";
inline bool ordinarySlotAttempt(const QString&raw){
    if(recognizedSemanticAttempt(raw))return true;
    if(!ordinarySemanticSlotsEnabled())return false;
    const auto turn=ClauseCertificate::classify(raw);
    for(const auto&span:turn.spans)
        if(WholePurpose::orderedSemanticSlots(ClauseCertificate::masked(raw,span)).recognized)return true;
    return false;
}
inline OrdinaryWholePurpose ordinarySemanticSlotPurpose(const QString&raw){
    if(!ordinarySemanticSlotsEnabled()||raw.trimmed().isEmpty()||raw.size()>1024||foreignActiveSource(raw))return {};
    const auto turn=ClauseCertificate::classify(raw);
    if(!turn.complete||raw.contains(u'《')||raw.contains(u'》'))return {};
    using A=ClauseCertificate::Act;
    for(const auto&span:turn.spans)
        if(ClauseCertificate::text(raw,span)!=ClauseCertificate::masked(raw,span)||
           span.act==A::QueryNow||span.act==A::Deferred||span.act==A::GlobalHold)return {};
    const auto exact=purposeV1(raw,true,true);
    if(!exact.valid()||(exact.source!=Source::CurrentImported&&exact.source!=Source::Implicit)||
       exact.constraints.value("semanticReview")!=true||exact.constraints.value("noExport")!=true||
       !exact.constraints.value("semanticSlots").isArray())return {};
    // Same narrow vocabulary of AST node types as the existing semantic-slot
    // owner. Every other clause fails closed rather than becoming taste.
    const QSet<QString> allowed{"root","semanticSlots","slotFirst","slotLast","slotEdge","duration","count",
        "noExport","completion","forbid","sourceProtection","noNewVisualOrSound","sourceGainProtection",
        "headTrim","order","sequence"};
    static const QRegularExpression visual(QStringLiteral(R"rx((?:短片|成片|影片|视频|片子|电影|影像|vlog|film|movie|video)$)rx"),QRegularExpression::CaseInsensitiveOption);
    // Deny unsupported controls in the result noun, never in separately
    // consumed no-new/component/length AST clauses.
    static const QRegularExpression unsupported(QStringLiteral(R"rx((?:音乐|配乐|旁白|配音|字幕|文字|音效|转场|贴纸|原声|原音|音轨|导出|输出|发布|发送|上传|删除|裁剪|缩短|改动|添加|新增|加入|尺寸|分辨率|帧率|横屏|竖屏|比例|倍速|变速|文件|路径|秒|分钟|小时|个镜头|段片段|音量|增益|响度|降噪|混响|消音|加速|减速|快放|慢放|倒放|调色|特效|文本|人声|画外音|画幅|裁切|缩放))rx"));
    int roots=0;QString goal;
    for(auto v:exact.parts){
        const auto part=v.toObject(),value=part.value("value").toObject();
        const auto kind=part.value("kind").toString();
        if(!allowed.contains(kind))return {};
        if(kind=="root"){
            ++roots;goal=value.value("artifact").toString();
            if(!visual.match(goal).hasMatch()||visualArtifactDenied(goal)||visualArtifactHasHardQuantity(goal)||
               unsupported.match(goal).hasMatch())return {};
        }
        if(kind=="completion"&&value.value("mode")!="draft")return {};
        if((kind=="duration"||kind=="count"||kind=="sequence")&&value.value("semanticReview")==true)return {};
        if(kind=="sequence"&&value.value("type")!="sourceOrdinal")return {};
        if(kind=="order"&&value.value("policy")=="timeline")return {};
    }
    if(roots!=1)return {};
    auto whole=exact;
    whole.source=Source::CurrentImported; // only the native held UI inventory authorizes this
    auto&native=whole.constraints;
    for(auto k:{"semanticSlots","slotBefore","slotOrder","semanticReview"})native.remove(k);
    native["emptyCreativeV2"]=true;native["noExport"]=true;
    auto flags=native.value("noAdditions").toArray();
    for(auto k:{"forbidNewMusic","forbidNewVoice","forbidNewCaption","forbidNewTransition","forbidNewEffect","forbidNewSticker"})
        if(!flags.contains(k))flags.append(k);
    native["noAdditions"]=flags;
    // The slot parser accepts noun phrases. Do not allow control/order/time
    // syntax captured as a label to silently lose an unparsed hard clause.
    static const QRegularExpression capturedControl(QStringLiteral(R"rx((?:^\s*(?:按|按照|依照|根据|从|用|把|将|先|再|最后|分别)|顺序|先后|之前|之后|前面|后面|各自|每个|每段|必须|一定要|不得|禁止|不要|不许|任何|其他项目|外部|所选素材|选中素材|添加|新增|加入|删除|移除|导出|发布|上传|字幕|配乐|旁白|音轨|转场|秒|分钟|小时|倍速|帧率|第[0-9零〇一二两三四五六七八九十]+(?:个|段|条)))rx"));
    QJsonArray slotRows;
    const auto intersect=[](const QJsonObject&b,qint64&lo,qint64&hi){
        if(b.isEmpty())return true;
        if(!b.contains("minMs")||!b.contains("maxMs"))return false;
        lo=qMax(lo,b.value("minMs").toInteger(-1));hi=qMin(hi,b.value("maxMs").toInteger(-1));
        return lo<=hi;
    };
    qint64 totalMin=0,totalMax=0;
    for(auto v:exact.constraints.value("semanticSlots").toArray()){
        const auto row=v.toObject(),d=row.value("duration").toObject();
        const auto label=row.value("label").toString();
        if(label.trimmed().isEmpty()||capturedControl.match(label).hasMatch()||
           (row.value("domain")!="source"&&row.value("domain")!="shot"))return {};
        qint64 lo=d.value("minMs").toInteger(-1),hi=d.value("maxMs").toInteger(-1);
        // Both clocks are unit-speed. Tighten rather than discard global
        // or per-slot bounds; check their intersection before requesting.
        if(lo<250||hi<lo||hi>30000||
           !intersect(native.value("sourceDuration").toObject(),lo,hi)||
           !intersect(native.value("shotDuration").toObject(),lo,hi))return {};
        slotRows.append(QJsonObject{{"slot",row.value("id")},{"predicate",label},
              {"duration",QJsonObject{{"min",lo},{"max",hi}}}});
        totalMin+=lo;totalMax+=hi;
    }
    if(slotRows.size()<2||slotRows.size()>8||totalMin>120000||
       !intersect(native.value("totalDuration").toObject(),totalMin,totalMax))return {};
    // K::closedHardSpec and K::briefValid run after the actual held inventory
    // is rechecked. The AST, not a model, supplies all durations and edges.
    return {exact,whole,{{"version",1},{"goal",goal},{"slots",slotRows},{"before",exact.constraints.value("slotBefore").toArray()}}};
}
inline OrdinaryWholePurpose ordinaryUiGoal(const QString&raw){
    if(ordinarySlotAttempt(raw))return ordinarySemanticSlotPurpose(raw);
    return ordinaryWholePurpose(raw);
}
inline bool ordinarySlotCertificate(const QJsonObject&cert){return cert.value("goalKind")==ordinarySlotGoalKind;}
inline QJsonArray ordinaryDiscretionary(const QJsonObject&native){
    QJsonArray out{QStringLiteral("pacing")};
    if(!native.contains("orderPolicy")&&!native.contains("sourceOrdinals"))out.append("order");
    if(!native.contains("coverage")&&!native.contains("sourceOrdinals"))out.append("selection");
    if(!native.contains("shotCount")&&!native.contains("perSourceCount"))out.append("count");
    if(!native.contains("totalDuration")&&!native.contains("shotDuration")&&!native.contains("sourceDuration")&&!native.contains("headTrim"))out.append("duration");
    return out;
}
inline bool ordinarySubmitEnabled(){
    return qEnvironmentVariableIntValue("ANTCUT_ORDINARY_WHOLE_SUBMIT_ENABLE")==1&&
        qEnvironmentVariableIntValue("ANTCUT_ORDINARY_WHOLE_ADMISSION_ENABLE")==1&&recognizedSemanticRouteEnabled();
}
inline bool ordinaryMode(const QJsonObject&cert){return cert.value("mode")=="ordinary_whole_v1";}
inline bool leaseMode(const QJsonObject&cert){return cert.value("mode")=="delegated_v1"||ordinaryMode(cert);}
inline bool leaseRouteEnabled(const QJsonObject&cert){
    return ordinaryMode(cert)?ordinarySubmitEnabled():cert.value("mode")=="delegated_v1"&&delegatedRouteEnabled();
}
inline const QString ordinaryConsentKey="ordinaryWholeSubmissionConsent";
inline bool ordinaryConsentValid(const QJsonObject&owner,const QJsonObject&cert){
    const auto consent=owner.value(ordinaryConsentKey).toObject();
    const auto route=owner.value("ownerProjectRoute").toObject();
    const auto pid=owner.value("id"),project=cert.value("project");
    const auto raw=owner.value("text").toString();
    const auto digest=[](const QJsonValue&v){return SourceUnderstandingCatalog::fingerprint(v.toString());};
    const bool slotMode=ordinarySlotCertificate(cert);
    if(slotMode){
        if(!ordinarySemanticSlotsEnabled()||consent.value("goalKind")!=ordinarySlotGoalKind||consent.size()!=13)return false;
    }else if(cert.contains("goalKind")||consent.contains("goalKind")||consent.size()!=12)return false;
    return ordinarySubmitEnabled()&&ordinaryMode(cert)&&cert.value("version")==1&&cert.value("state")=="native_submitted"&&
        cert.value("writeAuthority")==true&&!project.toString().isEmpty()&&!pid.toString().isEmpty()&&
        TimelineUnderstandingProjection::integer(cert.value("revision"),0,9007199254740990LL)&&
        digest(cert.value("beforeHash"))&&digest(cert.value("semanticHash"))&&digest(cert.value("ownerHash"))&&
        consent.value("version")==1&&consent.value("action")=="create_draft_with_recognized_facts"&&
        consent.value("project")==project&&consent.value("owner")==pid&&cert.value("owner")==pid&&
        consent.value("revision")==cert.value("revision")&&consent.value("beforeHash")==cert.value("beforeHash")&&
        consent.value("ownerHash")==cert.value("ownerHash")&&cert.value("ownerHash")==ScopeEvidence::promptHash(raw)&&
        consent.value("scopeHash")==cert.value("scopeHash")&&consent.value("routeHash")==cert.value("routeHash")&&
        digest(consent.value("scopeHash"))&&digest(consent.value("routeHash"))&&digest(consent.value("receiptBindingsHash"))&&
        digest(consent.value("descriptorHash"))&&cert.value("descriptorHash")==consent.value("descriptorHash")&&
        consent.value("receiptBindingsHash")==cert.value("receiptBindingsHash")&&consent.value("sourcePolicy")=="current_imported"&&
        cert.value("consentHash")==ScopeEvidence::snapshotHash(consent)&&owner.value("role")=="user"&&
        route.value("version")==1&&route.value("origin")==project&&route.value("target")==project&&route.value("turnId")==pid&&
        route.value("targetRevision")==cert.value("revision")&&route.value("switched")==false&&
        route.value("effectiveHash")==cert.value("ownerHash")&&route.value("rawHash")==cert.value("ownerHash")&&
        !route.contains("contextOperands")&&owner.value("attachments").toArray().isEmpty()&&owner.value("sourcePaths").toArray().isEmpty();
}
inline Purpose semanticPurposeForOwner(const QJsonObject&owner,const QJsonObject&initial){
    const auto c=owner.value("recognizedCreativeOwner").toObject();
    const auto raw=owner.value("text").toString();
    if(!recognizedSemanticRouteEnabled()||c.value("version")!=1||c.value("owner")!=owner.value("id")||
       c.value("project")!=initial.value("id")||c.value("ownerHash")!=ScopeEvidence::promptHash(raw)||
       c.value("semanticHash")!=ScopeEvidence::semanticHash(initial)||!recognizedWholeDraft(initial))return {};
    if(ordinaryMode(c)){
        const auto d=ordinarySlotCertificate(c)?ordinarySemanticSlotPurpose(raw):ordinaryWholePurpose(raw);
        const auto discretionary=ordinarySlotCertificate(c)?QJsonArray{QStringLiteral("pacing")}:ordinaryDiscretionary(c.value("hard").toObject());
        if(!ordinaryConsentValid(owner,c)||!d||c.value("astHash")!=ScopeEvidence::snapshotHash(d.exact.ast())||
           c.value("brief")!=d.brief||c.value("discretionary")!=discretionary)return {};
        auto result=d.whole;
        result.constraints["importedSourceCount"]=c.value("hard").toObject().value("importedSourceCount");
        result.parts.append(QJsonObject{{"kind","recognizedOrdinaryWholeRoute"},{"value",QJsonObject{{"version",1},
            {"ownerCertificateHash",ScopeEvidence::snapshotHash(c)}}}});
        return result;
    }
    if(owner.contains(ordinaryConsentKey))return {};
    if(c.value("mode")=="delegated_v1"){
        if(!delegatedRouteEnabled())return {};
        const auto d=delegatedPurpose(raw);
        if(!d||c.value("astHash")!=ScopeEvidence::snapshotHash(d.parsed.ast())||
           c.value("delegations")!=d.cells||c.value("brief")!=delegatedBrief(d))return {};
        auto result=d.whole;
        result.constraints["importedSourceCount"]=c.value("hard").toObject().value("importedSourceCount");
        result.parts.append(QJsonObject{{"kind","recognizedDelegatedRoute"},{"value",QJsonObject{{"version",1},
            {"ownerCertificateHash",ScopeEvidence::snapshotHash(c)}}}});
        return result;
    }
    if(c.contains("mode"))return {};
    auto parsed=purposeV1(raw,true);
    if(!parsed.valid()||parsed.source!=Source::CurrentImported||parsed.constraints.value("semanticReview")!=true||
       !parsed.constraints.value("semanticSlots").isArray()||c.value("astHash")!=ScopeEvidence::snapshotHash(parsed.ast()))return {};
    for(auto k:{"semanticSlots","slotBefore","slotOrder","semanticReview"})parsed.constraints.remove(k);
    parsed.constraints["emptyCreativeV2"]=true;parsed.constraints["noExport"]=true;
    auto noAdd=parsed.constraints.value("noAdditions").toArray();
    for(auto k:{"forbidNewMusic","forbidNewVoice","forbidNewCaption","forbidNewTransition","forbidNewEffect","forbidNewSticker"})
        if(!noAdd.contains(k))noAdd.append(k);
    parsed.constraints["noAdditions"]=noAdd;
    parsed.constraints["importedSourceCount"]=c.value("hard").toObject().value("importedSourceCount");
    parsed.parts.append(QJsonObject{{"kind","recognizedSemanticRoute"},{"value",QJsonObject{{"version",1},
         {"ownerCertificateHash",ScopeEvidence::snapshotHash(c)}}}});
    return parsed;
}
inline Purpose purposeForOwner(const QJsonObject&owner,const QJsonObject&initial){
    if(owner.contains("recognizedCreativeOwner"))return semanticPurposeForOwner(owner,initial);
    if(owner.contains(ordinaryConsentKey))return {};
    if(!owner.contains("recognizedWholeVisualAtSend"))return purpose(owner.value("text").toString());
    const auto marker=recognizedWholeMarker(owner,initial);
    if(marker.isEmpty()||marker!=owner.value("recognizedWholeVisualAtSend"))return {};
    return recognizedWholePurpose(owner.value("text").toString());
}
inline bool emptyCreative(const QJsonObject&job){
    return job.contains("emptyCreativeV2Required")||
        job.value("providerWholeScopeAtSend").toObject().value("constraints").toObject().contains("emptyCreativeV2");
}
// Accept only locally measured frame facts; an enriched/cached provider
// description cannot be relabeled into a new local-authority record.
inline bool emptyCreativeObservation(const QJsonObject&data,const QJsonArray&ranges){
    if(!NativeVisualEvidence::current(data,ranges)||data.value("audio").isObject())return false;
    const auto source=data.value("source").toString();
    if(source!="Apple Vision · 本地抽帧"&&source!="FFmpeg + SqueezeNet + Tesseract")return false;
    for(auto v:data.value("segments").toArray()){
        const auto provider=v.toObject().value("visualProvider");
        if(!provider.isUndefined()&&!provider.isNull()&&(!provider.isString()||!provider.toString().isEmpty()))return false;
    }
    return true;
}
inline QJsonArray resolveEmptyCreative(const QJsonObject&project,const QJsonObject&proof,const QJsonArray&raw){
    if(raw.size()!=1)return raw;
    auto command=raw.first().toObject();if(command.value("type")!="assembleVideo"||!command.value("segments").isArray())return raw;
    const auto sources=proof.value("sources").toObject();
    QHash<QString,QString> aliases;QSet<QString> ambiguous;
    for(auto v:project.value("assets").toArray()){
        const auto row=v.toObject();const auto aid=row.value("id").toString(),alias=row.value("editRef").toString().toUpper();
        if(!sources.contains(aid)||alias.isEmpty())continue;
        if(aliases.contains(alias))ambiguous.insert(alias);else aliases[alias]=aid;
    }
    QJsonArray segments;for(auto v:command.value("segments").toArray()){
        if(!v.isObject()){segments.append(v);continue;}
        auto shot=v.toObject();const auto id=shot.value("assetId").toString();
        const auto alias=id.toUpper();
        if(!sources.contains(id)&&!ambiguous.contains(alias)&&aliases.contains(alias))shot["assetId"]=aliases.value(alias);
        segments.append(shot);
    }
    // Retain raw command keys exactly; forbidden extras must reach native
    // rejection, not be silently sanitized away by alias handling.
    command["segments"]=segments;return {command};
}
inline bool pending(const QJsonObject&job){return job.value("providerWholeScopeAtSend").isObject();}
inline bool selectedVisual(const QJsonObject&job){
    const auto proof=job.value("providerWholeScopeAtSend").toObject();
    // Presence of a selected-route-specific marker is a denial fence,
    // including malformed/null markers, never a positive grant.
    return proof.contains("selectedStyleHash")||proof.value("constraints").toObject().contains("selectedStyle")||
        job.contains("wholeSelectedStyleRequired")||job.contains("wholeSelectedStyleConfig");
}

// Durable owner configuration, job marker and committed receipts form
// the recovery deny union. An absent certificate cannot fall back to a
// generic planner/review when any of these route witnesses survives.
inline bool selectedVisual(const Store&db,const QJsonObject&job){
    if(selectedVisual(job)||emptyCreative(job))return true;
    const auto pid=job.value("scope").toString(),turn=job.value("messageId").toString(),id=job.value("id").toString();
    if(!pid.isEmpty()&&!turn.isEmpty()){
        const auto owner=db.get("chat/"+pid,turn);if(selectedVisual(owner)||emptyCreative(owner))return true;
    }
    if(!id.isEmpty()&&!db.get("wholeStyleRounds",id).isEmpty())return true;
    // One known current receipt is enough to deny; avoid O(command count)
    // database scans on unrelated or large ordinary jobs.
    const auto commands=job.value("commands").toArray();
    const int index=job.value("index").toInt(-1);
    for(const int n:{0,index-1,index})if(n>=0&&n<commands.size()){
        const auto step=commands.at(n).toObject().value("stepId").toString();
        if(!id.isEmpty()&&!step.isEmpty()&&!db.get("wholeStyleWriteReceipts",id+"/"+step).isEmpty())return true;
    }
    return false;
}
inline bool guardedVisual(const QJsonObject&job){return selectedVisual(job)||emptyCreative(job);}
inline bool guardedVisual(const Store&db,const QJsonObject&job){
    return selectedVisual(db,job);
}
inline QJsonObject primaryDocument(const QJsonObject&doc){
    auto copy=doc;QJsonArray rows;for(const auto&row:WholePurpose::actualPrimaryRows(doc))rows.append(row);
    copy["clips"]=rows;return copy;
}
inline QJsonObject primarySourceRanges(const QJsonObject&doc){return Edit::videoSourceRanges(primaryDocument(doc));}
inline QString pictureHash(const QJsonObject&doc){
    QJsonArray picture;
    for(auto v:doc.value("clips").toArray())if(v.toObject().value("track")=="video")picture.append(v);
    return ScopeEvidence::snapshotHash(QJsonObject{{"picture",picture}});
}
// Re-bind prior actual observed bytes as a restrictive witness only.
// Retry always creates a new certificate, and its own source identify
// worker must independently produce the same bytes before reuse/egress.
inline QJsonObject retryObservedDigests(const QJsonObject&prior,const QJsonObject&previous){
    QJsonObject result;
    const auto scope=prior.value("sources").toObject();
    for(auto v:previous.value("analysis").toArray()){
        const auto row=v.toObject();const auto aid=row.value("assetId").toString();
        if(!scope.contains(aid)||result.contains(aid)||!ProviderRebuild::record(prior,row))return {};
        result[aid]=row.value("contentId");
    }
    return !result.isEmpty()&&result.size()==scope.size()?result:QJsonObject{};
}
inline QJsonObject authorizedSources(const Purpose&parsed,const QJsonObject&doc,bool&all,bool&available,bool&valid){
    valid=true;
    if(parsed.constraints.value("emptyCreativeV2")==true){
        all=true;available=false;
        if(!doc.value("clips").toArray().isEmpty()||!doc.value("markers").toArray().isEmpty()||
           !doc.value("workRange").toObject().isEmpty()||!doc.value("exportSegments").toArray().isEmpty()){valid=false;return {};}
        QSet<QString> ids,objects;QJsonObject sources;QMap<QString,int> denied;
        for(auto v:parsed.constraints.value("excludedLabels").toArray())denied[v.toString()]=0;
        static const QRegularExpression sha(QStringLiteral("^[a-f0-9]{64}$"));
        for(auto v:doc.value("assets").toArray()){
            const auto a=v.toObject();const auto id=a.value("id").toString();
            if(id.isEmpty()||ids.contains(id)){valid=false;return {};}ids.insert(id);
            if(!Edit::isImportedAsset(a)||(a.value("kind")!="video"&&a.value("kind")!="image"))continue;
            const auto filename=QFileInfo(a.value("path").toString()).fileName(),label=a.value("name").toString();
            bool skip=false;for(auto it=denied.begin();it!=denied.end();++it)if(it.key()==filename||it.key()==label){++it.value();skip=true;}
            if(skip)continue;
            const auto source=ProviderRebuild::sourceDescriptor(a);
            const auto canonical=source.value("canonical").toString();
            if(source.isEmpty()||source.value("available")!=true||canonical.isEmpty()||objects.contains(canonical)||
               !sha.match(a.value("contentId").toString()).hasMatch()||a.value("contentSignature")!=source.value("signature")||
               sources.size()>=64){valid=false;return {};}
            objects.insert(canonical);sources[id]=source;
        }
        for(auto n:denied)if(n!=1){valid=false;return {};}
        if(parsed.constraints.contains("importedSourceCount")){
            const auto n=parsed.constraints.value("importedSourceCount").toInt(-1);
            if(n!=sources.size()){valid=false;return {};}
            for(auto it=sources.constBegin();it!=sources.constEnd();++it)
                if(SourceUnderstandingCatalog::assetRow(doc,it.key()).value("kind")!="video"){valid=false;return {};}
        }
        available=!sources.isEmpty();return sources;
    }
    if(parsed.constraints.value("emptyBinStarter")==true){
        // An empty timeline does not imply a general media-library grant.
        // Only a sole imported primary video is eligible for this request.
        all=true;available=false;
        const auto assets=doc.value("assets").toArray();
        if(!doc.value("clips").toArray().isEmpty()||assets.size()!=1){valid=false;return {};}
        const auto a=assets.first().toObject();
        auto source=ProviderRebuild::sourceDescriptor(a);
        static const QRegularExpression sha(QStringLiteral("^[a-f0-9]{64}$"));
        // Finder and sync tools can change ctime without changing the video.
        // This admits local fingerprinting only. Before any observation the
        // worker must match the imported SHA-256, including after a restart.
        const auto stored=a.value("contentSignature").toString().split('/');
        const auto live=source.value("signature").toString().split('/');
        bool validTime=false;
        if(stored.size()==3)stored[2].toLongLong(&validTime);
        if(a.value("kind")!="video"||a.value("imported")!=true||a.value("durationMs").toInteger()<250||
           source.isEmpty()||source.value("available")!=true||
           !sha.match(a.value("contentId").toString()).hasMatch()||
           !validTime||live.size()!=3||stored[0]!=live[0]||stored[1]!=live[1]){valid=false;return {};}
#ifdef Q_OS_MACOS
        // An existing project's immutable import can predate the fixed
        // duration probe. Limit this job without rewriting the old project.
        const auto path=a.value("path").toString(),signature=source.value("signature").toString();
        static thread_local QString lastPath,lastSignature;
        static thread_local qint64 lastDuration=0;
        if(lastPath!=path||lastSignature!=signature){
            lastDuration=MediaEngine::probe(path).value("durationMs").toInteger();
            lastPath=path;lastSignature=signature;
        }
        if(lastDuration>0&&lastDuration<a.value("durationMs").toInteger())
            source["ranges"]=QJsonArray{QJsonObject{{"startMs",0},{"endMs",lastDuration}}};
#endif
        available=true;
        return {{a.value("id").toString(),source}};
    }
    const bool selectedStyle=parsed.constraints.value("selectedStyle")==true;
    const auto timeline=selectedStyle?primarySourceRanges(doc):Edit::videoSourceRanges(doc);
    const auto peers=selectedStyle?WholePurpose::selectedStylePeers(doc):QJsonArray{};
    QSet<QString> peerOnly;
    for(auto v:peers){
        const auto aid=v.toObject().value("assetId").toString();
        if(!aid.isEmpty()&&!timeline.contains(aid))peerOnly.insert(aid);
    }
    // Explicit imported collection may use unused compatible video/image
    // sources. A source currently used *only* on a protected peer lane
    // is not implicitly authorized by the visual selected-style route.
    all=parsed.source==Source::CurrentImported||(parsed.source==Source::Implicit&&timeline.isEmpty()&&
        (!selectedStyle||peers.isEmpty()));
    QJsonObject sources;QSet<QString> ids;available=false;
    for(auto v:doc.value("assets").toArray()){
        const auto a=v.toObject();const auto id=a.value("id").toString();
        if(id.isEmpty()||ids.contains(id)){valid=false;return {};}ids.insert(id);
        if(peerOnly.contains(id)||(!all&&!timeline.contains(id)))continue;
        auto source=ProviderRebuild::sourceDescriptor(a);
        if(source.isEmpty())continue;
        if(!all)source["ranges"]=timeline.value(id);
        if(source.value("ranges").toArray().isEmpty())continue;
        available|=source.value("available").toBool();sources[id]=source;
    }
    return sources;
}
inline QJsonObject freeze(const Store&db,const QString&pid,const QJsonObject&owner,const QJsonObject&doc){
    const auto turn=owner.value("id").toString(),text=owner.value("text").toString();
    if (briefFirstCut(text)) {
        const auto connection = db.get("connections",owner.value("connectionId").toString());
        if (connection.value("singleVisionModel") != true || !doc.value("clips").isArray() ||
            !doc.value("clips").toArray().isEmpty() || !owner.value("attachments").toArray().isEmpty() ||
            !owner.value("selectedClipIds").toArray().isEmpty() || owner.contains("retryBinding") ||
            owner.contains("projectRouteRawText")) return {};
    }
    const auto parsed=purposeForOwner(owner,doc);const auto head=db.get("projects",pid);
    if(!parsed.valid()||turn.isEmpty()||pid.isEmpty()||doc.value("id")!=pid||owner.value("role")!="user"||
       doc.value("internalTimelineDraft").toBool()||!doc.value("revision").isDouble()||
       head.value("id")!=pid||head.value("revision")!=doc.value("revision")||!head.value("trashedAt").toString().isEmpty())return {};
    const bool selectedStyle=parsed.constraints.value("selectedStyle")==true;
    const bool remoteStarter=parsed.constraints.value("emptyBinStarter")==true&&owner.value("connectionId")!="local";
    if(remoteStarter){
        const auto id=owner.value("connectionId").toString();
        const auto c=db.get("connections",id);
        if(id.isEmpty()||c.value("id")!=id||!QStringList{"api","codex","gemini","local"}.contains(c.value("kind").toString())||
           !owner.value("requestedModel").isString()||(c.value("kind")=="api"&&owner.value("requestedModel").toString().isEmpty())||
           !owner.value("attachments").toArray().isEmpty()||owner.contains("projectRouteRawText"))return {};
    }
    bool all=false,available=false,valid=false;
    const auto sources=authorizedSources(parsed,doc,all,available,valid);
    if(!valid)return {};
    const auto hash=ScopeEvidence::semanticHash(doc);
    const auto astHash=ScopeEvidence::snapshotHash(parsed.ast());
    const auto constraints=WholePurpose::bind(parsed.constraints,doc,sources,!all);
    if(owner.contains("recognizedCreativeOwner")){
        const auto c=owner.value("recognizedCreativeOwner").toObject();auto hard=c.value("hard").toObject();
        const auto ranges=hard.take("observedRanges").toObject();
        QJsonObject expectedRanges;for(auto i=sources.begin();i!=sources.end();++i)expectedRanges[i.key()]=i.value().toObject().value("ranges");
        if(c.value("beforeHash")!=ScopeEvidence::snapshotHash(doc)||c.value("revision")!=doc.value("revision")||
           hard!=constraints||ranges!=expectedRanges)return {};
    }

    const auto style=owner.value("wholeSelectedStyleConfig").toObject();
    if(selectedStyle&&(style.isEmpty()||style.value("id")!=owner.value("styleId")||
        owner.value("styleId").toString().isEmpty()||owner.value("styleId")=="none"||owner.value("styleId")=="auto"))return {};
    const auto retry=owner.value("retryBinding").toObject();
    QJsonObject priorDigests;
    if(!retry.isEmpty()){
        if(!selectedStyle||retry.value("projectId")!=pid||retry.value("messageId")!=turn||
           retry.value("promptHash")!=ScopeEvidence::promptHash(text)||retry.value("styleHash")!=RetryBinding::styleHash(style))return {};
        const auto previous=db.get("jobs",retry.value("sourceJobId").toString());
        const auto prior=previous.value("providerWholeScopeAtSend").toObject();
        // Prior proof is a *restriction*, not the new source authority.
        // A bare retry may not silently inherit newly imported media or
        // substitute a different source for the previous observed set.
        if(prior.value("sources").toObject()!=sources||prior.value("ownerHash")!=ScopeEvidence::promptHash(text)||
           prior.value("selectedStyleHash")!=RetryBinding::styleHash(style))return {};
        priorDigests=retryObservedDigests(prior,previous);
        if(priorDigests.isEmpty())return {};
    }
    const auto history=db.history(pid,1,false);
    // Record a recognized but unavailable scope as a failed proof, rather
    // than silently dropping back into unrelated generic source requests.
    if(hash.size()!=64||astHash.size()!=64)return {};
    QJsonObject proof{{"version",1},{"projectId",pid},{"turnId",turn},{"ownerHash",ScopeEvidence::promptHash(text)},
        {"purposeHash",astHash},{"constraints",constraints},
        {"revision",doc.value("revision")},{"semanticHash",hash},{"pictureHash",pictureHash(doc)},
        {"historyHead",history.isEmpty()?QJsonValue(0):history.first().toObject().value("seq")},
        {"sourcePolicy",all?"current_imported":"current_timeline"},{"sources",sources},{"available",available}};
    if(selectedStyle)proof["selectedStyleHash"]=RetryBinding::styleHash(style);
    if(remoteStarter){
        proof["starterConnectionId"]=owner.value("connectionId");
        proof["starterModel"]=owner.value("requestedModel");
    }
    if(parsed.constraints.value("emptyCreativeV2")==true){
        QJsonObject digests;for(auto v:doc.value("assets").toArray()){
            const auto a=v.toObject();const auto id=a.value("id").toString();
            if(sources.contains(id))digests[id]=a.value("contentId");
        }
        if(digests.size()!=sources.size())return {};
        proof["emptyCreativeSourceDigests"]=digests;proof["emptyCreativeBeforeHash"]=ScopeEvidence::snapshotHash(doc);
    }
    if(!retry.isEmpty()){proof["retryHash"]=ScopeEvidence::snapshotHash(retry);proof["retryDigests"]=priorDigests;}
    return proof;
}
inline bool nativeRoundCurrent(const Store&db,const QJsonObject&job,const QJsonObject&doc,const QJsonObject&proof,QJsonObject*initial=nullptr){
    const auto pid=doc.value("id").toString(),id=job.value("id").toString();
    const auto last=db.history(pid,1,false);
    const auto seq=last.isEmpty()?QJsonValue(0):last.first().toObject().value("seq");
    if(doc.value("revision")==proof.value("revision")&&ScopeEvidence::semanticHash(doc)==proof.value("semanticHash")&&seq==proof.value("historyHead")){
        if(initial)*initial=doc;return true;
    }
    if(!job.value("savedTimelineEdit").toBool()||!db.hasRoundEdits(pid,id)||last.isEmpty()||
       last.first().toObject().value("roundId")!=id||last.first().toObject().value("actor")!="AI"||
       last.first().toObject().value("undone").toBool())return false;
    const auto entries=db.undoEntries(pid,false,true);
    if(entries.isEmpty()||entries.size()>150)return false;
    const auto lineage=db.history(pid,int(entries.size()+1),false);
    if(lineage.size()<entries.size()||
       (lineage.size()==entries.size()?QJsonValue(0):lineage.last().toObject().value("seq"))!=proof.value("historyHead"))return false;
    auto before=doc;
    for(qsizetype k=0;k<entries.size();++k){
        const auto e=entries.at(k).toObject(),h=lineage.at(k).toObject();const auto patch=e.value("patch").toArray();
        if(e.value("seq")!=h.value("seq")||h.value("roundId")!=id||h.value("actor")!="AI"||h.value("undone").toBool()||
           patch.isEmpty()||Edit::replay(before,patch,true)!=0)return false;
    }
    if(ScopeEvidence::semanticHash(before)!=proof.value("semanticHash"))return false;
    if(initial)*initial=before;return true;
}
inline QJsonObject current(const Store&db,const QJsonObject&job,const QJsonObject&doc){
    const auto proof=job.value("providerWholeScopeAtSend").toObject();
    const auto pid=job.value("projectId").toString(),turn=job.value("messageId").toString(),text=job.value("prompt").toString();
    if(proof.value("version")!=1||!proof.value("available").toBool()||pid.isEmpty()||turn.isEmpty()||job.value("id").toString().isEmpty()||
       job.value("scope")!=pid||doc.value("id")!=pid||doc.value("internalTimelineDraft").toBool()||job.value("timelineRebuildTarget").isString()||
       job.contains("typedIntentKey")||job.contains("creativeIntentKey")||job.value("scopeAtSend").isObject()||
       job.value("manager").toBool()||job.value("batch").toBool()||job.value("analysisOnly").toBool()||
       job.value("manualContinuation").toBool()||job.value("nameFromContent").toBool()||
       proof.value("constraints").toObject().value("version")!=1||proof.value("projectId")!=pid||proof.value("turnId")!=turn||
       proof.value("ownerHash")!=ScopeEvidence::promptHash(text))return {};
    for(auto k:{"attachments","sourcePaths","guides","handling","acceptedGuides"})if(!job.value(k).toArray().isEmpty())return {};
    const auto owner=db.get("chat/"+pid,turn),head=db.get("projects",pid);
    QJsonObject initial;
    if(owner.value("id")!=turn||owner.value("role")!="user"||owner.value("text")!=text||owner.value("providerWholeScopeAtSend")!=proof||
       head.value("id")!=pid||head.value("revision")!=doc.value("revision")||!head.value("trashedAt").toString().isEmpty()||
       !nativeRoundCurrent(db,job,doc,proof,&initial))return {};
    if(owner.contains("recognizedCreativeOwner")||job.contains("recognizedCreativeOwner")){
        const auto c=owner.value("recognizedCreativeOwner").toObject();
        if(c.isEmpty()||job.value("recognizedCreativeOwner")!=c||c.value("beforeHash")!=proof.value("emptyCreativeBeforeHash")||
           c.value("revision")!=proof.value("revision"))return {};
        auto hard=c.value("hard").toObject();const auto ranges=hard.take("observedRanges").toObject();
        QJsonObject expectedRanges;const auto sources=proof.value("sources").toObject();
        for(auto i=sources.begin();i!=sources.end();++i)expectedRanges[i.key()]=i.value().toObject().value("ranges");
        if(hard!=proof.value("constraints")||ranges!=expectedRanges)return {};
    }
    const auto parsed=purposeForOwner(owner,initial);
    if(!parsed.valid()||proof.value("purposeHash")!=ScopeEvidence::snapshotHash(parsed.ast()))return {};
    const bool selectedStyle=parsed.constraints.value("selectedStyle")==true;
    const auto retry=job.value("retryBinding").toObject();
    if(selectedStyle){
        if(parsed.constraints.value("emptyBinStarter")==true){
            if(job.value("connectionId")!=owner.value("connectionId")||job.contains("selectedStyleProof"))return {};
            if(owner.value("connectionId")!="local"&&
               (!proof.value("starterModel").isString()||proof.value("starterConnectionId")!=owner.value("connectionId")||
                proof.value("starterModel")!=owner.value("requestedModel")||proof.value("starterModel")!=job.value("requestedModel")||
                db.get("connections",owner.value("connectionId").toString()).isEmpty()))return {};
            const auto asset=initial.value("assets").toArray().at(0).toObject();
            for(const auto &v:job.value("analysis").toArray()){
                const auto record=v.toObject();
                if(record.value("assetId")!=asset.value("id")||record.value("contentId")!=asset.value("contentId"))return {};
            }
        }
        if(job.value("wholeSelectedStyleRequired")!=true)return {};
        const auto style=owner.value("wholeSelectedStyleConfig").toObject();
        if(style.isEmpty()||style!=job.value("style").toObject()||style.value("id")!=owner.value("styleId")||
           proof.value("selectedStyleHash")!=RetryBinding::styleHash(style))return {};
    }else if(selectedVisual(job)||selectedVisual(owner))return {};
    if(job.value("retryBinding").isObject()){
        if(!selectedStyle||retry.isEmpty()||owner.value("retryBinding")!=retry||
           proof.value("retryHash")!=ScopeEvidence::snapshotHash(retry)||!RetryBinding::valid(db,job)||
           !db.get("jobs",retry.value("sourceJobId").toString()).value("providerWholeScopeAtSend").isObject())return {};
        const auto previous=db.get("jobs",retry.value("sourceJobId").toString());
        const auto prior=previous.value("providerWholeScopeAtSend").toObject();
        const auto digests=retryObservedDigests(prior,previous);
        if(digests.isEmpty()||proof.value("retryDigests").toObject()!=digests)return {};
        for(auto v:job.value("analysis").toArray()){
            const auto ref=v.toObject();
            if(digests.value(ref.value("assetId").toString())!=ref.value("contentId"))return {};
        }
        if(prior.value("sources")!=proof.value("sources")||prior.value("ownerHash")!=proof.value("ownerHash")||
           prior.value("selectedStyleHash")!=proof.value("selectedStyleHash"))return {};
    }else if(proof.contains("retryHash")||proof.contains("retryDigests")||(!job.value("retryBinding").isUndefined()&&!job.value("retryBinding").isNull()))return {};
    const auto sources=proof.value("sources").toObject();
    if(selectedStyle||parsed.constraints.value("emptyCreativeV2")==true){
        bool all=false,available=false,valid=false;
        if(authorizedSources(parsed,initial,all,available,valid)!=sources||!valid||!available||
           proof.value("sourcePolicy")!=(all?"current_imported":"current_timeline"))return {};
    }
    if(proof.value("constraints")!=WholePurpose::bind(parsed.constraints,initial,sources,proof.value("sourcePolicy")=="current_timeline"))return {};
    if(parsed.constraints.value("emptyCreativeV2")==true){
        if(!emptyCreative(job)||!emptyCreative(owner)||job.value("emptyCreativeV2Required")!=true)return {};
        QJsonObject digests;for(auto v:initial.value("assets").toArray()){
            const auto a=v.toObject();const auto id=a.value("id").toString();if(sources.contains(id))digests[id]=a.value("contentId");
        }
        if(digests!=proof.value("emptyCreativeSourceDigests").toObject()||digests.size()!=sources.size()||proof.value("emptyCreativeBeforeHash").toString().size()!=64)return {};
        if(doc.value("revision")==proof.value("revision")&&ScopeEvidence::snapshotHash(doc)!=proof.value("emptyCreativeBeforeHash"))return {};
        for(auto v:job.value("analysis").toArray()){
            const auto r=v.toObject();if(digests.value(r.value("assetId").toString())!=r.value("contentId"))return {};
        }
    }else if(emptyCreative(job)||emptyCreative(owner))return {};

    QSet<QString> seen;
    for(auto v:doc.value("assets").toArray()){
        const auto a=v.toObject();const auto aid=a.value("id").toString();
        if(aid.isEmpty()||seen.contains(aid))return {};seen.insert(aid);
        if(!sources.contains(aid))continue;
        auto now=ProviderRebuild::sourceDescriptor(a);
        if(now.isEmpty())return {};
        now["ranges"]=sources.value(aid).toObject().value("ranges");
        if(now!=sources.value(aid).toObject())return {};
    }
    for(auto it=sources.constBegin();it!=sources.constEnd();++it)if(!seen.contains(it.key()))return {};
    return sources.isEmpty()?QJsonObject{}:proof;
}
inline QJsonObject nativeConstraints(const Store&db,const QJsonObject&job,const QJsonObject&doc){
    const auto proof=current(db,job,doc);if(proof.isEmpty())return {};
    auto spec=proof.value("constraints").toObject();
    const auto actual=ProviderRebuild::recordRanges(proof,job);
    const auto expected=job.value("analysisRanges").toObject();
    QJsonObject initial;
    if(actual.isEmpty()||actual!=expected||!nativeRoundCurrent(db,job,doc,proof,&initial))return {};
    if(spec.value("emptyCreativeV2")==true){
        if(actual.size()!=proof.value("sources").toObject().size())return {};
        if(SourceUnderstandingPlanProof::marked(db,job)){
            const auto seal=SourceUnderstandingPlanProof::durable(db,job,proof,initial);
            if(seal.isEmpty())return {};
            spec["sourceUnderstandingPlanSeal"]=SourceUnderstandingCatalog::hash(seal);
        }else{
        const auto digests=proof.value("emptyCreativeSourceDigests").toObject();
        QSet<QString> seen;for(auto v:job.value("analysis").toArray()){
            const auto r=v.toObject();const auto aid=r.value("assetId").toString();
            if(seen.contains(aid)||!digests.contains(aid)||digests.value(aid)!=r.value("contentId")||
               !emptyCreativeObservation(db.get(SourceAnalysis::dataSpace,r.value("ref").toString()),r.value("sourceRanges").toArray()))return {};
            seen.insert(aid);
        }
        if(seen.size()!=digests.size())return {};
        }
    }

    if(spec.value("emptyBinStarter")==true){
        const auto assets=initial.value("assets").toArray(),refs=job.value("analysis").toArray();
        if(assets.size()!=1||refs.size()!=1)return {};
        const auto asset=assets.first().toObject(),ref=refs.first().toObject();
        if(ref.value("assetId")!=asset.value("id")||ref.value("contentId")!=asset.value("contentId"))return {};
        spec["emptyBinAssetId"]=asset.value("id");
    }
    auto protection=CreativeAuthority::protection(job.value("prompt").toString(),initial);
    // Complete original-speech coverage has a separate sealed native
    // speech contract; this ordinary visual AST cannot manufacture it.
    if(protection.value("speechCoverage").toBool())return {};
    spec["nativeProtection"]=protection;spec["observedRanges"]=actual;
    spec["exportAllowed"]=spec.value("explicitExport").toBool()&&job.value("wantsExport").toBool();
    return spec;
}
inline bool covers(const QJsonArray&allowed,const QJsonArray&ranges){
    if(ranges.isEmpty()||allowed.isEmpty())return false;
    for(auto v:ranges){
        const auto x=v.toObject();const auto a=x.value("startMs").toInteger(-1),b=x.value("endMs").toInteger(-1);
        if(a<0||b<=a)return false;bool ok=false;
        for(auto z:allowed){const auto y=z.toObject();ok|=y.value("startMs").toInteger(-1)<=a&&b<=y.value("endMs").toInteger(-1);}
        if(!ok)return false;
    }
    return true;
}
inline QJsonObject nativeRanges(const QJsonObject&proof,const QJsonObject&required){
    QJsonObject out;const auto sources=proof.value("sources").toObject();
    for(auto it=required.constBegin();it!=required.constEnd();++it){
        const auto source=sources.value(it.key()).toObject();const auto ranges=it.value().toArray();
        if(!source.value("available").toBool())continue;
        if(!covers(source.value("ranges").toArray(),ranges))return {};
        out[it.key()]=ranges;
    }
    return out;
}
inline QJsonObject nativeRequired(const QJsonObject&proof,const QJsonObject&job,const QJsonObject&doc){
    if(guardedVisual(job)){
        // The private certificate has exact primary ranges (or explicitly
        // authorized imported collection). Native generic range estimation
        // must not re-introduce an unrelated overlay source or its interval.
        QJsonObject ranges;
        const auto sources=proof.value("sources").toObject();
        if(proof.value("constraints").toObject().value("selectedStyle")!=true&&proof.value("constraints").toObject().value("emptyCreativeV2")!=true)return {};
        for(auto it=sources.constBegin();it!=sources.constEnd();++it){
            const auto source=it.value().toObject();
            if(source.value("available").toBool()&&source.value("ranges").isArray()&&!source.value("ranges").toArray().isEmpty())
                ranges[it.key()]=source.value("ranges");
        }
        return ranges;
    }
    // Reuse native interval construction. The private routing clone only
    // requests visual-range enumeration: never changes job sourceStudy or
    // authorizes an audio/ASR operation. The certificate filters any excess.
    auto rangeJob=job;rangeJob["sourceStudy"]=true;
    const auto native=requiredVideoRanges(rangeJob,doc),sources=proof.value("sources").toObject();
    QJsonObject out;
    for(auto it=native.constBegin();it!=native.constEnd();++it){
        const auto source=sources.value(it.key()).toObject();if(!source.value("available").toBool())continue;
        const auto allowed=source.value("ranges").toArray();QJsonArray bounded;
        // The initial native estimator may choose a larger source interval.
        // Decode only its actual intersection with the frozen owner scope.
        // Later records/verify use nativeRanges() strictly, never relabel
        // an originally wider observation as if it had been measured here.
        for(auto v:it.value().toArray()){
            const auto r=v.toObject();const auto a=r.value("startMs").toInteger(-1),b=r.value("endMs").toInteger(-1);
            if(a<0||b<=a)return {};
            for(auto x:allowed){
                const auto w=x.toObject();const auto start=qMax(a,w.value("startMs").toInteger(-1));
                const auto end=qMin(b,w.value("endMs").toInteger(-1));
                if(start>=0&&end>start)bounded.append(QJsonObject{{"startMs",start},{"endMs",end}});
            }
        }
        if(!bounded.isEmpty())out[it.key()]=bounded;
    }
    for(auto it=sources.constBegin();it!=sources.constEnd();++it)
        if(it.value().toObject().value("available").toBool()&&!out.contains(it.key()))return {};
    return out;
}
}
