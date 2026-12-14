#pragma once
#include "understandingproviderprojection.h"
#include "../providerwholescope.h"
#include <QUuid>

// First bounded ordinary empty-bin composition candidate contract.
// A planner may select actual source intervals and refer to observations.
// It cannot mint authority, declare an observation true, or execute a command.
// Host must separately check the active owner, planner destination/consent, native transaction/receipt,
// and (eventually) rendered result. Never serialize private native command
// or bindings back to an external provider.
namespace SourceUnderstandingPlan {
namespace P=UnderstandingProviderProjection;
namespace T=TimelineUnderstandingProjection;
namespace S=SourceUnderstandingSlice;
namespace U=SourceUnderstanding;
inline constexpr int version=1,maxSegments=8,maxEvidenceUses=16;
inline constexpr qint64 minSegmentMs=250,maxSegmentMs=30000,maxTotalMs=120000;
inline constexpr qsizetype maxCandidateBytes=64*1024;
enum class Disposition { Rejected, Clarify, Candidate };
class FrozenCandidate;
class ValidatedCandidate {
    Disposition disposition_=Disposition::Rejected;
    QJsonObject command_;
    QString privateBasis_;
    friend class FrozenCandidate;
public:
    Disposition disposition() const{return disposition_;}
    // Native host only: structurally validated proposal, NOT permission to
    // write. No model reason/reply text is carried into the native command.
    QJsonObject nativeCandidate() const{return command_;}
};
inline bool optionalEmptyArray(const QJsonValue&v){
    return v.isUndefined()||v.isNull()||(v.isArray()&&v.toArray().isEmpty());
}
inline bool optionalEmptyObject(const QJsonValue&v){
    return v.isUndefined()||v.isNull()||(v.isObject()&&v.toObject().isEmpty());
}
inline bool falseOrUnset(const QJsonValue&v){
    return v.isUndefined()||v.isNull()||(v.isBool()&&!v.toBool());
}
inline bool emptyDraft(const QJsonObject&d){
    return d.value("clips").isArray()&&d.value("clips").toArray().isEmpty()&&
        optionalEmptyArray(d.value("markers"))&&optionalEmptyObject(d.value("workRange"))&&
        optionalEmptyArray(d.value("exportSegments"))&&falseOrUnset(d.value("internalTimelineDraft"));
}
inline bool keys(const QJsonObject&o,const QSet<QString>&required,const QSet<QString>&optional={}){
    for(const auto&k:required)if(!o.contains(k))return false;
    for(auto it=o.begin();it!=o.end();++it)if(!required.contains(it.key())&&!optional.contains(it.key()))return false;
    return true;
}
inline bool textOnly(const QJsonValue&v,qsizetype max,const QStringList&privateMarkers){
    return v.isUndefined()||(v.isString()&&v.toString().size()<=max&&!S::privateText(v,privateMarkers));
}
inline bool actualUse(const QJsonObject&obs,const QJsonObject&use,MultimodalEvidence::Range selected){
    if(!keys(use,{"kind","ordinal"}))return false;
    qint64 ordinal;
    if(!MultimodalEvidence::number(use.value("ordinal"),ordinal,U::maxRows-1))return false;
    const auto kind=use.value("kind").toString();
    const auto rows=kind=="frame"?obs.value("frames").toArray():
        kind=="speech"?obs.value("speech").toArray():QJsonArray{};
    if(ordinal>=rows.size())return false;
    const auto row=rows.at(qsizetype(ordinal)).toObject();
    if(row.value("id")!=ordinal)return false;
    if(kind=="frame"){
        qint64 sample;
        return row.value("origin")=="provider_frame_observation"&&row.value("coverage")=="sample_point_only"&&
            MultimodalEvidence::number(row.value("sampleMs"),sample)&&sample>=selected.a&&sample<selected.b&&
            (!row.value("scene").toString().trimmed().isEmpty()||!row.value("events").toArray().isEmpty()||
             !row.value("visibleText").toArray().isEmpty());
    }
    MultimodalEvidence::Range r;
    // A cue is an actual ASR estimate, including uncertain ones; timing
    // may inform selection but text is not promoted to verified fact.
    return kind=="speech"&&row.value("origin")=="local_asr"&&row.value("status")=="estimate_not_verified"&&
        row.value("uncertain").isBool()&&MultimodalEvidence::span(row,r)&&selected.a<=r.a&&r.b<=selected.b&&
        !row.value("text").toString().trimmed().isEmpty();
}
class FrozenCandidate {
    QString project_,turn_,jobId_,docHash_,basis_;
    qint64 revision_=-1;
    QJsonObject proof_,spec_;
    P::FrozenProjection scope_;
    P::Projection expected_;
    QHash<QString,QString> digests_;
    QStringList markers_;
    bool valid_=false;

