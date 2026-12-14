#include "core/recognizedcreativecontract.h"
#include <iostream>
#include <stdexcept>
#include <QTemporaryDir>
#include <QFile>

// SOURCE-ONLY unregistered pure unit specification. All observations are
// shaped synthetic inputs: no actual owner, stored recognition receipt,
// media byte, native transaction or provider call is claimed.
namespace C=RecognizedCreativeContract;
namespace P=UnderstandingProviderProjection;
namespace {
void check(bool b,const char*why){if(!b)throw std::runtime_error(why);}
QString sha(QChar c){return QString(64,c);}
const QString planNonce="d0123456789abcdef0123456789abcdef",reviewNonce="dabcdef0123456789abcdef0123456789";
QString fixtureDirectory;
const QString sourceA="native-private-a",sourceB="native-private-b";
QJsonObject range(){return {{"startMs",0},{"endMs",6000}};}
QJsonObject asset(QString id,QChar c){
    return {{"id",id},{"name",id+".mp4"},{"kind","video"},{"path",fixtureDirectory+"/"+id},
        {"imported",true},{"durationMs",6000},{"fps",25},{"width",640},{"height",360},{"contentId",sha(c)}};
}
QJsonObject doc(){
    return {{"id","draft-private-id"},{"revision",4},{"name","my-private-draft"},{"width",640},{"height",360},
        {"fps",25},{"clips",QJsonArray{}},{"assets",QJsonArray{asset(sourceA,u'a'),asset(sourceB,u'b')}}};
}
QJsonObject observation(int n,int at,QString scene){
    return {{"id",n},{"sampleMs",at},{"scene",scene},{"origin","provider_frame_observation"},{"coverage","sample_point_only"},
        {"events",QJsonArray{}},{"visibleText",QJsonArray{}},{"timestamp",QJsonObject{
            {"status","exact"},{"pts",at},{"timeBaseNumerator",1},{"timeBaseDenominator",1000}}}};
}
QJsonObject projected(QString alias,QString scene,const QJsonObject&a){
    return {{"source",alias},{"sourceRanges",QJsonArray{range()}},{"evidenceStatus","observations_only"},
        {"declaredMedia",P::mediaGeometry(a)},
        {"observations",QJsonObject{{"version",1},{"status","observations_only"},{"requestedRanges",QJsonArray{range()}},
            {"scopeRestricted",false},{"unsampledTime","unknown"},{"recommendationsOnly",true},
            {"visualCoverage","sample_points_only"},{"speechCoverage","no_cues_or_unavailable"},
            {"metricCoverage","no_metrics_or_unavailable"},{"speakerCoverage","no_speaker_rows_or_unavailable"},
            {"frames",QJsonArray{observation(0,1000,scene),observation(1,2000,"Other sample")}},
            {"speech",QJsonArray{}},{"metrics",QJsonArray{}},{"speakers",QJsonArray{}},{"links",QJsonArray{}}}}};
}
P::Projection projection(){
    P::Projection p;p.current=true;p.privateSourceIds={{"asset-opaque-a",sourceA},{"asset-opaque-b",sourceB}};
    p.payload={{"version",1},{"revision",4},{"status","scoped_projection"},{"sourceAccess","explicit_source_evidence"},{"writeAuthority",false},
        {"scopeSemantics","authorized_members_only"},{"geometrySemantics","half_open_nominal_document_metadata_not_rendered"},
        {"sourceEvidenceSemantics","samples_and_complete_cues_only_unobserved_time_unknown"},{"clips",QJsonArray{}},
        {"sources",QJsonArray{projected("asset-opaque-a","A wide exterior",asset(sourceA,u'a')),
            projected("asset-opaque-b","An interior detail",asset(sourceB,u'b'))}}};
    return p;
}
QJsonObject sourceProof(){
    return {{"receiptHash",sha(u'c')},{"profileHash",sha(u'd')},{"heldHash",sha(u'e')},
        {"videoStream",0},{"audioStream",1},{"videoTimeBaseNumerator",1},{"videoTimeBaseDenominator",1000},
        {"audioTimeBaseNumerator",1},{"audioTimeBaseDenominator",48000}};
}
QJsonObject sourceProofs(){return {{sourceA,sourceProof()},{sourceB,sourceProof()}};}
QJsonObject spec(){
    return {{"version",1},{"emptyCreativeV2",true},{"noExport",true},
        {"shotCount",QJsonObject{{"min",2},{"max",2}}},
        {"totalDuration",QJsonObject{{"minMs",4000},{"maxMs",4000}}},
        {"observedRanges",QJsonObject{{sourceA,QJsonArray{range()}},{sourceB,QJsonArray{range()}}}}};
}
QJsonObject brief(bool structured){
    QJsonArray slotRows,edges;
    if(structured){
        const QJsonObject d{{"min",2000},{"max",2000}};
        slotRows={QJsonObject{{"slot","opening"},{"predicate","Set the place"},{"duration",d}},
            QJsonObject{{"slot","detail"},{"predicate","Reveal an intimate detail"},{"duration",d}}};
        edges={QJsonObject{{"before","opening"},{"after","detail"}}};
    }
    return {{"version",1},{"goal","Make a compact, gently paced story"},{"slots",slotRows},{"before",edges}};
}
C::Frozen freeze(bool structured,const QJsonObject&hard=spec(),const P::Projection&p=projection(),const QJsonObject&proofs=sourceProofs()){
    return C::Frozen::freeze(doc(),hard,brief(structured),p,{{sourceA,sha(u'a')},{sourceB,sha(u'b')}},proofs,planNonce,{});
}
P::Projection alterObservation(P::Projection p,const std::function<void(QJsonObject&)>&f){
    auto rows=p.payload.value("sources").toArray();auto row=rows.at(0).toObject();auto obs=row.value("observations").toObject();
    f(obs);row["observations"]=obs;rows[0]=row;p.payload["sources"]=rows;return p;
}
QJsonObject use(int i){return {{"kind","frame"},{"ordinal",i}};}
QJsonObject piece(QString source,QString slot){
    QJsonObject s{{"sourceAlias",source},{"inMs",500},{"durationMs",2000},{"evidenceUses",QJsonArray{use(0)}}};
    if(!slot.isEmpty())s["slot"]=slot;return s;
}
QJsonObject plan(bool structured){
    return {{"version",1},{"dispatch",planNonce},{"segments",QJsonArray{
        piece("asset-opaque-a",structured?"opening":""),piece("asset-opaque-b",structured?"detail":"")}}};
}
QJsonObject mutate(QJsonObject p,int i,const QString&key,const QJsonValue&v){
    auto rows=p.value("segments").toArray();auto row=rows.at(i).toObject();row[key]=v;rows[i]=row;p["segments"]=rows;return p;
}
// Source-only fixture authored through the actual evidence producer's
// pure build contract, not a fabricated projected relation. No media.
QJsonObject captionOnlyFusion(bool uncertain,bool conflict){
    QJsonArray segments;
    for(int at:{1000,2000}){
        const QJsonObject visible{{"text",conflict&&at==2000?"Different words":"Caption words"},
            {"role","caption"},{"uncertain",uncertain},{"box",QJsonValue::Null}};
        segments.append(QJsonObject{{"startMs",at-250},{"endMs",at+250},{"sampleMs",at},
            {"visualProvider","fixture-visual"},{"visualObservation",QJsonObject{
                {"frameId",QString("frame-%1").arg(at)},{"scene",""},{"events",QJsonArray{}},{"visibleText",QJsonArray{visible}}}},
            {"visualSampleIdentity",QJsonObject{{"jpegSha256",sha(at==1000?u'a':u'b')},
                {"timestamp",QJsonObject{{"status","exact"},{"pts",at},{"timeBaseNumerator",1},{"timeBaseDenominator",1000}}}}}});
    }
    return MultimodalEvidence::build({{"visualEvidenceVersion",1},{"segments",segments},
        {"audio",QJsonObject{{"speech",QJsonArray{QJsonObject{{"startMs",750},{"endMs",2250},{"text","Caption words"},
            {"origin","local_asr"},{"uncertain",false}}}}}}},QJsonArray{range()},0);
}
QJsonObject reviewResult(bool contradiction){
    return {{"version",1},{"review",reviewNonce},{"goal","supported"},{"clips",QJsonArray{
        QJsonObject{{"clip",reviewNonce+"_c0"},{"verdict","supported"},{"evidenceUses",QJsonArray{use(1)}}},
        QJsonObject{{"clip",reviewNonce+"_c1"},{"verdict",contradiction?"contradicted":"supported"},{"evidenceUses",QJsonArray{use(0)}}}}}};
}
}
int main(){
    try{
        QTemporaryDir fixture;
        check(fixture.isValid(),"synthetic inert fixture directory");
        fixtureDirectory=fixture.path();
        for(auto name:{sourceA,sourceB}){
            QFile f(fixtureDirectory+"/"+name);check(f.open(QIODevice::WriteOnly),"synthetic inert file");
            check(f.write("not real media")==14,"write dummy fixture");f.close();
        }
        check(!C::enabled(),"pure contract cannot route");
        auto hard=spec();hard["totalDuration"]=QJsonObject{{"minMs",4000},{"maxMs",4000},{"unknown","bad"}};
        check(!freeze(false,hard).frozen(),"nested hard constraint closed");
        hard=spec();hard["importedSourceCount"]=1;
        check(!freeze(false,hard).frozen(),"wrong imported universe count");
        hard=spec();hard["coverage"]="each";
        check(!freeze(false,hard).frozen(),"coverage annotation requires independently derived collection");
        hard["requiredSources"]=QJsonArray{sourceA,sourceB};
        check(freeze(false,hard).frozen(),"derived required sources accepted");
        hard=spec();hard["orderPolicy"]="imported";hard["sourceOrder"]=QJsonArray{sourceB,sourceA};
        check(!freeze(false,hard).frozen(),"wrong source order mapping");
        hard=spec();hard["sourceOrdinals"]=QJsonArray{1,2};hard["relativeSources"]=QJsonArray{sourceB,sourceA};
        check(!freeze(false,hard).frozen(),"wrong ordinal mapping");
        auto privateKey=alterObservation(projection(),[](QJsonObject&o){
            auto frames=o.value("frames").toArray();auto frame=frames.at(0).toObject();frame[sourceA]="neutral";
            frames[0]=frame;o["frames"]=frames;
        });
        check(!freeze(false,spec(),privateKey).frozen(),"private nested key rejected");
        auto droppedPrivateKey=alterObservation(projection(),[](QJsonObject&o){
            o["metrics"]=QJsonArray{QJsonObject{{sourceA,"normal value"}}};
        });
        check(!freeze(false,spec(),droppedPrivateKey).frozen(),"private key rejected even in omitted metrics");
        auto size=alterObservation(projection(),[](QJsonObject&o){o["metrics"]=QJsonArray{QString(int(P::maxPayloadBytes),u'x')};});
        check(!freeze(false,spec(),size).frozen(),"oversized projection rejected");
        auto proof=sourceProofs();auto proofA=proof.value(sourceA).toObject();proofA["videoTimeBaseDenominator"]=999;proof[sourceA]=proofA;
        check(!freeze(false,spec(),projection(),proof).frozen(),"source stream clock mismatch rejected");
        for(bool structured:{false,true}){
            const auto frozen=freeze(structured);check(frozen.frozen(),"bounded host projection shape");
            const auto provider=frozen.providerPayload();
            check(!QJsonDocument(provider).toJson().contains(sourceA.toUtf8()),"native source private");
            check(provider.value("hardConstraints").toObject().contains("totalDuration"),"planner receives hard bounds");
            const auto candidate=plan(structured);const auto selected=frozen.select(candidate);
            check(bool(selected),"broad or semantic candidate");
            check(!frozen.select(mutate(candidate,0,"inMs",5000)),"out of range");
            check(!frozen.select(mutate(candidate,0,"evidenceUses",QJsonArray{use(99)})),"invented evidence");
            check(!frozen.select(mutate(candidate,0,"sourceAlias",sourceA)),"native ID fallback forbidden");
            check(!frozen.select(mutate(candidate,0,"durationMs",1800)),"exact total constraint");
            check(!frozen.select(mutate(candidate,0,"extra","export")),"unknown fields forbidden");
            if(structured){
                check(!frozen.select(mutate(candidate,0,"slot","detail")),"duplicate slot rejected");
                auto swapped=candidate;auto rows=swapped.value("segments").toArray();swapped["segments"]=QJsonArray{rows.at(1),rows.at(0)};
                check(!frozen.select(swapped),"explicit order rejected");
            }
            auto after=doc();Edit::apply(after,"assembleVideo",selected.command);after["revision"]=5;
            const auto binding=frozen.actualBinding(candidate,after,sha(u'c'));check(!binding.isEmpty(),"synthetic actual mapping shape");
            const auto review=frozen.review(candidate,after,sha(u'c'),reviewNonce);
            check(bool(review),"independent review projection");
            check(!QJsonDocument(review.payload).toJson().contains(sourceA.toUtf8()),"review hides native identity");
            check(review.payload.value("clips").toArray().first().toObject().value("observations").toArray().size()==2,
                  "review sees non-planner cited in-range observations");
            check(!frozen.review(candidate,after,sha(u'c'),planNonce),"fresh review nonce only");
            auto result=frozen.reviewReceipt(candidate,after,sha(u'c'),reviewNonce,reviewResult(false));
            check(result.value("semanticReviewStatus")=="model_supported"&&result.value("creativeGoalVerified")==false,"model supported is not verified");
            result=frozen.reviewReceipt(candidate,after,sha(u'c'),reviewNonce,reviewResult(true));
            check(result.value("semanticReviewStatus")=="contradicted"&&result.value("creativeGoalVerified")==false,"contradiction preserved");
            auto changed=after;auto clips=changed.value("clips").toArray();auto first=clips.at(0).toObject();first["volume"]=0;clips[0]=first;changed["clips"]=clips;
            check(frozen.actualBinding(candidate,changed,sha(u'c')).isEmpty(),"actual source audio cannot be modified");
        }
        for(bool low:{false,true})for(bool conflict:{false,true}){
            const auto fusion=captionOnlyFusion(low,conflict);
            check(fusion.value("status")=="observations_only","producer accepts text-only visual observation");
            const auto frames=fusion.value("frames").toArray(),speech=fusion.value("speech").toArray();
            auto links=fusion.value("links").toArray();
            check(links.size()==1&&links.at(0).toObject().value("matchingSamples").toArray().isEmpty(),
                "actual producer treats absent scene as cross-modal uncertainty");
            auto link=links.at(0).toObject();link["id"]=0;
            check(C::linkShape(link,frames,speech),"real caption-only review relation accepted");
            auto actualProjection=alterObservation(projection(),[&](QJsonObject&o){
                o["frames"]=frames;o["speech"]=speech;o["speechCoverage"]="observed_cue_intervals_only";
                o["links"]=QJsonArray{link};
            });
            check(freeze(false,spec(),actualProjection).frozen(),"canonical visible-text ordinal admitted");
            auto wrongId=alterObservation(actualProjection,[](QJsonObject&o){
                auto frameRows=o.value("frames").toArray();auto frame=frameRows.at(0).toObject();
                auto texts=frame.value("visibleText").toArray();auto text=texts.at(0).toObject();text["id"]=1;
                texts[0]=text;frame["visibleText"]=texts;frameRows[0]=frame;o["frames"]=frameRows;
            });
            check(!freeze(false,spec(),wrongId).frozen(),"wrong text ordinal rejected");
            auto forged=link;
            forged["matchingSamples"]=QJsonArray{QJsonObject{{"frame",0},{"text",0},{"decodedImageIdentityAvailable",true}},
                QJsonObject{{"frame",1},{"text",0},{"decodedImageIdentityAvailable",true}}};
            forged["reviewSamples"]=QJsonArray{};forged["relation"]="duplicate_candidate";
            check(!C::linkShape(forged,frames,speech),"empty-scene, low or conflicting text cannot forge confident matching");
        }
        auto uncertain=alterObservation(projection(),[](QJsonObject&o){
            o["speech"]=QJsonArray{QJsonObject{{"id",0},{"startMs",750},{"endMs",1500},{"text","Uncertain words"},
                {"origin","local_asr"},{"status","estimate_not_verified"},{"uncertain",true}}};
            o["speechCoverage"]="observed_cue_intervals_only";
        });
        const auto uncertainFrozen=freeze(false,spec(),uncertain);check(uncertainFrozen.frozen(),"uncertain ASR kept as observation");
        const auto candidate=plan(false);const auto selection=uncertainFrozen.select(candidate);
        auto after=doc();Edit::apply(after,"assembleVideo",selection.command);after["revision"]=5;
        auto uncertainResult=reviewResult(false);auto reviewRows=uncertainResult.value("clips").toArray();
        auto first=reviewRows.at(0).toObject();first["evidenceUses"]=QJsonArray{QJsonObject{{"kind","speech"},{"ordinal",0}}};
        reviewRows[0]=first;uncertainResult["clips"]=reviewRows;
        const auto uncertainty=uncertainFrozen.reviewReceipt(candidate,after,sha(u'c'),reviewNonce,uncertainResult);
        check(uncertainty.value("semanticReviewStatus")=="uncertain"&&uncertainty.value("creativeGoalVerified")==false,
            "uncertain ASR cannot be promoted by reviewer");
        auto partial=alterObservation(projection(),[](QJsonObject&o){
            auto frames=o.value("frames").toArray();auto frame=frames.at(0).toObject();
            frame["visibleText"]=QJsonArray{QJsonObject{{"id",0},{"text","Caption words"},{"role","caption"},{"uncertain",false},{"box",QJsonValue::Null}}};
            frames[0]=frame;o["frames"]=frames;
            o["speech"]=QJsonArray{QJsonObject{{"id",0},{"startMs",750},{"endMs",3000},{"text","Different words"},
                {"origin","local_asr"},{"status","estimate_not_verified"},{"uncertain",false}}};
            o["speechCoverage"]="observed_cue_intervals_only";
            o["links"]=QJsonArray{QJsonObject{{"id",0},{"speech",0},{"matchingSamples",QJsonArray{}},
                {"reviewSamples",QJsonArray{QJsonObject{{"frame",0},{"text",0},{"relation","caption_text_differs"}}}},
                {"relation","review_only"},{"coverage","sample_points_only"},{"action","review_no_automatic_edit"}}};
        });
        const auto partialFrozen=freeze(false,spec(),partial);check(partialFrozen.frozen(),"partial relation shape retained");
        const auto partialSelection=partialFrozen.select(candidate);auto partialAfter=doc();
        Edit::apply(partialAfter,"assembleVideo",partialSelection.command);partialAfter["revision"]=5;
        const auto partialReview=partialFrozen.review(candidate,partialAfter,sha(u'c'),reviewNonce);
        check(partialReview.payload.value("clips").toArray().at(0).toObject().value("crossModalStatus")=="partial_or_conflict",
            "cut clips with incomplete relation preserve ambiguity");
        const auto partialReceipt=partialFrozen.reviewReceipt(candidate,partialAfter,sha(u'c'),reviewNonce,reviewResult(false));
        check(partialReceipt.value("semanticReviewStatus")=="uncertain","partial conflicting link cannot become model-supported");
        std::cout<<"pure contract checks passed\n";
        return 0;
    }catch(const std::exception&e){std::cerr<<e.what()<<"\n";return 1;}
}
