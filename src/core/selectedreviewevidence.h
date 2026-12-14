#pragma once
#include "recognizedcreativecontract.h"

// Pure, private post-save planning/qualification contract. No producer,
// decoder, provider request, authority, persisted evidence, or write.
// The host supplies independently current actual receipt, held objects,
// and raw observation verification. These members are never sent to AI.
namespace SelectedReviewEvidence {
namespace K=RecognizedCreativeContract;
namespace S=SourceUnderstandingPlan;
namespace E=MultimodalEvidence;
inline constexpr auto flag="ANTCUT_SELECTED_REVIEW_EVIDENCE_ENABLE";
inline bool enabled(){return qEnvironmentVariableIntValue(flag)==1;}
inline constexpr int maxNewFrames=16,maxRenderedFrames=8,maxCells=40;
inline constexpr qint64 maxSequenceWorkMs=30000,maxSpeechWorkMs=30000,maxPCMWorkMs=120000;
enum class Visual { None, Static, Temporal, Continuous };
struct Demand {
    Visual visual=Visual::None;
    bool speech=false,visibleText=false,audio=false,render=false;
};
struct Input {
    QJsonObject actual,actualBinding,receipt;
    QHash<QString,Demand> demands; // host-local owner goal analysis, not provider
    QHash<QString,QJsonArray> points; // normalized actual stored observations, private clip keys
    QHash<QString,QJsonObject> intervals; // independently produced native local interval evidence only
    std::function<bool()> live; // actual live owner/route/epoch/current bytes/receipt
    std::function<bool(const QString&,const QJsonObject&)> verifiedPoint,verifiedInterval;
};
struct Result {
    QJsonArray privateRows,requests;
    bool valid=false,overBudget=false,eligible=false;
};
inline int grid(Visual mode,qint64 duration){
    if(mode==Visual::None)return 0;
    if(mode==Visual::Static)return 1;
    return duration<5000?3:5;
}
inline QJsonArray cells(qint64 start,qint64 duration,int n){
    if(start<0||duration<S::minSegmentMs||duration>S::maxSegmentMs||
       start>E::maxTime-duration||n<1||n>5)return {};
    QJsonArray out;
    for(int i=0;i<n;++i){
        const qint64 a=start+duration*i/n,b=start+duration*(i+1)/n;
        if(a>=b)return {};
        // First/last target is near the boundary but strictly inside.
        // Decoder must report actual PTS; no synthetic target-as-PTS.
        const auto inset=qMin<qint64>(80,(b-a)/2);
        const qint64 target=n==1?a+(b-a)/2:i==0?a+inset:i==n-1?b-1-inset:a+(b-a)/2;
        out.append(QJsonObject{{"startMs",a},{"endMs",b},{"targetMs",target}});
    }
    return out;
}
inline bool covers(const QJsonObject&cell,qint64 at){return cell.value("startMs").toInteger(-1)<=at&&at<cell.value("endMs").toInteger(-1);}
inline bool exactBounds(const QJsonObject&p,qint64 a,qint64 b){
    return p.value("startMs")==a&&p.value("endMs")==b;
}
inline bool pointShape(const QJsonObject&p,const QJsonObject&piece,const QJsonObject&asset){
    // The timestamp is actual decoded source PTS, not the requested sample.
    // Unknown/approximate timestamps cannot qualify selected interval.
    const auto t=p.value("timestamp").toObject(),proof=piece.value("privateSourceProof").toObject();
    const auto a=piece.value("inMs").toInteger(-1),n=piece.value("durationMs").toInteger(-1);
    qint64 at;
    if(!S::keys(p,{"version","kind","sourceDigest","sampleMs","timestamp","pixelDigest","observationReceipt","frame"},
        {"metricsReceipt"})||p.value("version")!=1||p.value("kind")!="source_sample"||
       p.value("sourceDigest")!=asset.value("contentId")||!K::digest(p.value("sourceDigest"))||
       !K::digest(p.value("pixelDigest"))||!K::digest(p.value("observationReceipt"))||
       (p.contains("metricsReceipt")&&!K::digest(p.value("metricsReceipt")))||
       !E::number(p.value("sampleMs"),at)||at<a||at>=a+n||
       t.value("status")!="exact"||!SourceUnderstandingSlice::frameTimeCurrent(p)||
       t.value("timeBaseNumerator")!=proof.value("videoTimeBaseNumerator")||
       t.value("timeBaseDenominator")!=proof.value("videoTimeBaseDenominator"))return false;
    const auto f=p.value("frame").toObject();qint64 ordinal;
    return E::number(f.value("id"),ordinal,SourceUnderstanding::maxRows-1)&& f.value("sampleMs")==at&&f.value("timestamp")==t&&
        (!f.value("scene").toString().trimmed().isEmpty()||!f.value("events").toArray().isEmpty()||!f.value("visibleText").toArray().isEmpty())&&
        K::frameShape(f,ordinal,{{a,a+n}},proof);
}
inline bool textCertain(const QJsonObject&p){
    const auto texts=p.value("frame").toObject().value("visibleText").toArray();
    if(texts.isEmpty())return false;
    for(auto v:texts)if(v.toObject().value("uncertain")!=false)return false;
    return true;
}
// Intervals represent separately verified *native* measurements, not
// fabricated confidence flags from a review model. The private producer
// must establish decoder/PCM/timebase/range/hash provenance via callback.
// Exact word presence/absence and continuous action semantics still need
// independent interpretation; this gate only establishes evidence shape.
inline bool intervalShape(const QJsonObject&i,const QJsonObject&piece,const QJsonObject&asset,const QString&kind,qint64 start,qint64 end){
    return S::keys(i,{"version","kind","sourceDigest","startMs","endMs","receiptHash","basisHash","coverage"},
        {"outputHash","sampleCount","nativeClockVerified","audibleMeasured","gainVerified","cueCount","uncertain","partialOrConflict"})&&
        i.value("version")==1&&i.value("kind")==kind&&i.value("sourceDigest")==asset.value("contentId")&&
        K::digest(i.value("sourceDigest"))&&K::digest(i.value("receiptHash"))&&K::digest(i.value("basisHash"))&&
        exactBounds(i,start,end)&&
        (i.value("outputHash").isUndefined()||K::digest(i.value("outputHash")))&&
        piece.value("durationMs").toInteger(-1)>0;
}
inline Result qualify(const Input&input){
    Result out;
    if(!enabled()||!input.live||!input.live()||!input.verifiedPoint||!input.verifiedInterval)return out;
    const auto binding=input.actualBinding,doc=input.actual,receipt=input.receipt;
    const auto selected=binding.value("selected").toArray();
    if(selected.isEmpty()||selected.size()>S::maxSegments||selected.size()!=input.demands.size()||
       selected.size()!=doc.value("clips").toArray().size()||
       binding.value("version")!=1||!K::digest(binding.value("selectionHash"))||
       !K::digest(binding.value("nativeReceiptHash"))||
       binding.value("afterHash")!=ScopeEvidence::snapshotHash(doc)||
       binding.value("nativeReceiptHash")!=SourceUnderstanding::hash(receipt)||
       receipt.value("afterHash")!=binding.value("afterHash")||receipt.value("afterRevision")!=doc.value("revision"))return out;
    const auto rows=WholePurpose::actualPrimaryRows(doc);
    if(rows.size()!=selected.size())return out;
    QSet<QString> seen;
    qsizetype allCells=0,newFrames=0,renderFrames=0;
    bool allEligible=true;
    qint64 sequenceWork=0,speechWork=0,pcmWork=0;
    const auto bindingHash=SourceUnderstanding::hash(binding);
    for(qsizetype index=0;index<selected.size();++index){
        const auto piece=selected.at(index).toObject(),row=rows.at(index);
        const auto cid=piece.value("clipId").toString(),aid=piece.value("assetId").toString();
        const auto asset=SourceUnderstandingCatalog::assetRow(doc,aid);
        qint64 a,n,ts,sourceDuration;
        if(cid.isEmpty()||seen.contains(cid)||!input.demands.contains(cid)||row.value("id")!=cid||
           !S::keys(row,{"id","assetId","track","startMs","inMs","durationMs","volume"})||
           row.value("assetId")!=aid||asset.value("id")!=aid||asset.value("kind")!="video"||
           !Edit::isImportedAsset(asset)||!K::digest(asset.value("contentId"))||
           !K::sourceProofShape(piece.value("privateSourceProof").toObject())||
           !E::number(asset.value("durationMs"),sourceDuration)||!E::number(piece.value("inMs"),a)||
           !E::number(piece.value("durationMs"),n,S::maxSegmentMs)||n<S::minSegmentMs||a>E::maxTime-n||a+n>sourceDuration||
           !E::number(piece.value("startMs"),ts)||ts>E::maxTime-n||
           row.value("inMs")!=a||row.value("durationMs")!=n||row.value("startMs")!=ts||
           row.value("volume")!=1)return {};
        seen.insert(cid);
        const auto d=input.demands.value(cid);
        if(d.visual!=Visual::None&&d.visual!=Visual::Static&&d.visual!=Visual::Temporal&&d.visual!=Visual::Continuous)return {};
        if(d.visual==Visual::None&&!d.speech&&!d.visibleText&&!d.audio&&!d.render)return {};
        const int count=qMax(grid(d.visual,n),d.visibleText?1:0);
        const auto windows=count?cells(a,n,count):QJsonArray{};
        allCells+=windows.size();
        if(windows.size()!=count||allCells>maxCells)return {};
        const auto points=input.points.value(cid);
        if(points.size()>256)return {};
        QHash<qint64,QJsonObject> pts;QSet<QString> pixels;bool pointConflict=false;
        QList<QJsonObject> proved;
        for(auto v:points){
            const auto p=v.toObject();
            // A stale, unknown, out-of-span, or unverified point cannot
            // fill a cell. It is not automatically an error or evidence.
            if(!pointShape(p,piece,asset)||!input.verifiedPoint(cid,p))continue;
            const auto tick=p.value("timestamp").toObject().value("pts").toInteger(-1);
            if(pts.contains(tick)){
                // Same actual timestamp with contradictory decoded bytes or
                // observations is uncertainty, never two independent points.
                const auto prior=pts.value(tick);
                pointConflict|=prior.value("pixelDigest")!=p.value("pixelDigest")||prior.value("frame")!=p.value("frame");
                continue;
            }
            pts.insert(tick,p);pixels.insert(p.value("pixelDigest").toString());proved.append(p);
        }
        int filled=0;bool textObserved=false;
        for(qsizetype ci=0;ci<windows.size();++ci){
            const auto cell=windows.at(ci).toObject();bool found=false;
            for(const auto&p:proved)if(covers(cell,p.value("sampleMs").toInteger(-1))){
                found=true;textObserved|=textCertain(p);
            }
            if(found)++filled;
            else{++newFrames;out.requests.append(QJsonObject{{"kind","source_sample"},{"clip",cid},{"asset",aid},{"cell",cell}});}
        }
        // A full set of timestamp-distinct points can show sampled change
        // OR sampled sameness. Neither proves continuous event/action,
        // even where all image hashes differ.
        QString sampled="insufficient";
        if(count==0)sampled="not_requested";
        else if(filled==count)sampled=proved.size()<2?"single_point":pixels.size()==1?"sampled_same":"sampled_change";
        const auto iv=input.intervals.value(cid);
        // Strict shape and host verifier, exact selected source interval
        // for speech/audio/sequence; exact timeline interval for render.
        auto has=[&](const QString&kind,qint64 begin,qint64 end){
            const auto proof=iv.value(kind).toObject();
            return intervalShape(proof,piece,asset,kind,begin,end)&&proof.value("basisHash")==bindingHash&&input.verifiedInterval(cid,proof);
        };
        const auto speech=iv.value("speech").toObject(),audio=iv.value("audio").toObject();
        const auto continuous=iv.value("sequence").toObject(),render=iv.value("render").toObject();
        // Sequence coverage means a separately decoded bounded frame
        // sequence with actual native clock; semantic completion remains
        // unverified, never inferred from point samples or pixel deltas.
        const bool sequenceReady=d.visual!=Visual::Continuous||(has("sequence",a,a+n)&&
            continuous.value("coverage")=="decoded_sequence"&&continuous.value("nativeClockVerified")==true&&
            continuous.value("sampleCount").toInteger(0)>=2);
        const bool speechReady=!d.speech||(has("speech",a,a+n)&&speech.value("coverage")=="complete_cues_in_span"&&
            speech.value("cueCount").toInteger(0)>0&&speech.value("uncertain")==false&&speech.value("partialOrConflict")==false);
        const bool audioReady=!d.audio||(has("audio",a,a+n)&&audio.value("coverage")=="decoded_pcm_interval"&&
            audio.value("nativeClockVerified")==true&&audio.value("audibleMeasured").isBool()&&audio.value("gainVerified")==true);
        const int neededRender=qMax(1,count);
        const bool renderReady=!d.render||(has("render",ts,ts+n)&&render.value("coverage")=="actual_output_samples"&&
            K::digest(render.value("outputHash"))&&render.value("nativeClockVerified")==true&&render.value("sampleCount").toInteger(0)>=neededRender);
        if(!sequenceReady){sequenceWork+=n;out.requests.append(QJsonObject{{"kind","local_sequence"},{"clip",cid},{"asset",aid},{"startMs",a},{"endMs",a+n}});}
        if(!speechReady){speechWork+=n;out.requests.append(QJsonObject{{"kind","local_speech_estimate"},{"clip",cid},{"asset",aid},{"startMs",a},{"endMs",a+n}});}
        if(!audioReady){pcmWork+=n;out.requests.append(QJsonObject{{"kind","local_pcm"},{"clip",cid},{"asset",aid},{"startMs",a},{"endMs",a+n}});}
        if(!renderReady){renderFrames+=neededRender;out.requests.append(QJsonObject{{"kind","local_render_sample"},{"clip",cid},{"startMs",ts},{"endMs",ts+n},{"cells",cells(ts,n,neededRender)}});}
        const bool ready=!pointConflict&&filled==count&&sequenceReady&&speechReady&&audioReady&&renderReady&&(!d.visibleText||textObserved);
        allEligible&=ready;
        out.privateRows.append(QJsonObject{{"clip",cid},{"sourceStartMs",a},{"sourceEndMs",a+n},
            {"requiredCells",count},{"filledCells",filled},{"sampledVisualStatus",sampled},{"pointConflict",pointConflict},
            {"textObserved",textObserved},{"sequenceReady",sequenceReady},{"speechReady",speechReady},
            {"audioReady",audioReady},{"renderReady",renderReady},{"eligibleForIndependentReview",ready},
            {"continuousActionVerified",false},{"exactSpeechVerified",false},{"creativeGoalVerified",false}});
    }
    // An unexpected/private extra input may not be used or leak into
    // projection; the producer must be selected-clip scoped.
    for(auto it=input.points.constBegin();it!=input.points.constEnd();++it)if(!seen.contains(it.key()))return {};
    for(auto it=input.intervals.constBegin();it!=input.intervals.constEnd();++it)if(!seen.contains(it.key()))return {};
    if(!input.live())return {};
    out.valid=true;
    out.overBudget=newFrames>maxNewFrames||renderFrames>maxRenderedFrames||
        sequenceWork>maxSequenceWorkMs||speechWork>maxSpeechWorkMs||pcmWork>maxPCMWorkMs;
    if(out.overBudget)out.requests={}; // never silently truncate a selected clip or broaden acquisition
    out.eligible=allEligible&&!out.overBudget;
    return out;
}
}
