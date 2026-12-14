#include "finitetiming.h"
#include "core/timingproof.h"
#include "core/analysisinput.h"
#include "core/edits.h"
#include "core/store.h"
#include "scopeevidence.h"
#include "projectroute.h"
#include "legacygrammar.h"
#include "common.h"
#include <QFileInfo>
#include <QPointer>
#include <QMutex>
#include <QMutexLocker>
#include <QHash>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSet>
#include <algorithm>
#include <cmath>

namespace FiniteTiming {
namespace {
constexpr auto marker="finiteTimingAtSend";
constexpr qint64 Budget=2LL*1024*1024*1024;
struct Ticket { QPointer<QObject> studio; QJsonObject certificate; QJsonArray descriptors; std::shared_ptr<ProposalSourceProof::Monitor> monitor; HeldSet held; };
QHash<QString,Ticket> tickets;QMutex mutex;
QJsonObject cert(const QJsonObject&o){return o.value(marker).toObject();}
QJsonObject operation(const QJsonObject&o){return cert(o).value("operation").toObject();}
QString nonce(const QJsonObject&o){return cert(o).value("permitId").toString();}
bool digest(const QJsonValue &v){static const QRegularExpression re("^[a-f0-9]{64}$");return re.match(v.toString()).hasMatch();}
QString compact(QString s){QString out;for(qsizetype i=0;i<s.size();++i){auto c=s.at(i);if(c.isSpace()){auto j=i+1;while(j<s.size()&&s.at(j).isSpace())++j;if(!out.isEmpty()&&j<s.size()&&out.back().isDigit()&&s.at(j).isDigit())out+=u' ';i=j-1;continue;}if(c>=QChar(0xff10)&&c<=QChar(0xff19))c=QChar(ushort(c.unicode()-0xff10+'0'));if(c==u'．')c=u'.';out+=c;}return out;}
QString peel(QString s){static const QRegularExpression r(QStringLiteral("^(?:请帮我|麻烦你|麻烦您|帮我|请你|请|麻烦)"));s.remove(r);return s;}
int ordinal(const QString &s){bool ok=false;const auto n=s.toInt(&ok);const auto r=ok?n:LegacyGrammar::chineseInteger(s);return r>=1&&r<=999?r:-1;}
qint64 rate(const QString &s){if(s=="半")return 500000;bool ok=false;const auto parts=s.split(u'.');if(parts.size()>2)return -1;auto n=parts[0].toLongLong(&ok);if(!ok){if(parts.size()!=1)return -1;n=LegacyGrammar::chineseInteger(parts[0]);}if(n<0||n>10)return -1;qint64 f=0;if(parts.size()==2){auto p=parts[1];if(p.isEmpty()||p.size()>6)return -1;while(p.size()<6)p+=u'0';f=p.toLongLong(&ok);if(!ok)return -1;}const auto ppm=n*1000000+f;return ppm>=100000&&ppm<=10000000?ppm:-1;}
QList<QJsonObject> primary(const QJsonObject &doc,bool explicitPrimary){QList<QJsonObject> out;QSet<QString> ids;for(auto v:doc.value("clips").toArray()){const auto c=v.toObject();const auto id=c.value("id").toString();if(id.isEmpty()||ids.contains(id))return {};ids.insert(id);if(c.value("track")!="video")continue;if(!c.value("videoLane").toString().isEmpty()){if(!explicitPrimary)return {};continue;}if(c.value("disabled").toBool()||c.value("opacity").toDouble(1)<=0)return {};out.append(c);}std::stable_sort(out.begin(),out.end(),[](const auto&a,const auto&b){return a.value("startMs").toInteger()<b.value("startMs").toInteger();});for(qsizetype i=1;i<out.size();++i)if(out[i].value("startMs")==out[i-1].value("startMs"))return {};return out;}
bool fixed(const QString&s){return QStringList{"其他片段不动","其他片段不移动","其他片段保持原位","其他片段保持位置","其余片段不动","其余片段不移动","不移动其他片段","不要移动其他片段","只改倍速不移动片段","不联动","不联动其他片段","不改变其他片段的位置","固定位置","保持位置","保持原位置","不改变位置","保持片段原位","不进行联动","不联动时间线","不调整后续片段"}.contains(s);}
bool neutral(const QString&s){return QStringList{"其他内容不动","其余内容不动","原声不变","保留原声","声音不变","字幕不变","其他片段不改","不导出","不要导出","只保存草稿","别导出"}.contains(s);}
QJsonObject plain(QJsonObject d){d.remove("openedAt");return d;}
QJsonObject restoreClock(QJsonObject d,const QJsonObject &before){d["revision"]=before.value("revision");if(before.contains("updatedAt"))d["updatedAt"]=before.value("updatedAt");else d.remove("updatedAt");return d;}
QJsonArray descriptors(const QJsonObject &d,const QJsonObject &op){
    QStringList ids;if(op.value("kind")=="speed")ids<<op.value("clipId").toString();else if(op.value("kind")=="transition")ids<<op.value("leftClipId").toString()<<op.value("rightClipId").toString();else return {};
    QJsonArray out;QHash<QString,int> assets;QSet<QString> paths,stamps; qint64 sum=0;
    for(const auto&id:ids){const auto row=ScopeEvidence::referenceRow(d,id);const auto aid=row.value("assetId").toString();if(row.isEmpty()||aid.isEmpty())return {};QJsonObject a;for(auto v:d.value("assets").toArray())if(v.toObject().value("id")==aid){if(!a.isEmpty())return {};a=v.toObject();}
        const auto path=a.value("path").toString(),sig=analysisFileSignature(path),stamp=ProposalSourceProof::nativeFileStamp(path);const QFileInfo f(path);const auto n=f.size();
        if(a.value("imported")!=true||a.value("kind")!="video"||!digest(a.value("contentId"))||path.isEmpty()||!f.isFile()||f.canonicalFilePath()!=path||sig.isEmpty()||stamp.isEmpty()||a.value("contentSignature")!=sig||n<=0||n>Budget||a.value("size").toInteger(-1)!=n)return {};
        const QJsonObject binding{{"rowId",id},{"assetId",aid},{"rowHash",ScopeEvidence::snapshotHash(row)},{"assetHash",ScopeEvidence::snapshotHash(a)}};
        if(!digest(binding.value("rowHash"))||!digest(binding.value("assetHash")))return {};
        if(assets.contains(aid)){auto desc=out.at(assets.value(aid)).toObject();if(desc.value("path")!=path||desc.value("signature")!=sig||desc.value("objectStamp")!=stamp||desc.value("bytes")!=n||desc.value("sha256")!=a.value("contentId"))return {};auto rows=desc.value("rows").toArray();rows.append(binding);desc["rows"]=rows;out[assets.value(aid)]=desc;continue;}
        // Different asset IDs aliasing the same path/object are intentionally
        // unbound until a future native identity/alias qualification.
        if(paths.contains(path)||stamps.contains(stamp)||sum>Budget-n)return {};paths.insert(path);stamps.insert(stamp);sum+=n;assets.insert(aid,int(out.size()));
        out.append(QJsonObject{{"path",path},{"signature",sig},{"objectStamp",stamp},{"bytes",n},{"sha256",a.value("contentId")},{"rows",QJsonArray{binding}}});}
    return out;
}
QJsonArray projection(const QJsonArray &d){QJsonArray out;for(auto v:d){const auto x=v.toObject();out.append(QJsonObject{{"rows",x.value("rows")},{"bytes",x.value("bytes")},{"sha256",x.value("sha256")},{"signatureHash",ScopeEvidence::promptHash(x.value("signature").toString())},{"objectStampHash",ScopeEvidence::promptHash(x.value("objectStamp").toString())}});}return out;}
bool ticketValid(const Ticket&t,QObject*studio,const QJsonObject&c,const QJsonArray&d){return !t.studio.isNull()&&t.studio.data()==studio&&t.certificate==c&&t.descriptors==d;}
void cancel(Ticket&t){if(t.monitor)t.monitor->cancelled.store(true,std::memory_order_relaxed);}
QJsonObject expected(const QJsonObject &before,const QJsonObject &j){const auto op=operation(j);auto after=TimingProof::prepare(before,op);return !after.isEmpty()&&TimingProof::verify(before,op,after)?after:QJsonObject{};}
}
Parsed parse(const QString&owner,const QJsonObject&doc){
    const auto compacted=peel(compact(owner));
    // Recognition is a refusal latch, never a grant. Only anchored exact
    // current ordinal syntax can become bound. Questions/negations/extra
    // actions do not become operations even if they contain timing words.
    static const QRegularExpression lead(QStringLiteral("^(?:把|将|给|在|于)?第[0-9零〇一二两三四五六七八九十百千]+(?:段|个)"));
    const bool candidate=lead.match(compacted).hasMatch()&&(containsAny(compacted,{"倍速","变速","叠化","转场"})||(compacted.contains("倍")&&containsAny(compacted,{"调成","调整为","设为","改成","改为"})));
    if(!candidate)return {};
    const auto invalid=[](){return Parsed{Status::Invalid,{}};};
    if(owner.size()>512||doc.value("clips").toArray().size()>512||doc.value("assets").toArray().size()>512||QJsonDocument(doc).toJson(QJsonDocument::Compact).size()>8*1024*1024||owner.contains(QChar::Null)||compacted.contains(QRegularExpression(QStringLiteral("[？?「」『』“”‘’\"]"))))return invalid();
    auto clauses=compacted.split(QRegularExpression(QStringLiteral("[，,。；;！!\\n]")),Qt::SkipEmptyParts);if(clauses.isEmpty()||clauses.size()>4)return invalid();
    const auto first=clauses.takeFirst();bool noRipple=false,soundHold=false;for(auto c:clauses){if(fixed(c))noRipple=true;else if(!neutral(c))return invalid();else if(QStringList{"原声不变","保留原声","声音不变"}.contains(c))soundHold=true;}
    static const QString num=QStringLiteral("([0-9]+|[零〇一二两三四五六七八九十百千]+)");
    static const QRegularExpression sp(QStringLiteral("^(?:把|将|给)?第")+num+QStringLiteral("(?:段|个)(主轨)?(?:视频|画面|镜头)(?:的)?(?:倍速|速度)?(?:调成|调整为|调到|设为|设置为|改成|改为|变速为|变为|变成)([0-9]+(?:\\.[0-9]{1,6})?|[零〇一二两三四五六七八九十]+|半)倍(?:速)?$"));
    const auto sm=sp.match(first);QJsonObject op;
    if(sm.hasMatch()){
        if(!noRipple||soundHold)return invalid();const auto n=ordinal(sm.captured(1));const auto clips=primary(doc,!sm.captured(2).isEmpty());if(n<=0||n>clips.size())return invalid();const auto target=clips.at(n-1);
        const auto speed=target.contains("speed")?target.value("speed").toDouble(-1):1.;if(!std::isfinite(speed)||speed<.1||speed>10)return invalid();const auto old=qRound64(speed*1000000),next=rate(sm.captured(3));const auto len=target.value("durationMs").toInteger(-1);if(len<=0||len>2147483647LL||next<0)return invalid();
        const auto span=target.contains("sourceDurationMs")?target.value("sourceDurationMs").toInteger(-1):qRound64(len*speed);
        op={{"kind","speed"},{"clipId",target.value("id")},{"sourceInMs",target.value("inMs")},{"sourceSpanMs",span},{"oldRatePpm",old},{"ratePpm",next}};
    }else{
        static const QRegularExpression tr(QStringLiteral("^(?:在|于|给)第")+num+QStringLiteral("(?:段|个)(主轨)?(?:视频|画面|镜头)?(?:和|与|跟)第")+num+QStringLiteral("(?:段|个)(主轨)?(?:视频|画面|镜头)(?:的)?(?:交界|切点|接缝)(?:处)?(?:添加|加上|加|设置|使用)([0-9]+(?:\\.[0-9]{1,3})?|[零〇一二两三四五六七八九十百千]+|半)(毫秒|秒钟|秒)(?:的)?(?:叠化(?:转场)?|转场叠化)$"));
        const auto tm=tr.match(first);if(!tm.hasMatch())return invalid();const auto n=ordinal(tm.captured(1)),m=ordinal(tm.captured(3));const auto clips=primary(doc,!tm.captured(2).isEmpty()||!tm.captured(4).isEmpty());if(n<=0||m!=n+1||m>clips.size())return invalid();const auto ms=LegacyGrammar::milliseconds(tm.captured(5),tm.captured(6));if(ms<=0)return invalid();
        op={{"kind","transition"},{"leftClipId",clips.at(n-1).value("id")},{"rightClipId",clips.at(m-1).value("id")},{"atMs",clips.at(m-1).value("startMs")},{"preset","dissolve"},{"durationMs",ms}};
    }
    // Parse only builds a bounded native candidate. Rust independently
    // proves the whole shadow at actual execution/receipt, not at send.
    if(TimingProof::prepare(doc,op).isEmpty())return invalid();return {Status::Bound,op};
}
bool enabled(){return qEnvironmentVariableIntValue("ANTCUT_FINITE_TIMING_ENABLE")==1;}
bool requested(const QJsonObject&o){return o.contains(marker);}
QString receiptSpace(){return "finiteTimingReceipts";}
QString step(const QJsonObject&j){const auto sid=cert(j).value("stepId").toString(),jid=j.value("id").toString();return sid.isEmpty()||jid.isEmpty()?QString():jid+"/"+sid;}
QJsonObject command(const QJsonObject&j){const auto c=cert(j);return {{"type","finiteTimingNative"},{"operation",c.value("operation")},{"stepId",c.value("stepId")}};}
QJsonObject freeze(QObject *studio,const QJsonObject&owner,const QJsonObject&doc,const QString&jid,quint64 epoch){
    if(!enabled()||!studio||jid.isEmpty()||owner.value("id").toString().isEmpty()||owner.value("role")!="user"||owner.value("connectionId")!="local")return {};
    const auto p=parse(owner.value("text").toString(),doc);const auto h=ScopeEvidence::snapshotHash(doc);if(p.status!=Status::Bound||!digest(h))return {};const auto d=descriptors(doc,p.operation);if(d.isEmpty())return {};
    const QJsonObject c{{"version",1},{"state","bound"},{"permitId",newId()},{"jobId",jid},{"projectId",doc.value("id")},{"turnId",owner.value("id")},{"ownerHash",ScopeEvidence::promptHash(owner.value("text").toString())},{"snapshotHash",h},{"revision",doc.value("revision")},{"epoch",qint64(epoch)},{"stepId",newId()},{"operation",p.operation},{"sources",projection(d)}};
    QMutexLocker lock(&mutex);for(auto i=tickets.begin();i!=tickets.end();)if(i->studio.isNull()){cancel(*i);i=tickets.erase(i);}else ++i;
    if(tickets.size()>=32||tickets.contains(c.value("permitId").toString()))return {};tickets.insert(c.value("permitId").toString(),Ticket{QPointer<QObject>(studio),c,d,{},{}});return c;
}
bool current(QObject*studio,const Store&db,const QJsonObject&j,const QJsonObject&doc,quint64 epoch){
    const auto c=cert(j);const auto jid=j.value("id").toString(),pid=doc.value("id").toString(),mid=j.value("messageId").toString(),key=step(j),stage=j.value("stage").toString();
    if(!enabled()||!studio||!requested(j)||c.value("version")!=1||c.value("state")!="bound"||jid.isEmpty()||pid.isEmpty()||mid.isEmpty()||key.isEmpty()||j.value("status")!="running"||j.value("scope")!=pid||j.value("projectId")!=pid||j.value("connectionId")!="local"||c.value("jobId")!=jid||c.value("projectId")!=pid||c.value("turnId")!=mid||c.value("epoch")!=qint64(epoch)||c.value("revision")!=doc.value("revision")||c.value("snapshotHash")!=ScopeEvidence::snapshotHash(doc)||!digest(c.value("snapshotHash"))||c.value("ownerHash")!=ScopeEvidence::promptHash(j.value("prompt").toString())||!QStringList{"finite_timing_prepare","finite_timing_hash","finite_timing_execute"}.contains(stage)||j.value("index").toInt()!=0||j.value("manager").toBool()||j.value("batch").toBool()||j.value("analysisOnly").toBool()||j.value("sourceStudy").toBool()||j.value("sceneNarration").toBool()||j.value("wantsExport").toBool()||j.value("autoName").toBool()||!j.value("requiresTimelineEdit").toBool()||j.contains("typedIntentKey")||j.contains("creativeIntentKey")||j.value("retryBinding").isObject()||j.value("scopeAtSend").isObject()||j.value("providerWholeScopeAtSend").isObject()||j.value("sourceScopeCertificate").isObject()||!ProjectRoute::jobValid(db,j)||db.get("jobs",jid)!=j||db.hasRoundEdits(pid,jid)||db.applied(key)||db.applied("delta/"+pid+"/"+key)||!db.get(receiptSpace(),key).isEmpty())return false;
    for(auto k:{"attachments","guides","handling","acceptedGuides","sourcePaths","analysis"})if(!j.value(k).toArray().isEmpty())return false;
    if(stage=="finite_timing_prepare"?!j.value("commands").toArray().isEmpty():j.value("commands").toArray()!=QJsonArray{command(j)})return false;
    const auto owner=db.get("chat/"+pid,mid),head=db.get("projects",pid);const auto p=parse(j.value("prompt").toString(),doc);const auto d=descriptors(doc,p.operation);
    if(owner.value("role")!="user"||owner.value("id")!=mid||owner.value("text")!=j.value("prompt")||owner.value("connectionId")!="local"||cert(owner)!=c||head.value("id")!=pid||head.value("revision")!=doc.value("revision")||!head.value("trashedAt").toString().isEmpty()||p.status!=Status::Bound||p.operation!=operation(j)||d.isEmpty()||projection(d)!=c.value("sources").toArray())return false;
    QMutexLocker lock(&mutex);auto it=tickets.constFind(nonce(j));return it!=tickets.constEnd()&&ticketValid(*it,studio,c,d)&&(!it->monitor||!it->monitor->cancelled.load(std::memory_order_relaxed))&&(stage!="finite_timing_execute"||it->held.valid);
}
HashInput beginHash(QObject*studio,const Store&db,const QJsonObject&j,const QJsonObject&doc,quint64 epoch){
    if(j.value("stage")!="finite_timing_hash"||!current(studio,db,j,doc,epoch))return {};QMutexLocker lock(&mutex);auto it=tickets.find(nonce(j));if(it==tickets.end()||it->monitor)return {};it->monitor=std::make_shared<ProposalSourceProof::Monitor>();return {it->descriptors,it->monitor};
}
HeldSet hash(HashInput in){HeldSet out;if(!in.monitor||in.descriptors.isEmpty()||in.descriptors.size()>2)return out;qint64 remaining=Budget;
    for(auto v:in.descriptors){const auto d=v.toObject();const auto n=d.value("bytes").toInteger(-1);if(n<=0||n>remaining)return {};auto h=ProposalSourceProof::hashHeld(d,in.monitor,remaining);if(!h.file||h.result.value("ok")!=true||h.result.value("bytes")!=n||h.result.value("sha256")!=d.value("sha256")||h.result.value("signature")!=d.value("signature")||h.result.value("objectStamp")!=d.value("objectStamp"))return {};out.files.append(h.file);remaining-=n;}
    out.descriptors=in.descriptors;out.proof=projection(in.descriptors);out.valid=!in.monitor->cancelled.load(std::memory_order_relaxed);return out;
}
bool heldCurrent(const HeldSet&s){if(!s.valid||s.descriptors.isEmpty()||s.files.size()!=s.descriptors.size()||s.proof!=projection(s.descriptors))return false;for(qsizetype i=0;i<s.files.size();++i){const auto d=s.descriptors.at(i).toObject();if(!ProposalSourceProof::nativeFileCurrent(s.files.at(i),d.value("path").toString(),d.value("objectStamp").toString()))return false;}return true;}
bool acceptHash(QObject*studio,const Store&db,const QJsonObject&j,const QJsonObject&doc,quint64 epoch,const HeldSet&set,const std::shared_ptr<ProposalSourceProof::Monitor>&monitor){
    if(j.value("stage")!="finite_timing_hash"||!monitor||monitor->cancelled.load(std::memory_order_relaxed)||!current(studio,db,j,doc,epoch)||!heldCurrent(set))return false;QMutexLocker lock(&mutex);auto it=tickets.find(nonce(j));if(it==tickets.end()||it->monitor!=monitor||it->descriptors!=set.descriptors||it->held.valid||set.proof!=cert(j).value("sources").toArray())return false;
    qint64 n=0;for(auto v:set.descriptors)n+=v.toObject().value("bytes").toInteger();if(monitor->bytesRead.load(std::memory_order_relaxed)!=n)return false;it->held=set;return true;
}
bool inFlight(QObject*studio,const QJsonObject&j){QMutexLocker lock(&mutex);auto it=tickets.constFind(nonce(j));return it!=tickets.constEnd()&&it->studio.data()==studio&&it->certificate==cert(j)&&it->monitor&&!it->held.valid&&!it->monitor->cancelled.load(std::memory_order_relaxed);}
HeldSet consume(QObject*studio,const Store&db,const QJsonObject&j,const QJsonObject&doc,quint64 epoch){if(j.value("stage")!="finite_timing_execute"||!current(studio,db,j,doc,epoch))return {};QMutexLocker lock(&mutex);auto it=tickets.find(nonce(j));if(it==tickets.end()||!heldCurrent(it->held))return {};auto held=it->held;tickets.erase(it);return held;}
void revoke(const QJsonObject&o){QMutexLocker lock(&mutex);auto i=tickets.find(nonce(o));if(i!=tickets.end()&&i->certificate==cert(o)){cancel(*i);tickets.erase(i);}}
void revokeForStudio(QObject*studio){QMutexLocker lock(&mutex);for(auto i=tickets.begin();i!=tickets.end();)if(i->studio.isNull()||i->studio.data()==studio){cancel(*i);i=tickets.erase(i);}else ++i;}
QJsonObject shadow(const QJsonObject&j,const QJsonObject&doc){return expected(doc,j);}
QJsonObject receipt(const Store&db,const QJsonObject&j,const QJsonObject&before,const QJsonObject&after,const QJsonArray&patch){
    const auto c=cert(j);const auto pid=before.value("id").toString(),jid=j.value("id").toString();const auto planned=expected(before,j),plainAfter=restoreClock(after,before);
    if(planned.isEmpty()||plain(planned)!=plain(plainAfter)||patch.isEmpty()||Edit::diff(before,planned)!=patch||after.value("revision").toInteger(-1)!=before.value("revision").toInteger(-3)+1||c.value("snapshotHash")!=ScopeEvidence::snapshotHash(before)||c.value("sources").toArray().isEmpty())return {};
    const auto hist=db.history(pid,1,false),native=db.undoEntries(pid,false,false);if(hist.size()!=1||native.size()!=1||!db.hasSingleActiveAIRoundEdit(pid,jid))return {};const auto h=hist.first().toObject(),n=native.first().toObject();if(h.value("roundId")!=jid||h.value("actor")!="AI"||h.value("undone").toBool()||h.value("seq").toInteger(-1)<=0||n.value("seq")!=h.value("seq")||n.value("patch")!=patch)return {};
    QJsonObject r{{"version",1},{"projectId",pid},{"jobId",jid},{"stepId",c.value("stepId")},{"turnId",c.value("turnId")},{"ownerHash",c.value("ownerHash")},{"certificateHash",ScopeEvidence::snapshotHash(c)},{"operationHash",ScopeEvidence::snapshotHash(operation(j))},{"sources",c.value("sources")},{"beforeHash",c.value("snapshotHash")},{"afterHash",ScopeEvidence::snapshotHash(after)},{"beforeRevision",before.value("revision")},{"afterRevision",after.value("revision")},{"seq",h.value("seq")},{"patchHash",ScopeEvidence::snapshotHash(QJsonObject{{"patch",patch}})},{"beforeUpdatedAtPresent",before.contains("updatedAt")}};if(before.contains("updatedAt"))r["beforeUpdatedAt"]=before.value("updatedAt");return r;
}
bool committed(const Store&db,const QJsonObject&j){
    const auto c=cert(j);const auto pid=j.value("projectId").toString(),jid=j.value("id").toString(),mid=j.value("messageId").toString(),key=step(j);if(!requested(j)||c.value("version")!=1||c.value("state")!="bound"||pid.isEmpty()||jid.isEmpty()||mid.isEmpty()||key.isEmpty()||j.value("scope")!=pid||j.value("connectionId")!="local"||c.value("projectId")!=pid||c.value("jobId")!=jid||c.value("turnId")!=mid||!db.applied(key)||!db.applied("delta/"+pid+"/"+key)||!db.hasSingleActiveAIRoundEdit(pid,jid)||j.value("commands").toArray()!=QJsonArray{command(j)})return false;
    const auto owner=db.get("chat/"+pid,mid),actual=db.get("documents",pid),r=db.get(receiptSpace(),key);if(owner.value("role")!="user"||owner.value("text")!=j.value("prompt")||owner.value("connectionId")!="local"||cert(owner)!=c||c.value("ownerHash")!=ScopeEvidence::promptHash(j.value("prompt").toString())||r.value("afterHash")!=ScopeEvidence::snapshotHash(actual)||r.value("afterRevision")!=actual.value("revision")||!r.value("beforeUpdatedAtPresent").isBool()||r.value("sources")!=c.value("sources"))return false;
    const auto entries=db.undoEntries(pid,false,false);if(entries.size()!=1)return false;const auto patch=entries.first().toObject().value("patch").toArray();auto before=actual;if(Edit::replay(before,patch,true)!=0)return false;before["revision"]=r.value("beforeRevision");if(r.value("beforeUpdatedAtPresent").toBool()){if(!r.contains("beforeUpdatedAt"))return false;before["updatedAt"]=r.value("beforeUpdatedAt");}else before.remove("updatedAt");
    const auto p=parse(j.value("prompt").toString(),before);if(p.status!=Status::Bound||p.operation!=operation(j))return false;auto forward=before;if(Edit::replay(forward,patch,false)!=0||plain(forward)!=plain(restoreClock(actual,before)))return false;return !r.isEmpty()&&receipt(db,j,before,actual,patch)==r;
}
}
