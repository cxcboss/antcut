#include "core/multimodalevidence.h"
#include <QJsonDocument>
#include <QDebug>
#include <cstdlib>
using namespace MultimodalEvidence;
namespace {
void check(bool x,const char *why){if(!x){qCritical()<<why;std::exit(1);}}
QJsonObject range(int a,int b){return {{"startMs",a},{"endMs",b}};}
QJsonObject text(QString line,QString role="caption",bool uncertain=false){
    return {{"text",line},{"role",role},{"uncertain",uncertain},{"box",QJsonArray{80,700,840,120}}};
}
QJsonObject frame(int at,QString id,QJsonObject row,int a=0,int b=5000){
    return {{"startMs",a},{"endMs",b},{"sampleMs",at},{"visualProvider","private:model"},
        {"path","/private/secret.mp4"},{"visualSampleIdentity",QJsonObject{{"jpegSha256",QString(64,at==600?'a':'b')}}},{"visualObservation",QJsonObject{{"frameId",id},{"scene","shop"},
            {"events",QJsonArray{"person speaks"}},{"visibleText",QJsonArray{row}}}}};
}
QJsonObject cue(QString line,int a=100,int b=4300,bool uncertain=false){
    return {{"startMs",a},{"endMs",b},{"text",line},{"origin","local_asr"},{"uncertain",uncertain}};
}
QJsonObject analysis(QJsonArray frames,QJsonArray cues){
    return {{"visualEvidenceVersion",1},{"segments",frames},{"audio",QJsonObject{{"speech",cues}}},
        {"contentId","opaque-private-full-digest"},{"path","/private/secret.mp4"}};
}
QString relation(QJsonObject result){
    return result["links"].toArray().first().toObject()["relation"].toString();
}
}
int main(){
    const QJsonArray scope{range(0,5000)};
    const auto a=frame(600,"frame-private-1",text("¥15.00"));
    const auto b=frame(1400,"frame-private-2",text("¥15.00"));
    const QJsonArray speech{cue("¥15.00")};
    auto result=build(analysis({a,b},speech),scope,7);
    check(relation(result)=="duplicate_candidate","exact close caption candidate");
    check(result["recommendationsOnly"].toBool(),"only recommendations");
    check(result["links"].toArray().first().toObject()["action"]=="review_no_automatic_edit","no delete/skip");
    check(result["unsampledTime"]=="unknown","no inferred continuous coverage");
    const auto projected=QJsonDocument(result).toJson();
    check(!projected.contains("private")&&!projected.contains("secret")&&!projected.contains("digest"),"raw metadata not exposed");
    check(relation(build(analysis({a},speech),scope,7))=="review_only","single point");
    auto held=b;held["visualSampleIdentity"]=a["visualSampleIdentity"];
    check(relation(build(analysis({a,held},speech),scope,7))=="review_only","same held JPEG digest");
    auto missing=b;missing.remove("visualSampleIdentity");
    check(relation(build(analysis({a,missing},speech),scope,7))=="review_only","missing decoded digest");
    auto unknown=b;auto unknownObservation=unknown["visualObservation"].toObject();unknownObservation["scene"]="";
    unknown["visualObservation"]=unknownObservation;
    check(relation(build(analysis({a,unknown},speech),scope,7))=="review_only","unknown scene accepted but not independently promoted");
    auto leaked=frame(1400,"private-id",text("/private/secret.mp4"));
    check(build(analysis({a,leaked},speech),scope,7)["status"]=="unavailable","private path echoed as text refused");
    auto audioOnly=analysis({},speech);audioOnly.remove("visualEvidenceVersion");audioOnly.remove("segments");
    check(build(audioOnly,scope,7)["visualCoverage"]=="no_samples_or_unavailable","audio-only");

    auto visualOnly=analysis({a,b},{});visualOnly.remove("audio");
    check(build(visualOnly,scope,7)["speechCoverage"]=="no_cues_or_unavailable","visual-only source not speech");
    check(build(analysis({a,a},speech),scope,7)["status"]=="unavailable","duplicate id and sample");
    check(build(analysis({a,frame(1400,"frame-private-1",text("¥15.00"))},speech),scope,7)["status"]=="unavailable","repeated frame id");
    check(relation(build(analysis({a,frame(4000,"far",text("¥15.00"))},speech),scope,7))=="review_only","gap");
    check(relation(build(analysis({a,b,frame(2000,"conflict",text("¥150.00"))},speech),scope,7))=="review_only","numeric conflict");
    check(relation(build(analysis({frame(600,"x",text("¥15.00","sign")),frame(1400,"y",text("¥15.00","title"))},speech),scope,7))=="review_only","not caption");
    check(relation(build(analysis({a,b},{cue("¥15.00",100,4300,true)}),scope,7))=="review_only","uncertain speech");
    check(relation(build(analysis({a,frame(1400,"z",text("¥15.00","caption",true))},speech),scope,7))=="review_only","uncertain visual");
    check(relation(build(analysis({a,b},{cue("¥15")}),scope,7))=="review_only","semantic similarity not exact");
    auto malformed=frame(1400,"nonnull",text("¥15.00"));
    auto vo=malformed["visualObservation"].toObject();
    vo["frameId"]="../secret";malformed["visualObservation"]=vo;
    check(build(analysis({a,malformed},speech),scope,7)["status"]=="unavailable","wrong ID");
    check(build(analysis({a,frame(5000,"outside",text("x"))},speech),scope,7)["status"]=="unavailable","outside window");
    check(build(analysis({a},{cue("x",0,5001)}),scope,7)["status"]=="unavailable","outside audio");
    check(build(analysis({a},speech),{range(0,3000),range(3200,5000)},7)["status"]=="unavailable","cross true scope gap");
    auto cross=build(analysis({frame(600,"a",text("¥15.00"),0,1000),frame(1400,"b",text("¥15.00"),1000,5000)},speech),
      {range(0,1000),range(1000,5000)},8);
    check(relation(cross)=="duplicate_candidate"&&cross["source"]==8,"cross adjacent windows independent source");
    QJsonArray mapping{QJsonObject{{"sourceStartMs",100},{"sourceEndMs",2100},{"timelineStartMs",5000},
        {"timelineEndMs",6000},{"text","manual caption"},{"clipOrdinal",4}}};
    const auto mapped=build(analysis({a,b},speech),scope,9,mapping);
    check(mapped["editableCaptions"].toArray().first().toObject()["action"]=="preserve","editable trim/rate preservation");
    check(mapped["editableCaptions"].toArray().first().toObject()["timelineStartMs"].toInt()==5000,"actual mapped interval");
    check(mapped["source"]==9&&result["source"]==7,"source references separately scoped");
    return 0;
}
