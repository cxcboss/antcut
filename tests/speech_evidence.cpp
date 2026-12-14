#include "media/speechevidence.h"
#include "common.h"
#include <QCoreApplication>
#include <QJsonDocument>
#include <QtEndian>
#include <limits>
using namespace SpeechEvidence;
namespace {
QJsonObject part(QString text,qint64 a,qint64 b,QJsonArray tokens={}) {
    return {{"text",text},{"offsets",QJsonObject{{"from",a},{"to",b}}},{"tokens",tokens}};
}
QJsonObject token(QString text,double prob){return {{"text",text},{"p",prob}};}
QByteArray raw(QJsonArray parts){return QJsonDocument(QJsonObject{{"transcription",parts}}).toJson(QJsonDocument::Compact);}
QJsonObject cue(QString text,qint64 a,qint64 b,bool fact=true){return {{"text",text},{"startMs",a},{"endMs",b},{"factSensitive",fact}};}
QByteArray pcm(int seconds,bool active=true){QByteArray b(seconds*16000*2,'\0');if(active)for(qsizetype i=0;i<b.size()/2;++i)qToLittleEndian<qint16>(i%2?10000:-10000,b.data()+i*2);return b;}
}
int main(int argc,char **argv){QCoreApplication app(argc,argv);
    require(factSensitive("价格23元") && factSensitive("三月十八日") && factSensitive("Friday 2pm") && factSensitive("货号Q7-42"),"fact risk markers");
    auto a=readWhisper(raw({part(" 价格150克。",0,3000,{token(" 价格",.93),token("150",.20),token("克。",.95)})}),10000,15000);
    require(a&&a->size()==1,"strict raw result");auto c=a->first().toObject();
    require(c["text"]=="价格150克。"&&c["startMs"]==10000&&c["endMs"]==13000&&c["criticalTokenProbabilityMin"].toDouble()==.20&&c["uncertain"].toBool(),"critical token chance never rewrites source words");
    QJsonArray alternatives;
    compare(c,QJsonArray{cue("价格",10000,11300,false),cue("105克。",11300,13000)},alternatives);
    require(c["text"]=="价格150克。"&&c["verificationStatus"]=="needs_review"&&alternatives.size()==2&&alternatives.last().toObject()["pendingReview"].toBool()&&alternatives.last().toObject()["text"]=="105克。","separate disagreement with original intact");
    auto agree=cue("剩余21%",0,3000);QJsonArray hold;
    compare(agree,QJsonArray{cue("剩余21",0,1300),cue("%",1300,3000)},hold);
    require(agree["verificationStatus"]=="models_agree_not_verified"&&!agree.contains("uncertain")&&
        !agree.value("uncertain").toBool()&&hold.isEmpty(),"agreement explicitly unverified without materializing optional null");
    auto explicitFalse=cue("剩余21%",0,3000);explicitFalse["uncertain"]=false;
    compare(explicitFalse,QJsonArray{cue("剩余21",0,1300),cue("%",1300,3000)},hold);
    require(explicitFalse.value("verificationStatus")=="models_agree_not_verified"&&
        explicitFalse.value("uncertain")==false,"explicit false remains a bool");
    auto explicitTrue=cue("剩余21%",0,3000);explicitTrue["uncertain"]=true;
    compare(explicitTrue,QJsonArray{cue("剩余21",0,1300),cue("%",1300,3000)},hold);
    require(explicitTrue.value("verificationStatus")=="needs_review"&&
        explicitTrue.value("uncertain")==true,"existing uncertainty remains explicit and prevents promotion");
    auto conflict=cue("剩余21%",0,3000);compare(conflict,QJsonArray{cue("剩余21",0,3000)},hold);
    require(conflict["uncertain"].toBool(),"unit punctuation loss is a conflict");
    auto unverified=cue("周六下午两点",0,3000);compare(unverified,std::nullopt,hold);
    require(unverified["reviewReasons"].toArray().contains("fact_not_cross_checked"),"no second model evidence means no asserted verification");
    const auto invalid=readWhisper(QByteArray("{\"transcription\":["),0,5000);require(!invalid,"truncated JSON rejected");
    auto broken=raw({part("中23",0,3000,{token("FRAG1",.88),token("FRAG2",.2),token("23",.7)})});
    broken.replace("FRAG1",QByteArray("\xe4",1));broken.replace("FRAG2",QByteArray("\xb8\xad",2));
    auto exact=readWhisper(broken,0,5000);require(exact&&exact->first().toObject()["text"]=="中23"&&exact->first().toObject()["meanTokenProbability"].isDouble(),"lossless BPE byte reconstruction");
    auto unsafe=broken;unsafe.replace("中23",QByteArray("\xe4" "23",3));require(!readWhisper(unsafe,0,5000),"invalid authoritative UTF8 rejected");
    auto bounded=readWhisper(raw({part("十元",100,30000),part("outside",10000,30000)}),9000,15000);
    require(bounded&&bounded->size()==1&&bounded->first().toObject()["endMs"]==15000&&bounded->first().toObject()["timeClamped"].toBool()&&bounded->first().toObject()["uncertain"].toBool(),"source audio actual bound and padding review");
    const auto near=std::numeric_limits<qint64>::max();auto extreme=readWhisper(raw({part("23",0,near)}),near-5000,near);
    require(extreme&&extreme->first().toObject()["endMs"].toInteger()==near,"no timestamp overflow");
    auto beep=readWhisper(raw({part("BEEP",0,5000)}),0,5000);require(beep&&beep->first().toObject()["soundLabel"].toBool(),"tone label remains ambiguity not speech");
    require(activityWithoutTranscript(pcm(5,false),0,5000,{}).isEmpty(),"silence negative");
    QJsonArray gaps=activityWithoutTranscript(pcm(5),0,5000,{});require(!gaps.isEmpty()&&!gaps.first().toObject()["speechConfirmed"].toBool(),"tone is not a speech detector");
    QJsonArray test=activityWithoutTranscript(pcm(5),0,5000,{cue("source",0,2000,false)});require(!test.isEmpty()&&test.first().toObject()["startMs"].toInt()==2000,"uncovered audio not assigned imaginary words");
    QJsonArray review;addUncoveredCandidates(test,{cue("Friday 2pm",2500,4700)},review);require(review.size()==1&&review.first().toObject()["reason"]=="uncovered_audio_candidate","candidate not primary transcript");
    for(int i=0;i<90;++i)addUncoveredCandidates(gaps,{cue(QString::number(i),0,5000)},review);require(review.size()==maxReviewRows,"bounded review list");
    require(shouldCompare({c},gaps,60000,0,0)&&!shouldCompare({c},gaps,60000,2,90000)&&!shouldCompare({c},gaps,7000,4,5000)&&shouldCompare({c},gaps,6000,4,120000),"bounded additional comparisons; prior short windows preserved");
    require(current({{"status","silence"}})&&current({{"factEvidenceVersion",version},{"status","unavailable"}})
      &&!current({{"status","transcribed"}}),"only prior silence/no-audio reusable; old transcript refreshed");
    require(needsReview({{"speech",QJsonArray{c}}})&&needsReview({{"unverifiedAudioRanges",gaps}})
      &&!needsReview({{"speech",QJsonArray{agree}}}),"only present uncertainty triggers review notice");
    const auto sourceFacts=QJsonArray{QJsonObject{{"speech",QJsonArray{c,conflict}},{"reviewCandidates",review}}};
    auto outputs=[](QString text){return QJsonArray{QJsonObject{{"type","subtitle"},{"text",text}}};};
    require(outputReviewCount(sourceFacts,outputs("重量150克。"),"帮我剪辑")==1,"generated fact with unresolved source kind needs review");
    require(outputReviewCount(sourceFacts,outputs("重量150克。"),"请使用正确重量150克。") == 0,"explicit user fact wins");
    require(outputReviewCount(sourceFacts,outputs("重量150克。"),"不要使用错误重量150克。") == 1,"negative user mention cannot bypass review");
    require(outputReviewCount(sourceFacts,outputs("第2幕，很棒的画面。"),"剪辑") == 0,"unrelated generated text no review");
    require(outputReviewCount(sourceFacts,QJsonArray{QJsonObject{{"type","assembleVideo"}},QJsonObject{{"type","readClip"},{"clipId","manual"}}},"剪辑") == 0,"original footage and pre-existing user text no review");
    require(outputReviewCount(QJsonArray{QJsonObject{{"unverifiedAudioRanges",gaps}}},outputs("原声片段"),"剪辑") == 0,"energy gaps alone cannot be asserted speech");
    const auto existing=QJsonObject{{"id","old"},{"track","subtitle"},{"text","重量150克。"}};
    const auto inserted=QJsonObject{{"id","new"},{"track","subtitle"},{"text","重量150克。"}};
    const auto styleOnly=QJsonArray{QJsonObject{{"space","clips"},{"id","old"},{"field","fontSize"},{"before",14},{"after",20}}};
    require(textWriteReceipt(styleOnly).isEmpty(),"style-only edit does not produce a factual output receipt");
    const auto noOp=QJsonObject{{"type","subtitle"},{"clipId","old"},{"text","重量150克。"}};
    require(committedTextOutputs({},noOp,activeTextIndex({existing})).isEmpty(),"old identical text/no-op has no receipt");
    const auto receipt=textWriteReceipt(QJsonArray{QJsonObject{{"space","clips"},{"id","new"},{"after",inserted},{"index",1}}});
    require(receipt.size()==1&&!receipt.value("new").toString().contains("重量"),"only actual clip ID and hash persisted");
    require(committedTextOutputs(receipt,noOp,activeTextIndex({existing,inserted})).isEmpty(),"unrelated identical text cannot be attributed to target");
    require(committedTextOutputs(receipt,QJsonObject{{"type","subtitle"}},activeTextIndex({existing})).isEmpty(),"removed output cannot fall back to older text");
    require(committedTextOutputs(receipt,QJsonObject{{"type","subtitle"}},activeTextIndex({existing,inserted})).size()==1,"actual new unchanged caption is reviewed once");
    auto manuallyChanged=inserted;manuallyChanged["text"]="重量105克。";
    require(committedTextOutputs(receipt,QJsonObject{{"type","subtitle"}},activeTextIndex({existing,manuallyChanged})).isEmpty(),"post-step changed text is not the same generated assertion");
    const auto altered=textWriteReceipt(QJsonArray{QJsonObject{{"space","clips"},{"id","old"},{"field","text"},{"before","旧文案"},{"after","重量150克。"}}});
    require(committedTextOutputs(altered,noOp,activeTextIndex({existing,inserted})).size()==1,"actual target text change is reviewable");
    require(activeTextIndex({existing,existing}).isEmpty(),"duplicate active identity never counts as verified output");
    printf("speech evidence: assertions passed\n");return 0;
}
