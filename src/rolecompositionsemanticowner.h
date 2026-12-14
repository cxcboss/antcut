#pragma once
#include "rolecompositionowner.h"
#include "rolecompositionuniverse.h"

// Deliberately finite owner-side pilot. Exact whole-bin scope is explicit;
// labels resolve locally, and only a finite selection taste leaves the host.
namespace RoleCompositionSemanticOwner {
namespace D=RoleCompositionOwner::Detail;
namespace U=SourceUnderstandingMultiRoleDiscovery::RoleUniverse;
namespace S=RoleCompositionSkeleton;
namespace R=RoleCompositionPlan;
inline bool fixedAttempt(const QString&raw){
    return D::lead(raw).startsWith("按素材内容编排草稿");
}
inline QJsonObject compileFixed(const QString&raw,const QJsonObject&doc){
    if(!fixedAttempt(raw)||!SourceUnderstandingPlan::emptyDraft(doc))return {};
    const auto clauses=D::clauses(raw);
    if(!clauses.complete||clauses.question||clauses.rows.size()!=7)return {};
    const auto first=D::rx(R"(^按素材内容编排草稿[：:]?使用当前全部已导入视频素材[、 ]*由模型选择片段和顺序[、 ]*共([0-9]+)段$)").match(D::lead(clauses.rows[0]));
    if(!first.hasMatch())return {};
    const auto count=first.captured(1).toInt();
    if(count<1||count>8)return {};
    // No inferred role or quoted literal egress.
    const auto voice=D::rx(R"(^完整使用旁白《([^《》]+)》从零秒开始音量100%$)").match(clauses.rows[1]);
    const auto caption=D::rx(R"(^保留字幕《([^《》]+)》全部原文和原时码$)").match(clauses.rows[2]);
    if(!voice.hasMatch()||!caption.hasMatch()||clauses.rows[3]!="总时长等于旁白"||
       clauses.rows[4]!="保持当前画布和帧率"||clauses.rows[5]!="保留原视频音频"||
       clauses.rows[6]!="不生成素材、不加音乐、不导出")return {};
    auto au=D::resolve({voice.captured(1),"voice"},doc,{}),ca=D::resolve({caption.captured(1),"subtitle"},doc,{});
    if(au.isEmpty()||ca.isEmpty())return {};
    const auto duration=R::integer(au.value("durationMs"),1,R::maxTimelineMs);
    if(duration<0)return {};
    QJsonObject videos;QJsonArray domain,slotRows;
    for(auto v:doc.value("assets").toArray()){
        auto row=v.toObject();if(row.value("kind")!="video"||!Edit::isImportedAsset(row))continue;
        const auto id=row.value("id").toString();const auto n=R::integer(row.value("durationMs"),1,R::maxMediaMs);
        if(id.isEmpty()||videos.contains(id)||n<1||row.value("generated").toBool()||!R::digest(row.value("contentId")))return {};
        videos[id]=QJsonArray{QJsonObject{{"startMs",0},{"endMs",n}}};domain.append(id);
    }
    if(videos.isEmpty()||videos.size()>8)return {};
    for(int i=0;i<count;++i)slotRows.append(QJsonObject{{"assets",domain}});
    return {{"total",QJsonObject{{"mode","voice_end"}}},{"audio",QJsonObject{{"assetId",au.value("id")},{"purpose","voice"},{"track","voice"},
        {"timelineStartMs",0},{"sourceInMs",0},{"durationMs",duration},{"gain",1}}},
        {"caption",QJsonObject{{"assetId",ca.value("id")},{"timelineOffsetMs",0},{"preserveAll",true}}},
        {"slots",slotRows},{"videos",videos},{"canvas",QJsonObject{{"width",doc.value("width")},{"height",doc.value("height")},{"fps",doc.value("fps")},
            {"resizeDimensions",false},{"fixFPS",false}}},
        {"protections",QJsonObject{{"preserveSourceAudio",true},{"noGenerated",true},{"noMusic",true},{"noExport",true}}}};
}// New flexible owner atoms are order-independent. No cue/voice text read
// permission follows from placement. No arbitrary current-bin selection is
// inferred; UI selected-assets need a genuine host-owned frozen selection.
struct FlexibleResult {QJsonObject schedule;QString question;};
inline QString atom(QString text){
    text=D::lead(text);
    text.remove(D::rx(R"(^(?:并且|同时|然后|接着|最后|再|并)(?:\s*)+)"));
    return D::lead(text);
}
inline bool flexibleAttempt(const QString&raw){
    const auto c=D::clauses(raw);const auto m=c.masked;
    // Reserve a distinct, explicitly delegated mixed-role drafting turn,
    // including malformed/contradictory variants that must fail closed.
    return D::rx(R"((制作|编排|剪成|剪辑|做成|建立)[^，。；！？!?\n]{0,56}草稿)").match(m).hasMatch()&&
        D::rx(R"((旁白|配音))").match(m).hasMatch()&&D::rx(R"((字幕|SRT))").match(m).hasMatch()&&
        D::rx(R"((自行|你来|由你|由模型|让模型|交给你|自己)[^，。；！？!?\n]{0,40}(选择|挑选|决定|安排|编排|剪辑)|(选择|片段|镜头|顺序|取舍)[^，。；！？!?\n]{0,40}(由你|由模型|交给你|你来)[^，。；！？!?\n]{0,16}(决定|选择|安排|编排))").match(m).hasMatch();
}
inline bool attempt(const QString&raw){return fixedAttempt(raw)||flexibleAttempt(raw);}
inline QString canonicalGoal(const QString&s){
    // A finite independent owner selection-purpose vocabulary, never the
    // entire owner turn, any literal asset label or voice/caption content.
    if(D::exact(s,R"(按(?:素材|画面)内容(?:自然|连贯)(?:编排|衔接)|(?:选材目标[：:]?|画面重点(?:是)?)(?:自然衔接|连贯画面|连贯叙事))"))return "prefer coherent visual sequence";
    if(D::exact(s,R"((?:选材目标[：:]?|画面重点(?:是)?)(?:突出|优先)?(?:可见动作|动作变化|运动画面|动态画面))"))return "prioritize visible movement";
    if(D::exact(s,R"((?:选材目标[：:]?|画面重点(?:是)?)(?:突出|优先)?(?:场景变化|不同场景|场景对比))"))return "prioritize contrasting scenes";
    if(D::exact(s,R"((?:选材目标[：:]?|画面重点(?:是)?)(?:突出|优先)?(?:全景|环境全景|环境画面))"))return "prioritize visible wide environments";
    if(D::exact(s,R"((?:选材目标[：:]?|画面重点(?:是)?)(?:突出|优先)?(?:特写|可见细节|画面细节))"))return "prioritize visible close details";
    if(D::exact(s,R"((?:选材目标[：:]?|画面重点(?:是)?)(?:突出|优先)?(?:人物活动|人群活动|人物动作))"))return "prioritize visible human activities";
    return {};
}
inline FlexibleResult compileFlexible(const QString&raw,const QJsonObject&doc){
    const auto fail=[](const QString&q)->FlexibleResult{return {{},q};};
    if(!flexibleAttempt(raw))return fail("请明确素材编排要求。");
    if(!SourceUnderstandingPlan::emptyDraft(doc))return fail("请在空白草稿编排。");
    const auto c=D::clauses(raw);
    QString speech=raw;speech.replace(u'《',u'「').replace(u'》',u'」');
    const auto cert=ClauseCertificate::classify(speech);
    if(!c.complete||c.question||!cert.complete)return fail("请明确是否现在编排草稿。");
    for(const auto&span:cert.spans)
        if(span.act==ClauseCertificate::Act::Deferred||span.act==ClauseCertificate::Act::QueryNow||span.act==ClauseCertificate::Act::GlobalHold)
            return fail("请明确是否现在编排草稿。");
    bool draft=false,scope=false,delegate=false,voiceFull=false,captionAll=false,total=false,countDelegated=false;
    QString voiceLabel,captionLabel,goal,taste;
    int fixedCount=0;qint64 fixedTotal=-1;
    QSet<QString> declaredProtections;
    const auto once=[](bool&x){if(x)return false;x=true;return true;};
    const auto scopePattern=QStringLiteral(R"((?:当前项目|本项目|当前工程|当前)(?:已|已经)?导入(?:的)?(?:全部|所有)视频(?:素材)?)");
    for(auto s:c.rows){
        s=atom(s);s.replace(u'「',u'《').replace(u'」',u'》');
        // Positive root may combine exact imported scope and draft action.
        if(D::exact(s,R"((?:制作|编排|剪成|做成|建立)(?:一个|一份)?(?:可编辑(?:的)?)?草稿|按素材内容编排(?:可编辑(?:的)?)?草稿)")){
            if(!once(draft))return fail("请明确草稿目标。");continue;
        }
        if(D::exact(s,"(?:把|将|用|使用)"+scopePattern+"(?:制作成|编排成|剪成|做成)(?:一个|一份)?(?:可编辑(?:的)?)?草稿")){
            if(!once(draft)||!once(scope))return fail("请明确视频范围。");continue;
        }
        if(D::exact(s,"(?:只用|仅用|使用|素材范围[：:]?只用|视频范围[：:]?)"+scopePattern)){
            if(!once(scope))return fail("请明确视频范围。");continue;
        }
        if(D::exact(s,R"((?:由你|由模型|你来|让模型|自行)(?:选择|挑选|决定)(?:画面|视频|镜头)?片段(?:和|及|、)顺序|(?:片段|镜头)(?:数量、)?(?:取舍、)?顺序(?:和|及|、)(?:时长|长度)(?:由你|由模型|交给你|你来)决定|(?:按素材内容)?自行挑选镜头(?:并|和)安排顺序)")){
            if(!once(delegate))return fail("请明确委托编排方式。");
            if(s.contains("数量")){if(fixedCount||!once(countDelegated))return fail("请明确镜头数量。");}continue;
        }
        if(D::exact(s,R"((?:片段|镜头)数量(?:由你|由模型|你来)决定)")){
            if(fixedCount!=0||!once(countDelegated))return fail("请明确镜头数量。");continue;
        }
        auto match=D::rx(R"(^(?:完整使用旁白|旁白完整使用|旁白用|旁白使用|配音用)《([^《》]+)》(全长|完整保留|原样保留|从零秒开始音量100%|按原音量完整保留|原音量全长)?$)").match(s);
        if(match.hasMatch()){
            if(!voiceLabel.isEmpty())return fail("请明确唯一旁白。");
            voiceLabel=match.captured(1);
            if(s.startsWith("完整使用旁白")||s.startsWith("旁白完整使用")||!match.captured(2).isEmpty()){
                if(!once(voiceFull))return fail("请明确旁白保留方式。");
            }
            continue;
        }
        if(D::exact(s,R"((?:旁白|配音)(?:完整保留|全长保留|原音量完整保留|从头到尾保留))")){
            if(!once(voiceFull))return fail("请明确旁白保留方式。");continue;
        }
        match=D::rx(R"(^(?:字幕用|原字幕用|使用字幕|沿用字幕|保留字幕)《([^《》]+)》(?:的)?(原文和原时码|全部原文和原时码|原文及原时码|原文字和原时间轴|文字和时间轴不动)?$)").match(s);
        if(match.hasMatch()){
            if(!captionLabel.isEmpty())return fail("请明确唯一字幕。");
            captionLabel=match.captured(1);if(!match.captured(2).isEmpty()&&!once(captionAll))return fail("请明确原字幕保留方式。");continue;
        }
        if(D::exact(s,R"((?:字幕)?(?:保留|沿用)(?:全部)?(?:原文|原文字)(?:和|及|、)(?:原时码|原时间轴)|(?:字幕)?(?:原文|原文字)(?:和|及|、)(?:原时码|原时间轴)不动)")){
            if(!once(captionAll))return fail("请明确原字幕保留方式。");continue;
        }
        if(D::exact(s,R"((?:草稿)?总时长(?:等于|跟|与|和)旁白(?:一致|一样)?|以(?:完整)?旁白(?:时长|长度)为准|按照旁白时长编排)")){
            if(!once(total))return fail("请明确总时长。");continue;
        }
        match=D::rx("^(?:草稿)?总时长(?:为|等于|设为|保持)("+D::timePat()+")$").match(s);
        if(match.hasMatch()){
            const auto n=D::time(match.captured(1));
            if(!once(total)||n<S::minDelegatedSegmentMs||n>R::maxTimelineMs)return fail("请明确总时长。");
            fixedTotal=n;continue;
        }
        match=D::rx("^(?:共|剪成|安排)("+D::numPat()+")段$").match(s);
        if(match.hasMatch()){
            const auto n=D::scaled(match.captured(1),1);
            if(fixedCount||countDelegated||n<1||n>8)return fail("请明确1至8个镜头。");
            fixedCount=int(n);continue;
        }
        const auto g=canonicalGoal(s);if(!g.isEmpty()){
            if(!goal.isEmpty())return fail("请明确主要选材目标。");goal=g;continue;
        }
        if(D::exact(s,R"(节奏自然|节奏平静|节奏明快)")){
            if(!taste.isEmpty())return fail("请明确节奏。");
            taste=s=="节奏自然"?"neutral":s=="节奏平静"?"calm":"energetic";continue;
        }
        // Defaults are deny-extra and preserve. A declared protection must
        // be consumed; an unsupported change cannot silently be ignored.
        QString protect;
        if(D::exact(s,R"(保留原视频(?:声音|音频|原声)|保留原声)"))protect="source";
        else if(D::exact(s,R"(保持(?:当前|原)?画布(?:和|及)帧率)"))protect="canvas";
        else if(D::exact(s,R"(不加(?:背景)?(?:音乐|配乐)|不添加配乐)"))protect="music";
        else if(D::exact(s,R"(不生成(?:额外)?素材|不添加额外素材)"))protect="generated";
        else if(D::exact(s,R"(不(?:自动)?导出|只(?:保存|保留)(?:可编辑(?:的)?)?草稿|仅(?:保存|保留)(?:可编辑(?:的)?)?草稿)"))protect="export";
        if(!protect.isEmpty()){if(declaredProtections.contains(protect))return fail("请核对保护要求。");declaredProtections.insert(protect);continue;}
        return fail("请明确未识别的编排要求。");
    }
    if(!draft)return fail("请明确制作当前草稿。");
    if(!scope)return fail("请明确要使用哪些已导入视频。");
    if(!delegate)return fail("请明确是否委托选择片段和顺序。");
    if(voiceLabel.isEmpty()||!voiceFull)return fail("请明确完整使用哪条旁白。");
    if(captionLabel.isEmpty()||!captionAll)return fail("请明确保留哪份字幕原文和时码。");
    if(!total)return fail("请明确总时长或按旁白长度。");
    if(goal.isEmpty())return fail("请明确画面选材目标。");
    const auto au=D::resolve({voiceLabel,"voice"},doc,{}),ca=D::resolve({captionLabel,"subtitle"},doc,{});
    if(au.isEmpty())return fail("当前旁白素材不明确。");
    if(ca.isEmpty())return fail("当前字幕素材不明确。");
    const auto duration=R::integer(au.value("durationMs"),S::minDelegatedSegmentMs,R::maxTimelineMs);
    if(duration<0|| (fixedTotal>0&&fixedTotal<duration))return fail("总时长不能短于完整旁白。");
    const auto timeline=fixedTotal>0?fixedTotal:duration;
    QJsonObject videos;QJsonArray domain,slotRows;
    for(auto v:doc.value("assets").toArray()){
        const auto row=v.toObject();if(row.value("kind")!="video"||!Edit::isImportedAsset(row))continue;
        const auto id=row.value("id").toString();const auto n=R::integer(row.value("durationMs"),1,R::maxMediaMs);
        if(id.isEmpty()||videos.contains(id)||n<1||row.value("generated").toBool()||!R::digest(row.value("contentId")))return fail("请核对导入视频。");
        videos[id]=QJsonArray{QJsonObject{{"startMs",0},{"endMs",n}}};domain.append(id);
    }
    if(videos.isEmpty()||videos.size()>8)return fail("请将本项目视频范围缩至1至8个。");
    const int upper=fixedCount?fixedCount:qMin(S::maxDelegatedSlots,int(timeline/S::minDelegatedSegmentMs));
    if(upper<1||timeline<upper*S::minDelegatedSegmentMs)return fail("镜头数量超出草稿时长。");
    for(int i=0;i<upper;++i)slotRows.append(QJsonObject{{"assets",domain}});
    QJsonObject schedule{{"total",fixedTotal>0?QJsonObject{{"mode","fixed"},{"ms",fixedTotal}}:QJsonObject{{"mode","voice_end"}}},{"audio",QJsonObject{{"assetId",au.value("id")},{"purpose","voice"},{"track","voice"},
        {"timelineStartMs",0},{"sourceInMs",0},{"durationMs",duration},{"gain",1}}},
        {"caption",QJsonObject{{"assetId",ca.value("id")},{"timelineOffsetMs",0},{"preserveAll",true}}},
        {"slots",slotRows},{"videos",videos},{"canvas",QJsonObject{{"width",doc.value("width")},{"height",doc.value("height")},{"fps",doc.value("fps")},
            {"resizeDimensions",false},{"fixFPS",false}}},
        {"protections",QJsonObject{{"preserveSourceAudio",true},{"noGenerated",true},{"noMusic",true},{"noExport",true}}},
        {"goal",goal}};
    // Explicit count becomes a fixed bounded min/max, while omission lets
    // the model choose a prefix length. The original exact grammar remains
    // unchanged and omits the optional slotPolicy entirely.
    schedule["slotPolicy"]=QJsonObject{{"min",fixedCount?fixedCount:1},{"max",upper},{"minDurationMs",S::minDelegatedSegmentMs}};
    if(!taste.isEmpty())schedule["taste"]=taste;
    return {schedule,{}};
}
inline QJsonObject compile(const QString&raw,const QJsonObject&doc){
    if(fixedAttempt(raw)){const auto exact=compileFixed(raw,doc);if(!exact.isEmpty())return exact;}
    return compileFlexible(raw,doc).schedule;
}
inline QString clarify(const QString&raw,const QJsonObject&doc){
    return flexibleAttempt(raw)?compileFlexible(raw,doc).question:QStringLiteral("请明确视频范围和旁白字幕。");
}

}
