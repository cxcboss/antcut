#include "core/nativevisualevidence.h"
#include "core/readevidence.h"
#include "providerrequest.h"
#include "wholepurpose.h"
#include <QCoreApplication>
#include <iostream>

namespace {
QJsonObject frame(qint64 start,qint64 end,qint64 at,const char *tone){
    return {{"startMs",start},{"endMs",end},{"sampleMs",at},{"tone",tone},{"description","untrusted provider description"},{"visualProvider","synthetic-model"}};
}
QJsonObject entry(const char *id,const char *aid,qint64 start,qint64 in=0){
    return {{"id",id},{"assetId",aid},{"track","video"},{"startMs",start},{"inMs",in},{"durationMs",1000},{"sourceDurationMs",1000}};
}
int tests(){
    int passed=0;
    const auto check=[&](bool ok,const char*label){require(ok,label);++passed;};
    const QJsonArray ranges{QJsonObject{{"startMs",0},{"endMs",2000}}};
    QJsonObject native{{"source","AVFoundation + synthetic-model"},{"nativeVisualEvidenceVersion",1},{"nativeVisualRanges",ranges},
        {"segments",QJsonArray{frame(0,1000,500,"暖红色"),frame(1000,2000,1500,"蓝色")}}};
    check(NativeVisualEvidence::current(native,ranges),"valid native exact private measurement");
    auto old=native;old.remove("nativeVisualEvidenceVersion");
    check(!NativeVisualEvidence::current(old,ranges),"old cache with plausible tone is not versioned native");
    old=native;old.remove("nativeVisualRanges");
    check(!NativeVisualEvidence::current(old,ranges),"unbound cache not current");
    old=native;old["source"]="provider self-reported native";
    check(!NativeVisualEvidence::current(old,ranges),"forged source provenance");
    old=native;old["segments"]=QJsonArray{frame(0,1000,500,"red")};
    check(!NativeVisualEvidence::current(old,ranges),"unknown color vocabulary");
    old=native;old["segments"]=QJsonArray{frame(0,1000,1000,"暖红色")};
    check(!NativeVisualEvidence::current(old,ranges),"sample outside half-open range");
    old=native;old["segments"]=QJsonArray{frame(0,3000,500,"暖红色")};
    check(!NativeVisualEvidence::current(old,ranges),"sample window wider than authority");
    check(!NativeVisualEvidence::current(native,QJsonArray{QJsonObject{{"startMs",0},{"endMs",1000}}}),"old larger range not exact");
    const QJsonArray split{QJsonObject{{"startMs",0},{"endMs",1000}},QJsonObject{{"startMs",1200},{"endMs",2000}}};
    old=native;old["nativeVisualRanges"]=split;old["segments"]=QJsonArray{frame(0,1000,500,"暖红色")};
    check(!NativeVisualEvidence::current(old,split),"all separately authorized ranges must be observed");
    old=native;old["source"]="FFmpeg + synthetic";
    check(NativeVisualEvidence::current(old,ranges)&&ProviderRequest::nativeFrameTone(frame(0,1000,500,"蓝色"),old)=="蓝色",
        "native decoded RGB Windows-source proof");
    old.remove("nativeVisualEvidenceVersion");
    check(ProviderRequest::nativeFrameTone(frame(0,1000,500,"蓝色"),old).isEmpty(),"unmarked remote Windows tone not proof");

    const QJsonObject duration{{"minMs",1000},{"maxMs",1000}};
    QJsonObject spec{{"version",1},{"observableProperty","主色"},{"requireNativeSlotTones",true},
        {"semanticSlots",QJsonArray{QJsonObject{{"id","slot-r"},{"label","红"},{"domain","source"},{"duration",duration}},
                                     QJsonObject{{"id","slot-b"},{"label","蓝"},{"domain","source"},{"duration",duration}}}},
        {"slotBefore",QJsonArray{QJsonObject{{"before","slot-b"},{"after","slot-r"}}}},
        {"slotOrder",QJsonArray{"slot-b","slot-r"}},
        {"nativeSlotToneFacts",QJsonObject{{"red",QJsonArray{QJsonObject{{"sampleMs",500},{"color","红"}}}},
                                          {"blue",QJsonArray{QJsonObject{{"sampleMs",500},{"color","蓝"}}}}}}};
    QJsonObject actual{{"clips",QJsonArray{entry("c-b","blue",0),entry("c-r","red",1000)}}};
    const QJsonArray assignments{QJsonObject{{"clipId","c-b"},{"slotId","slot-b"}},QJsonObject{{"clipId","c-r"},{"slotId","slot-r"}}};
    check(WholePurpose::verifySlotAssignments(spec,actual,assignments),"true actual native color and order");
    auto bad=spec;bad["nativeSlotToneFacts"]=QJsonObject{};
    check(!WholePurpose::verifySlotAssignments(bad,actual,assignments),"missing native sample refuses");
    bad=spec;auto tones=bad.value("nativeSlotToneFacts").toObject();auto blue=tones.value("blue").toArray();
    blue.append(QJsonObject{{"sampleMs",800},{"color","暗色"}});tones["blue"]=blue;bad["nativeSlotToneFacts"]=tones;
    check(!WholePurpose::verifySlotAssignments(bad,actual,assignments),"mixed native colors do not prove a dominant category");
    bad=spec;tones=bad.value("nativeSlotToneFacts").toObject();tones["blue"]=QJsonArray{QJsonObject{{"sampleMs",1000},{"color","蓝"}}};bad["nativeSlotToneFacts"]=tones;
    check(!WholePurpose::verifySlotAssignments(bad,actual,assignments),"adjacent source sample never proves selected retained interval");
    check(!WholePurpose::verifySlotAssignments(spec,QJsonObject{{"clips",QJsonArray{entry("c-b","red",0),entry("c-r","blue",1000)}}},assignments),
        "real wrong color cannot be fixed by model mapping");
    bad=spec;bad.remove("slotOrder");bad.remove("slotBefore");
    check(WholePurpose::verifySlotAssignments(bad,actual,assignments),"unique actual colors with partial/no explicit order");
    check(!WholePurpose::verifySlotAssignments(bad,actual,QJsonArray{QJsonObject{{"clipId","c-b"},{"slotId","slot-r"}},
        QJsonObject{{"clipId","c-r"},{"slotId","slot-b"}}}),"model ambiguous mapping contradicts actual measured color");
    // Strict scene catalog fixtures isolate the native measurement from a
    // disagreeing semantic classifier. These are pure source-level controls;
    // the independently captured immutable-wire actual blue video remains the
    // separate end-to-end gate for decoded pixels, scope and privacy.
    const QJsonObject sceneMode{{"strict",true},{"visual",true},{"visualScene",true},{"visualText",false}};
    auto requirement=sceneMode;requirement["assets"]=QJsonArray{"blue"};
    const QJsonObject sceneScope{{"strict",true},{"modes",sceneMode},{"ranges",QJsonObject{{"blue",ranges}}},
        {"assetModes",QJsonObject{{"blue",sceneMode}}},{"requirements",QJsonArray{requirement}}};
    const QJsonObject sceneDoc{{"id","test-project"},{"revision",7},
        {"assets",QJsonArray{QJsonObject{{"id","red"}},QJsonObject{{"id","blue"}}}}};
    auto measured=native;measured["source"]="Apple Vision · 本地抽帧";
    measured["readScopedLocalVisual"]=true;measured["visualTextEvidenceVersion"]=VisualTextEvidence::version;
    measured["segments"]=QJsonArray{
        QJsonObject{{"startMs",0},{"endMs",1000},{"sampleMs",500},{"tone","蓝色"},{"description","画面中可能有水面。"}},
        QJsonObject{{"startMs",1000},{"endMs",2000},{"sampleMs",1500},{"tone","绿色"},{"description",""}}};
    const auto sceneCatalog=[&](const QJsonObject&analysis,const QJsonObject&scope){
        return ReadEvidence::catalog(scope,QJsonArray{QJsonObject{{"assetId","blue"},{"sourceRanges",ranges},
            {"contentId",QString(64,QChar('a'))},{"signature","fixture-signature"},{"ref","fixture-ref"},{"analysis",analysis}}},
            sceneDoc,"fixture-turn");
    };
    const auto catalog=sceneCatalog(measured,sceneScope);const auto sceneRows=catalog.value("rows").toArray();
    check(sceneRows.size()==2,"native tone enriches same per-frame scene rows, not extra rows");
    const auto firstScene=sceneRows.first().toObject(),secondScene=sceneRows.last().toObject();
    check(firstScene.value("assetId")=="blue"&&firstScene.value("source")=="A2"&&firstScene.value("startMs").toInteger()==500&&
        firstScene.value("modality")=="visual_scene"&&firstScene.value("uncertain").toBool()&&
        firstScene.value("literal").toString().startsWith("本机抽帧平均色调：蓝色")&&
        firstScene.value("literal").toString().contains("画面描述（不确定）："),"actual average tone is distinct from uncertain classifier prose");
    check(secondScene.value("startMs").toInteger()==1500&&secondScene.value("literal").toString()=="本机抽帧平均色调：绿色",
        "different sample is not silently generalized to whole clip; missing semantics still has tone");
    QJsonObject sceneSelection;for(auto key:{"id","modality","startMs","endMs","literal"})sceneSelection[key]=firstScene.value(key);
    const auto sceneAnswer=ReadEvidence::answer(catalog,QJsonObject{{"readEvidenceSelections",QJsonArray{sceneSelection}}});
    check(sceneAnswer.value("hostVerified").toBool()&&sceneAnswer.value("needsInput").toBool()&&
        sceneAnswer.value("reply").toString().contains("蓝色"),"host repeats exact sampled tone without claiming certainty");
    auto ocrScope=sceneScope;auto ocrMode=sceneMode;ocrMode["visualScene"]=false;ocrMode["visualText"]=true;
    auto ocrNeed=ocrMode;ocrNeed["assets"]=QJsonArray{"blue"};ocrScope["modes"]=ocrMode;
    ocrScope["assetModes"]=QJsonObject{{"blue",ocrMode}};ocrScope["requirements"]=QJsonArray{ocrNeed};
    check(sceneCatalog(measured,ocrScope).value("rows").toArray().isEmpty(),"color alone cannot create OCR or answer literal text");
    auto lacksNative=measured;lacksNative.remove("nativeVisualEvidenceVersion");
    auto unboundNative=measured;unboundNative["nativeVisualRanges"]=QJsonArray{QJsonObject{{"startMs",0},{"endMs",3000}}};
    auto enrichedNative=measured;enrichedNative["source"]="AVFoundation + synthetic-model";
    for(const auto&record:{lacksNative,unboundNative,enrichedNative}){
        const auto rows=sceneCatalog(record,sceneScope).value("rows").toArray();
        check(rows.size()==1&&rows.first().toObject().value("literal").toString()=="画面中可能有水面。",
            "legacy, widened or remotely enriched record cannot claim measured scoped tone");
    }
    std::cerr<<"NATIVE_VISUAL_EVIDENCE_UNIT "<<passed<<"/"<<passed<<"\n";return 0;
}
}
int main(int argc,char **argv){
    QCoreApplication app(argc,argv);
    try{return tests();}catch(const std::exception&e){std::cerr<<e.what()<<"\n";return 1;}
}
