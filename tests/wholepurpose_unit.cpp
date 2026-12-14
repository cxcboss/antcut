#include "providerrequest.h"
#include "editplan.h"
#include <QCoreApplication>
#include <QTemporaryDir>
#include <QFile>
#include <iostream>
namespace {
QJsonObject row(QString id,QString aid,qint64 start,qint64 in,qint64 duration){
    return {{"id",id},{"assetId",aid},{"track","video"},{"startMs",start},{"inMs",in},{"durationMs",duration},{"sourceDurationMs",duration},{"speed",1}};
}
bool rejected(const std::function<void()>&fn){try{fn();return false;}catch(const std::exception&){return true;}}
}
int main(int argc,char**argv){
    QCoreApplication app(argc,argv);int n=0;
    auto check=[&](bool good,const char*why){require(good,why);++n;};
    try{
        const QString owner="把这些素材里最清楚的片段剪成一条3秒的活动回顾，每个素材选一段，每段1.5秒，按素材导入顺序排列，不加字幕，配乐、转场，完成后保存草稿。";
        const auto parsed=ProviderWholeScope::purpose(owner);
        check(parsed.valid()&&parsed.source==ProviderWholeScope::Source::CurrentImported,"actual dependent constructive root");
        const auto v=parsed.constraints;
        check(v.value("totalDuration").toObject().value("minMs")==3000&&v.value("totalDuration").toObject().value("maxMs")==3000,"exact total duration");
        check(v.value("shotDuration").toObject().value("minMs")==1500&&v.value("perSourceCount").toObject().value("min")==1&&
            v.value("perSourceCount").toObject().value("max")==1,"typed shot time/source count separation");
        check(v.value("orderPolicy")=="imported"&&v.value("semanticReview")==true&&v.value("noExport")==true&&
            v.value("noAdditions").toArray().size()==3,"typed order semantic/grouped negatives and draft");
        const auto sourceTime=ProviderWholeScope::purpose("每个原片选取最清楚的1到2秒片段，按素材顺序编排，组合成一支记录作品。");
        check(sourceTime.valid()&&sourceTime.constraints.value("sourceDuration").toObject().value("minMs")==1000&&
            !sourceTime.constraints.contains("shotDuration")&&sourceTime.constraints.value("coverage")=="each","source excerpt time is not output shot/total");
        const auto count=ProviderWholeScope::purpose("从当前素材库选3到4个自然光镜头，剪成一条活动纪念。");
        check(count.valid()&&count.constraints.value("shotCount").toObject().value("min")==3&&
            count.constraints.value("shotCount").toObject().value("max")==4,"explicit source-selection shot count");
        const auto rel=ProviderWholeScope::purpose("用当前原片制作一条回顾作品，先用第2个素材，再用第1个素材，每个镜头两秒。");
        check(rel.valid()&&rel.constraints.value("sourceOrdinals")==QJsonArray{2,1},"actual source ordinal sequence is preserved");
        const auto sem=ProviderWholeScope::purpose("剪一条回顾作品，先展示进门画面，再展示离场画面，每段1.5秒。");
        check(sem.valid()&&sem.constraints.value("semanticOrder").toArray().size()==2&&sem.constraints.value("semanticReview").toBool(),"semantic sequence not silently dropped");
        const auto approx=ProviderWholeScope::purpose("剪一条回顾作品，每段约2秒。");
        check(approx.valid()&&approx.constraints.value("shotDuration").toObject().value("approximate").toBool(),"explicit approximation only");
        const auto relationship=ProviderWholeScope::purpose("把这些素材制作成一条活动回顾，总时长在2秒左右，每个镜头的长度控制在1秒上下。");
        check(relationship.valid()&&relationship.constraints.value("totalDuration").toObject().value("minMs")==1500&&
            relationship.constraints.value("totalDuration").toObject().value("maxMs")==2500&&
            relationship.constraints.value("shotDuration").toObject().value("minMs")==500&&
            relationship.constraints.value("shotDuration").toObject().value("maxMs")==1500,"explicit approximate domain relation, independently bound");
        const auto exactRelation=ProviderWholeScope::purpose("剪一条回顾作品，全片长度在3秒。");
        check(exactRelation.valid()&&exactRelation.constraints.value("totalDuration").toObject().value("minMs")==3000&&
            exactRelation.constraints.value("totalDuration").toObject().value("maxMs")==3000&&
            !exactRelation.constraints.value("totalDuration").toObject().value("approximate").toBool(),"domain relation does not imply tolerance");
        const auto interval=ProviderWholeScope::purpose("剪一条回顾作品，总长度保持在2到4秒，每段时长在1至2秒。");
        check(interval.valid()&&interval.constraints.value("totalDuration").toObject().value("minMs")==2000&&
            interval.constraints.value("totalDuration").toObject().value("maxMs")==4000&&
            interval.constraints.value("shotDuration").toObject().value("maxMs")==2000,"exact domain ranges with ordinary relation");
        const auto reverseRelation=ProviderWholeScope::purpose("剪一条回顾作品，时长在3到1秒。");
        check(!reverseRelation.valid()&&reverseRelation.malformed,"reversed domain relation is malformed");
        for(auto p:QStringList{"时长在2秒左右。","明天剪一条回顾作品，时长在2秒左右。","时长在2秒左右可以吗？","把其他项目做成记录，全片长度在3秒。"})check(!ProviderWholeScope::purpose(p).valid(),"no domain relationship opens unowned source");
        const auto compatible=ProviderWholeScope::purpose("剪一条回顾作品，每段至少1秒，每段不超过3秒。");
        check(compatible.valid()&&compatible.constraints.value("shotDuration").toObject().value("minMs")==1000&&compatible.constraints.value("shotDuration").toObject().value("maxMs")==3000,"compatible bounds intersect without widening");
        for(auto p:QStringList{"剪一条回顾作品，每段3到1秒。","剪一条回顾作品，每段1秒，每段2秒。","剪一条回顾作品，不加字幕、特效。","剪一条回顾作品，完成后导出成片，只保存草稿。"}){
            const auto invalid=ProviderWholeScope::purpose(p);check(!invalid.valid()&&invalid.malformed,"recognized conflicting/unsupported concrete requirement requires clarification");
        }
        for(auto p:QStringList{"每个镜头1秒。","先用第2个素材，再用第1个素材。","明天把这些素材剪成一条回顾作品。","如何把这些素材剪成一条回顾作品？","字幕写成“把这些素材剪成一条回顾作品”。","把其他项目素材剪成一条回顾作品。","剪一条回顾作品，把第2段静音。","剪一条回顾作品，新增一段配音。","只看原片，不要修改。"}){
            check(!ProviderWholeScope::purpose(p).valid(),"no independent positive current whole grant");
        }
        const QString slotOwner="根据本项目素材的主色重新剪辑，选取红色视频和蓝色镜头各1.5秒，蓝前红后，不加字幕、配乐和转场，完成。";
        const auto slotPurpose=ProviderWholeScope::purpose(slotOwner);const auto slotValues=slotPurpose.constraints;
        check(slotPurpose.valid()&&slotPurpose.source==ProviderWholeScope::Source::CurrentImported&&
            slotValues.value("semanticSlots").toArray().size()==2&&slotValues.value("slotOrder")==QJsonArray{"slot-2","slot-1"}&&
            !slotValues.contains("coverage")&&slotValues.value("shotCount").toObject().value("min")==2&&
            slotValues.value("sourceDuration").toObject().value("minMs")==1500&&slotValues.value("noExport").toBool()&&
            WholePurpose::measuredToneSlots(slotValues),"relational whole root, distributive semantic slots, normalized compact order, draft");
        const auto three=ProviderWholeScope::purpose("根据这些原片的光线特征重剪，选取清晨、正午和黄昏各2秒，先清晨再正午，正午在黄昏前，完成剪辑。");
        check(three.valid()&&three.constraints.value("slotOrder")==QJsonArray{"slot-1","slot-2","slot-3"},"unique graph order over three independent semantic labels");
        const auto splitEdge=ProviderWholeScope::purpose("把本工程素材依据景别重新剪成一条观察短片，近景和远景各剪1秒，近景在前，远景在后，保存草稿。");
        check(splitEdge.valid()&&splitEdge.constraints.value("slotOrder")==QJsonArray{"slot-1","slot-2"}&&
            splitEdge.constraints.value("shotDuration").toObject().value("minMs")==1000,"output shot domain and adjacent dependent edge");
        const auto distinctions=ProviderWholeScope::purpose("根据本工程素材的景别区别重新剪辑，选取近景和远景各1秒，完成。");
        const auto separate=ProviderWholeScope::purpose("根据这些原片的景别分别重剪，选取近景和远景各1秒，完成。");
        check(distinctions.valid()&&separate.valid(),"typed observable distinction/distributive noun relation, not binding coarse 别 inside a word");
        for(auto owner:QStringList{"根据这些素材的画面内容别剪。","根据这些素材的画面内容别读重剪。","根据这些素材的画面内容别改，重剪。",
            "别根据这些素材的景别重剪。","明天根据本工程素材的景别区别重剪。","根据其他项目素材的景别区别重剪。"})
            check(!ProviderWholeScope::purpose(owner).valid(),"actual hold/foreign/future keeps typed relation blocked");
        const auto ambiguous=ProviderWholeScope::purpose("根据这些素材的亮度重剪，选取明亮画面和暗色画面各1.5秒，完成。");
        check(ambiguous.valid()&&!ambiguous.constraints.contains("slotOrder")&&ambiguous.constraints.value("semanticReview").toBool(),
            "no invented semantic order when graph has multiple solutions");
        for(auto p:QStringList{
            "根据本项目素材的主色重剪，选红色和红色镜头各1秒，完成。",
            "根据本项目素材的画面内容重剪，选取近景和远景各1秒，先人物后远景，完成。",
            "根据本项目素材的画面内容重剪，选取近景和远景各1秒，近景前远景后，远景前近景后，完成。",
            "根据本项目素材的画面内容重剪，选取近景和远景各3到1秒，完成。",
            "根据本项目素材的画面内容重新剪成一条禁止观察，选取近景和远景各1秒，完成。",
            "根据其他项目原片的画面内容重剪，选取近景和远景各1秒，完成。",
            "明天根据本项目原片的画面内容重剪，选取近景和远景各1秒，完成。",
            "根据这些素材的文件名重新剪辑，完成。",
            "根据本项目素材的文件路径重剪，完成。",
            "选取近景和远景各1秒，完成。","完成。",
            "字幕写成“根据这些素材的景别重剪，选取近景和远景各1秒，完成”。"})
            check(!ProviderWholeScope::purpose(p).valid(),"duplicate/unknown/cyclic/invalid/noncurrent/metadata/incomplete slot requests fail closed");
        QTemporaryDir tmp;require(tmp.isValid(),"temporary test");
        QJsonArray assets;QJsonObject sources,ranges;
        for(auto aid:QStringList{"a","b"}){
            QFile f(tmp.filePath(aid+".mp4"));require(f.open(QIODevice::WriteOnly)&&f.write("fixture")==7,"local dummy source identity");f.close();
            QJsonObject a{{"id",aid},{"kind","video"},{"path",f.fileName()},{"durationMs",3000},{"hasAudio",false},{"imported",true}};
            assets.append(a);sources[aid]=ProviderRebuild::sourceDescriptor(a);
            ranges[aid]=QJsonArray{QJsonObject{{"startMs",0},{"endMs",3000}}};
        }
        QJsonObject before{{"id","whole-fixture"},{"revision",1},{"width",160},{"height",90},{"fps",25},{"assets",assets},{"clips",QJsonArray{}}};
        auto spec=WholePurpose::bind(v,before,sources,false);spec["observedRanges"]=ranges;
        check(spec.value("sourceOrder")==QJsonArray{"a","b"}&&spec.value("requiredSources")==QJsonArray{"a","b"},"actual native current source order/coverage binding");
        const auto contradiction=ProviderWholeScope::purpose("把这些素材剪成一条回顾作品，按素材导入顺序，先用第2个素材，再用第1个素材。");
        check(contradiction.valid()&&WholePurpose::bind(contradiction.constraints,before,sources,false).isEmpty(),"actual source relative order conflict");
        auto after=before;after["clips"]=QJsonArray{row("r1","a",0,500,1500),row("r2","b",1500,500,1500)};
        check(!rejected([&]{WholePurpose::verifyPicture(spec,before,after);}),"native exact actual picture constraints");
        auto bad=[&](QJsonObject wrong,const char*label){check(rejected([&]{WholePurpose::verifyPicture(spec,before,wrong);}),label);};
        auto changed=after;changed["clips"]=QJsonArray{row("r1","a",0,500,1000),row("r2","b",1000,500,2000)};bad(changed,"wrong shot length despite correct total");
        changed=after;changed["clips"]=QJsonArray{row("r1","b",0,500,1500),row("r2","a",1500,500,1500)};bad(changed,"wrong current source ordering");
        changed=after;changed["clips"]=QJsonArray{row("r1","a",0,2500,1500),row("r2","b",1500,500,1500)};bad(changed,"unobserved source range");
        changed=after;changed["clips"]=QJsonArray{row("r1","a",0,500,1500),row("r2","a",1500,1000,1500)};bad(changed,"duplicate source span/coverage");
        changed=after;auto rows=changed["clips"].toArray();auto hidden=rows.last().toObject();hidden["disabled"]=true;rows[1]=hidden;changed["clips"]=rows;bad(changed,"disabled source cannot fake coverage");
        changed=after;rows=changed["clips"].toArray();hidden=rows.last().toObject();hidden["videoLane"]="overlay";rows[1]=hidden;changed["clips"]=rows;bad(changed,"overlay cannot fake primary coverage/total");
        changed=after;rows=changed["clips"].toArray();hidden=rows.last().toObject();hidden["startMs"]=std::numeric_limits<qint64>::max()-10;rows[1]=hidden;changed["clips"]=rows;bad(changed,"timeline arithmetic overflow");
        changed=after;rows=changed["clips"].toArray();hidden=rows.last().toObject();hidden["inMs"]=std::numeric_limits<qint64>::max()-10;rows[1]=hidden;changed["clips"]=rows;bad(changed,"source arithmetic overflow");
        changed=after;auto a=changed["assets"].toArray();a.append(QJsonObject{{"id","generated"},{"kind","video"},{"generated",true},{"durationMs",3000}});changed["assets"]=a;
        changed["clips"]=QJsonArray{row("r1","a",0,500,1500),row("r2","generated",1500,500,1500)};bad(changed,"new generated picture cannot fill duration/coverage");
        changed=after;rows=changed["clips"].toArray();rows.append(QJsonObject{{"id","caption"},{"track","subtitle"},{"text","forbidden"},{"startMs",0},{"durationMs",1000}});changed["clips"]=rows;bad(changed,"new forbidden caption");
        changed=after;rows=changed["clips"].toArray();rows.append(QJsonObject{{"id","sound"},{"track","audio"},{"startMs",0},{"durationMs",1000}});changed["clips"]=rows;bad(changed,"new ungranted audio");
        auto factual=spec;factual["requireFactSamples"]=true;factual["factSamples"]=QJsonObject{{"a",QJsonArray{900}},{"b",QJsonArray{1200}}};
        check(!rejected([&]{WholePurpose::verifyPicture(factual,before,after);}),"actual local facts within every selected source interval");
        factual["factSamples"]=QJsonObject{{"a",QJsonArray{900}},{"b",QJsonArray{2500}}};
        check(rejected([&]{WholePurpose::verifyPicture(factual,before,after);}),"fact coverage must fall in actual selected interval");
        check(ProviderRequest::wholeFrameFact({{"description","old model generic"},{"visualProvider","remote"}},{{"source","AVFoundation + remote"}}).isEmpty(),"prior remote generic text cannot prove current local factual review");
        check(ProviderRequest::wholeFrameFact({{"description","old model generic"},{"visualProvider","remote"},{"localDescription","实际本机观察"}},{{"source","AVFoundation + remote"}})=="实际本机观察","actual local fact preferred");
        check(!ProviderRequest::wholeFrameFact({{"ocr",QJsonArray{"ACTUAL TEXT"}}},{{"source","Apple Vision · 本地抽帧"}}).isEmpty(),"actual bounded OCR usable");
        const auto nativeMeasured=ProviderRequest::wholeFrameFact({{"description","old model generic"},{"visualProvider","remote"},
            {"tone","蓝色"},{"ocr",QJsonArray{"ACTUAL TEXT"}}},{{"source","AVFoundation + remote"}});
        check(nativeMeasured.contains("本机测得画面主色调：蓝色")&&nativeMeasured.contains("ACTUAL TEXT")&&!nativeMeasured.contains("old model"),
            "actual native measured category and OCR, never prior model generic description");
        check(ProviderRequest::wholeFrameFact({{"tone","蓝色"},{"visualProvider","remote"}},{{"source","unknown"}}).isEmpty()&&
            ProviderRequest::wholeFrameFact({{"tone","fake color"}},{{"source","Apple Vision · 本地抽帧"}}).isEmpty(),
            "unknown provenance or category cannot become native measured fact");
        auto slotsSpec=WholePurpose::bind(slotValues,before,sources,false);
        slotsSpec["observedRanges"]=ranges;
        slotsSpec["nativeSlotToneFacts"]=QJsonObject{{"a",QJsonArray{QJsonObject{{"sampleMs",700},{"color","红"}}}},
                                                     {"b",QJsonArray{QJsonObject{{"sampleMs",700},{"color","蓝"}}}}};
        auto ordered=before;ordered["clips"]=QJsonArray{row("r1","b",0,500,1500),row("r2","a",1500,500,1500)};
        const auto assignments=WholePurpose::hostSlotAssignments(slotsSpec,ordered);
        check(assignments==QJsonArray{QJsonObject{{"slotId","slot-2"},{"clipId","r1"}},QJsonObject{{"slotId","slot-1"},{"clipId","r2"}}}&&
            WholePurpose::verifySlotAssignments(slotsSpec,ordered,assignments)&&
            !rejected([&]{WholePurpose::verifyPicture(slotsSpec,before,ordered);}),"deterministic host unique-order assignment plus actual measured category");
        check(rejected([&]{WholePurpose::verifyPicture(slotsSpec,before,after);}),"conclusive wrong measured dominant color is a prewrite mismatch");
        check(!WholePurpose::verifySlotAssignments(slotsSpec,ordered,QJsonArray{assignments.last(),assignments.last()}),"forged duplicate semantic review identity denied");
        auto speedChanged=ordered;auto speedRows=speedChanged.value("clips").toArray();auto speedRow=speedRows.first().toObject();speedRow["speed"]=2;
        speedRows[0]=speedRow;speedChanged["clips"]=speedRows;
        check(rejected([&]{WholePurpose::verifyPicture(slotsSpec,before,speedChanged);}),"explicit source span cannot conceal unauthorized speed");
        auto disabled=ordered;Edit::applyTimelineAction(disabled,"setTrackEnabled",QJsonObject{{"track","video"},{"enabled",false}});
        check(WholePurpose::actualPrimaryRows(disabled).isEmpty()&&rejected([&]{WholePurpose::verifyPicture(slotsSpec,before,disabled);}),
            "real native track disable cannot satisfy semantic slot");
        auto openSpec=WholePurpose::bind(ambiguous.constraints,before,sources,false);openSpec["observedRanges"]=ranges;
        check(WholePurpose::hostSlotAssignments(openSpec,after).isEmpty()&&
            WholePurpose::verifySlotAssignments(openSpec,after,QJsonArray{QJsonObject{{"slotId","slot-1"},{"clipId","r2"}},QJsonObject{{"slotId","slot-2"},{"clipId","r1"}}}),
            "ambiguous graph requires actual independent reviewer matching, no invented host order");
        auto sameSource=before;sameSource["clips"]=QJsonArray{row("r1","a",0,0,1500),row("r2","a",1500,1500,1500)};
        check(!rejected([&]{WholePurpose::verifyPicture(openSpec,before,sameSource);}),"two distinct authorized intervals in one original can satisfy two slots");
        auto overlap=sameSource;overlap["clips"]=QJsonArray{row("r1","a",0,0,1500),row("r2","a",1500,1000,1500)};
        check(rejected([&]{WholePurpose::verifyPicture(openSpec,before,overlap);}),"overlapping same-original intervals cannot fake coverage");
        auto command=[](QString x,QString y,int first,int second){return QJsonArray{QJsonObject{{"type","assembleVideo"},{"segments",QJsonArray{
            QJsonObject{{"assetId",x},{"inMs",500},{"durationMs",first}},QJsonObject{{"assetId",y},{"inMs",500},{"durationMs",second}}}}}};};
        auto guards=WholePurpose::flags(spec);guards["wholePurpose"]=spec;
        check(!rejected([&]{EditPlan::prepare(before,command("a","b",1500,1500),owner,false,0,true,false,{},ranges,guards);}),"actual existing native preflight exact composition");
        check(rejected([&]{EditPlan::prepare(before,command("a","b",1000,2000),owner,false,0,true,false,{},ranges,guards);}),"native preflight rejects wrong shot length");
        check(rejected([&]{EditPlan::prepare(before,command("b","a",1500,1500),owner,false,0,true,false,{},ranges,guards);}),"native preflight rejects wrong order");
        check(rejected([&]{auto cmds=command("a","b",1500,1500);cmds.append(QJsonObject{{"type","alignMusicBeats"}});EditPlan::prepare(before,cmds,owner,false,0,true,false,{},ranges,guards);}),"unproved final derived structural operation denied");
        const auto style=ProviderWholeScope::purpose(owner+QString("统一色调。"));
        check(style.valid()&&style.constraints.value("appearanceMatch").toBool(),"explicit property-only native appearance authority");
        std::cout<<"WHOLE_PURPOSE_UNIT "<<n<<" passed\n";return 0;
    }catch(const std::exception&e){std::cerr<<"whole purpose unit "<<n<<": "<<e.what()<<"\n";return 1;}
}
