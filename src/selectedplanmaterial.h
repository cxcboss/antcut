#pragma once

#include "sourceunderstandingmultirolediscovery.h"
#include "sourceunderstandingrecognitionview.h"
#include "sourceunderstandingplanproof.h"

#include <optional>

// Host-side evidence/display bridge. None of these functions grants a
// provider request, an edit, or a workflow/job. Discover uses DB only;
// points uses the existing selected-file freshness witness without decoding.
namespace SelectedPlanMaterial {
namespace M=SourceUnderstandingMultiRole;
namespace D=SourceUnderstandingMultiRoleDiscovery;
namespace C=SourceUnderstandingCatalog;
namespace V=SourceRecognitionView;
namespace R=SourceUnderstandingPlanProof;
namespace T=TimelineUnderstandingProjection;
struct Batch {
    QString project, queue, audioId, subtitleId, audioName, subtitleName, visionConnection, visionModel;
    QJsonArray files;
    QJsonObject basis;
    M::Authority authority;
};
inline std::optional<Batch> discover(Store&db,const QString&project){
    if(!C::id(project)||project=="home"||db.get("paused",project)["value"].toBool())return {};
    const auto persisted=db.get("documents",project);
    const auto revision=persisted["revision"].toInteger(-1);
    const auto doc=C::actualDocument(db,project,revision);
    if(doc.isEmpty()||doc!=persisted||!M::B::emptyDraft(doc))return {};
    const auto pointer=db.get(V::pointerSpace,project);const auto key=pointer["queue"].toString();
    if(pointer["project"]!=project||!C::fingerprint(key))return {};
    const auto manifest=C::manifest(db,key),state=C::state(db,key),consent=manifest["consent"].toObject();
    const auto selected=manifest["assets"].toObject();
    const auto mid=manifest["owner"].toString();
    if((selected.size()!=3&&selected.size()!=4)||!C::id(mid)||
       C::completedSelectedBasis(db,project,key,manifest,state).isEmpty())return {};
    const auto origin=C::ownerRow(db,project,mid);
    if(origin["sourceRecognitionEntryOrigin"]!=1||
       db.get("sourceRecognitionManager/v1/entryOrigin",mid)!=C::selectedOrigin(project,mid,origin["analysisRequest"]))return {};
    const auto heads=db.jobsForMessages({mid});
    if(heads.size()!=1)return {};
    const auto job=db.get("jobs",heads.first().toObject()["id"].toString());
    if(!C::selectedCompletionCurrent(db,job,state)||job["connectionId"]!=origin["connectionId"]||
       job["requestedModel"]!=origin["requestedModel"])return {};
    const auto cid=job["connectionId"].toString(),model=job["requestedModel"].toString();
    if(!C::id(cid)||model.isEmpty())return {};
    const auto saved=db.get("connections",cid),route=R::recognitionRoute(saved,model);
    const auto vision=route["visionModel"].toString();
    if(saved["id"]!=cid||route.isEmpty()||vision.isEmpty()||
       R::ordinaryRecognitionDestination(saved["endpoint"].toString()).isEmpty()||
       C::hash(route)!=consent["configurationFingerprint"])return {};

    Batch out;out.project=project;out.queue=key;out.visionConnection=cid;out.visionModel=vision;
    auto& a=out.authority;a.project=project;a.revision=revision;a.documentHash=ScopeEvidence::snapshotHash(doc);a.ordinary=true;
    struct Row {QString id,name,kind; qint64 duration;};
    QList<Row> rows;QSet<QString> seen;
    const auto assets=doc["assets"].toArray();
    for(qsizetype i=0;i<assets.size();++i){
        const auto row=assets.at(i).toObject();const auto id=row["id"].toString();
        if(!selected.contains(id))continue; // Never open, query, or include an unselected asset.
        const auto kind=row["kind"].toString(),name=M::ordinaryDisplayName(row,i);
        const auto d=selected[id].toObject();const auto duration=row["durationMs"].toInteger(-1);
        if(seen.contains(id)||!C::id(id)||!Edit::isImportedAsset(row)||d["rowHash"]!=C::hash(row)||
           d["kind"]!=kind||name.isEmpty())return {};
        seen.insert(id);rows.append({id,name,kind,duration});
        if(kind=="video"){
            if(a.videos.size()>=2||duration<=0||duration>R::maxSourceMs)return {};
            const auto item=C::item(state,id),cat=db.get(C::catalogSpace,item["catalogKey"].toString());
            const auto rid=C::selectedVideoReceipt(db,manifest,state,row);
            if(rid.isEmpty())return {};
            // The terminal job binds registry selection. The actual
            // vision model may differ from requestedModel; require the
            // recorded model in each fully verified original frame too.
            const auto receipt=C::verifiedReceipt(db,rid,cat);
            if(receipt.isEmpty())return {};
            const auto raw=db.get(SourceAnalysis::dataSpace,receipt["rawRef"].toString());
            const auto segments=raw["segments"].toArray();
            if(raw["visualEvidenceVersion"]!=1||segments.isEmpty())return {};
            bool exact=false;
            for(auto s:segments){
                const auto frame=s.toObject();const auto observation=frame["visualObservation"].toObject();
                const auto identity=frame["visualSampleIdentity"].toObject(),timestamp=identity["timestamp"].toObject();
                if(frame["visualProvider"]!=vision||!M::S::frameTimeCurrent({{"sampleMs",frame["sampleMs"]},{"timestamp",timestamp}}))return {};
                exact|=timestamp["status"]=="exact"&&(!observation["scene"].toString().trimmed().isEmpty()||
                                                      !observation["events"].toArray().isEmpty());
            }
            if(!exact)return {};
            a.videos.append({id,{{0,duration}}});
        }else if(kind=="audio"){
            if(!out.audioId.isEmpty())return {};
            out.audioId=id;out.audioName=name;
        }else if(kind=="subtitle"){
            if(!out.subtitleId.isEmpty())return {};
            out.subtitleId=id;out.subtitleName=name;
        }else return {};
    }
    // Resolve the profile from the closed manifest, before reading ANY
    // local receipt. A failed fourth role never becomes a three-item batch.
    if(seen.size()!=selected.size()||a.videos.size()!=2||out.audioId.isEmpty())return {};
    if(selected.size()==3){
        if(!out.subtitleId.isEmpty())return {};
        a.tracks=M::OrdinaryTracks::WavOnly;
        out.basis=D::ordinaryWavBasis(db,project,key,a.videos,out.audioId);
        if(out.basis.value("trackProfile")!=M::wavOnlyProfile)return {};
    }else{
        if(out.subtitleId.isEmpty())return {};
        out.basis=D::ordinaryRoleBasis(db,project,key,a.videos,out.audioId,out.subtitleId);
    }
    if(out.basis.isEmpty())return {};
    const auto duration=out.basis.value("audioDurationMs").toInteger(-1);
    const auto audioReceipt=out.basis.value("audioReceipt").toString();
    if(duration<=0||duration>M::B::maxTotalMs||!C::fingerprint(audioReceipt)||
       a.videos[0].ranges.first().end+a.videos[1].ranges.first().end<duration)return {};
    a.ordinaryBatch=C::hash(out.basis);
    a.audio={out.audioId,"external_audio",audioReceipt,0,0,duration,1.,{}};
    if(!M::wavOnly(a)){
        const auto cueEnd=out.basis.value("captionMaxCueEndMs").toInteger(-1);
        const auto srtReceipt=out.basis.value("captionReceipt").toString();
        if(cueEnd<=0||cueEnd>duration||!C::fingerprint(srtReceipt))return {};
        a.caption={out.subtitleId,"authored_caption",srtReceipt,0,0,duration,0.,{0,duration}};
    }
    if(!M::validTrackProfile(a))return {};
    for(const auto&row:rows){
        const auto ms=row.kind=="subtitle"?out.basis.value("captionMaxCueEndMs").toInteger():row.kind=="audio"?duration:row.duration;
        out.files.append(QJsonObject{{"name",row.name},{"kind",row.kind},{"durationMs",ms}});
    }
    if(db.get("documents",project)!=doc||db.get(V::pointerSpace,project)!=pointer||
       C::state(db,key)!=state||C::ownerRow(db,project,mid)!=origin||db.get("connections",cid)!=saved)return {};
    return out;
}
// Local only: summaries are unchecked closed-set candidates. A blank is
// missing information, never a replacement for required actual evidence.
inline QJsonArray points(Store&db,const M::Frozen&f,const QList<M::P::QualifiedSource>&proofs){
    return f.ordinaryLocalVisualPoints(db,proofs);
}
}
