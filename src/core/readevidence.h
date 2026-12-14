#pragma once
#include <QHash>
#include "scopeevidence.h"
#include "../ownerlocator.h"
#include "core/edits.h"
#include "core/visualtextevidence.h"
#include "core/nativevisualevidence.h"
#include "core/observationneed.h"
#include "media/speechevidence.h"
#include "common.h"
#include <QJsonArray>
#include <QRegularExpression>
#include <QSet>
#include <QMap>
#include <cmath>
#include <limits>

// Explicitly read-only evidence selection. This contract cannot authorize
// any edit, export, source mutation or cross-project access.
namespace ReadEvidence {
inline bool enabled(){return qEnvironmentVariable("ANTCUT_READ_EVIDENCE_SELECTION_ENABLE")=="1";}
inline QJsonObject legacyModes(QString prompt) {
    static const QRegularExpression quoted(QStringLiteral(R"re(「([^」]*)」|“([^”]*)”|"([^"]*)"|『([^』]*)』)re"));
    static const QRegularExpression split(QStringLiteral("[，,。；;！？!?\\n]+"));
    static const QRegularExpression howTo(QStringLiteral(
        "^(?:请问|请|麻烦|我想知道)?(?:怎么|如何|怎样)(?:在(?:剪辑蚁|这里|应用里|软件里))?(?:使用|设置|操作|调整|添加|删除|裁剪|剪辑|静音|导出|生成|修改|提取|关闭|打开|切换|选中|转录|听写|识别)"));
    static const QRegularExpression deferred(QStringLiteral("^(?:(?:我|我们)(?:会|打算|准备|计划)?(?:稍后|晚点|以后|回头|明天|下次)|(?:稍后|晚点|以后|回头|明天|下次)(?:我|我们))"));
    static const QRegularExpression actualSpeech(QStringLiteral(
        R"((?:原话|实际台词|真实台词|口播内容|语音内容|声音内容|原声内容|听写|转录|说(?:了|的|的是|些什么|什么|的是啥|啥|过)|讲(?:了|的|的是|什么)|念(?:了|的|的是|什么)|听(?:到|见|清|出来)|听听|听一下|只听|对白(?:内容|是什么)|台词(?:是什么|说|内容)|原声.{0,8}(?:在讲|在说|说话|句子|几句话)))"));
    static const QRegularExpression visualObject(QStringLiteral("画面|屏幕|镜头|原片|原视频|视频里|视频中|字卡|招牌|这一帧|那一帧|开头那帧|最后一帧|截图"));
    static const QRegularExpression actualText(QStringLiteral("文字内容|字样|哪些字|哪几个字|那几个字|那两字|这几个字|字卡|招牌|写(?:着|了|的|的是|上)|读出|字幕内容|那行字|文字是什么|字是什么"));
    static const QRegularExpression textProperty(QStringLiteral("颜色|色彩|字体|位置|大小|字号|排版|对齐|字形|字数|字符数量"));
    static const QRegularExpression literalGoal(QStringLiteral("写(?:着|了|的是|的是什么|的啥)|文字内容|哪些字|哪几个字|读出|文字是什么|招牌写|字卡"));
    static const QRegularExpression compare(QStringLiteral("一致|相同|一样|对照|对比|比较|对应|吻合|是否相符|有区别"));
    static const QRegularExpression sourceAudio(QStringLiteral("原声|原音|原话|语音|口播|声音|音频|台词|对白"));
    static const QRegularExpression literalCheck(QStringLiteral("是否|有没有|有无|是不是|确切|准确|出现|说过|听到|写着|写了"));
    static const QRegularExpression excluded(QStringLiteral("^(?:不看|不读|不用看|不要看|不需要看|不听|不用听|不要听|不需要听)"));
    if(howTo.match(prompt.trimmed()).hasMatch())return {};
    QString plain=prompt;plain.replace(quoted,QStringLiteral(" 引文 "));
    bool speech=false,visual=false,relation=false,voiceNoun=false,frameNoun=false,sourceContext=false;
    QStringList current;
    for(auto part:plain.split(split,Qt::SkipEmptyParts)){
        part=part.trimmed();if(part.isEmpty()||deferred.match(part).hasMatch())continue;
        current.append(part);
        if(excluded.match(part).hasMatch()&&!compare.match(part).hasMatch())continue;
        if(QRegularExpression("^(?:你|您|助手|AI)(?:刚才|之前|上一轮|上次)?(?:说|讲|提)").match(part).hasMatch()&&
            !sourceAudio.match(part).hasMatch())continue;
        voiceNoun|=sourceAudio.match(part).hasMatch();frameNoun|=visualObject.match(part).hasMatch();
        sourceContext|=sourceAudio.match(part).hasMatch()||visualObject.match(part).hasMatch()||containsAny(part,{"视频","片段","素材","录音","他","她","说话人","旁白","人物"});
        relation|=compare.match(part).hasMatch();
        const bool editorCaptionOnly=part.contains("字幕")&&containsAny(part,{"现有","已有","时间线","字幕轨","第一行","第1行","第二行","第2行"})&&
            !sourceAudio.match(part).hasMatch()&&!containsAny(part,{"听","原片","原视频","画面里","现场","人物"});
        speech|=actualSpeech.match(part).hasMatch()&&!editorCaptionOnly;
        const bool actualFrame=!editorCaptionOnly&&visualObject.match(part).hasMatch()&&actualText.match(part).hasMatch();
        visual|=actualFrame&&!textProperty.match(part).hasMatch();
    }
    const auto all=current.join("，");
    // A cross-modal question is one observation purpose, even when the
    // second clause omits its subject or refers to an existing editor cue.
    if(relation&&voiceNoun&&(visual||speech||all.contains("字幕")))speech=true;
    if(relation&&frameNoun&&actualText.match(all).hasMatch()&&voiceNoun)visual=true;
    speech&=sourceContext;
    if(!speech&&!visual)return {};
    QJsonObject result{{"version",1},{"speech",speech},{"visual",visual},{"compare",speech&&visual&&relation},
        {"captionCompare",speech&&!visual&&relation&&all.contains("字幕")},
        {"exactFact",relation||literalCheck.match(all).hasMatch()}};
    const auto q=quoted.match(prompt);
    if(q.hasMatch()&&literalCheck.match(all).hasMatch()){
        for(int i=1;i<=4;++i){const auto word=q.captured(i).trimmed();
            if(!word.isEmpty()&&word.size()<=96){result["literalQuery"]=word;break;}}
    }
    return result;
}
inline QJsonObject purposeModes(const ObservationNeed::Purpose&p){
    QJsonObject m{{"version",1},{"strict",true},{"speech",p.speech},{"visual",p.visualText||p.visualScene||p.visualTone},
        {"visualText",p.visualText},{"visualScene",p.visualScene},
        {"compare",p.comparison&&p.speech&&(p.visualText||p.visualScene||p.visualTone)},
        {"captionCompare",p.captionCompare},{"exactFact",p.exactFact}};
    if(p.visualTone)m["visualTone"]=true;
    if(!p.query.isEmpty())m["literalQuery"]=p.query;
    return m;
}
inline QJsonObject strictModes(const ObservationNeed::Turn&t){
    if(!t.complete||t.currentEdit||!t.hasSource())return {};
    bool speech=false,visual=false,visualText=false,visualScene=false,visualTone=false,compare=false,captionCompare=false,exact=false;
    QSet<QString>queries;
    for(const auto&p:t.purposes){
        speech|=p.speech;visual|=p.visualText||p.visualScene||p.visualTone;visualText|=p.visualText;visualScene|=p.visualScene;visualTone|=p.visualTone;
        compare|=p.comparison;captionCompare|=p.captionCompare;exact|=p.exactFact;
        if(!p.query.isEmpty())queries.insert(p.query);
    }
    QJsonObject m{{"version",1},{"speech",speech},{"visual",visual},{"visualText",visualText},{"visualScene",visualScene},
        {"compare",compare&&speech&&visual},{"captionCompare",captionCompare},{"exactFact",exact},{"strict",true}};
    if(visualTone)m["visualTone"]=true;
    if(queries.size()==1)m["literalQuery"]=*queries.cbegin();
    return m;
}
inline QJsonObject modes(const QString&prompt){
    return ObservationNeed::strict()?strictModes(ObservationNeed::inspect(prompt)):legacyModes(prompt);
}
inline QJsonObject findAsset(const QJsonObject&doc,const QString&id){
    QJsonObject out;for(auto v:doc["assets"].toArray()){const auto a=v.toObject();if(a["id"]!=id)continue;
        if(!out.isEmpty())return {};out=a;}return out;
}
inline bool acceptsAsset(const QJsonObject&a,const QJsonObject&m){
    const auto kind=a["kind"].toString();
    return (m["visual"].toBool()&&(kind=="video"||kind=="image"))||
        (m["speech"].toBool()&&(kind=="audio"||(kind=="video"&&a["hasAudio"].toBool(true))));
}
inline QString explicitImportedLabel(const QString&prompt){
    static const QRegularExpression binLabel(
        QStringLiteral(R"(^\s*(?:(?:请|帮我|麻烦|先|只|仅|核对|查看|确认|检查|看|听|读|分析)\s*)*(?:素材库(?:里|内|中)?(?:的)?|原片|原视频|原始素材|录音素材|音频素材|素材)(?:的)?\s*(?:名为|名称为|名字为|名叫|叫作|叫做|叫)?\s*)")+
        QStringLiteral("(")+OwnerLocator::quotedPattern()+QStringLiteral(R"(|[A-Za-z]{0,4}[0-9０-９]+(?:号)?)(?:的|\s|$|(?=从|在|画面|原声|内容|说|听|有|是什么|是否|分辨率|帧率|时长|大小|编码|名称|名字)))"));
    const auto source=binLabel.match(prompt);if(!source.hasMatch())return {};
    auto name=source.captured(1);
    if(!name.isEmpty()&&!ClauseCertificate::quoteEnd(name.front()).isNull())name=OwnerLocator::unquote(name);
    return name;
}
// A read-only source question can follow an exact visible label with an
// open observation predicate (e.g. what a sign says). Writer locator
// followingAction deliberately permits only finite operation syntax; do
// not expand it or reinterpret a quoted transcript as a target.
inline QList<OwnerLocator::Literal> explicitVisibleReadLabels(const QString&prompt){
    const auto turn=ClauseCertificate::classify(prompt);
    if(!turn.complete)return {};
    static const QRegularExpression named(
        QStringLiteral(R"(^\s*(?:(?:请问|请|麻烦|帮我|只|仅|先|现在|核对|查看|确认|检查|查|看|听|分析)\s*)*)")+
        QStringLiteral("(?<role>")+OwnerLocator::rolePattern()+QStringLiteral(")\\s*(?:")+
        OwnerLocator::nameMarker()+QStringLiteral(")?\\s*(?<label>")+OwnerLocator::quotedPattern()+
        QStringLiteral(R"()\s*(?:的)?(?<tail>[^，。；！？!?
]{1,180})$)"));
    QList<OwnerLocator::Literal> result;
    for(const auto&span:turn.spans){
        const auto raw=ClauseCertificate::text(prompt,span);
        if(span.act!=ClauseCertificate::Act::QueryNow){
            const auto other=OwnerLocator::inspect(raw);if(other.hasLiteral&&!other.complete)return {};
            continue;
        }
        const auto purpose=ObservationNeed::inspectPurpose(raw,ClauseCertificate::masked(prompt,span));
        if(!purpose.source())continue;
        const auto match=named.match(raw);if(!match.hasMatch())continue;
        const auto label=OwnerLocator::unquote(match.captured("label")),role=OwnerLocator::role(match.captured("role"));
        const auto tail=ClauseCertificate::masked(raw,{match.capturedStart("tail"),match.capturedLength("tail")});
        if(!OwnerLocator::safeLiteral(label)||role.isEmpty()||
           QRegularExpression(OwnerLocator::rolePattern()+QStringLiteral("\\s*")+OwnerLocator::nameMarker()).match(tail).hasMatch())return {};
        result.append({span.start+match.capturedStart("label"),match.capturedLength("label"),OwnerLocator::Kind::ExplicitName,label,role,false});
    }
    return result;
}
inline QJsonObject scopeOne(const QString&prompt,const QJsonObject&doc,const QJsonArray&selected,qint64 playhead,const QJsonObject&m,bool mandatory=false){
    if(m.isEmpty())return {};
    auto result=QJsonObject{{"version",1},{"modes",m},{"ranges",QJsonObject{}},{"projectId",doc["id"]}};
    auto bad=[&](QString message){result["reason"]=message;return result;};
    bool anyMaterial=false;for(auto value:doc["assets"].toArray())anyMaterial|=acceptsAsset(value.toObject(),m);
    if(!anyMaterial)return bad(m["speech"].toBool()&&!m["visual"].toBool()?"当前项目没有可核对的原声。":"当前项目没有可核对的画面。");
    const auto clips=doc["clips"].toArray();
    const bool strict=m["strict"].toBool();
    auto lexical=prompt;
    // Resolve alternative complete read parses against exact visible
    // names. Missing parses are ignored, duplicate identities or distinct
    // valid domains never silently win by lookup order.
    const auto readLocators=mandatory?ObservationNeed::namedReads(prompt):QList<ObservationNeed::ReadLocator>{};
    using D=ObservationNeed::LocatorDomain;
    ObservationNeed::ReadLocator readLocator;
    QString namedOriginal,namedRow;
    if(!readLocators.isEmpty()){
        for(const auto&candidate:readLocators){
            const auto label=candidate.label;
            int count=0;QJsonObject source;
            for(auto value:doc["assets"].toArray()){
                const auto a=value.toObject();if(a["name"]!=label)continue;++count;source=a;
            }
            const auto row=OwnerLocator::resolveVisible(doc,{0,label.size(),OwnerLocator::Kind::BareLiteral,label,candidate.role,false});
            QString aid,rid;
            bool usePlaced=candidate.domain==D::Placed;
            if(candidate.domain==D::Unqualified&&row.count>0){
                if(!row.valid()||!acceptsAsset(row.asset,m))return bad("指定片段不存在或不唯一，请确认。");
                if(count>0){
                    if(count!=1||source["id"]!=row.assetId)return bad("指定名称同时对应不同素材或片段，请确认。");
                    // A row inheriting asset.name is not proof the owner
                    // requested its trimmed interval. Independently named
                    // row.text that collides with an asset name is itself
                    // ambiguous unless a domain was explicitly supplied.
                    if(row.labelSource!="asset.name")return bad("请区分原片时间和时间线片段。");
                }else usePlaced=true;
            }
            if(usePlaced){
                if(row.count==0)continue;
                if(!row.valid()||!acceptsAsset(row.asset,m))return bad("指定片段不存在或不唯一，请确认。");
                rid=row.id;
            }else{
                if(count==0)continue;
                if(count!=1||!Edit::isImportedAsset(source)||!acceptsAsset(source,m)||
                    (!candidate.role.isEmpty()&&source["kind"]!=candidate.role))return bad("指定素材不存在或不唯一，请确认。");
                aid=source["id"].toString();
                if(aid.isEmpty())return bad("指定素材不存在或不唯一，请确认。");
            }
            if(readLocator.domain!=D::None&&(namedOriginal!=aid||namedRow!=rid))
                return bad("素材名称有歧义，请确认准确名称。");
            readLocator=candidate;namedOriginal=aid;namedRow=rid;
        }
        if(readLocator.domain==D::None)return bad("指定素材或片段不存在，请确认。");
        // Neutralize every parse's complete name span before older
        // positional/file grammar. A wider alternative is not a second
        // target once the unique actual identity is proved.
        for(const auto&candidate:readLocators)
            lexical.replace(candidate.start,candidate.length,QString(candidate.length,u' '));
    }
    if(strict)lexical.replace(QRegularExpression(QStringLiteral(R"re(「[^」]*」|“[^”]*”|"[^"]*"|『[^』]*』|‘[^’]*’)re"))," 引文 ");
    if(mandatory){
        // An additional unbound bare mixed-letter/digit token could be a
        // conflicting source mention (including in an exclusion). Refuse
        // instead of widening the permission via general selection.
        static const QRegularExpression unbound(QStringLiteral(
            R"((?<![A-Za-z0-9_.-])(?=[A-Za-z0-9_-]*[A-Za-z])(?=[A-Za-z0-9_-]*[0-9])[A-Za-z0-9_-]+(?![A-Za-z0-9_.-]))"));
        static const QRegularExpression unboundNumericRole(QStringLiteral(R"((?:录音|音频|视频|素材|原片)[0-9]+(?:号)?(?=的|里|中|上|原话|原声|画面|说|讲|听|写|与|和|及|、|，|,|$))"));
        if(unbound.match(lexical).hasMatch()||unboundNumericRole.match(lexical).hasMatch())return bad("请明确素材或片段的准确名称。");
    }
    const bool explicitAudio=strict&&!m["visual"].toBool()&&
        QRegularExpression("这段录音|这份录音|这个录音|这条录音|这段音频|这条音频|这份音频|当前(?:选中的?)?(?:录音|音频)|(?:单独|独立|单个)音频|录音素材|音频素材|录音里的|音频里的").match(lexical).hasMatch();
    const auto accepts=[&](const QJsonObject&a){return acceptsAsset(a,m)&&(!explicitAudio||a["kind"]=="audio");};
    // Read-only natural speech commonly uses a bare "第一段". Give that
    // classifier the actual placed media type, never an arbitrary asset ID
    // and never in the writer's command authorization grammar.
    bool hasVideo=false;for(auto v:clips)hasVideo|=(!explicitAudio&&v.toObject()["track"]=="video");
    static const QRegularExpression bareSegment(QStringLiteral(
        "((?:倒数)?第\\s*[0-9０-９一二两三四五六七八九十]+\\s*段)(?!\\s*(?:视频|镜头|片段|素材|音频|音轨|声音|音乐|配乐|字幕|原片))"));
    auto observedPrompt=lexical;observedPrompt.replace(bareSegment,hasVideo?QStringLiteral("\\1视频"):QStringLiteral("\\1音频"));
    const auto request=ScopeEvidence::inspect(observedPrompt,!clips.isEmpty());QSet<QString> exactRows,captionRows,namedAssets,excludedNamed,excludedRows,protectedReads;
    bool explicitTarget=false;
    const bool exclusion=containsAny(lexical,{"不要看","别看","不听","不要听","排除","除了"});
    for(const auto&mention:request.mentions){
        // ScopeEvidence also recognizes writer literal names. This input
        // has deliberately masked quotes to neutral 引文: never resolve
        // that placeholder as a source. Mandatory read scope resolves only
        // the actual unmasked, independently checked literal below.
        if(mandatory&&!mention.literalName.isEmpty())continue;
        if(mention.track=="subtitle"){
            if(m["captionCompare"].toBool()&&!mention.protectedTarget){const auto id=ScopeEvidence::resolve(doc,mention);if(id.isEmpty())return bad("请确认具体字幕。");captionRows.insert(id);}
            continue;
        }
        const auto id=ScopeEvidence::resolve(doc,mention);
        if(id.isEmpty())return bad("请确认具体素材或片段。");
        if(mention.protectedTarget){
            if(exclusion)excludedRows.insert(id);else protectedReads.insert(id);
            continue;
        }
        explicitTarget=true;exactRows.insert(id);
    }
    if(exactRows.isEmpty()&&!protectedReads.isEmpty()){exactRows=protectedReads;explicitTarget=true;}
    if((request.currentObject||containsAny(lexical,{"这段视频","这段音频","这个视频","这份素材","这一条音频", "当前选中的素材","当前选中的音频"})||(strict&&containsAny(lexical,{"这段录音","这条录音","这份录音","这条音频","这份音频","当前录音"})))&&!explicitTarget){
        explicitTarget=true;
        for(auto v:selected){const auto id=v.toString();const auto r=ScopeEvidence::referenceRow(doc,id);
            if(!r.isEmpty()&&r["track"]!="subtitle"&&!r["disabled"].toBool()&&accepts(findAsset(doc,r["assetId"].toString())))exactRows.insert(id);}
        if(exactRows.isEmpty())for(auto v:clips){const auto r=v.toObject();const auto a=findAsset(doc,r["assetId"].toString());
            const auto start=r["startMs"].toInteger(-1),len=r["durationMs"].toInteger(-1);
            if(!r["disabled"].toBool()&&accepts(a)&&start>=0&&len>0&&start<=std::numeric_limits<qint64>::max()-len&&playhead>=start&&playhead<start+len)exactRows.insert(r["id"].toString());}
        if(exactRows.size()!=1)return bad("请选中要核对的片段。");
    }
    static const QRegularExpression quote(QStringLiteral(R"re(「[^」]*」|“[^”]*”|"[^"]*"|『[^』]*』)re"));
    static const QRegularExpression explicitAll(QStringLiteral(
        "(?:全部|所有|每个|逐个|逐一)(?:的|未使用的|没放入的)?(?:素材库(?:里的)?(?:素材)?|原片|原始素材)|(?:遍历|逐个检查|逐一核对)(?:整个)?素材库"));
    static const QRegularExpression negatedScope(QStringLiteral("不要|不用|别(?:看|听|查|核对|打开|读取|搜索|扫描)|无需|不需要|只看|只听|仅看|仅听|除了|排除|不查|不看|不听"));
    auto plain=lexical;plain.replace(quote," 引文 ");
    bool library=false,libraryNamed=false,positiveCollection=false;
    static const QRegularExpression collectionRead(QStringLiteral(
        "全部|所有|逐个|逐一|每个|每段|整条时间线|整个时间线|当前时间线|时间线上的|(?:哪个|哪一个|哪段|哪一段|哪些)(?:当前|现有|已有|时间线上的|项目(?:中|里)的)?(?:视频|原片|镜头|片段|素材|音频|录音)"));
    for(auto clause:plain.split(QRegularExpression("[，,。；;！？!?\\n]+"),Qt::SkipEmptyParts)){
        if(negatedScope.match(clause).hasMatch()&&!containsAny(clause,{"只看","只听","仅看","仅听"}))continue;
        positiveCollection|=collectionRead.match(clause).hasMatch()||
            (mandatory&&ObservationNeed::placedVisualReview(clause));
        library|=explicitAll.match(clause).hasMatch()||(mandatory&&
            QRegularExpression(QStringLiteral("(?:素材库|本项目(?:的|里|中)?素材)[^，。；]{0,30}(?:哪个|哪一个|哪些|哪段|哪一段)|(?:哪个|哪一个|哪些|哪段|哪一段)[^，。；]{0,18}(?:素材库|本项目(?:的|里|中)?素材)")).match(clause).hasMatch());
        libraryNamed|=containsAny(clause,{"素材库","未使用素材","没放入的素材","尚未放入"});
    }
    QSet<QString> strictPositive,strictExcluded,sourceLabelIds;
    if(mandatory){
        // Literal source labels are strict owner locators. An actual named
        // timeline row grants only its retained source window; a named bin
        // original explicitly grants its own full source-time domain.
        auto locator=OwnerLocator::inspect(readLocator.domain==D::None?prompt:lexical);
        if(locator.hasLiteral&&!locator.complete){
            const auto readLabels=explicitVisibleReadLabels(prompt);
            if(!locator.literals.isEmpty()||readLabels.size()!=1)return bad("请明确素材或片段的准确名称。");
            // The read-only target literal is independently consumed; all
            // actual source bytes/range/role are still resolved below.
            locator.literals=readLabels;locator.complete=true;
        }
        QSet<QString> literalRows;
        for(const auto&loc:locator.literals){
            // Quoted observed words are not targets. OwnerLocator only
            // recognizes a grammatical target slot, never an arbitrary quote.
            const auto resolved=OwnerLocator::resolveVisible(doc,loc);
            if(loc.protectedTarget){
                // A negative named operand can only narrow the actual scope.
                // If its identity cannot be proved, do not silently scan it.
                if(!resolved.valid())return bad("排除的片段不存在或不唯一，请确认。");
                if(exclusion)excludedRows.insert(resolved.id);
                continue;
            }
            if(!resolved.valid()||!accepts(resolved.asset))return bad("指定片段不存在或不唯一，请确认。");
            literalRows.insert(resolved.id);
        }
        if(!literalRows.isEmpty()){
            if(!exactRows.isEmpty()&&literalRows!=exactRows)return bad("片段编号与名称不一致，请确认。");
            exactRows=literalRows;explicitTarget=true;
        }
        if(!namedRow.isEmpty()){
            if(!exactRows.isEmpty()&&!exactRows.contains(namedRow))return bad("片段编号与名称不一致，请确认。");
            if(exactRows.size()>1||library||libraryNamed)return bad("请确认片段范围。");
            exactRows={namedRow};explicitTarget=true;
        }
        if(!namedOriginal.isEmpty()){
            if(!exactRows.isEmpty()||library)return bad("请区分原片时间和时间线片段。");
            sourceLabelIds.insert(namedOriginal);strictPositive.insert(readLocator.label);explicitTarget=true;
        }
        const auto name=readLocator.domain==D::None?explicitImportedLabel(prompt):QString{};
        if(!name.isEmpty()){
            if(!OwnerLocator::safeLiteral(name))return bad("请明确原片的准确名称。");
            QJsonObject match;int count=0;
            for(auto v:doc["assets"].toArray()){
                const auto a=v.toObject();
                if(a.value("name")==name){++count;match=a;}
            }
            if(count!=1||!Edit::isImportedAsset(match)||!accepts(match))return bad("指定素材不存在或不唯一，请确认。");
            const auto aid=match.value("id").toString();
            if(aid.isEmpty()||(!exactRows.isEmpty()&&std::any_of(exactRows.cbegin(),exactRows.cend(),[&](const QString&id){
                return ScopeEvidence::referenceRow(doc,id).value("assetId")!=aid;})))return bad("原片与时间线目标不一致，请确认。");
            if(!exactRows.isEmpty())return bad("请区分原片时间和时间线片段。");
            sourceLabelIds.insert(aid);strictPositive.insert(name);explicitTarget=true;
        }
    }
    if(strict){
        // Discover whole file tokens, not substrings of a different
        // filename. Chinese prefixes must be actual source-reading syntax
        // (e.g. 素材库里的) rather than an arbitrary unknown name prefix.
        static const QRegularExpression fileToken(QStringLiteral(R"([\w\p{Han}.-]+\.[A-Za-z][A-Za-z0-9]{1,9}(?![A-Za-z0-9_.-]))"),QRegularExpression::CaseInsensitiveOption);
        static const QRegularExpression sourcePrefix(QStringLiteral(
            R"(^(?:(?:请|麻烦|帮我|我想|现在|先|再|只|仅|不要|不用|别|不|核对|查看|确认|检查|看|听|读|分析|跳过|排除|查|跟|和|与|比较|对比|对照|遍历|所有|全部))*(?:(?:素材库(?:里|内|中)?(?:的)?|原片|原视频|素材|文件|视频|音频|录音)(?:名为|叫做|叫|名称为|为|是)?(?:的)?)?$)"));
        const auto bindName=[&](const QString&token,const QString&leading,bool quotedName){
            QSet<QString> candidates;
            for(auto v:doc["assets"].toArray()){
                const auto name=v.toObject().value("name").toString();if(name.isEmpty())continue;
                if(token==name||(!quotedName&&token.endsWith(name)&&
                    sourcePrefix.match(token.left(token.size()-name.size())).hasMatch()))candidates.insert(name);
            }
            if(candidates.size()!=1)return false;
            const auto name=*candidates.cbegin();int count=0;
            for(auto v:doc["assets"].toArray())if(v.toObject().value("name")==name)++count;
            if(count!=1)return false;
            const auto clause=leading.section(QRegularExpression("[，,。；;！？!?\\n]+"),-1)+
                (quotedName?QString{}:token.left(token.size()-name.size()));
            if(negatedScope.match(clause).hasMatch()&&!containsAny(clause,{"只看","只听","仅看","仅听"}))
                strictExcluded.insert(name);
            else strictPositive.insert(name);
            return true;
        };
        auto tokens=fileToken.globalMatch(plain);
        while(tokens.hasNext()){
            const auto item=tokens.next();
            if(!bindName(item.captured(),plain.left(item.capturedStart()),false))return bad("指定素材不存在或不唯一，请确认。");
        }
        static const QRegularExpression quotedToken(QStringLiteral(R"re(「[^」]*」|“[^”]*”|"[^"]*"|『[^』]*』|‘[^’]*’)re"));
        static const QRegularExpression fileNameSuffix(QStringLiteral(R"(\.[A-Za-z][A-Za-z0-9]{1,9}$)"),QRegularExpression::CaseInsensitiveOption);
        static const QRegularExpression namedPrefix(QStringLiteral(
            R"((?:素材库(?:里|内|中)?(?:的)?|原片|素材|文件|视频|音频|录音)(?:名为|叫做|叫|名称为|是|为)?[：: ]*$)"));
        auto quotes=quotedToken.globalMatch(prompt);
        while(quotes.hasNext()){
            const auto q=quotes.next();const auto before=prompt.left(q.capturedStart()),literal=q.captured().mid(1,q.capturedLength()-2);
            if(fileNameSuffix.match(literal).hasMatch()&&namedPrefix.match(before).hasMatch()&&
                !bindName(literal,before,true))return bad("指定素材不存在或不唯一，请确认。");
        }
    }
    QMap<QString,int> names;
    for(auto v:doc["assets"].toArray()){
        const auto a=v.toObject();const auto name=a["name"].toString();
        if(!accepts(a)||name.isEmpty()||(!sourceLabelIds.contains(a.value("id").toString())&&
            (name.size()<4||!name.contains('.')||!prompt.contains(name))))continue;
        bool named=false,excluded=false;
        if(strict){
            named=strictPositive.contains(name);
            excluded=strictExcluded.contains(name);
        }else for(auto clause:prompt.split(QRegularExpression("[，,。；;！？!?\\n]+"),Qt::SkipEmptyParts)){
            const auto pos=clause.indexOf(name);if(pos<0)continue;
            const auto before=clause.left(pos);
            if(negatedScope.match(before).hasMatch()&&!containsAny(before,{"只看","只听","仅看","仅听"}))excluded=true;
            else if(m["literalQuery"].toString()!=name||containsAny(before,{"素材","文件","视频","原片"}))named=true;
        }
        if(excluded)excludedNamed.insert(a["id"].toString());
        if(named){namedAssets.insert(a["id"].toString());if(++names[name]>1)return bad("请确认同名素材。");}
    }
    if(strict&&namedAssets.size()!=strictPositive.size())return bad("指定素材缺少对应内容。");
    if(mandatory&&exactRows.isEmpty()&&!namedAssets.isEmpty()&&(libraryNamed||
        QRegularExpression(QStringLiteral("(?:原片|原视频|原始素材|录音素材|音频素材|素材库)")).match(lexical).hasMatch())){
        for(const auto&aid:namedAssets)sourceLabelIds.insert(aid);
    }
    if(libraryNamed&&!library&&namedAssets.isEmpty()&&exactRows.isEmpty())
        return bad("请选中或点名要核对的素材库原片。");
    if(!namedAssets.isEmpty()&&!exactRows.isEmpty()){
        for(const auto&id:exactRows)if(!namedAssets.contains(ScopeEvidence::referenceRow(doc,id)["assetId"].toString()))
            return bad("请确认要核对的素材。");
    }
    // A natural opening/closing question supplies a bounded timeline
    // locator even without an exact number. Resolve only the unique enabled
    // edge row; never infer the rest of the film or the media bin. Existing
    // explicit numeric/named source contracts are unchanged.
    QJsonObject boundedEdge;
    QJsonArray boundedSourceRange;
    if(mandatory){
        static const QRegularExpression edgeHead(QStringLiteral(
            R"(^(?:(?:当前|整个|这条|这部|这段)?(?:片子|影片|成片|视频|时间线)(?:的)?|(?:倒数)?第\s*[0-9０-９一二两三四五六七八九十]+\s*(?:个|条|段)(?:视频|音频|片段|录音|镜头)?(?:的)?)?(前几秒|开头几秒|开场几秒|开头|开场|片首|后几秒|最后几秒|片尾几秒|结尾几秒|片尾|结尾|末尾))"));
        static const QRegularExpression anotherEdge(QStringLiteral(
            "前几秒|后几秒|开头|开场|片首|片尾|结尾|末尾|最后|从头到尾|第.{0,8}秒|第.{0,8}帧|[0-9０-９一二两三四五六七八九十半]+(?:[.．][0-9０-９]+)?(?:秒|帧)|几秒|几帧|某秒|大概|大约"));
        const auto head=ClauseCertificate::speechHead(plain);
        const auto edge=edgeHead.match(head);
        // Exact/source-relative requests keep the existing resolver. A
        // vague edge attached to a named original is not automatically
        // promoted to timeline permission. A unique explicit ordinal row
        // may instead anchor its own opening/closing.
        if(edge.hasMatch()){
            const auto suffix=head.mid(edge.capturedEnd());
            if(anotherEdge.match(suffix).hasMatch()){
                // A known explicit numeric edge is handled below. Other
                // malformed/contradictory timeline-edge phrases abstain.
                static const QRegularExpression numericSuffix(QStringLiteral(
                    R"(^\s*(?:[0-9０-９]+(?:[.．][0-9０-９]+)?|[一二两三四五六七八九十]+)\s*秒)"));
                if(!numericSuffix.match(suffix).hasMatch())return bad("请明确一个要核对的时间范围。");
            }else{
                const bool explicitOrdinal=edge.capturedStart(1)>0&&head.left(edge.capturedStart(1)).contains("第");
                if(library||libraryNamed||!namedAssets.isEmpty()||
                    (!exactRows.isEmpty()&&(!explicitOrdinal||exactRows.size()!=1))||
                    (explicitOrdinal&&exactRows.size()!=1)||
                    QRegularExpression("全部|所有|逐个|逐一|每个|每段|整条时间线|整个时间线").match(head).hasMatch())
                    return bad("请明确一个要核对的时间线片段。");
                const auto token=edge.captured(1);
                const bool leading=containsAny(token,{"前","开头","开场","片首"});
                bool useVideo=false;
                for(auto v:clips){const auto row=v.toObject();useVideo|=row["track"]=="video"&&!row["disabled"].toBool();}
                QJsonArray candidates;
                QSet<QString> candidateIds;
                QJsonObject chosen;
                qint64 boundary=leading?std::numeric_limits<qint64>::max():-1;
                int ties=0;
                for(auto v:clips){
                    const auto row=v.toObject();
                    if(row["disabled"].toBool()||row["track"]=="subtitle")continue;
                    if(useVideo&&!explicitAudio){if(row["track"]!="video")continue;}
                    else if(row["track"]!="audio"&&row["track"]!="voice")continue;
                    if(m["visual"].toBool()&&row["track"]=="video"&&row["opacity"].toDouble(1)<=0)continue;
                    const auto at=row["startMs"].toInteger(-1),length=row["durationMs"].toInteger(-1);
                    const auto rid=row["id"].toString();
                    if(rid.isEmpty()||candidateIds.contains(rid)||at<0||length<=0||length>std::numeric_limits<qint32>::max()||
                        at>std::numeric_limits<qint32>::max()-length)return bad("时间线片段范围待核对。");
                    candidateIds.insert(rid);candidates.append(row);
                    if(explicitOrdinal&&!exactRows.contains(row["id"].toString()))continue;
                    const auto edgeAt=leading?at:at+length;
                    if((leading&&edgeAt<boundary)||(!leading&&edgeAt>boundary)){
                        boundary=edgeAt;chosen=row;ties=1;
                    }else if(edgeAt==boundary)++ties;
                }
                if(chosen.isEmpty()||ties!=1)return bad("请明确要核对的开头或结尾片段。");
                const auto id=chosen["id"].toString(),aid=chosen["assetId"].toString();
                const auto asset=findAsset(doc,aid);
                if(excludedRows.contains(id)||excludedNamed.contains(aid)||!accepts(asset)||
                    !Edit::isImportedAsset(asset)||asset["kind"]=="image"||
                    (chosen["track"]=="video"&&asset["kind"]!="video")||
                    (chosen["track"]!="video"&&asset["kind"]!="audio"))return bad("请确认该时段的对应原片。");
                const auto at=chosen["startMs"].toInteger(-1),length=chosen["durationMs"].toInteger(-1);
                const auto in=chosen["inMs"].toInteger(-1),total=asset["durationMs"].toInteger(-1);
                const double rate=chosen["speed"].toDouble(1);
                if(in<0||total<=0||in>=total||!std::isfinite(rate)||rate<=0||rate>10)return bad("原片范围待核对。");
                const auto span=chosen["sourceDurationMs"].toInteger(qRound64(length*rate));
                if(span<=0||span>total-in||in>std::numeric_limits<qint32>::max()-span||
                    qAbs(double(span)-length*rate)>1.)return bad("原片时间映射待核对。");
                // An unqualified opening asks about the project's opening,
                // not an arbitrarily delayed first placed clip. Respect
                // the initial 3s window and never slide it beyond a gap.
                if(leading&&!explicitOrdinal&&at>=3000)return bad("开头没有对应片段，请指定要核对的片段。");
                const auto timelineBudget=leading&&!explicitOrdinal?3000-at:qint64(3000);
                const auto shown=qMin(length,qMin(timelineBudget,qint64(std::floor(3000./rate))));
                const auto sourceLength=qMin(span,qRound64(shown*rate));
                if(shown<=0||sourceLength<=0||sourceLength>3000)return bad("原片时间映射待核对。");
                const auto left=leading?at:at+length-shown,right=left+shown;
                for(auto v:candidates){
                    const auto row=v.toObject();
                    if(row["id"]==id)continue;
                    const auto start=row["startMs"].toInteger(),end=start+row["durationMs"].toInteger();
                    if(start<right&&end>left)return bad("该时段有重叠片段，请指定一个。");
                }
                // A natural unqualified speech question does not establish
                // that the speaker is on a camera original rather than an
                // independently enabled audio/voice row. These rows are
                // ambiguity witnesses only, never additional read targets.
                // A source explicitly bound by its ordinal keeps its own
                // role and retained-range semantics.
                if(m["speech"].toBool()&&!explicitOrdinal&&useVideo&&!explicitAudio){
                    for(auto v:clips){
                        const auto row=v.toObject();
                        if(row["disabled"].toBool()||(row["track"]!="audio"&&row["track"]!="voice"))continue;
                        const auto start=row["startMs"].toInteger(-1),duration=row["durationMs"].toInteger(-1);
                        if(start<0||duration<=0||duration>std::numeric_limits<qint32>::max()||
                            start>std::numeric_limits<qint32>::max()-duration)
                            return bad("原声来源范围待核对。");
                        const auto end=start+duration;
                        if((start<right&&end>left)||(leading&&start<left)||(!leading&&end>right))
                            return bad("该时段原声来源不唯一，请指定视频或音频。");
                    }
                }
                const auto sourceLeft=leading?in:in+span-sourceLength;
                boundedSourceRange=QJsonArray{QJsonObject{{"startMs",sourceLeft},{"endMs",sourceLeft+sourceLength}}};
                boundedEdge={{"kind",leading?"opening":"closing"},{"assetId",aid},{"clipId",id},
                    {"timelineStartMs",left},{"timelineEndMs",right},{"sourceStartMs",sourceLeft},{"sourceEndMs",sourceLeft+sourceLength}};
                exactRows.insert(id);explicitTarget=true;
            }
        }
    }
    QMap<QString,QList<QPair<qint64,qint64>>> ranges;
    const auto add=[&](const QJsonObject&a,qint64 start,qint64 len){
        const auto total=a["kind"]=="image"?qint64(3000):a["durationMs"].toInteger(-1);
        if(start<0||len<=0||total<=0||start>total||len>total-start||start+len>std::numeric_limits<qint32>::max())return false;
        ranges[a["id"].toString()].append({start,start+len});return true;
    };
    bool placedVideo=false;for(auto v:clips){const auto c=v.toObject();if(c["track"]=="video"&&!c["disabled"].toBool())placedVideo=true;}
    for(auto v:clips){
        const auto c=v.toObject();const auto aid=c["assetId"].toString();
        if(c["disabled"].toBool()||sourceLabelIds.contains(aid)||excludedNamed.contains(aid)||excludedRows.contains(c["id"].toString())||!accepts(findAsset(doc,aid))||(!exactRows.isEmpty()&&!exactRows.contains(c["id"].toString()))||
            (!namedAssets.isEmpty()&&!namedAssets.contains(aid)))continue;
        const auto a=findAsset(doc,aid);
        // A source-speech question in a video project normally concerns
        // retained camera originals, not unrelated backing/voice tracks.
        // Explicit audio material/selection can independently name those.
        if(exactRows.isEmpty()&&namedAssets.isEmpty()&&placedVideo&&c["track"]!="video"&&!explicitAudio&&
            !containsAny(prompt,{"音频素材","单独音频","音轨上的原声"}))continue;
        if(c["track"]=="video"&&c["opacity"].toDouble(1)<=0&&m["visual"].toBool())continue;
        if(c["track"]!="video"&&c["track"]!="audio"&&c["track"]!="voice")continue;
        const auto len=c["durationMs"].toInteger(-1);const double rate=c["speed"].toDouble(1);
        if(len<=0||!std::isfinite(rate)||rate<=0||rate>10||len>std::numeric_limits<qint32>::max())return bad("原片范围待核对。");
        const auto span=a["kind"]=="image"?qint64(3000):c["sourceDurationMs"].toInteger(qRound64(len*rate));
        if(!add(a,a["kind"]=="image"?0:c["inMs"].toInteger(-1),span))return bad("原片范围待核对。");
    }
    // No implicit walk over unplaced assets: an actual named original or
    // explicit library request is the only all-source observation scope.
    QSet<QString> excludedAssets;for(const auto&id:excludedRows)excludedAssets.insert(ScopeEvidence::referenceRow(doc,id)["assetId"].toString());
    if(library||!namedAssets.isEmpty())for(auto v:doc["assets"].toArray()){
        const auto a=v.toObject();const auto id=a["id"].toString();
        if(excludedAssets.contains(id)||excludedNamed.contains(id)||!accepts(a)||(!namedAssets.isEmpty()&&!namedAssets.contains(id))||
            (!exactRows.isEmpty()&&!ranges.contains(id)))continue;
        if(library||sourceLabelIds.contains(id)||(libraryNamed&&exactRows.isEmpty()&&namedAssets.contains(id))||!ranges.contains(id)){
            if(mandatory&&!Edit::isImportedAsset(a))continue;
            ranges[id].clear();if(!add(a,0,a["kind"]=="image"?3000:a["durationMs"].toInteger(-1)))return bad("原片范围待核对。");
        }
    }
    if(ranges.isEmpty())return bad("请选择有对应内容的素材。");
    if(mandatory&&ranges.size()>1&&exactRows.isEmpty()&&namedAssets.isEmpty()&&!library&&!positiveCollection)
        return bad("请指定要核对的具体原片。");
    QJsonArray timelineRows,timelineWindows;
    for(auto value:clips){
        const auto row=value.toObject();
        if(!QStringList{"video","audio","voice"}.contains(row["track"].toString())||row["disabled"].toBool()||sourceLabelIds.contains(row["assetId"].toString())||excludedRows.contains(row["id"].toString())||!ranges.contains(row["assetId"].toString())||
            (!exactRows.isEmpty()&&!exactRows.contains(row["id"].toString())))continue;
        timelineRows.append(row["id"]);
        const auto at=row["startMs"].toInteger(-1),len=row["durationMs"].toInteger(-1),sourceIn=row["inMs"].toInteger(-1);
        const double speed=row["speed"].toDouble(1);
        if(at>=0&&len>0&&at<=std::numeric_limits<qint32>::max()-len&&sourceIn>=0&&std::isfinite(speed)&&speed>0&&speed<=10){
            const auto span=row["sourceDurationMs"].toInteger(qRound64(len*speed));
            if(span>0&&sourceIn<=std::numeric_limits<qint32>::max()-span)
                timelineWindows.append(QJsonObject{{"assetId",row["assetId"]},{"clipId",row["id"]},{"startMs",at},{"durationMs",len},
                    {"sourceIn",sourceIn},{"sourceSpan",span},{"speed",speed}});
        }
    }
    result["timelineRows"]=timelineRows;result["timelineWindows"]=timelineWindows;
    QJsonArray captions;for(const auto&id:captionRows)captions.append(id);result["captionRows"]=captions;
    QJsonObject output;
    for(auto it=ranges.begin();it!=ranges.end();++it){
        auto spans=it.value();std::sort(spans.begin(),spans.end());QList<QPair<qint64,qint64>> merged;
        for(auto x:spans){if(!merged.isEmpty()&&x.first<=merged.last().second)merged.last().second=qMax(merged.last().second,x.second);else merged.append(x);}
        QJsonArray rs;for(auto x:merged)rs.append(QJsonObject{{"startMs",x.first},{"endMs",x.second}});output[it.key()]=rs;
    }
    // Bounded numeric requests are relative to the explicitly authorized
    // clip/whole named original. Multi-object project-time grammar is not
    // guessed; ask for an exact source before decoding its whole contents.
    const QRegularExpression edgeTime(QStringLiteral(
        "(前|开头|最后|末尾|结尾)\\s*([0-9０-９]+(?:[.．][0-9０-９]+)?|[一二两三四五六七八九十]+)\\s*秒"));
    static const QRegularExpression intervalTime(QStringLiteral(
        "(?:从|在)\\s*([0-9０-９]+(?:[.．][0-9０-９]+)?|[一二两三四五六七八九十]+)\\s*秒\\s*(?:到|至|—|~|～)\\s*([0-9０-９]+(?:[.．][0-9０-９]+)?|[一二两三四五六七八九十]+)\\s*秒"));
    const auto currentEdgeTime=strict?QRegularExpression(edgeTime.pattern().replace("(前|开头","(前|后|开头")):edgeTime;
    const auto edge=currentEdgeTime.match(plain),interval=intervalTime.match(plain);
    const auto milliseconds=[](QString text)->qint64{
        for(auto &ch:text)if(ch>=QChar(0xff10)&&ch<=QChar(0xff19))ch=QChar(ushort(ch.unicode()-0xff10+'0'));
        text.replace(u'．',u'.');bool ok=false;double n=text.toDouble(&ok);
        if(!ok){const auto integer=ScopeEvidence::number(text);if(integer<=0)return -1;n=integer;}
        return std::isfinite(n)&&n>=0&&n<=86400?qRound64(n*1000):-1;
    };
    if(strict&&boundedEdge.isEmpty()&&!edge.hasMatch()&&!interval.hasMatch()&&
        QRegularExpression("(?:第|前|后|在|从|最后|开头|末尾|结尾|约|大概)[^，。！？；;!?\\n]{0,10}(?:秒|帧)|[0-9０-９]{1,2}[:：][0-9０-９]{2}|这一帧|那一帧|当前帧|现在这一帧|开头那帧|最后一帧").match(plain).hasMatch())
        return bad("请指定可核对的秒数。");
    if(edge.hasMatch()||interval.hasMatch()){
        if(strict){
            auto edges=currentEdgeTime.globalMatch(plain),intervals=intervalTime.globalMatch(plain);
            int count=0;while(edges.hasNext()){edges.next();++count;}while(intervals.hasNext()){intervals.next();++count;}
            if(count!=1)return bad("请明确一个时间范围。");
        }
        // Do not accidentally scan a time range the user explicitly
        // excluded. Subtracting ranges across remapped clips is not part
        // of this pilot; ask for the positive observation interval.
        for(auto clause:plain.split(QRegularExpression("[，,。；;！？!?\\n]+"),Qt::SkipEmptyParts)){
            const auto t=currentEdgeTime.match(clause),v=intervalTime.match(clause);
            if(!t.hasMatch()&&!v.hasMatch())continue;
            const auto at=t.hasMatch()?t.capturedStart():v.capturedStart();
            const auto prefix=clause.left(at);
            if((negatedScope.match(prefix).hasMatch()&&!containsAny(prefix,{"只看","只听","仅看","仅听"}))||
                QRegularExpression("稍后|晚点|以后|回头|明天|下次").match(prefix).hasMatch())
                return bad("请明确本次允许核对的时间范围。");
        }
        if(edge.hasMatch()&&interval.hasMatch())return bad("请明确要核对的时间范围。");
        if(output.size()!=1)return bad("请确认具体片段的时间范围。");
        const auto aid=output.keys().first();const auto spans=output.value(aid).toArray();
        if(spans.size()!=1)return bad("请明确原片的一个连续时间范围。");
        const auto span=spans.first().toObject();const auto start=span["startMs"].toInteger(-1),end=span["endMs"].toInteger(-1);
        double rate=1;
        if(strict&&exactRows.isEmpty()&&!library&&!libraryNamed&&!sourceLabelIds.contains(aid)){
            // A bounded timeline query requires one actual placed clip.
            // A named-but-unplaced original legitimately uses source time.
            QJsonObject onlyRow;int rowCount=0;
            for(auto v:timelineWindows){
                const auto w=v.toObject();if(w["assetId"]!=aid)continue;
                onlyRow=w;++rowCount;
            }
            if(rowCount>1)return bad("请选择具体片段。");
            if(rowCount==1)rate=onlyRow["speed"].toDouble(1);
        }
        if(!exactRows.isEmpty()){
            if(exactRows.size()!=1)return bad("请确认具体片段的时间范围。");
            const auto target=ScopeEvidence::referenceRow(doc,*exactRows.cbegin());
            rate=target["speed"].toDouble(1);
        }
        if(start<0||end<=start||!std::isfinite(rate)||rate<=0||rate>10)return bad("原片范围待核对。");
        qint64 left=start,right=end;
        if(edge.hasMatch()){
            const auto requested=milliseconds(edge.captured(2));
            if(requested<=0)return bad("请明确要核对的秒数。");
            const auto n=qRound64(requested*rate);if(n<=0||n>end-start)return bad("所选时间超出片段范围，请确认。");
            if(edge.captured(1)=="前"||edge.captured(1)=="开头")right=start+n;else left=end-n;
        }else{
            const auto a=milliseconds(interval.captured(1)),b=milliseconds(interval.captured(2));
            if(a<0||b<=a)return bad("请确认时间范围起止。");
            const auto x=qRound64(a*rate),y=qRound64(b*rate);
            if(x<0||y<=x||y>end-start)return bad("所选时间超出片段范围，请确认。");
            left=start+x;right=start+y;
        }
        output[aid]=QJsonArray{QJsonObject{{"startMs",left},{"endMs",right}}};
    }
    if(!boundedEdge.isEmpty()){
        const auto aid=boundedEdge["assetId"].toString();
        if(output.size()!=1||!output.contains(aid)||output.value(aid).toArray().size()!=1)
            return bad("原片时间范围待核对。");
        output[aid]=boundedSourceRange;
        result["boundedEdge"]=boundedEdge;
    }
    result["ranges"]=output;
    if(strict)result["explicitTarget"]=explicitTarget||!namedAssets.isEmpty();
    return result;
}

// A scope is still a frozen v1 host contract. Strict extensions partition
// its existing range map by independently authorized source modalities.
// One record per asset is the native storage boundary; if one asset needs
// two *different* ranges we abstain until that boundary supports them.
inline QJsonObject scope(const QString&prompt,const QJsonObject&doc,const QJsonArray&selected,qint64 playhead,bool mandatory=false,bool localContent=false){
    if(!mandatory&&!ObservationNeed::strict())return scopeOne(prompt,doc,selected,playhead,legacyModes(prompt));
    const auto turn=ObservationNeed::inspect(prompt);
    auto m=strictModes(turn);if(m.isEmpty())return {};
    QJsonObject out{{"version",1},{"modes",m},{"projectId",doc["id"]},{"ranges",QJsonObject{}},{"strict",true}};
    auto bad=[&](QString reason){out["reason"]=reason;out["ranges"]=QJsonObject{};return out;};
    if(turn.unknown)return bad("请明确本次核对范围。");
    QJsonObject ranges,assetModes;
    QJsonArray requirements,timelineRows,timelineWindows,captionRows,boundedEdges;
    QSet<QString> independentSpeech,independentVisual;
    bool localLoss=false;
    for(auto p:turn.purposes){
        if(!p.source())continue;
        const bool loss=localContent&&ObservationNeed::contentLossQuestion(p.text)&&p.visualScene&&!p.visualText&&!p.visualTone&&!p.speech;
        // The hypothetical broad removal may lose visual or audible
        // information. Only the same independently resolved source is
        // eligible; respect any explicit modality exclusions.
        bool audioExcluded=false;for(const auto&excluded:turn.exclusions)
            audioExcluded|=ObservationNeed::matches(excluded,"听|原声|原音|声音|音频|录音|口播|台词|对白");
        if(loss&&!audioExcluded)p.speech=true;
        bool textExcluded=false;for(const auto&excluded:turn.exclusions)
            textExcluded|=ObservationNeed::matches(excluded,"读|文字|字幕|字卡|OCR|看|画面|镜头|屏幕");
        if(loss&&!textExcluded)p.visualText=true;
        if(mandatory)for(const auto&excluded:turn.exclusions){
            const auto literal=OwnerLocator::inspect(excluded);
            if(ObservationNeed::sourceAnchor(excluded)||literal.hasLiteral)continue;
            // A prohibition of an entire modality has no target-specific
            // exception. Do not derive a conflicting observation from it.
            const bool speech=ObservationNeed::matches(excluded,"听|原声|原音|声音|音频|录音|口播|台词|对白");
            const bool visual=ObservationNeed::matches(excluded,"看|画面|镜头|屏幕|图像|原片|原视频");
            if((p.speech&&speech)||((p.visualText||p.visualScene||p.visualTone)&&visual))
                return bad("本次观察要求与排除项冲突，请确认。");
        }
        // Only observation-bearing clauses and actual read prohibitions get
        // into the range resolver. Owner's future/edit/help text can't widen it.
        const auto per=purposeModes(p);
        const auto scoped=scopeOne(p.text+(turn.exclusions.isEmpty()?QString{}:"，"+turn.exclusions.join("，")),doc,selected,playhead,per,mandatory);
        if(!scoped["reason"].toString().isEmpty())return bad(scoped["reason"].toString());
        const auto r=scoped["ranges"].toObject();
        if(r.isEmpty())return bad("请明确原片范围。");
        QJsonArray purposeAssets;
        bool hasSpeech=false,hasVisual=false;
        for(auto it=r.constBegin();it!=r.constEnd();++it){
            const auto a=findAsset(doc,it.key());const auto kind=a["kind"].toString();
            const bool speech=p.speech&&(kind=="audio"||(kind=="video"&&a["hasAudio"].toBool(!loss)));
            const bool visual=(p.visualText||p.visualScene||p.visualTone)&&(kind=="video"||kind=="image");
            if(!speech&&!visual)return bad("请确认素材的对应内容。");
            if(ranges.contains(it.key())&&ranges[it.key()]!=it.value())return bad("请分开核对不同时间段。");
            // A clause with both modalities and multiple sources is not an
            // implicit grant to scan every modality of every clip.
            if(p.speech&&(p.visualText||p.visualScene||p.visualTone)&&r.size()>1&&!p.text.contains("分别"))
                return bad("请分别指定原声和画面。");
            ranges[it.key()]=it.value();
            auto am=assetModes[it.key()].toObject();
            am["speech"]=am["speech"].toBool()||speech;
            am["visualText"]=am["visualText"].toBool()||(visual&&p.visualText);
            am["visualScene"]=am["visualScene"].toBool()||(visual&&p.visualScene);
            if(visual&&p.visualTone)am["visualTone"]=true;
            am["visual"]=am["visualText"].toBool()||am["visualScene"].toBool()||am.value("visualTone").toBool();
            assetModes[it.key()]=am;
            hasSpeech|=speech;hasVisual|=visual;
            purposeAssets.append(it.key());
            if(r.size()==1&&speech&&!visual&&scoped["explicitTarget"].toBool())independentSpeech.insert(it.key());
            if(r.size()==1&&visual&&!speech&&scoped["explicitTarget"].toBool())independentVisual.insert(it.key());
        }
        if((p.speech&&!hasSpeech&&!loss)||((p.visualText||p.visualScene||p.visualTone)&&!hasVisual))
            return bad("缺少对应的原片证据。");
        auto need=per;need["assets"]=purposeAssets;
        if(loss){
            if(!scoped.value("explicitTarget").toBool()||purposeAssets.size()!=1)return bad("请明确要评估取舍的片段。");
            need["speech"]=hasSpeech;need["localContentLoss"]=true;localLoss=true;
            if(hasSpeech)m["speech"]=true;
            if(p.visualText)m["visualText"]=true;
        }
        requirements.append(need);
        for(auto v:scoped["timelineRows"].toArray())if(!timelineRows.contains(v))timelineRows.append(v);
        for(auto v:scoped["timelineWindows"].toArray())if(!timelineWindows.contains(v))timelineWindows.append(v);
        for(auto v:scoped["captionRows"].toArray())if(!captionRows.contains(v))captionRows.append(v);
        const auto bounded=scoped.value("boundedEdge").toObject();
        if(!bounded.isEmpty()&&!boundedEdges.contains(bounded))boundedEdges.append(bounded);
    }
    if(ranges.isEmpty())return bad("请明确需要核对的原片。");
    if(m["compare"].toBool()&&independentSpeech.size()==1&&independentVisual.size()==1&&independentSpeech!=independentVisual)
        m["crossSources"]=true;
    if(localLoss)out["localContentLoss"]=true;
    out["modes"]=m;out["ranges"]=ranges;out["assetModes"]=assetModes;out["requirements"]=requirements;
    out["timelineRows"]=timelineRows;out["timelineWindows"]=timelineWindows;out["captionRows"]=captionRows;
    if(!boundedEdges.isEmpty())out["boundedEdges"]=boundedEdges;
    return out;
}
inline QJsonObject assetMode(const QJsonObject&scope,const QString&asset){
    if(scope["strict"].toBool())return scope["assetModes"].toObject().value(asset).toObject();
    return scope["modes"].toObject();
}
inline bool strictVisual(const QJsonObject&scope,const QString&asset){
    return scope["strict"].toBool()&&assetMode(scope,asset)["visual"].toBool();
}

inline bool similarLiteral(QString a,QString b){
    a=VisualTextEvidence::normalized(a);b=VisualTextEvidence::normalized(b);
    if(a==b||a.isEmpty()||b.isEmpty())return false;
    static const QRegularExpression number("[0-9]+(?:[.][0-9]+)?");
    auto x=a,y=b;x.replace(number,"#");y.replace(number,"#");
    if(x==y&&x.contains('#'))return true;
    if(a.size()==b.size()&&a.size()>=5&&a.size()<=80){
        int difference=0;for(qsizetype i=0;i<a.size();++i)difference+=a[i]!=b[i];
        return difference==1;
    }
    return false;
}
inline QJsonObject catalog(const QJsonObject&scope,const QJsonArray&refs,const QJsonObject&doc,const QString&turn){
    const auto mode=scope["modes"].toObject(),ranges=scope["ranges"].toObject();
    QJsonArray rows,proofs;
    QSet<QString> seen;QMap<QString,int> perAsset;int voice=0,visual=0;
    const auto query=VisualTextEvidence::normalized(mode["literalQuery"].toString());
    const bool cross=mode["compare"].toBool()||mode["captionCompare"].toBool();
    const auto add=[&](QString modality,QString asset,qint64 start,qint64 end,QString text,bool uncertain,const QJsonObject&extra=QJsonObject{}){
        if(text.trimmed().isEmpty()||text.size()>500||start<0||end<start||
            (!scope["strict"].toBool()&&!cross&&!query.isEmpty()&&!VisualTextEvidence::normalized(text).contains(query)&&!similarLiteral(text,query)))return;
        if(scope["strict"].toBool()){
            bool relevant=false;
            for(auto value:scope["requirements"].toArray()){
                const auto need=value.toObject();
                if(!need["assets"].toArray().contains(asset))continue;
                if(modality.startsWith("speech")&&!need["speech"].toBool())continue;
                if(modality.startsWith("visual")&&!need["visual"].toBool())continue;
                const auto q=VisualTextEvidence::normalized(need["literalQuery"].toString());
                if(q.isEmpty()||cross||VisualTextEvidence::normalized(text).contains(q)||similarLiteral(text,q)){relevant=true;break;}
            }
            if(!relevant)return;
        }
        auto &count=modality.startsWith("speech")?voice:visual;
        const auto assetMode=asset+"/"+(modality.startsWith("speech")?"speech":"visual");
        if(count>=24||perAsset.value(assetMode)>=6)return;
        const auto key=asset+"/"+modality+"/"+(modality=="visual_ocr"?QString():QString::number(start)+"/"+QString::number(end)+"/")+VisualTextEvidence::normalized(text);
        if(seen.contains(key))return;seen.insert(key);++count;++perAsset[assetMode];
        QString label="素材";
        auto assets=doc["assets"].toArray();for(qsizetype i=0;i<assets.size();++i)if(assets.at(i).toObject()["id"]==asset){label=QString("A%1").arg(i+1);break;}
        QJsonObject row{{"id",QString("O%1").arg(rows.size()+1)},{"assetId",asset},{"source",label},{"modality",modality},
            {"startMs",start},{"endMs",end},{"literal",text},{"uncertain",uncertain}};
        if(!query.isEmpty())row["literalMatch"]=VisualTextEvidence::normalized(text).contains(query);
        for(auto it=extra.constBegin();it!=extra.constEnd();++it)row[it.key()]=it.value();rows.append(row);
    };
    for(auto item:refs){
        const auto ref=item.toObject();const auto a=ref["assetId"].toString();const auto data=ref["analysis"].toObject();
        if(!ranges.contains(a)||ref["sourceRanges"]!=ranges[a]||data.isEmpty())continue;
        const auto hash=ScopeEvidence::snapshotHash(data);
        if(hash.size()!=64||ref["ref"].toString().isEmpty()||ref["signature"].toString().isEmpty()||
            (scope["strict"].toBool()&&!VisualTextEvidence::actualDigest(ref["contentId"].toString())))continue;
        proofs.append(QJsonObject{{"assetId",a},{"ref",ref["ref"]},{"signature",ref["signature"]},{"sourceDigest",ref["contentId"]},{"sourceRanges",ref["sourceRanges"]},{"recordHash",hash}});
        const auto am=assetMode(scope,a);
        if(am["visual"].toBool()&&(!scope["strict"].toBool()||data["readScopedLocalVisual"].toBool())&&VisualTextEvidence::current(data)){
            // A strict scene row may carry the actual locally measured
            // frame-average tone, not the semantic classifier's color
            // guess. A legacy or remotely enriched record is not native
            // scoped proof. No extra observation or OCR row is invented.
            const auto source=data.value("source").toString();
            const bool nativeLocalScene=scope["strict"].toBool()&&(am["visualScene"].toBool()||am["visualTone"].toBool())&&
                (source=="Apple Vision · 本地抽帧"||source=="FFmpeg + SqueezeNet + Tesseract")&&
                NativeVisualEvidence::current(data,ref.value("sourceRanges").toArray());
            if(am["visualTone"].toBool()&&nativeLocalScene){
                // Exactly one actual persisted reference per authorized asset.
                int references=0;for(auto v:refs)if(v.toObject().value("assetId")==a)++references;
                QSet<QString> tones;QSet<qint64> times;bool valid=references==1;
                qint64 first=std::numeric_limits<qint64>::max(),last=-1;
                for(auto f:data["segments"].toArray()){
                    const auto frame=f.toObject();const auto at=frame.value("sampleMs").toInteger(-1);
                    if(!VisualTextEvidence::scopedSample(ref,at)||!frame.value("visualProvider").toString().isEmpty()||
                        !NativeVisualEvidence::knownTone(frame.value("tone").toString())){valid=false;break;}
                    tones.insert(frame.value("tone").toString());times.insert(at);first=qMin(first,at);last=qMax(last,at);
                }
                const auto kind=findAsset(doc,a).value("kind").toString();
                if(valid&&!times.isEmpty()){
                    auto list=tones.values();std::sort(list.begin(),list.end());
                    const bool uncertain=list.size()!=1||(kind!="image"&&times.size()<2);
                    const auto measured=QStringLiteral("授权范围内本机抽帧平均色调（%1个采样时点）：%2").arg(times.size()).arg(list.join("、"));
                    add("visual_tone",a,first,last,measured,uncertain);
                }
            }
            for(auto f:data["segments"].toArray()){
                const auto frame=f.toObject();const auto at=frame["sampleMs"].toInteger(-1);
                if(!VisualTextEvidence::scopedSample(ref,at)||at<frame["startMs"].toInteger(-1)||at>=frame["endMs"].toInteger(-1))continue;
                if(!scope["strict"].toBool()||am["visualText"].toBool())
                    for(auto w:frame["ocr"].toArray())add("visual_ocr",a,at,at,w.toString(),false);
                if(scope["strict"].toBool()&&am["visualScene"].toBool()&&frame["visualProvider"].toString().isEmpty()){
                    const auto description=frame["description"].toString().trimmed();
                    QString scene=description;
                    if(nativeLocalScene){
                        scene=QStringLiteral("本机抽帧平均色调：")+frame.value("tone").toString();
                        // Preserve uncertain local semantic observations
                        // for object/action questions, but keep them
                        // separate from the pixel-derived color category.
                        if(!description.isEmpty()&&description.size()<=400)
                            scene+=QStringLiteral("；画面描述（不确定）：")+description;
                    }
                    add("visual_scene",a,at,at,scene,true);
                }
            }
            if(!scope["strict"].toBool()||am["visualText"].toBool())for(auto v:VisualTextEvidence::candidates(QJsonArray{ref})){
                const auto c=v.toObject();const auto times=c["sampleTimesMs"].toArray();
                if(times.size()>=2)add("visual_low",a,times.first().toInteger(),times.last().toInteger(),c["text"].toString(),true,
                    {{"distinctFrameCount",c["distinctFrameCount"]},{"sampleTimesMs",times}});
            }
        }
        if(am["speech"].toBool()){
            const auto audio=data["audio"].toObject();if(!SpeechEvidence::current(audio))continue;
            for(auto v:audio["speech"].toArray()){
                const auto c=v.toObject();if(c["soundLabel"].toBool()||!VisualTextEvidence::scopedSpeech(ref,c))continue;
                add("speech_transcript",a,c["startMs"].toInteger(),c["endMs"].toInteger(),c["text"].toString(),c["uncertain"].toBool());
            }
            for(auto v:audio["reviewCandidates"].toArray()){
                const auto c=v.toObject();if(!VisualTextEvidence::scopedSpeech(ref,c))continue;
                add("speech_candidate",a,c["startMs"].toInteger(),c["endMs"].toInteger(),c["text"].toString(),true);
            }
        }
    }
    if(mode["captionCompare"].toBool()){
        const auto timeline=scope["timelineRows"].toArray(),captionsOnly=scope["captionRows"].toArray();
        int captions=0;
        for(auto value:doc["clips"].toArray()){
            const auto row=value.toObject();const auto start=row["startMs"].toInteger(-1),len=row["durationMs"].toInteger(-1);
            const auto text=row["text"].toString();
            if(row["track"]!="subtitle"||row["disabled"].toBool()||start<0||len<=0||len>std::numeric_limits<qint32>::max()||start>std::numeric_limits<qint32>::max()-len||text.isEmpty()||text.size()>500||(!captionsOnly.isEmpty()&&!captionsOnly.contains(row["id"])))continue;
            bool relevant=false;
            for(auto value:scope["timelineWindows"].toArray()){
                const auto w=value.toObject();const auto aid=w["assetId"].toString();
                if(!timeline.contains(w["clipId"]))continue;
                const auto in=w["sourceIn"].toInteger(-1),span=w["sourceSpan"].toInteger(),at=w["startMs"].toInteger(-1),duration=w["durationMs"].toInteger();
                const double rate=w["speed"].toDouble();
                if(in<0||span<=0||at<0||duration<=0||!std::isfinite(rate)||rate<=0)continue;
                for(auto interval:ranges.value(aid).toArray()){
                    const auto source=interval.toObject();
                    const auto a=qMax(in,source["startMs"].toInteger(-1)),b=qMin(in+span,source["endMs"].toInteger(-1));
                    if(b<=a)continue;
                    const auto x=at+qBound(qint64(0),qRound64(double(a-in)/rate),duration);
                    const auto y=at+qBound(qint64(0),qRound64(double(b-in)/rate),duration);
                    if(x<start+len&&y>start){relevant=true;break;}
                }
                if(relevant)break;
            }
            if(!relevant)continue;
            rows.append(QJsonObject{{"id",QString("O%1").arg(rows.size()+1)},{"assetId",row["id"]},{"source","字幕轨"},
                {"modality","editor_caption"},{"startMs",start},{"endMs",start+len},{"literal",text},{"uncertain",false},{"timeDomain","timeline"}});
            if(++captions>=24)break;
        }
    }
    QJsonObject result{{"version",1},{"turnId",turn},{"projectId",doc["id"]},{"revision",doc["revision"]},{"scopeHash",ScopeEvidence::snapshotHash(scope)},
        {"modes",mode},{"timelineWindows",scope["timelineWindows"]},{"rows",rows},{"proofs",proofs},{"requirements",scope["requirements"]}};
    if(scope["boundedEdges"].isArray())result["boundedEdges"]=scope["boundedEdges"];
    if(scope.value("localContentLoss").toBool())result["localContentLoss"]=true;
    return result;
}
inline QJsonObject projection(const QJsonObject&c){
    QJsonArray rows;for(auto v:c["rows"].toArray()){auto r=v.toObject();r.remove("assetId");rows.append(r);}
    QJsonObject result{{"version",1},{"turnId",c["turnId"]},{"modes",c["modes"]},{"observations",rows},
        {"contract","Select existing observation id, modality, startMs, endMs, literal exactly; no new facts or writes. Unknown/missing evidence => clarify."}};
    if(c["modes"].toObject()["strict"].toBool()){
        QJsonArray purposes;
        for(auto value:c["requirements"].toArray()){
            const auto need=value.toObject();QJsonArray sources;
            for(auto item:c["rows"].toArray()){
                const auto row=item.toObject();
                if(need["assets"].toArray().contains(row["assetId"])&&!sources.contains(row["source"]))
                    sources.append(row["source"]);
            }
            QJsonObject purpose{{"sources",sources},{"speech",need["speech"]},{"visualText",need["visualText"]},{"visualScene",need["visualScene"]}};
            if(need["visualTone"].toBool())purpose["visualTone"]=true;
            if(need["literalQuery"].isString())purpose["literalQuery"]=need["literalQuery"];
            purposes.append(purpose);
        }
        result["selectionPurposes"]=purposes;
    }
    return result;
}
inline QJsonObject answer(const QJsonObject&c,const QJsonObject&reply){
    const auto mode=c["modes"].toObject();const auto rows=c["rows"].toArray();
    // Host reports the exact clamped interval, regardless of which
    // observation the planner selects. No provider-authored claim can
    // widen this statement to the whole opening, closing or film.
    QStringList boundedNotes;
    for(auto value:c["boundedEdges"].toArray()){
        const auto e=value.toObject();
        boundedNotes.append(QString("仅核对时间线 %1–%2 ms（原片 %3–%4 ms）。")
            .arg(e["timelineStartMs"].toInteger()).arg(e["timelineEndMs"].toInteger())
            .arg(e["sourceStartMs"].toInteger()).arg(e["sourceEndMs"].toInteger()));
    }
    auto unknown=[&](QString reason){return QJsonObject{{"reply",(boundedNotes+QStringList{reason}).join("\n")},{"needsInput",true},{"hostVerified",true}};};
    if(c["version"]!=1||!reply["readEvidenceSelections"].isArray()||reply["readEvidenceSelections"].toArray().size()>4)
        return unknown("请明确要核对的画面或原声片段。");
    QList<QJsonObject> voice,visual,captions;QSet<QString> selected;
    for(auto v:reply["readEvidenceSelections"].toArray()){
        const auto s=v.toObject();if(s.size()!=5||!s["id"].isString()||selected.contains(s["id"].toString()))return unknown("证据选择待核对，请明确片段。");
        QJsonObject actual;
        for(auto r:rows){const auto row=r.toObject();if(row["id"]==s["id"]){if(!actual.isEmpty())return unknown("证据编号待核对。");actual=row;}}
        for(auto k:{"id","modality","startMs","endMs","literal"})if(actual.isEmpty()||s[k]!=actual[k])return unknown("证据选择待核对，请明确片段。");
        if(mode["strict"].toBool()){
            const auto modality=actual["modality"].toString();
            if(modality=="editor_caption"){if(!mode["captionCompare"].toBool())return unknown("证据来源待核对。");}
            else{
                bool allowed=false;
                for(auto value:c["requirements"].toArray()){
                    const auto need=value.toObject();
                    if(!need["assets"].toArray().contains(actual["assetId"]))continue;
                    allowed|=modality.startsWith("speech")?need["speech"].toBool():
                        modality=="visual_scene"?need["visualScene"].toBool():modality=="visual_tone"?need["visualTone"].toBool():need["visualText"].toBool();
                }
                if(!allowed)return unknown("证据来源待核对。");
            }
        }
        selected.insert(s["id"].toString());
        if(actual["modality"].toString().startsWith("speech"))voice.append(actual);
        else if(actual["modality"]=="editor_caption")captions.append(actual);else visual.append(actual);
    }
    if(voice.size()>2||visual.size()>2||captions.size()>2)return unknown("请明确需要核对的片段。");
    const bool compare=mode["compare"].toBool();
    if(compare&&!mode["crossSources"].toBool()&&!voice.isEmpty()&&!visual.isEmpty()){
        const auto source=voice.first()["assetId"];
        for(const auto&r:voice)if(r["assetId"]!=source)return unknown("请确认要比较的同一原片。");
        for(const auto&r:visual)if(r["assetId"]!=source)return unknown("请确认要比较的同一原片。");
    }
    if(mode["captionCompare"].toBool()&&!voice.isEmpty()&&!captions.isEmpty()){
        for(const auto&caption:captions){
            bool matched=false;
            for(const auto&v:voice)for(auto item:c["timelineWindows"].toArray()){
                const auto w=item.toObject();if(w["assetId"]!=v["assetId"])continue;
                const auto in=w["sourceIn"].toInteger(-1),span=w["sourceSpan"].toInteger(),at=w["startMs"].toInteger(-1),len=w["durationMs"].toInteger();
                const auto a=v["startMs"].toInteger(-1),b=v["endMs"].toInteger(-1);
                const double rate=w["speed"].toDouble();
                if(in<0||span<=0||at<0||len<=0||!std::isfinite(rate)||rate<=0||a<in||b<=a||b>in+span)continue;
                const auto ta=at+qBound(qint64(0),qRound64(double(a-in)/rate),len);
                const auto tb=at+qBound(qint64(0),qRound64(double(b-in)/rate),len);
                if(ta<caption["endMs"].toInteger()&&tb>caption["startMs"].toInteger())matched=true;
            }
            if(!matched)return unknown("请确认字幕与原声对应的同一时间段。");
        }
    }
    const auto query=VisualTextEvidence::normalized(mode["literalQuery"].toString());
    bool missingExactLiteral=false;
    if(!query.isEmpty()){
        bool hit=false,related=false;
        for(const auto&set:{voice,visual,captions})for(const auto&r:set){
            hit|=VisualTextEvidence::normalized(r["literal"].toString()).contains(query);
            related|=similarLiteral(r["literal"].toString(),query);
        }
        if(!hit&&!related)return unknown("没有选到这段引文的可靠证据，请确认位置。");
        missingExactLiteral=!hit;
    }
    const bool missingSpeech=mode["speech"].toBool()&&voice.isEmpty(),missingVisual=mode["visual"].toBool()&&visual.isEmpty(),
        missingCaption=mode["captionCompare"].toBool()&&captions.isEmpty();
    // A model may choose relevant observations, but cannot hide known
    // contradictory candidates for the very same selected fact. Never
    // infer disagreement from arbitrary unrelated labels on one frame.
    QJsonObject conflict;
    if(mode["exactFact"].toBool())for(auto candidate:rows){
        if(!conflict.isEmpty())break;
        const auto r=candidate.toObject();
        if(selected.contains(r["id"].toString()))continue;
        for(const auto&set:{voice,visual})for(const auto&chosen:set){
            if(r["assetId"]!=chosen["assetId"])continue;
            const bool bothSpeech=r["modality"].toString().startsWith("speech")&&chosen["modality"].toString().startsWith("speech");
            const bool bothVisual=r["modality"].toString().startsWith("visual")&&chosen["modality"].toString().startsWith("visual");
            if(!bothSpeech&&!bothVisual)continue;
            const bool overlap=bothSpeech&&r["startMs"].toInteger()<chosen["endMs"].toInteger()&&r["endMs"].toInteger()>chosen["startMs"].toInteger();
            if((overlap&&r["literal"]!=chosen["literal"]&&(r["uncertain"].toBool()||chosen["uncertain"].toBool()))||
                (bothVisual&&similarLiteral(r["literal"].toString(),chosen["literal"].toString()))){
                conflict=r;break;}
        }
    }
    bool missingPurpose=false;
    if(mode["strict"].toBool()){
        for(auto value:c["requirements"].toArray()){
            const auto need=value.toObject();const auto aids=need["assets"].toArray();
            const auto q=VisualTextEvidence::normalized(need["literalQuery"].toString());
            const auto hit=[&](const QList<QJsonObject>&rows,const QString&prefix){
                for(const auto&r:rows)if(aids.contains(r["assetId"])&&r["modality"].toString().startsWith(prefix)&&
                    (q.isEmpty()||VisualTextEvidence::normalized(r["literal"].toString()).contains(q)))return true;
                return false;
            };
            // A color collection must cover every authorized source; provider
            // selection cannot hide differing colors or absent measurements.
            if(need["visualTone"].toBool())for(auto aid:aids){
                bool covered=false;for(const auto&r:visual)if(r["assetId"]==aid&&r["modality"]=="visual_tone")covered=true;
                if(!covered)missingPurpose=true;
            }
            if((need["speech"].toBool()&&!hit(voice,"speech"))||
                (need["visualText"].toBool()&&!hit(visual,"visual_ocr")&&!hit(visual,"visual_low"))||
                (need["visualScene"].toBool()&&!hit(visual,"visual_scene")))missingPurpose=true;
        }
    }
    QSet<QString> toneColors;for(const auto&r:visual)if(r["modality"]=="visual_tone")toneColors.insert(r["literal"].toString().section("：",-1));
    const bool toneConflict=toneColors.size()>1;
    bool uncertain=missingExactLiteral||!conflict.isEmpty()||toneConflict;
    const int visibleLines=qMin(4,int(voice.size()+visual.size()+captions.size())+(conflict.isEmpty()?0:1));
    const int literalBudget=visibleLines<=1?400:visibleLines==2?164:visibleLines==3?98:72;
    const auto line=[&](const QJsonObject&r){
        const auto m=r["modality"].toString();QString label;
        if(m=="editor_caption")label="现有字幕（非原声）";
        else if(m=="visual_ocr")label="画面识别";
        else if(m=="visual_low"){label="画面低置信候选";uncertain=true;}
        else if(m=="visual_tone"){label=r["uncertain"].toBool()?"本机抽帧测量（待核对）":"本机抽帧测量";uncertain|=r["uncertain"].toBool();}
        else if(m=="visual_scene"){label="本机抽帧观察（不确定）";uncertain=true;}
        else if(m=="speech_candidate"){label="原声备选转录（不确定）";uncertain=true;}
        else{label=r["uncertain"].toBool()?"本机原声转录（不确定）":"本机原声转录";uncertain|=r["uncertain"].toBool();}
        auto literal=r["literal"].toString();literal.replace(QChar(0x202e),QChar(0x0020)).replace(QChar(0x202d),QChar(0x0020));
        if(literal.size()>literalBudget){
            qsizetype offset=0;
            if(mode["strict"].toBool()&&!query.isEmpty()){
                const auto where=literal.indexOf(mode["literalQuery"].toString(),Qt::CaseInsensitive);
                if(where>=0)offset=qMax<qsizetype>(0,where-literalBudget/3);
            }
            literal=(offset>0?QString("…"):QString{})+literal.mid(offset,literalBudget)+
                (offset+literalBudget<literal.size()?QString("…"):QString{});
        }
        if(m=="visual_tone")return QString("%1 %2（采样时点 %3–%4 ms）：「%5」").arg(r["source"].toString(),label).arg(r["startMs"].toInteger()).arg(r["endMs"].toInteger()).arg(literal);
        return QString("%1 %2（%3 ms）：「%4」").arg(r["source"].toString(),label).arg(r["startMs"].toInteger()).arg(literal);
    };
    QStringList lines=boundedNotes;
    // Prioritize one actual evidence row per requested modality; then any
    // additional selected candidates. Question/uncertainty cannot disappear
    // behind a generic 200-character terminal-text truncation.
    if(!visual.isEmpty())lines<<line(visual.first());
    if(!voice.isEmpty())lines<<line(voice.first());
    if(!captions.isEmpty())lines<<line(captions.first());
    if(visual.size()>1)lines<<line(visual.at(1));
    if(voice.size()>1)lines<<line(voice.at(1));
    if(captions.size()>1)lines<<line(captions.at(1));
    if(!conflict.isEmpty()&&lines.size()<4)lines<<QStringLiteral("另一处候选：")+line(conflict);
    if(mode["captionCompare"].toBool()&&!voice.isEmpty()&&!captions.isEmpty()){
        const auto lhs=VisualTextEvidence::normalized(voice.first()["literal"].toString());
        const auto rhs=VisualTextEvidence::normalized(captions.first()["literal"].toString());
        lines<<(lhs==rhs?"选中现有字幕与原声转录文字相同。":"选中现有字幕与原声转录文字不完全相同，需核对。");
        if(lhs!=rhs)uncertain=true;
    }
    if(compare&&!voice.isEmpty()&&!visual.isEmpty()){
        const auto lhs=VisualTextEvidence::normalized(voice.first()["literal"].toString());
        const auto rhs=VisualTextEvidence::normalized(visual.first()["literal"].toString());
        const auto uncertainRow=[](const QJsonObject&r){
            return r["uncertain"].toBool()||r["modality"]=="visual_low"||r["modality"]=="speech_candidate";
        };
        if(std::any_of(voice.cbegin(),voice.cend(),uncertainRow)||std::any_of(visual.cbegin(),visual.cend(),uncertainRow)){
            lines<<"至少一项识别尚未核实，不能确认画面文字与原声一致。";uncertain=true;
        }else{
            lines<<(lhs==rhs?"两条识别结果文字相同；原声不证明画面文字。":"两条识别文字不完全相同，不能据此判断意思或事实相异。");
            if(lhs!=rhs)uncertain=true;
        }
    }
    if(mode["exactFact"].toBool()&&!selected.isEmpty())lines<<"以上仅对应所选时刻，并非整段唯一结论。";
    if(!conflict.isEmpty())lines<<"其他相关候选仍待核对。";
    if(toneConflict)lines<<"不同原片样本色调不一致。";
    if(missingExactLiteral)lines<<"未选到引文逐字一致的证据。";
    if(mode["visualTone"].toBool()&&!visual.isEmpty())lines<<"仅指抽取的样本，不代表整段或具体物体颜色。";
    if(missingVisual)lines<<(mode["visualTone"].toBool()?"没有选到可核实的画面色调。":"没有选到可核实的画面文字。");
    if(missingSpeech)lines<<"没有选到可核实的原声转录。";
    if(missingCaption)lines<<"没有选到相关现有字幕。";
    if(missingPurpose)lines<<"部分指定原片仍缺对应证据。";
    const bool needs=toneConflict||missingPurpose||missingExactLiteral||missingSpeech||missingVisual||missingCaption||(uncertain&&mode["exactFact"].toBool())||
        (!visual.isEmpty()&&std::any_of(visual.cbegin(),visual.cend(),[](const auto&r){return r["uncertain"].toBool();}))||
        (mode["strict"].toBool()&&std::any_of(voice.cbegin(),voice.cend(),[](const auto&r){return r["uncertain"].toBool()||r["modality"]=="speech_candidate";}));
    if(needs)lines<<(missingVisual?"请提供清晰截图。":missingSpeech?"请确认具体原声片段。":missingCaption?"请确认要比较的字幕。":"请核对这一段原片。");
    if(lines.size()==boundedNotes.size())return unknown("请确认要核对的原片。");
    return {{"reply",lines.join("\n")},{"needsInput",needs},{"hostVerified",true}};
}

// The native local assistant has no model for semantic importance. It can
// report literal observations, actual sampled tone and transcript candidates
// from the already reconstituted host catalog. Selection is bounded and
// deterministic; no provider may supply IDs, evidence or a completion claim.
inline QJsonObject localAnswer(const QJsonObject&c,const QString&prompt){
    const auto mode=c.value("modes").toObject();const auto req=c.value("requirements").toArray();
    QStringList lines;bool incomplete=false,uncertain=false;
    const bool loss=c.value("localContentLoss").toBool();
    const auto result=[&](QString question,bool needs){
        // Keep the purpose-specific last line visible inside the native
        // 600-char terminal limit. Evidence is never silently called complete.
        QString body=lines.join("\n");if(body.size()>450){body=body.left(447)+QStringLiteral("…");needs=true;}
        if(!question.isEmpty())body+=(body.isEmpty()?QString{}:QStringLiteral("\n"))+question;
        return QJsonObject{{"reply",body},{"needsInput",needs},{"hostVerified",true}};
    };
    if(c.value("version")!=1||!mode.value("strict").toBool()||req.isEmpty()||c.value("proofs").toArray().isEmpty())
        return result(QStringLiteral("原片证据待核对，请重新发起。"),true);
    QHash<QString,QJsonArray> ranges;QSet<QString> proofAssets;
    for(auto value:c.value("proofs").toArray()){
        const auto proof=value.toObject();const auto asset=proof.value("assetId").toString();
        if(asset.isEmpty()||proofAssets.contains(asset)||!VisualTextEvidence::actualDigest(proof.value("sourceDigest").toString())||
            proof.value("sourceRanges").toArray().isEmpty())return result(QStringLiteral("原片证据待核对，请重新发起。"),true);
        proofAssets.insert(asset);ranges.insert(asset,proof.value("sourceRanges").toArray());
    }
    if(loss&&proofAssets.size()!=1)return result(QStringLiteral("请明确要评估取舍的片段。"),true);
    for(auto v:c.value("boundedEdges").toArray()){
        const auto e=v.toObject();lines<<QString("仅核对时间线 %1–%2 ms（原片 %3–%4 ms）。").arg(e.value("timelineStartMs").toInteger()).arg(e.value("timelineEndMs").toInteger()).arg(e.value("sourceStartMs").toInteger()).arg(e.value("sourceEndMs").toInteger());
    }
    struct Option{QJsonObject row;QString family,label,text;bool uncertain=false;};
    QList<Option> options;QSet<QString> seen;
    for(auto value:c.value("rows").toArray()){
        const auto row=value.toObject();const auto m=row.value("modality").toString(),aid=row.value("assetId").toString();
        const auto a=row.value("startMs").toInteger(-1),b=row.value("endMs").toInteger(-1);
        auto literal=row.value("literal").toString();if(literal.trimmed().isEmpty()||a<0||b<a)continue;
        QString family,label;bool low=row.value("uncertain").toBool();
        if(m=="visual_tone"){family="visualTone";label="本机抽帧平均色调";}
        else if(m=="visual_scene"){
            family="visualScene";label="本机抽帧观察（语义未核实）";low=true;
            // Only the measured color portion is useful as a reliable
            // local fact. Do not repeat low-confidence object guesses.
            const auto lead=QStringLiteral("本机抽帧平均色调：");
            if(literal.startsWith(lead)){
                const auto tone=literal.mid(lead.size()).section(QStringLiteral("；"),0,0);
                literal=NativeVisualEvidence::knownTone(tone)?QStringLiteral("平均色调：")+tone:QStringLiteral("画面语义未可靠识别");
            }else literal=QStringLiteral("画面语义未可靠识别");
        }else if(m=="visual_ocr"||m=="visual_low"){
            family="visualText";label=m=="visual_low"?QStringLiteral("画面低置信候选"):QStringLiteral("画面文字识别");low|=m=="visual_low";
        }else if(m=="speech_transcript"||m=="speech_candidate"){
            family="speech";label=m=="speech_candidate"?QStringLiteral("原声备选转录"):QStringLiteral("本机原声转录");low|=m=="speech_candidate";
        }else if(m=="editor_caption"&&mode.value("captionCompare").toBool()){
            family="captionCompare";label="现有字幕（非原声）";
        }else continue;
        bool allowed=false;
        if(family=="captionCompare")allowed=true;
        else for(auto r:req){const auto need=r.toObject();if(need.value("assets").toArray().contains(aid)&&need.value(family).toBool()){allowed=true;break;}}
        if(!allowed)continue;
        if(family!="captionCompare"){
            bool inRange=false;for(auto r:ranges.value(aid)){const auto interval=r.toObject();const auto start=interval.value("startMs").toInteger(-1),end=interval.value("endMs").toInteger(-1);
                inRange|=a>=start&&b<=end&&a<end;}
            if(!inRange)continue;
        }
        // Preserve different candidate literals (including ASR disagreement)
        // rather than arbitrarily suppressing them by time of occurrence.
        const auto key=aid+"/"+family+"/"+literal;
        if(seen.contains(key))continue;seen.insert(key);
        options.append({row,family,label,literal,low});
    }
    QSet<QString> requiredFamilies;QSet<QString> represented;
    for(auto value:req){const auto r=value.toObject();for(auto a:r.value("assets").toArray())
        for(auto family:{"speech","visualText","visualScene","visualTone"})if(r.value(family).toBool())requiredFamilies.insert(a.toString()+"/"+family);}
    if(mode.value("captionCompare").toBool())requiredFamilies.insert(QStringLiteral("captionCompare"));
    QSet<QString> emitted;int emittedCount=0;
    const auto keyOf=[](const Option&o){return o.family=="captionCompare"?o.family:o.row.value("assetId").toString()+"/"+o.family;};
    const auto appendEvidence=[&](const Option&o){
        if(emittedCount>=4){incomplete=true;return;}
        auto literal=o.text;literal.replace(QChar(0x202e),QChar(' ')).replace(QChar(0x202d),QChar(' '));
        if(literal.size()>80){literal=literal.left(79)+QStringLiteral("…");incomplete=true;}
        const auto r=o.row;const auto label=o.label+(o.uncertain&&o.family!="visualScene"&&o.family!="visualText"?QStringLiteral("（待核对）"):QString{});
        lines<<QString("%1 %2（%3–%4 ms）：%5").arg(r.value("source").toString(),label).arg(r.value("startMs").toInteger()).arg(r.value("endMs").toInteger()).arg(literal);
        represented.insert(keyOf(o));emitted.insert(r.value("id").toString());uncertain|=o.uncertain;++emittedCount;
    };
    // First cover every requested source/modality with an actual row. Then
    // list alternate candidates under the same bounded answer budget.
    for(const auto&o:options)if(!represented.contains(keyOf(o)))appendEvidence(o);
    for(const auto&o:options)if(!emitted.contains(o.row.value("id").toString()))appendEvidence(o);
    for(const auto&key:requiredFamilies)if(!represented.contains(key))incomplete=true;
    if(loss){
        if(mode.value("speech").toBool()&&std::none_of(options.cbegin(),options.cend(),[](const Option&o){return o.family=="speech";}))
            lines<<QStringLiteral("没有可靠原声转录，不能据此断言无重要声音。");
        lines<<QStringLiteral("这些仅是指定片段的本机样本，无法据此判断删除是否会损失必要信息。");
        return result(QStringLiteral("这条成片必须保留哪些信息？"),true);
    }
    // A bounded transcript/OCR result reports literal observations only,
    // not a semantic answer to dates, prices, comparisons or other facts.
    const bool literalSpeech=ObservationNeed::matches(prompt,"原话是什么|说了什么|讲了什么|念了什么|原声内容是什么|语音内容是什么|说的是什么");
    const bool literalVisual=ObservationNeed::matches(prompt,"写了什么|写着什么|文字是什么|文字内容|字样是什么|哪些字|哪几个字|读出");
    const bool literalOnly=!mode.value("compare").toBool()&&!mode.value("captionCompare").toBool()&&mode.value("literalQuery").toString().isEmpty()&&
        (!mode.value("exactFact").toBool()||literalSpeech||literalVisual)&&
        (!mode.value("speech").toBool()||literalSpeech)&&(!mode.value("visualText").toBool()||literalVisual)&&!mode.value("visualScene").toBool();
    QHash<QString,int> facts;for(const auto&o:options)++facts[keyOf(o)];
    if(mode.value("visualText").toBool())for(const auto&o:options)if(o.family=="visualText"&&facts.value(keyOf(o))>1)uncertain=true;
    if(lines.isEmpty()||incomplete||uncertain||!literalOnly){
        return result(mode.value("speech").toBool()?QStringLiteral("以上是有限转录或候选；请核对原声中的具体信息。"):
            mode.value("visualScene").toBool()?QStringLiteral("尚不能可靠确认画面语义，请核对所需内容。"):
            QStringLiteral("以上是有限抽帧结果，请核对具体文字或画面。"),true);
    }
    return result(QStringLiteral("仅对应所列原片采样时刻。"),false);
}

}
