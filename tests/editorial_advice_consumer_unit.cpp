#include "editorialadviceconsumer.h"
#include <QCoreApplication>
#include <cstdio>
namespace {
bool check(bool ok,const char*m){if(!ok)std::fprintf(stderr,"FAIL: %s\n",m);return ok;}
QString digest(QChar c){return QString(64,c);}
QJsonObject row(QString id,QString asset,QString tone){
    return {{"id",id},{"assetId",asset},{"source","A1"},{"modality","visual_scene"},{"startMs",100},{"endMs",100},
        {"literal",QStringLiteral("本机抽帧平均色调：")+tone+QStringLiteral("；画面描述（不确定）：PRIVATE UNVERIFIED LABEL")},{"uncertain",true}};
}
QJsonObject pick(QJsonObject row){
    QJsonObject out;for(auto k:{"id","modality","startMs","endMs","literal"})out[k]=row.value(k);return out;
}
}
int main(int argc,char**argv){
    QCoreApplication app(argc,argv);
    for(auto key:{"ANTCUT_OWNER_TURN_ARBITRATION_ENABLE","ANTCUT_OWNER_DISCUSSION_CONTRACT_ENABLE",
        "ANTCUT_READ_EVIDENCE_SELECTION_ENABLE","ANTCUT_OBSERVATION_NECESSITY_ENABLE","ANTCUT_MEASURED_TONE_ENABLE"})qputenv(key,"1");
    const QString prompt=QStringLiteral("请评价一下当前草稿的画面，给我镜头衔接建议，不要修改草稿");
    const QJsonArray intervals{QJsonObject{{"startMs",0},{"endMs",1000}}};
    const QJsonObject mode{{"strict",true},{"visual",true},{"visualScene",true}};
    const QJsonArray needs{QJsonObject{{"assets",QJsonArray{"a","b"}},{"visualScene",true}}};
    const QJsonObject scope{{"version",1},{"projectId","public"},{"strict",true},{"ranges",QJsonObject{{"a",intervals},{"b",intervals}}},
       {"assetModes",QJsonObject{{"a",mode},{"b",mode}}},{"modes",mode},{"requirements",needs}};
    const auto a=row("O1","a","暖红色"),b=row("O2","b","蓝色");QJsonArray proofs;
    for(auto id:{"a","b"})proofs.append(QJsonObject{{"assetId",id},{"sourceRanges",intervals},{"sourceDigest",digest(u'a')},
        {"recordHash",digest(u'b')},{"ref","fixture"},{"signature","stamp"}});
    const QJsonObject catalog{{"version",1},{"projectId","scratch"},{"turnId","owner"},{"revision",4},{"scopeHash",ScopeEvidence::snapshotHash(scope)},
        {"modes",mode},{"requirements",needs},{"proofs",proofs},{"rows",QJsonArray{a,b}}};
    const auto basisFor=[&](const QJsonObject&cat){return AdviceFinding::Basis{"public","scratch","owner",ScopeEvidence::promptHash(prompt),digest(u'c'),digest(u'd'),
        ScopeEvidence::snapshotHash(scope),ScopeEvidence::snapshotHash(cat),3,4,7};};
    auto current=basisFor(catalog);const auto live=[&]()->std::optional<AdviceFinding::Basis>{return current;};
    const auto freeze=[&](const QJsonObject&cat){current=basisFor(cat);return EditorialAdvice::Frozen::freeze(prompt,scope,cat,current,live);};
    const QJsonObject decoded{{"reply","UNTRUSTED MODEL TEXT"},{"commands",QJsonArray{}},{"creativeReadRawCommands",QJsonArray{}},{"readEvidenceRejected",false},
        {"readOnlyDisposition","answer"},{"readEvidenceSelections",QJsonArray{pick(a),pick(b)}}};
    const QJsonObject candidate{{"version",1},{"kind","palette_contrast_trial"},{"observations",QJsonArray{"O1","O2"}}};
    bool ok=check(EditorialAdvice::ownerGoal(prompt),"read-only advisory owner");
    auto grant=freeze(catalog);const auto answer=grant.evaluate(decoded,candidate);const auto text=answer.value("reply").toString();
    ok&=check(answer.value("coverage")=="partial_sample"&&answer.value("needsInput")==false&&answer.value("commands")==QJsonArray{}&&
        text.contains("暖红色")&&text.contains("蓝色")&&text.contains("未确认")&&!text.contains("PRIVATE")&&!text.contains("UNTRUSTED"),
        "sample facts distinct from conditional advice; never semantic description");
    ok&=check(grant.evaluate(decoded,candidate).isEmpty(),"single consume");
    auto stale=freeze(catalog);++current.epoch;ok&=check(stale.evaluate(decoded,candidate).isEmpty(),"stale epoch");
    auto forged=decoded;auto r=pick(b);r["literal"]="fake";forged["readEvidenceSelections"]=QJsonArray{pick(a),r};
    ok&=check(freeze(catalog).evaluate(forged,candidate).isEmpty(),"forged literal");
    auto commands=decoded;commands["creativeReadRawCommands"]=QJsonArray{QJsonObject{{"type","remove"}}};
    ok&=check(freeze(catalog).evaluate(commands,candidate).isEmpty(),"raw commands denied");
    auto wrong=candidate;wrong["kind"]="palette_preserve_trial";
    ok&=check(freeze(catalog).evaluate(decoded,wrong).isEmpty(),"category incompatible with actual measured contrast");
    auto foreign=candidate;foreign["observations"]=QJsonArray{"O1","O99"};
    ok&=check(freeze(catalog).evaluate(decoded,foreign).isEmpty(),"foreign evidence");
    auto extra=candidate;extra["reply"]="fabricated";ok&=check(freeze(catalog).evaluate(decoded,extra).isEmpty(),"arbitrary provider prose rejected");
    auto missing=catalog;missing["proofs"]=QJsonArray{proofs.first()};ok&=check(!freeze(missing).ready(),"missing authorized source proof");
    ok&=check(!EditorialAdvice::ownerGoal("第二段视频画面是什么颜色？"),"factual question retains legacy terminal");
    ok&=check(!EditorialAdvice::ownerGoal("第二段视频画面是什么颜色？给我配色建议"),"distinct factual question cannot be downgraded");
    return ok?0:1;
}
