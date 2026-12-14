#include "finiteartifact.h"
#include "clausecertificate.h"
#include "legacygrammar.h"
#include "scopeevidence.h"
#include "projectroute.h"
#include "core/store.h"
#include "core/edits.h"
#include "media/generatedgraphics.h"
#include "common.h"
#include <QPointer>
#include <QMutex>
#include <QMutexLocker>
#include <QRegularExpression>
#include <QSet>
#include <algorithm>
#include <cmath>

namespace FiniteArtifact {
namespace {
struct Ticket { QPointer<QObject> studio; QJsonObject certificate; };
QHash<QString,Ticket> tickets; QMutex ticketMutex;
const auto maxTime=2147483647LL;
QString compact(QString s){
    QString result;
    for(qsizetype i=0;i<s.size();++i){
        auto c=s.at(i);if(c.isSpace()){
            auto j=i+1;while(j<s.size()&&s.at(j).isSpace())++j;
            if(!result.isEmpty()&&j<s.size()&&result.back().isDigit()&&s.at(j).isDigit())result+=u' ';
            i=j-1;continue;
        }
        if(c>=QChar(0xff10)&&c<=QChar(0xff19))c=QChar(ushort(c.unicode()-0xff10+'0'));
        if(c==u'．')c=u'.';result+=c;
    }return result;
}
QString peelRequest(QString s){
    static const QRegularExpression pre(QStringLiteral("^(?:请帮我|麻烦你|麻烦您|帮我|请你|请|麻烦)"));
    s.remove(pre);return s;
}
struct Parts { QStringList clauses; bool complete=false; };
Parts split(const QString&text){
    Parts p;if(text.isEmpty()||text.size()>512||text.contains(QChar::Null))return p;
    qsizetype start=0;QChar close;bool question=false;
    auto push=[&](qsizetype end){const auto c=text.mid(start,end-start).trimmed();if(!c.isEmpty())p.clauses.append(c);};
    for(qsizetype n=0;n<text.size();++n){
        const auto c=text.at(n);
        if(!close.isNull()){if(c==close)close={};continue;}
        close=ClauseCertificate::quoteEnd(c);if(!close.isNull())continue;
        if(c==u'？'||c==u'?')question=true;
        if(QStringLiteral("，,。；;！!？?\n").contains(c)){push(n);start=n+1;}
        if(p.clauses.size()>8)return p;
    }
    push(text.size());p.complete=close.isNull()&&!question&&!p.clauses.isEmpty()&&p.clauses.size()<=8;return p;
}
QString operationRoot(){return QStringLiteral("(?:添加|新增|加上|放置)(?:一条|一个|一张)?(?:文字标签|文本标签|文字贴纸)");}
bool candidate(const QString&clause){
    // Candidate is only a refusal latch: anchored direct artifact syntax,
    // not a write grant. Unknown material remains unbound.
    if(clause.isEmpty()||!ClauseCertificate::quoteEnd(clause.at(0)).isNull())return false;
    const auto head=peelRequest(compact(clause));
    static const QRegularExpression c(QStringLiteral("^(?:(?:在|于)(?:当前|本)?(?:时间线|时间轴)[^「『“‘\"]{0,100})?")+operationRoot());
    return c.match(head).hasMatch();
}
struct Literal { QString prefix,title,suffix; bool ok=false; };
Literal literal(const QString&clause){
    qsizetype start=-1,end=-1;QChar close;
    for(qsizetype i=0;i<clause.size();++i){
        const auto c=clause.at(i);
        if(start<0){close=ClauseCertificate::quoteEnd(c);if(!close.isNull())start=i;}
        else if(end<0&&c==close)end=i;
        else if(end>=0&&!ClauseCertificate::quoteEnd(c).isNull())return {};
    }
    if(start<0||end<=start+1)return {};
    const auto value=clause.mid(start+1,end-start-1);
    if(value.isEmpty()||value.size()>42||value.simplified()!=value)return {};
    for(auto c:value)if(c.category()==QChar::Other_Control||c.category()==QChar::Other_Format)return {};
    return {peelRequest(compact(clause.left(start))),value,compact(clause.mid(end+1)),true};
}
struct Amount { QString raw,unit; bool half=false,valid=false; };
Amount amount(const QString&text){
    static const QRegularExpression r(QStringLiteral("^(?:第)?([0-9]+(?:\\.[0-9]+)?|[零〇一二两三四五六七八九十百千]+|半)(毫秒|秒钟|秒|分钟)?(半)?$"));
    const auto m=r.match(text);if(!m.hasMatch())return {};
    return {m.captured(1),m.captured(2),!m.captured(3).isEmpty(),true};
}
qint64 millis(const Amount&a,const QString&fallback={},bool zero=false){
    if(!a.valid)return -1;
    const auto unit=a.unit.isEmpty()?fallback:a.unit;if(unit.isEmpty())return -1;
    if(zero&&!a.half&&QStringList{"0","0.0","零","〇"}.contains(a.raw))return 0;
    // Existing exact-unit grammar; no approximate rounding or inferred units.
    return LegacyGrammar::milliseconds(a.raw,unit,a.half);
}
struct Range { qint64 first=-1,last=-1,tail=-1; bool valid=false; };
Range range(QString text){
    text=peelRequest(text);
    static const QRegularExpression display(QStringLiteral("^显示(?:在|于)"));
    if(display.match(text).hasMatch())text.replace(display,"在");
    static const QRegularExpression prefix(QStringLiteral("^(?:在|于)(?:当前|本)?(?:时间线|时间轴)(?:的)?"));
    const auto pm=prefix.match(text);if(!pm.hasMatch())return {};
    text.remove(0,pm.capturedLength());
    if(text.endsWith("显示"))text.chop(2);
    if(text.endsWith("区间"))text.chop(2);
    if(text.endsWith("内"))text.chop(1);
    static const QRegularExpression last(QStringLiteral("^(?:最后|末尾|结尾)(.+)$"));
    const auto lm=last.match(text);
    if(lm.hasMatch()){
        const auto n=millis(amount(lm.captured(1)));
        return n>0?Range{-1,-1,n,true}:Range{};
    }
    if(text.startsWith("从"))text.remove(0,1);
    static const QRegularExpression sep(QStringLiteral("(?:到|至|～|~|—)"));
    const auto m=sep.match(text);if(!m.hasMatch()||sep.match(text,m.capturedEnd()).hasMatch())return {};
    const auto a=amount(text.left(m.capturedStart())),b=amount(text.mid(m.capturedEnd()));
    const auto first=millis(a,b.unit,true),end=millis(b,a.unit);
    return first>=0&&end>first?Range{first,end,-1,true}:Range{};
}
bool protect(QString s){
    s=peelRequest(s);
    if(QStringList{"不导出","先不导出","不要导出","别导出","只保存草稿","仅保存草稿","只改草稿"}.contains(s))return true;
    if(QStringList{"其他片段不动","其余片段不动","其他内容不动","其余内容不动","其他片段不改","其余片段保持不变",
                   "原有片段不改","保留其他片段","保留其余片段"}.contains(s))return true;
    static const QRegularExpression verb(QStringLiteral("^(?:保留|保持|不改|不要改|别改|别动|不调整)"));
    static const QRegularExpression tail(QStringLiteral("(?:保持不变|保持原样|不变|原样|不动|别动|不改)$"));
    const auto v=verb.match(s),t=tail.match(s);
    if(!v.hasMatch()&&!t.hasMatch())return false;
    if(t.hasMatch())s.chop(t.capturedLength());
    if(v.hasMatch())s.remove(0,v.capturedLength());
    static const QRegularExpression join(QStringLiteral("(?:、|以及|和|与|及)"));
    static const QRegularExpression existing(QStringLiteral("^(?:所有|原有|现有|已有|原)"));
    const auto roles=s.split(join,Qt::KeepEmptyParts);if(roles.isEmpty())return false;
    for(auto role:roles){
        // A hold for existing visual/aural peers protects them, never
        // implicitly grants another action or a new decoration.
        const QStringList allowed{"画面","视频","镜头","字幕","音轨","原声","原声音轨","声轨","原音","配乐","音乐","背景音乐","旁白","配音","音效","画布","比例","格式"};
        if(!allowed.contains(role))role.remove(existing);
        if(!allowed.contains(role))return false;
    }
    return true;
}
bool enabledRow(const QJsonObject&c){return !c.value("disabled").toBool()&&c.value("opacity").toDouble(1)>0;}
bool exactGeometry(const QJsonObject&doc,Range&r){
    const auto rows=doc.value("clips").toArray(),assets=doc.value("assets").toArray();
    if(doc.value("id").toString().isEmpty()||!doc.value("revision").isDouble()||doc.value("revision").toInteger(-1)<0||
       rows.isEmpty()||rows.size()>512||assets.size()>512||doc.value("fps").toDouble()<=0)return false;
    QSet<QString> rowIds,assetIds;QHash<QString,QJsonObject> source;
    for(auto v:assets){auto a=v.toObject();const auto id=a.value("id").toString();if(id.isEmpty()||assetIds.contains(id))return false;assetIds.insert(id);source.insert(id,a);}
    QList<QPair<qint64,qint64>> picture; qint64 allEnd=0;
    for(auto v:rows){
        const auto c=v.toObject();const auto id=c.value("id").toString(),track=c.value("track").toString();
        if(id.isEmpty()||rowIds.contains(id)||track.isEmpty())return false;rowIds.insert(id);
        const auto start=c.value("startMs").toInteger(-1),dur=c.value("durationMs").toInteger(-1);
        if(start<0||dur<=0||start>maxTime||dur>maxTime-start)return false;
        if(!enabledRow(c))continue;
        allEnd=std::max(allEnd,start+dur);
        if(track=="video"&&c.value("videoLane").toString().isEmpty()){
            const auto a=source.value(c.value("assetId").toString());
            if(a.value("kind")!="video"||a.value("durationMs").toInteger(-1)<=0)return false;
            picture.append({start,start+dur});
        }
    }
    if(picture.isEmpty())return false;
    std::sort(picture.begin(),picture.end());
    qint64 pictureEnd=0;for(auto p:picture){if(p.first<pictureEnd)return false;pictureEnd=p.second;}
    if(pictureEnd<=0||Edit::filmEnd(doc)!=pictureEnd)return false;
    if(r.tail>0){
        // Timeline end has one meaning only when no enabled overlay/audio/
        // caption extends past the actual primary picture.
        if(allEnd!=pictureEnd||r.tail>pictureEnd)return false;
        r.first=pictureEnd-r.tail;r.last=pictureEnd;
    }
    if(r.first<0||r.last<=r.first||r.last>pictureEnd||
       r.last-r.first<qint64(std::ceil(1000./doc.value("fps").toDouble())))return false;
    qint64 cursor=r.first;
    for(auto p:picture){
        if(p.second<=cursor)continue;
        if(p.first>cursor)break;
        cursor=std::max(cursor,p.second);if(cursor>=r.last)break;
    }
    if(cursor<r.last)return false;
    for(auto v:rows){
        const auto c=v.toObject();if(!enabledRow(c))continue;
        if(c.value("track")!="subtitle"&&c.value("track")!="sticker")continue;
        const auto at=c.value("startMs").toInteger(),end=at+c.value("durationMs").toInteger();
        if(at<r.last&&end>r.first)return false; // no temporal overlap with any rendered text
    }
    return true;
}
QJsonObject cert(const QJsonObject&o){return o.value("finiteArtifactAtSend").toObject();}
bool ticket(const QJsonObject&c,QObject*studio,bool consume=false){
    const auto nonce=c.value("permitId").toString();if(nonce.isEmpty())return false;
    QMutexLocker lock(&ticketMutex);auto it=tickets.find(nonce);
    if(it==tickets.end()||it->studio.isNull()||(studio&&it->studio.data()!=studio)||it->certificate!=c)return false;
    if(consume)tickets.erase(it);return true;
}
QJsonObject plain(QJsonObject o){for(auto k:{"revision","updatedAt","openedAt"})o.remove(k);return o;}
QJsonObject commandOf(const QJsonObject&j){return cert(j).value("command").toObject();}
bool hashValid(const QJsonValue&v){return v.isString()&&v.toString().size()==64;}
}
Parsed parse(const QString&owner,const QJsonObject&doc){
    const auto clauses=split(owner);bool attempted=false;for(auto c:clauses.clauses)attempted|=candidate(c);
    auto invalid=[](){return Parsed{Status::Invalid,{}};};
    // Over-limit or malformed direct requests must not silently fall into
    // generic planner authority. This raw prefix is an invalidity latch only.
    if(!attempted&&!clauses.complete)attempted=candidate(owner.left(256).trimmed());
    if(!attempted)return {};
    if(!clauses.complete)return invalid();
    QString title;Range at;bool hasRange=false;int ops=0;
    const QRegularExpression op(QStringLiteral("^(.*)")+operationRoot()+QStringLiteral("(?:内容为|文字为|写)?$"));
    for(const auto&raw:clauses.clauses){
        const auto lit=literal(raw);
        if(lit.ok){
            const auto m=op.match(lit.prefix);if(!m.hasMatch()||++ops!=1)return invalid();
            title=lit.title;
            const auto before=m.captured(1);
            if(!before.isEmpty()){
                if(hasRange)return invalid();at=range(before);if(!at.valid)return invalid();hasRange=true;
            }
            if(!lit.suffix.isEmpty()){
                if(hasRange)return invalid();at=range(lit.suffix);if(!at.valid)return invalid();hasRange=true;
            }
            continue;
        }
        const auto c=compact(raw);
        const auto standalone=range(c);
        if(standalone.valid){if(hasRange)return invalid();at=standalone;hasRange=true;continue;}
        if(!protect(c))return invalid();
    }
    if(ops!=1||title.isEmpty()||!hasRange||!exactGeometry(doc,at)||!GeneratedGraphics::labelTitleFits(title))return invalid();
    const QJsonObject graphic{{"kind","label"},{"title",title}};
    try{
        const auto native=GeneratedGraphics::validate(graphic);
        if(native!=QJsonObject{{"kind","label"},{"title",title},{"detail",""}})return invalid();
    }catch(const std::exception&){return invalid();}
    return {Status::Bound,{{"type","createGraphic"},{"graphic",graphic},{"startMs",at.first},{"durationMs",at.last-at.first}}};
}
bool enabled(){return qEnvironmentVariableIntValue("ANTCUT_FINITE_ARTIFACT_ENABLE")==1;}
bool requested(const QJsonObject&o){return o.contains("finiteArtifactAtSend");}
QString receiptSpace(){return "finiteArtifactReceipts";}
QJsonObject freeze(QObject*studio,const QJsonObject&owner,const QJsonObject&doc,const QString&jobId,quint64 epoch){
    if(!enabled()||!studio||jobId.isEmpty()||owner.value("id").toString().isEmpty()||owner.value("role")!="user"||owner.value("connectionId")!="local")return {};
    const auto p=parse(owner.value("text").toString(),doc);
    const auto hash=ScopeEvidence::snapshotHash(doc);
    if(p.status!=Status::Bound||hash.size()!=64)return {};
    const QJsonObject c{{"version",1},{"state","bound"},{"permitId",newId()},{"jobId",jobId},{"projectId",doc.value("id")},{"turnId",owner.value("id")},
        {"ownerHash",ScopeEvidence::promptHash(owner.value("text").toString())},{"snapshotHash",hash},{"revision",doc.value("revision")},
        {"epoch",qint64(epoch)},{"stepId",newId()},{"command",p.command}};
    QMutexLocker lock(&ticketMutex);
    for(auto it=tickets.begin();it!=tickets.end();)if(it->studio.isNull())it=tickets.erase(it);else ++it;
    if(tickets.size()>=32||tickets.contains(c.value("permitId").toString()))return {};
    tickets.insert(c.value("permitId").toString(),Ticket{QPointer<QObject>(studio),c});return c;
}
QString step(const QJsonObject&j){
    const auto jid=j.value("id").toString(),sid=cert(j).value("stepId").toString();return jid.isEmpty()||sid.isEmpty()?QString():jid+"/"+sid;
}
bool current(QObject*studio,const Store&db,const QJsonObject&j,const QJsonObject&doc,quint64 epoch){
    const auto c=cert(j);const auto jid=j.value("id").toString(),pid=doc.value("id").toString(),mid=j.value("messageId").toString(),key=step(j);
    const auto stage=j.value("stage").toString();const auto commands=j.value("commands").toArray();
    if(!enabled()||!studio||!requested(j)||c.value("version")!=1||c.value("state")!="bound"||jid.isEmpty()||pid.isEmpty()||mid.isEmpty()||key.isEmpty()||
       j.value("status")!="running"||j.value("scope")!=pid||j.value("projectId")!=pid||j.value("connectionId")!="local"||
       c.value("jobId")!=jid||c.value("projectId")!=pid||c.value("turnId")!=mid||c.value("epoch")!=qint64(epoch)||
       c.value("revision")!=doc.value("revision")||c.value("snapshotHash")!=ScopeEvidence::snapshotHash(doc)||!hashValid(c.value("snapshotHash"))||
       c.value("ownerHash")!=ScopeEvidence::promptHash(j.value("prompt").toString())||!ticket(c,studio)||
       (stage!="finite_artifact_prepare"&&stage!="finite_artifact_execute")||
       j.value("index").toInt()!=0||j.value("manager").toBool()||j.value("batch").toBool()||j.value("analysisOnly").toBool()||
       j.value("sourceStudy").toBool()||j.value("sceneNarration").toBool()||j.value("wantsExport").toBool()||j.value("autoName").toBool()||
       !j.value("requiresTimelineEdit").toBool()||j.contains("typedIntentKey")||j.contains("creativeIntentKey")||
       j.value("retryBinding").isObject()||j.value("scopeAtSend").isObject()||j.value("providerWholeScopeAtSend").isObject()||
       j.value("sourceScopeCertificate").isObject()||!ProjectRoute::jobValid(db,j)||db.get("jobs",jid)!=j||
       db.hasRoundEdits(pid,jid)||db.applied(key)||db.applied("delta/"+pid+"/"+key)||!db.get(receiptSpace(),key).isEmpty())return false;
    for(auto k:{"attachments","guides","handling","acceptedGuides","sourcePaths","analysis"})if(!j.value(k).toArray().isEmpty())return false;
    auto cmd=commandOf(j);cmd["stepId"]=c.value("stepId");
    if(stage=="finite_artifact_prepare"?!commands.isEmpty():commands!=QJsonArray{cmd})return false;
    const auto owner=db.get("chat/"+pid,mid),head=db.get("projects",pid);
    const auto p=parse(j.value("prompt").toString(),doc);
    return owner.value("role")=="user"&&owner.value("id")==mid&&owner.value("text")==j.value("prompt")&&owner.value("connectionId")=="local"&&
        cert(owner)==c&&head.value("id")==pid&&head.value("revision")==doc.value("revision")&&head.value("trashedAt").toString().isEmpty()&&
        p.status==Status::Bound&&p.command==commandOf(j);
}
bool consume(QObject*studio,const Store&db,const QJsonObject&j,const QJsonObject&doc,quint64 epoch){
    return j.value("stage")=="finite_artifact_execute"&&current(studio,db,j,doc,epoch)&&ticket(cert(j),studio,true);
}
void revoke(const QJsonObject&o){ticket(cert(o),nullptr,true);}
void revokeForStudio(QObject*studio){
    QMutexLocker lock(&ticketMutex);for(auto it=tickets.begin();it!=tickets.end();)if(it->studio.isNull()||it->studio.data()==studio)it=tickets.erase(it);else ++it;
}
QJsonObject generatedRow(const QJsonObject&before,const QJsonObject&after,const QJsonObject&cmd,const QJsonArray&patch){
    if(cmd.size()!=4||cmd.value("type")!="createGraphic")return {};
    const auto graphic=cmd.value("graphic").toObject();const auto title=graphic.value("title").toString();
    if(graphic.size()!=2||graphic.value("kind")!="label"||title.isEmpty())return {};
    auto peers=after.value("clips").toArray();const auto old=before.value("clips").toArray();
    if(peers.size()!=old.size()+1)return {};
    const auto row=peers.takeAt(peers.size()-1).toObject();const auto id=row.value("id").toString();
    if(id.isEmpty()||peers!=old)return {};
    for(auto v:old)if(v.toObject().value("id")==id)return {};
    const QJsonObject expected{{"id",id},{"assetId",""},{"track","sticker"},{"startMs",cmd.value("startMs")},{"inMs",0},
        {"durationMs",cmd.value("durationMs")},{"volume",1.0},{"stickerId","generated"},{"graphic",QJsonObject{{"kind","label"},{"title",title},{"detail",""}}},{"stickerY",0.73}};
    auto remaining=after;remaining["clips"]=peers;
    if(row!=expected||plain(remaining)!=plain(before))return {};
    const QJsonArray exactPatch{QJsonObject{{"space","clips"},{"id",id},{"after",row},{"index",old.size()}}};
    return patch==exactPatch&&Edit::diff(before,after)==patch?row:QJsonObject{};
}
QJsonObject receipt(const Store&db,const QJsonObject&j,const QJsonObject&before,const QJsonObject&after,const QJsonArray&patch){
    const auto row=generatedRow(before,after,commandOf(j),patch),c=cert(j);
    const auto pid=before.value("id").toString(),jid=j.value("id").toString();
    const auto hist=db.history(pid,1,false),native=db.undoEntries(pid,false,false);
    if(row.isEmpty()||hist.size()!=1||native.size()!=1||!db.hasSingleActiveAIRoundEdit(pid,jid))return {};
    const auto h=hist.first().toObject(),n=native.first().toObject();
    if(h.value("roundId")!=jid||h.value("actor")!="AI"||h.value("undone").toBool()||h.value("seq").toInteger(-1)<=0||
       n.value("seq")!=h.value("seq")||n.value("patch")!=patch)return {};
    const auto beforeHash=ScopeEvidence::snapshotHash(before),afterHash=ScopeEvidence::snapshotHash(after);
    if(beforeHash!=c.value("snapshotHash")||afterHash.size()!=64||after.value("revision").toInteger(-1)!=before.value("revision").toInteger(-3)+1)return {};
    QJsonObject r{{"version",1},{"projectId",pid},{"jobId",jid},{"stepId",c.value("stepId")},{"turnId",c.value("turnId")},
        {"ownerHash",c.value("ownerHash")},{"certificateHash",ScopeEvidence::snapshotHash(c)},{"commandHash",ScopeEvidence::snapshotHash(commandOf(j))},
        {"rowId",row.value("id")},{"rowHash",ScopeEvidence::snapshotHash(row)},{"beforeHash",beforeHash},{"afterHash",afterHash},
        {"beforeRevision",before.value("revision")},{"afterRevision",after.value("revision")},{"seq",h.value("seq")},
        {"patchHash",ScopeEvidence::snapshotHash(QJsonObject{{"patch",patch}})},{"beforeUpdatedAtPresent",before.contains("updatedAt")}};
    if(before.contains("updatedAt"))r["beforeUpdatedAt"]=before.value("updatedAt");
    return r;
}
bool committed(const Store&db,const QJsonObject&j){
    const auto c=cert(j);const auto pid=j.value("projectId").toString(),jid=j.value("id").toString(),mid=j.value("messageId").toString(),key=step(j);
    if(!requested(j)||c.value("version")!=1||c.value("state")!="bound"||pid.isEmpty()||jid.isEmpty()||mid.isEmpty()||key.isEmpty()||
       j.value("scope")!=pid||j.value("connectionId")!="local"||c.value("projectId")!=pid||c.value("jobId")!=jid||c.value("turnId")!=mid||
       !db.applied(key)||!db.applied("delta/"+pid+"/"+key)||!db.hasSingleActiveAIRoundEdit(pid,jid))return false;
    const auto owner=db.get("chat/"+pid,mid),actual=db.get("documents",pid),r=db.get(receiptSpace(),key);
    if(owner.value("role")!="user"||owner.value("text")!=j.value("prompt")||cert(owner)!=c||c.value("ownerHash")!=ScopeEvidence::promptHash(j.value("prompt").toString())||
       r.value("afterHash")!=ScopeEvidence::snapshotHash(actual)||r.value("afterRevision")!=actual.value("revision")||!r.value("beforeUpdatedAtPresent").isBool())return false;
    auto tagged=commandOf(j);tagged["stepId"]=c.value("stepId");if(j.value("commands").toArray()!=QJsonArray{tagged})return false;
    const auto entries=db.undoEntries(pid,false,false);if(entries.size()!=1)return false;
    const auto patch=entries.first().toObject().value("patch").toArray();
    auto before=actual;
    if(Edit::replay(before,patch,true)!=0)return false;
    before["revision"]=r.value("beforeRevision");
    if(r.value("beforeUpdatedAtPresent").toBool()){if(!r.contains("beforeUpdatedAt"))return false;before["updatedAt"]=r.value("beforeUpdatedAt");}
    else before.remove("updatedAt");
    const auto p=parse(j.value("prompt").toString(),before);
    if(p.status!=Status::Bound||p.command!=commandOf(j))return false;
    auto forward=before;if(Edit::replay(forward,patch,false)!=0||plain(forward)!=plain(actual))return false;
    return !r.isEmpty()&&receipt(db,j,before,actual,patch)==r;
}
}
