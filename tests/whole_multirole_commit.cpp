#include "wholemultirolecommit.h"
namespace N=WholeMultiroleCommit;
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
    auto c=asset(dir,"text-native-id","fixture-text.srt","1\n00:00:00,500 --> 00:00:01,000\nauthored words\n\n2\n00:00:01,500 --> 00:00:02,000\nanother authored cue\n");c["kind"]="subtitle";c["durationMs"]=0;
    const auto peer=asset(dir,"unused-native-peer","private-peer.mov","unused data");
    const QString project="project-local",owner="native-edit-owner",job="native-job",analyst="native-analysis-owner";
    d["id"]=project;d["revision"]=7;d["fps"]=25;d["assets"]=QJsonArray{video,a,c,peer};db.put("projects",project,{{"id",project}});db.saveDocument(d);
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
        {c["id"].toString(),"authored_caption",cr,0,0,2000,0,{0,2000}}};
    const QString prompt="Create exact synthetic editable whole draft";
    auto nativeConsent=N::commitGrant(auth,"voice");
    const auto persist=[&]{
        db.put("chat/"+project,owner,{{"id",owner},{"role","user"},{"text",prompt},{N::grantKey,nativeConsent},{"sourceUnderstandingMultiRoleGrant",M::identity(auth)}});
        db.put("jobs",job,{{"id",job},{"projectId",project},{"scope",project},{"messageId",owner},{"stage","plan"},{"status","running"},
            {"requiresTimelineEdit",true},{"prompt",prompt},{N::grantKey,nativeConsent},{"sourceUnderstandingMultiRoleGrant",M::identity(auth)}});
    };persist();
    bool active=true,localFresh=true,videoFresh=true;
    const auto current=[&]()->std::optional<M::Authority>{return active?std::optional<M::Authority>(auth):std::nullopt;};
    const auto fresh=[&](const QJsonObject&,const QJsonObject&record){return localFresh?U::hash(record):QString{};};
    const auto id=video["id"].toString(),path=video["path"].toString(),digest=video["contentId"].toString();
    U::Grant g{project,owner,id,digest,profile(),{range(0,6000)},{},[&]{return active&&videoFresh;}};
    put(db,g,raw(path,{frame(0,2000,1000,"visible ocean",'b'),frame(2000,4000,3000,"other scene",'c')},{cue(500,1000,"uncertain cue")}));
    P::QualifiedSource qv{id,ScopeEvidence::snapshotHash(video),digest,g,[&]{return videoFresh?digest:QString{};}};
    QList<P::QualifiedSource> proofs{qv};
    const auto freeze=[&]{return M::Frozen::freeze(db,current,fresh,proofs);};
    const auto rawResponse=[](const QJsonObject&r){return QJsonDocument(r).toJson(QJsonDocument::Compact);};

    auto monitor=std::make_shared<ProposalSourceProof::Monitor>();
    auto held=N::HeldSources::prepare(d,auth,monitor);
    check(held.current(d,auth),"real original byte/open-object guards");
    auto untouched=[&]{check(db.get("documents",project)==d&&!db.hasRoundEdits(project,job)&&
        db.get(N::receiptSpace,job).isEmpty()&&!db.applied(N::appliedKey(job)),"public timeline/receipt unchanged");};
    auto rejected=[&](M::Frozen&f,const QJsonObject&r){return N::commit(db,f,rawResponse(r),proofs,held,nativeConsent,[&]{return active;}).status==N::Status::Rejected;};
    auto missing=freeze();check(missing.frozen(),"private proposal with independent role grant");
    auto previous= nativeConsent;nativeConsent={};persist();check(rejected(missing,response(missing)),"native pairing absent");untouched();
    nativeConsent=previous;persist();
    auto wrongMapping=freeze();auto wrongReply=response(wrongMapping);nativeConsent["offsetMs"]=1;persist();
    check(rejected(wrongMapping,wrongReply),"mapping offset not zero");untouched();nativeConsent=previous;persist();
    auto raw=freeze();auto r=response(raw);auto segments=r["segments"].toArray();auto seg=segments.first().toObject();seg["sourceAlias"]=id;segments[0]=seg;r["segments"]=segments;
    check(rejected(raw,r),"model native ID rejected");untouched();
    auto stale=freeze();const auto staleReply=response(stale);active=false;check(rejected(stale,staleReply),"cancel/stale owner");untouched();active=true;
    // Force live callback to fail only AFTER writes execute inside transaction.
    auto rollback=freeze();check(rollback.frozen(),"rollback fixture grant");
    bool reachedAfterWrite=false;
    auto rolled=N::commit(db,rollback,rawResponse(response(rollback)),proofs,held,nativeConsent,[&]{
        if(db.writeTransactionActive()&&!db.get(N::receiptSpace,job).isEmpty()){reachedAfterWrite=true;return false;}
        return active;
    });
    check(reachedAfterWrite&&rolled.status==N::Status::Rejected,"post-write CAS rollback executed");untouched();
    // Mutation after holding source bytes, preserving stale input metadata.
    auto physical=freeze();const auto physicalReply=response(physical);
    write(a["path"].toString(),"synthetic audio changed");
    check(rejected(physical,physicalReply),"source guard changed");untouched();
    write(a["path"].toString(),"synthetic audio bytes");
    held=N::HeldSources::prepare(d,auth,monitor);
    check(held.current(d,auth),"fresh actual guards after restoration");
    auto final=freeze();check(final.frozen(),"current independent grant");
    auto result=N::commit(db,final,rawResponse(response(final)),proofs,held,nativeConsent,[&]{return active;});
    check(result.status==N::Status::Committed,"actual native atomic Store publication");
    check(result.document["revision"]==8&&result.document["assets"]==d["assets"]&&db.get("documents",project)==result.document&&
        db.hasSingleActiveAIRoundEdit(project,job)&&db.applied(N::appliedKey(job)),"one revision, one history, assets unchanged");
    const auto rows=result.document["clips"].toArray();
    check(rows.size()==4&&rows.at(0).toObject()["track"]=="video"&&rows.at(1).toObject()["track"]=="voice"&&
        rows.at(1).toObject()["volume"]==0.5&&rows.at(2).toObject()["startMs"]==500&&rows.at(3).toObject()["startMs"]==1500&&
        rows.at(3).toObject()["text"]=="another authored cue","exact native editable role rows and clocks");
    check(db.get(N::receiptSpace,job)==result.receipt&&result.receipt["authoredAssociations"].toObject().size()==2,
        "private atomic native receipt with authored associations");
    check(N::commit(db,final,rawResponse(response(final)),proofs,held,nativeConsent,[&]{return active;}).status==N::Status::Rejected,
        "duplicate native commit blocked");
    // Store-native round patch and replay, persisted through cold reopen.
    const auto undo=db.undoEntries(project,false,true);check(undo.size()==1,"one native undo entry");
    const auto entry=undo.first().toObject();auto undone=db.get("documents",project);
    check(Edit::replay(undone,entry["patch"].toArray(),true)==0&&ScopeEvidence::semanticHash(undone)==ScopeEvidence::semanticHash(d),
        "whole undo restores blank doc and all peers");
    undone["revision"]=9;undone["updatedAt"]=nowISO();
    db.transaction([&]{db.saveDocument(undone);db.markUndo(entry["seq"].toInteger(),true);});
    {Store cold(dir.filePath("store"),Store::Access::ReadOnly);check(cold.get("documents",project)==undone,"cold undone public document");}
    const auto redo=db.undoEntries(project,true,true);check(redo.size()==1,"one native redo entry");
    auto replay=undone;check(Edit::replay(replay,redo.first().toObject()["patch"].toArray(),false)==0&&
        ScopeEvidence::semanticHash(replay)==ScopeEvidence::semanticHash(result.document),"whole redo restores exact row identities and timing");
    replay["revision"]=10;replay["updatedAt"]=nowISO();db.transaction([&]{db.saveDocument(replay);db.markUndo(entry["seq"].toInteger(),false);});
    {Store cold(dir.filePath("store"),Store::Access::ReadOnly);check(cold.get("documents",project)==replay&&cold.get(N::receiptSpace,job)==result.receipt,"cold redo and private native receipt");}
    check(fileHash(a["path"].toString())==a["contentId"].toString()&&fileHash(c["path"].toString())==c["contentId"].toString()&&
        fileHash(video["path"].toString())==video["contentId"].toString()&&fileHash(peer["path"].toString())==peer["contentId"].toString(),
        "original bytes and peer retained");
    qInfo()<<"native atomic Store synthetic integration passed; separate actual media qualification required";
}
