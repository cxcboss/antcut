#pragma once
#include "sourceunderstandingplan.h"
#include "../rolecompositionskeleton.h"

// W37 pure, default-off contract. This kernel does not grant authority,
// accept a user utterance, issue a provider request, mutate Store, or prove
// media authenticity. The host must independently qualify all of those.
// All IDs, evidence snapshots and constraints are from host-frozen inputs.
namespace RecognizedCreativeContract {
namespace E=MultimodalEvidence;
namespace K=SourceUnderstandingPlan;
namespace P=UnderstandingProviderProjection;
namespace U=SourceUnderstanding;
inline constexpr int version=1;
inline constexpr qsizetype maxSlots=8,maxBrief=1024;
inline bool enabled(){return false;} // no dispatcher/helper or Store integration yet
inline bool token(const QJsonValue&v){return E::opaque(v)&&v.toString().size()<=96;}
inline bool nonce(const QJsonValue&v){return v.isString()&&RoleCompositionSkeleton::validNonce(v.toString());}
inline bool digest(const QJsonValue&v){return v.isString()&&U::fingerprint(v.toString());}
inline bool privateNode(const QJsonValue&v,const QStringList&markers,int depth,qsizetype&nodes){
    if(depth>20||++nodes>150000)return true;
    if(v.isString())return RoleCompositionSkeleton::privateSemanticText(v,markers);
    if(v.isArray())for(auto x:v.toArray()){if(privateNode(x,markers,depth+1,nodes))return true;}
    if(v.isObject()){
        const auto o=v.toObject();
        for(auto it=o.begin();it!=o.end();++it)
            if(RoleCompositionSkeleton::privateSemanticText(it.key(),markers)||privateNode(it.value(),markers,depth+1,nodes))return true;
    }
    return false;
}
inline bool privateText(const QJsonValue&v,const QStringList&markers){
    // Scan keys as well as values, with a bounded traversal.
    qsizetype nodes=0;return privateNode(v,markers,0,nodes);
}
inline bool safeText(const QJsonValue&v,const QStringList&markers){
    return E::txt(v,int(maxBrief))&&!privateText(v,markers);
}
inline bool bounds(const QJsonValue&v,qint64&lo,qint64&hi){
    auto b=v.toObject();
    return K::keys(b,{"min","max"})&&E::number(b.value("min"),lo,K::maxSegmentMs)&&
        E::number(b.value("max"),hi,K::maxSegmentMs)&&lo>=K::minSegmentMs&&hi>=lo;
}
// Closed, typed native constraints and their independently reconstructed
// current imported collection binding. Unknown/excluded label annotations
// are refused here until the owner-side local resolver proves the scope.
inline QJsonObject closedHardSpec(const QJsonObject&spec,const QJsonObject&before,const QJsonObject&ranges){
    if(!K::keys(spec,{"version","emptyCreativeV2","noExport","observedRanges"},
        {"noAdditions","totalDuration","shotCount","shotDuration","sourceDuration","coverage","perSourceCount",
         "requiredSources","importedSourceCount","headTrim","orderPolicy","sourceOrdinals","sourceOrder","relativeSources"})||
       spec.value("version")!=1||spec.value("emptyCreativeV2")!=true||spec.value("noExport")!=true||
       !spec.value("observedRanges").isObject()||spec.value("observedRanges")!=ranges)return {};
    const auto collection=WholePurpose::orderedSources(before,ranges,false);
    if(collection.size()!=ranges.size())return {};
    auto out=spec;
    for(auto k:{"totalDuration","shotDuration","sourceDuration"}){
        if(!spec.contains(k))continue;
        const auto b=spec.value(k).toObject();qint64 lo,hi;
        const auto cap=QString(k)=="totalDuration"?K::maxTotalMs:K::maxSegmentMs;
        if(!K::keys(b,{"minMs","maxMs"},{"approximate"})||
           !E::number(b.value("minMs"),lo,cap)||!E::number(b.value("maxMs"),hi,cap)||
           lo<K::minSegmentMs||hi<lo||(b.contains("approximate")&&!b.value("approximate").isBool()))return {};
    }
    for(auto k:{"shotCount","perSourceCount"}){
        if(!spec.contains(k))continue;
        const auto b=spec.value(k).toObject();qint64 lo,hi;
        if(!K::keys(b,{"min","max"})||!E::number(b.value("min"),lo,K::maxSegments)||
           !E::number(b.value("max"),hi,K::maxSegments)||lo<1||hi<lo)return {};
    }
    if(spec.contains("noAdditions")){
        const QSet<QString> flags{"forbidNewMusic","forbidNewVoice","forbidNewCaption","forbidNewTransition","forbidNewEffect","forbidNewSticker"};
        if(!spec.value("noAdditions").isArray())return {};
        QSet<QString> seen;
        for(auto v:spec.value("noAdditions").toArray()){
            const auto name=v.toString();if(!v.isString()||!flags.contains(name)||seen.contains(name))return {};
            seen.insert(name);
        }
    }
    if(spec.contains("importedSourceCount")){
        qint64 n;if(!E::number(spec.value("importedSourceCount"),n,K::maxSegments)||n!=collection.size())return {};
    }
    if(spec.contains("headTrim")){
        qint64 n;if(!E::number(spec.value("headTrim"),n,K::maxSegmentMs)||n<K::minSegmentMs)return {};
    }
    if(spec.contains("coverage")){
        if(spec.value("coverage")!="each"&&spec.value("coverage")!="oneEach")return {};
        if(spec.value("requiredSources")!=collection)return {};
    }else if(spec.contains("requiredSources")||spec.contains("perSourceCount"))return {};
    if(spec.contains("perSourceCount")&&spec.value("coverage")=="oneEach"){
        const auto b=spec.value("perSourceCount").toObject();
        if(b.value("min")!=1)return {};
    }
    if(spec.contains("orderPolicy")){
        if(spec.value("orderPolicy")!="collection"&&spec.value("orderPolicy")!="imported")return {};
        if(spec.value("sourceOrder")!=collection)return {};
    }else if(spec.contains("sourceOrder"))return {};
    if(spec.contains("sourceOrdinals")){
        if(!spec.value("sourceOrdinals").isArray())return {};
        QSet<qint64> seen;QJsonArray derived;
        for(auto v:spec.value("sourceOrdinals").toArray()){
            qint64 n;if(!E::number(v,n,collection.size())||n<1||seen.contains(n))return {};
            if(spec.contains("orderPolicy")&&!seen.isEmpty()&&n<=spec.value("sourceOrdinals").toArray().at(derived.size()-1).toInteger())return {};
            seen.insert(n);derived.append(collection.at(qsizetype(n-1)));
        }
        if(derived.size()<2||spec.value("relativeSources")!=derived)return {};
    }else if(spec.contains("relativeSources"))return {};
    return out;
}
inline bool sourceProofShape(const QJsonObject&p){
    // The host derives these exact private commitments from the actual
    // verified recognition receipt, producer profile and held byte lease.
    // They cannot be independently authenticated by this disabled kernel.
    if(!K::keys(p,{"receiptHash","profileHash","heldHash","videoStream","audioStream",
                   "videoTimeBaseNumerator","videoTimeBaseDenominator","audioTimeBaseNumerator","audioTimeBaseDenominator"})||
       !digest(p.value("receiptHash"))||!digest(p.value("profileHash"))||!digest(p.value("heldHash")))return false;
    qint64 stream,n,d;
    if(!E::number(p.value("videoStream"),stream,1024)||!E::number(p.value("videoTimeBaseNumerator"),n,1000000000)||n<1||
       !E::number(p.value("videoTimeBaseDenominator"),d,1000000000)||d<1)return false;
    if(p.value("audioStream").isNull())return p.value("audioTimeBaseNumerator").isNull()&&p.value("audioTimeBaseDenominator").isNull();
    return E::number(p.value("audioStream"),stream,1024)&&stream!=p.value("videoStream").toInteger()&&
        E::number(p.value("audioTimeBaseNumerator"),n,1000000000)&&n>0&&
        E::number(p.value("audioTimeBaseDenominator"),d,1000000000)&&d>0;
}
inline bool frameShape(const QJsonObject&f,qsizetype ordinal,const QList<E::Range>&ranges,const QJsonObject&proof){
    qint64 at;
    if(!K::keys(f,{"id","sampleMs","scene","events","visibleText","origin","coverage","timestamp"})||
       f.value("id")!=qint64(ordinal)||!E::number(f.value("sampleMs"),at)||!E::contains(ranges,{at,at+1})||
       f.value("origin")!="provider_frame_observation"||f.value("coverage")!="sample_point_only"||
       !f.value("scene").isString()||f.value("scene").toString().size()>400||
       !f.value("events").isArray()||f.value("events").toArray().size()>12||
       !f.value("visibleText").isArray()||f.value("visibleText").toArray().size()>E::maxTextRows||
       !SourceUnderstandingSlice::frameTimeCurrent(f))return false;
    const auto ts=f.value("timestamp").toObject();
    if(ts.value("status")=="exact"&&(ts.value("timeBaseNumerator")!=proof.value("videoTimeBaseNumerator")||
                                  ts.value("timeBaseDenominator")!=proof.value("videoTimeBaseDenominator")))return false;
    for(auto v:f.value("events").toArray())if(!E::txt(v,160))return false;
    const QSet<QString> roles{"caption","title","sign","other","unknown"};
    const auto visibleText=f.value("visibleText").toArray();
    for(qsizetype i=0;i<visibleText.size();++i){
        const auto t=visibleText.at(i).toObject();
        // E::build inserts an ordinal for each visible text row. Link
        // references are positional and must agree with that ordinal.
        if(!K::keys(t,{"id","text","role","uncertain","box"})||t.value("id")!=qint64(i)||!E::txt(t.value("text"),256)||
           !roles.contains(t.value("role").toString())||!t.value("uncertain").isBool()||!E::boxValid(t.value("box")))return false;
    }
    return true;
}
inline bool speechShape(const QJsonObject&s,qsizetype ordinal,const QList<E::Range>&ranges,const QJsonObject&proof){
    E::Range span;
    return K::keys(s,{"id","startMs","endMs","text","origin","uncertain","status"})&&s.value("id")==qint64(ordinal)&&
        !proof.value("audioStream").isNull()&&E::span(s,span)&&E::contains(ranges,span)&&E::txt(s.value("text"),2000)&&
        s.value("origin")=="local_asr"&&s.value("uncertain").isBool()&&s.value("status")=="estimate_not_verified";
}
inline bool linkShape(const QJsonObject&l,const QJsonArray&frames,const QJsonArray&speech){
    qint64 sid;
    if(!K::keys(l,{"id","speech","matchingSamples","reviewSamples","relation","coverage","action"})||
       !E::number(l.value("speech"),sid)||sid>=speech.size()||l.value("coverage")!="sample_points_only"||
       l.value("action")!="review_no_automatic_edit"||
       (l.value("relation")!="duplicate_candidate"&&l.value("relation")!="review_only")||
       !l.value("matchingSamples").isArray()||!l.value("reviewSamples").isArray())return false;
    const auto cue=speech.at(qsizetype(sid)).toObject();E::Range span;
    if(!E::span(cue,span))return false;
    QSet<QString> seen;QSet<qint64> matchingFrames;bool conflicts=false;
    for(auto key:{"matchingSamples","reviewSamples"})for(auto v:l.value(key).toArray()){
        const auto r=v.toObject();qint64 f,t;
        const bool matching=QString(key)=="matchingSamples";
        if(!K::keys(r,{"frame","text",matching?"decodedImageIdentityAvailable":"relation"})||
           !E::number(r.value("frame"),f)||f>=frames.size()||!E::number(r.value("text"),t))return false;
        const auto row=frames.at(qsizetype(f)).toObject();
        if(t>=row.value("visibleText").toArray().size()||row.value("sampleMs").toInteger()<span.a||
           row.value("sampleMs").toInteger()>=span.b)return false;
        const auto ident=QString::number(f)+":"+QString::number(t);if(seen.contains(ident))return false;seen.insert(ident);
        const auto visible=row.value("visibleText").toArray().at(qsizetype(t)).toObject();
        const bool caption=visible.value("role")=="caption";
        const bool same=E::exactKey(visible.value("text").toString())==E::exactKey(cue.value("text").toString());
        // Match the exact current producer E::build: scene absence
        // makes its cross-modal matching claim uncertain even if the
        // caption row's own uncertainty flag is false. Preserve this
        // genuine review-only relation. Do not remove the caption or
        // manufacture a confident duplicate.
        const bool unclear=visible.value("uncertain")!=false||row.value("scene").toString().trimmed().isEmpty();
        if(matching){
            if(!r.value("decodedImageIdentityAvailable").isBool()||!caption||!same||unclear||cue.value("uncertain")!=false)return false;
            if(r.value("decodedImageIdentityAvailable")==true)matchingFrames.insert(f);
        }else{
            const auto expected=!caption?"other_text":same?"uncertain_match":"caption_text_differs";
            if(r.value("relation")!=expected||(caption&&same&&!unclear&&cue.value("uncertain")==false))return false;
            conflicts|=caption&&(!same||unclear);
        }
    }
    if(l.value("relation")=="duplicate_candidate"){
        bool nearby=false;
        for(auto x:matchingFrames)for(auto y:matchingFrames)if(x!=y){
            const auto a=frames.at(qsizetype(x)).toObject().value("sampleMs").toInteger();
            const auto b=frames.at(qsizetype(y)).toObject().value("sampleMs").toInteger();
            nearby|=qAbs(a-b)>0&&qAbs(a-b)<=1500;
        }
        // Exact distinct decoded identity remains private producer proof,
        // never inferred from two rows or this shape alone.
        if(conflicts||!nearby||cue.value("uncertain")!=false)return false;
    }
    return !seen.isEmpty()&&seen.size()<=E::maxLinks;
}
inline QJsonObject projectObservations(const QJsonObject&obs,const QJsonArray&requested,const QList<E::Range>&ranges,
                                       const QJsonObject&proof){
    if(!K::keys(obs,{"version","status","requestedRanges","scopeRestricted","frames","speech","metrics","speakers","links",
        "unsampledTime","recommendationsOnly","visualCoverage","speechCoverage","metricCoverage","speakerCoverage"})||
       obs.value("version")!=SourceUnderstandingSlice::version||obs.value("status")!="observations_only"||
       obs.value("requestedRanges")!=requested||obs.value("scopeRestricted")!=false||
       obs.value("unsampledTime")!="unknown"||obs.value("recommendationsOnly")!=true)return {};
    for(auto k:{"frames","speech","metrics","speakers","links"})if(!obs.value(k).isArray())return {};
    const auto frames=obs.value("frames").toArray(),speech=obs.value("speech").toArray(),links=obs.value("links").toArray();
    if(frames.size()>U::maxRows||speech.size()>U::maxRows||links.size()>E::maxLinks||
       obs.value("visualCoverage")!=(frames.isEmpty()?"no_samples_or_unavailable":"sample_points_only")||
       obs.value("speechCoverage")!=(speech.isEmpty()?"no_cues_or_unavailable":"observed_cue_intervals_only"))return {};
    for(qsizetype i=0;i<frames.size();++i)if(!frameShape(frames.at(i).toObject(),i,ranges,proof))return {};
    for(qsizetype i=0;i<speech.size();++i)if(!speechShape(speech.at(i).toObject(),i,ranges,proof))return {};
    for(qsizetype i=0;i<links.size();++i)if(links.at(i).toObject().value("id")!=qint64(i)||!linkShape(links.at(i).toObject(),frames,speech))return {};
    // Metrics and estimated speakers are deliberately omitted for this
    // visual+speech contract. Do not silently label them observed here.
    return {{"version",obs.value("version")},{"status","observations_only"},{"requestedRanges",requested},
       {"scopeRestricted",false},{"frames",frames},{"speech",speech},{"links",links},
       {"visualCoverage",obs.value("visualCoverage")},{"speechCoverage",obs.value("speechCoverage")},
       {"unsampledTime","unknown"},{"recommendationsOnly",true},{"metricsAndSpeakers","not_projected"}};
}
// Private host compiler emits this semantic brief AFTER independently
// accounting for all owner clauses. A phrase has no authority to enlarge
// native scope. For this tranche each slot is exactly one primary clip.
// Missing slots are ordinary creative freedom, not a requirement to ask.
inline bool briefValid(const QJsonObject&brief,const QStringList&markers){
    if(!K::keys(brief,{"version","goal","slots","before"})||brief.value("version")!=version||
       !safeText(brief.value("goal"),markers)||!brief.value("slots").isArray()||
       !brief.value("before").isArray())return false;
    const auto slotList=brief.value("slots").toArray(),edges=brief.value("before").toArray();
    if(slotList.size()>maxSlots||edges.size()>maxSlots*(maxSlots-1))return false;
    QMap<QString,QSet<QString>> graph;
    for(auto v:slotList){
        const auto s=v.toObject();const auto id=s.value("slot").toString();qint64 lo,hi;
        if(!K::keys(s,{"slot","predicate","duration"})||!token(s.value("slot"))||graph.contains(id)||
           privateText(s.value("slot"),markers)||!safeText(s.value("predicate"),markers)||!bounds(s.value("duration"),lo,hi))return false;
        graph[id]={};
    }
    for(auto v:edges){
        const auto e=v.toObject();const auto a=e.value("before").toString(),b=e.value("after").toString();
        if(!K::keys(e,{"before","after"})||a==b||!graph.contains(a)||!graph.contains(b)||graph[a].contains(b))return false;
        graph[a].insert(b);
    }
    // Kahn over host-authored partial order. Disconnected slots are valid.
    while(!graph.isEmpty()){
        QSet<QString> incoming;for(auto g:graph)incoming.unite(g);
        auto removable=graph.keys();bool advanced=false;
        for(auto id:removable)if(!incoming.contains(id)){graph.remove(id);advanced=true;}
        if(!advanced)return false;
    }
    return true;
}
struct Selection {
    // PRIVATE. A selection is only a structural candidate, never write authority.
    QJsonObject command,binding;
    explicit operator bool()const{return !command.isEmpty()&&!binding.isEmpty();}
};
struct Review {
    QJsonObject payload; // wire-only; no source/clip native IDs, receipt/hash, planner choices
    QJsonObject privateBinding;
    explicit operator bool()const{return !payload.isEmpty()&&!privateBinding.isEmpty();}
};
class Frozen {
    bool valid_=false;
    QString nonce_,beforeHash_,basis_;
    QJsonObject brief_,nativeSpec_,publicSpec_,projection_,before_,sourceProofs_;
    QHash<QString,QString> sourceIds_,digests_;
    QStringList markers_;
public:
    // Caller must independently reconstruct current projection from actual
    // owner/project/queue/receipt/digest/held bytes; accepting a shape or
    // comparing candidate hashes is not enough to establish that provenance.
    static Frozen freeze(const QJsonObject&before,const QJsonObject&nativeSpec,
                         const QJsonObject&brief,const P::Projection&projection,
                         const QHash<QString,QString>&digests,const QJsonObject&sourceProofs,const QString&dispatch,
                         const QStringList&markers){
        Frozen f;
        if(!K::emptyDraft(before)||!TimelineUnderstandingProjection::integer(before.value("revision"),0,9007199254740990LL)||!nonce(dispatch)||!briefValid(brief,markers)||
           !projection.current||privateText(projection.payload,{})||QJsonDocument(projection.payload).toJson(QJsonDocument::Compact).size()>P::maxPayloadBytes||
           !K::keys(projection.payload,{"version","status","revision","scopeSemantics","geometrySemantics","sourceAccess","sourceEvidenceSemantics",
               "writeAuthority","sources","clips"})||
           projection.payload.value("version")!=P::version||projection.payload.value("revision")!=before.value("revision")||
           projection.payload.value("scopeSemantics")!="authorized_members_only"||
           projection.payload.value("geometrySemantics")!="half_open_nominal_document_metadata_not_rendered"||
           projection.payload.value("sourceEvidenceSemantics")!="samples_and_complete_cues_only_unobserved_time_unknown"||
           projection.payload.value("sourceAccess")!="explicit_source_evidence"||
           projection.payload.value("writeAuthority")!=false||projection.payload.value("status")!="scoped_projection"||
           !projection.payload.value("clips").isArray()||!projection.payload.value("clips").toArray().isEmpty()||
           !projection.privateClipIds.isEmpty()||nativeSpec.value("version")!=1||nativeSpec.value("emptyCreativeV2")!=true||nativeSpec.value("noExport")!=true)return f;
        if(!projection.payload.value("sources").isArray())return f;
        const auto sourceRows=projection.payload.value("sources").toArray();
        const auto ranges=nativeSpec.value("observedRanges").toObject();
        const auto hard=closedHardSpec(nativeSpec,before,ranges);
        if(hard.isEmpty()||sourceRows.isEmpty()||sourceRows.size()>K::maxSegments||sourceRows.size()!=ranges.size()||
           sourceRows.size()!=digests.size()||sourceRows.size()!=projection.privateSourceIds.size()||
           sourceRows.size()!=sourceProofs.size())return f;
        // The first tranche has no exclusion/selection-annotation lane.
        // A missing imported video cannot quietly become an authorized
        // smaller universe. Host scope/held lease still must be validated.
        for(auto v:before.value("assets").toArray()){
            const auto a=v.toObject();
            if(Edit::isImportedAsset(a)&&a.value("kind")=="video"&&!ranges.contains(a.value("id").toString()))return f;
        }
        QSet<QString> seen,aliases;
        QJsonArray projected;
        for(auto v:sourceRows){
            const auto row=v.toObject();const auto alias=row.value("source").toString(),id=projection.privateSourceIds.value(alias);
            const auto asset=SourceUnderstandingCatalog::assetRow(before,id),proof=sourceProofs.value(id).toObject();
            QList<E::Range> allowedRanges;
            if(!K::keys(row,{"source","sourceRanges","declaredMedia","evidenceStatus","observations"})||
               !sourceProofShape(proof)||!token(row.value("source"))||aliases.contains(alias)||id.isEmpty()||seen.contains(id)||
               !digest(digests.value(id))||asset.value("contentId")!=digests.value(id)||
               asset.value("kind")!="video"||!Edit::isImportedAsset(asset)||
               row.value("declaredMedia")!=P::mediaGeometry(asset)||
               row.value("evidenceStatus")!="observations_only"||!row.value("observations").isObject()||
               row.value("sourceRanges")!=ranges.value(id)||
               !U::parseRanges(row.value("sourceRanges").toArray(),allowedRanges))return f;
            qint64 length;if(!E::number(asset.value("durationMs"),length)||length<=0)return f;
            for(auto r:allowedRanges)if(r.b>length)return f;
            const auto obs=projectObservations(row.value("observations").toObject(),row.value("sourceRanges").toArray(),allowedRanges,proof);
            if(obs.isEmpty())return f;
            bool usable=false;
            for(auto span:allowedRanges)for(const auto kind:{"frame","speech"}){
                const auto samples=obs.value(QString(kind)=="frame"?"frames":"speech").toArray();
                for(qsizetype i=0;i<samples.size();++i)
                    usable|=K::actualUse(obs,{{"kind",kind},{"ordinal",qint64(i)}},span);
            }
            if(!usable)return f;
            aliases.insert(alias);seen.insert(id);
            projected.append(QJsonObject{{"source",alias},{"sourceRanges",row.value("sourceRanges")},
                {"declaredMedia",P::mediaGeometry(asset)},{"evidenceStatus","observations_only"},{"observations",obs}});
        }
        // No native/provenance IDs may be emitted as goal/slot strings.
        QStringList fullMarkers=markers;
        for(auto a:before.value("assets").toArray()){
            const auto row=a.toObject();
            for(auto key:{"id","name","path","fileName","contentId"})fullMarkers.append(row.value(key).toString());
        }
        for(auto k:{"id","name"})fullMarkers.append(before.value(k).toString());
        if(!briefValid(brief,fullMarkers)||privateText(projection.payload,fullMarkers))return f;
        f.beforeHash_=ScopeEvidence::snapshotHash(before);f.before_=before;f.nonce_=dispatch;f.brief_=brief;
        f.nativeSpec_=hard;f.sourceProofs_=sourceProofs;
        // Hard restrictions matter to the planner, but private source
        // ordinals, names and native identifiers stay native. The actual
        // selected source universe is already projected by opaque alias.
        QHash<QString,QString> reverse;
        for(auto it=projection.privateSourceIds.begin();it!=projection.privateSourceIds.end();++it)
            reverse[it.value()]=it.key();
        for(auto key:{"totalDuration","shotCount","shotDuration","sourceDuration","coverage","perSourceCount",
                      "importedSourceCount","headTrim","orderPolicy","noAdditions","noExport"})
            if(nativeSpec.contains(key))f.publicSpec_[key]=nativeSpec.value(key);
        for(auto key:{"requiredSources","sourceOrder","relativeSources"}){
            if(!nativeSpec.contains(key))continue;
            if(!nativeSpec.value(key).isArray())return {};
            QJsonArray opaque;
            for(auto v:nativeSpec.value(key).toArray()){
                if(!v.isString()||!reverse.contains(v.toString()))return {};
                opaque.append(reverse.value(v.toString()));
            }
            f.publicSpec_[key]=opaque;
        }
        if(privateText(f.publicSpec_,fullMarkers))return {};
        f.projection_={{"version",P::version},{"status","scoped_projection"},{"revision",before.value("revision")},
            {"scopeSemantics","authorized_members_only"},{"geometrySemantics","half_open_nominal_document_metadata_not_rendered"},
            {"sourceAccess","explicit_source_evidence"},{"sourceEvidenceSemantics","samples_and_complete_cues_only_unobserved_time_unknown"},
            {"writeAuthority",false},{"sources",projected},{"clips",QJsonArray{}}};
        f.sourceIds_=projection.privateSourceIds;
        f.digests_=digests;f.markers_=fullMarkers;
        QJsonObject bindings;for(auto it=f.sourceIds_.begin();it!=f.sourceIds_.end();++it)bindings[it.key()]=it.value();
        f.basis_=U::hash({{"before",f.beforeHash_},{"constraints",nativeSpec},{"brief",brief},
                       {"projection",f.projection_},{"aliases",bindings},{"dispatch",dispatch},{"privateSourceProofs",sourceProofs}});
        f.valid_=digest(f.basis_)&&digest(f.beforeHash_);
        const auto payload=f.providerPayload();
        if(privateText(payload,fullMarkers)||QJsonDocument(payload).toJson(QJsonDocument::Compact).size()>P::maxPayloadBytes)return {};
        return f;
    }
    bool frozen()const{return valid_;}
    bool matchesAuthority(const QJsonObject&nativeSpec,const QJsonObject&brief)const{
        return valid_&&nativeSpec_==nativeSpec&&brief_==brief;
    }
    QJsonObject providerPayload()const{
        return valid_?QJsonObject{{"version",version},{"dispatch",nonce_},{"brief",brief_},{"hardConstraints",publicSpec_},{"projection",projection_}}:QJsonObject{};
    }
    Selection select(const QJsonObject&response)const{
        if(!valid_||QJsonDocument(response).toJson(QJsonDocument::Compact).size()>K::maxCandidateBytes||
           !K::keys(response,{"version","dispatch","segments"})||response.value("version")!=version||
           response.value("dispatch")!=nonce_||!response.value("segments").isArray())return {};
        const auto segments=response.value("segments").toArray(),slotRows=brief_.value("slots").toArray();
        if(segments.isEmpty()||segments.size()>K::maxSegments||(!slotRows.isEmpty()&&segments.size()!=slotRows.size()))return {};
        QHash<QString,QJsonObject> sources,slotMap;
        QHash<QString,int> positions;
        for(auto v:projection_.value("sources").toArray())sources[v.toObject().value("source").toString()]=v.toObject();
        for(auto v:slotRows)slotMap[v.toObject().value("slot").toString()]=v.toObject();
        QHash<QString,QList<E::Range>> used;
        QJsonArray native,selected;
        qint64 total=0;
        for(auto v:segments){
            const auto piece=v.toObject(),row=sources.value(piece.value("sourceAlias").toString());
            const auto alias=piece.value("sourceAlias").toString(),id=sourceIds_.value(alias),slot=piece.value("slot").toString();
            qint64 in,n;
            if(!K::keys(piece,{"sourceAlias","inMs","durationMs","evidenceUses"},slotMap.isEmpty()?QSet<QString>{}:QSet<QString>{"slot"})||
               id.isEmpty()||row.isEmpty()||!E::number(piece.value("inMs"),in)||!E::number(piece.value("durationMs"),n,K::maxSegmentMs)||
               n<K::minSegmentMs||in>E::maxTime-n||total>K::maxTotalMs-n||
               !WholePurpose::covers(nativeSpec_.value("observedRanges").toObject().value(id).toArray(),in,in+n)||
               !piece.value("evidenceUses").isArray())return {};
            if(!slotMap.isEmpty()){
                qint64 lo,hi;
                if(!token(piece.value("slot"))||!slotMap.contains(slot)||positions.contains(slot)||
                   !bounds(slotMap.value(slot).value("duration"),lo,hi)||n<lo||n>hi)return {};
                positions[slot]=int(native.size());
            }
            const E::Range span{in,in+n};const auto content=digests_.value(id);
            for(auto prior:used.value(content))if(E::intersects(prior,span))return {};
            used[content].append(span);
            const auto refs=piece.value("evidenceUses").toArray();QSet<QString> seen;
            if(refs.isEmpty()||refs.size()>K::maxEvidenceUses)return {};
            for(auto z:refs){
                const auto use=z.toObject();
                const auto key=use.value("kind").toString()+":"+QString::number(use.value("ordinal").toInteger(-1));
                if(seen.contains(key)||!K::actualUse(row.value("observations").toObject(),use,span))return {};
                seen.insert(key);
            }
            const QJsonObject shot{{"assetId",id},{"inMs",in},{"durationMs",n}};
            native.append(shot);
            QJsonObject entry=shot;entry["startMs"]=total;entry["sourceAlias"]=alias;
            entry["evidenceUses"]=refs;entry["privateSourceProof"]=sourceProofs_.value(id);entry["observationHash"]=U::hash(row.value("observations").toObject());
            if(!slotMap.isEmpty())entry["slot"]=slot;
            selected.append(entry);total+=n;
        }
        for(auto v:brief_.value("before").toArray()){
            const auto e=v.toObject();
            if(positions.value(e.value("before").toString(),-1)>=positions.value(e.value("after").toString(),-1))return {};
        }
        const QJsonObject command{{"type","assembleVideo"},{"segments",native}};
        if(!WholePurpose::selectedStyleCommand(nativeSpec_,command))return {};
        auto shadow=before_;
        try{
            Edit::apply(shadow,"assembleVideo",command);
            if(!WholePurpose::emptyCreativeResult(nativeSpec_,before_,shadow,command))return {};
            WholePurpose::verifyPicture(nativeSpec_,before_,shadow);
        }catch(...){return {};}
        return {command,{{"version",version},{"basis",basis_},{"candidateHash",U::hash(response)},
            {"commandHash",U::hash(command)},{"selected",selected}}};
    }
    // After actual native atomic transaction. Re-derive the selection
    // from original response; never accept model-provided actual clip IDs.
    // Host must independently prove the native diff, receipt and current
    // live held sources before saving this PRIVATE mapping.
    QJsonObject actualBinding(const QJsonObject&response,const QJsonObject&after,const QString&nativeReceiptHash)const{
        const auto selection=select(response);
        if(!selection||!digest(nativeReceiptHash)||after.value("id")!=before_.value("id")||
           after.value("revision").toInteger(-1)!=before_.value("revision").toInteger(-1)+1||
           !WholePurpose::emptyCreativeResult(nativeSpec_,before_,after,selection.command))return {};
        try{WholePurpose::verifyPicture(nativeSpec_,before_,after);}catch(...){return {};}
        const auto rows=WholePurpose::actualPrimaryRows(after);
        const auto pieces=selection.binding.value("selected").toArray();
        if(rows.size()!=pieces.size()||rows.size()!=after.value("clips").toArray().size())return {};
        QSet<QString> ids;QJsonArray mapped;
        for(qsizetype i=0;i<rows.size();++i){
            const auto actual=rows.at(i);auto piece=pieces.at(i).toObject();
            const auto cid=actual.value("id").toString();const QUuid uuid(cid);
            if(!K::keys(actual,{"id","assetId","track","startMs","inMs","durationMs","volume"})||actual.value("volume")!=1||
               uuid.isNull()||uuid.toString(QUuid::WithoutBraces)!=cid||ids.contains(cid)||
               actual.value("assetId")!=piece.value("assetId")||actual.value("startMs")!=piece.value("startMs")||
               actual.value("inMs")!=piece.value("inMs")||actual.value("durationMs")!=piece.value("durationMs"))return {};
            ids.insert(cid);piece["clipId"]=cid;mapped.append(piece);
        }
        auto expected=before_;expected["clips"]=after.value("clips");Edit::updateFrameRate(expected);
        if(ScopeEvidence::semanticHash(after)!=ScopeEvidence::semanticHash(expected))return {};
        return {{"version",version},{"basis",basis_},{"beforeHash",beforeHash_},{"afterHash",ScopeEvidence::snapshotHash(after)},
            {"nativeReceiptHash",nativeReceiptHash},{"selectionHash",U::hash(selection.binding)},{"selected",mapped}};
    }
    // A separate review projection derives every available *actual*
    // selected-interval observation from the frozen recognition data. It
    // does not expose the planner's cited subset or rationale. New host
    // nonce; independent reviewer route/consent/current-source check is
    // still required. No render-frame upload and no legacy source study.
    Review review(const QJsonObject&response,const QJsonObject&after,const QString&nativeReceiptHash,
                  const QString&reviewNonce)const{
        const auto binding=actualBinding(response,after,nativeReceiptHash);
        if(binding.isEmpty()||!nonce(reviewNonce)||reviewNonce==nonce_)return {};
        QHash<QString,QJsonObject> rows;
        for(auto v:projection_.value("sources").toArray())rows[v.toObject().value("source").toString()]=v.toObject();
        QJsonArray clips;QJsonObject map;
        for(auto v:binding.value("selected").toArray()){
            const auto p=v.toObject(),obs=rows.value(p.value("sourceAlias").toString()).value("observations").toObject();
            const auto a=p.value("inMs").toInteger(),n=p.value("durationMs").toInteger();
            QJsonArray observations;QSet<qint64> selectedFrames,selectedSpeech;
            for(const auto kind:{"frame","speech"}){
                const auto available=obs.value(QString(kind)=="frame"?"frames":"speech").toArray();
                for(qsizetype i=0;i<available.size();++i){
                    QJsonObject use{{"kind",kind},{"ordinal",qint64(i)}};
                    if(!K::actualUse(obs,use,{a,a+n}))continue;
                    // The observation comes from the recognition
                    // projection, with original sample/estimate semantics.
                    observations.append(QJsonObject{{"reference",use},{"observation",available.at(i)}});
                    if(QString(kind)=="frame")selectedFrames.insert(i);
                    else selectedSpeech.insert(i);
                }
            }
            if(observations.isEmpty())return {};
            QJsonArray relations;bool partial=false,conflict=false;
            const auto speech=obs.value("speech").toArray();
            for(auto sv:speech){
                E::Range cue;if(!E::span(sv.toObject(),cue))return {};
                partial|=E::intersects(cue,{a,a+n})&&!(cue.a>=a&&cue.b<=a+n);
            }
            for(auto lv:obs.value("links").toArray()){
                const auto link=lv.toObject();const auto sid=link.value("speech").toInteger();
                E::Range cue;
                if(!E::span(speech.at(qsizetype(sid)).toObject(),cue))return {};
                bool touches=E::intersects(cue,{a,a+n}),complete=selectedSpeech.contains(sid);
                for(auto key:{"matchingSamples","reviewSamples"})for(auto rv:link.value(key).toArray()){
                    const auto fr=rv.toObject().value("frame").toInteger();
                    touches|=selectedFrames.contains(fr);complete&=selectedFrames.contains(fr);
                }
                if(!touches)continue;
                if(!complete){partial=true;continue;}
                relations.append(link);
                conflict|=link.value("relation")=="review_only";
                for(auto rv:link.value("reviewSamples").toArray())
                    conflict|=rv.toObject().value("relation")!="other_text";
            }
            const QString relationStatus=partial||conflict?"partial_or_conflict":
                relations.isEmpty()?"no_relation_observed":"duplicate_candidates_not_independent";
            const auto clip=reviewNonce+"_c"+QString::number(clips.size());
            QJsonObject row{{"clip",clip},{"startMs",p.value("startMs")},{"durationMs",p.value("durationMs")},
                {"sourceInMs",p.value("inMs")},{"observations",observations},
                {"crossModalStatus",relationStatus},{"links",relations}};
            if(p.contains("slot"))row["slot"]=p.value("slot");
            clips.append(row);map[clip]=p.value("clipId");
        }
        const QJsonObject payload{{"version",version},{"review",reviewNonce},{"brief",brief_},
            {"coverage","sampled_observations_not_rendered"},{"clips",clips}};
        if(privateText(payload,markers_)||QJsonDocument(payload).toJson(QJsonDocument::Compact).size()>P::maxPayloadBytes)return {};
        return {payload,{{"version",version},{"mapping",map},{"actualBindingHash",U::hash(binding)},
                         {"requestHash",U::hash(payload)}}};
    }
    // Strictly validate an independently returned reviewer response.
    // "supported" means sampled evidence/model supports the brief, not
    // ground truth, perfect creative quality or actual decoded AV proof.
    // No approval may set creativeGoalVerified or grant a repair/export.
    QJsonObject reviewReceipt(const QJsonObject&plan,const QJsonObject&after,const QString&nativeReceiptHash,
                              const QString&reviewNonce,const QJsonObject&result)const{
        const auto r=review(plan,after,nativeReceiptHash,reviewNonce);
        if(!r||QJsonDocument(result).toJson(QJsonDocument::Compact).size()>K::maxCandidateBytes||
           !K::keys(result,{"version","review","goal","clips"})||result.value("version")!=version||
           result.value("review")!=reviewNonce||!result.value("clips").isArray())return {};
        const QStringList verdicts{"supported","uncertain","contradicted"};
        auto goal=result.value("goal").toString();if(!verdicts.contains(goal))return {};
        QHash<QString,QJsonObject> expected;
        for(auto v:r.payload.value("clips").toArray())expected[v.toObject().value("clip").toString()]=v.toObject();
        const auto out=result.value("clips").toArray();
        if(out.size()!=expected.size())return {};
        QSet<QString> seen;
        bool uncertain=goal=="uncertain",contradicted=goal=="contradicted";
        QJsonArray verified;
        for(auto v:out){
            const auto row=v.toObject();const auto alias=row.value("clip").toString(),state=row.value("verdict").toString();
            if(!K::keys(row,{"clip","verdict","evidenceUses"})||!expected.contains(alias)||seen.contains(alias)||
               !verdicts.contains(state)||!row.value("evidenceUses").isArray())return {};
            seen.insert(alias);
            QJsonArray available;QJsonObject facts;
            const auto selected=expected.value(alias);
            for(auto o:selected.value("observations").toArray()){
                const auto entry=o.toObject(),ref=entry.value("reference").toObject();
                const auto key=ref.value("kind").toString()+":"+QString::number(ref.value("ordinal").toInteger());
                available.append(ref);facts[key]=entry.value("observation");
            }
            const auto refs=row.value("evidenceUses").toArray();
            if(refs.size()>K::maxEvidenceUses||(state!="uncertain"&&refs.isEmpty()))return {};
            QJsonArray accepted;bool ambiguous=selected.value("crossModalStatus")=="partial_or_conflict";
            for(auto ref:refs){
                if(!available.contains(ref)||accepted.contains(ref))return {};
                accepted.append(ref);
                const auto use=ref.toObject();
                const auto tag=use.value("kind").toString()+":"+QString::number(use.value("ordinal").toInteger());
                const auto fact=facts.value(tag).toObject();
                // A speech estimate marked uncertain cannot become
                // support via another model vote. Nor can uncertain
                // visible text or a missing frame timestamp.
                if(use.value("kind")=="speech")ambiguous|=fact.value("uncertain")!=false||
                    selected.value("crossModalStatus")=="duplicate_candidates_not_independent";
                else{
                    ambiguous|=fact.value("timestamp").toObject().value("status")!="exact";
                    for(auto t:fact.value("visibleText").toArray())ambiguous|=t.toObject().value("uncertain")!=false;
                }
            }
            const QString effective=state=="supported"&&ambiguous?"uncertain":state;
            uncertain|=effective=="uncertain";contradicted|=effective=="contradicted";
            verified.append(QJsonObject{{"clipId",r.privateBinding.value("mapping").toObject().value(alias)},
                {"reportedVerdict",state},{"verdict",effective},{"evidenceUses",refs},
                {"evidenceAmbiguous",ambiguous}});
        }
        const auto status=contradicted?"contradicted":uncertain?"uncertain":"model_supported";
        return {{"version",version},{"requestHash",r.privateBinding.value("requestHash")},
            {"actualBindingHash",r.privateBinding.value("actualBindingHash")},{"responseHash",U::hash(result)},
            {"semanticReviewStatus",status},{"creativeGoalVerified",false},{"reviews",verified}};
    }
};
}
