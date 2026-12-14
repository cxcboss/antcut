#include "core/sourceunderstandingslice.h"
#include <QTemporaryDir>
#include <QDebug>
#include <cstdlib>
namespace Slice=SourceUnderstandingSlice;
namespace SU=SourceUnderstanding;
namespace {
void check(bool yes,const char*why){if(!yes){qCritical()<<why;std::exit(1);}}
QJsonObject range(qint64 a,qint64 b){return {{"startMs",a},{"endMs",b}};}
QJsonObject profile(){
    const QString a(64,'a');
    return {{"version",1},{"decoderFingerprint",a},{"samplingFingerprint",a},{"visualFingerprint",a},
        {"asrFingerprint",a},{"asrParamsFingerprint",a},{"diarizerFingerprint",a},{"resampleFingerprint",a},{"streamDescriptorFingerprint",a},
        {"videoStream",0},{"audioStream",1},{"videoStartOffsetMs",0},{"audioStartOffsetMs",0},
        {"videoTimebaseNumerator",1},{"videoTimebaseDenominator",1000},
        {"audioTimebaseNumerator",1},{"audioTimebaseDenominator",48000}};
}
QJsonObject frame(int a,int b,int at,QString word,QChar identity,QString event="action",bool uncertain=false){
    return {{"startMs",a},{"endMs",b},{"sampleMs",at},{"visualProvider","vendor-model-hidden"},
        {"visualObservation",QJsonObject{{"frameId",QString("privateFrame_%1").arg(at)},
            {"scene",word},{"events",QJsonArray{event}},{"visibleText",QJsonArray{
                QJsonObject{{"text",word},{"role","caption"},{"box",QJsonArray{1,2,10,20}},{"uncertain",uncertain}}}}}},
        {"visualSampleIdentity",QJsonObject{{"jpegSha256",QString(64,identity)},{"timestamp",QJsonObject{
            {"status","exact"},{"pts",at},{"timeBaseNumerator",1},{"timeBaseDenominator",1000},{"epoch",0}}}}}};
}
QJsonObject cue(int a,int b,QString word,bool uncertain=false){
    return {{"startMs",a},{"endMs",b},{"text",word},{"origin","local_asr"},{"uncertain",uncertain}};
}
QJsonObject level(int a,int b){return {{"startMs",a},{"endMs",b},{"rmsDbfs",-24},{"peakDbfs",-8}};}
QJsonObject speaker(int a,int b,QString label="estimated-speaker-private"){return {{"startMs",a},{"endMs",b},{"speaker",label}};}
QJsonObject raw(QJsonArray frames,QJsonArray cues={},QJsonArray levels={},QJsonArray speakers={}){
    return {{"visualEvidenceVersion",1},{"path","/tmp/private_sample_source.mov"},{"fileName","private_sample_source.mov"},
        {"segments",frames},{"audio",QJsonObject{{"status","transcribed"},{"speakerStatus","estimated"},
            {"speech",cues},{"levels",levels},{"speakers",speakers}}}};
}
QString put(Store&db,SU::Grant&g,const QJsonObject&r,int a,int b){
    const auto ref=SourceAnalysis::save(db,g.digest,{range(a,b)},r,"fixture-private-index","fixture-stamp",false);
    g.currentRawRefs.insert(ref);
    check(!SU::publish(db,g,ref,range(a,b)).isEmpty(),"actual Store fixture publish");
    return ref;
}
QJsonObject row(const QJsonObject&r,const char*kind,int i=0){return r[kind].toArray().at(i).toObject();}
QJsonObject query(Store&db,const SU::Grant&g,QJsonArray ranges){
    return Slice::query(db,g,{Slice::Mode::Range,ranges});
}
QByteArray serialized(const QJsonObject&r){return QJsonDocument(r).toJson(QJsonDocument::Compact);}
void noPrivate(const QJsonObject&r,const QString&id,const QString&ref,const QString&digest){
    const auto bytes=serialized(r);
    for(const auto&s:{QByteArray("vendor-model-hidden"),QByteArray("privateFrame_"),QByteArray("rawRef"),
        QByteArray("private_sample_source"),QByteArray("chunk"),QByteArray("jpegSha256"),QByteArray("estimated-speaker-private"),
        id.toUtf8(),ref.toUtf8(),digest.toUtf8()})
        check(!bytes.contains(s),"private identity never serialized");
}
}
int main(){
    QTemporaryDir dir;check(dir.isValid(),"temporary database");
    bool fresh=true;
    const QString digest(64,'d');
    SU::Grant full{"fixture-project","fixture-owner","fixture-asset",digest,profile(),
        {range(0,20000)},{},[&]{return fresh;}};
    QString ref1,ref2,id1;
    {
        Store db(dir.path());
        // Distinct matching frames, repeated identical JPEG identity,
        // conflicting caption, hidden out-of-scope data and independently
        // scoped speech/metric/speaker intervals in the same broad chunk.
        const auto first=raw({frame(0,1000,500,"hidden-alpha",'b'),
            frame(1000,1500,1000,"milk",'c'),frame(1500,2500,2000,"milk",'e'),
            frame(3500,4000,3700,"hidden-beta",'b'),
            frame(4000,5000,4200,"held",'f'),frame(5000,6000,5200,"held",'f'),
            frame(6000,7000,6000,"tea",'1'),frame(7000,7600,7500,"other caption",'2'),
            frame(7600,8000,7700,"tea",'3'),frame(8000,10000,8000,"hidden-gamma",'4')},
            {cue(0,1000,"hidden-speech"),cue(1000,3000,"milk"),cue(4000,6000,"held"),
                cue(6000,8000,"tea"),cue(9000,10000,"hidden-tail")},
            {level(1100,2900),level(2500,4000),level(6200,7900),level(8000,9000)},
            {speaker(1200,2800),speaker(6200,7800),speaker(8100,8500)});
        ref1=put(db,full,first,0,10000);
        id1=db.get(SU::indexSpace,SU::indexKey(full))["chunks"].toArray().first().toObject()["id"].toString();
        const auto second=raw({frame(12000,14000,13000,"second-source-range",'5')},
            {cue(12000,14000,"second words",true)});
        ref2=put(db,full,second,12000,14000);
        auto narrow=full;narrow.allowedRanges={range(1000,3500),range(6000,8000)};
        const auto sliced=query(db,narrow,{range(0,20000)});
        check(sliced["status"]=="observations_only"&&sliced["requestedRanges"]==narrow.allowedRanges&&sliced["scopeRestricted"]==true,
            "broad immutable source chunk can answer only narrow authorized intersections");
        check(sliced["frames"].toArray().size()==5&&row(sliced,"frames",0)["sampleMs"]==1000&&
            row(sliced,"frames",4)["sampleMs"]==7700&&row(sliced,"frames",4)["id"]==4,
            "half-open point projection, chronological compact aliases including no hidden count");
        check(sliced["speech"].toArray().size()==2&&row(sliced,"speech",0)["id"]==0&&row(sliced,"speech",1)["id"]==1,
            "only complete authorized cues survive");
        check(sliced["metrics"].toArray().size()==2&&row(sliced,"metrics")["startMs"]==1100&&
            row(sliced,"metrics")["endMs"]==2900&&row(sliced,"metrics")["rmsDbfs"]==-24,
            "aggregate RMS row remains exact, never clipped across boundary");
        check(sliced["speakers"].toArray().size()==2&&row(sliced,"speakers",0)["speaker"]==0&&
            row(sliced,"speakers",1)["speaker"]==0,"opaque per-query local speaker aliases");
        check(sliced["links"].toArray().size()==2&&row(sliced,"links",0)["relation"]=="duplicate_candidate"&&
            row(sliced,"links",1)["relation"]=="review_only"&&row(sliced,"links",1)["speech"]==1&&
            row(sliced,"links",1)["reviewSamples"].toArray().first().toObject()["frame"]==3&&
            row(sliced,"links",0)["action"]=="review_no_automatic_edit",
            "exact full relation preserved with compact visible-frame ids");
        check(!serialized(sliced).contains("hidden-")&&!serialized(sliced).contains("second-source-range")&&
            !serialized(sliced).contains("audioStatus")&&sliced["unsampledTime"]=="unknown",
            "no hidden observation, full-chunk audio status, or continuous coverage claim");
        noPrivate(sliced,id1,ref1,digest);

        auto held=query(db,full,{range(4000,6000)});
        check(held["links"].toArray().size()==1&&row(held,"links")["relation"]=="review_only",
            "identical held image never treated as independent caption proof");
        const auto search=Slice::query(db,narrow,{Slice::Mode::Search,{range(6000,8000)},-1,"tea"});
        check(search["frames"].toArray().size()==2&&search["speech"].toArray().size()==1&&search["links"].toArray().isEmpty(),
            "search hides conflict, must omit relation rather than promote it");
        check(!serialized(search).contains("other caption"),"only lexical query rows delivered");
        check(query(db,narrow,{range(3500,6000)})["status"]=="unavailable","entirely outside owner grant produces no data");
        check(query(db,narrow,{range(1000,3000),range(2000,4000)})["status"]=="unavailable","overlapping request intervals rejected");
        const auto partly=query(db,narrow,{range(500,2200),range(6000,7000),range(9000,9500)});
        check(partly["scopeRestricted"]==true&&partly["requestedRanges"]==QJsonArray{range(1000,2200),range(6000,7000)}&&
            !serialized(partly).contains("hidden-"),"disjoint partially clipped query honestly marks restricted coverage");
        const auto wholly=query(db,narrow,{range(1000,2500),range(6200,7900)});
        check(wholly["scopeRestricted"]==false&&wholly["requestedRanges"]==QJsonArray{range(1000,2500),range(6200,7900)},
            "wholly authorized disjoint ranges are not falsely marked restricted");
        const auto strict=query(db,narrow,{range(1500,2200)});
        check(strict["frames"].toArray().size()==1&&row(strict,"frames")["sampleMs"]==2000&&
            strict["speech"].toArray().isEmpty()&&strict["metrics"].toArray().isEmpty(),
            "partially requested authorized interval does not reveal cue or metric outside request");
        auto absent=query(db,full,{range(10000,12000)});
        check(absent["status"]=="unknown"&&absent["speechCoverage"]=="no_cues_or_unavailable"&&
            absent["visualCoverage"]=="no_samples_or_unavailable","no observations is not silence");
        const auto boundary=query(db,full,{range(7999,8000)});
        check(boundary["frames"].toArray().isEmpty(),"right edge point excluded");
        check(query(db,full,{range(8000,8001)})["frames"].toArray().size()==1,"left edge point included");
        const auto point=Slice::query(db,narrow,{Slice::Mode::Point,{range(2000,2001)},2000});
        check(point["frames"].toArray().size()==1&&point["speech"].toArray().isEmpty()&&
            point["metrics"].toArray().isEmpty()&&point["speakers"].toArray().isEmpty(),"point defaults to one millisecond");
        const auto withContext=Slice::query(db,narrow,{Slice::Mode::Point,{range(2000,2001)},2000,{},5,
            {range(1000,3000)}});
        check(withContext["source"]==5&&row(withContext,"speech")["text"]=="milk"&&
            row(withContext,"speech")["timingInterpretation"]=="intersecting_cue_not_word_at_exact_ms"&&
            withContext["links"].toArray().isEmpty()&&withContext["metrics"].toArray().isEmpty()&&
            withContext["frames"].toArray().size()==1,"explicit authorized context broadens only complete intersecting speech");
        check(Slice::query(db,narrow,{Slice::Mode::Point,{range(2000,2001)},2000,{},0,
            {range(0,3000)}})["status"]=="unavailable","point context cannot widen grant");
        const auto near=Slice::query(db,narrow,{Slice::Mode::NearestVisual,{range(1000,3000)},1500});
        check(near["nearestVisual"].toObject()["sampleMs"]==1000&&near["nearestVisual"].toObject()["distanceMs"]==500&&
            near["nearestVisual"].toObject()["coverage"]=="nearest_sample_not_continuous"&&
            near["speech"].toArray().isEmpty()&&near["frames"].toArray().isEmpty(),
            "nearest window selects earlier tied actual frame, no other evidence or continuous claim");
        check(Slice::query(db,narrow,{Slice::Mode::NearestVisual,{range(500,3000)},1500})["status"]=="unavailable",
            "nearest window requires whole window in grant");
        check(Slice::query(db,narrow,{Slice::Mode::NearestVisual,{range(3000,3500)},3200})["status"]=="unknown",
            "nearest never chooses outside explicit window");

        // Same bytes not sufficient for a newly selected project/owner/asset.
        auto peer=full;peer.project="other-project";peer.owner="other-owner";peer.asset="other-asset";
        peer.currentRawRefs.clear();
        check(query(db,peer,{range(1000,3000)})["status"]=="unknown","peer lacks current receipt authority");
        peer.currentRawRefs={ref1};peer.current=[](){return false;};
        check(query(db,peer,{range(1000,3000)})["status"]=="unavailable","current host authority required even if rawRef known");
        auto stale=full;stale.currentRawRefs={ref2};
        check(query(db,stale,{range(1000,3000)})["status"]=="unknown","stale raw receipt excluded");
        check(query(db,stale,{range(12000,14000)})["speech"].toArray().first().toObject()["uncertain"]==true,
            "ASR estimate uncertainty carried verbatim");
        auto changed=full;changed.profile["audioTimebaseDenominator"]=44100;
        check(query(db,changed,{range(1000,3000)})["status"]=="unknown","changed runtime profile does not borrow old data");
        fresh=false;check(query(db,full,{range(1000,3000)})["status"]=="unavailable","stale actual source/owner rejected");
        fresh=true;int calls=0;auto late=full;late.current=[&]{return ++calls<2;};
        check(query(db,late,{range(1000,3000)})["status"]=="unavailable","authority changed during query, no reply data");

        const auto originalIndex=db.get(SU::indexSpace,SU::indexKey(full));
        const auto originalChunk=db.get(SU::chunkSpace,id1);
        const auto originalRaw=db.get(SourceAnalysis::dataSpace,ref1);
        // Tamper immutable raw, including forged literal.
        auto badRaw=originalRaw;badRaw["path"]="/tmp/forged.mov";db.put(SourceAnalysis::dataSpace,ref1,badRaw);
        check(query(db,full,{range(1000,3000)})["status"]=="unavailable","raw hash mismatch");
        db.put(SourceAnalysis::dataSpace,ref1,originalRaw);

        // A self-consistent forged compact hash/index pointing to true raw
        // must still fail independent raw reconstruction.
        auto forged=originalChunk;auto fusion=forged["fusion"].toObject();auto frames=fusion["frames"].toArray();
        auto f=frames[1].toObject();f["scene"]="forged claim";frames[1]=f;fusion["frames"]=frames;forged["fusion"]=fusion;
        const auto forgedId=SU::hash(forged);db.put(SU::chunkSpace,forgedId,forged);
        auto badIndex=originalIndex;auto rows=badIndex["chunks"].toArray();auto item=rows[0].toObject();item["id"]=forgedId;rows[0]=item;
        badIndex["chunks"]=rows;db.put(SU::indexSpace,SU::indexKey(full),badIndex);
        check(query(db,full,{range(1000,3000)})["status"]=="unavailable","forged index+chunk hash cannot fabricate evidence from valid raw");
        db.put(SU::indexSpace,SU::indexKey(full),originalIndex);

        // Same range gets refreshed to another immutable version; granting
        // both creates ambiguity in that range, not a last-writer-wins rule.
        const auto newer=raw({frame(0,10000,2000,"new observation",'6')});
        const auto replacement=put(db,full,newer,0,10000);
        check(query(db,full,{range(1000,3000)})["status"]=="unavailable","overlap current raw versions rejected");
        check(query(db,full,{range(12000,14000)})["status"]=="observations_only",
            "unrelated overlaps cannot block disjoint authorized range");
        auto refreshed=full;refreshed.currentRawRefs={replacement,ref2};
        check(row(query(db,refreshed,{range(1000,3000)}),"frames")["scene"]=="new observation",
            "host explicitly authorizes exactly one current immutable raw receipt");
        db.put(SU::indexSpace,SU::indexKey(full),originalIndex);
        full.currentRawRefs={ref1,ref2};
        // Raw receipt and compact storage may be valid structurally but
        // exact PTS must still agree with its actual sample millisecond.
        auto badFrame=frame(16000,18000,17000,"bad timing",'7');
        auto identity=badFrame["visualSampleIdentity"].toObject();
        auto stamp=identity["timestamp"].toObject();stamp["pts"]=17001;
        identity["timestamp"]=stamp;badFrame["visualSampleIdentity"]=identity;
        const auto timingRef=put(db,full,raw({badFrame}),16000,18000);
        check(query(db,full,{range(17000,17001)})["status"]=="unavailable","mismatched real-time stamp is not used");
        db.put(SU::indexSpace,SU::indexKey(full),originalIndex);
        full.currentRawRefs.remove(timingRef);
        auto legacyFrame=frame(16000,18000,17000,"legacy no identity",'7');
        legacyFrame.remove("visualSampleIdentity");
        const auto legacyRef=put(db,full,raw({legacyFrame}),16000,18000);
        check(query(db,full,{range(17000,17001)})["status"]=="unavailable",
            "v1 legacy observation without decoded sample identity is not upgraded");
        db.put(SU::indexSpace,SU::indexKey(full),originalIndex);
        full.currentRawRefs.remove(legacyRef);
        const auto pathRef=put(db,full,raw({frame(16000,18000,17000,"/Users/example/hidden.mov",'7')}),16000,18000);
        check(query(db,full,{range(17000,17001)})["status"]=="unavailable","private-shaped payload suppressed");
        db.put(SU::indexSpace,SU::indexKey(full),originalIndex);
        full.currentRawRefs.remove(pathRef);
        check(db.get(SourceAnalysis::dataSpace,ref1)==originalRaw&&db.get(SU::chunkSpace,id1)==originalChunk,
            "read-only projection never mutates source records");
    }
    {
        Store reopened(dir.path(),Store::Access::ReadOnly);
        const auto cold=query(reopened,full,{range(12000,14000)});
        check(cold["status"]=="observations_only"&&row(cold,"speech")["text"]=="second words"&&
            row(cold,"speech")["status"]=="estimate_not_verified","cold read-only Store preserves query semantics");
    }
    qInfo()<<"SOURCE_UNDERSTANDING_SLICE_PILOT passed";
    return 0;
}
