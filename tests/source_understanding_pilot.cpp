#include "core/sourceunderstanding.h"
#include <QTemporaryDir>
#include <QDebug>
#include <cstdlib>
using namespace SourceUnderstanding;
namespace {
void check(bool yes,const char*why){if(!yes){qCritical()<<why;std::exit(1);}}
QJsonObject range(int a,int b){return {{"startMs",a},{"endMs",b}};}
QJsonObject profile(){
    const QString a(64,'a');
    return {{"version",1},{"decoderFingerprint",a},{"samplingFingerprint",a},{"visualFingerprint",a},
        {"asrFingerprint",a},{"asrParamsFingerprint",a},{"diarizerFingerprint",a},{"resampleFingerprint",a},{"streamDescriptorFingerprint",a},
        {"videoStream",0},{"audioStream",1},{"videoStartOffsetMs",0},{"audioStartOffsetMs",0},
        {"videoTimebaseNumerator",1},{"videoTimebaseDenominator",1000},
        {"audioTimebaseNumerator",1},{"audioTimebaseDenominator",48000}};
}
QJsonObject raw(int a,int b,int sample,QString text,QString event="pours milk"){
    const QJsonObject visible{{"text",text},{"role","caption"},{"box",QJsonArray{10,20,90,40}},{"uncertain",false}};
    const QJsonObject observation{{"frameId","hiddenFrame"},{"scene","coffee cup"},
        {"events",QJsonArray{event,"serves drink"}},{"visibleText",QJsonArray{visible}}};
    const QJsonObject frame{{"startMs",a},{"endMs",b},{"sampleMs",sample},
        {"visualProvider","vendor-model-private"},{"visualObservation",observation}};
    const QJsonObject cue{{"startMs",a},{"endMs",b},{"text",text},{"origin","local_asr"},{"uncertain",false}};
    const QJsonObject metric{{"startMs",a},{"endMs",b},{"rmsDbfs",-18},{"peakDbfs",-4}};
    const QJsonObject speaker{{"startMs",a},{"endMs",b},{"speaker","1-1"}};
    const QJsonObject audio{{"status","transcribed"},{"speakerStatus","estimated"},
        {"speech",QJsonArray{cue}},{"levels",QJsonArray{metric}},{"speakers",QJsonArray{speaker}}};
    return {{"visualEvidenceVersion",1},{"path","/private/should-never-project.mov"},
        {"segments",QJsonArray{frame}},{"audio",audio}};
}
}
int main(){
    QTemporaryDir folder;check(folder.isValid(),"temporary database");
    bool fresh=true;QString id,ref1,ref2;const QString digest(64,'d');
    Grant g{"proj","owner","asset",digest,profile(),QJsonArray{range(0,15000)}, {}, [&]{return fresh;}};
    {
        Store db(folder.path());
        const auto first=raw(0,5000,1000,"milk ¥15"),second=raw(10000,15000,12000,"tea","pours tea");
        ref1=SourceAnalysis::save(db,digest,{range(0,5000)},first,"private-a","signature",true);
        ref2=SourceAnalysis::save(db,digest,{range(10000,15000)},second,"private-b","signature",true);
        g.currentRawRefs={ref1,ref2};
        id=publish(db,g,ref1,range(0,5000));
        check(!id.isEmpty()&&!publish(db,g,ref2,range(10000,15000)).isEmpty(),"two chunks stored");
        auto point=query(db,g,{Mode::Point,2000,0,{}});
        check(point["nearestVisual"].toObject()["distanceMs"].toInt()==1000,"nearest sample actual distance");
        check(point["nearestVisual"].toObject()["coverage"]=="nearest_sample_not_continuous","point does not invent frame");
        check(point["speech"].toArray().size()==1&&point["metrics"].toArray().size()==1&&point["speakers"].toArray().size()==1,"actual audio intersection");
        check(query(db,g,{Mode::Point,5000,0,{}})["status"]=="unknown","half-open boundary gap");
        check(query(db,g,{Mode::Point,7500,0,{}})["status"]=="unknown","unsampled chunk gap");
        const auto milk=query(db,g,{Mode::Search,0,15000,"milk"});
        check(milk["frames"].toArray().size()==1&&milk["speech"].toArray().size()==1&&
            milk["frames"].toArray().first().toObject()["sampleMs"]==1000,"speech/event/visual text lexical");
        const auto eventOnly=query(db,g,{Mode::Search,0,15000,"serves drink"});
        check(eventOnly["frames"].toArray().size()==2&&eventOnly["speech"].toArray().isEmpty(),"exact shared event across independent observed chunks");
        check(query(db,g,{Mode::Search,0,15000,"1-1"})["speakers"].toArray().size()==2,"speaker lexical");
        check(query(db,g,{Mode::Search,0,15000,"missing"})["speech"].toArray().isEmpty(),"no invented match");
        auto mismatched=g;mismatched.profile["audioTimebaseDenominator"]=44100;
        check(query(db,mismatched,{Mode::Point,1000,0,{}})["status"]=="unknown","profile mismatch");
        auto unauthorized=g;unauthorized.asset="ungranted-other-asset";unauthorized.currentRawRefs.clear();
        check(query(db,unauthorized,{Mode::Point,1000,0,{}})["status"]=="unknown","new source requires fresh authorization");
        auto freshOther=g;freshOther.owner="second-owner";freshOther.project="fresh-project";freshOther.asset="authorized-same-bytes";
        check(query(db,freshOther,{Mode::Point,1000,0,{}})["status"]=="observations_only","same digest/profile/raw reused after fresh authorization");
        auto narrow=query(db,g,{Mode::Range,1000,2000,{}});
        check(narrow["speech"].toArray().isEmpty()&&narrow["partialCuesOmitted"].toBool(),"narrow range does not leak full cue literal");
        const auto pc=point["speech"].toArray().first().toObject();
        check(pc["text"]=="milk ¥15"&&pc["startMs"].toInt()==0&&pc["endMs"].toInt()==5000&&
            pc["overlapsPoint"].toBool()&&pc["timingInterpretation"]=="intersecting_cue_not_word_at_exact_ms",
            "authorized point returns actual intersecting cue and honest timing");
        auto tinyGrant=g;tinyGrant.allowedRanges={range(1000,2000)};
        const auto tinyPoint=query(db,tinyGrant,{Mode::Point,1500,0,{}});
        check(tinyPoint["speech"].toArray().isEmpty()&&!QJsonDocument(tinyPoint).toJson().contains("milk"),"narrow grant cannot disclose whole cue");
        check(query(db,g,{Mode::Search,1000,2000,"milk"})["speech"].toArray().isEmpty(),"narrow lexical search cannot disclose whole cue");
        auto scope=g;scope.allowedRanges={range(10000,15000)};
        check(query(db,scope,{Mode::Point,1000,0,{}})["status"]=="unavailable","outside owner grant");
        auto stale=g;stale.currentRawRefs={ref2};
        check(query(db,stale,{Mode::Point,1000,0,{}})["status"]=="unknown","old raw ref excluded");
        fresh=false;
        check(query(db,g,{Mode::Point,1000,0,{}})["status"]=="unavailable"&&publish(db,g,ref1,range(0,5000)).isEmpty(),"stale/cancelled grant");
        fresh=true;
        const auto rendered=QJsonDocument(query(db,g,{Mode::Range,0,15000,{}})).toJson();
        check(!rendered.contains("private")&&!rendered.contains(digest.toUtf8())&&!rendered.contains(id.toUtf8()),"no private raw identifiers");
        check(!appendHypothesis(db,g,id,"speech",0,"Possible topic: milk").isEmpty(),"separate derived hypothesis");
        check(appendHypothesis(db,g,id,"speech",100,"wrong reference").isEmpty(),"invalid reference rejected");
        check(db.get(SourceAnalysis::dataSpace,ref1)==first,"raw immutable");
        auto audioProfile=profile();audioProfile["videoStream"]=QJsonValue::Null;
        audioProfile["videoStartOffsetMs"]=QJsonValue::Null;
        audioProfile["videoTimebaseNumerator"]=QJsonValue::Null;audioProfile["videoTimebaseDenominator"]=QJsonValue::Null;
        auto audioRaw=first;audioRaw.remove("segments");audioRaw.remove("visualEvidenceVersion");
        auto audioGrant=g;audioGrant.profile=audioProfile;
        const auto audioRef=SourceAnalysis::save(db,digest,{range(0,5000)},audioRaw,"private-audio","signature",false);
        audioGrant.currentRawRefs={audioRef};
        check(!publish(db,audioGrant,audioRef,range(0,5000)).isEmpty(),"audio-only stored");
        auto ap=query(db,audioGrant,{Mode::Range,0,5000,{}});
        check(ap["frames"].toArray().isEmpty()&&ap["speech"].toArray().size()==1&&
            ap["analyzedChunkIntersections"].toArray().first().toObject()["visualCoverage"]=="no_samples_or_unavailable","audio-only does not invent frames");
        auto videoProfile=profile();videoProfile["audioStream"]=QJsonValue::Null;
        videoProfile["audioStartOffsetMs"]=QJsonValue::Null;
        videoProfile["audioTimebaseNumerator"]=QJsonValue::Null;videoProfile["audioTimebaseDenominator"]=QJsonValue::Null;
        auto videoRaw=first;videoRaw.remove("audio");
        auto videoGrant=g;videoGrant.profile=videoProfile;
        const auto videoRef=SourceAnalysis::save(db,digest,{range(0,5000)},videoRaw,"private-video","signature",false);
        videoGrant.currentRawRefs={videoRef};
        check(!publish(db,videoGrant,videoRef,range(0,5000)).isEmpty(),"video-only stored");
        const auto vp=query(db,videoGrant,{Mode::Range,0,5000,{}});
        check(vp["frames"].toArray().size()==1&&vp["speech"].toArray().isEmpty()&&vp["metrics"].toArray().isEmpty(),
            "video-only does not invent sound");

        const auto replacement=SourceAnalysis::save(db,digest,{range(0,5000)},raw(0,5000,1500,"replacement"),
            "private-new","signature",false);
        const auto before=db.get(indexSpace,indexKey(g));const auto count=db.count(chunkSpace);
        int calls=0;auto rollback=g;rollback.currentRawRefs.insert(replacement);rollback.current=[&]{return ++calls<3;};
        bool failed=false;
        try{publish(db,rollback,replacement,range(0,5000));}catch(const StoreError&){failed=true;}
        check(failed&&db.get(indexSpace,indexKey(g))==before&&db.count(chunkSpace)==count&&
            db.get(chunkSpace,id)["rawRef"]==ref1,"transaction rollback after final freshness check");
    }
    {
        Store reopened(folder.path());
        check(query(reopened,g,{Mode::Point,12000,0,{}})["speech"].toArray().size()==1,"cold durable reopen");
    }
    return 0;
}
