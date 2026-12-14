// Pure contract fixture. Synthetic metadata/grids/AudioTiming-shaped rows
// test arithmetic, authorization and unknown handling only. This is NOT a
// real FFmpeg/PTS/PCM/ASR or Windows runtime test.
#include "core/sourcemetricsprobe.h"
#include <QCoreApplication>
#include <iostream>
#include <stdexcept>
using namespace SourceMetricsProbe;
namespace {
void check(bool v,const char *what){if(!v)throw std::runtime_error(what);}
QString dig(char c){return QString(64,QLatin1Char(c));}
QJsonObject row(qint64 index,const QString &kind,qint64 denominator,qint64 duration) {
    QJsonObject o{{"index",index},{"type",kind},{"demuxTypeOrdinal",0},
        {"timeBase",QJsonObject{{"numerator",1},{"denominator",denominator}}},
        {"startPts",0},{"startOffsetMs",0},{"startPtsMicrosFloor",0},{"startTimeReportedMicros",0},
        {"durationPts",duration},{"durationStatus","reported_pts"},
        {"offsetProvenance","stream_start_pts_minus_reported_format_origin_floor_ms"}};
    if(kind=="video"){o["width"]=320;o["height"]=180;o["attachedPicture"]=false;}
    return o;
}
QJsonObject report() {
    const auto v=row(1,"video",90000,540000),a=row(0,"audio",48000,288000);
    return {{"version",1},{"status","metadata_observed"},{"hostFreshnessObserved",true},
        {"sourceSha256",dig('a')},{"probeFingerprint",dig('b')},{"formatOriginMicros",0},
        {"formatDurationMicros",6000000},{"durationProvenance","ffprobe_container_reported"},
        {"streams",QJsonArray{a,v}},
        {"video",QJsonObject{{"status","confirmed_selection_metadata"},{"stream",v},{"selectionKind","absolute_index"}}},
        {"audio",QJsonObject{{"status","confirmed_selection_metadata"},{"stream",a},{"selectionKind","absolute_index"}}}};
}
QJsonObject profile(const QJsonObject &r) {
    QJsonObject p{{"version",1},{"decoderFingerprint",dig('c')},{"samplingFingerprint",dig('d')},
        {"visualFingerprint",dig('e')},{"asrFingerprint",dig('f')},{"asrParamsFingerprint",dig('0')},
        {"diarizerFingerprint",dig('1')},{"resampleFingerprint",dig('2')},
        {"streamDescriptorFingerprint",fingerprint(QJsonObject{{"schema",1},{"probe",r["probeFingerprint"]},
            {"formatOriginMicros",r["formatOriginMicros"]},{"formatDurationMicros",r["formatDurationMicros"]},
            {"video",r["video"]},{"audio",r["audio"]}})}};
    for(const auto &kind:{QString("video"),QString("audio")}) {
        const auto x=r[kind].toObject()["stream"].toObject(),tb=x["timeBase"].toObject();
        p[kind+"Stream"]=x["index"];p[kind+"TimebaseNumerator"]=tb["numerator"];
        p[kind+"TimebaseDenominator"]=tb["denominator"];p[kind+"StartOffsetMs"]=x["startOffsetMs"];
    }
    return p;
}
QJsonObject span(qint64 a,qint64 b){return {{"startMs",a},{"endMs",b}};}
QJsonArray ranges(){return {span(0,1000),span(2000,3000)};}
QJsonObject videoReceipt(const QJsonObject &p,int n){return {{"binding",p},{"status","decoded_points"},
    {"ptsProvenance","preserved_source_pts"},{"actualFrameCount",n}};}
QJsonObject audioReceipt(const QJsonObject &p){return {{"binding",p},{"status","qualified_existing_audio_receipt"}};}
Guard ok(){return {[]{return true;},[]{return false;}};}
Frame frame(qint64 pts,int code,const QString &range="full"){
    return {pts,gridW,gridH,range,QByteArray(gridPixels,char(code))};
}
Frame pattern(qint64 pts,bool flipped) {
    auto f=frame(pts,0);
    for(int y=0;y<gridH;++y)for(int x=0;x<gridW;++x)
        f.luma[y*gridW+x]=char(((x+y+int(flipped))%2)?200:40);
    return f;
}
QJsonObject sample(const QJsonObject &o,int index){return o["samples"].toArray().at(index).toObject();}
QJsonObject level(qint64 a,qint64 b,double rms,double peak){
    return {{"startMs",a},{"endMs",b},{"rmsDbfs",rms},{"peakDbfs",peak}};
}
}
int main(int argc,char**argv){
    QCoreApplication app(argc,argv);
    try {
        const auto r=report(),p=profile(r);
        const auto v=makePlan(Modality::Video,r,p,dig('a'),ranges());
        const auto a=makePlan(Modality::Audio,r,p,dig('a'),ranges());
        check(!v.isEmpty()&&!a.isEmpty(),"trusted profile shape and ranges");
        check(v["streamIndex"]==1&&a["streamIndex"]==0,"actual absolute chosen stream, not assumed index0");
        check(v["gridWidth"]==gridW&&a["gridWidth"].isNull(),"separate modality bindings");
        check(makePlan(Modality::Video,r,p,dig('4'),ranges()).isEmpty(),"foreign digest refused");
        auto bad=p;bad["streamDescriptorFingerprint"]=dig('4');
        check(makePlan(Modality::Video,r,bad,dig('a'),ranges()).isEmpty(),"descriptor mismatch refused");
        auto unknown=r;unknown["formatOriginMicros"]=QJsonValue(QJsonValue::Null);
        check(makePlan(Modality::Video,unknown,profile(unknown),dig('a'),ranges()).isEmpty(),"unknown origin is not zero");
        auto nonzero=r;nonzero["formatOriginMicros"]=1000;
        check(makePlan(Modality::Video,nonzero,profile(nonzero),dig('a'),ranges()).isEmpty(),"nonzero origin unsupported");
        auto multi=r;auto streams=multi["streams"].toArray();streams.append(row(2,"video",90000,540000));multi["streams"]=streams;
        check(makePlan(Modality::Video,multi,profile(multi),dig('a'),ranges()).isEmpty(),"ambiguous video count refused");
        auto duplicateIndex=r;auto dup=duplicateIndex["streams"].toArray();auto repeated=dup[0].toObject();
        repeated["index"]=1;dup[0]=repeated;duplicateIndex["streams"]=dup;
        check(makePlan(Modality::Video,duplicateIndex,profile(duplicateIndex),dig('a'),ranges()).isEmpty(),"duplicate absolute index refused");
        auto cover=r;auto pick=cover["video"].toObject();auto coverRow=pick["stream"].toObject();
        coverRow["attachedPicture"]=true;pick["stream"]=coverRow;cover["video"]=pick;cover["streams"]=QJsonArray{r["streams"].toArray().at(0),coverRow};
        check(makePlan(Modality::Video,cover,profile(cover),dig('a'),ranges()).isEmpty(),"attached picture refused");
        check(makePlan(Modality::Video,r,p,dig('a'),{span(0,1000),span(999,1200)}).isEmpty(),"overlap scope denied");
        check(makePlan(Modality::Video,r,p,dig('a'),{span(0,6001)}).isEmpty(),"container/stream duration bound");
        auto future=r;auto fChoice=future["video"].toObject();auto fRow=fChoice["stream"].toObject();
        fRow["durationPts"]=qint64(9007199254740991LL);fRow["timeBase"]=QJsonObject{{"numerator",2},{"denominator",90000}};
        fChoice["stream"]=fRow;future["video"]=fChoice;
        future["streams"]=QJsonArray{r["streams"].toArray().at(0),fRow};
        check(makePlan(Modality::Video,future,profile(future),dig('a'),ranges()).isEmpty(),"PTS multiply overflow denied");
        // Actual frame packet shape arithmetic, synthetic decoded-like bytes only.
        QList<Frame> frames{frame(0,16,"limited"),frame(45000,235,"limited"),frame(89999,235,"limited"),
                            frame(180000,0,"unknown"),frame(220000,255,"unknown")};
        const auto result=videoPoints(v,videoReceipt(v,frames.size()),frames,ok());
        check(result["status"]=="sampled_points"&&result["coverage"]=="sample_points_only"&&result["unknownBetweenSamples"]==true,
              "point samples not full interval evidence");
        check(sample(result,0)["normalizedMeanYCode"]==0&&sample(result,1)["normalizedMeanYCode"]==1,
              "limited nominal code normalization");
        auto change=sample(result,1)["difference"].toObject();
        check(change["meanAbsoluteYCodeDifference"]==219&&change["meanCenteredYCodeDifference"]==0,
              "uniform exposure change not spatial motion");
        check(sample(result,2)["sourceTimeFloorMs"]==999&&sample(result,2)["difference"].toObject()["sameSampledGrid"]==true,
              "rational PTS near exclusive end and held grid");
        check(sample(result,3)["comparablePrior"]==false&&sample(result,3)["normalizedMeanYCode"].isNull(),
              "never bridge disjoint authorized ranges or claim unknown normalization");
        check(sample(result,4)["difference"].toObject()["meanAbsoluteYCodeDifference"]==255,
              "raw unknown-domain code difference only");
        QList<Frame> moving{pattern(0,false),pattern(45000,true)};
        const auto moved=videoPoints(v,videoReceipt(v,2),moving,ok());
        check(sample(moved,0)["p10YCode"]==40&&sample(moved,0)["p90YCode"]==200&&sample(moved,0)["contrastProxyYCodes"]==160,
              "actual grid histogram quantiles");
        const auto d=sample(moved,1)["difference"].toObject();
        check(d["histogramHalfL1"]==0&&d["meanYCodeShift"]==0&&d["meanCenteredYCodeDifference"]==160,
              "spatial sampled difference with unchanged histogram");
        auto outside=frames;outside[2].pts=90000;
        check(videoPoints(v,videoReceipt(v,outside.size()),outside,ok())["status"]=="point_outside_authorized_ranges",
              "half-open end exactly excluded");
        outside=frames;outside[2].pts=45000;
        check(videoPoints(v,videoReceipt(v,outside.size()),outside,ok())["status"]=="invalid_or_nonmonotonic_decoded_point",
              "duplicate PTS is not independent observation");
        auto invalid=frames;invalid[0].luma.chop(1);
        check(videoPoints(v,videoReceipt(v,invalid.size()),invalid,ok())["status"]=="invalid_or_nonmonotonic_decoded_point",
              "short/incorrect actual frame bytes rejected");
        auto other=videoReceipt(v,frames.size());other["ptsProvenance"]="estimated_from_fps";
        check(videoPoints(v,other,frames,ok())["status"]=="invalid_producer_receipt","no estimated timestamps");
        check(videoPoints(v,videoReceipt(v,0),{},ok())["status"]=="no_decoded_samples","missing not black");
        QList<Frame> tooMany;
        for(int i=0;i<129;++i)tooMany.append(frame(i,16));
        check(videoPoints(v,videoReceipt(v,tooMany.size()),tooMany,ok())["status"]=="invalid_producer_receipt","sample count bound");
        const auto over=videoPoints(v,videoReceipt(v,1),QList<Frame>{frame(0,0,"limited")},ok());
        check(sample(over,0)["normalizedMeanYCode"].isNull(),"limited out-of-nominal codes not silently clamped");
        const auto longPlan=makePlan(Modality::Video,r,p,dig('a'),{span(0,6000)});
        const auto gap=videoPoints(longPlan,videoReceipt(longPlan,2),{frame(0,0),frame(270000,255)},ok());
        check(sample(gap,1)["comparablePrior"]==false,"large gap cannot assert transition");
        Guard stale;int checks=0;stale.current=[&]{return ++checks<3;};stale.cancelled=[]{return false;};
        const auto stopped=videoPoints(v,videoReceipt(v,frames.size()),frames,stale);
        check(stopped["status"]=="stale_or_cancelled"&&!stopped.contains("samples"),"retired epoch discards whole result");
        const Guard cancelled{[]{return true;},[]{return true;}};
        check(videoPoints(v,videoReceipt(v,frames.size()),frames,cancelled)["status"]=="stale_or_cancelled","cancelled no samples");
        QJsonObject audio{{"status","no_clear_words"},{"levels",QJsonArray{level(0,1000,-24,-21),level(2000,3000,-6,-3)}},
                          {"speech",QJsonArray{QJsonObject{{"text","not a metrics field"}}}}};
        auto levels=audioLevels(a,audioReceipt(a),audio,ok(),[]{return true;});
        check(levels["status"]=="qualified_existing_audio_levels"&&levels["notLufsOrPerceivedLoudness"]==true&&
              levels["tempoNotMeasured"]==true&&!levels.contains("speech"),"reuse only current PCM dBFS rows, no transcript");
        auto partial=audio;partial["levels"]=QJsonArray{level(0,999,-24,-21),level(2000,3000,-6,-3)};
        check(audioLevels(a,audioReceipt(a),partial,ok(),[]{return true;})["status"]=="audio_observation_incomplete","audio gaps denied");
        auto badLevel=audio;badLevel["levels"]=QJsonArray{level(0,1000,-1,-30),level(2000,3000,-6,-3)};
        check(audioLevels(a,audioReceipt(a),badLevel,ok(),[]{return true;})["status"]=="invalid_audio_metric","RMS greater than peak refused");
        auto silent=audio;silent["status"]="silence";
        check(audioLevels(a,audioReceipt(a),silent,ok(),[]{return true;})["status"]=="invalid_audio_metric","silence contradicting real peak rejected");
        silent["levels"]=QJsonArray{level(0,1000,-120,-120),level(2000,3000,-120,-120)};
        check(audioLevels(a,audioReceipt(a),silent,ok(),[]{return true;})["status"]=="qualified_existing_audio_levels","qualified decoded quiet not missing");
        check(audioLevels(a,audioReceipt(a),audio,ok(),[]{return false;})["status"]=="stale_or_unqualified_audio_receipt",
              "actual existing audio receipt required");
        auto missing=audio;missing["status"]="unavailable";
        check(audioLevels(a,audioReceipt(a),missing,ok(),[]{return true;})["status"]=="audio_observation_unavailable",
              "unqualified ASR/audio evidence not guessed silent");
        std::cout<<"PURE source metrics contract: rational PTS, bounded grid, known/unknown code normalization, sampled delta, existing PCM rows, stale/foreign/coverage guards\n";
        return 0;
    }catch(const std::exception &e){std::cerr<<e.what()<<"\n";return 1;}
}
