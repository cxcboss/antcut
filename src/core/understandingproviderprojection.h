#pragma once
#include "sourceunderstandingslice.h"
#include "timelineunderstanding.h"

// A host-owned, read-only composer. It neither recognizes media nor grants
// edits. A provider sees only this payload, NEVER its private native bindings.
// Every use requires an independently frozen owner/current-draft authority
// and fresh content proof. Missing proof is not evidence of absence.
namespace UnderstandingProviderProjection {
namespace T=TimelineUnderstandingProjection;
namespace S=SourceUnderstandingSlice;
namespace U=SourceUnderstanding;
inline constexpr int version=1,maxSources=24,maxClips=512,maxRanges=256;
inline constexpr qsizetype maxPayloadBytes=2*1024*1024;
enum class Access { MetadataOnly, SourceEvidence };
struct QualifiedSource {
    QString assetId,assetRowHash,currentContentId;
    U::Grant grant;
    // The host independently checks the actual current file/content receipt;
    // a cached digest or a provider-supplied value is NOT sufficient.
    std::function<QString()> currentActualContentId;
};
struct Projection {
    bool current=false;
    QJsonObject payload{{"version",version},{"status","unavailable"}};
    QHash<QString,QString> privateSourceIds,privateClipIds;
};
inline bool boundedNumber(const QJsonValue&v,double limit=double(T::maxMs)){
    return v.isDouble()&&std::isfinite(v.toDouble())&&std::abs(v.toDouble())<=limit;
}
inline void addNumber(QJsonObject&out,const QJsonObject&row,const char*key,double limit=double(T::maxMs)){
    if(boundedNumber(row[key],limit))out[key]=row[key];
}
inline void addBoolean(QJsonObject&out,const QJsonObject&row,const char*key){
    if(row[key].isBool())out[key]=row[key];
}
inline QJsonObject mediaGeometry(const QJsonObject&asset) {
    QJsonObject row{{"durationMs",asset["durationMs"]},{"geometryStatus","current_document_metadata"}};
    if(asset["kind"]=="video"||asset["kind"]=="audio"||asset["kind"]=="image")row["kind"]=asset["kind"];
    if(T::integer(asset["width"],1,16384))row["width"]=asset["width"];
    if(T::integer(asset["height"],1,16384))row["height"]=asset["height"];
    if(boundedNumber(asset["fps"],1000)&&asset["fps"].toDouble()>0)row["fps"]=asset["fps"];
    addBoolean(row,asset,"hasAudio");
    return row;
}
inline bool rawRefShape(const QString&ref,const QString&digest){
    return ref.size()==129&&ref.startsWith(digest+"/")&&U::fingerprint(ref.mid(65));
}
class FrozenProjection {
    struct SourceScope {QString id,hash,alias;QJsonArray ranges;};
    QString project_,owner_,documentHash_;
    qint64 revision_=-1;
    Access access_=Access::MetadataOnly;
    T::FrozenScope timeline_;
    QList<SourceScope> sources_;
    QHash<QString,QString> assetAliases_,clipAliases_;
    bool valid_=false;

