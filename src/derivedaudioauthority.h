#pragma once
#include "clausecertificate.h"
#include "common.h"
#include "scopeevidence.h"
#include <QJsonArray>
#include <QJsonObject>
#include <QSet>

// Host authority for *new* audio and whole-project mix. A noun naming an
// existing audio object, a protection, or a provider command does not create
// either permission. Keep the original whole-film and typed proofs separate.
namespace DerivedAudioAuthority {
struct Decision {
    bool music=false,effect=false,importAudio=false,mix=false,replaceMusic=false,removeMusic=false;
    bool holdAll=false,keepOther=false,forbidMusic=false,forbidMix=false,explicitGain=false,originalFixed=false;
    QSet<QString> preservedRoles;
};
inline bool matches(const QString&s,const QRegularExpression&r){return r.match(s).hasMatch();}
inline Decision inspect(const QString&prompt){
    using Act=ClauseCertificate::Act;
    Decision out;
    const auto turn=ClauseCertificate::classify(prompt);
    if(!turn.complete)return out;
    static const QRegularExpression hold(QStringLiteral(R"(不动|不变|不改|不调|不要动|不要改|不要调|别动|别碰|别改|保持|维持|保留|留着|照旧|原样|原位置|不要变化|不做任何处理|(?:不要|不用|无需|不必|禁止|别|不)(?:再|重新|另行|额外|任何|自动|统一)*(?:动|改|变|调整|处理|移动|删除|更改|改变|混音|调节))"));
    static const QRegularExpression musicRole(QStringLiteral(R"(音乐|配乐|BGM|伴奏|背景音(?:乐)?)"),QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression voiceRole(QStringLiteral("旁白|配音|口播|对白|人声"));
    static const QRegularExpression effectRole(QStringLiteral("音效|效果音|提示音"));
    static const QRegularExpression originalRole(QStringLiteral("原声|原音|现场声|原片的声音|原视频声音"));
    static const QRegularExpression allRole(QStringLiteral("所有音轨|全部音轨|各条音轨|音轨全部|所有声音|全部声音|现有音轨|所有原有音频"));
    static const QRegularExpression otherHold(QStringLiteral(R"((?:其余|其他|其它|别的|其余现有)(?:[^，。；！？]{0,16})(?:都不动|不动|不变|不改|照旧|保持|保留|原样|别碰))"));
    static const QRegularExpression noMix(QStringLiteral(R"((?:不需要|不要|不用|无需|不必|禁止|别|不)(?:再|自动|整体|全片)?(?:混音|平衡音量|平衡声音|调节各轨|校准音量)|不(?:改|调|改变|调整)(?:任何|各轨|所有|现有的)?音量)"));
    // Grammar deliberately anchors a primary current positive operation.
    // "配乐/音效/旁白" inside a preservation or local property adjustment
    // can't act as an implicit verb. A quoted literal is masked.
    static const QRegularExpression add(QStringLiteral(
        R"(^(?:(?:你|您)?(?:能不能|能否|可以)(?=帮我|替我)|帮我|替我|请|麻烦|给我|只|顺便|额外|另外|再)*(?:(?:画面|图表|动画|章节卡|信息卡)(?:出现时|弹出时|开始时))?(?:(?:给|为)(?:这条|这个|这段|整条|全部|整个|当前|一个|一条|一部)?(?:成片|视频|画面|短片|影片|项目|时间线|vlog)(?:里|中|内)?(?:添加|加上|加|配上|配|铺上|铺|搭配|补上|补|新增|插入|选|找|挑|用|使用|采用)?|(?:添加|加上|加个|加一|新加|加|配上|铺上|搭配|补上|新增|插入|放入|放上|放|选用|选择|挑选|挑|选|找|使用|采用|用|自己合成|合成|生成|做)(?:一段|一首|一个|一条|些|一点|少量)?)([^，。；！？!?\n]{0,80})$)"),
        QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression replace(QStringLiteral(R"(^(?:把|将|给|为|请|帮我|替我|重新)*(?:原来的|原有|现有|已有|当前)?(?:音乐|配乐|BGM|背景音乐)?(?:更换|替换|换成|换为|换掉|改用|换一首|换一段|换)(?:[^，。；！？!?]{0,60})$)"),QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression remove(QStringLiteral(R"(^(?:把|将|请|帮我|替我)*(?:原来的|现有|已有|原有)?(?:删除|去掉|移除|删掉|关闭|静音|取消)(?:[^，。；！？!?]{0,32})$)"));
    static const QRegularExpression property(QStringLiteral(R"(音量|响度|增益|静音|调低|调高|减小|放大|淡入|淡出|起点|出点|入点|时长|速度|声线|音色|位置|原来的|原有|现有|已有|当前(?:音乐|配乐|伴奏|音轨)|(?:倒数)?第[0-9０-９零〇一二两三四五六七八九十]+(?:首|个|段|条)|选中|所选|刚才|刚刚|同一段|原位置|不动|不变|不改|不调整)"));
    static const QRegularExpression negated(QStringLiteral(R"(^(?:我|我们|请|帮我|替我|先|暂时|只|仅)?(?:不要|不用|无需|不必|不想|不允许|禁止|别|不能|没有|不加|不添加|不生成|不配|不放|不删|不改))"));
    // A global normalizer is an independently requested technical operation,
    // not a side effect of adding one soundtrack or changing one property.
    static const QRegularExpression mix(QStringLiteral(
        R"(^(?:(?:你|您)?(?:能不能|能否|可以)(?=帮我|替我)|帮我|替我|请|麻烦|给我|再|整体|全片)*(?:(?:给|为)(?:整条|这条|当前|整个|全部)?(?:成片|视频|短片|项目|影片|时间线)(?:整体|统一|自动)?|(?:把|将)(?:全片|全部|所有|各条|各个|整体)(?:的)?(?:声音|音轨|音量)(?:统一|整体|自动)?)?(?:自动混音|整体混音|全片混音|混音|平衡全片声音|平衡全片音量|平衡各轨音量|平衡声音|平衡音量|统一各轨音量|校准所有音轨|校准各轨音量|声音平衡)(?:一下|处理|一下吧|吧|一遍)?$)"));
    for(const auto&span:turn.spans){
        const auto s=ClauseCertificate::speechHead(ClauseCertificate::masked(prompt,span)).trimmed();
        if(span.act==Act::GlobalHold){out.holdAll=true;continue;}
        if(span.act==Act::QueryNow||span.act==Act::Deferred||span.act==Act::Topic)continue;
        const bool music=matches(s,musicRole),effect=matches(s,effectRole);
        const bool explicitNoAdd=ClauseCertificate::explicitNoAddition(s);
        out.forbidMusic|=music&&explicitNoAdd;
        out.forbidMix|=matches(s,noMix);
        if(matches(s,otherHold))out.keepOther=true;
        if(!explicitNoAdd&&matches(s,hold)){
            if(matches(s,allRole))out.preservedRoles.insert("all");
            if(music)out.preservedRoles.insert("music");
            if(effect)out.preservedRoles.insert("effect");
            if(matches(s,voiceRole))out.preservedRoles.insert("voice");
            if(matches(s,originalRole)){
                out.preservedRoles.insert("original");
                // '保留原声' alone allows picture trimming. Explicitly
                // keeping existing settings/position is stricter.
                out.originalFixed|=containsAny(s,{"原样","照旧","原位置","不动","不变","不改","不调","不用重新调整","原有设置","原来的设置","保持现状"});
            }
        }
        if(span.act==Act::LocalHold||matches(s,negated)||explicitNoAdd)continue;
        if(music&&matches(s,replace)){out.replaceMusic=true;continue;}
        if(music&&matches(s,remove)){out.removeMusic=true;continue;}
        if(matches(s,mix)){out.mix=true;continue;}
        // The global mixer changes effective gain even if it leaves the
        // fader field intact. Do not override an explicit numeric fader.
        static const QRegularExpression exactGain(QStringLiteral(
            R"((?:音量|响度|增益)[^，。；！？]{0,24}(?:[0-9０-９]+(?:\.[0-9]+)?\s*(?:[%％]|dB|db)|百分之|一半|[一二三四五六七八九]成))"));
        out.explicitGain|=matches(s,exactGain);
        if(matches(s,property)||matches(s,hold))continue;
        static const QRegularExpression verbalMusic(QStringLiteral(
            "^(?:帮我|替我|请)?(?:给|为)(?:这条|整个|当前|这个|整条)?(?:成片|视频|短片|影片|项目|时间线)配乐(?:吧)?$"));
        if(matches(s,verbalMusic)){out.music=true;continue;}
        const auto a=add.match(s);
        if(a.hasMatch()){
            const auto obj=a.captured(1).trimmed();
            static const QRegularExpression forbiddenObject(QStringLiteral("字幕|旁白|配音|画面|文字|标题|动效|转场|不要|不用|无需|别|不再|不加|替换|删除|如果"));
            static const QRegularExpression musicEnd(QStringLiteral("(?:背景音乐|背景音|音乐|配乐|BGM|伴奏)(?:即可|就行|吧)?$"),QRegularExpression::CaseInsensitiveOption);
            static const QRegularExpression effectEnd(QStringLiteral("(?:音效|效果音|提示音)(?:即可|就行|吧)?$"));
            static const QRegularExpression importEnd(QStringLiteral("(?:音频|音轨|录音|声音素材)(?:即可|就行|吧)?$"));
            if(!matches(obj,forbiddenObject)){
                out.music|=matches(obj,musicEnd)&&!effect;
                out.effect|=matches(obj,effectEnd)&&!music;
                out.importAudio|=matches(obj,importEnd);
            }
        }
        // Imperative "给视频配乐" has a grammatical recipient, unlike
        // a bare reference to an existing 配乐. The add pattern owns it.
    }
    if(out.holdAll||out.forbidMusic)out.music=false;
    if(out.holdAll)out.effect=out.importAudio=false;
    if(out.holdAll||out.keepOther||out.forbidMix||out.explicitGain||!out.preservedRoles.isEmpty())out.mix=false;
    if(out.replaceMusic||out.removeMusic)out.music=false;
    return out;
}
// Fully consumed protection clauses that subordinate a visual-only
// operation. This parser does not grant an audio command. Separate an
// exact original-sound/time hold from a gain/timbre-only or no-add/no-mix
// obligation: the former may prohibit shortening an attached source.
struct VisualProtection { bool consumed=false; bool fullOriginalSpan=false; };
inline VisualProtection visualProtection(const QString&raw){
    auto text=ClauseCertificate::speechHead(raw);
    text.remove(QRegularExpression(QStringLiteral("\\s+")));
    const QString generic=QStringLiteral(R"((?:(?:(?:现有|原有|已有|原来的)(?:全部|所有|各条)?|(?:全部|所有|各条)(?:现有|原有|已有|原来的)?)?(?:声音|音频|音轨|原声|原音|现场声|原片的?声音|原视频的?声音)))");
    const QString gain=QStringLiteral(R"((?:音量|响度|增益|音色|语速|声音设置))");
    const QString temporal=QStringLiteral(R"((?:时长|时间范围|起止时间|原片范围|完整性))");
    const QString hold=QStringLiteral(R"((?:保持原样|保持不变|原样保留|完整保留|完整不剪|不剪断|不变|不动|不改|别动|不要改|不要剪|不剪|照旧))");
    // Both subject-first and predicate-first owner forms. Only explicit
    // span/whole-sound identity obliges the complete original extent.
    static const QRegularExpression span(QStringLiteral("^(?:")+generic+
        "(?:的)?(?:"+temporal+")?"+hold+
        "|(?:保持|维持|完整保留)"+generic+"(?:的)?(?:"+temporal+")?(?:的)?(?:原样|不变|完整|不剪断|不剪|照旧)?"+
        "|(?:保留|留下)"+generic+"(?:原样|不变|完整|不剪断|不剪|照旧)"+
        "|(?:不要|不用|无需|禁止|别|不)(?:再|重新)?(?:改动|修改|改变|更改|动|改|剪切|剪)"+generic+")$");
    static const QRegularExpression property(QStringLiteral("^(?:")+generic+"(?:的)?"+gain+hold+
        "|(?:保持|维持|保留)"+generic+"(?:的)?"+gain+"(?:原样|不变|照旧)?)$");
    // Negative composition of known addition verbs only, not arbitrary
    // prose. A noun mentioning audio is not an independent positive edit.
    const QString denial=QStringLiteral(R"((?:不要|不用|无需|不需要|不必|禁止|别|不)(?:再|重新|额外|另行|自动|新)*)");
    const QString verb=QStringLiteral(R"((?:新增|添加|下载|导入|加上|加入|加|生成|合成|制作|设置|使用|铺上|配上))");
    const QString component=QStringLiteral(R"((?:背景音乐|配乐|音乐|BGM|伴奏|音效|效果音|提示音|旁白|配音))");
    static const QRegularExpression additions("^"+denial+"(?:"+verb+"(?:(?:或|和|及|以及|、)"+verb+"){0,4})?"+component+"$",
        QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression mix("^"+denial+QStringLiteral(R"((?:整体|全片|全局|统一)?(?:混音|平衡全片声音|平衡全片音量|平衡各轨音量|平衡声音|平衡音量|统一各轨音量|校准各轨音量|校准所有音轨)$)"));
    // Keeping original sound audible (without an exact preservation
    // modifier) does not assert the whole original source interval.
    static const QRegularExpression keep(QStringLiteral(
        R"(^(?:保留|留下)(?:原声|原音|现场声|原片的?声音|原视频的?声音)$)"));
    if(span.match(text).hasMatch())return {true,true};
    if(keep.match(text).hasMatch()||property.match(text).hasMatch()||additions.match(text).hasMatch()||mix.match(text).hasMatch())return {true,false};
    return {};
}
inline Decision ownerAuthority(const QString&current,const QString&protectedContext){
    // Context may carry an acknowledged guide, repair message, or chosen
    // earlier topic; it can only tighten preservation. It cannot contribute
    // a new addition or a global mix to the current owner's permission.
    auto d=inspect(current);const auto context=inspect(protectedContext);
    d.preservedRoles.unite(context.preservedRoles);d.keepOther|=context.keepOther;d.holdAll|=context.holdAll;
    d.originalFixed|=context.originalFixed;
    if(context.forbidMusic||d.holdAll)d.music=false;
    if(d.holdAll)d.effect=d.importAudio=false;
    if(context.forbidMix||context.explicitGain||d.holdAll||d.keepOther||!d.preservedRoles.isEmpty())d.mix=false;
    return d;
}
inline bool preserveRow(const Decision&d,const QJsonObject&row){
    const auto track=row["track"].toString();
    if(track!="audio"&&track!="voice"&&track!="video")return false;
    if(d.preservedRoles.contains("all")||(d.keepOther&&(d.music||d.effect||d.importAudio)))return true;
    if(track=="voice")return d.preservedRoles.contains("voice");
    if(track=="video")return false; // source-span and rate remain CreativeAuthority's responsibility.
    if(ScopeEvidence::musicRole({},row)!=0&&d.preservedRoles.contains("music"))return true;
    if(ScopeEvidence::independentAudioRole(row,"effect")!=0&&d.preservedRoles.contains("effect"))return true;
    if(ScopeEvidence::independentAudioRole(row,"original")==1&&d.preservedRoles.contains("original"))return true;
    return false;
}
inline void verifyProtectedRows(const Decision&d,const QJsonObject&before,const QJsonObject&after){
    for(auto v:before["clips"].toArray()){
        const auto row=v.toObject();const auto id=row["id"].toString();
        if(row["track"]=="video"&&d.originalFixed){
            const auto now=ScopeEvidence::referenceRow(after,id);
            if(!now.isEmpty())for(auto key:{"volume","mixDb","mixEnvelope","audioTimbre","audioStem","audioEffects","audioDetached","audioFadeInMs","audioFadeOutMs"})
                require(row[key]==now[key],"原声已有设置已变化");
        }
        if(!preserveRow(d,row))continue;
        require(!id.isEmpty()&&ScopeEvidence::referenceRow(after,id)==row,"用户要求保留的既有音轨已变化");
    }
}
inline bool audioAdd(const QJsonObject&cmd,const QJsonObject&doc){
    if(cmd["type"]!="addClip")return false;
    if(cmd["track"]=="audio"||cmd["track"]=="voice")return true;
    if(cmd["track"].isString()&&!cmd["track"].toString().isEmpty())return false;
    for(auto v:doc["assets"].toArray()){
        const auto a=v.toObject();if(a["id"]==cmd["assetId"]&&a["kind"]=="audio")return true;
    }
    return false;
}
inline bool commandAllowed(const Decision&d,const QJsonObject&cmd,const QJsonObject&doc,bool importedExact=false){
    const auto type=cmd["type"].toString();
    if(type=="autoMixAudio")return d.mix;
    if(type=="addLibraryAudio")return cmd["kind"]=="music"?d.music:cmd["kind"]=="effect"&&d.effect;
    if(type=="generateSound")return d.effect;
    if(audioAdd(cmd,doc)){
        if(cmd["track"]=="voice")return false; // narration is a separate contract
        if(importedExact)return true; // independently checked MusicPlacement
        for(auto v:doc["assets"].toArray()){
            const auto a=v.toObject();if(a["id"]!=cmd["assetId"]||a["kind"]!="audio")continue;
            const auto kind=a["audioLibrary"].toObject()["kind"].toString();
            if(kind=="music")return d.music;
            if(kind=="effect"||a.contains("generatedSound"))return d.effect;
            return d.importAudio; // unnamed role cannot use a music-specific grant
        }
        return false;
    }
    if((type=="narrate"||type=="readClip")&&d.preservedRoles.contains("voice"))return false;
    return true;
}
}
