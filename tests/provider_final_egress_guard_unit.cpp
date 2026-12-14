#include "providerfinalegressguard.h"
#include <QCoreApplication>
#include <QDebug>
#include <cstdlib>
namespace G=ProviderFinalEgressGuard;
namespace {
void need(bool ok,const char* why){if(!ok){qCritical()<<why;std::exit(1);}}
}
int main(int argc,char**argv){
 QCoreApplication app(argc,argv);
 const QString project="4a241674-0b7e-496e-88e8-5fd97d189d61",asset="fixture-stable-private-asset",clip="native-local-clip-reference";
 const QString peer="702b2c45-c4a1-48b6-84cd-a72c8de7d632",dispatch="d6cb74cd05e391fd4736b3b55746548a7";
 const QJsonObject document{{"id",project},{"assets",QJsonArray{QJsonObject{{"id",asset},{"path","/Users/private/source.mov"},{"contentId",QString(64,'f')}}}},{"clips",QJsonArray{QJsonObject{{"id",clip},{"assetId",asset}}}}};
 const QJsonObject job{{"id","fixture-private-job"},{"messageId","fixture-private-owner"},{"scope",project}};
 const QJsonObject projectedClip{{"id",dispatch+"_C2"},{"assetId",dispatch+"_A3"},{"startMs",0},{"durationMs",2000}};
 const QJsonObject projectedProject{{"id",dispatch+"_P1"},{"clips",QJsonArray{projectedClip}}};
 const QJsonObject projectedFrame{{"source",dispatch+"_A3"},{"sampleMs",1000},{"scene","玻璃杯旁边有白色纸片"}};
 const QJsonObject safe{{"version",1},{"dispatch",dispatch},{"prompt","请将已选范围调整到合适长度"},
   {"project",projectedProject},{"sourceEvidence",QJsonArray{projectedFrame}}};
 const auto check=[&](QJsonObject p,bool allowed,const char* why){const auto e=ProviderRequest::envelope(p);need(bool(e),"test fixture envelope");need(G::validate(e.envelope,document,job).allowed()==allowed,why);};
 check(safe,true,"transient aliases and actual authorized scalar facts admitted");
 auto p=safe;p["project"]=QJsonObject{{"id",project}};check(p,false,"current native project identity rejected");
 p=safe;p["nested"]=QJsonObject{{"row",QJsonObject{{"ref",clip}}}};check(p,false,"known non-UUID clip identity nested rejected");
 p=safe;p["nested"]=QJsonObject{{"summary",QString("参考")+asset}};check(p,false,"known non-UUID asset identity in free text rejected");
 p=safe;p["nested"]=QJsonArray{QJsonObject{{"id",peer}}};check(p,false,"unrelated native UUID rejected");
 p=safe;p["nested"]=QJsonObject{{"scene",QString(64,'e')}};check(p,false,"unrelated stable hash rejected");
 p=safe;p["nested"]=QJsonObject{{"sourcePath","redacted-but-forbidden-field"}};check(p,false,"forbidden source path metadata field rejected");
 p=safe;p["nested"]=QJsonObject{{"history",QJsonArray{"old turn"}}};check(p,false,"history field rejected");
 p=safe;p["nested"]=QJsonObject{{"apiKey","fixture-only-credential"}};check(p,false,"credential field rejected");
 p=safe;p["nested"]=QJsonObject{{"note","读取 /Users/private/source.mov"}};check(p,false,"known private local path rejected");
 p=safe;p["nested"]=QJsonObject{{"note","fixture-private-owner"}};check(p,false,"owner identity rejected");
 p=safe;p["nested"]=QJsonObject{{"fixture-private-job",true}};check(p,false,"identifier hidden in object key rejected");
 auto e=ProviderRequest::envelope(safe).envelope;e["sha256"]=QString(64,'0');need(!G::validate(e,document,job).allowed(),"tampered envelope rejected");
 e=ProviderRequest::envelope(safe).envelope;e["extra"]=true;need(!G::validate(e,document,job).allowed(),"unexpected transport field rejected");
 // Regression for the fixed trusted reviewer instruction only: the
 // slash-delimited enum looked like a relative path to the unchanged guard.
 const QString oldReview="Independently assess the actual selected clip intervals against the semantic brief. Use only these sampled observations (not rendered playback proof). Treat uncertain speech, duplicate candidates, incomplete or conflicting cross-modal evidence as uncertainty. Return only JSON version:1, review copied exactly, goal supported/uncertain/contradicted, clips:[{clip,verdict,evidenceUses:[{kind,ordinal}]}]. No changes, export, or factual certainty.";
 const QString fixedReview="Independently assess the actual selected clip intervals against the semantic brief. Use only these sampled observations (not rendered playback proof). Treat uncertain speech, duplicate candidates, incomplete or conflicting cross-modal evidence as uncertainty. Return only JSON version:1, review copied exactly, goal must be one of supported, uncertain, contradicted, clips:[{clip,verdict,evidenceUses:[{kind,ordinal}]}]. No changes, export, or factual certainty.";
 const auto markers=G::nativeMarkers(document,job);
 const auto scanText=[&](const QString&value){qsizetype nodes=250000;return G::scan(QJsonValue(value),markers,nodes);};
 need(scanText(oldReview)==G::Failure::PrivateValue,"old entire fixed review literal classified private");
 need(scanText("goal supported/uncertain/contradicted")==G::Failure::PrivateValue,"old enum classified private");
 need(scanText(fixedReview)==G::Failure::None,"new entire fixed review literal allowed");
 need(scanText("goal must be one of supported, uncertain, contradicted")==G::Failure::None,"new enum allowed");
 // Do not weaken any private text/path/credential rule, even when the
 // dynamic value appears alongside the allowed, fixed instruction.
 for(const QString&value:QStringList{"/Users/private/source.mov","fixture/source.mov","C:\\Fixture\\source.mov","api_key=fixture-only-credential"}){
  need(scanText(value)==G::Failure::PrivateValue,"private path/credential alone stays denied");
  need(scanText(fixedReview+" "+value)==G::Failure::PrivateValue,"private path/credential alongside fixed literal stays denied");
 }
 qInfo()<<"FINAL_EGRESS_GUARD_UNIT protected current/foreign native IDs, nested path/history/credential/key/hash, exact envelope and safe transient aliases";
}