    bool proofCurrent(const SourceScope&scope,const QualifiedSource&proof) const {
        const auto &g=proof.grant;
        QList<MultimodalEvidence::Range> allowed;
        if(proof.assetId!=scope.id||proof.assetRowHash!=scope.hash||
           !U::fingerprint(proof.currentContentId)||!proof.currentActualContentId||
           g.project!=project_||g.owner!=owner_||g.asset!=scope.id||g.digest!=proof.currentContentId||
           !U::grantValid(g,allowed)||S::jsonRanges(allowed)!=scope.ranges)return false;
        for(const auto &ref:g.currentRawRefs)if(!rawRefShape(ref,g.digest))return false;
        return proof.currentActualContentId()==proof.currentContentId;
    }
    QJsonObject clipGeometry(const QJsonObject&derived,const QJsonObject&actual,
                             QHash<QString,QString>&lanes) const {
        const auto id=derived["id"].toString();
        QJsonObject row{{"clip",clipAliases_.value(id)},{"mappingStatus",derived["mappingStatus"]},
            {"renderedEffectStatus","not_observed"}};
        const QSet<QString> tracks{"video","audio","voice","subtitle","sticker"};
        const auto track=derived["track"].toString();
        if(!tracks.contains(track))return row;
        row["track"]=track;
        for(auto k:{"startMs","durationMs","scopedOrder","videoLaneOrder","volume","mixDb","fadeInMs","fadeOutMs",
            "audioFadeInMs","audioFadeOutMs","scaleX","scaleY","positionX","positionY","rotation","opacity"})
            addNumber(row,derived,k);
        for(auto k:{"disabled","audioDetached","sourceAudioDeclared","muted","flipX"})addBoolean(row,derived,k);
        // Actual editable clip geometry, even when no source read is
        // permitted. No implied source identity, render or content proof.
        if(T::integer(actual["inMs"]))row["inMs"]=actual["inMs"];
        if(T::integer(actual["sourceDurationMs"],1))row["sourceDurationMs"]=actual["sourceDurationMs"];
        if(boundedNumber(actual["speed"],100)&&actual["speed"].toDouble()>0)row["speed"]=actual["speed"];
        if(track=="video"){
            const auto lane=derived["videoLane"].toString();
            if(derived["videoLane"].isString()){
                if(lane.isEmpty())row["primaryLane"]=true;
                else {
                    if(!lanes.contains(lane))lanes.insert(lane,QString("lane%1").arg(lanes.size()));
                    row["lane"]=lanes.value(lane);row["primaryLane"]=false;
                }
            }
            if(derived["declaredTransition"].isObject()){
                const auto declared=derived["declaredTransition"].toObject();
                QJsonObject transition{{"status","declared_not_rendered"}};
                if(T::integer(declared["durationMs"],1))transition["durationMs"]=declared["durationMs"];
                const auto from=declared["fromClipId"].toString();
                if(clipAliases_.contains(from))transition["fromClip"]=clipAliases_.value(from);
                row["transition"]=transition;
            }
        }
        const auto audioStatus=derived["audioRouteStatus"].toString();
        const QSet<QString> audioStates{"disabled","detached","source_not_authorized","no_audio_declared","volume_zero","metadata_only"};
        if(audioStates.contains(audioStatus))row["audioRouteStatus"]=audioStatus;
        if(track=="subtitle"){
            row["captionTextStatus"]="withheld_or_unknown";
            if(derived["captionTextStatus"]=="available"&&T::safeText(derived["text"].toString(),4096)){
                row["text"]=derived["text"];row["captionTextStatus"]="available";
            }
        }
        for(auto k:{"separatedFrom","transcribedFrom","pairId"}){
            const auto bound=derived[k].toString();
            if(clipAliases_.contains(bound))row[k]=clipAliases_.value(bound);
        }
        // FrozenScope emitted nominal affine mappings only for enabled
        // authorized clips; source aliases are per request (not native IDs).
        if(access_==Access::SourceEvidence&&derived["mappingStatus"]=="nominal_affine"){
            const auto alias=assetAliases_.value(derived["assetId"].toString());
            if(!alias.isEmpty()){
                row["source"]=alias;
                // No references were supplied to the Timeline projector:
                // these rows contain only nominal map and authorized range.
                // Reconstruct the allowlisted shape anyway.
                QJsonArray maps;
                for(const auto &v:derived["sourceMappings"].toArray()){
                    const auto m=v.toObject();
                    maps.append(QJsonObject{{"sourceRange",m["sourceRange"]},{"timelineSampleRange",m["timelineSampleRange"]},
                        {"sourceAnchorMs",m["sourceAnchorMs"]},{"timelineAnchorMs",m["timelineAnchorMs"]},
                        {"sourceSpanMs",m["sourceSpanMs"]},{"timelineSpanMs",m["timelineSpanMs"]}});
                }
                row["sourceMappings"]=maps;
            }
        }
        return row;
    }
public:
    static FrozenProjection freeze(const QJsonObject&doc,const QString&ownerProject,const QString&ownerTurn,
              qint64 revision,const QSet<QString>&allowedClips,const QHash<QString,QList<T::Interval>>&allowedSources,
              Access access) {
        FrozenProjection f;
        if(!T::safeId(ownerTurn)||allowedClips.size()>maxClips||allowedSources.size()>maxSources||
           (access!=Access::MetadataOnly&&access!=Access::SourceEvidence)||
           (access==Access::MetadataOnly&&!allowedSources.isEmpty()))return f;
        f.timeline_=T::FrozenScope::freeze(doc,ownerProject,revision,allowedClips,allowedSources);
        if(!f.timeline_.project(doc).current)return f;
        f.project_=ownerProject;f.owner_=ownerTurn;f.documentHash_=ScopeEvidence::snapshotHash(doc);
        f.revision_=revision;f.access_=access;
        qsizetype totalRanges=0;
        // Stable document order; never iterate a hash to assign aliases.
        for(const auto &v:doc["assets"].toArray()){
            const auto asset=v.toObject();const auto id=asset["id"].toString();
            if(!allowedSources.contains(id))continue;
            if(asset["kind"]!="video"&&asset["kind"]!="audio"&&asset["kind"]!="image")return {};
            auto rs=allowedSources.value(id);
            std::sort(rs.begin(),rs.end(),[](T::Interval a,T::Interval b){return a.start<b.start||(a.start==b.start&&a.end<b.end);});
            QList<MultimodalEvidence::Range> merged;
            for(const auto &r:rs){
                if(r.start<0||r.end<=r.start||r.end>MultimodalEvidence::maxTime)return {};
                if(!merged.isEmpty()&&r.start<=merged.last().b)merged.last().b=qMax(merged.last().b,r.end);
                else merged.append({r.start,r.end});
            }
            totalRanges+=merged.size();
            if(merged.isEmpty()||merged.size()>MultimodalEvidence::maxRangeCount||totalRanges>maxRanges)return {};
            const auto alias=QString("s%1").arg(f.sources_.size());
            f.sources_.append({id,ScopeEvidence::snapshotHash(asset),alias,S::jsonRanges(merged)});
            f.assetAliases_.insert(id,alias);
        }
        for(const auto &v:doc["clips"].toArray()){
            const auto id=v.toObject()["id"].toString();
            if(allowedClips.contains(id))f.clipAliases_.insert(id,QString("c%1").arg(f.clipAliases_.size()));
        }
        if(f.sources_.size()!=allowedSources.size()||f.clipAliases_.size()!=allowedClips.size())return {};
        f.valid_=true;return f;
    }
    // readCurrentDocument and ownerCurrent are host callbacks only. A
    // metadata-only request cannot carry source grants or invoke their
    // callbacks/Store query. No implicit grant from timeline membership.
    Projection compose(Store&db,const std::function<QJsonObject()>&readCurrentDocument,
                       const std::function<bool()>&ownerCurrent,const QList<QualifiedSource>&proofs={}) const {
        if(!valid_||!readCurrentDocument||!ownerCurrent||!ownerCurrent()||proofs.size()>sources_.size()||
           (access_==Access::MetadataOnly&&!proofs.isEmpty()))return {};
        const auto doc=readCurrentDocument();
        const auto timeline=timeline_.project(doc);
        if(!timeline.current)return {};
        const auto currentScope=[&]{
            if(!ownerCurrent())return false;
            const auto latest=readCurrentDocument();
            return latest["id"]==project_&&T::integer(latest["revision"],0,9007199254740991LL)&&
                latest["revision"].toInteger()==revision_&&ScopeEvidence::snapshotHash(latest)==documentHash_;
        };
        QHash<QString,QJsonObject> assets,clips;
        if(!T::exactRowMap(doc["assets"].toArray(),assets)||!T::exactRowMap(doc["clips"].toArray(),clips))return {};
        QHash<QString,const QualifiedSource*> qualified;
        for(const auto &proof:proofs){
            if(!assetAliases_.contains(proof.assetId)||qualified.contains(proof.assetId))return {};
            qualified.insert(proof.assetId,&proof);
        }
        // Verify every supplied source authority before reading any raw
        // Store record. A malformed grant cannot trigger an observation
        // fetch in some other otherwise-valid source.
        for(const auto &scope:sources_)
            if(const auto proof=qualified.value(scope.id,nullptr);proof&&(!currentScope()||!proofCurrent(scope,*proof)))return {};
        QJsonArray sources,rows;QHash<QString,QString> lanes;
        QStringList markers{project_,owner_,doc["name"].toString()};
        qsizetype receiptBytes=0;
        for(const auto &scope:sources_){
            const auto asset=assets.value(scope.id);
            if(ScopeEvidence::snapshotHash(asset)!=scope.hash)return {};
            markers.append(scope.id);markers.append(scope.hash);
            for(auto k:{"path","name","fileName"})markers.append(asset[k].toString());
            QJsonObject row{{"source",scope.alias},{"sourceRanges",scope.ranges},
                {"declaredMedia",mediaGeometry(asset)},{"evidenceStatus","unavailable"}};
            const auto proof=qualified.value(scope.id,nullptr);
            if(proof){
                if(!currentScope()||!proof->grant.current())return {};
                // Validate explicitly granted immutable raw receipts before
                // selection. An absent or fabricated receipt isn't "no cues".
                for(const auto &ref:proof->grant.currentRawRefs){
                    QJsonObject raw;
                    if(!U::rawCurrent(db,proof->grant,ref,raw))return {};
                    const auto n=QJsonDocument(raw).toJson(QJsonDocument::Compact).size();
                    if(n>S::maxRawBytes-receiptBytes)return {};
                    receiptBytes+=n;markers.append(ref);
                }
                markers.append(proof->currentContentId);
                auto local=proof->grant;
                const auto originalCurrent=local.current;
                local.current=[&]{return ownerCurrent()&&originalCurrent();};
                // This can query exactly the independently frozen ranges,
                // not the original clip's broader source/chunk coverage.
                auto evidence=S::query(db,local,{S::Mode::Range,scope.ranges,-1,{},int(sources.size())});
                if(!currentScope()||!originalCurrent())return {};
                const auto status=evidence["status"].toString();
                if(status=="observations_only"||status=="unknown"){
                    if(evidence["source"]!=int(sources.size())||!evidence.value("requestedRanges").isArray()||
                       evidence.value("requestedRanges").toArray()!=scope.ranges||
                       evidence["scopeRestricted"]!=false)return {};
                    evidence.remove("source");
                    row["observations"]=evidence;
                    row["evidenceStatus"]=status;
                }else if(status!="unavailable")return {};
            }
            sources.append(row);
            if(QJsonDocument(sources).toJson(QJsonDocument::Compact).size()>maxPayloadBytes)return {};
        }
        for(const auto &v:timeline.payload["clips"].toArray()){
            const auto derived=v.toObject();const auto id=derived["id"].toString();
            if(!clipAliases_.contains(id)||!clips.contains(id))return {};
            markers.append(id);markers.append(clips.value(id)["videoLane"].toString());
            rows.append(clipGeometry(derived,clips.value(id),lanes));
        }
        QJsonObject payload{{"version",version},{"status","scoped_projection"},{"revision",revision_},
            {"scopeSemantics","authorized_members_only"},{"geometrySemantics","half_open_nominal_document_metadata_not_rendered"},
            {"sourceAccess",access_==Access::MetadataOnly?"metadata_only":"explicit_source_evidence"},
            {"sourceEvidenceSemantics","samples_and_complete_cues_only_unobserved_time_unknown"},
            {"writeAuthority",false},{"sources",sources},{"clips",rows}};
        if(S::privateText(payload,markers)||QJsonDocument(payload).toJson(QJsonDocument::Compact).size()>maxPayloadBytes)return {};
        // Full current content proof at acquisition and just before return;
        // during slicing the grant callback guards cancellation/staleness.
        // A caller still has to recheck current authorization at actual
        // provider dispatch; this result is not a persistent permission.
        for(const auto &scope:sources_)
            if(const auto proof=qualified.value(scope.id,nullptr);proof&&!proofCurrent(scope,*proof))return {};
        if(!currentScope())return {};
        for(const auto &proof:proofs)if(!proof.grant.current())return {};
        if(!ownerCurrent())return {};
        Projection result;result.current=true;result.payload=payload;
        for(auto it=assetAliases_.cbegin();it!=assetAliases_.cend();++it)result.privateSourceIds[it.value()]=it.key();
        for(auto it=clipAliases_.cbegin();it!=clipAliases_.cend();++it)result.privateClipIds[it.value()]=it.key();
        return result;
    }
};
} // namespace UnderstandingProviderProjection
