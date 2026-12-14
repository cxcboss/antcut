#include "core/understandingproviderprojection.h"
#include <QTemporaryDir>
#include <QDebug>
#include <cstdlib>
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
QJsonObject asset(QString id,QString hidden,int duration){
    return {{"id",id},{"name",hidden},{"path","/tmp/"+hidden+".mov"},{"kind","video"},
        {"durationMs",duration},{"width",1280},{"height",720},{"fps",25},{"hasAudio",true}};
}
QJsonObject clip(QString id,QString aid,int start,int in,int duration){
    return {{"id",id},{"assetId",aid},{"track","video"},{"startMs",start},{"inMs",in},{"durationMs",duration},{"volume",.8}};
}
QJsonObject frame(int a,int b,int at,QString word,QChar identity){
    return {{"startMs",a},{"endMs",b},{"sampleMs",at},{"visualProvider","private-vision-model"},
        {"visualObservation",QJsonObject{{"frameId",QString("private-frame-%1").arg(at)},{"scene",word},
            {"events",QJsonArray{"observed movement"}},{"visibleText",QJsonArray{}}}},
        {"visualSampleIdentity",QJsonObject{{"jpegSha256",QString(64,identity)},{"timestamp",QJsonObject{
            {"status","exact"},{"pts",at},{"timeBaseNumerator",1},{"timeBaseDenominator",1000}}}}}};
}
QJsonObject cue(int a,int b,QString word){
    return {{"startMs",a},{"endMs",b},{"text",word},{"origin","local_asr"},{"uncertain",true}};
}
QJsonObject raw(QString privatePath,QJsonArray frames,QJsonArray speech){
    return {{"visualEvidenceVersion",1},{"path",privatePath},{"segments",frames},
        {"audio",QJsonObject{{"status","transcribed"},{"speech",speech}}}};
}
QString save(Store&db,U::Grant&g,const QJsonObject&r,int a,int b){
    const auto ref=SourceAnalysis::save(db,g.digest,{range(a,b)},r,"private-fixture-index","private-signature",false);
    g.currentRawRefs.insert(ref);
    check(!U::publish(db,g,ref,range(a,b)).isEmpty(),"immutable Store publication");
    return ref;
}
QJsonObject row(const P::Projection&p,const char*collection,int i){
    return p.payload[collection].toArray().at(i).toObject();
}
QByteArray wire(const P::Projection&p){return QJsonDocument(p.payload).toJson(QJsonDocument::Compact);}
void denied(const P::Projection&p,const char*why){
    check(!p.current&&p.payload["status"]=="unavailable"&&p.privateClipIds.isEmpty()&&p.privateSourceIds.isEmpty()&&
        !p.payload.contains("clips")&&!p.payload.contains("sources"),why);
}
QJsonObject findClip(const QJsonObject&d,const QString&id){
    for(const auto &v:d["clips"].toArray())if(v.toObject()["id"]==id)return v.toObject();
    return {};
}
}
int main(){
    QTemporaryDir dir;check(dir.isValid(),"temporary isolated real Store");
    Store db(dir.path());
    bool owner=true,sourceCurrent=true;
    int checksA=0,checksB=0,grantChecks=0;
    const QString project="fixture-project-private",turn="fixture-owner-private",
        aid="asset-primary-private",bid="asset-second-private",pid="asset-peer-private",
        c1="clip-one-private",c2="clip-two-private",off="clip-off-private",tr="clip-transition-private",
        peer="clip-peer-private",caption="clip-subtitle-private";
    const QString da(64,'d'),dbb(64,'b');
    auto aa=asset(aid,"secret-asset-A",10000),bb=asset(bid,"secret-asset-B",6000),pp=asset(pid,"secret-peer-file",10000);
    auto d=Edit::newDocument("secret-project-name");d["id"]=project;d["revision"]=17;
    // Actual doc order is independent of grant insertion/hash iteration.
    d["assets"]=QJsonArray{pp,bb,aa};
    auto one=clip(c1,aid,0,1000,2500),two=clip(c2,aid,4000,1500,2000),disabled=clip(off,pid,7000,200,1000),
         hidden=clip(peer,pid,10000,0,1000),transition=clip(tr,aid,8500,2000,1000);
    disabled["disabled"]=true;
    transition["transition"]=QJsonObject{{"id","dissolve"},{"durationMs",200},{"fromClipId",peer}};
    QJsonObject text{{"id",caption},{"track","subtitle"},{"startMs",0},{"durationMs",500},{"text","approved visible subtitle"},
        {"transcribedFrom",c1}};
    hidden["description"]="secret unrelated peer text";
    one["look"]=QJsonObject{{"preset","secret-style-id"},{"brightness",.1},{"path","/tmp/private-effect"}};
    d["clips"]=QJsonArray{one,hidden,two,disabled,transition,text};
    // Real native update to nominal duration/spans before freezing.
    Edit::apply(d,"setSpeed",{{"clipId",c2},{"speed",2.0}});
    check(findClip(d,c2)["sourceDurationMs"]==2000&&findClip(d,c2)["durationMs"]==1000,"actual Edit speed metadata");
    db.put("documents",project,d);
    const auto current=[&]{return db.get("documents",project);};
    const auto currentOwner=[&]{return owner;};

    U::Grant ga{project,turn,aid,da,profile(),{range(0,10000)},{},[&]{++grantChecks;return sourceCurrent;}};
    U::Grant gb{project,turn,bid,dbb,profile(),{range(0,6000)},{},[&]{++grantChecks;return sourceCurrent;}};
    const auto ra=save(db,ga,raw("/tmp/secret-asset-A.mov",{
        frame(0,1000,500,"private outside observation",'c'),frame(1000,2000,1500,"warm tea",'e'),
        frame(2000,3500,3000,"cup on tray",'f'),frame(3500,10000,6000,"secret outside late",'1')},
        {cue(1000,1600,"authorized words"),cue(3000,4000,"secret partial cue")}),0,10000);
    const auto rb=save(db,gb,raw("/tmp/secret-asset-B.mov",{
        frame(0,6000,2000,"bread plate",'2')},{cue(1000,2000,"second words")}),0,6000);
    ga.allowedRanges={range(1000,3500)};
    const QHash<QString,QList<T::Interval>> scopes{{aid,{{1000,3500}}},{bid,{{0,6000}}}};
    const QSet<QString> clips{c1,c2,off,tr,caption};
    const auto f=P::FrozenProjection::freeze(d,project,turn,17,clips,scopes,P::Access::SourceEvidence);
    P::QualifiedSource qa{aid,ScopeEvidence::snapshotHash(aa),da,ga,[&]{++checksA;return da;}},
        qb{bid,ScopeEvidence::snapshotHash(bb),dbb,gb,[&]{++checksB;return dbb;}};
    const auto result=f.compose(db,current,currentOwner,{qa,qb});
    check(result.current&&result.payload["status"]=="scoped_projection"&&result.payload["writeAuthority"]==false&&
        result.payload["revision"]==17&&result.payload["sources"].toArray().size()==2&&result.payload["clips"].toArray().size()==5,
        "current two-source scoped composer");
    check(result.privateSourceIds.value("s0")==bid&&result.privateSourceIds.value("s1")==aid&&
        result.privateClipIds.value("c0")==c1&&result.privateClipIds.value("c1")==c2&&
        result.privateClipIds.value("c2")==off&&!result.privateClipIds.values().contains(peer),
        "stable authorized order and separate private aliases");
    const auto first=row(result,"sources",0),second=row(result,"sources",1);
    check(first["source"]=="s0"&&second["source"]=="s1"&&
        first["declaredMedia"].toObject()["durationMs"]==6000&&
        second["declaredMedia"].toObject()["durationMs"]==10000&&
        second["declaredMedia"].toObject()["width"]==1280&&
        second["declaredMedia"].toObject()["hasAudio"]==true&&
        first["evidenceStatus"]=="observations_only"&&second["evidenceStatus"]=="observations_only",
        "authorized media geometry and real cache query evidence");
    const auto observations=second["observations"].toObject();
    check(observations["requestedRanges"]==QJsonArray{range(1000,3500)}&&
        observations["frames"].toArray().size()==2&&observations["speech"].toArray().size()==1&&
        observations["speech"].toArray().first().toObject()["uncertain"]==true&&
        observations["unsampledTime"]=="unknown"&&!observations.contains("source"),
        "range-restricted actual immutable fusion rows, ASR uncertainty retained");
    const auto firstClip=row(result,"clips",0),secondClip=row(result,"clips",1);
    check(firstClip["source"]=="s1"&&secondClip["source"]=="s1"&&
        firstClip["mappingStatus"]=="nominal_affine"&&secondClip["mappingStatus"]=="nominal_affine"&&
        firstClip["inMs"]==1000&&secondClip["speed"]==2&&secondClip["sourceDurationMs"]==2000,
        "same source alias correctly maps repeated 2x trim");
    const auto m1=firstClip["sourceMappings"].toArray().first().toObject(),m2=secondClip["sourceMappings"].toArray().first().toObject();
    check(m1["sourceRange"]==range(1000,3500)&&m1["timelineSampleRange"]==range(0,2500)&&
        m2["sourceRange"]==range(1500,3500)&&m2["timelineSampleRange"]==range(4000,5000)&&
        m2["sourceSpanMs"]==2000&&m2["timelineSpanMs"]==1000,
        "real nominal source/timeline mapping without render claims");
    check(row(result,"clips",2)["mappingStatus"]=="inactive"&&!row(result,"clips",2).contains("source")&&
        !row(result,"clips",2).contains("sourceMappings"),"disabled other-asset clip metadata doesn't authorize content");
    const auto transitionRow=row(result,"clips",3);
    check(transitionRow["mappingStatus"]=="unknown_transition"&&!transitionRow.contains("source")&&
        transitionRow["transition"].toObject()["status"]=="declared_not_rendered"&&
        !transitionRow["transition"].toObject().contains("fromClip"),
        "unknown transition not mapped or leaking other clip identity");
    check(row(result,"clips",4)["text"]=="approved visible subtitle"&&row(result,"clips",4)["transcribedFrom"]=="c0",
        "authorized editable caption and related clip alias only");
    const auto bytes=wire(result);
    for(const auto&hiddenValue:{project,turn,aid,bid,pid,c1,c2,off,tr,peer,caption,da,dbb,ra,rb,
        QString("secret-asset-A"),QString("secret-asset-B"),QString("secret-peer-file"),QString("secret unrelated peer text"),
        QString("private outside observation"),QString("secret outside late"),QString("secret partial cue"),
        QString("private-vision-model"),QString("private-frame"),QString("secret-style-id"),QString("secret-project-name"),
        QString("rawRef"),QString("assetId"),QString("projectId"),QString("jpegSha256"),QString("private-effect")})
        check(!bytes.contains(hiddenValue.toUtf8()),"no private source/peer/history/identity field");
    check(checksA==2&&checksB==2,"content identity checked at entry and before return");

    const auto missing=f.compose(db,current,currentOwner,{qa});
    check(missing.current&&row(missing,"sources",0)["evidenceStatus"]=="unavailable"&&
        !row(missing,"sources",0).contains("observations")&&row(missing,"sources",1)["evidenceStatus"]=="observations_only",
        "explicit authorized source without current evidence reported unavailable");
    auto emptyProof=qb;emptyProof.grant.currentRawRefs.clear();
    const auto unknown=f.compose(db,current,currentOwner,{qa,emptyProof});
    check(unknown.current&&row(unknown,"sources",0)["evidenceStatus"]=="unknown"&&
        row(unknown,"sources",0)["observations"].toObject()["frames"].toArray().isEmpty(),
        "no current receipt is unknown, not recognized or silent");

    auto wrong=qa;wrong.grant.owner="wrong-owner";denied(f.compose(db,current,currentOwner,{wrong,qb}),"wrong owner");
    wrong=qa;wrong.grant.project="wrong-project";denied(f.compose(db,current,currentOwner,{wrong,qb}),"wrong project");
    wrong=qa;wrong.grant.asset=pid;denied(f.compose(db,current,currentOwner,{wrong,qb}),"same bytes other asset has no authority");
    wrong=qa;wrong.assetRowHash=ScopeEvidence::snapshotHash(pp);denied(f.compose(db,current,currentOwner,{wrong,qb}),"wrong actual asset row");
    wrong=qa;wrong.currentActualContentId=[&]{return dbb;};denied(f.compose(db,current,currentOwner,{wrong,qb}),"wrong independently current source bytes");
    wrong=qa;wrong.grant.currentRawRefs={rb};denied(f.compose(db,current,currentOwner,{wrong,qb}),"foreign digest receipt");
    wrong=qa;wrong.grant.currentRawRefs={da+"/"+QString(64,'8')};
    denied(f.compose(db,current,currentOwner,{wrong,qb}),"well-shaped but nonexistent raw receipt");
    wrong=qa;wrong.grant.allowedRanges={range(0,10000)};
    denied(f.compose(db,current,currentOwner,{wrong,qb}),"grant cannot silently expand frozen source scope");
    wrong=qa;wrong.assetId=pid;wrong.assetRowHash=ScopeEvidence::snapshotHash(pp);wrong.grant.asset=pid;
    denied(f.compose(db,current,currentOwner,{wrong}),"proof not explicitly scoped, even if same valid source bytes");
    denied(f.compose(db,current,currentOwner,{qa,qa}),"duplicate source proof");
    sourceCurrent=false;denied(f.compose(db,current,currentOwner,{qa,qb}),"stale grant callback");sourceCurrent=true;
    owner=false;denied(f.compose(db,current,currentOwner,{qa,qb}),"stale owner");owner=true;
    auto late=qa;int calls=0;late.currentActualContentId=[&]{return ++calls==1?da:dbb;};
    denied(f.compose(db,current,currentOwner,{late,qb}),"source changes before final envelope leaves host");
    auto lateDoc=qa;calls=0;lateDoc.currentActualContentId=[&]{
        if(++calls==2){auto changed=d;changed["revision"]=18;db.put("documents",project,changed);}
        return da;};
    denied(f.compose(db,current,currentOwner,{lateDoc,qb}),"revision changes at final proof");
    db.put("documents",project,d);
    auto changed=d;auto changedRows=changed["clips"].toArray();auto changedClip=changedRows[0].toObject();
    changedClip["volume"]=.5;changedRows[0]=changedClip;changed["clips"]=changedRows;db.put("documents",project,changed);
    denied(f.compose(db,current,currentOwner,{qa,qb}),"same-revision native mutation invalidates projection");
    db.put("documents",project,d);

    const auto meta=P::FrozenProjection::freeze(d,project,turn,17,{c2,caption},{},P::Access::MetadataOnly);
    const int before=checksA+checksB+grantChecks;
    const auto mr=meta.compose(db,current,currentOwner);
    check(mr.current&&mr.payload["sourceAccess"]=="metadata_only"&&mr.payload["sources"].toArray().isEmpty()&&
        mr.privateSourceIds.isEmpty()&&row(mr,"clips",0)["inMs"]==1500&&row(mr,"clips",0)["speed"]==2&&
        !row(mr,"clips",0).contains("source")&&!row(mr,"clips",0).contains("observations")&&
        checksA+checksB+grantChecks==before,"metadata-only actual clip geometry never queries source or callbacks");
    denied(meta.compose(db,current,currentOwner,{qa}),"metadata-only refuses injected source proof");
    check(checksA+checksB+grantChecks==before,"metadata-only rejected proof untouched");
    denied(P::FrozenProjection::freeze(d,project,turn,17,{c2},scopes,P::Access::MetadataOnly).compose(db,current,currentOwner),
        "metadata-only cannot mint source grant from clip geometry");
    auto emptyTimeline=d;emptyTimeline["clips"]=QJsonArray{};emptyTimeline["revision"]=19;
    db.put("documents",project,emptyTimeline);
    const auto bin=P::FrozenProjection::freeze(emptyTimeline,project,turn,19,{},scopes,P::Access::SourceEvidence);
    const auto binResult=bin.compose(db,current,currentOwner,{qa,qb});
    check(binResult.current&&binResult.payload["clips"].toArray().isEmpty()&&
        row(binResult,"sources",0)["source"]=="s0"&&row(binResult,"sources",1)["declaredMedia"].toObject()["durationMs"]==10000,
        "empty timeline explicit source bins provide bounded real media geometry for future planning");
    auto duplicate=emptyTimeline;duplicate["assets"]=QJsonArray{aa,aa,bb};
    denied(P::FrozenProjection::freeze(duplicate,project,turn,19,{},scopes,P::Access::SourceEvidence).compose(db,current,currentOwner),
        "duplicate actual source IDs denied");
    check(db.get(SourceAnalysis::dataSpace,ra)["path"]=="/tmp/secret-asset-A.mov"&&
        db.get(SourceAnalysis::dataSpace,rb)["path"]=="/tmp/secret-asset-B.mov","composer never changes immutable raw Store rows");
    qInfo()<<"UNDERSTANDING_PROVIDER_PROJECTION_PILOT passed";
    return 0;
}
