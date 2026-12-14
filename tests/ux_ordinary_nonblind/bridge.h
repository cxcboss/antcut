#pragma once
// Fixture only. The current live helper sends the real loopback HTTP POST;
// expose only its allowed system/user payload and exact sampled JPEGs. No
// headers, connection configuration, paths, native IDs or credentials.
#include "providerfinalegressguard.h"
#include <QSaveFile>
#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>
#include <QElapsedTimer>
#include <QImage>
#include <QCryptographicHash>
#include <stdexcept>
#include <QTcpSocket>
#include <functional>

namespace NonblindOrdinary {
inline bool keys(const QJsonObject&o,std::initializer_list<const char*> fields){
    if(o.size()!=qsizetype(fields.size()))return false;
    for(auto f:fields)if(!o.contains(f))return false;return true;
}
inline bool integer(const QJsonValue&v,qint64 lo,qint64 hi){
    return v.isDouble()&&v.toInteger(-1)>=lo&&v.toInteger(-1)<=hi&&double(v.toInteger(-1))==v.toDouble();
}
inline bool text(const QJsonValue&v,int cap,bool empty=false){
    return v.isString()&&v.toString().size()<=cap&&(empty||!v.toString().trimmed().isEmpty());
}
inline ProviderFinalEgressGuard::Failure privacyFailure(const QJsonValue&v,const ProviderFinalEgressGuard::Markers&m){
    qsizetype budget=250000;return m.bounded?ProviderFinalEgressGuard::scan(v,m,budget):ProviderFinalEgressGuard::Failure::Budget;
}
inline bool allowed(const QJsonValue&v,const ProviderFinalEgressGuard::Markers&m){
    return privacyFailure(v,m)==ProviderFinalEgressGuard::Failure::None;
}
inline void save(const QString&file,const QByteArray&bytes,bool fresh=true){
    if(fresh&&QFileInfo::exists(file))throw std::runtime_error("fixture file already exists");
    QSaveFile f(file);
    if(!f.open(QIODevice::WriteOnly)||f.write(bytes)!=bytes.size()||!f.commit())throw std::runtime_error("fixture capture failed");
}
inline void saveJson(const QString&file,const QJsonObject&obj,bool fresh=true){
    save(file,QJsonDocument(obj).toJson(QJsonDocument::Indented),fresh);
}
// Qt accepts duplicate members using last-member-wins. Validate the raw
// object tree before a credential/path scan or before sharing original bytes.
// Decode key tokens with Qt itself so escaped and literal aliases collide.
class UniqueJsonMembers {
    const QByteArray& raw;
    qsizetype i=0;
    bool duplicate=false,tooDeep=false;
    void space(){while(i<raw.size()&&(raw[i]==' '||raw[i]=='\n'||raw[i]=='\r'||raw[i]=='\t'))++i;}
    bool take(char c){space();if(i>=raw.size()||raw[i]!=c)return false;++i;return true;}
    bool string(QString* key=nullptr){
        space();const auto start=i;
        if(i>=raw.size()||raw[i++]!='"')return false;
        while(i<raw.size()){
            const char c=raw[i++];
            if(c=='\\'){if(i>=raw.size())return false;++i;continue;}
            if(c!='"')continue;
            if(key){
                QJsonParseError error;
                const auto doc=QJsonDocument::fromJson("["+raw.mid(start,i-start)+"]",&error);
                if(error.error!=QJsonParseError::NoError||!doc.isArray()||doc.array().size()!=1||!doc.array().at(0).isString())return false;
                *key=doc.array().at(0).toString();
            }
            return true;
        }
        return false;
    }
    bool value(int depth){
        space();if(depth>128){tooDeep=true;return false;}if(i>=raw.size())return false;
        if(raw[i]=='{'){
            ++i;QSet<QString> seen;if(take('}'))return true;
            do{
                QString key;if(!string(&key))return false;
                if(seen.contains(key)){duplicate=true;return false;}
                if(!take(':'))return false;
                seen.insert(key);if(!value(depth+1))return false;
                if(take('}'))return true;
            }while(take(','));
            return false;
        }
        if(raw[i]=='['){
            ++i;if(take(']'))return true;
            do{if(!value(depth+1))return false;if(take(']'))return true;}while(take(','));
            return false;
        }
        if(raw[i]=='"')return string();
        // Syntax of non-container primitives is checked by QJsonDocument
        // first; only walk their extent here, never reinterpret their value.
        const auto start=i;
        while(i<raw.size()&&raw[i]!=','&&raw[i]!=']'&&raw[i]!='}'&&
            raw[i]!=' '&&raw[i]!='\n'&&raw[i]!='\r'&&raw[i]!='\t')++i;
        return i>start;
    }
public:
    explicit UniqueJsonMembers(const QByteArray&bytes):raw(bytes){}
    bool valid(){if(!value(0))return false;space();return i==raw.size();}
    QString reason()const{return duplicate?"duplicate_member":tooDeep?"depth_limit":"raw_structure_invalid";}
};
inline QJsonObject object(const QByteArray&bytes,QString*status=nullptr){
    QJsonParseError parse;const auto doc=QJsonDocument::fromJson(bytes,&parse);
    QString result;
    if(parse.error!=QJsonParseError::NoError)result="syntax_invalid";
    else if(!doc.isObject())result="not_object";
    else{UniqueJsonMembers unique(bytes);result=unique.valid()?"valid":unique.reason();}
    if(status)*status=result;
    return result=="valid"?doc.object():QJsonObject{};
}
inline QString privacyCategory(ProviderFinalEgressGuard::Failure failure){
    using F=ProviderFinalEgressGuard::Failure;
    switch(failure){
    case F::None:return "none";
    case F::MalformedEnvelope:return "malformed_envelope";
    case F::ForbiddenField:return "forbidden_field";
    case F::PrivateValue:return "private_value";
    case F::StableIdentity:return "stable_identity_or_marker";
    case F::Budget:return "budget";
    }
    return "unknown_failure";
}
inline QJsonObject keyShape(const QJsonObject&o,std::initializer_list<const char*> fields){
    QJsonArray present;int unknown=o.size();
    for(auto f:fields)if(o.contains(f)){present.append(QString::fromLatin1(f));--unknown;}
    return {{"known",present},{"unknownCount",unknown},{"totalCount",o.size()}};
}
inline QString valueType(const QJsonValue&v){
    switch(v.type()){
    case QJsonValue::Null:return "null";
    case QJsonValue::Bool:return "bool";
    case QJsonValue::Double:return "number";
    case QJsonValue::String:return "string";
    case QJsonValue::Array:return "array";
    case QJsonValue::Object:return "object";
    case QJsonValue::Undefined:return "undefined";
    }
    return "unknown";
}
inline QString safeRoot(bool fresh){
    const auto supplied=qEnvironmentVariable("ANTCUT_ORDINARY_NONBLIND_ROOT");
    const QFileInfo info(supplied);
    if(supplied.isEmpty()||!info.isAbsolute()||info.isSymLink()||!info.isDir())return {};
    const auto root=info.canonicalFilePath(),tmp=QFileInfo(QDir::tempPath()).canonicalFilePath(),
        unixTmp=QFileInfo("/tmp").canonicalFilePath();
    if(root.isEmpty()||!((!tmp.isEmpty()&&root.startsWith(tmp+"/"))||(!unixTmp.isEmpty()&&root.startsWith(unixTmp+"/")))||
       (fresh&&!QDir(root).entryList(QDir::AllEntries|QDir::NoDotAndDotDot|QDir::Hidden|QDir::System).isEmpty()))return {};
    return root;
}
inline bool refIn(const QJsonObject&ref,const QJsonObject&source){
    if(!keys(ref,{"kind","ordinal"})||!integer(ref.value("ordinal"),0,4095))return false;
    const auto k=ref.value("kind").toString();
    if(k!="frame"&&k!="speech")return false;
    for(auto v:source.value("observations").toObject().value(k=="frame"?"frames":"speech").toArray())
        if(v.toObject().value("id")==ref.value("ordinal"))return true;
    return false;
}
inline bool visionResponse(const QJsonObject&o,const QJsonObject&p){
    if(!keys(o,{"frames"})||!o.value("frames").isArray())return false;
    const auto expected=p.value("frames").toArray(),rows=o.value("frames").toArray();
    if(expected.isEmpty()||rows.size()!=expected.size())return false;
    QSet<QString> ids,seen;for(auto v:expected)ids.insert(v.toObject().value("frameId").toString());
    for(auto v:rows){
        const auto r=v.toObject();const auto id=r.value("frameId").toString();
        if(!keys(r,{"frameId","scene","events","visibleText"})||!ids.contains(id)||seen.contains(id)||
           !text(r.value("scene"),400,true)||!r.value("events").isArray()||!r.value("visibleText").isArray())return false;
        seen.insert(id);
        const auto events=r.value("events").toArray(),visible=r.value("visibleText").toArray();
        if(events.size()>12||visible.size()>16)return false;
        for(auto e:events)if(!text(e,160))return false;
        for(auto z:visible){
            const auto item=z.toObject();
            if(!keys(item,{"text","role","box","uncertain"})||!text(item.value("text"),256)||
               !QStringList{"caption","title","sign","other","unknown"}.contains(item.value("role").toString())||
               !item.value("uncertain").isBool())return false;
            const auto box=item.value("box");
            if(!box.isNull()){
                const auto a=box.toArray();if(a.size()!=4)return false;
                for(auto c:a)if(!integer(c,0,1000))return false;
                if(a[2].toInt()<=0||a[3].toInt()<=0||a[0].toInt()+a[2].toInt()>1000||a[1].toInt()+a[3].toInt()>1000)return false;
            }
        }
    }
    return seen==ids;
}
inline bool planResponse(const QJsonObject&o,const QJsonObject&p){
    if(!keys(o,{"version","dispatch","segments"})||o.value("version")!=1||o.value("dispatch")!=p.value("dispatch")||
       !o.value("segments").isArray())return false;
    const auto segments=o.value("segments").toArray();
    if(segments.isEmpty()||segments.size()>8)return false;
    QMap<QString,QJsonObject> sources;
    for(auto v:p.value("projection").toObject().value("sources").toArray()){
        const auto s=v.toObject();sources[s.value("source").toString()]=s;
    }
    qint64 total=0;
    for(auto v:segments){
        const auto r=v.toObject(),source=sources.value(r.value("sourceAlias").toString());
        if(!keys(r,{"sourceAlias","inMs","durationMs","evidenceUses"})||source.isEmpty()||
           !integer(r.value("inMs"),0,600000)||!integer(r.value("durationMs"),250,30000)||!r.value("evidenceUses").isArray())return false;
        total+=r.value("durationMs").toInteger();if(total>120000)return false;
        const auto refs=r.value("evidenceUses").toArray();if(refs.isEmpty()||refs.size()>64)return false;
        QJsonArray seen;
        for(auto z:refs){if(seen.contains(z)||!refIn(z.toObject(),source))return false;seen.append(z);}
    }
    // Native helper/host independently verifies exact range containment,
    // observed sample timing, no overlap, consent and all hard constraints.
    return true;
}
inline bool reviewResponse(const QJsonObject&o,const QJsonObject&p){
    const QStringList verdicts{"supported","uncertain","contradicted"};
    if(!keys(o,{"version","review","goal","clips"})||o.value("version")!=1||o.value("review")!=p.value("review")||
       !verdicts.contains(o.value("goal").toString())||!o.value("clips").isArray())return false;
    QMap<QString,QJsonObject> expected;
    for(auto v:p.value("clips").toArray()){const auto c=v.toObject();expected[c.value("clip").toString()]=c;}
    const auto rows=o.value("clips").toArray();if(expected.isEmpty()||rows.size()!=expected.size())return false;
    QSet<QString> seen;
    for(auto v:rows){
        const auto r=v.toObject();const auto id=r.value("clip").toString(),verdict=r.value("verdict").toString();
        if(!keys(r,{"clip","verdict","evidenceUses"})||!expected.contains(id)||seen.contains(id)||!verdicts.contains(verdict)||
           !r.value("evidenceUses").isArray())return false;
        seen.insert(id);QJsonArray available,used;
        for(auto z:expected.value(id).value("observations").toArray())available.append(z.toObject().value("reference"));
        const auto refs=r.value("evidenceUses").toArray();
        if(refs.size()>64||(verdict!="uncertain"&&refs.isEmpty()))return false;
        for(auto z:refs){if(!available.contains(z)||used.contains(z))return false;used.append(z);}
    }
    return true;
}

// Endpoint is the independent loopback capture from the existing native
// source fixture. It tracks exactly one pending socket/actual HTTP body.
template<class Endpoint> class FileBridge {
    Endpoint&ep;QString root,pendingDir,pendingStage;QJsonObject payload;
    ProviderFinalEgressGuard::Markers markers;
    std::function<bool(const QString&)> authorized;
    QElapsedTimer clock;int serial=0;bool terminal=false,failed=false;
    QJsonArray events,diagnostics;
    QJsonObject structure;
    QString phase="initial",reason="not_started";
    // Diagnostic data contains only constant labels, booleans, counts and
    // hashes. It is never copied into ready.json or an inbox packet.
    void record(const QString&p,const QString&r){
        phase=p;reason=r;
        QJsonObject row=structure;
        row["phase"]=phase;row["reason"]=reason;row["sequence"]=serial;
        row["validatedStage"]=pendingStage;row["actualPosts"]=ep.models.size();
        row["expectedNextPost"]=serial+1;row["socketLive"]=socketLive();
        if(clock.isValid())row["elapsedMs"]=clock.elapsed();
        diagnostics.append(row);
    }
    void flushDiagnostics(){
        try{saveJson(root+"/operator/diagnostics.json",{{"events",diagnostics}},false);}
        catch(...){/* diagnostic I/O never grants authority or changes an existing gate */}
    }
    void mark(const char*p,const char*r){record(QString::fromLatin1(p),QString::fromLatin1(r));}
    [[noreturn]] void deny(const char*p,const char*r){mark(p,r);throw std::runtime_error(r);}
    bool permit(const QString&stage,const char*at){
        // Same live gate, same short-circuit evaluation as the original.
        mark(at,"authorization_check");
        const bool ok=authorized(stage);structure["currentAuthorization"]=ok;
        mark(at,ok?"authorization_current":"authorization_stale");return ok;
    }
    static constexpr int deadlineMs=75000; // below unchanged 90s semantic helper limit
    static constexpr qint64 responseCap=128*1024;
    void ready(const QJsonObject&state){
        const auto label=state.value("state").toString();
        record("ready",label+"_write_begin");saveJson(root+"/ready.json",state,false);
        record("ready",label+"_write_done");flushDiagnostics();
    }
    bool socketLive()const{return ep.pending&&ep.pending->state()==QAbstractSocket::ConnectedState;}
    void reply(const QByteArray&body){
        mark("relay",body=="{}"?"invalid_rejection_begin":"candidate_relay_begin");
        if(socketLive()){ep.answer(0,0,QString::fromUtf8(body));mark("relay","socket_answer_done");}
        else mark("relay","socket_disconnected");
    }
    void finishPacket(const QString&status){
        record("finish",status+"_begin");
        const auto name=QFileInfo(pendingDir).fileName();
        const QJsonObject event{{"sequence",serial},{"stage",pendingStage},{"status",status},{"elapsedMs",clock.elapsed()}};
        events.append(event);mark("finish","events_write_begin");saveJson(root+"/operator/events.json",{{"events",events}},false);
        mark("finish","archive_begin");
        if(!QDir().rename(pendingDir,root+"/operator/completed/"+name))deny("finish","archive_failed");
        mark("finish","archive_done");
        mark("finish","clear_pending");pendingDir.clear();pendingStage.clear();payload={};clock.invalidate();
        ready({{"state","waiting"},{"completed",serial}});
    }
    void publish(){
        structure={{"rawBytes",ep.lastRaw.size()},{"rawSha256",QString::fromLatin1(QCryptographicHash::hash(ep.lastRaw,QCryptographicHash::Sha256).toHex())},
            {"expectedStage",serial<3?"vision":serial==3?"plan":serial==4?"review":"none"}};
        mark("publish","begin");
        if(!socketLive())deny("publish","socket_not_live");
        if(ep.models.size()!=serial+1)deny("publish","unexpected_post_count");
        if(serial>=5)deny("publish","post_limit");
        QString parseStatus;
        const auto raw=object(ep.lastRaw,&parseStatus);const auto messages=raw.value("messages").toArray();
        structure["envelopeParse"]=parseStatus;structure["envelopeKeys"]=keyShape(raw,{"messages","stream","model","temperature","max_tokens","response_format"});
        structure["messageCount"]=messages.size();structure["messagesType"]=valueType(raw.value("messages"));
        structure["streamFalse"]=raw.value("stream")==false;
        if(messages.size()!=2)deny("publish","message_count");
        if(raw.value("stream")!=false)deny("publish","stream_not_false");
        const auto system=messages.first().toObject(),user=messages.last().toObject();
        structure["systemKeys"]=keyShape(system,{"role","content"});structure["userKeys"]=keyShape(user,{"role","content"});
        structure["systemRoleMatches"]=system.value("role")=="system";structure["userRoleMatches"]=user.value("role")=="user";
        structure["systemContentBounded"]=text(system.value("content"),16000);structure["userContentType"]=valueType(user.value("content"));
        if(!keys(system,{"role","content"})||!keys(user,{"role","content"})||system.value("role")!="system"||
           user.value("role")!="user"||!text(system.value("content"),16000))deny("publish","message_shape");
        const auto model=raw.value("model").toString(),instructions=system.value("content").toString();
        structure["modelBucket"]=model=="image-model"?"vision":model=="edit-model"?"edit":"unknown";
        const auto systemFailure=privacyFailure(instructions,markers);structure["systemPrivacy"]=privacyCategory(systemFailure);
        if(systemFailure!=ProviderFinalEgressGuard::Failure::None)deny("publish","private_system_metadata");
        QByteArray exact;QList<QByteArray> frames;
        if(model=="image-model"){
            pendingStage="vision";
            if(!user.value("content").isArray())deny("publish","visual_content_type");
            const auto parts=user.value("content").toArray();
            if(parts.size()<2||parts.size()>65)deny("publish","visual_part_count");
            const auto t=parts.first().toObject();
            if(!keys(t,{"type","text"})||t.value("type")!="text"||!text(t.value("text"),128*1024))deny("publish","visual_text_shape");
            exact=t.value("text").toString().toUtf8();
            const QByteArray prefix="data:image/jpeg;base64,";
            qint64 bytes=0;
            for(qsizetype i=1;i<parts.size();++i){
                const auto part=parts.at(i).toObject(),image=part.value("image_url").toObject();
                if(!keys(part,{"type","image_url"})||part.value("type")!="image_url"||
                   !keys(image,{"url","detail"})||image.value("detail")!="auto")deny("publish","image_shape");
                const auto uri=image.value("url").toString().toLatin1();
                if(!uri.startsWith(prefix))deny("publish","image_prefix");
                const auto jpeg=QByteArray::fromBase64(uri.mid(prefix.size()),QByteArray::AbortOnBase64DecodingErrors);
                bytes+=jpeg.size();
                if(jpeg.size()<4||jpeg.size()>4*1024*1024||bytes>32*1024*1024||QImage::fromData(jpeg,"JPEG").isNull())
                    deny("publish","image_invalid_or_cap");
                frames.append(jpeg);
            }
            payload=object(exact,&parseStatus);structure["payloadParse"]=parseStatus;structure["payloadBytes"]=exact.size();
            structure["payloadKeys"]=keyShape(payload,{"frames"});
            const auto rows=payload.value("frames").toArray();
            if(!keys(payload,{"frames"})||rows.size()!=frames.size()||rows.isEmpty())deny("publish","image_clock_parity");
            for(qsizetype i=0;i<rows.size();++i){
                const auto r=rows.at(i).toObject();const auto start=r.value("startMs").toInteger(-1),end=r.value("endMs").toInteger(-1),at=r.value("sampleMs").toInteger(-1);
                if(!keys(r,{"frameId","startMs","endMs","sampleMs"})||r.value("frameId")!=QString("f%1").arg(i)||
                   start<0||end>600000||at<start||at>=end)deny("publish","frame_window");
            }
        }else if(model=="edit-model"){
            if(!user.value("content").isString())deny("publish","scalar_content_type");
            exact=user.value("content").toString().toUtf8();if(exact.size()>4*1024*1024)deny("publish","scalar_cap");
            payload=object(exact,&parseStatus);structure["payloadParse"]=parseStatus;structure["payloadBytes"]=exact.size();
            structure["payloadKeys"]=keyShape(payload,{"version","dispatch","brief","hardConstraints","projection","review","coverage","clips"});
            structure["versionMatches"]=payload.value("version")==1;
            structure["coverageMatches"]=payload.value("coverage")=="sampled_observations_not_rendered";
            if(keys(payload,{"version","dispatch","brief","hardConstraints","projection"})&&payload.value("version")==1)
                pendingStage="plan";
            else if(keys(payload,{"version","review","brief","coverage","clips"})&&payload.value("version")==1&&
                    payload.value("coverage")=="sampled_observations_not_rendered")pendingStage="review";
            else deny("publish","semantic_shape");
        }else deny("publish","unapproved_model");
        if(payload.isEmpty())deny("publish","payload_empty");
        const auto payloadFailure=privacyFailure(payload,markers);structure["payloadPrivacy"]=privacyCategory(payloadFailure);
        if(payloadFailure!=ProviderFinalEgressGuard::Failure::None)deny("publish","private_payload");
        if(!permit(pendingStage,"publish"))deny("publish","authorization_not_current");
        if(pendingStage=="vision"?serial>=3:pendingStage=="plan"?serial!=3:serial!=4)deny("publish","unexpected_stage");
        mark("publish","validated");
        ++serial;const auto name=QString("packet-%1-%2").arg(serial,4,10,QChar('0')).arg(pendingStage);
        pendingDir=root+"/inbox/"+name;
        if(!QDir(root+"/inbox").entryList(QDir::AllEntries|QDir::NoDotAndDotDot|QDir::Hidden|QDir::System).isEmpty()||
           !QDir().mkdir(pendingDir))deny("publish","inbox_not_empty");
        clock.start();mark("publish","payload_write_begin");save(pendingDir+"/payload.json",exact);
        QJsonArray frameFiles,operatorFrameHashes;
        for(qsizetype i=0;i<frames.size();++i){
            const auto file=QString("frame-%1.jpg").arg(i,3,10,QChar('0'));
            structure["frameWriteIndex"]=i;mark("publish","frame_write_begin");save(pendingDir+"/"+file,frames.at(i));
            frameFiles.append(QJsonObject{{"frameId",QString("f%1").arg(i)},{"file",file}});
            operatorFrameHashes.append(QJsonObject{{"frameId",QString("f%1").arg(i)},
                {"sha256",QString::fromLatin1(QCryptographicHash::hash(frames.at(i),QCryptographicHash::Sha256).toHex())}});
        }
        // Candidate sees only its exact authorized current payload/system
        // and local relative frame filenames. No original-source SHA or path.
        const QJsonObject packet{{"version",1},{"sequence",serial},{"stage",pendingStage},{"system",instructions},
            {"payloadFile","payload.json"},{"frames",frameFiles},{"responseFile","response.json"},{"replyWithinMs",deadlineMs}};
        mark("publish","request_write_begin");saveJson(pendingDir+"/request.json",packet);
        mark("publish","wire_proof_write_begin");saveJson(root+"/operator/"+name+"-wire-proof.json",{{"sequence",serial},{"stage",pendingStage},
            {"payloadSha256",QString::fromLatin1(QCryptographicHash::hash(exact,QCryptographicHash::Sha256).toHex())},
            {"frameHashes",operatorFrameHashes},{"actualPostCount",ep.models.size()}});
        ready({{"state","pending"},{"sequence",serial},{"stage",pendingStage},{"packet",name},{"replyWithinMs",deadlineMs}});
    }
public:
    FileBridge(Endpoint&endpoint,const QString&directory,const QStringList&privateMarkers,std::function<bool(const QString&)> permit):
        ep(endpoint),root(directory),authorized(std::move(permit)){
        for(const auto&m:privateMarkers)markers.add(m);
        ready({{"state","waiting"},{"completed",0}});
    }
    void poll(){
        if(terminal)return;
        try{
            if(pendingDir.isEmpty()){
                if(ep.pending&&socketLive())publish();
                return;
            }
            if(ep.models.size()!=serial)deny("poll","concurrent_request");
            if(!socketLive()){finishPacket("native_disconnected");return;}
            if(clock.elapsed()>=deadlineMs){reply("{}");finishPacket("broker_timeout");return;}
            const bool current=authorized(pendingStage);
            if(!current){structure["currentAuthorization"]=false;mark("poll","authorization_stale");reply("{}");finishPacket("broker_stale_authorization");return;}
            const auto file=pendingDir+"/response.json";const QFileInfo info(file);
            if(!info.exists())return;
            structure["currentAuthorization"]=true;mark("read","response_present");
            QByteArray raw;
            const bool fileAllowed=info.isFile()&&!info.isSymLink()&&info.canonicalFilePath()==file&&info.size()>0&&info.size()<=responseCap;
            structure["responseFileAllowed"]=fileAllowed;
            if(fileAllowed){
                QFile f(file);const bool opened=f.open(QIODevice::ReadOnly);structure["responseFileOpened"]=opened;
                if(opened)raw=f.read(responseCap+1);
            }
            QString parseStatus;const auto response=object(raw,&parseStatus);
            structure["responseParse"]=parseStatus;structure["responseBytes"]=raw.size();
            structure["responseSha256"]=QString::fromLatin1(QCryptographicHash::hash(raw,QCryptographicHash::Sha256).toHex());
            structure["responseKeys"]=keyShape(response,{"version","dispatch","segments","review","goal","clips","frames"});
            const bool responseShape=raw.size()<=responseCap&&!response.isEmpty();
            const auto responseFailure=responseShape?privacyFailure(response,markers):ProviderFinalEgressGuard::Failure::MalformedEnvelope;
            structure["responsePrivacy"]=privacyCategory(responseFailure);
            const bool ok=responseShape&&responseFailure==ProviderFinalEgressGuard::Failure::None&&
                (pendingStage=="vision"?visionResponse(response,payload):pendingStage=="plan"?planResponse(response,payload):reviewResponse(response,payload));
            structure["responseAllowed"]=ok;mark("read",ok?"response_valid":"response_rejected");
            // Relay original bytes, not a repaired or predetermined answer.
            // A malformed response is explicitly denied with an invalid
            // empty object, not converted to a valid candidate.
            if(!socketLive()){finishPacket("native_disconnected");return;}
            if(clock.elapsed()>=deadlineMs){reply("{}");finishPacket("broker_timeout");return;}
            if(!permit(pendingStage,"relay")){reply("{}");finishPacket("broker_stale_authorization");return;}
            reply(ok?raw:QByteArray("{}"));finishPacket(ok?"relayed":"broker_rejected");
        }catch(...){
            terminal=true;failed=true;record("error",phase+":"+reason);flushDiagnostics();reply("{}");
            events.append(QJsonObject{{"sequence",serial},{"stage",pendingStage},{"status","broker_error"}});
            try{saveJson(root+"/operator/events.json",{{"events",events}},false);ready({{"state","error"}});}catch(...){}
        }
    }
    void close(){
        if(!pendingDir.isEmpty()){mark("close","pending_request");flushDiagnostics();throw std::runtime_error("fixture closed while candidate request pending");}
        terminal=true;
        if(!failed)ready({{"state","finished"},{"completed",serial}});
    }
    QJsonArray eventLog()const{return events;}
    bool idle()const{return pendingDir.isEmpty();}
    bool fatal()const{return failed;}
};
}
