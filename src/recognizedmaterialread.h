#pragma once
#include "sourceunderstandingplanproof.h"
#include "core/sourceunderstandingslice.h"
#include "core/timelineunderstanding.h"
#include "sourceunderstandingrecognitionview.h"
#include "media/sourceaudiocache.h"

// Local-only, additive read kernel. No DB writes, network, or edit authority.
// Host MUST establish an independently typed owner request and a held actual
// source SHA/stream/producer-profile/route verification on an authorized worker.
// NEVER construct a Permit from a model reply.
namespace RecognizedMaterialRead {
namespace C=SourceUnderstandingCatalog;
namespace U=SourceUnderstanding;
namespace S=SourceUnderstandingSlice;
namespace T=TimelineUnderstandingProjection;
enum class Modality { Scene, VisibleText, Speech, Compare };
struct Permit {
    QString project,owner,asset;
    qint64 revision=-1;
    QJsonObject document,certificate;
    C::SourcePermit source;
    QJsonArray ranges;
    Modality modality=Modality::Scene;
    QString occurrence; // optional explicit selected current clip
    T::Interval timeline; // actual requested nominal timeline interval
    QString ordinaryBatch; // an ordinary host-sealed batch; empty for legacy
    // Actual host rechecks (including current owner/turn certificate, held
    // bytes, current producer/model/consent including ASR configuration).
    std::function<bool()> current;
};
inline QJsonObject unavailable(){return {{"version",1},{"status","unavailable"}};}
inline QString modalityName(Modality m){
    switch(m){case Modality::Scene:return "scene";case Modality::VisibleText:return "visible_text";
    case Modality::Speech:return "speech";case Modality::Compare:return "compare";}
    return {};
}
inline QJsonObject certificate(const QJsonObject&doc,const QString&owner,const QString&asset,
                               const QJsonArray&ranges,Modality m,const QString&occurrence={},T::Interval timeline={}){
    QList<C::Range> rs;
    if(!C::id(owner)||!C::id(asset)||!C::id(doc["id"].toString())||modalityName(m).isEmpty()||
       !U::parseRanges(ranges,rs)||!C::num(doc["revision"],0,9007199254740990LL))return {};
    const auto row=C::assetRow(doc,asset);
    if(row.isEmpty()||!C::num(row["durationMs"],1,MultimodalEvidence::maxTime))return {};
    for(auto r:rs)if(r.b>row["durationMs"].toInteger())return {};
    QJsonObject mapping;
    if(!occurrence.isEmpty()){
        QHash<QString,QJsonObject> clips;
        if(!T::exactRowMap(doc["clips"].toArray(),clips))return {};
        const auto clip=clips.value(occurrence);
        const auto map=T::nominal(clip,row);
        if(clip["assetId"]!=asset||clip["disabled"].toBool()||!map||
           !T::contains(map->timeline,timeline)||rs.size()!=1)return {};
        const auto lo=map->source.start+T::ceilProduct(timeline.start-map->timeline.start,map->sourceSpan,map->timelineSpan);
        const auto hi=map->source.start+(timeline.end-map->timeline.start)*map->sourceSpan/map->timelineSpan;
        if(lo!=rs.first().a||hi!=rs.first().b)return {};
        mapping={{"clip",occurrence},{"clipHash",C::hash(clip)},{"timeline",T::json(timeline)},
            {"timelineStartMs",map->timeline.start},{"sourceStartMs",map->source.start},
            {"timelineSpanMs",map->timelineSpan},{"sourceSpanMs",map->sourceSpan},
            {"originalSourceOnly",true}};
    }else if(timeline.start||timeline.end)return {};
    return {{"version",1},{"project",doc["id"]},{"revision",doc["revision"]},{"owner",owner},
        {"documentHash",C::hash(doc)},{"asset",asset},{"assetHash",C::hash(row)},
        {"ranges",ranges},{"modality",modalityName(m)},{"mapping",mapping}};
}
inline bool live(Store&db,const Permit&p){
    return p.current&&p.current()&&p.source.current&&p.source.current()&&p.asset==p.source.asset&&
        p.document["id"]==p.project&&p.document["revision"].toInteger(-1)==p.revision&&
        C::actualDocument(db,p.project,p.revision)==p.document&&!p.certificate.isEmpty()&&
        p.certificate==certificate(p.document,p.owner,p.asset,p.ranges,p.modality,p.occurrence,p.timeline)&&
        C::ownerRow(db,p.project,p.owner)["status"]=="running"&&
        C::ownerRow(db,p.project,p.owner)["recognizedMaterialReadAtSend"]==p.certificate;
}
// Historic basis is reconstructed from the immutable manifest, NOT today's
// timeline revision: manual edits may leave a source row byte-for-byte intact.
inline QJsonObject oldBasis(const QJsonObject&m){
    QJsonObject assets;
    const auto rows=m["assets"].toObject();
    for(auto i=rows.begin();i!=rows.end();++i){
        if(!C::id(i.key())||!C::fingerprint(i.value().toObject()["rowHash"].toString()))return {};
        assets[i.key()]=i.value().toObject()["rowHash"];
    }
    return {{"projectId",m["project"]},{"revision",m["revision"]},{"assetManifestHash",C::hash(assets)}};
}
inline const QString entryOriginSpace="sourceRecognitionManager/v1/entryOrigin";
// Origin markings reserve the ordinary route only; a complete selected
// job + exact receipt are required separately before touching any source.
inline bool ordinaryOriginMarked(Store&db,const QString&project,const QString&queue){
    const auto m=C::manifest(db,queue),s=C::state(db,queue);
    for(const auto&id:{m["owner"].toString(),s["activeOwner"].toString()}){
        if(C::id(id)&&(C::ownerRow(db,project,id)["sourceRecognitionEntryOrigin"]==1||
           !db.get(entryOriginSpace,id).isEmpty()))return true;
    }
    return false;
}
// DB-only: reject an unselected asset, stale pointer or nonterminal
// producer before any stat, hold, decoder probe or stale-read fallback.
inline QJsonObject selectedReadEvidence(Store&db,const QString&project,const QString&queue,
    const QJsonObject&m,const QJsonObject&s,const QJsonObject&row,bool ordinary=false){
    const auto descriptors=m["assets"].toObject();const auto asset=row["id"].toString();
    if(!descriptors.contains(asset))return {};
    const auto basis=C::completedSelectedBasis(db,project,queue,m,s);
    if(basis.isEmpty())return {};
    const auto receipt=C::selectedVideoReceipt(db,m,s,row);
    if(receipt.isEmpty())return {};
    const auto frozen=SourceRecognitionView::frozenSources(db,project,m["owner"].toString());
    const auto file=frozen[asset].toObject();
    if(frozen.keys()!=descriptors.keys()||file.size()!=2||file["signature"].toString().isEmpty()||
       file["stamp"].toString().isEmpty())return {};
    QJsonObject proof{{"basis",basis},{"receipt",receipt},{"file",file}};
    if(ordinary){
        const auto mid=m["owner"].toString();const auto owner=C::ownerRow(db,project,mid);
        const auto entry=C::selectedOrigin(project,mid,owner["analysisRequest"]);
        if(owner["sourceRecognitionEntryOrigin"]!=1||db.get(entryOriginSpace,mid)!=entry)return {};
        // Changes to the pointer, producer, state or receipt require a
        // fresh explicit local inquiry. Store only this opaque anchor in
        // the local job; it is not a grant or a second copy of source data.
        proof["batch"]=C::hash({{"queue",queue},{"state",C::hash(s)},{"origin",entry},
            {"receipt",receipt},{"frozenFile",file}});
    }
    return proof;
}
inline bool selectedReadFileCurrent(const QString&path,const QJsonObject&file){
    if(path.isEmpty()||file.isEmpty())return false;
    const auto stamp=SourceAudioCache::strongFileStamp(path);
    return !stamp.isEmpty()&&stamp==file["stamp"].toString()&&
        analysisFileSignature(path)==file["signature"].toString()&&SourceAudioCache::strongFileStamp(path)==stamp;
}
inline QJsonObject snapshot(Store&db,const Permit&p){
    const auto pointer=db.get("sourceRecognitionManager/v1/project",p.project);
    const auto queue=pointer["queue"].toString();
    const auto m=C::manifest(db,queue),state=C::state(db,queue);
    const auto original=C::ownerRow(db,p.project,m["owner"].toString()),active=C::ownerRow(db,p.project,state["activeOwner"].toString());
    const auto consent=m["consent"].toObject(),row=C::assetRow(p.document,p.asset),item=C::item(state,p.asset);
    const bool scoped=C::selectedQueueReserved(db,p.project,queue);
    const bool ordinary=!p.ordinaryBatch.isEmpty();
    if(ordinary&&(!scoped||pointer["project"]!=p.project||m["project"]!=p.project))return {};
    if(scoped&&ordinary!=ordinaryOriginMarked(db,p.project,queue))return {};
    const auto scopeProof=scoped?selectedReadEvidence(db,p.project,queue,m,state,row,ordinary):QJsonObject{};
    if((scoped&&scopeProof.isEmpty())||(ordinary&&scopeProof["batch"]!=p.ordinaryBatch))return {};
    if(!live(db,p)||(scoped&&!selectedReadFileCurrent(row["path"].toString(),scopeProof["file"].toObject())))return {};
    const auto historical=scoped?scopeProof["basis"].toObject():oldBasis(m);
    const auto route=SourceUnderstandingPlanProof::recognitionRoute(db.get("connections",active["connectionId"].toString()),active["requestedModel"].toString());
    if(pointer["project"]!=p.project||m["project"]!=p.project||state.isEmpty()||p.owner==active["id"]||p.owner==original["id"]||
       state["version"]!=m["version"]||!C::consentValid(consent)||historical.isEmpty()||
       original["analysisOnly"]!=true||original["sourceUnderstandingBasis"]!=historical||
       original["sourceUnderstandingConsent"]!=consent||original["sourceUnderstandingQueue"]!=queue||
       active["analysisOnly"]!=true||active["status"]!="done"||active["sourceUnderstandingQueue"]!=queue||
       active["sourceUnderstandingConsent"]!=consent||active["sourceUnderstandingBasis"]!=historical||
       route.isEmpty()||C::hash(route)!=consent["configurationFingerprint"]||
       !C::sourceValid(p.source,consent)||row["contentId"]!=p.source.digest||
       C::descriptor(m,p.asset)["rowHash"]!=C::hash(row)||
       item["digest"]!=p.source.digest||item["profile"]!=p.source.profile||
       !QStringList{"complete","partial"}.contains(item["state"].toString()))return {};
    if((p.modality==Modality::Scene||p.modality==Modality::VisibleText||p.modality==Modality::Compare)&&consent["remoteVisual"]!=true)return {};
    if((p.modality==Modality::Speech||p.modality==Modality::Compare)&&consent["localSpeech"]!=true)return {};
    int completed=0;
    for(auto v:db.jobsForMessages({active["id"].toString()})){
        const auto j=db.get("jobs",v.toObject()["id"].toString());
        if(j["projectId"]!=p.project||j["messageId"]!=active["id"]||j["sourceUnderstandingQueue"]!=queue||j["analysisOnly"]!=true)continue;
        if(j["status"]!="completed"||j["sourceRecognitionOwnerStale"]==true)return {};
        ++completed;
    }
    if(completed!=1)return {};
    const auto key=C::catalogKey(p.project,p.asset,C::hash(row),p.source);
    const auto cat=db.get(C::catalogSpace,key);
    if(item["catalogKey"]!=key||!C::catalogMatches(cat,p.project,C::hash(row),p.source)||
       !cat["active"].toObject().isEmpty()||!C::pointersValid(cat["pointers"].toArray()))return {};
    QSet<QString> queueReceipts;
    for(auto v:item["chunks"].toArray()){
        const auto c=v.toObject();const auto r=c["receiptId"].toString();
        if(c["state"]=="running")return {};
        if(r.isEmpty())continue;
        if(!QStringList{"complete","partial"}.contains(c["state"].toString())||queueReceipts.contains(r))return {};
        const auto claimed=db.get(C::receiptSpace,r);const auto producer=claimed["owner"].toString();
        if(!scoped&&C::selectedOwnerReserved(db,producer,C::ownerRow(db,p.project,producer)))return {};
        queueReceipts.insert(r);
    }
    const auto refs=C::currentReferences(db,{p.project,p.owner,p.revision,p.source,p.ranges,[&]{return live(db,p);}});
    QJsonArray selected;QSet<QString> ids,raws;
    for(const auto&r:refs){
        if(!queueReceipts.contains(r.receiptId)||(scoped&&r.receiptId!=scopeProof["receipt"].toString())||
           ids.contains(r.chunkId)||raws.contains(r.rawRef))return {};
        ids.insert(r.chunkId);raws.insert(r.rawRef);
        selected.append(QJsonObject{{"receipt",r.receiptId},{"raw",r.rawRef},{"chunk",r.chunkId},{"range",C::span(r.observedRange)}});
    }
    if(selected.isEmpty())return {};
    // The index is not project authorization. Use only the exact settled
    // batch references in the restricted projection; an older batch can
    // legitimately have appended a different observation over that span.
    // Other callers retain the old conservative global overlap rule.
    U::Grant grant{p.project,p.owner,p.asset,p.source.digest,p.source.profile,p.ranges,raws,p.current};
    const auto index=db.get(U::indexSpace,U::indexKey(grant));
    if(index["version"]!=U::version||!index["chunks"].isArray()||index["chunks"].toArray().size()>U::maxChunks)return {};
    if(scoped){
        QList<C::Range> ranges;S::ScopedChunks chunks;
        if(!U::parseRanges(p.ranges,ranges))return {};
        for(auto v:selected){
            const auto r=v.toObject();C::Range span;
            if(!MultimodalEvidence::span(r["range"].toObject(),span))return {};
            chunks.insert(r["chunk"].toString(),{r["raw"].toString(),span});
        }
        if(!S::indexMatchesScope(index,chunks,raws,ranges))return {};
        if(!live(db,p))return {};
        return {{"queue",queue},{"state",C::hash(state)},{"catalogKey",key},{"catalog",C::hash(cat)},
            {"index",C::hash(index)},{"selected",selected},{"scoped",true}};
    }
    QSet<QString> found;
    for(auto v:index["chunks"].toArray()){
        const auto i=v.toObject();const auto cid=i["id"].toString();
        if(ids.contains(cid)){
            if(found.contains(cid))return {};
            bool exact=false;
            for(auto s:selected){const auto r=s.toObject();auto range=r["range"].toObject();
                exact|=r["chunk"]==cid&&range["startMs"]==i["startMs"]&&range["endMs"]==i["endMs"];}
            if(!exact)return {};
            found.insert(cid);
        }else{
            C::Range interval; QList<C::Range> allowed;
            if(!MultimodalEvidence::span(i,interval)||!U::parseRanges(p.ranges,allowed))return {};
            for(auto r:allowed)if(MultimodalEvidence::intersects(r,interval))return {};
            // Never load an unrelated global chunk merely to inspect its ref.
        }
    }
    if(found!=ids||!live(db,p))return {};
    return {{"queue",queue},{"state",C::hash(state)},{"catalogKey",key},{"catalog",C::hash(cat)},{"index",C::hash(index)},{"selected",selected}};
}
inline QJsonObject project(const QJsonObject&slice,Modality modality){
    const auto status=slice["status"].toString();
    if(status!="observations_only"&&status!="unknown")return unavailable();
    QJsonArray frames,speech,links;bool meaningful=false;
    if(modality!=Modality::Speech)for(auto v:slice["frames"].toArray()){
        const auto f=v.toObject();
        QJsonObject row{{"id",f["id"]},{"sampleMs",f["sampleMs"]},{"timestamp",f["timestamp"]},
            {"origin","provider_frame_observation"},{"status","estimate_not_verified"},{"coverage","sample_point_only"}};
        if(modality==Modality::Scene||modality==Modality::Compare){row["scene"]=f["scene"];row["events"]=f["events"];
            meaningful|=!f["scene"].toString().trimmed().isEmpty()||!f["events"].toArray().isEmpty();}
        if(modality==Modality::VisibleText||modality==Modality::Compare){row["visibleText"]=f["visibleText"];meaningful|=!f["visibleText"].toArray().isEmpty();}
        // Empty content is unknown, never confirmation of absence.
        frames.append(row);
    }
    if(modality==Modality::Speech||modality==Modality::Compare){speech=slice["speech"].toArray();meaningful|=!speech.isEmpty();}
    if(modality==Modality::Compare)links=slice["links"].toArray();
    return {{"version",1},{"status",meaningful?"observations_only":"unknown"},
        {"modality",modalityName(modality)},{"requestedRanges",slice["requestedRanges"]},{"frames",frames},{"speech",speech},{"links",links},
        {"unsampledTime","unknown"},{"interpretation","observations_not_confirmed_facts"}};
}
struct QueryStats {int fullSnapshots=0,cheapChecks=0;};
inline QJsonObject query(Store&db,const Permit&p,QJsonObject*sealOut=nullptr,QueryStats*stats=nullptr){
    if(sealOut)*sealOut={};
    if(stats)*stats={};
    if(stats)++stats->fullSnapshots;
    const auto sealed=snapshot(db,p);
    if(sealed.isEmpty())return unavailable();
    QSet<QString> refs;
    for(auto v:sealed["selected"].toArray())refs.insert(v.toObject()["raw"].toString());
    const auto fresh=[&]{
        if(stats)++stats->cheapChecks;
        if(!live(db,p))return false;
        const auto queue=sealed["queue"].toString();
        return db.get("sourceRecognitionManager/v1/project",p.project)["queue"]==queue&&
            C::hash(C::state(db,queue))==sealed["state"]&&
            C::hash(db.get(C::catalogSpace,sealed["catalogKey"].toString()))==sealed["catalog"]&&
            C::hash(db.get(U::indexSpace,U::indexKey({p.project,p.owner,p.asset,p.source.digest,p.source.profile,p.ranges,refs,p.current})))==sealed["index"];
    };
    U::Grant g{p.project,p.owner,p.asset,p.source.digest,p.source.profile,p.ranges,refs,fresh};
    S::Request r;r.requestedRanges=p.ranges;
    S::ScopedChunks chunks;
    if(sealed["scoped"]==true){
        for(auto v:sealed["selected"].toArray()){
            const auto row=v.toObject(); C::Range span;
            if(!MultimodalEvidence::span(row["range"].toObject(),span))return unavailable();
            chunks.insert(row["chunk"].toString(),{row["raw"].toString(),span});
        }
    }
    auto output=project(sealed["scoped"]==true?S::querySelected(db,g,r,chunks):S::query(db,g,r),p.modality);
    // Local nominal affine mapping only, never an assertion about rendered
    // composite/overlay/audio after effects. Preserve integer rational times.
    const auto map=p.certificate["mapping"].toObject();
    if(!map.isEmpty()&&output["status"]!="unavailable"){
        const qint64 src=map["sourceStartMs"].toInteger(),start=map["timelineStartMs"].toInteger(),
            den=map["sourceSpanMs"].toInteger(),span=map["timelineSpanMs"].toInteger();
        const auto at=[&](qint64 ms){
            const auto n=(ms-src)*span;
            return QJsonObject{{"wholeMs",start+n/den},{"remainder",n%den},{"denominator",den}};
        };
        for(auto key:{"frames","speech"}){
            auto rows=output[key].toArray();
            for(qsizetype i=0;i<rows.size();++i){
                auto q=rows[i].toObject();
                if(QString(key)=="frames")q["nominalTimelineSample"]=at(q["sampleMs"].toInteger());
                else {q["nominalTimelineStart"]=at(q["startMs"].toInteger());q["nominalTimelineEnd"]=at(q["endMs"].toInteger());}
                rows[i]=q;
            }
            output[key]=rows;
        }
        output["timelineInterpretation"]="nominal_selected_occurrence_original_source_only";
    }
    if(!fresh())return unavailable();
    if(stats)++stats->fullSnapshots;
    if(snapshot(db,p)!=sealed)return unavailable();
    if(sealOut)*sealOut=sealed;
    return output;
}
}
