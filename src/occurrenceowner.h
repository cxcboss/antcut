#pragma once
#include "occurrenceeditprep.h"

// Small current timeline-clock owner grammar. This certificate deliberately
// identifies a WHOLE primary occurrence, not a subrange of arbitrary media.
// No historical, selected implicit, model, source-clock or ripple authority.
namespace OccurrenceOwner {
namespace T=TimelineUnderstandingProjection;
namespace O=TimelineOccurrenceScope;
namespace P=OccurrenceEditPrep;
inline const QString kind="exact_occurrence_fixed_placement";
inline const QString rippleKind="exact_occurrence_primary_suffix_ripple";
inline bool enabled(){return qEnvironmentVariableIntValue("ANTCUT_LEGACY_COMPOUND_ENABLE")==1&&
    qEnvironmentVariableIntValue("ANTCUT_OCCURRENCE_OWNER_FIXED_ENABLE")==1;}
inline bool rippleEnabled(){return enabled()&&qEnvironmentVariableIntValue("ANTCUT_OWNER_OPERATION_AST_ENABLE")==1;}
inline bool ripple(const QJsonObject&cert){return cert.value("kind")==rippleKind;}
inline bool certificateEnabled(const QJsonObject&cert){
    return ripple(cert)?rippleEnabled():cert.value("kind")==kind&&enabled();
}
inline QString mode(const QJsonObject&cert){
    return ripple(cert)?QStringLiteral("local_exact_occurrence_ripple"):QStringLiteral("local_exact_occurrence_fixed");
}
inline const QString lead=QStringLiteral(R"(^(?:(?:请你|请|帮我|替我|现在|直接)\s*)*(?:把|将)?\s*(?:当前)?时间线(?:上|里|中)?\s*)");
inline const QString quantity=QStringLiteral(R"((?:[0-9]{1,9}(?:\.[0-9]{1,3})?|[零〇一二两三四五六七八九十百千]+|半))");
inline const QString unit=QStringLiteral("(?:毫秒|秒钟|秒|分钟)");
inline bool occurrenceRoot(const QString&text){
    static const QRegularExpression locator(lead+"(?:第)?"+quantity+"\\s*(?:"+unit+")?\\s*(?:到|至|[-–—])\\s*(?:第)?"+quantity+"\\s*"+unit);
    static const QRegularExpression trim(QStringLiteral("剪掉|剪去|裁掉|裁去|剪短|缩短|删掉|删除|去掉|修剪|裁剪"));
    return locator.match(text).hasMatch()&&trim.match(text.left(512)).hasMatch();
}
inline bool attempt(const QString&prompt){
    // A claimed timeline occurrence route must not fall back to a generic
    // planner when a guard is out of order or a later slot cannot bind.
    const auto clauses=ClauseCertificate::classify(prompt);
    if(!clauses.complete||clauses.spans.isEmpty()){
        if(occurrenceRoot(prompt))return true;
        if(rippleEnabled())for(const auto&c:prompt.split(QRegularExpression("[，,。；;！？!?]"),Qt::SkipEmptyParts))
            if(occurrenceRoot(c.trimmed()))return true;
        return false;
    }
    for(qsizetype i=0;i<clauses.spans.size();++i){
        if(i>0&&!rippleEnabled())break;
        const auto&span=clauses.spans.at(i);
        if(span.act==ClauseCertificate::Act::QueryNow||span.act==ClauseCertificate::Act::Deferred||
           span.act==ClauseCertificate::Act::GlobalHold||span.act==ClauseCertificate::Act::LocalHold)continue;
        if(occurrenceRoot(ClauseCertificate::masked(prompt,span)))return true;
    }
    return false;
}
struct Syntax{
    bool valid=false;
    T::Interval timeline;
    P::Edge edge=P::Edge::Head;
    qint64 cut=-1;
    P::Placement placement=P::Placement::FixedStart;
};
inline qint64 ms(const QString&n,const QString&u){
    if(QStringList{"0","零","〇"}.contains(n))return 0;
    return LegacyGrammar::milliseconds(n,u);
}
// Placement is a separate owner speech slot. A ripple is only the exact
// duration removed in this operation, on the following same primary lane.
// Do not equate an ambiguous "close gaps" with global native compaction.
inline bool suffixPlacement(const QString&raw,qint64 cut){
    if(!rippleEnabled()||cut<=0)return false;
    const auto t=LegacyGrammar::normalize(raw);
    static const QString scope=QStringLiteral(R"(^(?:把|将|让)?(?:所有)?(?:后续|后面|之后|其后)(?:的)?(?:同一)?(?:主轨|主视频轨)(?:的)?(?:视频片段|视频|片段|镜头)(?:统一|一起|全部)?)");
    static const QString direction=QStringLiteral(R"((?:向前移动|向前挪动|向前挪|前移|往前移动|往前挪))");
    static const QRegularExpression relative(scope+direction+QStringLiteral(R"((?:本次|这次|此次)(?:裁掉|剪掉|裁剪|剪去|修剪)(?:的)?(?:时长|长度)$)"));
    static const QRegularExpression absolute(scope+direction+"("+quantity+")("+unit+")$");
    if(relative.match(t).hasMatch())return true;
    const auto m=absolute.match(t);return m.hasMatch()&&ms(m.captured(1),m.captured(2))==cut;
}
inline Syntax parse(const QString&prompt){
    if(prompt.size()>512||prompt.contains(u'?')||prompt.contains(u'？')||!attempt(prompt))return {};
    const auto clauses=ClauseCertificate::classify(prompt);
    if(!clauses.complete||clauses.spans.size()!=3)return {};
    for(const auto&span:clauses.spans)
        if(ClauseCertificate::text(prompt,span)!=ClauseCertificate::masked(prompt,span)||
           span.act==ClauseCertificate::Act::QueryNow||span.act==ClauseCertificate::Act::Deferred||
           span.act==ClauseCertificate::Act::GlobalHold)return {};
    const QStringList startHolds{"保持起点不变","保持时间线起点不变","保持片段起点不变"};
    QString first,hold,noRipple;
    if(rippleEnabled()){
        // Exact three roles, not fixed sentence order. Any duplicated
        // positive edit, target-start guard or placement slot is invalid.
        for(const auto&span:clauses.spans){
            const auto text=ClauseCertificate::text(prompt,span).trimmed();
            // The independently consumed full occurrence root below is
            // affirmative native authority even if generic speech could
            // not classify this exact action. Never override query,
            // deferred, or global/local hold (explicitly rejected above).
            if((span.act==ClauseCertificate::Act::EditNow||span.act==ClauseCertificate::Act::Unknown)&&occurrenceRoot(text)){
                if(!first.isEmpty())return {};first=text;
            }else if(startHolds.contains(text)){
                if(!hold.isEmpty())return {};hold=text;
            }else{
                if(!noRipple.isEmpty())return {};noRipple=text;
            }
        }
    }else{
        if(clauses.spans.first().act!=ClauseCertificate::Act::EditNow)return {};
        first=ClauseCertificate::text(prompt,clauses.spans.first()).trimmed();
        hold=ClauseCertificate::text(prompt,clauses.spans.at(1)).trimmed();
        noRipple=ClauseCertificate::text(prompt,clauses.spans.at(2)).trimmed();
    }
    if(first.isEmpty()||!startHolds.contains(hold)||noRipple.isEmpty())return {};
    const bool fixed=QStringList{"不移动其他片段","其他片段保持不变","不进行波纹移动"}.contains(noRipple);
    static const QString body=QStringLiteral(R"(\s*的?(?:主轨视频片段|主轨视频|主画面片段|主画面)\s*(?:从)?(开头|末尾|结尾)\s*(?:剪掉|剪去|裁掉|裁去)\s*)")+
        "("+quantity+")\\s*("+unit+")$";
    static const QRegularExpression root(lead+"(?:第)?("+quantity+")\\s*("+unit+")\\s*(?:到|至|[-–—])\\s*(?:第)?("+quantity+")\\s*("+unit+")"+body);
    static const QRegularExpression shared(lead+"(?:第)?("+quantity+")\\s*(?:到|至|[-–—])\\s*(?:第)?("+quantity+")\\s*("+unit+")"+body);
    auto m=root.match(first);
    T::Interval interval; qint64 cut=-1; QString edge;
    if(m.hasMatch()){
        interval={ms(m.captured(1),m.captured(2)),ms(m.captured(3),m.captured(4))};
        cut=ms(m.captured(6),m.captured(7));edge=m.captured(5);
    }else{
        m=shared.match(first);if(!m.hasMatch())return {};
        interval={ms(m.captured(1),m.captured(3)),ms(m.captured(2),m.captured(3))};
        cut=ms(m.captured(5),m.captured(6));edge=m.captured(4);
    }
    if(!T::valid(interval)||cut<=0||cut>=interval.end-interval.start||
       (!fixed&&!suffixPlacement(noRipple,cut)))return {};
    return {true,interval,edge=="开头"?P::Edge::Head:P::Edge::Tail,cut,
        fixed?P::Placement::FixedStart:P::Placement::RippleFollowingPrimary};
}
inline QJsonObject compile(const QJsonObject&doc,const QString&prompt,const QString&turn){
    if(!enabled())return {};
    const auto syntax=parse(prompt);if(!syntax.valid||turn.isEmpty()||doc.value("clips").toArray().size()>512||
       QJsonDocument(doc).toJson(QJsonDocument::Compact).size()>2*1024*1024)return {};
    // All primary rows are needed to prove uniqueness of a timeline
    // locator. This local metadata universe grants NO source observation.
    QSet<QString> primary;
    for(auto v:doc.value("clips").toArray()){
        const auto row=v.toObject();const auto id=row.value("id").toString();
        if(row.value("track")!="video"||!row.value("videoLane").toString().isEmpty())continue;
        if(id.isEmpty()||primary.contains(id))return {};primary.insert(id);
    }
    const auto frozen=O::Frozen::freeze(doc,doc.value("id").toString(),turn,primary,{});
    const bool ripplePlacement=syntax.placement==P::Placement::RippleFollowingPrimary;
    QSet<QString> suffix;
    if(ripplePlacement){
        // Edits on timed marker/export metadata or synchronized non-primary
        // content are not part of this first scoped ripple contract.
        if(!doc.value("markers").toArray().isEmpty()||!doc.value("workRange").toObject().isEmpty()||
           !doc.value("exportSegments").toArray().isEmpty())return {};
        for(const auto&id:primary){
            const auto row=ScopeEvidence::referenceRow(doc,id);
            const auto at=row.value("startMs").toInteger(-1);
            if(at<0)return {};
            if(at>=syntax.timeline.end)suffix.insert(id);
        }
        // A bounded held-source lease for every displaced occurrence.
        if(suffix.isEmpty()||suffix.size()>3)return {};
    }
    const auto prepared=P::prepare(doc,frozen,turn,syntax.timeline,syntax.edge,syntax.cut,syntax.placement,suffix);
    if(!prepared.valid())return {};
    const auto proof=prepared.certificate,cmd=proof.value("command").toObject();
    const auto row=ScopeEvidence::referenceRow(doc,cmd.value("clipId").toString());
    const auto source=LegacyScoped::sourceIdentity(doc,row);
    if(row.isEmpty()||source.size()!=64||
       ScopeEvidence::semanticHash(prepared.after)!=proof.value("afterSemanticHash"))return {};
    if(ripplePlacement){
        if(cmd.value("ripple")!=true||cmd.value("type")!=(syntax.edge==P::Edge::Head?"trimLeft":"trimRight"))return {};
    }else if(cmd.value("type")!="trim"||LegacyScoped::resultHash(doc,prepared.after,cmd)!=proof.value("afterSemanticHash"))return {};
    const QJsonObject step{{"command",cmd},{"rowHash",ScopeEvidence::snapshotHash(row)},{"sourceIdentity",source},
        {"beforeSemanticHash",ScopeEvidence::semanticHash(doc)},{"afterSemanticHash",proof.value("afterSemanticHash")}};
    QJsonObject cert{{"version",1},{"kind",ripplePlacement?rippleKind:kind},{"projectId",doc.value("id")},{"turnId",turn},
        {"ownerHash",ScopeEvidence::promptHash(prompt)},{"revision",doc.value("revision")},
        {"snapshotHash",ScopeEvidence::snapshotHash(doc)},{"occurrence",proof},
        {"steps",QJsonArray{step}},{"afterSemanticHash",proof.value("afterSemanticHash")}};
    if(rippleEnabled())cert["operationAst"]=QJsonObject{{"version",1},{"family","trim"},{"clock","timeline_occurrence"},
        {"targetTimeline",T::json(syntax.timeline)},{"cutMs",syntax.cut},{"edge",proof.value("edge")},
        {"sourceClock","source_ms"},{"sourceBefore",proof.value("sourceBefore")},
        {"placement",proof.value("placement")},{"placementClock",ripplePlacement?"timeline_delta":"timeline_start"},
        {"targetStartFixed",true},{"suffixPolicy",ripplePlacement?"same_primary_after_original_end":"none"}};
    if(ripplePlacement){
        QJsonArray sources;
        for(auto v:proof.value("affectedSuffix").toArray()){
            const auto item=v.toObject(),row=ScopeEvidence::referenceRow(doc,item.value("id").toString());
            const auto identity=LegacyScoped::sourceIdentity(doc,row);
            if(!suffix.contains(item.value("id").toString())||identity.size()!=64||
               item.value("beforeRowHash")!=ScopeEvidence::snapshotHash(row))return {};
            sources.append(QJsonObject{{"clipId",row.value("id")},{"rowHash",item.value("beforeRowHash")},{"sourceIdentity",identity}});
        }
        if(sources.size()!=suffix.size())return {};
        cert["affectedSourceRows"]=sources;
    }
    return cert;
}
}
