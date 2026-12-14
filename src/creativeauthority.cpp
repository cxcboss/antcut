#include "creativeauthority.h"
#include "core/readevidence.h"
#include "core/analysisinput.h"
#include "core/sourceanalysis.h"
#include "media/audiotiming.h"
#include "media/speechevidence.h"
#include "media/audiomix.h"
#include <QCryptographicHash>
#include <QProcess>
#include <QElapsedTimer>
#include "core/visualtextevidence.h"
#include "core/edits.h"
#include "common.h"
#include "editplan.h"
#include "scopeevidence.h"
#include "editrequest.h"
#include "editoutcome.h"
#include "typedintent.h"
#include "ownerroute.h"
#include <QFileInfo>
#include <QDir>
#include <QJsonDocument>
#include <cmath>
#include <algorithm>
#include <limits>

namespace {
QJsonObject describe(const QJsonObject&a){
    const auto path=a["path"].toString();const QFileInfo f(path);
    const auto sig=analysisFileSignature(path);
    if(path.isEmpty()||!f.isFile()||!f.isReadable()||sig.isEmpty())return {};
    require(f.size()>=0&&f.size()<=CreativeAuthority::sourceHashBudget,"素材过大，需分批剪辑");
    const auto stored=a["contentSignature"].toString();
    require(stored.isEmpty()||stored==sig,"原片已变化，请重新关联素材");
    return {{"path",path},{"signature",sig},{"bytes",f.size()}};
}
QJsonArray rowsForTrack(const QJsonObject&doc,const QString&track){
    QJsonArray rows;for(auto v:doc["clips"].toArray())if(v.toObject()["track"]==track)rows.append(v);return rows;
}
QJsonObject asset(const QJsonObject&doc,const QString&id){
    const auto rows=doc["assets"].toArray();const auto i=indexOfId(rows,id);return i<0?QJsonObject{}:rows.at(i).toObject();
}
bool forbidAddition(const QString&text,const QStringList&words){
    // Scope the prohibition to an actual addition verb or a bare content
    // object. "不要移动镜头但加音乐" and "不要改变字幕颜色" do
    // not independently forbid new music/captions. Quoted literals are
    // content, not instructions.
    static const QRegularExpression literal(QStringLiteral(R"re(「[^」]*」|“[^”]*”|"[^"]*"|『[^』]*』)re"));
    static const QRegularExpression clauses(QStringLiteral("[，,。；;！？!?\\n]+|但(?:是)?|不过|然后|同时|并且|而是"));
    static const QRegularExpression negative(QStringLiteral("(?:不要|不用|不需要|无需|无须|不必|禁止|别|不)"));
    static const QRegularExpression modifier(QStringLiteral("^(?:\\s|再|另行|另外|额外|新的|任何)*"));
    static const QRegularExpression add(QStringLiteral("^(?:添加|增加|新增|加上|加|生成|插入|配上|放入|放置|使用|配|用|放)"));
    static const QRegularExpression object(QStringLiteral("^(?:背景音乐|背景音|配乐|音乐|BGM|字幕|旁白|配音|转场)"
        "(?:\\s*(?:和|以及|及|与|或|、)\\s*(?:背景音乐|背景音|配乐|音乐|BGM|字幕|旁白|配音|转场))*"),
        QRegularExpression::CaseInsensitiveOption);
    auto prompt=text;prompt.replace(literal,QStringLiteral(" 引文 "));
    const auto targets=[&](QString tail,bool bare){
        tail.remove(modifier);
        if(tail.startsWith("新")&&!tail.startsWith("新增"))tail.remove(0,1);
        const auto match=object.match(tail);
        if(!match.hasMatch())return false;
        if(bare){
            const auto suffix=tail.mid(match.capturedEnd()).trimmed();
            // Bare "不要音乐盖过原声" constrains mixing, not whether
            // music exists. A bare content list needs a clear stop.
            static const QRegularExpression end(QStringLiteral("^(?:了|就好|即可|就行|也不要|都不要|一律不要)?$"));
            if(!end.match(suffix).hasMatch())return false;
        }
        return EditOutcome::any(match.captured().toUpper(),words);
    };
    for(const auto&clause:prompt.split(clauses,Qt::SkipEmptyParts)){
        auto matches=negative.globalMatch(clause);while(matches.hasNext()){
            const auto next=matches.next();auto tail=clause.mid(next.capturedEnd(),80);tail.remove(modifier);
            // Test bare first so the verb "配" does not consume the
            // first character of the valid bare object "配乐".
            if(targets(tail,true))return true;
            const auto action=add.match(tail);
            if(action.hasMatch()&&targets(tail.mid(action.capturedEnd()),false))return true;
        }
    }
    return false;
}
}
namespace {
QString plainPrompt(QString text){
    static const QRegularExpression literal(QStringLiteral(R"re(「[^」]*」|“[^”]*”|"[^"]*"|『[^』]*』)re"));
    text.replace(literal,QStringLiteral(" 引文 "));return text;
}
int visualCount(const QJsonObject&doc){
    int count=0;for(auto v:doc["assets"].toArray()){
        const auto a=v.toObject();
        if((a["kind"]=="video"||a["kind"]=="image")&&!a["path"].toString().isEmpty())++count;
    }return count;
}
bool globalOutputVerb(const QString&clause){
    static const QRegularExpression output(QStringLiteral(
        R"((?:剪(?:辑)?(?:成|为|出|(?:一|1)?[条段个部集支份])|做(?:成|为|出|(?:一|1)?[条段个部集支份])|制作(?:出|成|为|(?:一|1)?[条段个部集支份])?|整理成|打造|产出|生成(?:一|1)?[条个部支份]|(?:来|做|搞|整|弄|出|想要|给我)(?:一|1)?[条个部支份]|^(?:一|1)[条部支份]|精剪|重剪|重新剪))"));
    const auto verb=output.match(clause);
    if(!verb.hasMatch())return false;
    // The grammatical output object is after the production verb. The
    // word "video" before it can merely identify a component's source.
    const auto suffix=clause.mid(verb.capturedEnd());
    const auto first=[&](const QStringList&terms){qsizetype result=-1;for(const auto&term:terms){
        const auto pos=suffix.indexOf(term);if(pos>=0&&(result<0||pos<result))result=pos;}return result;};
    const auto component=first({"字幕","旁白","配音","贴纸","封面","图表","动画信息卡","音频","音效","背景音乐",
        "清单","报告","文档","方案","建议","总结","缩略图","文件夹","项目名"});
    const auto film=first({"短片","成片","整片","视频","整个时间线","片子"});
    if(component<0||component>36||(film>=0&&film<component))return true;
    // A secondary enrichment after an independently produced film is not
    // the grammatical object of the creation verb.
    const auto prefix=suffix.left(component);
    return EditOutcome::any(prefix,{"并添加","并加","并配","再加","加上","配上","附上","带上"});
}
bool exactScopeAllowsWhole(const QString&prompt,const QJsonObject&doc){
    const auto request=ScopeEvidence::inspect(prompt,!doc["clips"].toArray().isEmpty());
    if(!request.scoped){
        static const QRegularExpression ordinal(QStringLiteral(R"((?:倒数)?第[0-9０-９零〇一二两三四五六七八九十百]+(?:个|段|条|行))"));
        if(ordinal.match(prompt).hasMatch()&&!request.action)return false;
        return true;
    }
    if(request.currentObject||request.historical)return false;
    for(const auto&m:request.mentions)
        if(!m.protectedTarget||ScopeEvidence::resolve(doc,m).isEmpty())return false;
    if(request.mentions.isEmpty()){
        // A track-wide preservation clause is not a request to replace an
        // existing caption. Any actual replacement remains proposal-only.
        const auto constraints=CreativeAuthority::protection(prompt,doc);
        return request.existingCaption&&constraints["protectedTracks"].toArray().contains("subtitle")&&!request.effects.contains("caption");
    }
    if(request.existingCaption&&request.effects.contains("caption"))return false;
    return true;
}
}
bool CreativeAuthority::enabled(){return qEnvironmentVariable("ANTCUT_CREATIVE_DRAFT_ENABLE")==QStringLiteral("1");}
namespace {
struct DurationDecision {QPair<qint64,qint64> range;bool mentioned=false,ambiguous=false;};
double numberValue(QString value){
    for(auto&c:value)if(c>=QChar(0xff10)&&c<=QChar(0xff19))c=QChar(ushort(c.unicode()-0xff10+'0'));
    if(value=="半")return .5;
    bool ok=false;const auto numeric=value.toDouble(&ok);if(ok)return numeric;
    const auto ordinary=ScopeEvidence::number(value);if(ordinary>0)return ordinary;
    static const QRegularExpression hundreds(QStringLiteral(
        R"(^([一二两三四五六七八九])百(?:(?:零|〇)([一二两三四五六七八九])|([一二两三四五六七八九])十([一二两三四五六七八九])?)?$)"));
    const auto m=hundreds.match(value);if(!m.hasMatch())return 0;
    return ScopeEvidence::number(m.captured(1))*100+ScopeEvidence::number(m.captured(2))+
        ScopeEvidence::number(m.captured(3))*10+ScopeEvidence::number(m.captured(4));
}
bool sharedChineseRange(const QString&raw,double&lo,double&hi){
    const auto digit=[](QChar c){return QStringLiteral("一二两三四五六七八九").contains(c);};
    if(raw.size()>=2&&digit(raw.at(raw.size()-2))&&digit(raw.back())){
        const auto prefix=raw.left(raw.size()-2);
        if(prefix.isEmpty()||prefix.endsWith("十")||prefix.endsWith("零")||prefix.endsWith("〇")){
            lo=numberValue(prefix+raw.at(raw.size()-2));hi=numberValue(prefix+raw.back());return true;
        }
    }
    if(raw.size()==3&&digit(raw.at(0))&&digit(raw.at(1))&&(raw.back()==u'十'||raw.back()==u'百')){
        const auto unit=raw.back()==u'十'?10:100;
        lo=numberValue(raw.left(1))*unit;hi=numberValue(raw.mid(1,1))*unit;return true;
    }
    return false;
}
DurationDecision filmDuration(const QString&prompt){
    const auto text=plainPrompt(prompt);
    // A quantity belongs to a complete-film output clause, or an explicit
    // total-duration clause following it. A subtitle or source span's own
    // duration cannot become a complete-movie postcondition.
    static const QRegularExpression separator(QStringLiteral("[，,。；;！？!?\\n]+"));
    static const QRegularExpression quantity(QStringLiteral(R"((约为|大约|大概|大致|差不多|约|最多|至少|不超过|不多于|不少于|少于|最少|将近|接近|控制在)?\s*([0-9０-９]+(?:\.[0-9０-９]+)?|[零〇一二两三四五六七八九十百半]+)(?:\s*(到|至|[-–~～—])\s*([0-9０-９]+(?:\.[0-9０-９]+)?|[零〇一二两三四五六七八九十百半]+))?\s*(来|多|几)?\s*(秒钟|秒|分钟)(左右|上下|以内|之内|以上)?)"));
    static const QRegularExpression timeHint(QStringLiteral(R"(([0-9０-９零〇一二两三四五六七八九十百半几]+[^，。；\n]{0,5})(?:秒钟|秒|分钟|分半))"));
    DurationDecision out;bool priorFilm=false;
    const auto clauses=text.split(separator,Qt::SkipEmptyParts);
    for(auto clause:clauses){
        clause=clause.trimmed();
        const bool production=globalOutputVerb(clause)||EditPlan::montage(clause);
        const bool total=EditOutcome::any(clause,{"总时长","成片时长","整片时长","全片时长","片长","总长"});
        const bool component=EditOutcome::any(clause,{"字幕时长","旁白时长","配音时长","音频时长","每个镜头","每段视频","每条字幕","每个片段"});
        const bool follow=priorFilm&&!component&&EditOutcome::starts(clause,{"时长","大约","大概","约","控制在","最多","至少","不超过","不少于","长度","限制在"});
        if(!production&&!total&&!follow)continue;
        priorFilm|=production||total;
        const bool hinted=timeHint.match(clause).hasMatch();if(!hinted)continue;
        out.mentioned=true;
        auto iter=quantity.globalMatch(clause);QPair<qint64,qint64> local;
        while(iter.hasNext()){
            const auto m=iter.next();
            const auto prefix=m.captured(1),raw=m.captured(2),connector=m.captured(3),second=m.captured(4),colloquial=m.captured(5),unit=m.captured(6),suffix=m.captured(7);
            auto lo=numberValue(raw),hi=lo;
            const bool roundPair=connector.isEmpty()&&sharedChineseRange(raw,lo,hi);
            const auto numberStart=m.capturedStart(2);
            if(numberStart>0&&QStringLiteral("0123456789０１２３４５６７８９零〇一二两三四五六七八九十百半几").contains(clause.at(numberStart-1))){
                out.ambiguous=true;continue;
            }
            bool approximate=EditOutcome::any(prefix,{"约","大约","大概","大致","差不多","将近","接近"})||suffix=="左右"||suffix=="上下"||colloquial=="来";
            if(!connector.isEmpty()){hi=numberValue(second);if(hi<lo){out.ambiguous=true;continue;}}
            else if(roundPair){if(hi<=lo||lo<=0){out.ambiguous=true;continue;}}
            else if(colloquial=="几"){
                if(lo<10||!raw.endsWith("十")){out.ambiguous=true;continue;}
                hi=lo+9;lo+=1;
            }else if(colloquial=="多")hi=lo+qMax(1.,std::ceil(lo*.15));
            const double multiplier=unit=="分钟"?60000:1000;
            if(!std::isfinite(lo)||!std::isfinite(hi)||lo*multiplier<1000||hi*multiplier>12*60*60*1000||hi<lo){
                out.ambiguous=true;continue;
            }
            qint64 from=qRound64(lo*multiplier),to=qRound64(hi*multiplier);
            if(prefix=="最多"||prefix=="不超过"||prefix=="不多于"||prefix=="少于"||suffix=="以内"||suffix=="之内")from=1000;
            else if(prefix=="至少"||prefix=="不少于"||prefix=="最少"||suffix=="以上")to=12LL*60*60*1000;
            else if(from==to){
                const auto tolerance=approximate?std::clamp<qint64>(from/10,500,3000):250;
                from=qMax<qint64>(1,from-tolerance);to+=tolerance;
            }
            const QPair<qint64,qint64> candidate{from,to};
            if(local.second==0)local=candidate;
            else if(local!=candidate){out.ambiguous=true;}
        }
        if(local.second<=0){out.ambiguous=true;continue;}
        if(out.range.second==0)out.range=local;
        else if(out.range!=local){out.ambiguous=true;}
    }
    if(out.ambiguous)out.range={};
    return out;
}
}
QPair<qint64,qint64> CreativeAuthority::durationGoal(const QString&prompt){
    return filmDuration(prompt).range;
}
bool CreativeAuthority::potentialWholeFilm(const QString&prompt){
    if(TypedIntent::readOnlyRequest(prompt)||EditRequest::exportOnly(prompt)||EditRequest::splitExportCount(prompt)>1)return false;
    if(TypedIntent::ownerRouteEnabled())return OwnerRoute::inspect(prompt).kind==OwnerRoute::Kind::WholeCandidate;
    const auto text=plainPrompt(prompt);
    if(EditPlan::montage(text))return true;
    const bool materials=EditOutcome::any(text,{"素材","视频","镜头","原片","整片","成片","片子","时间线","短片"});
    static const QRegularExpression filmVerb(QStringLiteral(
        R"((?:剪(?:辑)?(?:成|为|出|(?:一|1)?[条段个部集支份])|精剪|重剪|重新剪))"));
    for(const auto &clause:text.split(QRegularExpression(QStringLiteral("[，,。；;！？!?\\n]+")),Qt::SkipEmptyParts)){
        // The current editor with real imported media supplies the object
        // context. "剪个XX作品" is editing even if the noun is a new genre
        // and the owner does not repeat '素材/视频'. Non-film production
        // requires either a media subject or a real film-length goal.
        if(globalOutputVerb(clause)&&(filmVerb.match(clause).hasMatch()||materials||filmDuration(clause).mentioned))return true;
        if(EditOutcome::any(clause,{"总时长","成片时长","整片时长","全片时长","片长"})&&
            durationGoal(clause).second>0&&!EditOutcome::expected(clause,true).isEmpty())return true;
    }
    return false;
}
bool CreativeAuthority::studyOnlyEligible(const QString&prompt,const QJsonObject&doc,bool selected){
    Q_UNUSED(selected);
    if(doc["id"].toString().isEmpty()||EditRequest::exportOnly(prompt)||
        EditRequest::splitExportCount(prompt)>1)return false;
    // Strict necessity never sends an unknown consultation through the
    // old full-media fallback. Positive creative production retains its
    // original explicitly authorized sourceStudy path.
    if(ObservationNeed::strict()&&TypedIntent::readOnlyRequest(prompt))
        return ObservationNeed::hasSource(prompt);
    if(ReadEvidence::enabled()&&TypedIntent::readOnlyRequest(prompt)&&!ReadEvidence::modes(prompt).isEmpty()){
        // Actual read-only speech can use an audio-only project. It grants
        // no whole-film editing or export authority.
        // Even absence of the requested modality is a concrete read-only
        // result. Route it to the same host scope check; do not let a
        // generic planner invent a recording when no audio track exists.
        return true;
    }
    if(visualCount(doc)<1)return false;
    // A real question about footage explicitly authorizes observation,
    // not editing. Metadata/how-to questions use the minimal project-only
    // proposal route instead of decoding the whole library.
    if(TypedIntent::readOnlyRequest(prompt))return TypedIntent::readNeedsContent(prompt);
    const auto scope=ScopeEvidence::inspect(prompt,!doc["clips"].toArray().isEmpty());
    if(scope.scoped||scope.explicitNew)return false;
    const auto text=plainPrompt(prompt).trimmed();
    static const QRegularExpression ordinal(QStringLiteral(R"((?:倒数)?第[0-9０-９零〇一二两三四五六七八九十百]+(?:个|段|条|行))"));
    if(ordinal.match(text).hasMatch()||text.isEmpty()||QStringList{"你好","谢谢","好的","好","嗯","收到"}.contains(text))return false;
    // Explicit standalone component or technical operations keep their
    // existing native route. Let unclassified creative requests read real
    // sources without authorizing any mutation or requiring media keywords.
    static const QRegularExpression component(QStringLiteral(
        R"((?:添加|新增|生成|插入|加上|加个|加一个|放个|放一个|做个|增加|设置|调整)[^，。；\n]{0,18}(?:字幕|旁白|配音|贴纸|音效|音乐|配乐|转场|动画|标记|滤镜|封面|工作区|入点|出点|帧率|分辨率|画布|画幅|比例|代理|缓存))"));
    if(component.match(text).hasMatch())return false;
    return true;
}
bool CreativeAuthority::ownerWholeCertified(const QString&prompt,const QJsonObject&doc){
    if(!TypedIntent::ownerRouteEnabled())return true;
    const auto route=OwnerRoute::inspect(prompt);
    if(route.kind!=OwnerRoute::Kind::WholeCandidate)return false;
    const auto complete=protection(prompt,doc,qEnvironmentVariable("ANTCUT_CREATIVE_SPEECH_COVERAGE_ENABLE")=="1");
    if(complete["sourceSoundConflict"].toBool())return false;
    // Each additional obligation must have a matching actual host checker;
    // an open-ended negative is never silently ignored because the primary
    // objective is creative. New abilities require extending that checker.
    for(const auto&span:route.turn.spans){
        const auto clause=ClauseCertificate::text(prompt,span),masked=ClauseCertificate::masked(prompt,span);
        if((span.act==ClauseCertificate::Act::EditNow||span.act==ClauseCertificate::Act::Unknown)&&OwnerRoute::wholeForm(masked))continue;
        if(OwnerRoute::creativeBrief(masked))continue;
        if(OwnerRoute::noExport(masked)){
            if(!suppressExport(prompt)&&containsAny(prompt,{"导出","输出成品","export"}))return false;
            continue;
        }
        const auto local=protection(clause,doc,qEnvironmentVariable("ANTCUT_CREATIVE_SPEECH_COVERAGE_ENABLE")=="1");
        bool known=false;
        for(const auto*key:{"forbidNewMusic","forbidNewCaption","forbidNewVoice","forbidNewTransition","keepSourceSound","speechCoverage",
                "sourceGainUnchanged","sourceRateUnchanged","sourceTimbreUnchanged","sourceSpanUnchanged","sourceTimelineDurationUnchanged","sourcePositionUnchanged"}){
            if(local[key].toBool()&&complete[key].toBool())known=true;
        }
        if(!local["protectedIds"].toArray().isEmpty()||!local["protectedTracks"].toArray().isEmpty())known=true;
        const auto d=filmDuration(QStringLiteral("剪成短片，")+clause);
        if(d.mentioned&&!d.ambiguous&&d.range.second>0){
            const auto actual=filmDuration(prompt);
            known|=!actual.ambiguous&&actual.range==d.range;
        }
        if(!known)return false;
    }
    return exactScopeAllowsWhole(prompt,doc);
}
bool CreativeAuthority::qualifies(const QString&prompt,const QJsonObject&doc,bool sourceStudy,bool explicitRebuild){
    if(!sourceStudy&&!explicitRebuild&&!potentialWholeFilm(prompt))return false;
    if(doc["id"].toString().isEmpty()||TypedIntent::readOnlyRequest(prompt)||EditRequest::exportOnly(prompt)||EditRequest::splitExportCount(prompt)>1)return false;
    if(!exactScopeAllowsWhole(prompt,doc))return false;
    if(!potentialWholeFilm(prompt)&&EditRequest::classify(prompt,true)==EditRequest::Kind::Advice&&EditOutcome::expected(prompt,true).isEmpty())return false;
    return visualCount(doc)>0;
}
QJsonObject CreativeAuthority::protection(const QString&prompt,const QJsonObject&doc){return protection(prompt,doc,false);}
QJsonObject CreativeAuthority::protection(const QString&prompt,const QJsonObject&doc,bool speechMode){
    QJsonObject b;
    const auto scope=ScopeEvidence::inspect(prompt,true);QJsonArray protectedIds,tracks;
    for(const auto&id:ScopeEvidence::targets(doc,scope,true))protectedIds.append(id);
    for(const auto&clause:prompt.split(QRegularExpression(QStringLiteral("[，,。；;！？!?\\n]+")),Qt::SkipEmptyParts)){
        const bool protective=EditOutcome::any(clause,{"不变","不动","不要动","别动","不改","不要改","不改变","保持原样","全部保留","原样保留"});
        if(protective){
            if(EditOutcome::any(clause,{"字幕","文字"})&&!tracks.contains("subtitle"))tracks.append("subtitle");
            if(EditOutcome::any(clause,{"旁白","配音"})&&!tracks.contains("voice"))tracks.append("voice");
            if(EditOutcome::any(clause,{"原来的音乐","原配乐","背景音乐","背景音轨"})&&!tracks.contains("audio"))tracks.append("audio");
        }
    }
    b["protectedIds"]=protectedIds;b["protectedTracks"]=tracks;
    b["forbidNewMusic"]=forbidAddition(prompt,{"配乐","音乐","背景音乐","背景音","BGM"});
    b["forbidNewCaption"]=forbidAddition(prompt,{"字幕"});
    b["forbidNewVoice"]=forbidAddition(prompt,{"旁白","配音"});
    b["forbidNewTransition"]=forbidAddition(prompt,{"转场"});
    const auto audioPrompt=plainPrompt(prompt);
    bool keepSound=false,gainUnchanged=false,rateUnchanged=false,timbreUnchanged=false,spanUnchanged=false,
         durationUnchanged=false,positionUnchanged=false,suppressSound=false;
    static const QRegularExpression audioClauses(QStringLiteral("[，,。；;！？!?\\n]+|但(?:是)?|不过|然而|可是|同时|并且|且"));
    static const QRegularExpression dropOriginal(QStringLiteral(
        R"((?:^|(?:则|并|再))\s*(?:(?:我|请|先|暂时|现在|直接)\s*)*(?:不保留|不要保留|不用保留|无需保留|去掉|移除|删掉|删除|静音|关闭|不要)(?:所有|全部|这些|原有|视频的|原片的|现场的|现有的)*\s*(?:原声|原音|原话|现场声|源声音)(?:$|[\s的]|即可|就行))"));
    static const QRegularExpression dropOriginalSuffix(QStringLiteral(R"((?:原声|原音)(?:全部|都)?(?:静音|关闭|不保留|不要了)$)"));
    bool speechCoverage=false,allSpeech=false,fullFileSound=false;
    static const QRegularExpression speechWords(QStringLiteral("原话|发言|现场讲话|说话内容|口播|对白|台词|讲话|说的话|说完的话"));
    static const QRegularExpression completeness(QStringLiteral("完整|别截断|不要截断|不能截断|别剪断|不要剪断|不删减|不能漏|别省略|一字不|一个字不|不漏字|不剪断|说完|讲完"));
    static const QRegularExpression explicitFull(QStringLiteral("全量|整个音轨|整段音轨|从头到尾|整条音轨|整段(?:的)?(?:原片|原视频|源音频|录音|音频|原声)|(?:原片|原视频)(?:里|中)?的?(?:整段|所有|全部)声音|包括静音|包括静默|连静音|连静默"));
    static const QRegularExpression allSpoken(QStringLiteral("(?:所有|全部|每(?:一)?[段句条位个]|每个人|每位)(?:的|人的|人|各自的|完整|现场|发言人的|嘉宾的|讲话人的|受访者的|说话人的|都|都要|保留){0,6}(?:原话|发言|讲话|对白|台词|口播)|(?:原话|发言|讲话|对白|台词|口播)(?:要|需|请)?(?:全都|全部|通通|一律)"));
    for(auto clause:audioPrompt.split(audioClauses,Qt::SkipEmptyParts)){
        clause=clause.trimmed();
        const bool original=EditOutcome::any(clause,{"原声","原音","现场声","原片声音","原视频声音","原视频的声音","源音频","现场原话","原话"});
        const bool spoken=speechMode&&speechWords.match(clause).hasMatch();
        const bool full=speechMode&&explicitFull.match(clause).hasMatch()&&
            EditOutcome::any(clause,{"声音","原声","原音","音轨","音频","录音","原话"});
        if(!original&&!spoken&&!full)continue;
        const bool drop=dropOriginal.match(clause).hasMatch()||dropOriginalSuffix.match(clause).hasMatch();
        suppressSound|=drop;
        const bool intact=spoken&&completeness.match(clause).hasMatch()&&!full&&!drop&&
            !EditOutcome::any(clause,{"不必保留完整","无需保留完整","不用保留完整","不要求完整","不需要完整","不用完整","不必完整"});
        if(intact){speechCoverage=true;allSpeech|=allSpoken.match(clause).hasMatch()&&!EditOutcome::any(clause,{"选中的","选用的","入选","采用的","挑出的","选出来的","剪进去的","留下的"});keepSound=true;}
        if(full&&!drop&&EditOutcome::any(clause,{"不剪","不裁","保留","不动","不删","完整","全量不","不要剪","不要裁","别裁","别剪"})){spanUnchanged=true;keepSound=true;fullFileSound|=EditOutcome::any(clause,{"整段原片","整段原视频","原片的所有声音","原片的全部声音","原视频的全部声音","原视频的所有声音","从头到尾"});}
        if(!drop&&EditOutcome::any(clause,{"保留原声","原声保留","保留原音","原音保留","保留现场原话","保留原话","留下原声","保持原声可听","原声完整保留","完整保留原声","所有原声保留"}))keepSound=true;
        // A general audible-original requirement is weaker than keeping its
        // existing gain, playback rate, processing or complete source span.
        const bool explicitHold=EditOutcome::any(clause,{"不动","别动","不变","不改","别改","不要改","不要变","不要调","不调整","不要调整",
            "原样","照旧","不处理","不要处理","不做任何处理","不进行处理","不要剪","别剪","不剪","不删","不要删","不能删",
            "不裁","不要裁","不缩短","别缩短","完整","不要降","不要提高","不要降低","不要提","不要变更",
            "不可变","不改变","不能漏","别省略","不漏","一字不","一个字不"});
        // "保持在70%" states a requested new value, not a hold-current
        // constraint. "保持原声音量" without a target preserves it.
        const bool holdExisting=EditOutcome::any(clause,{"保持","维持"})&&
            !EditOutcome::any(clause,{"保持在","保持到","保持为","维持在","维持为","维持到"});
        if((!explicitHold&&!holdExisting)||drop)continue;
        const bool gain=EditOutcome::any(clause,{"音量","增益","响度","声音大小","调高","调低","提高","降低","放大","减小"});
        const bool rate=EditOutcome::any(clause,{"语速","播放速度","速度","快慢"});
        const bool timbre=EditOutcome::any(clause,{"音色","声线","音调","音质","音效","降噪","修音","变声"});
        const bool duration=EditOutcome::any(clause,{"时长","不缩短","别缩短","起止时间","起止时刻","持续时间"});
        const bool content=EditOutcome::any(clause,{"完整","不删","不要删","不能删","删减","截断","不剪","不要剪","别剪",
            "不裁","不要裁","时间范围","内容不变","原话不变","逐字","一字","一个字","不能漏","别省略","不漏"});
        const bool position=EditOutcome::any(clause,{"位置","时间点","时间轴位置","起止时刻","起止时间","原声同步","保持同步","对齐"});
        const bool bare=!(gain||rate||timbre||duration||content||position)&&explicitHold&&
            EditOutcome::any(clause,{"不动","别动","不变","不改","不要改","别改","原样","照旧","不改变","不要动","不处理","不做任何处理","不进行处理"});
        gainUnchanged|=gain||bare;rateUnchanged|=rate||bare;timbreUnchanged|=timbre||bare;
        spanUnchanged|=(content&&!intact)||duration;durationUnchanged|=duration;positionUnchanged|=position;
    }
    if(fullFileSound)b["sourceFileSpan"]=true;
    if(speechCoverage){b["speechCoverage"]=true;b["allSpeechCoverage"]=allSpeech;}
    b["keepSourceSound"]=keepSound;
    b["sourceGainUnchanged"]=gainUnchanged;b["sourceRateUnchanged"]=rateUnchanged;
    b["sourceTimbreUnchanged"]=timbreUnchanged;b["sourceSpanUnchanged"]=spanUnchanged;
    b["sourceTimelineDurationUnchanged"]=durationUnchanged;b["sourcePositionUnchanged"]=positionUnchanged;
    b["sourceSoundConflict"]=suppressSound&&(keepSound||gainUnchanged||rateUnchanged||timbreUnchanged||spanUnchanged||durationUnchanged||positionUnchanged);
    return b;
}
QJsonObject CreativeAuthority::freeze(const QString&prompt,const QJsonObject&doc,const QString&turn,bool clear,bool studyOnly,const QJsonObject&readScope){
    QJsonObject b{{"version",1},{"projectId",doc["id"]},{"turnId",turn},{"promptHash",ScopeEvidence::promptHash(prompt)},
        {"revision",doc["revision"]},{"snapshotHash",ScopeEvidence::snapshotHash(doc)},{"clear",clear},{"studyOnly",studyOnly},{"state","unsealed"},
        {"exportAllowed",!studyOnly&&!suppressExport(prompt)&&containsAny(prompt,{"导出","输出成品","export"})}};
    const auto interpreted=filmDuration(prompt);b["minDurationMs"]=interpreted.range.first;b["maxDurationMs"]=interpreted.range.second;
    try{
        if(!studyOnly&&interpreted.ambiguous){
            b["state"]="needs_input";b["reason"]="请明确整片目标时长。";return b;
        }
        require(!turn.isEmpty()&&b["snapshotHash"].toString().size()==64&&doc["revision"].isDouble(),"原草稿过大或无法核对");
        const bool scopedRead=studyOnly&&!readScope.isEmpty();
        if(scopedRead){
            b["readEvidenceScope"]=readScope;
            if(!readScope["reason"].toString().isEmpty()){
                b["state"]="needs_input";b["reason"]=readScope["reason"];return b;
            }
            require(readScope["projectId"]==doc["id"]&&readScope["ranges"].isObject(),"原片观察范围待核对");
        }
        QJsonObject descriptors;QJsonArray missing;QSet<QString> seen;
        qint64 bytes=0;
        const auto rows=doc["assets"].toArray();require(rows.size()<=2048,"素材过多，请分批剪辑");
        for(auto v:rows){
            const auto a=v.toObject();const auto id=a["id"].toString();
            require(!id.isEmpty()&&!seen.contains(id),"素材编号有歧义");seen.insert(id);
            if(scopedRead&&!readScope["ranges"].toObject().contains(id))continue;
            const auto d=describe(a);
            if(d.isEmpty()){missing.append(id);continue;}
            const auto size=d["bytes"].toInteger(-1);
            require(size>=0&&size<=sourceHashBudget-bytes,"素材过大，请分批剪辑");
            bytes+=size;descriptors[id]=d;
        }
        require(!descriptors.isEmpty(),"没有可核对的原始素材");
        b["sourceDescriptors"]=descriptors;b["unavailableAssets"]=missing;b["sourceBytes"]=bytes;
        const auto restrictions=protection(prompt,doc,!studyOnly&&qEnvironmentVariable("ANTCUT_CREATIVE_SPEECH_COVERAGE_ENABLE")=="1");
        for(auto it=restrictions.constBegin();it!=restrictions.constEnd();++it)b[it.key()]=it.value();
        if(b["speechCoverage"].toBool()){
            // Freeze the user's pre-edit source ROI, not clips remaining after assembly.
            // Already-placed but disabled sources do not become new library grants.
            const auto placed=placedAssets(doc);const auto visible=Edit::videoSourceRanges(doc);
            QJsonObject roi,lengths,streams;int windows=0;
            for(auto v:rows){
                const auto a=v.toObject();const auto id=a["id"].toString();const auto len=a["durationMs"].toInteger();
                if(!Edit::isImportedAsset(a))continue;
                if(a["kind"]=="audio"&&b["allSpeechCoverage"].toBool()){
                    b["state"]="needs_input";b["reason"]="独立录音尚未核对，请指明要保留的发言。";
                }
                if(a["kind"]!="video"||a["hasAudio"]==false)continue;
                if(!a["hasAudio"].isBool()||len<=0||!descriptors.contains(id)){
                    // An explicit all-speech contract may not silently drop an offline file.
                    if(b["allSpeechCoverage"].toBool())throw std::runtime_error("无法确认所有素材的原声范围");
                    continue;
                }
                auto rr=visible[id].toArray();
                if(placed.contains(id)&&rr.isEmpty())continue;
                if(rr.isEmpty())rr=QJsonArray{QJsonObject{{"startMs",0},{"endMs",len}}};
                windows+=rr.size();require(windows<=1024,"发言范围过多，请分批剪辑");
                roi[id]=rr;lengths[id]=len;streams[id]=a["audioStream"].toInt(-1);
            }
            b["speechScope"]=roi;b["speechLengths"]=lengths;b["speechStreams"]=streams;
        }
        if(!studyOnly&&b["sourceSoundConflict"].toBool()){
            b["state"]="needs_input";b["reason"]="请确认原声是保留还是静音。";
        }
    }catch(const std::exception&e){b["state"]="invalid";b["reason"]=QString::fromUtf8(e.what());}
    return b;
}
namespace {
QString shaJson(const QJsonObject&o){
    return QString::fromLatin1(QCryptographicHash::hash(QJsonDocument(o).toJson(QJsonDocument::Compact),QCryptographicHash::Sha256).toHex());
}
QByteArray runSpeechProbe(const QString&name,QStringList args,const std::function<bool()>&cancelled,int timeout){
    const auto executable=AudioTiming::executable(name);if(executable.isEmpty()||cancelled())return {};
    QProcess p;p.setStandardErrorFile(QProcess::nullDevice());p.start(executable,args,QIODevice::ReadOnly);
    QElapsedTimer t;t.start();QByteArray out;
    while(p.state()!=QProcess::NotRunning&&!cancelled()&&t.elapsed()<timeout&&out.size()<512*1024){
        p.waitForReadyRead(30);out+=p.readAllStandardOutput();
    }
    if(p.state()!=QProcess::NotRunning){p.kill();p.waitForFinished(500);return {};}
    out+=p.readAllStandardOutput();
    return !cancelled()&&p.exitStatus()==QProcess::NormalExit&&p.exitCode()==0&&out.size()<512*1024?out:QByteArray{};
}
qint64 exactMs(const QJsonValue&v){const auto n=v.toInteger(-1);return v.isDouble()&&n>=0&&v.toDouble()==double(n)?n:-1;}
bool bounded(qint64 a,qint64 b){return a>=0&&b>a&&b<=12LL*3600000;}
bool inside(const QJsonArray&ranges,qint64 a,qint64 b){
    if(!bounded(a,b))return false;
    for(const auto &v:ranges){const auto r=v.toObject();const auto l=exactMs(r["startMs"]),h=exactMs(r["endMs"]);
        if(bounded(l,h)&&l<=a&&b<=h)return true;}return false;
}
}
QJsonObject CreativeAuthority::auditSpeechMargins(const QJsonObject&basis,const std::function<bool()>&cancelled){
    QJsonObject audits;if(!basis["speechCoverage"].toBool())return audits;
    const auto desc=basis["sourceDescriptors"].toObject(),scope=basis["speechScope"].toObject(),lengths=basis["speechLengths"].toObject(),streams=basis["speechStreams"].toObject();
    // Deliberately bounded. Long, unusual, multi-stream or discontinuous media may
    // retain their original ROI, but do not receive speculative margin trim rights.
    QElapsedTimer wall;wall.start();qint64 budget=120000;int count=0;
    for(auto it=scope.begin();it!=scope.end();++it){
        if(cancelled()||wall.elapsed()>24000||count>=12)break;
        const auto id=it.key();const auto d=desc[id].toObject();const auto path=d["path"].toString();
        if(streams[id].toInt(-1)!=0||d["signature"]!=analysisFileSignature(path))continue;
        ++count;
        const auto result=QJsonDocument::fromJson(runSpeechProbe("ffprobe",{"-v","error","-protocol_whitelist","file,pipe","-select_streams","a",
            "-show_entries","stream=channels,sample_rate,start_time,duration:format=start_time","-of","json","file:"+path},cancelled,3000)).object();
        const auto tracks=result["streams"].toArray();if(tracks.size()!=1)continue;
        const auto stream=tracks.first().toObject();bool rateOk=false,streamOk=false,formatOk=false,lenOk=false;
        const auto rate=stream["sample_rate"].toString().toInt(&rateOk),channels=stream["channels"].toInt();
        const double streamStart=stream["start_time"].toString().toDouble(&streamOk),formatStart=result["format"].toObject()["start_time"].toString().toDouble(&formatOk);
        const double len=stream["duration"].toString().toDouble(&lenOk);
        if(!rateOk||rate<8000||rate>192000||channels<1||channels>16||!streamOk||!formatOk||!lenOk||
            streamStart!=0.||formatStart!=0.||!std::isfinite(len)||std::abs(len*1000-lengths[id].toInteger())>1)continue;
        const int hop=rate/10;if(hop*10!=rate)continue;
        QJsonArray measured;
        for(const auto &v:it.value().toArray()){
            const auto row=v.toObject();const auto l=exactMs(row["startMs"]),h=exactMs(row["endMs"]);
            if(!bounded(l,h)||h>lengths[id].toInteger()||h-l>budget||h-l>60000||cancelled()||wall.elapsed()>24000)continue;
            budget-=h-l;const auto sec=[](qint64 ms){return QString::number(ms/1000.,'f',3);};
            const auto filter=QString("atrim=duration=%1,asettb=1/%2,asetnsamples=n=%3:p=0,"
                "astats=metadata=1:reset=1:measure_perchannel=none:measure_overall=Peak_level+Number_of_samples,"
                "ametadata=print:file=-").arg(sec(h-l)).arg(rate).arg(hop);
            const auto stats=runSpeechProbe("ffmpeg",{"-nostdin","-v","error","-protocol_whitelist","file,pipe","-threads","1",
                "-ss",sec(l),"-i","file:"+path,"-map","0:a:0","-vn","-sn","-dn","-filter_threads","1","-af",filter,"-t",sec(h-l),"-f","null","-"},cancelled,5000);
            // Per-frame peak across ALL native channels, no pan/resample/16-bit
            // conversion. Only -inf is digital silence. Absence of ASR/VAD is not.
            const auto lines=stats.trimmed().split('\n');if(lines.size()%3!=0||lines.size()>1900)continue;
            static const QRegularExpression frame(QStringLiteral(R"(^frame:(\d+)\s+pts:(\d+)\s+pts_time:\S+$)"));
            qint64 samples=0;bool valid=true;QJsonArray live; qint64 begin=-1;
            for(int i=0;i<lines.size();i+=3){
                const auto f=frame.match(QString::fromLatin1(lines[i].trimmed()));
                const auto peak=lines[i+1].trimmed(),num=lines[i+2].trimmed();
                constexpr auto prefix="lavfi.astats.Overall.Peak_level=";constexpr auto sizeField="lavfi.astats.Overall.Number_of_samples=";
                const auto value=peak.mid(qstrlen(prefix));bool ok=false;const auto n=num.mid(qstrlen(sizeField)).toDouble(&ok);
                bool peakOk=false;const auto db=value.toDouble(&peakOk);
                if(!f.hasMatch()||f.captured(1).toLongLong()!=i/3||f.captured(2).toLongLong()!=samples||!peak.startsWith(prefix)||!num.startsWith(sizeField)||
                   !(value=="-inf"||(peakOk&&std::isfinite(db)))||!ok||!std::isfinite(n)||n<1||n>hop||n!=std::floor(n)){valid=false;break;}
                const bool nonzero=value!="-inf";
                if(nonzero&&begin<0)begin=samples;
                if(!nonzero&&begin>=0){live.append(QJsonObject{{"startMs",l+begin*1000/rate},{"endMs",l+(samples*1000+rate-1)/rate}});begin=-1;}
                samples+=qint64(n);
            }
            if(!valid||std::abs(double(samples)*1000/rate-double(h-l))>0.07)continue;
            if(begin>=0)live.append(QJsonObject{{"startMs",l+begin*1000/rate},{"endMs",h}});
            measured.append(QJsonObject{{"startMs",l},{"endMs",h},{"activity",live}});
        }
        if(!measured.isEmpty()&&analysisFileSignature(path)==d["signature"])audits[id]=QJsonObject{{"stream",0},{"channels",channels},{"ranges",measured}};
    }
    return audits;
}
QJsonObject CreativeAuthority::bindSpeechStudy(const Store&db,const QJsonObject&basis,const QJsonArray&refs){
    QJsonObject result;const auto scope=basis["speechScope"].toObject(),proof=basis["sourceProof"].toObject();
    QSet<QString> seen;
    for(const auto &v:refs){
        const auto r=v.toObject();const auto id=r["assetId"].toString();if(!scope.contains(id))continue;
        const auto sealed=proof[id].toObject();const auto digest=sealed["sha256"].toString(),ref=r["ref"].toString();
        require(!seen.contains(id)&&VisualTextEvidence::actualDigest(digest)&&r["contentId"]==digest&&sealed["signature"]==r["signature"]&&
            r["path"]==basis["sourceDescriptors"].toObject()[id].toObject()["path"]&&ref.startsWith(digest+"/")&&ref.size()==129,"原声来源已变，请重新核对");
        seen.insert(id);
        const auto data=db.get(SourceAnalysis::dataSpace,ref);const auto ranges=r["sourceRanges"].toArray();
        require(!data.isEmpty()&&ref==digest+"/"+shaJson(data),"原声观察记录已变，请重新核对");
        // Only bind real local observations. Both an enabled ROI and the actual
        // recognition ranges must own each interval. Never store/interpret words
        // as verified facts; an uncertain number can still travel in its audio.
        const auto audio=data["audio"].toObject();QJsonArray speech;
        for(const auto &s:audio["speech"].toArray()){
            const auto c=s.toObject();const auto a=exactMs(c["startMs"]),b=exactMs(c["endMs"]);
            if(c["origin"]!="local_asr"||c["text"].toString().trimmed().isEmpty()||c["soundLabel"].toBool()||!inside(scope[id].toArray(),a,b)||!inside(ranges,a,b))continue;
            const bool agreed=!c["uncertain"].toBool()&&!c["timeClamped"].toBool()&&c["verificationStatus"]=="models_agree_not_verified";
            static const QRegularExpression ending(QStringLiteral("[。！？.!?][”’」』]?$"));
            speech.append(QJsonObject{{"startMs",a},{"endMs",b},{"uncertain",c["uncertain"].toBool()},
                {"boundaryObserved",agreed},{"sentenceEnd",agreed&&ending.match(c["text"].toString().trimmed()).hasMatch()}});
            require(speech.size()<=2048,"发言证据过多，请分批剪辑");
        }
        // Alternative decoder readings and unidentified audio never grant a
        // positive sentence-boundary certificate.
        if(!audio["reviewCandidates"].toArray().isEmpty()||!audio["unverifiedAudioRanges"].toArray().isEmpty()){
            for(qsizetype k=0;k<speech.size();++k){auto q=speech[k].toObject();q["boundaryObserved"]=false;q["sentenceEnd"]=false;speech[k]=q;}
        }
        result[id]=QJsonObject{{"ref",ref},{"sourceRanges",ranges},{"signature",r["signature"]},{"digest",digest},{"speech",speech},
            {"observed",audio["status"]=="transcribed"&&audio["factEvidenceVersion"]==SpeechEvidence::version}};
    }
    return result;
}
QString CreativeAuthority::speechContractHash(const QJsonObject&b){
    QJsonObject projection;
    for(auto field:{"turnId","projectId","promptHash","snapshotHash","sourceProof","speechScope","speechLengths","speechStreams","speechMargins","speechStudy","allSpeechCoverage"})
        projection[field]=b[field];
    return ScopeEvidence::snapshotHash(projection);
}
bool CreativeAuthority::speechStudyCurrent(const Store&db,const QJsonObject&basis){
    if(!basis["speechCoverage"].toBool())return true;
    if(!basis["speechStudy"].isObject()||basis["speechContractHash"].toString().size()!=64||
        basis["speechContractHash"]!=speechContractHash(basis))return false;
    QJsonArray refs;const auto records=basis["speechStudy"].toObject(),scope=basis["speechScope"].toObject();
    for(auto it=records.begin();it!=records.end();++it){
        const auto id=it.key();if(!scope.contains(id))return false;
        const auto r=it.value().toObject();refs.append(QJsonObject{{"assetId",id},{"sourceRanges",r["sourceRanges"]},{"signature",r["signature"]},
            {"contentId",r["digest"]},{"ref",r["ref"]},{"path",basis["sourceDescriptors"].toObject()[id].toObject()["path"]}});
    }
    return bindSpeechStudy(db,basis,refs)==records;
}

bool CreativeAuthority::matches(const QJsonObject&basis,const QJsonObject&doc,const QString&turn,const QString&prompt){
    return basis["version"]==1&&basis["projectId"]==doc["id"]&&basis["turnId"]==turn&&basis["promptHash"]==ScopeEvidence::promptHash(prompt)&&
        basis["revision"]==doc["revision"]&&basis["snapshotHash"].toString().size()==64&&basis["snapshotHash"]==ScopeEvidence::snapshotHash(doc);
}
bool CreativeAuthority::metadataCurrent(const QJsonObject&descriptors){
    for(auto it=descriptors.constBegin();it!=descriptors.constEnd();++it){
        const auto d=it.value().toObject();
        if(d["signature"].toString().isEmpty()||analysisFileSignature(d["path"].toString())!=d["signature"].toString())return false;
    }
    return true;
}
QJsonObject CreativeAuthority::publicationDescriptors(const QJsonObject&basis,const QJsonObject&original,const QJsonObject&draft,const QString&library){
    auto desc=basis["sourceDescriptors"].toObject();
    require(metadataCurrent(desc),"原片已变化，原草稿仍保留");
    const auto imported=original["assets"].toArray();const auto assets=draft["assets"].toArray();
    QSet<QString> seen; qint64 bytes=0;
    for(auto it=desc.constBegin();it!=desc.constEnd();++it)bytes+=it.value().toObject()["bytes"].toInteger(-1);
    require(bytes>=0&&bytes<=sourceHashBudget,"素材核对范围异常");
    for(auto v:assets){
        const auto a=v.toObject();const auto id=a["id"].toString();const auto old=indexOfId(imported,id);
        require(!id.isEmpty()&&!seen.contains(id),"草稿素材编号有歧义");seen.insert(id);
        if(old>=0){
            const auto prior=imported.at(old).toObject();
            require(a["path"]==prior["path"]&&a["kind"]==prior["kind"],"原片身份已改变");
            if(desc.contains(id))require(describe(a)==desc[id].toObject(),"原片状态已改变");
            continue;
        }
        const auto file=a["path"].toString();
        require(!Edit::isImportedAsset(a)&&(includesPath(library+"/generated",file)||includesPath(library+"/audio-library",file)),
            "新增素材不是本轮允许的生成内容");
        const auto d=describe(a);const auto size=d["bytes"].toInteger(-1);
        require(!d.isEmpty()&&size>=0&&size<=sourceHashBudget-bytes,"新增素材无法完整核对");
        bytes+=size;desc[id]=d;
    }
    for(auto v:draft["clips"].toArray()){
        const auto clip=v.toObject();const auto id=clip["assetId"].toString();
        if(clip["disabled"].toBool()||id.isEmpty())continue;
        require(seen.contains(id)&&desc.contains(id),"草稿使用了未核对素材");
    }
    return desc;
}
bool CreativeAuthority::proofMatches(const QJsonObject&initial,const QJsonObject&finalProof){
    if(initial.isEmpty())return false;
    for(auto it=initial.constBegin();it!=initial.constEnd();++it)
        if(!finalProof.contains(it.key())||finalProof[it.key()]!=it.value())return false;
    return true;
}
namespace {
struct SourceInterval {
    qint64 left=0,right=0;
    bool operator==(const SourceInterval&) const = default;
};
SourceInterval audioInterval(const QJsonObject&row){
    const auto from=row["inMs"].toInteger(0),len=row["durationMs"].toInteger(-1);
    const auto speed=row["speed"].toDouble(1);
    require(from>=0&&len>0&&len<=std::numeric_limits<qint32>::max()&&
        std::isfinite(speed)&&speed>0&&speed<=100.,"原声时间范围无法核对");
    const auto span=row["sourceDurationMs"].toInteger(qRound64(len*speed));
    require(span>0&&from<=std::numeric_limits<qint64>::max()-span,"原声时间范围无法核对");
    // Renderer uses the timeline span and rate. Reject inconsistent old
    // derived fields instead of claiming that a changed signal is identical.
    require(std::abs(double(span)-double(len)*speed)<=1.,"原声源时间与播放范围不一致");
    return {from,from+span};
}
bool sameTiming(const QJsonObject&a,const QJsonObject&b){
    return a["startMs"]==b["startMs"]&&a["durationMs"]==b["durationMs"]&&
        a["speed"].toDouble(1)==b["speed"].toDouble(1)&&audioInterval(a)==audioInterval(b);
}
QJsonObject sourceAudioRow(const QJsonObject&picture,const QJsonArray&all){
    if(!picture["audioDetached"].toBool())return picture;
    QJsonObject sound;
    for(auto v:all){
        const auto a=v.toObject();
        if(a["track"]!="audio"||a["separatedFrom"]!=picture["id"]||a["assetId"]!=picture["assetId"]||
            a["disabled"].toBool())continue;
        if(!sameTiming(a,picture)||!sound.isEmpty())return {};
        sound=a;
    }
    return sound;
}
QJsonObject gainFields(const QJsonObject&row){
    const auto duration=row["durationMs"].toInteger(-1);
    require(duration>0,"原声音量范围无法核对");
    const auto volume=row["volume"].toDouble(1),mix=row["mixDb"].toDouble(0);
    const auto in=qBound<qint64>(0,row["audioFadeInMs"].toInteger(row["fadeInMs"].toInteger()),duration);
    const auto out=qBound<qint64>(0,row["audioFadeOutMs"].toInteger(row["fadeOutMs"].toInteger()),duration-in);
    require(std::isfinite(volume)&&std::isfinite(mix),"原声音量无法核对");
    return {{"volume",volume},{"mixDb",mix},{"fadeIn",in},{"fadeOut",out},{"envelope",row["mixEnvelope"].toArray()}};
}
QJsonObject signalFields(const QJsonObject&row){
    const auto timbre=row["audioTimbre"].toString();
    return {{"timbre",timbre.isEmpty()?QStringLiteral("original"):timbre},
        {"effects",row["audioEffects"].toArray()},{"stem",row["audioStem"].toString()}};
}
bool matchesOriginalSound(const QJsonObject&basis,const QJsonObject&prior,const QJsonObject&after){
    if(prior.isEmpty()||after.isEmpty())return false;
    if(basis["sourceGainUnchanged"].toBool()){
        const auto oldFields=gainFields(prior),newFields=gainFields(after);
        if(oldFields!=newFields)return false;
        // An unchanged dynamic fade/ducking coefficient on a differently
        // cropped interval is not the same source-domain gain curve.
        if((oldFields["fadeIn"].toInteger()>0||oldFields["fadeOut"].toInteger()>0||
            !oldFields["envelope"].toArray().isEmpty())&&
            (audioInterval(prior)!=audioInterval(after)||prior["speed"].toDouble(1)!=after["speed"].toDouble(1)))return false;
    }
    if((basis["sourceTimbreUnchanged"].toBool()||basis["sourceSignalUnchanged"].toBool())&&signalFields(prior)!=signalFields(after))return false;
    if((basis["sourceRateUnchanged"].toBool()||basis["sourceSignalUnchanged"].toBool())&&
        prior["speed"].toDouble(1)!=after["speed"].toDouble(1))return false;
    if(basis["sourceSpanUnchanged"].toBool()&&audioInterval(prior)!=audioInterval(after))return false;
    if(basis["sourceTimelineDurationUnchanged"].toBool()&&prior["durationMs"]!=after["durationMs"])return false;
    if(basis["sourcePositionUnchanged"].toBool()&&prior["startMs"]!=after["startMs"])return false;
    return true;
}
void verifyStrictOriginalSound(const QJsonObject&basis,const QJsonArray&before,const QJsonArray&after,
        const QJsonObject&oldAsset,const QJsonObject&picture){
    const auto actual=sourceAudioRow(picture,after);
    require(!actual.isEmpty(),"未能核对要求保持的原声轨");
    const auto interval=audioInterval(actual);
    if(basis["sourceFileSpan"].toBool())
        require(interval.left==0&&interval.right==oldAsset["durationMs"].toInteger(-1),"需要整段原片音轨，请保留完整源文件区间");
    QList<QJsonObject> origins;bool everPlaced=false;
    for(auto v:before){
        const auto prior=v.toObject();
        if(prior["track"]!="video"||prior["assetId"]!=picture["assetId"])continue;
        everPlaced=true;
        if(prior["disabled"].toBool())continue;
        const auto candidate=sourceAudioRow(prior,before);
        if(candidate.isEmpty())continue;
        const auto source=audioInterval(candidate);
        if(source.left<=interval.left&&source.right>=interval.right){
            if(prior["id"]==picture["id"]){origins={candidate};break;}
            origins.append(candidate);
        }
    }
    if(origins.isEmpty()&&!everPlaced){
        // Newly placed imported source has its own full unmodified signal,
        // unity volume and native rate. Its timeline position did not exist.
        require(!basis["sourcePositionUnchanged"].toBool(),"未放入时间线的原声没有原位置");
        origins.append(QJsonObject{{"inMs",0},{"durationMs",oldAsset["durationMs"]},{"speed",1},{"volume",1}});
    }
    require(!origins.isEmpty(),"未找到原声原始范围");
    // Distinct old clips may refer to the same source span at different
    // gains. With no retained ID, all compatible old contexts must agree.
    for(const auto&origin:origins){
        const auto source=audioInterval(origin);
        require(source.left<=interval.left&&source.right>=interval.right&&matchesOriginalSound(basis,origin,actual),
            "原声音量、处理或时序与要求不一致");
    }
    // An extra copy of the same soundtrack would change the audible
    // original mix even when the retained clip's own gain is unchanged.
    for(auto v:after){
        const auto extra=v.toObject();
        if(extra["assetId"]!=picture["assetId"]||extra["id"]==actual["id"]||
            (extra["track"]!="audio"&&extra["track"]!="voice")||extra["disabled"].toBool()||
            extra["volume"].toDouble(1)<=0)continue;
        const auto a=extra["startMs"].toInteger(),b=actual["startMs"].toInteger();
        const auto al=extra["durationMs"].toInteger(),bl=actual["durationMs"].toInteger();
        require(a>=0&&b>=0&&al>0&&bl>0&&al<=std::numeric_limits<qint32>::max()&&bl<=std::numeric_limits<qint32>::max()&&
            a<=std::numeric_limits<qint32>::max()&&b<=std::numeric_limits<qint32>::max(),"原声位置无法核对");
        require(a+al<=b||b+bl<=a,
            "原声存在额外重叠声轨");
    }
}
void verifySpeechCoverage(const QJsonObject&basis,const QJsonObject&original,const QJsonObject&draft){
    const auto scope=basis["speechScope"].toObject(),study=basis["speechStudy"].toObject(),audits=basis["speechMargins"].toObject();
    const auto old=original["clips"].toArray(),rows=draft["clips"].toArray();const auto proofs=basis["sourceProof"].toObject();
    const auto all=basis["allSpeechCoverage"].toBool();
    require(basis["speechStudy"].isObject(),"发言证据不足，请确认保留范围");
    struct Piece{QString id,asset;SourceInterval src;qint64 at,len;double rate;};
    require(rows.size()<=1200&&old.size()<=1200,"片段过多，请分批核对原话");
    QList<Piece> originals;
    for(auto v:rows){
        const auto c=v.toObject();const auto lane=c["track"].toString(),aid=c["assetId"].toString();
        if(c["disabled"].toBool()||(lane!="video"&&lane!="audio"&&lane!="voice"))continue;
        const auto a=asset(draft,aid);
        if(lane=="video"&&a["hasAudio"].toBool()&&Edit::isImportedAsset(a)){
            require(scope.contains(aid)&&proofs.contains(aid),"所选原声音源未获核对");
            const auto before=asset(original,aid);
            require(before["hasAudio"]==a["hasAudio"]&&before["audioStream"]==a["audioStream"],"原声音轨已变化");
            const auto s=sourceAudioRow(c,rows);require(!s.isEmpty(),"原声被分离或失配");
            const auto span=audioInterval(s);const auto at=exactMs(s["startMs"]),len=exactMs(s["durationMs"]);
            require(inside(scope[aid].toArray(),span.left,span.right)&&at>=0&&bounded(at,at+len),"所选发言超出授权源区间");
            require(s["volume"].toDouble(1)>0&&std::isfinite(AudioMix::gain(s))&&AudioMix::gain(s)>0,"发言被静音");
            // Don't claim the original words from altered stems/new processors,
            // or time-stretch/reverse them as a way to meet the film duration.
            auto integrity=basis;integrity["sourceRateUnchanged"]=true;integrity["sourceTimbreUnchanged"]=true;
            verifyStrictOriginalSound(integrity,old,rows,before,c);
            originals.append({s["id"].toString(),aid,span,at,len,s["speed"].toDouble(1)});
        }else if(lane=="video"&&scope.contains(aid))require(false,"草稿丢失原声音轨");
    }
    // A duplicate can enter as an overlapping second video, or through another
    // import ID pointing at the same bytes. The old check covered audio IDs only.
    for(const auto&p:originals)for(auto v:rows){
        const auto c=v.toObject();const auto id=c["assetId"].toString(),lane=c["track"].toString();
        if(c["id"]==p.id||c["disabled"].toBool()||!(lane=="audio"||lane=="voice"||(lane=="video"&&!c["audioDetached"].toBool()))||
            c["volume"].toDouble(1)<=0||id.isEmpty()||proofs[id].toObject()["sha256"]!=proofs[p.asset].toObject()["sha256"])continue;
        const auto at=exactMs(c["startMs"]),len=exactMs(c["durationMs"]);
        require(at>=0&&bounded(at,at+len)&&(at+len<=p.at||p.at+p.len<=at),"原声存在额外重叠声轨");
    }
    bool heard=false;
    for(auto it=scope.begin();it!=scope.end();++it){
        const auto aid=it.key();const auto facts=study[aid].toObject(),audit=audits[aid].toObject();
        for(const auto &value:it.value().toArray()){
            const auto roi=value.toObject();const qint64 l=exactMs(roi["startMs"]),h=exactMs(roi["endMs"]);
            require(bounded(l,h),"原声音源范围无法核对");
            QList<Piece> cut;for(const auto&p:originals)if(p.asset==aid&&p.src.left>=l&&p.src.right<=h)cut.append(p);
            if(cut.isEmpty()&&!all)continue;
            bool hasWords=false;
            for(auto v:facts["speech"].toArray()){
                const auto s=v.toObject();hasWords|=exactMs(s["startMs"])>=l&&exactMs(s["endMs"])<=h;
            }
            hasWords&=facts["observed"].toBool()&&inside(facts["sourceRanges"].toArray(),l,h);
            // Without a sufficient immutable observation, keep the whole ROI.
            // Never treat an empty transcript, a number, or unverified ASR time
            // as the end of a sentence. Non-silent unrecognized tails stay in.
            qint64 left=l,right=h;bool silenceProved=false;QJsonArray liveSpans;
            if(audit["stream"]==0&&audit["channels"].toInt()>0)
                for(auto v:audit["ranges"].toArray()){
                    const auto m=v.toObject();
                    if(exactMs(m["startMs"])!=l||exactMs(m["endMs"])!=h||!m["activity"].isArray())continue;
                    const auto live=m["activity"].toArray();
                    if(live.isEmpty()){silenceProved=true;break;}
                    if(hasWords){
                        const auto a=exactMs(live.first().toObject()["startMs"]),b=exactMs(live.last().toObject()["endMs"]);
                        if(a>=l&&b<=h&&b>a){left=qMax(l,a-80);right=qMin(h,b+80);liveSpans=live;}
                    }
                    break;
                }
            if(silenceProved){require(!hasWords||!all,"本机转录与全声道静音矛盾，请核对");continue;}
            // Once an utterance is selected, protect its entire original time
            // coordinate, including interior pauses. Contiguous, identically
            // mapped split rows are equivalent to one take. Reordering isn't.
            // Only separate two utterances when a genuinely silent gap is also
            // certified as a sentence boundary by both local decoders. With
            // disagreement/clamped timing, the undecided unit stays intact.
            QList<SourceInterval> units;auto unitStart=left;
            for(qsizetype k=1;k<liveSpans.size();++k){
                const auto prev=exactMs(liveSpans[k-1].toObject()["endMs"]);
                const auto next=exactMs(liveSpans[k].toObject()["startMs"]);
                if(next-prev<800)continue;
                const auto mid=prev+(next-prev)/2;bool ended=false,started=false,cross=false;
                for(auto v:facts["speech"].toArray()){
                    const auto q=v.toObject();const auto a=exactMs(q["startMs"]),b=exactMs(q["endMs"]);
                    cross|=a<mid&&b>mid;
                    if(!q["boundaryObserved"].toBool())continue;
                    ended|=q["sentenceEnd"].toBool()&&a<prev&&b<=mid&&b>=prev-240;
                    started|=a>=mid&&a<=next+240&&b>next;
                }
                if(ended&&started&&!cross){units.append({unitStart,prev+80});unitStart=next-80;}
            }
            units.append({unitStart,right});
            std::sort(cut.begin(),cut.end(),[](const auto&a,const auto&b){return a.src.left<b.src.left;});
            for(const auto&unit:units){
                bool touches=false;for(const auto&p:cut)touches|=p.src.left<unit.right&&p.src.right>unit.left;
                if(!all&&!touches)continue;
                qint64 through=unit.left,nextAt=-1;double rate=-1;
                for(const auto&p:cut){
                    if(p.src.right<=unit.left||p.src.left>=unit.right)continue;
                    require((nextAt<0?p.src.left<=unit.left:(p.src.left==through&&p.at==nextAt&&p.rate==rate)),
                        "发言有缺口或顺序改变，请保留完整原话");
                    through=p.src.right;nextAt=p.at+p.len;rate=p.rate;
                }
                require(through>=unit.right,"发言可能被截断，请保留完整区间或调整片长");
                if(hasWords)for(auto v:facts["speech"].toArray()){
                    const auto q=v.toObject();heard|=exactMs(q["startMs"])<unit.right&&exactMs(q["endMs"])>unit.left;
                }
            }
        }
    }
    require(heard,"未能证实入选发言，请指明要保留的原话");
}
}
void CreativeAuthority::verifyProtected(const QJsonObject&basis,const QJsonObject&original,const QJsonObject&draft){
    const auto before=original["clips"].toArray(),after=draft["clips"].toArray();
    if(basis["speechCoverage"].toBool())verifySpeechCoverage(basis,original,draft);
    for(auto v:basis["protectedIds"].toArray()){
        const auto id=v.toString();const auto i=indexOfId(before,id),j=indexOfId(after,id);
        require(i>=0&&j>=0&&before.at(i)==after.at(j),"原话要求保留的片段已改变");
    }
    for(auto v:basis["protectedTracks"].toArray())require(rowsForTrack(original,v.toString())==rowsForTrack(draft,v.toString()),"原话要求保留的轨道已改变");
    require(!basis["sourceSoundConflict"].toBool(),"原声保护要求相互冲突");
    const bool strictSound=basis["sourceGainUnchanged"].toBool()||basis["sourceSignalUnchanged"].toBool()||
        basis["sourceRateUnchanged"].toBool()||basis["sourceTimbreUnchanged"].toBool()||
        basis["sourceSpanUnchanged"].toBool()||basis["sourceTimelineDurationUnchanged"].toBool()||basis["sourcePositionUnchanged"].toBool();
    const bool noMusic=basis["forbidNewMusic"].toBool(),noCaption=basis["forbidNewCaption"].toBool(),noVoice=basis["forbidNewVoice"].toBool();
    const bool noTransition=basis["forbidNewTransition"].toBool();
    for(auto v:after){
        const auto c=v.toObject();const auto id=c["id"].toString(),track=c["track"].toString();
        if(noTransition&&!c["transition"].toObject().isEmpty()){
            const auto prior=indexOfId(before,id);
            require(prior>=0&&before.at(prior).toObject()["transition"]==c["transition"],"草稿新增了明确禁止的转场");
        }
        if(indexOfId(before,id)<0){
            require(!(noCaption&&track=="subtitle")&&!(noVoice&&track=="voice"),"草稿新增了明确禁止的字幕或旁白");
            const auto a=asset(draft,c["assetId"].toString());
            const bool soundEffect=c["libraryAudioKind"]=="effect"||a.contains("generatedSound")||!c["separatedFrom"].toString().isEmpty();
            require(!(noMusic&&track=="audio"&&!soundEffect),"草稿新增了明确禁止的配乐");
        }
        if((basis["keepSourceSound"].toBool()||strictSound)&&track=="video"&&!c["disabled"].toBool()){
            const auto a=asset(draft,c["assetId"].toString());
            const auto originalAsset=asset(original,c["assetId"].toString());
            if(strictSound&&!originalAsset.isEmpty()&&originalAsset["kind"]=="video")
                require(originalAsset["hasAudio"].isBool()&&a["hasAudio"]==originalAsset["hasAudio"],"原片音轨信息需核对");
            if(a["hasAudio"].toBool()){
                if(basis["keepSourceSound"].toBool()){
                    bool retained=c["volume"].toDouble(1)>0&&!c["audioDetached"].toBool();
                    if(c["audioDetached"].toBool()){
                        // An independently separated equivalent original audio
                        // track is still original sound, not replacement music.
                        for(auto row:after){const auto sound=row.toObject();
                            retained|=sound["track"]=="audio"&&sound["separatedFrom"]==c["id"]&&sound["assetId"]==c["assetId"]&&
                                sound["startMs"]==c["startMs"]&&sound["inMs"]==c["inMs"]&&sound["durationMs"]==c["durationMs"]&&
                                sound["speed"].toDouble(1)==c["speed"].toDouble(1)&&!sound["disabled"].toBool()&&sound["volume"].toDouble(1)>0;
                        }
                    }
                    require(retained,"草稿未保留要求的原声");
                }
                if(strictSound&&!originalAsset.isEmpty())verifyStrictOriginalSound(basis,before,after,originalAsset,c);
            }
        }
    }
}
bool CreativeAuthority::allowedCommand(const QString&type,bool exportAllowed){
    return EditPlan::timelineCommand(type)||(exportAllowed&&type=="export");
}

namespace {
QJsonValue stripPrivate(const QJsonValue&value){
    if(value.isArray()){
        QJsonArray out;for(auto v:value.toArray())out.append(stripPrivate(v));return out;
    }
    if(value.isObject()){
        QJsonObject out;const auto obj=value.toObject();
        static const QSet<QString> hidden{"path","filePath","proxyPath","sourcePath","outputPath","directory","root","thumbnail","filmstrip",
            "waveform","contentId","contentSignature","signature","sourceKey","sha256","endpoint","apiKey","token","credentials","cacheDir","references",
            "history","manualEdits","conversation","memories","sourceDescriptors","sourceProof","sourcePaths","speechReference","attachmentPaths","attachments","ref"};
        for(auto it=obj.constBegin();it!=obj.constEnd();++it)if(!hidden.contains(it.key()))out.insert(it.key(),stripPrivate(it.value()));
        return out;
    }
    // Free-text captions and user's natural prompt remain intact. Machine
    // file locations are represented only by the permitted schema fields.
    return value;
}
}
QJsonObject CreativeAuthority::providerRequest(const QJsonObject&req){
    QJsonObject out;
    if(req["creativeStudyOnly"].toBool()&&req["readEvidence"].isObject()){
        for(auto key:{"op","connection","progressToken","planRequestId","prompt","executionMode","sourceStudy","creativeAuthority","creativeStudyOnly","readEvidence"})
            if(req.contains(key))out.insert(key,QString(key)=="connection"?req[key]:stripPrivate(req[key]));
        const auto original=req["project"].toObject();
        out["project"]=QJsonObject{{"id",original["id"]},{"revision",original["revision"]}};
        return out;
    }

    for(auto key:{"op","connection","progressToken","planRequestId","prompt","editorSkill","sourceStudy","timelineRebuild","sceneNarration",
                 "style","guidance","playheadMs","selectedClipId","selectedClipIds","completedUntilMs","remainingCommands",
                 "analysis","sourceVoiceRequested","sourceVoiceReference","motionCuts","pictureEndMs","editingTargets",
                 "executionMode","requiresTimelineEdit","verifiedSteps","executionFeedback","pendingExport","technicalReview","audioNotices",
                 "planFeedback","reviewRevision","isSteering","manualContinuation"})
        if(req.contains(key))out.insert(key,QString(key)=="connection"?req[key]:stripPrivate(req[key]));
    const bool visualTextStudy=req["creativeStudyOnly"].toBool()&&req["sourceStudy"].toBool()&&
        TypedIntent::readNeedsVisualText(req["prompt"].toString());
    // Always remove raw low candidates and local frame hashes from the
    // provider view. Only a verified source-text inquiry may receive the
    // bounded, explicitly uncertain independent-observation projection.
    if(out.contains("analysis"))out["analysis"]=VisualTextEvidence::stripped(out["analysis"]);
    if(visualTextStudy){
        out["visualTextStudy"]=true;
        out["visualTextCandidates"]=VisualTextEvidence::candidates(req["analysis"].toArray());
    }
    const auto sourceStyle=req["style"].toObject();
    QJsonObject style;
    for(auto key:{"id","name","writing","writingExample","learnedWritingExample","pace","voice","editNotes","referenceStudy"})
        if(sourceStyle.contains(key))style.insert(key,stripPrivate(sourceStyle[key]));
    const auto sourceFeatures=sourceStyle["features"].toObject();
    QJsonObject features;for(auto key:{"rateWPM","addressStyle","questionStyle","exclamationStyle"})
        if(sourceFeatures.contains(key))features.insert(key,sourceFeatures[key]);
    if(!features.isEmpty())style["features"]=features;
    out["style"]=style;
    const auto original=req["project"].toObject();
    QJsonObject project;for(auto key:{"id","revision","width","height","fps","clips","markers","workRange","exportSegments"})
        if(original.contains(key))project.insert(key,stripPrivate(original[key]));
    QJsonArray assets;
    for(auto v:original["assets"].toArray()){
        const auto a=v.toObject();QJsonObject row;
        for(auto key:{"id","editRef","kind","name","durationMs","width","height","fps","hasAudio","inTimeline","sourceAvailable","analysisStatus",
                     "motion","graphic","sticker","audioLibrary","audioSampleRate","audioChannels"})
            if(a.contains(key))row.insert(key,stripPrivate(a[key]));
        if(row["name"].isString()){
            auto name=row["name"].toString();if(name.contains('/')||name.contains('\\'))row["name"]=name.section(QRegularExpression("[/\\\\]"),-1);
        }
        assets.append(row);
    }
    project["assets"]=assets;out["project"]=project;
    const auto catalog=req["library"].toObject();
    QJsonObject library;for(auto key:{"audio","stickers","transitions","onlineAudio","generatedSounds","voices"})
        if(catalog.contains(key))library.insert(key,stripPrivate(catalog[key]));
    out["library"]=library;
    out["creativeAuthority"]=true;
    if(req["creativeStudyOnly"].toBool())out["creativeStudyOnly"]=true;
    return out;
}
