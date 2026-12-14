#pragma once
#include "core/timelineoccurrencescope.h"
#include "legacyscoped.h"

// Actual Edit native shadow, never a live edit or a model-authorized write.
// The host must independently parse the owner speech act, typed current
// timeline locator, exact edge/amount and ripple policy, qualify held source
// bytes for every affected row, freeze owner/job/current document/epoch, then
// compare complete shadow and use one native CAS + receipt. Nothing in this
// module grants permission from a guessed source observation.
namespace OccurrenceEditPrep {
namespace O=TimelineOccurrenceScope;
namespace T=TimelineUnderstandingProjection;
enum class Edge {Head,Tail};
enum class Placement {FixedStart,RippleFollowingPrimary};
struct Result {
    QJsonObject after,certificate;
    bool valid()const{return !after.isEmpty()&&!certificate.isEmpty();}
};
inline Result prepare(const QJsonObject&doc,const O::Frozen&scope,const QString&owner,T::Interval targetTimeline,
                      Edge edge,qint64 cut,Placement placement,const QSet<QString>&authorizedSuffix={}){
    const auto target=scope.exactTimeline(doc,owner,targetTimeline);
    if(!target.unique()||cut<=0||cut>=targetTimeline.end-targetTimeline.start)return {};
    const auto match=target.occurrences.first();if(!match.sourceKnown||!match.visible||match.timeline!=targetTimeline)return {};
    const auto row=ScopeEvidence::referenceRow(doc,match.clipId);
    if(!LegacyScoped::independentVideo(doc,row)||ScopeEvidence::snapshotHash(row)!=match.clipHash)return {};
    const auto original=doc.value("clips").toArray();QHash<QString,QJsonObject> raw;
    if(!T::exactRowMap(original,raw))return {};
    const auto ripple=placement==Placement::RippleFollowingPrimary;
    QSet<QString> shift;QList<T::Interval> primary;QJsonArray affected;
    // The first slice supports ordinary independent 1x primary-video ripple.
    // Other lane or timed independent content spanning the affected region
    // cannot silently become desynchronized. Future explicit cross-track
    // policy can independently qualify it, never inherit from this one.
    for(const auto&v:original){
        const auto c=v.toObject();const auto id=c.value("id").toString();const auto time=T::range(c,"startMs","durationMs");
        if(!time)return {};
        const bool primaryVideo=c.value("track")=="video"&&c.value("videoLane").toString().isEmpty();
        if(primaryVideo)primary.append(*time);
        if(id==match.clipId)continue;
        if(!ripple)continue;
        if(!primaryVideo){if(time->end>targetTimeline.start)return {};continue;}
        if(time->start<targetTimeline.end&&time->end>targetTimeline.start)return {};
        if(time->start>=targetTimeline.end){
            if(!LegacyScoped::independentVideo(doc,c)||time->start<cut)return {};
            shift.insert(id);
            affected.append(QJsonObject{{"id",id},{"beforeRowHash",ScopeEvidence::snapshotHash(c)},
                {"beforeStartMs",time->start},{"afterStartMs",time->start-cut}});
        }
    }
    std::sort(primary.begin(),primary.end(),[](auto a,auto b){return a.start<b.start;});
    for(qsizetype i=1;i<primary.size();++i)if(primary[i].start<primary[i-1].end)return {};
    if(shift!=authorizedSuffix||(!ripple&&!authorizedSuffix.isEmpty()))return {};
    const auto in=match.source.start+(edge==Edge::Head?cut:0),length=targetTimeline.end-targetTimeline.start-cut;
    const QJsonObject trim{{"type","trim"},{"clipId",match.clipId},{"inMs",in},{"durationMs",length}};
    QJsonObject command=trim;
    if(ripple)command={{"type",edge==Edge::Head?QStringLiteral("trimLeft"):QStringLiteral("trimRight")},
        {"clipId",match.clipId},{"atMs",edge==Edge::Head?targetTimeline.start+cut:targetTimeline.end-cut},{"ripple",true}};
    auto after=doc;
    try{
        if(ripple){if(Edit::applyTimelineAction(after,command.value("type").toString(),command).isEmpty())return {};Edit::updateFrameRate(after);}
        else Edit::apply(after,"trim",trim);
    }catch(const std::exception&){return {};}
    auto actual=after.value("clips").toArray();if(actual.size()!=original.size())return {};
    auto normalized=after;
    for(qsizetype i=0;i<original.size();++i){
        const auto old=original.at(i).toObject(),next=actual.at(i).toObject();const auto id=old.value("id").toString();
        if(next.value("id")!=id)return {};
        if(shift.contains(id)){
            auto expected=old;expected["startMs"]=old.value("startMs").toInteger()-cut;
            if(next!=expected)return {};
            actual[i]=old; // independent native single-target proof below
        }else if(id!=match.clipId&&old!=next)return {};
    }
    normalized["clips"]=actual;
    if(LegacyScoped::resultHash(doc,normalized,trim).size()!=64||
        after.value("assets")!=doc.value("assets"))return {};
    // Exact native diff replay, no unexpected mutation through normalization.
    const auto delta=Edit::diff(doc,after);if(delta.isEmpty())return {};
    auto undo=after,redo=doc;
    if(Edit::replay(undo,delta,true)!=0||Edit::replay(redo,delta,false)!=0||
        ScopeEvidence::semanticHash(undo)!=ScopeEvidence::semanticHash(doc)||
        ScopeEvidence::semanticHash(redo)!=ScopeEvidence::semanticHash(after))return {};
    QJsonObject certificate{{"version",1},{"project",doc.value("id")},{"owner",owner},{"revision",doc.value("revision")},
        {"beforeHash",ScopeEvidence::snapshotHash(doc)},{"afterSemanticHash",ScopeEvidence::semanticHash(after)},
        {"target",match.clipId},{"targetRowHash",match.clipHash},{"targetAssetHash",match.assetHash},
        {"targetTimeline",T::json(targetTimeline)},{"sourceBefore",T::json(match.source)},
        {"cutMs",cut},{"edge",edge==Edge::Head?QStringLiteral("head"):QStringLiteral("tail")},
        {"placement",ripple?QStringLiteral("ripple_primary"):QStringLiteral("fixed_start")},{"affectedSuffix",affected},
        {"command",command},{"patchHash",ScopeEvidence::snapshotHash(QJsonObject{{"patch",delta}})}};
    return {after,certificate};
}
} // namespace OccurrenceEditPrep
