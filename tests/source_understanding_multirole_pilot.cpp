#include "core/sourceunderstandingmultirole.h"
#include "sourceunderstandingmultiroledispatch.h"
namespace W=SourceUnderstandingMultiRoleDispatch;
namespace M=SourceUnderstandingMultiRole;
namespace L=SourceUnderstandingCatalog;
#include <QTemporaryDir>
#include <QFile>
#include <QDebug>
#include <cstdlib>

namespace C=SourceUnderstandingPlan;
namespace P=UnderstandingProviderProjection;
namespace U=SourceUnderstanding;
namespace T=TimelineUnderstandingProjection;
namespace {
void check(bool yes,const char*why){if(!yes){qCritical()<<why;std::exit(1);}}
QJsonObject range(int a,int b){return {{"startMs",a},{"endMs",b}};}
QJsonObject profile(){
    const QString a(64,'a');
    return {{"version",1},{"decoderFingerprint",a},{"samplingFingerprint",a},{"visualFingerprint",a},
        {"asrFingerprint",a},{"asrParamsFingerprint",a},{"diarizerFingerprint",a},{"resampleFingerprint",a},{"streamDescriptorFingerprint",a},
        {"videoStream",0},{"audioStream",1},{"videoStartOffsetMs",0},{"audioStartOffsetMs",0},
        {"videoTimebaseNumerator",1},{"videoTimebaseDenominator",1000},
        {"audioTimebaseNumerator",1},{"audioTimebaseDenominator",48000}};
}
QString fileHash(const QString&path){
    QFile f(path);if(!f.open(QIODevice::ReadOnly))return {};
    return QString::fromLatin1(QCryptographicHash::hash(f.readAll(),QCryptographicHash::Sha256).toHex());
}
void write(const QString&path,const QByteArray&bytes){
    QFile f(path);check(f.open(QIODevice::WriteOnly|QIODevice::Truncate)&&f.write(bytes)==bytes.size(),"write own synthetic file");
    f.close();
}
QJsonObject asset(const QTemporaryDir&dir,QString id,QString name,QByteArray bytes){
    const auto path=dir.filePath(name);write(path,bytes);
    return {{"id",id},{"name",name},{"kind","video"},{"path",path},{"durationMs",6000},
        {"imported",true},{"hasAudio",true},{"fps",25},{"width",640},{"height",360},
        {"contentId",fileHash(path)},{"contentSignature",analysisFileSignature(path)}};
}
QJsonObject frame(int a,int b,int at,QString word,QChar identity){
    return {{"startMs",a},{"endMs",b},{"sampleMs",at},{"visualProvider","private-visual-engine"},
        {"visualObservation",QJsonObject{{"frameId",QString("private-frame-%1").arg(at)},{"scene",word},
            {"events",QJsonArray{"camera moves"}},{"visibleText",QJsonArray{}}}},
        {"visualSampleIdentity",QJsonObject{{"jpegSha256",QString(64,identity)},{"timestamp",QJsonObject{
            {"status","exact"},{"pts",at},{"timeBaseNumerator",1},{"timeBaseDenominator",1000}}}}}};
}
QJsonObject cue(int a,int b,QString word){
    return {{"startMs",a},{"endMs",b},{"text",word},{"origin","local_asr"},{"uncertain",true}};
}
QJsonObject raw(QString path,QJsonArray frames,QJsonArray speech){
    // Synthetic stored observations; these bytes are not decoded footage.
    return {{"visualEvidenceVersion",1},{"path",path},{"segments",frames},
        {"audio",QJsonObject{{"status","transcribed"},{"speech",speech}}}};
}
QString put(Store&db,U::Grant&g,const QJsonObject&r){
    const auto ref=SourceAnalysis::save(db,g.digest,{range(0,6000)},r,"private-fixture-index","private-signature",false);
    g.currentRawRefs.insert(ref);
    check(!U::publish(db,g,ref,range(0,6000)).isEmpty(),"actual immutable source observation receipt");
    return ref;
}
QString localReceipt(Store&db,const QString&q,const L::OwnerPermit&owner,const QJsonObject&row,bool audio){
    const auto aid=row["id"].toString(),digest=row["contentId"].toString();
    const auto modality=audio?QStringLiteral("audio_wav"):QStringLiteral("subtitle_srt");
    const QJsonObject clock{{"digest",digest},{"sourceDurationMs",2000}};
    const L::LocalSourcePermit p{aid,digest,owner.consent["configurationFingerprint"].toString(),
        audio?U::hash(clock):QString(64,'a'),modality,100,2000,audio?0:5,[]{return true;}};
    const auto lease=L::reserveLocal(db,q,owner,L::state(db,q)["generation"].toInteger(),p);
    check(bool(lease),"synthetic native lease");
    const auto binding=L::item(L::state(db,q),aid)["localBinding"].toObject();
    QJsonObject record;
    if(audio)record={{"binding",binding},{"canonical",QJsonObject{{"status","observed"},{"clock",clock},
        {"windows",QJsonArray{QJsonObject{{"startMs",0},{"endMs",2000},{"firstSample",0},
            {"sampleCount",32000},{"byteCount",64000},{"pcmSha256",QString(64,'e')}}}},
        {"evidence",QJsonObject{{"speech",QJsonArray{cue(100,300,"an estimate")}}}}}}};
    else record={{"recognitionGrant",QJsonObject{{"project",owner.project},{"owner",owner.owner},{"asset",aid},{"rowHash",U::hash(row)}}},
        {"evidence",QJsonObject{{"project",owner.project},{"asset",aid},{"rowHash",U::hash(row)},{"sourceSha256",digest},
        {"maxCueEndMs",2000},{"cues",QJsonArray{QJsonObject{{"ordinal",1},{"startMs",500},{"endMs",1000},{"literal","authored words"}},
            QJsonObject{{"ordinal",2},{"startMs",1500},{"endMs",2000},{"literal","another authored cue"}}}}}}};
    const auto producer=U::hash(record);
    db.transaction([&]{
        db.put(audio?QStringLiteral("sourceUnderstandingCanonicalAudio/v1/receipts"):AuthoredTimedTextStore::receiptSpace,producer,record);
        check(L::commitLocalInTransaction(db,lease,owner,lease.generation,p,[&](const QJsonObject&b)->std::optional<L::LocalVerifiedReceipt>{
            return L::LocalVerifiedReceipt{b,L::LocalDisposition::Complete,producer,audio?2000:1000,audio?0:2,audio?0:2000};
        }),"synthetic native receipt promoted");
    });
    return L::item(L::state(db,q),aid)["localReceiptId"].toString();
}
QJsonObject response(const M::Frozen&f){
    const auto p=f.providerProjection();QJsonArray roles;
    for(const auto&v:p["roles"].toArray()){auto r=v.toObject();r.remove("evidence");roles.append(r);}
    return {{"version",1},{"dispatch",p["dispatch"]},{"roles",roles},{"segments",QJsonArray{QJsonObject{
        {"sourceAlias",p["videos"].toArray().first().toObject()["source"]},{"inMs",0},{"durationMs",2000},
        {"evidenceUses",QJsonArray{QJsonObject{{"kind","frame"},{"ordinal",0}}}}}}}};
}
}
int main(){
    QTemporaryDir dir;check(dir.isValid(),"temp root");Store db(dir.filePath("store"));
    QJsonObject d=Edit::newDocument("fixture private title");
    const auto video=asset(dir,"video-native-id","fixture-video.mov","synthetic video bytes");
    auto a=asset(dir,"audio-native-id","fixture-audio.wav","synthetic audio bytes");a["kind"]="audio";a["durationMs"]=2000;
    auto c=asset(dir,"text-native-id","fixture-text.srt","synthetic text bytes");c["kind"]="subtitle";c["durationMs"]=0;
    const auto peer=asset(dir,"unused-native-peer","private-peer.mov","unused data");
    const QString project="project-local",owner="native-edit-owner",job="native-job",analyst="native-analysis-owner";
    d["id"]=project;d["revision"]=7;d["assets"]=QJsonArray{video,a,c,peer};
    // Store::get(documents) applies native automatic FPS; newDocument starts
    // at 30 but these imported fixture videos declare 25. Freeze the actual
    // normalized native draft, never authorize the pre-normalization hash.
    Edit::updateFrameRate(d);db.put("projects",project,{{"id",project}});db.saveDocument(d);
    check(d["fps"]==25&&db.get("documents",project)==d,"fixture uses actual normalized native draft before grant");
    QJsonObject consent{{"version",2},{"mode","all_imported"},{"remoteVisual",true},{"localSpeech",false},{"refresh",false},
        {"samplingPolicyFingerprint",QString(64,'a')},{"configurationFingerprint",QString(64,'b')},
        {"chunkMs",2000},{"localKinds",QJsonArray{"audio_wav","subtitle_srt"}},
        {"budget",QJsonObject{{"assets",8},{"chunks",8},{"frames",8},{"remotePosts",8},{"sourceMs",20000},{"sourceBytes",1048576}}}};
    db.put("chat/"+project,analyst,{{"id",analyst},{"role","user"},{"analysisOnly",true},
        {"sourceUnderstandingConsent",consent},{"sourceUnderstandingBasis",L::ownerBasisFor(d)}});
    L::OwnerPermit permit{project,analyst,7,consent,[]{return true;}};
    const auto queue=L::createAllImported(db,permit);
    check(!queue.isEmpty(),"native catalog fixture queue");
    const auto ar=localReceipt(db,queue,permit,a,true),cr=localReceipt(db,queue,permit,c,false);
    M::Authority auth{project,owner,job,ScopeEvidence::snapshotHash(d),0,7,
        {{video["id"].toString(),{{0,6000}}}},
        {a["id"].toString(),"external_audio",ar,0,0,2000,.5,{}},
        {c["id"].toString(),"authored_caption",cr,0,0,2000,0,{0,2000}},"Choose a calm visual story"};
    bool active=true,localFresh=true,videoFresh=true;
    const QJsonObject connection{{"id","fixture-connection"},{"kind","api"},{"endpoint","http://127.0.0.1:9999/v1"},{"model","synthetic"}};
    db.put("connections","fixture-connection",connection);
    const auto route=W::R::route(connection,"synthetic");
    const auto persist=[&]{
        db.put("chat/"+project,owner,{{"id",owner},{"role","user"},{"connectionId","fixture-connection"},{"requestedModel","synthetic"},
            {W::selectionKey,W::selection(auth)},{W::routeKey,route}});
        db.put("jobs",job,{{"id",job},{"projectId",project},{"scope",project},{"messageId",owner},{"stage","plan"},{"status","running"},
            {"requiresTimelineEdit",true},{"connectionId","fixture-connection"},{"requestedModel","synthetic"}});
        check(!W::persistExplicitGrant(db,auth,[]{return true;}),"native grant requires transaction");
        db.transaction([&]{check(!W::persistExplicitGrant(db,auth,[]{return false;}),"explicit native permission required");
            check(W::persistExplicitGrant(db,auth,[]{return true;}),"exact typed grant");});
    };persist();
    const auto current=[&]()->std::optional<M::Authority>{return W::currentAuthority(db,auth,[&]{return active;})();};
    const auto fresh=[&](const QJsonObject&,const QJsonObject&record){return localFresh?U::hash(record):QString{};};
    const auto id=video["id"].toString(),path=video["path"].toString(),digest=video["contentId"].toString();
    U::Grant g{project,owner,id,digest,profile(),{range(0,6000)},{},[&]{return active&&videoFresh;}};
    put(db,g,raw(path,{frame(0,2000,1000,"visible ocean",'b'),frame(2000,4000,3000,"other scene",'c')},{cue(500,1000,"uncertain cue")}));
    P::QualifiedSource qv{id,ScopeEvidence::snapshotHash(video),digest,g,[&]{return videoFresh?digest:QString{};}};
    QList<P::QualifiedSource> proofs{qv};
    const auto freeze=[&]{return M::Frozen::freeze(db,current,fresh,proofs);};
    const auto rawResponse=[](const QJsonObject&r){return QJsonDocument(r).toJson(QJsonDocument::Compact);};
    auto f=freeze();check(f.frozen(),"mixed frozen synthetic proof");
    const auto p=f.providerProjection();const auto serialized=rawResponse(p);
    check(p["purpose"].toObject()["goal"]==auth.goal,"bounded independent owner purpose");
    check(!M::privateContent(p,{"local_asr","authored_srt"}),"fixed provenance enum is not a private label");
    auto literalProbe=p;auto roles=literalProbe.value("roles").toArray();auto local=roles.last().toObject();
    auto ev=local.value("evidence").toObject();auto rows=ev.value("cues").toArray();auto first=rows.first().toObject();
    first["text"]="private-actual-name.srt";rows[0]=first;ev["cues"]=rows;local["evidence"]=ev;roles[roles.size()-1]=local;literalProbe["roles"]=roles;
    check(M::privateContent(literalProbe,{"private-actual-name.srt"}),"actual private label in evidence remains refused");
    check(M::privateContent(literalProbe,{"PRIVATE-ACTUAL-NAME.SRT"}),"case-folded private label remains refused");
    for(const auto&x:{project,owner,job,id,a["id"].toString(),c["id"].toString(),peer["id"].toString(),digest,ar,cr})
        check(!serialized.contains(x.toUtf8()),"no native identity or omitted peer");
    const auto good=response(f);
    W::Dispatch transport;
    const auto req=transport.request(db,f,proofs,connection);
    check(req["op"]=="sourceUnderstandingMultiRolePlan"&&!req.contains("prompt")&&
        !req["connection"].toObject().contains("sessionId")&&transport.request(db,f,proofs,connection).isEmpty(),"opaque one-shot dispatch");
    const QJsonObject reply{{"rawCandidate",QString::fromUtf8(rawResponse(good))},
        {"usage",QJsonObject{{"provider","api"},{"model","synthetic"},{"remoteRequests",1},{"input",2}}}};
    const auto wire=transport.rawCandidate(db,f,reply);
    check(wire==rawResponse(good)&&transport.rawCandidate(db,f,reply).isEmpty(),"raw one shot reply");
    auto candidate=f.validate(db,wire,proofs);
    check(!candidate.isEmpty()&&candidate["totalVideoMs"]==2000&&
        candidate["localRoles"].toArray().at(1).toObject()["cues"].toArray().size()==2,"exact native candidate and authored cues");
    check(db.get("documents",project)==d&&!db.hasRoundEdits(project,job),"no edit or receipt publication");
    check(f.validate(db,rawResponse(good),proofs).isEmpty()&&f.basisCurrent(db,proofs)&&f.authority()->epoch==0,"one shot reply with independently fresh epoch-zero basis");
    auto g2=freeze();check(g2.frozen()&&g2.providerProjection()["dispatch"]!=p["dispatch"],"fresh per-dispatch nonce");
    check(g2.validate(db,rawResponse(good),proofs).isEmpty(),"foreign/replayed dispatch");
    auto bad=[&](auto transform){
        auto x=freeze();check(x.frozen(),"independent synthetic freeze");
        auto r=response(x);transform(r);check(x.validate(db,rawResponse(r),proofs).isEmpty(),"strict candidate rejection");
    };
    const auto mutateSegment=[](QJsonObject&r,QString key,QJsonValue value){
        auto rows=r["segments"].toArray();auto row=rows.first().toObject();row[key]=value;rows[0]=row;r["segments"]=rows;};
    bad([&](QJsonObject&r){mutateSegment(r,"sourceAlias",id);});
    bad([&](QJsonObject&r){mutateSegment(r,"inMs",2000);});
    bad([&](QJsonObject&r){mutateSegment(r,"durationMs",1000);});
    bad([&](QJsonObject&r){mutateSegment(r,"evidenceUses",QJsonArray{QJsonObject{{"kind","authored_srt"},{"ordinal",0}}});});
    bad([](QJsonObject&r){auto roles=r["roles"].toArray();auto row=roles.first().toObject();row["gain"]=1;roles[0]=row;r["roles"]=roles;});
    bad([](QJsonObject&r){auto roles=r["roles"].toArray();auto row=roles.last().toObject();row["text"]="rewrite";roles[1]=row;r["roles"]=roles;});
    bad([](QJsonObject&r){r["unknown"]=true;});
    auto dup=freeze();auto bytes=rawResponse(response(dup));bytes.insert(1,"\"version\":1,");
    check(dup.validate(db,bytes,proofs).isEmpty(),"raw duplicate key");
    check(M::parseStrict("{\"key\":1,\"\\u006bey\":2}").isEmpty(),"escaped duplicate key");
    auto stale=freeze();const auto staleResponse=rawResponse(response(stale));active=false;
    check(stale.validate(db,staleResponse,proofs).isEmpty()&&!freeze().frozen(),"stale owner");
    active=true;localFresh=false;check(!freeze().frozen(),"unqualified current local bytes");localFresh=true;
    videoFresh=false;check(!freeze().frozen(),"unqualified video bytes");videoFresh=true;
    auth.epoch=1;check(!freeze().frozen(),"no persisted independent grant");persist();
    auth.caption.cueScope={750,2000};persist();check(!freeze().frozen(),"cannot truncate partially scoped cue");
    auth.caption.cueScope={0,2000};persist();
    auth.audio.queueReceipt=cr;persist();check(!freeze().frozen(),"foreign modality receipt");
    qInfo()<<"mixed synthetic contract fixtures passed; no media, helper or native write verification";
}