    bool ownerCurrent(Store&db,const std::function<bool()>&activeOwner) const {
        if(!activeOwner||!activeOwner())return false;
        const auto d=db.get("documents",project_),j=db.get("jobs",jobId_);
        const auto owner=db.get("chat/"+project_,turn_);
        if(j.value("id")!=jobId_||j.value("projectId")!=project_||j.value("scope")!=project_||j.value("messageId")!=turn_||
           j.value("status")!="running"||j.value("stage")!="plan"||j.value("requiresTimelineEdit")!=true||
           !falseOrUnset(j.value("sceneNarration"))||!falseOrUnset(j.value("autoName"))||
           !falseOrUnset(j.value("verifiedEditing"))||
           !falseOrUnset(j.value("wantsExport"))||!falseOrUnset(j.value("savedTimelineEdit"))||
           !falseOrUnset(j.value("adviceOnly"))||!falseOrUnset(j.value("nameFromContent"))||
           !optionalEmptyArray(j.value("commands"))||
           (!(j.value("index").isUndefined()||j.value("index").isNull())&&
            (!j.value("index").isDouble()||j.value("index").toDouble()!=0))||
           !optionalEmptyArray(owner.value("attachments"))||!optionalEmptyArray(owner.value("sourcePaths"))||
           !emptyDraft(d)||d.value("id")!=project_||d.value("revision")!=revision_||
           ScopeEvidence::snapshotHash(d)!=docHash_||db.hasRoundEdits(project_,jobId_)||
           ProviderWholeScope::current(db,j,d)!=proof_)return false;
        return activeOwner();
    }
    P::Projection recompose(Store&db,const QList<P::QualifiedSource>&sources,
                            const std::function<bool()>&activeOwner) const {
        if(!ownerCurrent(db,activeOwner))return {};
        for(const auto&source:sources)
            if(!digests_.contains(source.assetId)||digests_.value(source.assetId)!=source.currentContentId)return {};
        return scope_.compose(db,[&]{return db.get("documents",project_);},
            [&]{return ownerCurrent(db,activeOwner);},sources);
    }
    bool exactProjection(const P::Projection&p) const{
        return p.current&&p.payload==expected_.payload&&p.privateSourceIds==expected_.privateSourceIds&&
            p.privateClipIds==expected_.privateClipIds;
    }
    bool nativeStructure(const QJsonObject&before,const QJsonObject&after,const QJsonObject&command) const {
        if(!valid_||!emptyDraft(before)||ScopeEvidence::snapshotHash(before)!=docHash_||
           !T::integer(after.value("revision"),0,9007199254740991LL)||
           (after.value("revision").toInteger()!=revision_&&after.value("revision").toInteger()!=revision_+1)||
           !WholePurpose::emptyCreativeResult(spec_,before,after,command))return false;
        const auto segments=command.value("segments").toArray(),rows=after.value("clips").toArray();
        if(rows.size()!=segments.size()||rows.isEmpty())return false;
        qint64 at=0;QSet<QString> seen;
        for(qsizetype i=0;i<rows.size();++i){
            const auto c=rows.at(i).toObject(),shot=segments.at(i).toObject();
            // Fresh native assembleVideo emits exactly this row shape. A
            // UUID shape is necessary but NOT proof of generated identity;
            // a real native Edit::diff transaction/receipt remains required.
            const auto id=c.value("id").toString();
            const QUuid uuid(id);
            if(!keys(c,{"id","assetId","track","startMs","inMs","durationMs","volume"})||
               uuid.isNull()||uuid.toString(QUuid::WithoutBraces)!=id||seen.contains(id)||
               c.value("track")!="video"||c.value("volume")!=1||c.value("startMs")!=at||
               c.value("assetId")!=shot.value("assetId")||c.value("inMs")!=shot.value("inMs")||
               c.value("durationMs")!=shot.value("durationMs"))return false;
            seen.insert(id);at+=shot.value("durationMs").toInteger();
        }
        // Existing native automatic FPS is the only deterministic format
        // recalculation allowed here. All other semantic project fields and
        // assets must be exact; outer host owns revision/history timestamps.
        auto expected=before;expected["clips"]=rows;Edit::updateFrameRate(expected);
        const auto expectedHash=ScopeEvidence::semanticHash(expected);
        if(!U::fingerprint(expectedHash)||expectedHash!=ScopeEvidence::semanticHash(after))return false;
        try{WholePurpose::verifyPicture(spec_,before,after);}catch(...){return false;}
        return true;
    }
public:
    // The supplied exact B2 projection is independently reconstructed from
    // the actual durable owner certificate and current source grants. It is
    // not accepted merely because its public/private fields look plausible.
    static FrozenCandidate freeze(Store&db,const QString&jobId,const P::Projection&b2,
                    const QList<P::QualifiedSource>&sourceProofs,const std::function<bool()>&activeOwner){
        // activeOwner is the independently held current job/project/owner
        // permit, including any authorized planner route. Recognition
        // consent, cached evidence, and writing are distinct authorities.
        FrozenCandidate f;
        if(!activeOwner||!activeOwner()||!T::safeId(jobId)||!b2.current||
           b2.payload.value("sourceAccess")!="explicit_source_evidence"||
           b2.payload.value("status")!="scoped_projection"||b2.payload.value("writeAuthority")!=false||
           !b2.privateClipIds.isEmpty()||!b2.payload.value("clips").isArray()||
           !b2.payload.value("clips").toArray().isEmpty())return f;
        const auto j=db.get("jobs",jobId);
        f.project_=j.value("projectId").toString();f.turn_=j.value("messageId").toString();f.jobId_=jobId;
        if(!T::safeId(f.project_)||!T::safeId(f.turn_))return {};
        const auto doc=db.get("documents",f.project_);
        if(!emptyDraft(doc)||!T::integer(doc.value("revision"),0,9007199254740990LL))return {};
        f.revision_=doc.value("revision").toInteger();f.docHash_=ScopeEvidence::snapshotHash(doc);
        f.proof_=ProviderWholeScope::current(db,j,doc);
        const auto constraints=f.proof_.value("constraints").toObject();
        // Narrow first route: do not silently drop geometry, style,
        // factual slot/order constraints or new components. These need
        // their independently qualified native/semantic contracts.
        const auto owner=db.get("chat/"+f.project_,f.turn_);
        if(f.proof_.isEmpty()||!U::fingerprint(f.docHash_)||f.proof_.value("sourcePolicy")!="current_imported"||
           f.proof_.value("revision")!=f.revision_||constraints.value("version")!=1||
           constraints.value("emptyCreativeV2")!=true||constraints.value("noExport")!=true)return {};
        if(!SourceUnderstandingPlanProof::supportedConstraints(constraints,owner.contains("recognizedWholeVisualAtSend")))return {};
        const auto authorized=f.proof_.value("sources").toObject(),digestRows=f.proof_.value("emptyCreativeSourceDigests").toObject();
        if(authorized.isEmpty()||authorized.size()>P::maxSources||authorized.size()!=digestRows.size())return {};
        QHash<QString,QJsonObject> assets;
        if(!T::exactRowMap(doc.value("assets").toArray(),assets))return {};
        QHash<QString,QList<T::Interval>> ranges;QJsonObject nativeRanges;
        f.markers_={f.project_,f.turn_,f.jobId_,f.docHash_,doc.value("name").toString()};
        for(auto it=authorized.begin();it!=authorized.end();++it){
            const auto id=it.key();
            const auto asset=assets.value(id),source=it.value().toObject();
            const auto content=digestRows.value(id).toString();
            QList<MultimodalEvidence::Range> allowed;
            if(asset.isEmpty()||asset.value("kind")!="video"||!Edit::isImportedAsset(asset)||
               source.value("available")!=true||!U::fingerprint(content)||asset.value("contentId")!=content||
               !U::parseRanges(source.value("ranges").toArray(),allowed))return {};
            QList<T::Interval> native;
            for(auto r:allowed)native.append({r.a,r.b});
            ranges.insert(id,native);nativeRanges[id]=S::jsonRanges(allowed);f.digests_.insert(id,content);
            f.markers_.append(id);f.markers_.append(content);
            for(auto k:{"name","fileName","path"})f.markers_.append(asset.value(k).toString());
        }
        // Existing WholePurpose structural helper uses the historical
        // 'observedRanges' key to bound native source intervals. Here it
        // carries *authorization only*, never continuous observation; the
        // separate per-segment exact references below are mandatory.
        f.spec_=constraints;f.spec_["observedRanges"]=nativeRanges;
        f.scope_=P::FrozenProjection::freeze(doc,f.project_,f.turn_,f.revision_,{},ranges,P::Access::SourceEvidence);
        f.expected_=b2;
        if(!f.exactProjection(f.recompose(db,sourceProofs,activeOwner))||
           b2.privateSourceIds.size()!=authorized.size())return {};
        QSet<QString> ids;
        for(auto it=b2.privateSourceIds.begin();it!=b2.privateSourceIds.end();++it){
            if(!authorized.contains(it.value())||ids.contains(it.value()))return {};
            ids.insert(it.value());
        }
        for(const auto&asset:assets){
            // All actual asset IDs stay private, including short IDs and
            // non-selected rows; only provider aliases are command inputs.
            f.markers_.append(asset.value("id").toString());
            for(auto k:{"name","fileName","path"})f.markers_.append(asset.value(k).toString());
        }
        for(const auto&source:sourceProofs)
            for(const auto&ref:source.grant.currentRawRefs)f.markers_.append(ref);
        QJsonObject privateBindings;
        for(auto it=b2.privateSourceIds.begin();it!=b2.privateSourceIds.end();++it)privateBindings[it.key()]=it.value();
        f.basis_=U::hash({{"doc",f.docHash_},{"job",f.jobId_},{"ownerProof",f.proof_},
                        {"projection",b2.payload},{"bindings",privateBindings}});
        f.valid_=U::fingerprint(f.basis_)&&f.ownerCurrent(db,activeOwner);return f;
    }
    // Frozen structural readiness only. Validate rechecks live owner/document/media.
    bool frozen() const{return valid_;}
    QJsonObject providerProjection() const{return valid_?expected_.payload:QJsonObject{};}
    ValidatedCandidate validate(Store&db,const QJsonObject&response,const QList<P::QualifiedSource>&sourceProofs,
                                const std::function<bool()>&activeOwner) const {
        ValidatedCandidate result;
        if(!valid_||QJsonDocument(response).toJson(QJsonDocument::Compact).size()>maxCandidateBytes||
           !keys(response,{"version","disposition","segments"},{"reply"})||response.value("version")!=version||
           !response.value("segments").isArray()||!textOnly(response.value("reply"),600,markers_)||
           !exactProjection(recompose(db,sourceProofs,activeOwner)))return result;
        const auto disposition=response.value("disposition").toString();
        const auto segments=response.value("segments").toArray();
        if(disposition=="clarify"){
            if(!segments.isEmpty()||!ownerCurrent(db,activeOwner))return result;
            result.disposition_=Disposition::Clarify;return result;
        }
        if(disposition!="assemble"||segments.isEmpty()||segments.size()>maxSegments)return result;
        QHash<QString,QJsonObject> sources;bool incomplete=false;
        for(const auto&v:expected_.payload.value("sources").toArray()){
            const auto row=v.toObject();const auto alias=row.value("source").toString();
            if(!expected_.privateSourceIds.contains(alias)||sources.contains(alias))return result;
            sources.insert(alias,row);
            incomplete|=row.value("evidenceStatus")!="observations_only";
        }
        QJsonArray native;QHash<QString,QList<MultimodalEvidence::Range>> used;
        qint64 total=0;bool lacksEvidence=false;
        for(const auto&v:segments){
            const auto piece=v.toObject();
            if(!v.isObject()||!keys(piece,{"sourceAlias","inMs","durationMs","evidenceUses"},{"reason"})||
               !textOnly(piece.value("reason"),400,markers_)||!piece.value("evidenceUses").isArray())return result;
            const auto alias=piece.value("sourceAlias").toString(),asset=expected_.privateSourceIds.value(alias);
            qint64 in,n;
            if(asset.isEmpty()||!sources.contains(alias)||!MultimodalEvidence::number(piece.value("inMs"),in)||
               !MultimodalEvidence::number(piece.value("durationMs"),n,maxSegmentMs)||n<minSegmentMs||
               in>MultimodalEvidence::maxTime-n||total>maxTotalMs-n||
               !WholePurpose::covers(spec_.value("observedRanges").toObject().value(asset).toArray(),in,in+n))return result;
            const MultimodalEvidence::Range chosen{in,in+n};const auto content=digests_.value(asset);
            for(const auto&r:used.value(content))if(MultimodalEvidence::intersects(r,chosen))return result;
            used[content].append(chosen);total+=n;
            const auto useRows=piece.value("evidenceUses").toArray();
            const auto obs=sources.value(alias).value("observations").toObject();
            if(useRows.size()>maxEvidenceUses)return result;
            if(useRows.isEmpty()){lacksEvidence=true;}
            else {
                QSet<QString> seen;
                for(const auto&u:useRows){
                    const auto use=u.toObject();
                    const auto tag=use.value("kind").toString()+":"+QString::number(use.value("ordinal").toInteger(-1));
                    if(!u.isObject()||seen.contains(tag)||!actualUse(obs,use,chosen))return result;
                    seen.insert(tag);
                }
            }
            native.append(QJsonObject{{"assetId",asset},{"inMs",in},{"durationMs",n}});
        }
        // A whole-current-bin creative plan must not quietly skip
        // recognition of an unavailable permitted source. It need not use
        // every source in the final draft; coverage remains sampled.
        if(incomplete||lacksEvidence){
            if(ownerCurrent(db,activeOwner))result.disposition_=Disposition::Clarify;
            return result;
        }
        const QJsonObject command{{"type","assembleVideo"},{"segments",native}};
        if(!WholePurpose::selectedStyleCommand(spec_,command))return result;
        const auto before=db.get("documents",project_);
        auto shadow=before;
        // Use existing native editor as preflight only: no Store mutation,
        // no generated preview/clip publication or model-declared success.
        try{Edit::apply(shadow,"assembleVideo",command);}catch(...){return result;}
        if(!nativeStructure(before,shadow,command)||!ownerCurrent(db,activeOwner))return result;
        for(const auto&source:sourceProofs)if(!source.grant.current||!source.grant.current())return result;
        if(!ownerCurrent(db,activeOwner))return result;
        result.disposition_=Disposition::Candidate;result.command_=command;result.privateBasis_=basis_;
        return result;
    }
    // Structural post-check on actual resulting native document. This
    // intentionally does not declare a committed edit or rendered success;
    // host must validate actual native diff/history/receipt and output.
    bool verifyNativeResult(const ValidatedCandidate&candidate,const QJsonObject&before,const QJsonObject&after) const{
        return candidate.disposition_==Disposition::Candidate&&candidate.privateBasis_==basis_&&
            nativeStructure(before,after,candidate.command_);
    }
};
} // namespace SourceUnderstandingPlan
