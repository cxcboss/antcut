#include "providerreadalias.h"
#include <iostream>
#include <stdexcept>
namespace A=ProviderReadAlias;
static void check(bool ok,const char*m){if(!ok)throw std::runtime_error(m);}
static QString id(QString prefix){return prefix+"-1111-2222-3333-444444444444";}
int main(){try{
 const QString pid=id("11111111"),turn=id("22222222"),jobId=id("33333333"),aid=id("44444444");
 const QJsonObject publicDoc{{"id",pid},{"revision",4},{"name","PRIVATE SYNTHETIC"},{"assets",QJsonArray{QJsonObject{{"id",aid},{"path","/private/synthetic/not-forwarded.mov"}}}},{"clips",QJsonArray{}}};
 auto doc=publicDoc;doc["id"]=jobId;doc["revision"]=0;doc["internalTimelineDraft"]=true;
 const QJsonObject scope{{"strict",true},{"ranges",QJsonObject{{aid,QJsonArray{QJsonObject{{"startMs",0},{"endMs",4000}}}}}}};
 const QJsonObject job{{"id",jobId},{"scope",pid},{"projectId",jobId},{"timelineRebuildTarget",pid},{"creativeDraft",true},{"messageId",turn},{"prompt","当前画面实际有什么，先给我建议。"},{"sourceScopeCertificate",QJsonObject{{"kind","read"},{"projectId",pid}}},{"readEvidenceScope",scope}};
 const QJsonObject actualRow{{"id","local-observation-01"},{"source","A1"},{"assetId",aid},{"modality","visual_scene"},{"startMs",0},{"endMs",2000},{"literal","Red ceramic pot"},{"uncertain",false},{"timeDomain","source"}};
 const QJsonObject mode{{"version",1},{"strict",true},{"visualScene",true}};
 const QJsonObject catalog{{"version",1},{"projectId",jobId},{"turnId",turn},{"revision",0},{"scopeHash",ScopeEvidence::snapshotHash(scope)},{"modes",mode},{"rows",QJsonArray{actualRow}},
    {"requirements",QJsonArray{QJsonObject{{"assets",QJsonArray{aid}},{"speech",false},{"visualText",false},{"visualScene",true}}}}};
 const QJsonObject authorized{{"prompt",job.value("prompt")},{"project",QJsonObject{{"id",jobId},{"revision",0}}},{"creativeAuthority",true},{"creativeStudyOnly",true},{"sourceStudy",true},{"readEvidence",ProviderRequest::readEvidence(ReadEvidence::projection(catalog))}};
 auto native=ProviderRequest::envelope(authorized);check(bool(native)&&!ProviderFinalEgressGuard::validate(native.envelope,doc,job).allowed(),"original raw stable identity guard remains false");
 A::Basis basis{pid,jobId,turn,jobId,ScopeEvidence::snapshotHash(publicDoc),ScopeEvidence::snapshotHash(doc),ScopeEvidence::snapshotHash(scope),ScopeEvidence::snapshotHash(catalog),4,0,0};auto live=basis;
 const auto nonce=A::freshNonce();const auto now=[&]()->std::optional<A::Basis>{return live;};
 auto grant=A::Frozen::freeze(authorized,publicDoc,doc,job,scope,catalog,basis,now,nonce);check(grant.ready(),"pure exact read alias freeze");
 const auto wire=grant.payload();const auto evidence=wire.value("readEvidence").toObject();const auto row=evidence.value("observations").toArray().first().toObject();
 check(wire.value("project").toObject().value("id")==nonce+"_P1"&&evidence.value("turnId")==nonce&&row.value("source")==nonce+"_S1"&&row.value("id")==nonce+"_O1","aliases distinct and current");
 check(evidence.value("selectionPurposes").toArray().first().toObject().value("sources").toArray()==QJsonArray{nonce+"_S1"},"purpose closure");
 const auto packed=ProviderRequest::envelope(wire);check(bool(packed)&&ProviderFinalEgressGuard::validate(packed.envelope,doc,job).allowed(),"actual unchanged final guard positive");
 QJsonObject selection;for(auto k:{"id","modality","startMs","endMs","literal"})selection[k]=row.value(k);
 const QJsonObject reply{{"reply","only observation"},{"commands",QJsonArray{}},{"creativeReadRawCommands",QJsonArray{}},{"readEvidenceRejected",false},{"readOnlyDisposition","answer"},{"readEvidenceSelections",QJsonArray{selection}}};
 const auto decoded=grant.decode(reply);check(decoded.value("readEvidenceSelections").toArray().first().toObject().value("id")==actualRow.value("id")&&!decoded.isEmpty()&&grant.decode(reply).isEmpty(),"exact unalias once for native read only");
 const auto fresh=[&](){return A::Frozen::freeze(authorized,publicDoc,doc,job,scope,catalog,basis,now,nonce);};
 for(auto key:{"commands","creativeReadRawCommands","managerLookups","completionCheck"}){
  auto bad=reply;bad[key]=QJsonArray{QJsonObject{{"type","remove"}}};auto g=fresh();check(g.ready()&&g.decode(bad).isEmpty(),"nonread command/lookup/verification rejected");}
 for(auto key:{"id","literal","modality","startMs","endMs"}){
  auto bad=reply;auto x=selection;x[key]="foreign";bad["readEvidenceSelections"]=QJsonArray{x};auto g=fresh();check(g.ready()&&g.decode(bad).isEmpty(),"wrong alias, literal, time or modality rejected");}
 auto stale=fresh();live.publicRevision++;check(!stale.ready()&&stale.decode(reply).isEmpty(),"stale revision refuses read result");live=basis;
 auto staleScratch=fresh();live.scratchRevision++;check(!staleScratch.ready()&&staleScratch.decode(reply).isEmpty(),"stale internal read copy refuses result");live=basis;
 auto bad=authorized;bad["history"]=QJsonArray{"unrelated"};check(!A::Frozen::freeze(bad,publicDoc,doc,job,scope,catalog,basis,now,nonce).ready(),"strict purpose allowlist");
 auto badJob=job;badJob["sourceScopeCertificate"]=QJsonObject{{"kind","edit"}};check(!A::Frozen::freeze(authorized,publicDoc,doc,badJob,scope,catalog,basis,now,nonce).ready(),"no edit authority via read alias");
 std::cout<<"PASS strict private read alias, actual unchanged egress guard, one-use observation closure, zero write (synthetic catalog only)\n";return 0;
}catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}}
