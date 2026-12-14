#include "providerwholescope.h"
#include <QCoreApplication>
#include <iostream>
#include <stdexcept>

namespace W=ProviderWholeScope;
namespace S=SourceUnderstandingPlanProof;
static void check(bool ok,const char*why){if(!ok)throw std::runtime_error(why);}
int main(int argc,char**argv){
    QCoreApplication app(argc,argv);
    try{
        qputenv("ANTCUT_EMPTY_CREATIVE_V2_ENABLE","1");
        qputenv("ANTCUT_SOURCE_UNDERSTANDING_PLAN_ENABLE","1");
        qunsetenv("ANTCUT_RECOGNIZED_WHOLE_VISUAL_ROUTE_ENABLE");
        const QString p="把这些素材剪成一条宣传片，整体节奏轻快，成片时长4秒，不添加字幕，不导出";
        const auto legacy=W::purpose(p);
        check(legacy.valid()&&!legacy.constraints.contains("emptyCreativeV2"),"independent V1 whole creation fixture");
        check(!W::recognizedWholeAttempt(p)&&!W::recognizedWholePurpose(p).valid(),"default off");
        qputenv("ANTCUT_RECOGNIZED_WHOLE_VISUAL_ROUTE_ENABLE","1");
        const auto planned=W::recognizedWholePurpose(p);
        check(W::recognizedWholeAttempt(p)&&planned.valid()&&planned.source==W::Source::CurrentImported&&
            planned.constraints.value("emptyCreativeV2")==true&&planned.constraints.value("noExport")==true&&
            planned.constraints.value("totalDuration").toObject().value("minMs")==4000&&
            planned.constraints.value("totalDuration").toObject().value("maxMs")==4000&&
            planned.constraints.value("noAdditions").toArray().contains("forbidNewCaption"),"complete V1 lift");
        check(W::purpose(p).ast()==legacy.ast(),"legacy AST globally unchanged");
        const auto trim=W::recognizedWholePurpose("把这些素材剪成一条宣传片，每个素材取2秒，每个镜头2秒，共2个镜头");
        check(trim.valid()&&trim.constraints.value("coverage")=="each"&&
            trim.constraints.value("sourceDuration").toObject().value("minMs")==2000&&
            trim.constraints.value("shotDuration").toObject().value("maxMs")==2000&&
            trim.constraints.value("shotCount").toObject().value("min")==2,"explicit native source/shot/count bounds retained");
        const QString counted="把导入的两个视频剪成一条宣传片，整体节奏轻快，成片时长4秒，按素材导入顺序，各用开头2秒，不添加字幕，不导出";
        const auto currentCollection=W::recognizedWholePurpose(counted);
        check(W::recognizedWholeAttempt(counted)&&currentCollection.valid()&&
            currentCollection.constraints.value("importedSourceCount")==2&&
            currentCollection.constraints.value("coverage")=="oneEach"&&
            currentCollection.constraints.value("headTrim")==2000&&
            currentCollection.constraints.value("orderPolicy")=="imported",
            "counted current collection exact coverage/order/head trim");
        check(!W::purposeV1(counted).valid(),"legacy parser unchanged");
        const auto uncounted=W::recognizedWholePurpose("把这些素材剪成一条宣传片，成片时长4秒，按素材导入顺序，每个视频用开头2秒");
        check(uncounted.valid()&&!uncounted.constraints.contains("importedSourceCount")&&
            uncounted.constraints.value("headTrim")==2000&&S::requiresCompletedRecognition(uncounted.constraints)&&
            S::requiresCompletedRecognition(currentCollection.constraints)&&!S::requiresCompletedRecognition(planned.constraints)&&
            !S::requiresCompletedRecognition(trim.constraints),"all newly exact operations require complete recognition");
        const QString unboundOrder="把导入的三个视频剪成一条短片，按开场、人物动作、结尾的顺序，各用开头2秒";
        check(W::recognizedWholeAttempt(unboundOrder)&&!W::recognizedWholePurpose(unboundOrder).valid(),
            "unbound semantic order cannot escape to broader study");
        const auto relational=W::recognizedWholePurpose("根据当前素材的画面内容剪成一部宣传片");
        check(relational.valid()&&relational.constraints.value("creativeGoalOnly")==true&&
            relational.constraints.value("semanticReview")==true&&relational.constraints.value("observableProperty")=="画面内容",
            "V1 relational goal remains an explicitly unverified descriptive goal");
        for(const QString&unsafe:QStringList{
            "如果明天有空，把这些素材剪成一条宣传片",
            "把这些素材剪成一条宣传片，再删除原片",
            "把这些素材剪成一条宣传片，添加字幕",
            "把这些素材剪成一条宣传片，导出",
            "把时间线剪成一条宣传片",
            "把这些素材剪成一条宣传片，完整保留原话",
            "把其他项目的素材剪成一条宣传片",
            "先不要剪辑，做一部宣传片",
            "剪成一条带字幕的宣传片",
            "请问怎么剪成一条宣传片",
            "把这些素材剪成一条宣传片，每个素材选精彩的2秒镜头"})
            check(!W::recognizedWholePurpose(unsafe).valid(),"unsupported/mixed/deferred scope became positive grant");
        const QJsonObject owner{{"id","owner"},{"role","user"},{"text",p}};
        const QJsonObject empty{{"id","project"},{"revision",1},{"assets",QJsonArray{}},{"clips",QJsonArray{}}};
        const auto mark=W::recognizedWholeMarker(owner,empty);
        check(!mark.isEmpty(),"empty owner marker");
        auto marked=owner;marked["recognizedWholeVisualAtSend"]=mark;
        check(W::purposeForOwner(marked,empty).ast()==planned.ast(),"owner-specific AST");
        auto moved=empty;moved["assets"]=QJsonArray{QJsonObject{{"id","changed"}}};
        check(!W::purposeForOwner(marked,moved).valid(),"changed snapshot cannot reuse marker");
        auto nonempty=empty;nonempty["clips"]=QJsonArray{QJsonObject{{"id","peer"}}};
        check(!W::recognizedWholeDraft(nonempty)&&W::recognizedWholeMarker(owner,nonempty).isEmpty(),"nonempty timeline");
        auto marker=mark;marker["turn"]="forged";marked["recognizedWholeVisualAtSend"]=marker;
        check(!W::purposeForOwner(marked,empty).valid(),"forged marker");
        QJsonObject extended=WholePurpose::bind(trim.constraints,empty,{},false);
        check(!S::supportedConstraints(extended,false)&&S::supportedConstraints(extended,true),"old planner remains narrow");
        qputenv("ANTCUT_SOURCE_UNDERSTANDING_PLAN_ENABLE","0");
        check(!W::recognizedWholeAttempt(p)&&!W::recognizedWholePurpose(p).valid(),"plan flag required");
        std::cout<<"RECOGNIZED_WHOLE_VISUAL_ROUTE_UNIT source_only=1 v1_v2=1 bounds=1 default_off=1\n";return 0;
    }catch(const std::exception&e){std::cerr<<e.what()<<"\n";return 1;}
}
