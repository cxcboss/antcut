#pragma once
#include "clausecertificate.h"
#include "filmrequest.h"
#include "consultationintent.h"
#include "core/store.h"
#include <QHash>
#include <QSet>
#include <QStringList>
#include <algorithm>
#include "scopeevidence.h"
#include "providerwholescope.h"
#include "core/localprojectintent.h"
#include "core/localprojectreceipt.h"

// Project identity is a local owner decision, never inferred from a model
// reply, selected clip, or the fact that two projected documents agree.
namespace ProjectRoute {
enum class State { Active, Switch, Clarify };
struct Decision { State state=State::Active; QString target, effective; QJsonArray contextOperands; };
inline QString hash(const QString& s){return ScopeEvidence::promptHash(s);}
inline QString normalized(QString s){return s.normalized(QString::NormalizationForm_C).trimmed();}
// Preserve offsets while masking quoted *content*. Real title operands
// are admitted only by the anchored project/navigation grammar below.
inline QString masked(const QString&raw){
    auto result=raw;QChar quote;
    for(auto& c:result){
        if(!quote.isNull()){
            const bool close=c==quote;c=u' ';if(close)quote=QChar();continue;
        }
        quote=c==u'《'?QChar(u'》'):ClauseCertificate::quoteEnd(c);
        if(!quote.isNull())c=u' ';
    }
    return result;
}
inline bool structuralQuotedProject(const QString&raw,const QString&mask){
    static const QRegularExpression locator(QStringLiteral(
        R"((?:(?<prefix>项目|工程|草稿)\s*(?:名为|叫作?|名称为|[:：])?\s*[《「『“"‘]|[》」』”"’]\s*(?:(?:这|那|该)(?:个|份)?|的)?\s*(?<suffix>项目|工程|草稿)))"));
    auto it=locator.globalMatch(raw);
    while(it.hasNext()){
        const auto m=it.next();const auto anchor=m.capturedStart("prefix")>=0?"prefix":"suffix";
        const auto at=m.capturedStart(anchor);
        if(at>=0&&!mask.mid(at,m.capturedLength(anchor)).trimmed().isEmpty())return true;
    }
    return false;
}
// A workspace locative is not a clip locator. Consume it only when a
// preceding, independently unique present navigation already owns the
// workspace, and the residual still carries an independent grammatical
// clip operand. Never rewrite arbitrary pronouns, scalar values or holds.
struct ContextOperand {
    bool matched=false,valid=false;
    qsizetype begin=0,length=0;
    QString effective,replacement;
};
inline ContextOperand contextualClip(const QString& raw){
    static const QRegularExpression context(QStringLiteral(
        R"(^(?<prefix>(?:(?:请你|请您|请|帮我|替我|给我|麻烦你|麻烦|直接|接着|然后|随后|先|再|只针对|仅针对|只对|仅对|针对|只|仅|把|将|对|给|调整|修改)\s*)*)(?<wrapper>(?:(?:在|于|从)\s*)?(?:这里(?:面|边)?|那里(?:面|边)?|这边|那边|里面|里边|其中|(?:这|那|该)(?:个|份)?(?:项目|工程|草稿)(?:里面|里边|里|中|内)|刚(?:刚)?(?:打开|进入|切换到|切回|返回的|返回到)(?:的)?(?:项目|工程|草稿)(?:里面|里边|里|中|内))(?:的)?)\s*)"));
    const auto m=context.match(raw);
    ContextOperand out;if(!m.hasMatch())return out;
    out.matched=true;out.begin=m.capturedStart("wrapper");out.length=m.capturedLength("wrapper");
    const auto prefix=m.captured("prefix"),tail=raw.mid(m.capturedEnd());
    if(tail.trimmed().isEmpty())return out;
    auto admit=[](const QString&candidate){
        const auto l=OwnerLocator::inspect(candidate);
        if(!l.complete||(l.hasLiteral&&l.literals.isEmpty())||(!l.hasLiteral&&l.positional.isEmpty()))return false;
        using A=ClauseCertificate::Act;
        const auto speech=ClauseCertificate::classify(candidate);
        return speech.complete&&std::any_of(speech.spans.cbegin(),speech.spans.cend(),[](const auto&s){return s.act==A::EditNow;})&&
            std::none_of(speech.spans.cbegin(),speech.spans.cend(),[](const auto&s){return s.act==A::Deferred||s.act==A::GlobalHold||s.act==A::QueryNow;});
    };
    out.effective=prefix+tail;
    if(admit(out.effective)){out.valid=true;return out;}
    // A possessive locative ("里面的『...』音量...") identifies an
    // object without a 把 particle. Replacing that *wrapper only* with
    // the ordinary object binder is syntax normalization, not an edit
    // instruction; its independent visible-name selector is still required.
    if(m.captured("wrapper").endsWith("的")&&!containsAny(prefix,{"把","将","针对","对","给","调整","修改"})&&
       !tail.startsWith("把")&&!tail.startsWith("将")){
        const auto bound=prefix+QStringLiteral("把")+tail;
        const auto loc=OwnerLocator::inspect(bound);
        if(loc.hasLiteral&&loc.complete&&!loc.literals.isEmpty()&&admit(bound)){
            out.effective=bound;out.replacement=QStringLiteral("把");out.valid=true;
        }
    }
    return out;
}
inline Decision resolve(const QString& text,const QString& origin,const QJsonArray& directory){
    Decision result{State::Active,origin,text};
    if(origin=="home"||origin.isEmpty()||LocalProjectIntent::parse(text).matched)return result;
    auto unclear=[&]{return Decision{State::Clarify,{}, {}};};
    using A=ClauseCertificate::Act;
    // Recognize exact titled project operands independent of whether title
    // punctuation is used. Other literals (such as subtitle text) are masked.
    const QString project=QStringLiteral("(?:项目|工程|草稿)");
    const QString relative=QStringLiteral("(?:当前|本|这个|原来(?:的)?|原|刚才(?:的)?|现在(?:的)?|正在编辑(?:的)?)");
    const QString courtesy=QStringLiteral("(?:(?:请(?:你|您)?|帮我|麻烦(?:你|您)?|替我|给我|直接|先|现在|只|仅|接着)\\s*)*");
    const QString navigation=QStringLiteral("(?:切换到|切换至|切换回|切回|切到|换到|重新打开|打开|进入|返回到|返回|回到|回去|回访|重访)");
    const QString access="(?:(?:把|将|在|到|对|去|从|用|拿|根据|基于|清空|删除|"+navigation+"|修改|编辑|剪辑|处理|使用|查看|查询|读取|分析)\\s*)*";
    const QString negative=QStringLiteral("(?:(?:不要|别|不用|禁止|无需|不必|不)(?:再|去)?(?:动|改|修改|编辑|剪辑|处理|看|读|读取|访问|使用|打开)?\\s*)?");
    const QString lead="^"+courtesy+negative+access;
    const QString other=QStringLiteral("(?:(?:另一个|另外一个|另一份|另一|其他|其它|别的|别人的|非当前|外部)(?:的)?\\s*)?");
    const auto turn=ClauseCertificate::classify(text);
    if(!turn.complete){
        // An unbalanced literal cannot authenticate a named project.
        if(containsAny(text,{"项目","工程","草稿"}))return unclear();
        return result;
    }
    const QRegularExpression current(lead+relative+project+QStringLiteral("(?:里|中|内|上的|的)?"));
    const QRegularExpression generic(lead+other+project);
    const QRegularExpression foreign(lead+QStringLiteral("(?:另一个|另外一个|另一份|另一|其他|其它|别的|别人的|非当前|外部)(?:的)?")+project);
    const QRegularExpression namedLooking(lead+other+project+QStringLiteral("[《「『“\"‘]"));
    const QRegularExpression switchWord(navigation);
    const QRegularExpression bareNavigation("^"+courtesy+negative+navigation);
    const QString wholeHoldTail=QStringLiteral("(?:暂时|先|也|请|先暂时)?(?:别动|不要动|不要改|别改|别碰|不动|不改|不要修改|不修改|不要编辑|不编辑|不要处理|不要碰|不碰|不使用|不用|保持不变|保持原样|原样|保持原状)");
    const QRegularExpression projectHoldSuffix("^"+wholeHoldTail+"$");
    const QRegularExpression residualReference(QStringLiteral("^(?:这段|那段|它|当前选中|选中|所选|刚才|上次)"));
    QSet<QString> positive,protectedIds; QStringList work; QJsonArray contextOperands;
    bool explicitSwitch=false,activeHold=false,activeTarget=false,passiveForeign=false,unconsumedProjectHold=false;
    const auto appendScoped=[&](const QString&raw,qsizetype start,bool afterNavigation){
        const auto operand=contextualClip(raw);
        if(!operand.matched||!afterNavigation){work<<raw;return true;}
        if(!operand.valid||positive.size()!=1||positive.contains(origin))return false;
        contextOperands.append(QJsonObject{{"kind","workspace_locative"},{"start",start+operand.begin},{"length",operand.length},
            {"wrapperHash",hash(raw.mid(operand.begin,operand.length))},{"replacement",operand.replacement},
            {"target",*positive.constBegin()}});
        work<<operand.effective;return true;
    };
    for(const auto& span:turn.spans){
        const auto raw=ClauseCertificate::text(text,span).trimmed();
        const auto act=span.act;
        const auto mask=masked(raw);
        if(act==A::Deferred){
            const bool possibleProject=containsAny(mask,{"项目","工程","草稿","切换到","切换回","返回","回到","回去","重新打开"});
            // A fully consumed no-effect consultation can mention a generic
            // future edit without identifying a different project. Preserve
            // every other title, navigation, presence and foreign check.
            if(possibleProject&&!ConsultationIntent::neutralDeferredForPureAdvice(text,raw))passiveForeign=true;
            work<<raw;continue;
        }
        if(explicitSwitch&&positive.size()==1&&!positive.contains(origin)&&contextualClip(raw).matched){
            if(!appendScoped(raw,span.start,true))return unclear();
            continue;
        }
        QStringList names;QHash<QString,QString> ids; QHash<QString,int> lengths;
        QHash<QString,QString> bareHolds;
        for(auto v:directory){
            const auto row=v.toObject();const auto name=normalized(row["name"].toString()),id=row["id"].toString();
            if(name.isEmpty()||id.isEmpty())continue;
            const auto n=QRegularExpression::escape(name);
            const auto title="(?:"+n+"|《"+n+"》|「"+n+"」|『"+n+"』|“"+n+"”|\""+n+"\"|‘"+n+"’)";
            const QString tails=QStringLiteral("(?:\\s*(?:(?:里面|里边|之中|内|里|中|上)(?:的)?|的))?");
            const QRegularExpression locator(lead+other+"(?:当前|原来(?:的)?|原)?(?:"+project+"\\s*(?:名为|叫作?|名称为|[:：])?\\s*"+title+
                "|(?:名为|名叫|叫作?)?\\s*"+title+"\\s*(?:(?:这|那|该)(?:个|份)?|的)?\\s*"+project+")"+tails);
            const QRegularExpression namedHold("^"+courtesy+"(?:不要|别|不用|禁止|不)(?:再|去)?(?:动|改|修改|编辑|处理|碰|访问|读取)\\s*"+title+"$");
            const QRegularExpression namedHoldEnd("^"+courtesy+title+"\\s*"+wholeHoldTail+"$");
            const QRegularExpression navigate("^"+courtesy+negative+navigation+"\\s*(?:原来的|之前的|昨天的)?\\s*"+title+tails);
            auto m=locator.match(raw);
            if(!m.hasMatch())m=navigate.match(raw);
            bool bareHold=false;
            if(!m.hasMatch()){m=namedHold.match(raw);bareHold=m.hasMatch();}
            if(!m.hasMatch()){m=namedHoldEnd.match(raw);bareHold=m.hasMatch();}
            if(!m.hasMatch())continue;
            // Bare titles must end at a grammatical object/action boundary.
            const auto tail=raw.mid(m.capturedLength()).trimmed();
            static const QRegularExpression boundary(QStringLiteral("^(?:$|第|倒数|首|最后|把|将|给|只|仅|所有|全部|原声|音量|视频|素材|字幕|旁白|音频|背景|画面|镜头|时间线|静音|剪|删|改|调|设|添加|生成|做|导出|保留|移|删除|不要|别|不动|不改|不用|保持|查看|查询|复检|检查|重新|重剪|压缩|缩短|开头|结尾|请|帮我|给我|需要|要|想|可以|能|然后|接着|随后)"));
            if(!boundary.match(tail).hasMatch()&&!contextualClip(tail).matched)continue;
            names<<id; ids[id]=row.value("trashedAt").toString();lengths[id]=m.capturedLength();
            if(bareHold)bareHolds[id]=name;
        }
        if(names.size()>1)return unclear();
        const bool held=act==A::LocalHold||act==A::GlobalHold;
        if(!names.isEmpty()){
            const auto target=names.first();
            const auto tail=raw.mid(lengths[target]).trimmed();
            if(held||projectHoldSuffix.match(tail).hasMatch()||bareHolds.contains(target)){
                if(!(tail.isEmpty()||projectHoldSuffix.match(tail).hasMatch()))unconsumedProjectHold=true;
                if(bareHolds.contains(target))
                    contextOperands.append(QJsonObject{{"kind","bare_origin_protection"},{"start",span.start},
                        {"length",raw.size()},{"wrapperHash",hash(raw)},{"titleHash",hash(bareHolds[target])},{"target",target}});
                protectedIds.insert(target);if(target==origin)activeHold=true;continue;
            }
            if(!ids[target].isEmpty())return unclear();
            if(act==A::QueryNow&&target!=origin)return unclear();
            const bool switching=bareNavigation.match(raw).hasMatch();
            if(act!=A::EditNow&&!switching&&tail.isEmpty()){work<<raw;continue;}
            if(act!=A::EditNow&&!switching&&ClauseCertificate::classifySpan(ClauseCertificate::masked(tail,{0,tail.size()}),false)!=A::EditNow){
                if(target!=origin)return unclear();work<<raw;continue;
            }
            positive.insert(target);explicitSwitch|=switching;activeTarget|=target==origin;
            if(!tail.isEmpty()){
                auto rawTail=raw.mid(lengths[target]);qsizetype offset=lengths[target];
                while(!rawTail.isEmpty()&&rawTail.front().isSpace()){rawTail.remove(0,1);++offset;}
                static const QRegularExpression sequence(QStringLiteral("^(?:然后|接着|随后)\\s*"));
                const auto connector=sequence.match(rawTail);
                if(switching&&connector.hasMatch()){rawTail.remove(0,connector.capturedLength());offset+=connector.capturedLength();}
                if(!rawTail.isEmpty()&&!appendScoped(rawTail,span.start+offset,explicitSwitch&&target!=origin))return unclear();
            }
            continue;
        }
        if(current.match(raw).hasMatch()){
            const auto tail=raw.mid(current.match(raw).capturedLength()).trimmed();
            if((held&&tail.isEmpty())||projectHoldSuffix.match(tail).hasMatch()){
                protectedIds.insert(origin);activeHold=true;continue;
            }
            if(act==A::EditNow){activeTarget=true;positive.insert(origin);}
            work<<raw;continue;
        }
        if(foreign.match(raw).hasMatch()){
            if(held){work<<raw;continue;}
            return unclear();
        }
        if(namedLooking.match(raw).hasMatch()||(!held&&structuralQuotedProject(raw,mask)))return unclear();
        if(generic.match(raw).hasMatch()&&!held&&act==A::EditNow){
            const auto tail=raw.mid(generic.match(raw).capturedLength()).trimmed();
            // Unnamed "项目里的素材" is a current-context locator,
            // unlike an unknown titled operand.
            const QRegularExpression implicit(QStringLiteral("^(?:$|(?:的|里|中|内|上)(?:视频|时间线|素材|字幕|片段|画面|所有|全部|第|倒数|首|原声|音量|镜头|音频|旁白|音乐)|第|素材|视频|时间线|画面|字幕|片段|音量|原声|旁白|音乐|全部|所有|名(?:称|字)|重命名|改名|导出|剪辑)"));
            if(!implicit.match(tail).hasMatch())return unclear();
        }
        if(!held&&(act==A::EditNow||act==A::QueryNow)){
            const QRegularExpression explicitForeign(QStringLiteral("(?:另一个|另外一个|另一份|另一|其他|其它|别的|别人的|非当前|外部)(?:的)?(?:项目|工程|草稿)|跨(?:项目|工程)"));
            if(explicitForeign.match(mask).hasMatch())return unclear();
            for(auto v:directory){
                const auto name=normalized(v.toObject()["name"].toString());
                const auto pid=v.toObject()["id"].toString();
                if(name.isEmpty()||pid==origin)continue;
                // A title operand elsewhere in a positive instruction
                // cannot be silently re-bound to the origin timeline.
                const auto n=QRegularExpression::escape(name);
                const QRegularExpression foreignTitle("(?:"+project+"\\s*(?:名为|叫作?|名称为|[:：])?\\s*"+n+"|"+n+"\\s*(?:(?:这|那|该)(?:个|份)?|的)?\\s*"+project+")");
                if(foreignTitle.match(mask).hasMatch())return unclear();
            }
        }
        // A name in a literal or passive mention is not authorization.
        // A naked unresolvable switch/project locator must not inherit A.
        // A complete measured-content answer delivery uses “返回” in
        // the reply sense. It does not choose another project. All named
        // title/foreign/navigation checks above still run; do not extend
        // this exception to a generic or compound return directive.
        const bool answerDelivery=act==A::QueryNow&&ClauseCertificate::observedAnswerDelivery(mask);
        if(!held&&!answerDelivery&&(bareNavigation.match(raw).hasMatch()||
           (switchWord.match(mask).hasMatch()&&generic.match(raw).hasMatch())))return unclear();
        work<<raw;
    }
    if(positive.size()>1)return unclear();
    if(positive.isEmpty()){
        if(activeHold){
            // Whole-project hold plus another possible edit has no authorized
            // project. A standalone hold remains local and harmless.
            for(const auto& span:turn.spans)if(span.act==A::EditNow)return unclear();
            return unclear();
        }
        if(passiveForeign||ProviderWholeScope::foreignActiveSource(text))return unclear();
        return result;
    }
    const auto target=*positive.constBegin();
    if(protectedIds.contains(target))return unclear();
    if(target==origin){
        if(explicitSwitch&&std::none_of(turn.spans.cbegin(),turn.spans.cend(),[](const auto&span){return span.act==A::EditNow;}))return unclear();
        return result; // never strip active project protections
    }
    // Only the actual origin's whole-project protection is consumed by
    // the cross-project instruction. A third project or a partial origin
    // directive cannot silently disappear into B's effective prompt.
    if(unconsumedProjectHold)return unclear();
    for(const auto&pid:protectedIds)if(pid!=origin)return unclear();
    const auto effective=work.join(QStringLiteral("，")).trimmed();
    if(effective.isEmpty()||activeTarget||residualReference.match(effective).hasMatch()||
       ProviderWholeScope::foreignActiveSource(effective))return unclear();
    bool action=false;
    const auto residual=ClauseCertificate::classify(effective);
    if(!residual.complete)return unclear();
    for(auto s:residual.spans){
        if(s.act==A::EditNow)action=true;
        if(s.act==A::GlobalHold)return unclear();
        const auto raw=ClauseCertificate::text(effective,s),m=masked(raw);
        if(contextualClip(raw).matched||residualReference.match(m).hasMatch()||containsAny(m,{"当前项目","本项目","当前工程","本工程","当前草稿","本草稿","其他项目","另一个项目","跨项目"}))return unclear();
        // The residual edit must refer only to the single newly bound
        // workspace. In particular a second embedded project locator
        // may not be interpreted as a target clip in that workspace.
        for(auto v:directory){
            const auto name=normalized(v.toObject()["name"].toString());
            if(name.isEmpty())continue;
            const auto n=QRegularExpression::escape(name);
            const QRegularExpression named("(?:"+project+"\\s*"+n+"|"+n+"\\s*"+project+")");
            if(named.match(m).hasMatch())return unclear();
        }
        if(structuralQuotedProject(raw,m))return unclear();
    }
    if(!action)return unclear();
    Q_UNUSED(explicitSwitch);
    return {State::Switch,target,effective,contextOperands};
}
// Bare exact project-title protection could instead mean a target
// clip with the same visible label. Before consuming this ambiguity,
// prove the selected project's actual visible rows cannot own that title.
// Marker-qualified “项目《...》” protections do not need this check.
inline bool contextValid(const Decision&route,const QJsonObject&doc,const QJsonArray&directory){
    if(route.state!=State::Switch)return route.contextOperands.isEmpty();
    if(doc["id"]!=route.target)return false;
    for(auto v:route.contextOperands){
        const auto op=v.toObject();
        if(op["kind"]!="bare_origin_protection")continue;
        QString title;int names=0;
        for(auto p:directory){const auto row=p.toObject();if(row["id"]==op["target"]){title=normalized(row["name"].toString());++names;}}
        if(names!=1||title.isEmpty()||hash(title)!=op["titleHash"])return false;
        QJsonObject assets;
        for(auto a:doc["assets"].toArray()){
            const auto row=a.toObject();const auto id=row["id"].toString();
            if(id.isEmpty()||assets.contains(id))return false;assets[id]=row;
        }
        QSet<QString> ids;
        for(auto c:doc["clips"].toArray()){
            const auto row=c.toObject();const auto id=row["id"].toString(),aid=row["assetId"].toString();
            if(id.isEmpty()||ids.contains(id))return false;ids.insert(id);
            if(row["text"]==title)return false;
            const auto asset=assets.value(aid).toObject();
            if(OwnerLocator::roleMatches(row,{})&&(aid.isEmpty()||asset.isEmpty()))return false;
            if(!aid.isEmpty()&&OwnerLocator::visibleLabel(row,asset)==title)return false;
        }
    }
    return true;
}
inline QJsonObject certificate(const Decision& route,const QString&origin,const QString&turn,const QString&raw,const QJsonObject&doc){
    QJsonObject proof{{"version",route.contextOperands.isEmpty()?1:2},{"origin",origin},{"target",route.target},{"turnId",turn},{"rawHash",hash(raw)},
        {"effectiveHash",hash(route.effective)},{"switched",route.state==State::Switch},{"targetRevision",doc["revision"]}};
    if(!route.contextOperands.isEmpty())proof["contextOperands"]=route.contextOperands;
    return proof;
}
inline bool messageValid(const Store&db,const QString&scope,const QJsonObject&message,bool initial=false){
    if(scope=="home")return true;
    const auto proof=message["ownerProjectRoute"].toObject();
    const auto rawText=message["text"].toString();
    // Only the film entry point has separated a script from the instruction.
    const auto text=!message["filmJob"].toString().isEmpty() && proof.isEmpty()
        ? FilmBoard::splitScript(rawText).first : rawText;
    if(LocalProjectIntent::parse(text).matched&&
       db.get("connections",message["connectionId"].toString(message["localProjectAtSend"].toObject()["connectionId"].toString()))["kind"]!="local")
        return false;
    const auto target=db.get("projects",scope);
    if(target["id"]!=scope||!target["trashedAt"].toString().isEmpty())return false;
    if(proof.isEmpty())return resolve(text,scope,db.list("projects")).state==State::Active;
    const auto origin=proof["origin"].toString(),raw=message["projectRouteRawText"].toString(text);
    const auto directory=db.list("projects");
    const auto route=resolve(raw,origin,directory);
    bool contextProof=false;
    if(proof["version"]==2)contextProof=!route.contextOperands.isEmpty()&&proof["contextOperands"].isArray()&&
        proof["contextOperands"].toArray()==route.contextOperands;
    else if(proof["version"]==1&&!proof.contains("contextOperands")){
        // An old route may already have consumed a bare exact origin
        // hold. Re-certify only that unchanged effective string against
        // actual B labels below; a new locative rewrite needs v2 proof.
        contextProof=true;
        for(auto v:route.contextOperands)contextProof&=v.toObject()["kind"]=="bare_origin_protection";
    }
    return contextProof&&(route.contextOperands.isEmpty()||contextValid(route,db.get("documents",scope),directory))&&proof["target"]==scope&&proof["turnId"]==message["id"]&&
        proof["rawHash"]==hash(raw)&&proof["effectiveHash"]==hash(text)&&route.target==scope&&route.effective==text&&
        route.state!=State::Clarify&&proof["switched"]==(route.state==State::Switch)&&
        target["id"]==scope&&target["trashedAt"].toString().isEmpty()&&
        (!initial||route.state!=State::Switch||proof["targetRevision"]==db.get("documents",scope)["revision"]);
}
inline bool jobValid(const Store&db,const QJsonObject&job){
    const auto scope=job["scope"].toString(),pid=job["projectId"].toString();
    if(scope=="home"||job["manager"].toBool())return true;
    // UI segment exports carry an actual host-created frozen export
    // snapshot. They have no planner, owner chat route, or AI authority.
    if(job["exportOnly"].toBool()){
        if(job["stage"]!="export"||pid.isEmpty()||db.get("documents",pid)["id"]!=pid||
           job["exportDocument"].toObject()["id"]!=pid||!job["exportPart"].isObject()||
           !job["commands"].toArray().isEmpty()||job["ownerProjectRoute"].isObject())return false;
        if(scope=="export")return true;
        if(scope!=pid)return false;
        // prepareExportJob creates additional frozen segment tasks after
        // the owner's authorized parent reaches native export. These do
        // not run the planner and inherit only that parent/target pair.
        const auto turn=job["messageId"].toString(),parentId=job["exportParentJobId"].toString();
        if(turn.isEmpty())return false;
        QJsonObject parent;
        for(auto v:db.jobsForMessages({turn})){
            const auto candidate=db.get("jobs",v.toObject()["id"].toString());
            if(candidate["id"]==job["id"]||candidate["exportOnly"].toBool()||candidate["scope"]!=scope||
               candidate["projectId"]!=pid||candidate["messageId"]!=turn||candidate["stage"]!="export"||
               !candidate["wantsExport"].toBool()||(!parentId.isEmpty()&&candidate["id"]!=parentId))continue;
            const auto childSnapshot=job["exportDocument"].toObject(),part=job["exportPart"].toObject();
            bool frozen=false;
            if(candidate["exportChildProofs"].isArray()){
                const auto snapshotHash=ScopeEvidence::snapshotHash(childSnapshot),partHash=ScopeEvidence::snapshotHash(part);
                int exact=0;for(auto p:candidate["exportChildProofs"].toArray()){
                    const auto proof=p.toObject();
                    if(proof["version"]==1&&proof["projectId"]==pid&&proof["partHash"]==partHash&&
                       proof["snapshotHash"]==snapshotHash&&snapshotHash.size()==64&&partHash.size()==64)++exact;
                }
                frozen=exact==1;
            }else{
                // Old queued children have no part proof. Reuse only an
                // actual retained parent render snapshot with the same
                // frozen geometry/media identity; never a completed job's
                // stripped metadata or a guessed current project.
                auto before=candidate["exportDocument"].toObject(),after=childSnapshot;
                if(before["id"]==pid&&after["exportRange"]==part["range"]){
                    before.remove("exportRange");after.remove("exportRange");
                    const auto a=ScopeEvidence::snapshotHash(before),b=ScopeEvidence::snapshotHash(after);
                    frozen=a.size()==64&&a==b;
                }
            }
            if(!frozen)continue;
            if(!parent.isEmpty())return false;
            parent=candidate;
        }
        const auto owner=db.get("chat/"+scope,turn);
        return !parent.isEmpty()&&owner["role"]=="user"&&owner["text"]==parent["prompt"]&&
            owner["ownerProjectRoute"]==parent["ownerProjectRoute"]&&messageValid(db,scope,owner);
    }
    if(scope=="export")return false;
    if(scope.isEmpty()||pid.isEmpty()||job["timelineRebuildTarget"].toString(pid)!=scope)return false;
    const auto native=db.get("documents",pid);
    if(native["id"]!=pid)return false;
    if(pid!=scope&&(!native["internalTimelineDraft"].toBool()||job["timelineRebuildTarget"]!=scope))return false;
    if(job["manualTechnical"].toBool())return job["stage"]=="execute"&&job["connectionId"]=="local";
    if(LocalProjectIntent::parse(job["filmVersion"]==1 ? FilmBoard::splitScript(job["prompt"].toString()).first : job["prompt"].toString()).matched&&
       db.get("connections",job["connectionId"].toString())["kind"]!="local")return false;
    const auto owner=db.get("chat/"+scope,job["messageId"].toString());
    if(owner["role"]!="user"||owner["text"]!=job["prompt"]||owner["ownerProjectRoute"]!=job["ownerProjectRoute"])return false;
    if(!messageValid(db,scope,owner)){
        // Self-trash has changed precisely the previously authorized
        // active project's live status. Its existing native receipt
        // already proves the write; permit only terminal finalization.
        if(!LocalProjectIntent::parse(job["prompt"].toString()).matched||
           LocalProjectReceipt::inspect(db,job)!=LocalProjectReceipt::State::Saved)
            return false;
    }
    for(const auto key:{"guides","handling","acceptedGuides"})for(auto v:job[key].toArray()){
        const auto guide=v.toObject();const auto text=guide["text"].toString();
        if(resolve(text,scope,db.list("projects")).state!=State::Active)return false;
        const auto gid=guide["id"].toString(),guideScope=guide["scope"].toString(scope);
        if(!gid.isEmpty()){
            const auto actual=db.get("chat/"+guideScope,gid);
            if(guideScope!=scope||actual["role"]!="user"||actual["text"]!=text||
               !messageValid(db,scope,actual))return false;
        }
    }
    return true;
}
// One completed explicit rename may retire the very title by which
// the owner bound the project. Do not reuse its old name for any subsequent
// planner; only permit terminal local finalization of the actual delta.
inline bool terminalOwnRename(const Store&db,const QJsonObject&job){
    const auto pid=job["projectId"].toString(),turn=job["messageId"].toString(),id=job["id"].toString();
    const auto owner=db.get("chat/"+pid,turn),proof=owner["ownerProjectRoute"].toObject();
    const auto doc=db.get("documents",pid);const auto cmds=job["commands"].toArray();
    if(pid.isEmpty()||job["scope"]!=pid||job["stage"]!="execute"||job["index"]!=1||cmds.size()!=1||
       job["wantsExport"].toBool()||job["verifiedEditing"].toBool()||job["timelineRebuildTarget"].isString()||
       job["typedIntentKey"].isString()||job["creativeIntentKey"].isString()||job["providerWholeScopeAtSend"].isObject()||
       job["editReview"].isObject()||!job["guides"].toArray().isEmpty()||!job["handling"].toArray().isEmpty()||
       !job["acceptedGuides"].toArray().isEmpty()||owner["role"]!="user"||owner["text"]!=job["prompt"]||
       proof.isEmpty()||job["ownerProjectRoute"]!=proof||proof["version"]!=1||proof["turnId"]!=turn||proof["target"]!=pid||
       proof["rawHash"]!=hash(owner["projectRouteRawText"].toString(owner["text"].toString()))||
       proof["effectiveHash"]!=hash(owner["text"].toString())||doc["id"]!=pid||
       !proof["targetRevision"].isDouble()||doc["revision"].toInteger(-1)!=proof["targetRevision"].toInteger()+1)
        return false;
    const auto cmd=cmds.first().toObject();const auto step=id+"/"+cmd["stepId"].toString();
    return cmd["type"]=="rename"&&!cmd["stepId"].toString().isEmpty()&&cmd["name"]==doc["name"]&&
        containsAny(owner["text"].toString(),{"重命名","更名","改名","命名为"})&&db.applied(step)&&
        db.applied("delta/"+pid+"/"+step)&&db.hasRoundEdits(pid,id);
}
inline QJsonObject invalidated(const Store&db,QJsonObject job){
    // No automatic planning/repair/title discovery may run after owner
    // project authority disappeared. Record a genuine saved prefix only
    // from the native public target, never an isolated scratch.
    const auto target=job["timelineRebuildTarget"].toString(job["projectId"].toString());
    job["outcomeNotVerified"]=true;
    job["outcomePartial"]=!target.isEmpty()&&db.hasRoundEdits(target,job["id"].toString());
    job["wantsExport"]=false;
    return job;
}
}
