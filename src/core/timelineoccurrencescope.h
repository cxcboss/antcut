#pragma once
#include "timelineunderstanding.h"

// Read-only, host-private occurrence binding. This is never a parser, media
// observation producer, permission grant, or native editing command. Callers
// independently certify the current owner purpose and authorized clip/source
// set, then independently verify real source evidence (including bytes) before
// using sourceObservation. An asset is not a timeline occurrence.
namespace TimelineOccurrenceScope {
namespace T=TimelineUnderstandingProjection;
inline constexpr int version=1;
enum class State { Unknown, Missing, Unique, Ambiguous };
struct Entry {
    QString clipId,assetId,clipHash,assetHash,contentId;
    T::Interval timeline,source;
    bool sourceKnown=false,visible=false;
    bool operator==(const Entry&) const=default;
};
struct Match {
    State state=State::Unknown;
    QList<Entry> occurrences;
    // Never publish internal ids/row hashes. Human clarification can show
    // exact timeline intervals; opaque aliases are created by the boundary.
    bool unique() const {return state==State::Unique&&occurrences.size()==1;}
};
struct SourceObservation {
    QString assetId,assetHash,actualContentId,observationDigest;
    qint64 sourceMs=-1;
    // Host-supplied actual receipt range, NOT a guessed frame or model claim.
    T::Interval observedRange;
};
class Frozen {
    QString project_,owner_,docHash_;
    qint64 revision_=-1;
    QJsonObject document_;
    QHash<QString,QJsonObject> assets_;
    QHash<QString,QList<T::Interval>> sourceDomains_;
    QList<Entry> entries_;
    bool valid_=false,unknownTimeline_=false;
    static bool covered(const QList<T::Interval>&rr,T::Interval interval){
        for(const auto&r:rr)if(T::contains(r,interval))return true;
        return false;
    }
    bool current(const QJsonObject&doc,const QString&owner) const {
        return valid_&&owner==owner_&&doc.value("id")==project_&&doc.value("revision")==revision_&&
            ScopeEvidence::snapshotHash(doc)==docHash_&&doc==document_;
    }
    static Match result(QList<Entry> x,bool uncertain=false){
        std::sort(x.begin(),x.end(),[](const Entry&a,const Entry&b){
            if(a.timeline.start!=b.timeline.start)return a.timeline.start<b.timeline.start;
            return a.timeline.end<b.timeline.end;
        });
        // A known second candidate is definitely ambiguous. If there is
        // only one observed candidate but unknown geometry in owner scope,
        // do not imply uniqueness or claim absence.
        if(x.size()>1)return {State::Ambiguous,x};
        if(uncertain)return {State::Unknown,x};
        if(x.size()==1)return {State::Unique,x};
        return {State::Missing,{}};
    }
public:
    static Frozen freeze(const QJsonObject&doc,const QString&project,const QString&owner,
                         const QSet<QString>&authorizedPrimaryClips,
                         const QHash<QString,QList<T::Interval>>&authorizedSourceRanges){
        Frozen f;
        if(!T::safeId(project)||!T::safeId(owner)||doc.value("id")!=project||
           !T::integer(doc.value("revision"),0,9007199254740991LL)||
           authorizedPrimaryClips.isEmpty()||authorizedPrimaryClips.size()>20000||authorizedSourceRanges.size()>20000)return f;
        QHash<QString,QJsonObject> clips,allAssets;
        if(!T::exactRowMap(doc.value("clips").toArray(),clips)||!T::exactRowMap(doc.value("assets").toArray(),allAssets))return f;
        for(auto it=authorizedSourceRanges.constBegin();it!=authorizedSourceRanges.constEnd();++it){
            const auto row=allAssets.value(it.key());
            if(row.isEmpty()||row.value("kind")!="video"||!T::integer(row.value("durationMs"),1)||it->isEmpty()||it->size()>256)return {};
            auto rr=*it;std::sort(rr.begin(),rr.end(),[](const auto&a,const auto&b){return a.start<b.start;});
            qint64 end=-1;for(auto i:rr){if(!T::valid(i)||i.end>row.value("durationMs").toInteger()||i.start<end)return {};end=i.end;}
            f.sourceDomains_.insert(it.key(),rr);f.assets_.insert(it.key(),row);
        }
        for(const auto&id:authorizedPrimaryClips){
            const auto c=clips.value(id);if(c.isEmpty()||!T::safeId(id)||c.value("track")!="video"||
                !c.value("videoLane").toString().isEmpty())return {};
            const bool visible=!c.value("disabled").toBool()&&
                (!c.value("opacity").isDouble()||c.value("opacity").toDouble()>0);
            const auto timeline=T::range(c,"startMs","durationMs");
            if(!timeline){f.unknownTimeline_=true;continue;}
            const auto aid=c.value("assetId").toString();const auto a=allAssets.value(aid);
            if(!T::safeId(aid)||a.isEmpty()||a.value("kind")!="video"||!Edit::isImportedAsset(a)||
                a.value("generated").toBool()||a.contains("generatedSound")||a.contains("stemModel"))return {};
            Entry entry{id,aid,ScopeEvidence::snapshotHash(c),ScopeEvidence::snapshotHash(a),
                a.value("contentId").toString(),*timeline,{},false,visible};
            // Qt native trim can persist an explicitly null speed together
            // with the exact positive sourceDurationMs. Both native renderers
            // and Edit use the stored span and default 1x speed. Qualify only
            // that exact equal-span native representation on a read-only
            // geometry copy; retain the original raw row/digest unchanged.
            auto geometry=c;
            if(c.contains("speed")&&c.value("speed").isNull()&&
               T::integer(c.value("sourceDurationMs"),1)&&c.value("sourceDurationMs")==c.value("durationMs"))
                geometry.remove("speed");
            const auto map=T::nominal(geometry,a);
            // Exact metadata locator is independent of source-map proof.
            // A complex rate is still a real selectable row; content-based
            // matching or native media operations need separate proof.
            if(map&&map->sourceSpan==map->timelineSpan&&c.value("speed").toDouble(1)==1&&
                !c.value("transition").isObject()&&T::digest(entry.contentId)&&!T::unsupportedRate(c)){
                entry.source=map->source;entry.sourceKnown=true;
            }
            f.entries_.append(entry);
        }
        f.project_=project;f.owner_=owner;f.revision_=doc.value("revision").toInteger();f.document_=doc;
        f.docHash_=ScopeEvidence::snapshotHash(doc);f.valid_=true;return f;
    }
    bool ready() const {return valid_;}
    // Explicit timeline interval names a whole actual occurrence. A smaller
    // interval must not be interpreted as an edit destination or source
    // interval. Owner parser must certify timeline-clock domain first.
    Match exactTimeline(const QJsonObject&doc,const QString&owner,T::Interval timeline) const {
        if(!current(doc,owner)||!T::valid(timeline))return {};
        QList<Entry> m;for(const auto&e:entries_)if(e.timeline==timeline)m.append(e);
        return result(m,unknownTimeline_);
    }
    // Explicit current timeline point uses half-open [start,end) intervals.
    Match timelinePoint(const QJsonObject&doc,const QString&owner,qint64 ms) const {
        if(!current(doc,owner)||ms<0||ms>=T::maxMs)return {};
        QList<Entry> m;for(const auto&e:entries_)if(ms>=e.timeline.start&&ms<e.timeline.end)m.append(e);
        return result(m,unknownTimeline_);
    }
    // Explicit one selected current occurrence is distinct from a mere
    // source bin selection; only a trusted native selection can supply IDs.
    Match selected(const QJsonObject&doc,const QString&owner,const QStringList&selection)const{
        if(!current(doc,owner)||selection.size()!=1||selection.first().isEmpty())return {};
        QList<Entry> m;for(const auto&e:entries_)if(e.clipId==selection.first())m.append(e);
        // This explicit exact selected row does not claim source mapping,
        // visibility or permission to edit; those are independent.
        return result(m,m.isEmpty());
    }
    // Potential source membership only, not proof a rendered pixel was
    // unobscured or of a natural-language visual description. The caller
    // also validates actual render/semantic evidence where needed.
    // The caller maps provider observation alias to a truly qualified local
    // immutable source record and independently checks the actual current
    // bytes/receipt. Same bytes imported under different IDs are not silently
    // conflated; if another owner-scoped asset with same digest is present,
    // first-slice source-clock/provenance proof is insufficient for uniqueness.
    Match sourceObservation(const QJsonObject&doc,const QString&owner,const SourceObservation&obs)const{
        if(!current(doc,owner)||!T::digest(obs.actualContentId)||!T::digest(obs.observationDigest)||
            !T::valid(obs.observedRange)||obs.sourceMs<obs.observedRange.start||obs.sourceMs>=obs.observedRange.end||
            obs.sourceMs<0||obs.sourceMs>=T::maxMs||!assets_.contains(obs.assetId)||
            !covered(sourceDomains_.value(obs.assetId),obs.observedRange))return {};
        const auto a=assets_.value(obs.assetId);
        if(obs.assetHash!=ScopeEvidence::snapshotHash(a)||a.value("contentId")!=obs.actualContentId)return {};
        QList<Entry> m;bool unknown=unknownTimeline_;
        for(const auto&e:entries_){
            if(!e.visible)continue;
            if(e.assetId!=obs.assetId){
                if(!T::digest(e.contentId)||e.contentId==obs.actualContentId)unknown=true;
                continue;
            }
            if(!e.sourceKnown){unknown=true;continue;}
            if(obs.sourceMs>=e.source.start&&obs.sourceMs<e.source.end)m.append(e);
        }
        return result(m,unknown);
    }
};
} // namespace TimelineOccurrenceScope
