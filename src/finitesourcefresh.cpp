#include "finitesourcefresh.h"
#include "core/analysisinput.h"
#include "core/store.h"
#include "common.h"
#include "legacyscoped.h"
#include "projectroute.h"
#include "priorreference.h"
#include "directionalfreshproof.h"
#include <QFileInfo>
#include <QPointer>
#include <QMutexLocker>
#include <QMutex>
#include <QRegularExpression>

namespace FiniteSourceFresh {
namespace {
constexpr auto markerKey="finiteSourceFreshAtSend";
struct OwnerTicket {QPointer<QObject> studio; QJsonObject marker,source;};
QHash<QString,OwnerTicket> tickets;QMutex mutex;
bool digest(const QString&s){static const QRegularExpression r("^[a-f0-9]{64}$");return r.match(s).hasMatch();}
QString stampHash(const QString&s){return s.isEmpty()?QString{}:ScopeEvidence::promptHash(s);}
QJsonObject mark(const QJsonObject&o){return o.value(markerKey).toObject();}
QJsonObject plan(const QJsonObject&b){return b.value("exactLegacyPlan").toObject();}
QJsonObject cmd(const QJsonObject&b){return plan(b).value("command").toObject();}
QJsonObject row(const QJsonObject&b,const QJsonObject&d){return ScopeEvidence::referenceRow(d,cmd(b).value("clipId").toString());}
QJsonObject source(const QJsonObject&b,const QJsonObject&d){
    const auto r=row(b,d);const auto aid=r.value("assetId").toString();if(r.isEmpty()||aid.isEmpty())return {};
    QJsonObject a;for(auto v:d.value("assets").toArray())if(v.toObject().value("id")==aid){if(!a.isEmpty())return {};a=v.toObject();}
    if(a.isEmpty()||a.value("imported")!=true||!QStringList{"video","audio","image"}.contains(a.value("kind").toString())||
       !digest(a.value("contentId").toString())||plan(b).value("targetRowHash")!=ScopeEvidence::snapshotHash(r)||
       plan(b).value("sourceIdentity")!=LegacyScoped::sourceIdentity(d,r))return {};
    const auto path=a.value("path").toString(),sig=analysisFileSignature(path),stamp=ProposalSourceProof::nativeFileStamp(path);
    const auto f=QFileInfo(path);const auto bytes=f.size();
    if(path.isEmpty()||!f.isFile()||f.canonicalFilePath()!=path||sig.isEmpty()||stamp.isEmpty()||a.value("contentSignature")!=sig||
       bytes<=0||bytes>byteBudget||a.value("size").toInteger(-1)!=bytes)return {};
    return {{"rowId",r.value("id")},{"assetId",aid},{"path",path},{"signature",sig},{"objectStamp",stamp},
        {"bytes",bytes},{"sha256",a.value("contentId")}};
}
QJsonObject makeMarker(const QJsonObject&owner,const QJsonObject&doc,const QJsonObject&s,const QString&nonce){
    const auto b=owner.value("scopeAtSend").toObject(),p=plan(b);
    return {{"version",1},{"state","bound"},{"permitId",nonce},{"projectId",doc.value("id")},{"turnId",owner.value("id")},
        {"ownerHash",ScopeEvidence::promptHash(owner.value("text").toString())},{"scopeHash",ScopeEvidence::snapshotHash(b)},
        {"planHash",ScopeEvidence::snapshotHash(p)},{"beforeHash",ScopeEvidence::snapshotHash(doc)},{"revision",doc.value("revision")},
        {"rowId",s.value("rowId")},{"assetId",s.value("assetId")},{"sha256",s.value("sha256")},{"bytes",s.value("bytes")},
        {"objectStampHash",stampHash(s.value("objectStamp").toString())},{"signatureHash",stampHash(s.value("signature").toString())}};
}
bool ticketsCurrent(QObject*studio,const QJsonObject&m,const QJsonObject&s,bool consume){
    const auto nonce=m.value("permitId").toString();if(nonce.isEmpty()||!studio||s.isEmpty())return false;
    QMutexLocker lock(&mutex);auto it=tickets.find(nonce);
    if(it==tickets.end()||it->studio.isNull()||it->studio.data()!=studio||it->marker!=m||it->source!=s)return false;
    if(consume)tickets.erase(it);return true;
}
bool clear(const QJsonObject&j){
    if(j.value("scope")!=j.value("projectId")||j.value("status")!="running"||j.value("manager").toBool()||j.value("batch").toBool()||
       j.value("analysisOnly").toBool()||j.value("manualTechnical").toBool()||j.value("wantsExport").toBool()||
       j.value("sourceStudy").toBool()||j.value("sceneNarration").toBool()||!j.value("homeManagerId").toString().isEmpty()||
       j.value("typedIntentKey").isString()||j.value("creativeIntentKey").isString()||j.value("localProjectAtSend").isObject()||
       j.value("localProjectCommand").isObject()||j.value("timelineRebuildTarget").isString()||j.value("providerWholeScopeAtSend").isObject()||
       j.value("retryBinding").isObject()||j.value("ownerProjectRoute").toObject().value("switched").toBool()||
       DirectionalFreshProof::directional(j)||DirectionalFreshProof::required(j))return false;
    for(auto k:{"sourcePaths","attachments","guides","handling","acceptedGuides","analysis"})
        if(!j.value(k).toArray().isEmpty())return false;
    return true;
}
QJsonObject ownerBasis(const Store&db,const QJsonObject&j,const QJsonObject&d){
    const auto mid=j.value("messageId").toString(),id=j.value("id").toString(),pid=d.value("id").toString();
    const auto b=j.value("scopeAtSend").toObject(),m=mark(j);
    if((!enabled()&&!j.contains(standardKey))||!required(j)||m.value("version")!=1||m.value("state")!="bound"||
       mid.isEmpty()||id.isEmpty()||pid.isEmpty()||j.value("projectId")!=pid||m.value("projectId")!=pid||
       m.value("turnId")!=mid||m.value("permitId").toString().isEmpty()||!clear(j)||
       j.value("index").toInt()!=0||db.hasRoundEdits(pid,id)||!candidate(b,d)||!ProjectRoute::jobValid(db,j)||
       !ScopeEvidence::matches(b,pid,mid,j.value("prompt").toString(),d)||
       !LegacyScoped::beforeMatches(b,d,j.value("prompt").toString())||!PriorReference::scopedCurrent(db,j,d))return {};
    const auto o=db.get("chat/"+pid,mid),h=db.get("projects",pid);
    if(o.value("id")!=mid||o.value("role")!="user"||o.value("text")!=j.value("prompt")||
       o.value("connectionId")!=j.value("connectionId")||o.value("scopeAtSend")!=b||mark(o)!=m||
       o.value("ownerProjectRoute")!=j.value("ownerProjectRoute")||
       ((j.contains(standardKey)||o.contains(standardKey))&&!standardCurrent(db,j,o))||
       h.value("id")!=pid||h.value("revision")!=d.value("revision")||!h.value("trashedAt").toString().isEmpty())return {};
    const auto s=source(b,d);if(s.isEmpty()||makeMarker(o,d,s,m.value("permitId").toString())!=m)return {};
    return s;
}
}
bool enabled(){return qEnvironmentVariableIntValue("ANTCUT_FINITE_SOURCE_FRESH_ENABLE")==1;}
bool standardAvailable(){return !qEnvironmentVariableIsSet("ANTCUT_FINITE_SOURCE_FRESH_ENABLE");}
bool standardSyntax(const QString&prompt){
    const auto a=LegacyGrammar::parse(prompt);using O=LegacyGrammar::Operation;
    return a.valid&&!a.bareReference&&
        (a.operation==O::Gain||a.operation==O::Keep||a.operation==O::Cut||a.operation==O::Shorten);
}
QJsonObject standardClaim(const QJsonObject&o,const QJsonObject&d){
    const auto b=o.value("scopeAtSend").toObject(),p=plan(b),c=cmd(b);
    const bool bound=standardSyntax(o.value("text").toString())&&candidate(b,d)&&
        QStringList{"volume","trim"}.contains(c.value("type").toString())&&
        LegacyScoped::beforeMatches(b,d,o.value("text").toString());
    return {{"version",1},{"purpose","standard_single_gain_trim"},{"state",bound?"bound":"unbound"},
        {"projectId",d.value("id")},{"revision",d.value("revision")},{"turnId",o.value("id")},
        {"ownerHash",ScopeEvidence::promptHash(o.value("text").toString())},{"scopeHash",ScopeEvidence::snapshotHash(b)},
        {"planHash",ScopeEvidence::snapshotHash(p)},{"connectionId",o.value("connectionId")},
        {"routeHash",ScopeEvidence::snapshotHash(o.value("ownerProjectRoute").toObject())}};
}
bool standardCurrent(const Store&,const QJsonObject&j,const QJsonObject&o){
    const auto m=j.value(standardKey).toObject(),b=j.value("scopeAtSend").toObject();
    const auto route=o.value("ownerProjectRoute").toObject();
    if(route.value("origin")!=j.value("projectId")||route.value("target")!=j.value("projectId")||
       route.value("switched")!=false||route.value("targetRevision")!=b.value("revision")||
       route.value("contextOperands").isArray())return false;
    for(auto k:{"typedIntentKey","creativeIntentKey","localProjectAtSend","localProjectCommand",
                "providerWholeScopeAtSend","sourceUnderstandingPlanAtSend","currentTimelineEvidenceAtSend",
                "standardConsultationAtSend","finiteTimingAtSend","finiteArtifactAtSend","retryBinding",
                "timelineRebuildTarget","detachedGuidance"})
        if(o.contains(k)||j.contains(k))return false;
    if(!j.value("editReview").toObject().isEmpty()||!j.value("exportOptions").toObject().isEmpty())return false;
    return !m.isEmpty()&&o.value(standardKey)==m&&m.value("version")==1&&m.value("purpose")=="standard_single_gain_trim"&&
        m.value("state")=="bound"&&m.value("projectId")==j.value("projectId")&&j.value("scope")==j.value("projectId")&&
        m.value("revision")==b.value("revision")&&m.value("turnId")==j.value("messageId")&&
        m.value("ownerHash")==ScopeEvidence::promptHash(j.value("prompt").toString())&&standardSyntax(j.value("prompt").toString())&&
        m.value("scopeHash")==ScopeEvidence::snapshotHash(b)&&m.value("planHash")==ScopeEvidence::snapshotHash(plan(b))&&
        m.value("connectionId")==j.value("connectionId")&&m.value("routeHash")==ScopeEvidence::snapshotHash(j.value("ownerProjectRoute").toObject())&&
        QStringList{"volume","trim"}.contains(cmd(b).value("type").toString())&&
        required(j)&&required(o)&&mark(j)==mark(o)&&o.value("id")==j.value("messageId")&&o.value("role")=="user"&&
        o.value("text")==j.value("prompt")&&o.value("scopeAtSend")==b&&o.value("connectionId")==j.value("connectionId")&&
        o.value("ownerProjectRoute")==j.value("ownerProjectRoute");
}
bool required(const QJsonObject&o){return o.contains(markerKey);}
bool candidate(const QJsonObject&b,const QJsonObject&d){
    if(b.value("exactLegacyRequired")!=true||plan(b).isEmpty())return false;
    const auto c=cmd(b);
    // Caption-only operations don't claim any underlying media. Removal of
    // a logical text row also has no file backing. No new command types.
    return QStringList{"volume","trim","setFade","split","remove"}.contains(c.value("type").toString())&&
        !row(b,d).value("assetId").toString().isEmpty();
}
QJsonObject freeze(QObject*studio,const QJsonObject&o,const QJsonObject&d,bool localOwner){
    const auto b=o.value("scopeAtSend").toObject();
    if((!enabled()&&!o.contains(standardKey))||!candidate(b,d))return {};
    const QJsonObject denied{{"version",1},{"state","unbound"}};
    if(!studio||!localOwner||o.value("role")!="user"||o.value("id").toString().isEmpty()||
       o.value("connectionId").toString().isEmpty()||o.value("ownerProjectRoute").toObject().value("switched").toBool()||
       o.contains("typedIntentKey")||o.contains("creativeIntentKey")||o.contains("retryBinding")||
       !ScopeEvidence::matches(b,d.value("id").toString(),o.value("id").toString(),o.value("text").toString(),d)||
       !LegacyScoped::beforeMatches(b,d,o.value("text").toString()))return denied;
    const auto s=source(b,d);if(s.isEmpty())return denied;const auto nonce=newId();
    const auto m=makeMarker(o,d,s,nonce);
    for(auto k:{"ownerHash","scopeHash","planHash","beforeHash","sha256","objectStampHash","signatureHash"})if(!digest(m.value(k).toString()))return denied;
    QMutexLocker lock(&mutex);for(auto i=tickets.begin();i!=tickets.end();)if(i->studio.isNull())i=tickets.erase(i);else ++i;
    if(tickets.size()>=32||tickets.contains(nonce))return denied;
    tickets.insert(nonce,{QPointer<QObject>(studio),m,s});return m;
}
void revoke(const QJsonObject&o){
    const auto m=mark(o);const auto nonce=m.value("permitId").toString();if(nonce.isEmpty())return;
    QMutexLocker lock(&mutex);auto i=tickets.find(nonce);if(i!=tickets.end()&&i->marker==m)tickets.erase(i);
}
void revokeForStudio(QObject*studio){
    QMutexLocker lock(&mutex);for(auto i=tickets.begin();i!=tickets.end();)if(i->studio.isNull()||i->studio.data()==studio)i=tickets.erase(i);else ++i;
}
bool ownerCurrent(QObject*studio,const Store&db,const QJsonObject&j,const QJsonObject&d){
    const auto s=ownerBasis(db,j,d);return !s.isEmpty()&&ticketsCurrent(studio,mark(j),s,false);
}
QJsonObject bind(const Store&db,const QJsonObject&j,const QJsonObject&d,const QJsonObject&c){
    const auto s=ownerBasis(db,j,d);if(s.isEmpty())return {};
    const auto id=j.value("id").toString(),pid=d.value("id").toString(),sid=c.value("stepId").toString(),stage=j.value("stage").toString();
    const auto m=mark(j),b=j.value("scopeAtSend").toObject();const auto commands=j.value("commands").toArray(),steps=j.value("scopeBoundSteps").toArray();
    if(sid.isEmpty()||(stage!="execute"&&stage!="finite_source_fresh_proof")||commands!=QJsonArray{c}||steps.size()!=1||
       db.applied(id+"/"+sid)||db.applied("delta/"+pid+"/"+id+"/"+sid)||!db.get("scopedWriteReceipts",id+"/"+sid).isEmpty())return {};
    const auto entry=steps.first().toObject();auto untagged=c;untagged.remove("stepId");
    if(entry.value("stepId")!=sid||entry.value("exactLegacy")!=true||entry.value("command")!=untagged||
       untagged!=cmd(b)||c.value("clipId")!=s.value("rowId")||!ScopeEvidence::planBeforeMatches(j,entry,0,d,{}))return {};
    return {{"version",1},{"jobId",id},{"projectId",pid},{"turnId",j.value("messageId")},{"stepId",sid},
        {"rowId",s.value("rowId")},{"assetId",s.value("assetId")},{"revision",d.value("revision")},{"beforeHash",m.value("beforeHash")},
        {"markerHash",ScopeEvidence::snapshotHash(m)},{"commandHash",ScopeEvidence::snapshotHash(c)},{"entryHash",ScopeEvidence::snapshotHash(entry)},
        {"source",s}};
}
QJsonObject claim(QObject*studio,const Store&db,const QJsonObject&j,const QJsonObject&d,const QJsonObject&c){
    const auto b=bind(db,j,d,c);return !b.isEmpty()&&ticketsCurrent(studio,mark(j),descriptor(b),true)?b:QJsonObject{};
}
QJsonObject descriptor(const QJsonObject&b){return b.value("source").toObject();}
bool matchesWorker(const QJsonObject&b,const ProposalSourceProof::HeldHash&h,qint64 bytes){
    const auto d=descriptor(b);const auto p=h.result;
    return !b.isEmpty()&&h.file&&p.value("ok")==true&&bytes>0&&bytes==d.value("bytes").toInteger(-1)&&
        p.value("bytes")==d.value("bytes")&&p.value("signature")==d.value("signature")&&p.value("sha256")==d.value("sha256")&&
        p.value("objectStamp")==d.value("objectStamp")&&ProposalSourceProof::nativeFileCurrent(h.file,d.value("path").toString(),d.value("objectStamp").toString());
}
QJsonObject receipt(const QJsonObject&b,const QString&nonce){
    const auto s=descriptor(b);if(b.isEmpty()||s.isEmpty()||nonce.isEmpty())return {};
    auto r=b;r.remove("source");r["bindingHash"]=ScopeEvidence::snapshotHash(b);r["permitId"]=nonce;
    r["sha256"]=s.value("sha256");r["bytes"]=s.value("bytes");r["objectStampHash"]=stampHash(s.value("objectStamp").toString());
    r["signatureHash"]=stampHash(s.value("signature").toString());return r;
}
bool receiptMatches(const Store&db,const QJsonObject&j,const QJsonObject&c,const QJsonObject&native){
    const auto m=mark(j),b=j.value("scopeAtSend").toObject(),p=native.value("finiteSourceProof").toObject();
    const auto steps=j.value("scopeBoundSteps").toArray(),commands=j.value("commands").toArray();
    const auto pid=j.value("projectId").toString(),mid=j.value("messageId").toString(),id=j.value("id").toString(),sid=c.value("stepId").toString();
    if(!required(j)||m.value("version")!=1||m.value("state")!="bound"||pid.isEmpty()||mid.isEmpty()||id.isEmpty()||sid.isEmpty()||
       p.value("version")!=1||p.value("permitId").toString().isEmpty()||!digest(p.value("bindingHash").toString())||
       p.value("bindingHash")!=j.value("finiteSourceFreshBindingHash")||p.value("jobId")!=id||p.value("projectId")!=pid||
       p.value("turnId")!=mid||p.value("stepId")!=sid||j.value("scope")!=pid||commands!=QJsonArray{c}||steps.size()!=1||
       m.value("projectId")!=pid||m.value("turnId")!=mid||m.value("ownerHash")!=ScopeEvidence::promptHash(j.value("prompt").toString())||
       m.value("scopeHash")!=ScopeEvidence::snapshotHash(b)||m.value("planHash")!=ScopeEvidence::snapshotHash(plan(b)))return false;
    const auto o=db.get("chat/"+pid,mid),entry=steps.first().toObject();
    auto untagged=c;untagged.remove("stepId");
    return ((!o.contains(standardKey)&&!j.contains(standardKey))||standardCurrent(db,j,o))&&
        o.value("role")=="user"&&o.value("id")==mid&&o.value("text")==j.value("prompt")&&o.value("scopeAtSend")==b&&mark(o)==m&&
        entry.value("exactLegacy")==true&&entry.value("stepId")==sid&&entry.value("command")==untagged&&untagged==cmd(b)&&
        p.value("rowId")==c.value("clipId")&&p.value("rowId")==m.value("rowId")&&p.value("assetId")==m.value("assetId")&&
        p.value("markerHash")==ScopeEvidence::snapshotHash(m)&&p.value("commandHash")==ScopeEvidence::snapshotHash(c)&&
        p.value("entryHash")==ScopeEvidence::snapshotHash(entry)&&p.value("sha256")==m.value("sha256")&&digest(p.value("sha256").toString())&&
        p.value("objectStampHash")==m.value("objectStampHash")&&digest(p.value("objectStampHash").toString())&&
        p.value("signatureHash")==m.value("signatureHash")&&digest(p.value("signatureHash").toString())&&
        p.value("bytes")==m.value("bytes")&&p.value("bytes").toInteger(-1)>0&&p.value("bytes").toInteger(-1)<=byteBudget&&
        p.value("beforeHash")==native.value("beforeHash")&&p.value("beforeHash")==m.value("beforeHash")&&p.value("beforeHash")==b.value("snapshotHash")&&
        p.value("revision")==native.value("beforeRevision")&&p.value("revision")==m.value("revision")&&p.value("revision")==b.value("revision");
}
}
