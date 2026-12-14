#include "core/sourceunderstandingplan.h"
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
QJsonObject use(QString kind,int n){return {{"kind",kind},{"ordinal",n}};}
QJsonObject piece(QString alias,int in,int length,QJsonArray evidence){
    return {{"sourceAlias",alias},{"inMs",in},{"durationMs",length},{"evidenceUses",evidence},
        {"reason","A tentative creative choice only"}};
}
QJsonObject response(QJsonArray segments){
    return {{"version",1},{"disposition","assemble"},{"segments",segments},{"reply","Unverified model suggestion only"}};
}
void rejected(const C::ValidatedCandidate&p,const char*why){
    check(p.disposition()==C::Disposition::Rejected&&p.nativeCandidate().isEmpty(),why);
}
void clarify(const C::ValidatedCandidate&p,const char*why){
    check(p.disposition()==C::Disposition::Clarify&&p.nativeCandidate().isEmpty(),why);
}
struct OwnerFixture{QString job,turn;QJsonObject proof;};
OwnerFixture bindOwner(Store&db,const QJsonObject&d,const QString&job,const QString&turn,const QString&prompt){
    const auto pid=d.value("id").toString();
    QJsonObject owner{{"id",turn},{"role","user"},{"text",prompt},{"connectionId","fixture-provider"}};
    const auto proof=ProviderWholeScope::freeze(db,pid,owner,d);
    check(proof.value("constraints").toObject().value("emptyCreativeV2")==true&&
        proof.value("constraints").toObject().value("noExport")==true,"real ordinary empty creative owner parser and certificate");
    owner["providerWholeScopeAtSend"]=proof;owner["emptyCreativeV2Required"]=true;
    db.put("chat/"+pid,turn,owner);
    const QJsonObject nativeJob{{"id",job},{"projectId",pid},{"scope",pid},{"messageId",turn},{"prompt",prompt},
        {"status","running"},{"stage","plan"},{"requiresTimelineEdit",true},{"wantsExport",false},{"commands",QJsonArray{}},
        {"emptyCreativeV2Required",true},{"providerWholeScopeAtSend",proof}};
    db.put("jobs",job,nativeJob);
    check(ProviderWholeScope::current(db,nativeJob,d)==proof,"actual persisted owner/project/head certificate current");
    return {job,turn,proof};
}
}
int main(){
    qputenv("ANTCUT_EMPTY_CREATIVE_V2_ENABLE","1");
    QTemporaryDir dir;check(dir.isValid(),"isolated temporary root");
    const auto storage=dir.filePath("store");
    const QString project="actual-local-project",aid="native-source-A",bid="native-source-B",pid="native-omitted-peer";
    const QString prompt="做一部约4秒旅行短片，让观众感到安静舒适，不用「omitted-fixture.mov」素材，不添加字幕和音乐，保留原声";
    const auto aa=asset(dir,aid,"first-fixture.mov","synthetic source bytes A");
    const auto bb=asset(dir,bid,"second-fixture.mov","synthetic source bytes B");
    const auto pp=asset(dir,pid,"omitted-fixture.mov","synthetic excluded source bytes");
    const auto pa=aa.value("path").toString(),pb=bb.value("path").toString();
    const auto da=aa.value("contentId").toString(),dbb=bb.value("contentId").toString();
    auto d=Edit::newDocument("private test draft");d["id"]=project;d["revision"]=11;d["fps"]=25;d["fpsAutomatic"]=false;
    d["assets"]=QJsonArray{aa,pp,bb};
    d["markers"]=QJsonArray{};d["workRange"]=QJsonObject{};d["exportSegments"]=QJsonArray{};
    bool active=true;
    const auto activeOwner=[&]{return active;};
    const QHash<QString,QList<T::Interval>> ranges{{aid,{{0,6000}}},{bid,{{0,6000}}}};
    const auto good=response({piece("s0",0,2000,{use("frame",0),use("speech",0)}),
                              piece("s1",1000,2000,{use("frame",1),use("speech",0)})});
    C::FrozenCandidate frozen;C::ValidatedCandidate accepted;QJsonObject after;QString ra,rb,round;
    {
        Store db(storage);db.saveDocument(d);
        const auto owner=bindOwner(db,d,"creative-fixture-job","creative-fixture-turn",prompt);round=owner.job;
        check(owner.proof.value("sources").toObject().size()==2&&!owner.proof.value("sources").toObject().contains(pid),
            "existing explicit owner exclusion, no peer source grant");
        U::Grant ga{project,owner.turn,aid,da,profile(),{range(0,6000)},{},[&]{return active&&fileHash(pa)==da;}};
        U::Grant gb{project,owner.turn,bid,dbb,profile(),{range(0,6000)},{},[&]{return active&&fileHash(pb)==dbb;}};
        ra=put(db,ga,raw(pa,{frame(0,2000,1000,"walk towards sea",'b'),frame(2000,4000,2000,"ocean view",'c')},
            {cue(500,1000,"uncertain sea cue"),cue(1800,2800,"crossing phrase")}));
        rb=put(db,gb,raw(pb,{frame(0,1000,500,"quiet path",'e'),frame(1000,3500,2000,"trees moving",'f')},
            {cue(1200,1800,"uncertain tree cue")}));
        P::QualifiedSource qa{aid,ScopeEvidence::snapshotHash(aa),da,ga,[&]{return fileHash(pa);}},
            qb{bid,ScopeEvidence::snapshotHash(bb),dbb,gb,[&]{return fileHash(pb);}};
        const QList<P::QualifiedSource> proofs{qa,qb};
        const auto readCurrent=[&]{return db.get("documents",project);};
        const auto b2Scope=P::FrozenProjection::freeze(d,project,owner.turn,11,{},ranges,P::Access::SourceEvidence);
        const auto envelope=b2Scope.compose(db,readCurrent,activeOwner,proofs);
        check(envelope.current&&envelope.privateSourceIds.value("s0")==aid&&envelope.privateSourceIds.value("s1")==bid,
            "actual composed evidence and private aliases");
        frozen=C::FrozenCandidate::freeze(db,owner.job,envelope,proofs,activeOwner);
        check(frozen.frozen()&&frozen.providerProjection()==envelope.payload,"exact B2 independently recomposed by current owner grant");
        accepted=frozen.validate(db,good,proofs,activeOwner);
        check(accepted.disposition()==C::Disposition::Candidate,"valid two-source creative candidate");
        const QJsonObject expectedNative{{"type","assembleVideo"},{"segments",QJsonArray{
            QJsonObject{{"assetId",aid},{"inMs",0},{"durationMs",2000}},
            QJsonObject{{"assetId",bid},{"inMs",1000},{"durationMs",2000}}}}};
        check(accepted.nativeCandidate()==expectedNative&&db.get("documents",project)==d&&!db.hasRoundEdits(project,round),
            "candidate only, no raw model reason, evidence claim or actual write");
        const auto validate=[&](const QJsonObject&r){return frozen.validate(db,r,proofs,activeOwner);};
        auto bad=good;bad["commands"]=QJsonArray{QJsonObject{{"type","export"}}};rejected(validate(bad),"mixed extra native commands denied");
        bad=good;bad["version"]=2;rejected(validate(bad),"unknown contract version denied");
        bad=good;bad["reply"]=pa;rejected(validate(bad),"raw path text denied");
        bad=good;bad["disposition"]="clarify";rejected(validate(bad),"clarification cannot carry edit");
        clarify(validate({{"version",1},{"disposition","clarify"},{"segments",QJsonArray{}},{"reply","Need more information"}}),
            "honest bounded clarification, no native command");
        const auto alter=[&](QString key,QJsonValue value){
            auto r=good;auto ss=r.value("segments").toArray();auto s=ss.first().toObject();s[key]=value;ss[0]=s;r["segments"]=ss;return r;};
        rejected(validate(alter("sourceAlias",aid)),"actual native asset id isn't model alias");
        rejected(validate(alter("sourceAlias","s2")),"hidden/ungranted peer alias");
        rejected(validate(alter("volume",0.0)),"no new gain or arbitrary operation");
        rejected(validate(alter("inMs",-1)),"negative source time");
        rejected(validate(alter("inMs",.5)),"fractional source time");
        rejected(validate(alter("durationMs",7000)),"outside exact authorized source range");
        rejected(validate(alter("durationMs",249)),"below bounded first-pilot duration");
        rejected(validate(alter("evidenceUses",QJsonArray{use("frame",1)})),"half-open frame at right boundary is not evidence in original piece");
        rejected(validate(alter("evidenceUses",QJsonArray{use("frame",999)})),"fabricated observation ID");
        rejected(validate(alter("evidenceUses",QJsonArray{use("speech",1)})),"incomplete ASR cue at segment boundary");
        rejected(validate(alter("evidenceUses",QJsonArray{use("metric",0)})),"unsupported observation kind");
        rejected(validate(alter("evidenceUses",QJsonArray{use("frame",0),use("frame",0)})),"duplicate observation reference");
        clarify(validate(alter("evidenceUses",QJsonArray{})),"no observation reference requires clarification");
        rejected(validate(response({piece("s0",0,2000,{use("frame",0)}),piece("s0",1000,2000,{use("frame",1)})})),
            "overlapping same-source reuse refused");
        check(validate(response({piece("s0",0,2000,{use("frame",0)}),piece("s0",2000,2000,{use("frame",1)})})).disposition()==C::Disposition::Candidate,
            "different nonoverlapping intervals of the same authorized source remain valid");
        rejected(validate(response({piece("s0",0,1500,{use("frame",0)})})),
            "valid evidence alone cannot violate explicit owner duration");
        QJsonArray tooMany;for(int i=0;i<9;++i)tooMany.append(piece("s0",0,2000,{use("frame",0)}));
        rejected(validate(response(tooMany)),"segment count budget");

        auto forged=envelope;auto entries=forged.payload.value("sources").toArray();auto first=entries.first().toObject();
        auto observations=first.value("observations").toObject();auto frames=observations.value("frames").toArray();
        auto frameRow=frames.first().toObject();frameRow["sampleMs"]=1;frames[0]=frameRow;observations["frames"]=frames;
        first["observations"]=observations;entries[0]=first;forged.payload["sources"]=entries;
        check(!C::FrozenCandidate::freeze(db,owner.job,forged,proofs,activeOwner).frozen(),"fabricated B2 shape rejected by exact independent recompose");
        forged=envelope;forged.privateSourceIds["s1"]=pid;
        check(!C::FrozenCandidate::freeze(db,owner.job,forged,proofs,activeOwner).frozen(),"forged alias-to-native mapping");
        auto forgedJob=db.get("jobs",round);forgedJob["id"]="unknown-owner-job";forgedJob.remove("providerWholeScopeAtSend");
        db.put("jobs","unknown-owner-job",forgedJob);
        check(!C::FrozenCandidate::freeze(db,"unknown-owner-job",envelope,proofs,activeOwner).frozen(),
            "unknown owner certificate cannot reuse otherwise valid projection");
        const auto meta=P::FrozenProjection::freeze(d,project,owner.turn,11,{}, {},P::Access::MetadataOnly).compose(db,readCurrent,activeOwner);
        check(meta.current&&!C::FrozenCandidate::freeze(db,owner.job,meta,{},activeOwner).frozen(),
            "metadata-only scope cannot mint creative candidate");
        const auto missing=b2Scope.compose(db,readCurrent,activeOwner,{qa});
        auto incomplete=C::FrozenCandidate::freeze(db,owner.job,missing,{qa},activeOwner);
        check(incomplete.frozen(),"honest missing source envelope can exist");
        clarify(incomplete.validate(db,response({piece("s0",0,2000,{use("frame",0)}),
            piece("s0",2000,2000,{use("frame",1)})}),{qa},activeOwner),
            "ordinary current-bin composition cannot quietly skip unavailable permitted source");
        active=false;rejected(validate(good),"active owner/project changed");active=true;
        auto oldJob=db.get("jobs",round);auto staleJob=oldJob;staleJob["wantsExport"]=true;db.put("jobs",round,staleJob);
        rejected(validate(good),"export scope change denied");db.put("jobs",round,oldJob);
        staleJob=oldJob;staleJob["requiresTimelineEdit"]=false;db.put("jobs",round,staleJob);
        rejected(validate(good),"active host job no longer permits editing candidate");db.put("jobs",round,oldJob);
        auto marked=d;marked["markers"]=QJsonArray{QJsonObject{{"atMs",0}}};db.saveDocument(marked);
        rejected(validate(good),"marker added invalidates empty native draft");db.saveDocument(d);
        auto alteredDoc=d;alteredDoc["width"]=333;db.saveDocument(alteredDoc);
        rejected(validate(good),"same revision actual document mutation");db.saveDocument(d);
        alteredDoc=d;alteredDoc["revision"]=12;db.saveDocument(alteredDoc);
        rejected(validate(good),"native revision changed");db.saveDocument(d);
        auto wrongProof=qa;wrongProof.currentActualContentId=[&]{return dbb;};
        rejected(frozen.validate(db,good,{wrongProof,qb},activeOwner),"fresh independent byte identity wrong");
        check(db.get("documents",project)==d&&!db.hasRoundEdits(project,round),"all candidate gates zero native writes");

        // Actual native operation and transaction only for this test fixture.
        // The module itself cannot perform these writes.
        accepted=validate(good);check(accepted.disposition()==C::Disposition::Candidate,"fresh candidate immediately before fixture apply");
        after=d;const auto label=Edit::apply(after,"assembleVideo",accepted.nativeCandidate());
        check(frozen.verifyNativeResult(accepted,d,after),"real native assembled document structural post-check");
        auto tampered=after;auto rows=tampered.value("clips").toArray();auto clip=rows.first().toObject();clip["volume"]=0;rows[0]=clip;tampered["clips"]=rows;
        check(!frozen.verifyNativeResult(accepted,d,tampered),"original sound default protected");
        tampered=after;rows=tampered.value("clips").toArray();clip=rows.first().toObject();clip["fadeInMs"]=20;rows[0]=clip;tampered["clips"]=rows;
        check(!frozen.verifyNativeResult(accepted,d,tampered),"extra generated effect not accepted");
        tampered=after;rows=tampered.value("clips").toArray();clip=rows.first().toObject();clip["assetId"]=pid;rows[0]=clip;tampered["clips"]=rows;
        check(!frozen.verifyNativeResult(accepted,d,tampered),"other source not accepted");
        tampered=after;rows=tampered.value("clips").toArray();clip=rows.first().toObject();clip["startMs"]=1;rows[0]=clip;tampered["clips"]=rows;
        check(!frozen.verifyNativeResult(accepted,d,tampered),"timeline gap not accepted");
        tampered=after;tampered["name"]="changed draft";check(!frozen.verifyNativeResult(accepted,d,tampered),"project attrs preserved");
        tampered=after;tampered["assets"]=QJsonArray{aa,bb};check(!frozen.verifyNativeResult(accepted,d,tampered),"peer assets preserved");
        tampered=after;tampered["exportSegments"]=QJsonArray{range(0,4000)};check(!frozen.verifyNativeResult(accepted,d,tampered),"no export boundary added");
        const auto patch=Edit::diff(d,after);check(!patch.isEmpty(),"actual native edit diff");
        for(const auto&v:patch)check(v.toObject().value("space")=="clips","actual diff only authorized timeline rows");
        db.transaction([&]{db.saveDocument(after);db.record(project,"AI",label,round,patch);});
        check(db.get("documents",project)==after&&db.hasSingleActiveAIRoundEdit(project,round),"actual persisted native fixture receipt");
        rejected(validate(good),"same authority cannot replay an already committed round");
    }
    {
        Store db(storage);auto actual=db.get("documents",project);
        check(actual==after&&frozen.verifyNativeResult(accepted,d,actual),"cold native document structural check");
        const auto undo=db.undoEntries(project,false,true);check(undo.size()==1,"actual durable round undo");
        const auto entry=undo.first().toObject();
        check(Edit::replay(actual,entry.value("patch").toArray(),true)==0&&actual==d,"exact persisted inverse");
        db.transaction([&]{db.saveDocument(actual);db.markUndo(entry.value("seq").toInteger(),true);});
    }
    {
        Store db(storage);auto actual=db.get("documents",project);
        const auto redo=db.undoEntries(project,true,false);check(redo.size()==1,"actual cold redo record");
        const auto entry=redo.first().toObject();
        check(Edit::replay(actual,entry.value("patch").toArray(),false)==0&&actual==after,"exact persisted redo");
        db.transaction([&]{db.saveDocument(actual);db.markUndo(entry.value("seq").toInteger(),false);});
        check(db.get("documents",project)==after&&fileHash(pa)==da&&fileHash(pb)==dbb,"actual redo and original synthetic file bytes unchanged");

        // Independent empty draft with a fresh explicit owner and same
        // test-generated source bytes. Mutation below must revoke actual
        // source freshness before any write, not rely on the old round.
        auto other=d;const QString otherProject="fresh-private-project";other["id"]=otherProject;
        db.saveDocument(other);
        const auto owner=bindOwner(db,other,"new-creative-fixture-job","new-creative-fixture-turn",prompt);
        U::Grant ga{otherProject,owner.turn,aid,da,profile(),{range(0,6000)},{ra},
            [&]{return active&&fileHash(pa)==da;}};
        U::Grant gb{otherProject,owner.turn,bid,dbb,profile(),{range(0,6000)},{rb},
            [&]{return active&&fileHash(pb)==dbb;}};
        const QList<P::QualifiedSource> proofs{
            {aid,ScopeEvidence::snapshotHash(aa),da,ga,[&]{return fileHash(pa);}},
            {bid,ScopeEvidence::snapshotHash(bb),dbb,gb,[&]{return fileHash(pb);}}};
        const auto b2=P::FrozenProjection::freeze(other,otherProject,owner.turn,11,{},ranges,P::Access::SourceEvidence)
            .compose(db,[&]{return db.get("documents",otherProject);},activeOwner,proofs);
        const auto live=C::FrozenCandidate::freeze(db,owner.job,b2,proofs,activeOwner);
        check(live.frozen()&&live.validate(db,good,proofs,activeOwner).disposition()==C::Disposition::Candidate,
            "fresh independent owner and actual current bytes can qualify same immutable receipt");
        write(pa,"synthetic source bytes Z");
        const auto changedDigest=fileHash(pa);
        check(changedDigest!=da,"real changed source file bytes");
        rejected(live.validate(db,good,proofs,activeOwner),"actual source byte replacement invalidates candidate");
        check(db.get("documents",otherProject)==other&&!db.hasRoundEdits(otherProject,owner.job),"source-change denial leaves draft unchanged");
        write(pa,"synthetic source bytes A");
        check(fileHash(pa)==da,"test-only mutated bytes restored");
    }
    qInfo()<<"SOURCE_UNDERSTANDING_PLAN_PILOT passed";
    return 0;
}
