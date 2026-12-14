// Pure prospective host contract; synthetic catalog and lease only. A real
// caller must use the existing native proof, one-shot alias decode and live
// held source-byte checks; this does not prove observation or product routing.
#include "advicefinding.h"
#include <QCoreApplication>
#include <cstdio>
namespace {
bool check(bool ok,const char*label){if(!ok)std::fprintf(stderr,"FAIL %s\n",label);return ok;}
QString digest(QChar c){return QString(64,c);}
QJsonObject observation(QString id,QString aid,QString color){
    return {{"id",id},{"assetId",aid},{"source","A1"},{"modality","visual_tone"},{"startMs",120},{"endMs",1120},
        {"literal",QStringLiteral("授权范围内本机抽帧平均色调（2个采样时点）：")+color},{"uncertain",false}};
}
QJsonObject pick(const QJsonObject&row){QJsonObject r;for(auto k:{"id","modality","startMs","endMs","literal"})r[k]=row.value(k);return r;}
}
int main(int argc,char**argv){
    QCoreApplication app(argc,argv);
    for(auto k:{"ANTCUT_OWNER_TURN_ARBITRATION_ENABLE","ANTCUT_OWNER_DISCUSSION_CONTRACT_ENABLE",
        "ANTCUT_READ_EVIDENCE_SELECTION_ENABLE","ANTCUT_OBSERVATION_NECESSITY_ENABLE","ANTCUT_MEASURED_TONE_ENABLE"})qputenv(k,"1");
    const QString prompt="每个视频的画面是什么颜色，给我配色建议，不要修改草稿";
    const QJsonArray ranges{QJsonObject{{"startMs",100},{"endMs",2000}}};
    const QJsonObject modality{{"visual",true},{"visualTone",true},{"speech",false},{"visualScene",false},{"visualText",false}};
    const QJsonObject scope{{"version",1},{"projectId","public"},{"strict",true},{"ranges",QJsonObject{{"a",ranges},{"b",ranges}}},
        {"assetModes",QJsonObject{{"a",modality},{"b",modality}}}};
    auto a=observation("O1","a","暖红色"),b=observation("O2","b","蓝色");b["source"]="A2";
    const QJsonArray requirements{QJsonObject{{"assets",QJsonArray{"a","b"}},{"visualTone",true},{"speech",false},{"visualScene",false},{"visualText",false}}};
    QJsonArray proofs;
    for(auto id:{"a","b"})proofs.append(QJsonObject{{"assetId",id},{"sourceDigest",digest(u'a')},{"recordHash",digest(u'b')},
        {"ref","host-record"},{"signature","actual-stamp"},{"sourceRanges",ranges}});
    QJsonObject catalog{{"version",1},{"projectId","scratch"},{"turnId","owner"},{"revision",4},{"scopeHash",ScopeEvidence::snapshotHash(scope)},
        {"modes",QJsonObject{{"strict",true},{"visualTone",true}}},{"rows",QJsonArray{a,b}},{"requirements",requirements},{"proofs",proofs}};
    auto basisFor=[&](const QJsonObject&c){
        return AdviceFinding::Basis{"public","scratch","owner",ScopeEvidence::promptHash(prompt),digest(u'c'),digest(u'd'),
            ScopeEvidence::snapshotHash(scope),ScopeEvidence::snapshotHash(c),3,4,7};
    };
    auto current=basisFor(catalog);
    const auto live=[&]()->std::optional<AdviceFinding::Basis>{return current;};
    const auto get=[&](const QJsonObject&c){current=basisFor(c);return AdviceFinding::Frozen::freeze(prompt,scope,c,current,live);};
    const QJsonObject finding{{"version",1},{"kind","tone_consistency_trial"}};
    const QJsonObject decoded{{"reply","untrusted prose must not become evidence"},{"commands",QJsonArray{}},{"creativeReadRawCommands",QJsonArray{}},
        {"readEvidenceRejected",false},{"readOnlyDisposition","answer"},{"readEvidenceSelections",QJsonArray{pick(a),pick(b)}}};
    bool ok=check(AdviceFinding::ownerGoal(prompt),"explicit advisory source goal");
    auto valid=get(catalog);auto result=valid.evaluate(finding,decoded);
    ok &=check(!result.isEmpty()&&result.value("commands")==QJsonArray{}&&result.value("requiresTimelineEdit")==false&&
        result.value("facts").toArray().size()==2&&result.value("reply").toString().contains("暖红色")&&result.value("reply").toString().contains("蓝色")&&
        !result.value("reply").toString().contains("untrusted"),"verified facts separately labelled conditional suggestion");
    ok &=check(valid.evaluate(finding,decoded).isEmpty(),"one time only");
    auto stale=get(catalog);++current.epoch;ok &=check(stale.evaluate(finding,decoded).isEmpty(),"live epoch stale");
    auto uncertain=catalog;auto rows=catalog.value("rows").toArray();auto u=b;u["uncertain"]=true;rows.replace(1,u);uncertain["rows"]=rows;
    auto unsure=get(uncertain);ok &=check(unsure.evaluate(finding,decoded).isEmpty(),"uncertain source cannot ground advice");
    auto wrong=get(catalog);auto forged=decoded;auto selections=decoded.value("readEvidenceSelections").toArray();auto second=selections.at(1).toObject();second["literal"]="invented fact";selections.replace(1,second);forged["readEvidenceSelections"]=selections;
    ok &=check(wrong.evaluate(finding,forged).isEmpty(),"forged observation");
    auto alias=get(catalog);auto duplicate=decoded;duplicate["readEvidenceSelections"]=QJsonArray{pick(a),pick(a)};
    ok &=check(alias.evaluate(finding,duplicate).isEmpty(),"cannot duplicate source evidence");
    auto write=get(catalog);auto malicious=decoded;malicious["commands"]=QJsonArray{QJsonObject{{"type","remove"}}};
    ok &=check(write.evaluate(finding,malicious).isEmpty(),"no executable command");
    auto bad=get(catalog);auto proposed=finding;proposed["recommendation"]="invented factual prose";
    ok &=check(bad.evaluate(proposed,decoded).isEmpty(),"candidate cannot supply recommendation prose");
    auto conflict=get(catalog);ok &=check(conflict.evaluate(QJsonObject{{"version",1},{"kind","retain_sample_palette"}},decoded).isEmpty(),"category must match actual facts");
    auto missing=catalog;missing["proofs"]=QJsonArray{proofs.first()};ok &=check(!get(missing).ready(),"incomplete scope proof");
    const auto noAdvisory=QStringLiteral("每个视频的画面是什么颜色");
    ok &=check(!AdviceFinding::ownerGoal(noAdvisory),"plain factual query not advice goal");
    return ok?0:1;
}
