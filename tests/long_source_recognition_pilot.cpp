// Isolated Store contract fixture only. It does NOT decode real media,
// invoke an online model, prove a producer receipt, or touch a timeline.
// The synthetic host callbacks model independent native qualification.
#include "../src/core/longsourcerecognition.h"
#include <QCoreApplication>
#include <QTemporaryDir>
#include <cstdio>
#include <stdexcept>

namespace C=SourceUnderstandingCatalog;
namespace U=SourceUnderstanding;
namespace {
void check(bool ok,const char*why){
    std::fprintf(stdout,"%s %s\n",ok?"PASS":"RED",why);std::fflush(stdout);
    if(!ok)throw std::runtime_error(why);
}
void trace(const char*name,const QJsonObject&body){
    const auto json=QJsonDocument(body).toJson(QJsonDocument::Compact);
    std::fprintf(stdout,"RAW %s %s\n",name,json.constData());std::fflush(stdout);
}
QString hex(QChar c){return QString(64,c);}
QJsonObject consent(bool refresh=false,int posts=8){
    return {{"version",1},{"mode","all_imported"},{"remoteVisual",true},{"localSpeech",true},{"refresh",refresh},
        {"samplingPolicyFingerprint",hex('a')},{"configurationFingerprint",hex('b')},{"chunkMs",2000},
        {"budget",QJsonObject{{"assets",8},{"chunks",16},{"frames",32},{"remotePosts",posts},
            {"sourceMs",60000},{"sourceBytes",1048576}}}};
}
QJsonObject profile(bool audio=true){
    auto p=QJsonObject{{"version",1},{"decoderFingerprint",hex('c')},{"samplingFingerprint",hex('a')},
        {"visualFingerprint",hex('d')},{"asrFingerprint",hex('e')},{"asrParamsFingerprint",hex('e')},
        {"diarizerFingerprint",hex('e')},{"resampleFingerprint",hex('e')},{"streamDescriptorFingerprint",hex('f')},
        {"videoStream",0},{"videoTimebaseNumerator",1},{"videoTimebaseDenominator",1000},{"videoStartOffsetMs",0},
        {"audioStream",1},{"audioTimebaseNumerator",1},{"audioTimebaseDenominator",48000},{"audioStartOffsetMs",0}};
    if(!audio)for(auto k:{"audioStream","audioTimebaseNumerator","audioTimebaseDenominator","audioStartOffsetMs"})p[k]=QJsonValue::Null;
    return p;
}
QJsonObject asset(const QString&id,const QString&kind,int duration,bool imported=true){
    return {{"id",id},{"kind",kind},{"durationMs",duration},{"imported",imported},
        {"path","/private/PRIVATE_PATH_"+id+".mov"},{"name","PRIVATE_NAME_"+id}};
}
QJsonObject document(QString project="P"){
    auto d=Edit::newDocument("PRIVATE_PROJECT");d["id"]=project;d["revision"]=7;
    d["assets"]=QJsonArray{asset("A","video",4000),asset("B","video",2000),asset("I","image",0),asset("G","audio",2000,false)};
    return d;
}
void owner(Store&db,const QJsonObject&d,QString who,const QJsonObject&permit,QJsonObject resume={}){
    QJsonObject row{{"id",who},{"role","user"},{"analysisOnly",true},
        {"sourceUnderstandingConsent",permit},{"sourceUnderstandingBasis",C::ownerBasisFor(d)}};
    if(!resume.isEmpty())row["sourceUnderstandingResume"]=resume;
    db.put("chat/"+d["id"].toString(),who,row);
}
void queryOwner(Store&db,QString project,QString message){
    db.put("chat/"+project,message,{{"id",message},{"role","user"},{"text","素材什么内容"}});
}
QJsonObject plan(int a,int b,bool audio=true){
    const auto mid=a+(b-a)/2;
    const QJsonArray samples{QJsonObject{{"startMs",a},{"endMs",mid},{"sampleMs",a+100}},
        QJsonObject{{"startMs",mid},{"endMs",b},{"sampleMs",mid+100}}};
    return {{"startMs",a},{"endMs",b},{"audioRequested",audio},
        {"sampling",QJsonObject{{"samples",samples},{"maxEdge",448},{"quality",66},{"workers",1},{"decoderThreads",1}}}};
}
QJsonObject raw(const QJsonObject&p,QString text,bool partial=false){
    const auto a=p["startMs"].toInteger(),b=p["endMs"].toInteger();
    const auto windows=p["sampling"].toObject()["samples"].toArray();QJsonArray frames;
    for(qsizetype i=0;i<windows.size();++i){
        if(partial&&i>0)break;
        const auto w=windows[i].toObject();const auto at=w["sampleMs"];
        const QJsonObject observation{{"frameId",QString("f%1").arg(i)},{"scene",text},
            {"events",QJsonArray{}},{"visibleText",QJsonArray{}}};
        auto f=w;
        f["description"]=text;f["visualProvider"]="fixture-vision";f["visualObservation"]=observation;
        f["visualSampleIdentity"]=QJsonObject{{"jpegSha256",hex(i==0?'1':'2')},
            {"timestamp",QJsonObject{{"status","exact"},{"pts",at},{"timeBaseNumerator",1},{"timeBaseDenominator",1000}}}};
        frames.append(f);
    }
    QJsonObject audio;
    if(!p["audioRequested"].toBool())audio={{"status","no_audio_track"},{"speech",QJsonArray{}}};
    else{
        QJsonArray levels{QJsonObject{{"startMs",a},{"endMs",partial?a+500:b},{"rmsDbfs",-18},{"peakDbfs",-5}}};
        QJsonArray speech;
        if(!partial)speech.append(QJsonObject{{"startMs",a},{"endMs",b},{"text","PRIVATE_TRANSCRIPT"},
            {"origin","local_asr"},{"uncertain",true}});
        audio={{"status",partial?"unavailable":"transcribed"},{"speech",speech},{"levels",levels}};
    }
    return {{"visualEvidenceVersion",1},{"path","/private/PRIVATE_RAW_PATH.mov"},{"segments",frames},{"audio",audio}};
}
qint64 gen(Store&db,const QString&q){return C::state(db,q)["generation"].toInteger(-1);}
QJsonObject chunk(Store&db,const QString&q,const QString&a,int i){
    return C::item(C::state(db,q),a)["chunks"].toArray()[i].toObject();
}
QString key(Store&db,const QString&q,const QString&a){return C::item(C::state(db,q),a)["catalogKey"].toString();}
C::ProducerProof produced(Store&db,const C::Lease&lease,const C::OwnerPermit&owner,const C::SourcePermit&source,
    const QJsonObject&p,QString text,bool partial=false){
    const auto observation=raw(p,text,partial);
    const QJsonArray ranges{C::span({p["startMs"].toInteger(),p["endMs"].toInteger()})};
    // Genuine SQLite writes, synthetic producer data; the host in A2 must
    // replace the fixture proof with actual byte/helper/ASR qualification.
    const auto ref=SourceAnalysis::save(db,source.digest,ranges,observation,"private-fixture/"+lease.token,"fixture",false,false);
    U::Grant grant{owner.project,owner.owner,source.asset,source.digest,source.profile,ranges,{ref},[]{return true;}};
    const auto cid=U::publish(db,grant,ref,ranges.first().toObject());
    check(!cid.isEmpty(),"fixture derived chunk published");
    return {ref,cid,C::hash(p),hex('9'),p["audioRequested"].toBool()?hex('8'):QString{},
        lease.token,source.digest,C::hash(source.profile),source.configurationFingerprint,[]{return true;}};
}
void phases(Store&db,const C::Lease&lease,const C::OwnerPermit&o,const C::SourcePermit&s,bool audio){
    check(C::beginPhase(db,lease,o,gen(db,lease.queue),s,"visual"),"visual phase");
    check(!C::beginPhase(db,lease,o,gen(db,lease.queue),s,"visual"),"no second visual phase");
    if(audio)check(C::beginPhase(db,lease,o,gen(db,lease.queue),s,"speech"),"speech phase");
    else check(!C::beginPhase(db,lease,o,gen(db,lease.queue),s,"speech"),"no invented audio phase");
    check(C::beginPhase(db,lease,o,gen(db,lease.queue),s,"fusion"),"fusion phase");
}
}
namespace L=LongSourceRecognition;
namespace {
QJsonObject policy(int chunk=30000,int maxAsset=1200000){
    return {{"version",1},{"kind","long_exact_partition_midpoint"},{"chunkMs",chunk},{"sampleWindowMs",5000},
        {"maxAssetMs",maxAsset},{"maxTotalSourceBytes",1000000},{"maxEdge",448},{"quality",66},{"workers",1},{"decoderThreads",1}};
}
QJsonObject budget(int posts=14,int chunks=64,int frames=256,qint64 ms=1200000){
    return {{"assets",8},{"chunks",chunks},{"frames",frames},{"remotePosts",posts},{"sourceMs",ms},{"sourceBytes",500000}};
}
QJsonObject pins(){
    return {{"version",1},{"helper",hex('a')},{"probe",hex('b')},{"visualDecoder","native_AVFoundation"},
        {"platform","darwin"},{"os","fixture"},{"architecture","arm64"}};
}
QJsonObject speechRuntime(){
    return {{"pipeline","local-16k-mono-window60s-threads4-v1"},{"factVersion",1},{"platform","darwin"},{"os","fixture"},
        {"architecture","arm64"},{"environment",hex('e')},{"diarizerAvailable",false},
        {"files",QJsonObject{{"decoder",hex('c')},{"asr",hex('d')},{"primary",hex('e')},{"comparison",hex('f')},
            {"speaker","missing"},{"segmentation","missing"},{"embedding","missing"}}}};
}
QJsonObject stableProfile(const QJsonObject&cons){
    auto p=profile();
    const auto f=L::expectedFingerprints(cons,pins(),speechRuntime(),true);
    check(f.size()==7,"expected runtime profile");
    for(auto it=f.begin();it!=f.end();++it)p[it.key()]=it.value();
    return p;
}
QJsonObject doc(QString id,int length){
    auto d=document(id);auto a=asset("A","video",length);a["contentId"]=hex('3');
    d["assets"]=QJsonArray{a};return d;
}
L::Owner longOwner(Store&db,const QJsonObject&d,const QString&id,const QJsonObject&con,
                   const std::function<bool()>&current,const QJsonObject&resume={},int bytes=123){
    const auto cat=con["catalogConsent"].toObject();const auto pid=d["id"].toString();
    owner(db,d,id,cat,resume);
    const QJsonObject sizes{{"A",bytes}};
    auto row=db.get("chat/"+pid,id);row[L::consentField]=con;row[L::bytesField]=sizes;db.put("chat/"+pid,id,row);
    return {{pid,id,d["revision"].toInteger(),cat,current},con,sizes};
}
C::ProducerProof proof(Store&db,const C::Lease&lease,const C::OwnerPermit&owner,const C::SourcePermit&source,
                      const QJsonObject&p,const QString&text,bool unavailable){
    auto data=raw(p,text,false);
    if(unavailable)data["audio"]=QJsonObject{{"status","unavailable"},{"speech",QJsonArray{}}};
    const QJsonArray ranges{C::span({p["startMs"].toInteger(),p["endMs"].toInteger()})};
    const auto ref=SourceAnalysis::save(db,source.digest,ranges,data,"private-fixture/"+lease.token,"fixture",false,false);
    U::Grant g{owner.project,owner.owner,source.asset,source.digest,source.profile,ranges,{ref},[]{return true;}};
    const auto cid=U::publish(db,g,ref,ranges.first().toObject());check(!cid.isEmpty(),"synthetic Store raw/derived receipt");
    return {ref,cid,C::hash(p),hex('9'),unavailable?QString{}:hex('8'),lease.token,source.digest,C::hash(source.profile),
        source.configurationFingerprint,[]{return true;}};
}
void commitChunk(Store&db,L::Session&run,const C::Lease&lease,const L::Owner&owner,const C::SourcePermit&source,
                 bool unavailable,bool*ownerLate=nullptr,bool*sourceLate=nullptr){
    const auto p=run.activePlan();check(!p.isEmpty(),"exact local active plan");
    check(run.phase(lease,"visual")&&!run.phase(lease,"visual"),"one visual phase");
    check(run.phase(lease,unavailable?"speech_unavailable":"speech"),"speech disposition");
    check(run.phase(lease,"fusion"),"fusion");
    auto result=proof(db,lease,owner.permit,source,p,QString("scene %1").arg(lease.chunk),unavailable);
    auto wrong=result;wrong.planFingerprint=hex('4');
    check(!run.commit(lease,wrong),"foreign interval result denied");
    for(auto* stale:{ownerLate,sourceLate}){
        if(!stale)continue;
        const auto before=C::state(db,lease.queue);const auto catKey=key(db,lease.queue,lease.asset);
        const auto beforeCat=db.get(C::catalogSpace,catKey);const auto receiptCount=db.count(C::receiptSpace);
        auto late=result;int calls=0;
        late.current=[&]{if(++calls==2)*stale=false;return true;};
        bool rolled=false;
        try{run.commit(lease,late);}catch(const StoreError&){rolled=true;}
        *stale=true;
        trace("atomic-late-publication-rollback",{{"rolled",rolled},{"calls",calls},{"beforeQueue",before},
            {"afterQueue",C::state(db,lease.queue)},{"beforeCatalog",beforeCat},{"afterCatalog",db.get(C::catalogSpace,catKey)},
            {"beforeReceiptCount",receiptCount},{"afterReceiptCount",db.count(C::receiptSpace)}});
        check(rolled&&calls==2&&C::state(db,lease.queue)==before&&db.get(C::catalogSpace,catKey)==beforeCat&&
            db.count(C::receiptSpace)==receiptCount,"late owner/source stale atomic receipt/pointer rollback");
    }
    check(run.commit(lease,result),"actual Store pointer commit");
    check(!run.commit(lease,result),"retired lease cannot replay");
}
}
int main(int argc,char**argv){
    QCoreApplication app(argc,argv);QTemporaryDir dir;check(dir.isValid(),"private fixture");
    try{
        check(!L::enabled(),"long producer default OFF at test entry");
        const auto con=L::consent(policy(),hex('b'),budget());
        check(L::consentValid(con),"long owner policy valid");
        auto profileA=stableProfile(con);
        check(U::profileValid(profileA),"stable 17-key profile");
        const auto p=L::plans(con,profileA,61000);
        check(p.size()==3&&p[0].toObject()["startMs"]==0&&p[0].toObject()["endMs"]==30000&&
            p[1].toObject()["startMs"]==30000&&p[2].toObject()["startMs"]==60000&&p[2].toObject()["endMs"]==61000,
            "exact 30s partitions including short final");
        check(p[2].toObject()["sampling"].toObject()["samples"].toArray().first().toObject()["sampleMs"]==60500,
            "last window midpoint within exact short partition");
        const auto longCon=L::consent(policy(120000),hex('b'),budget(256,64,512));
        check(L::plans(longCon,stableProfile(longCon),610001).size()==6,"explicit >600s deterministic partition");
        auto runtime=speechRuntime();runtime["status"]="speech_unavailable";
        check(L::expectedFingerprints(con,pins(),runtime,true).isEmpty(),"coverage outcome cannot enter runtime identity");
        runtime=speechRuntime();auto files=runtime["files"].toObject();files["asr"]="missing";runtime["files"]=files;
        check(L::expectedFingerprints(con,pins(),runtime,true)!=L::expectedFingerprints(con,pins(),speechRuntime(),true),
            "actual configured runtime change invalidates profile");
        auto legacy=consent();check(!L::consentValid(legacy),"legacy consent not opt-in");
        auto invalid=policy();invalid["chunkMs"]=600000;check(L::consent(invalid,hex('b'),budget()).isEmpty(),"blind legacy cap increase denied");
        const auto d=doc("P",61000);bool current=true,sourceLive=true;
        auto cfg=con["catalogConsent"].toObject();
        const C::SourcePermit source{"A",hex('3'),hex('b'),profileA,123,[&]{return sourceLive;}};
        QString queue,firstReceipt;C::Lease interrupted;
        {
            Store db(dir.path());db.saveDocument(d);
            auto o=longOwner(db,d,"O1",con,[&]{return current;});
            qputenv("ANTCUT_LONG_SOURCE_RECOGNITION_ENABLE","0");
            check(L::create(db,o).isEmpty(),"default OFF");
            qputenv("ANTCUT_LONG_SOURCE_RECOGNITION_ENABLE","1");
            auto bad=o;bad.byteManifest["A"]=124;check(L::create(db,bad).isEmpty(),"unbound byte manifest");
            auto tiny=L::consent(policy(),hex('b'),budget(8));
            auto noBudget=longOwner(db,d,"OB",tiny,[]{return true;});check(L::create(db,noBudget).isEmpty(),"initial aggregate post budget before queue creation");
            queue=L::create(db,o);check(!queue.isEmpty(),"explicit owner queue");
            const auto originalSeal=db.get(L::originalEnvelopeSpace,queue),ownerSeal=db.get(L::ownerGrantSpace,L::ownerKey(o));
            const auto queueBefore=C::state(db,queue),ownerBefore=db.get("chat/P","O1");
            check(L::sealedBody(originalSeal)&&L::sealedBody(ownerSeal)&&L::grantCurrent(db,queue,o),"queue and owner atomically sealed");
            {
                Store concurrent(dir.path()); // independent actual SQLite connection
                auto edited=ownerBefore;edited[L::bytesField]=QJsonObject{{"A",124}};concurrent.put("chat/P","O1",edited);
                auto refreshed=o;refreshed.byteManifest={{"A",124}};
                check(L::outerCurrent(db,refreshed),"mutated owner matches mutable row; seal is independent");
                const auto rejectedQueue=L::create(db,refreshed);
                trace("same-id-mutated-byte-owner",{{"attemptedBytes",refreshed.byteManifest},{"returnedQueue",rejectedQueue},
                    {"beforeSeal",originalSeal},{"afterSeal",db.get(L::originalEnvelopeSpace,queue)},
                    {"beforeOwnerGrant",ownerSeal},{"afterOwnerGrant",db.get(L::ownerGrantSpace,L::ownerKey(o))},
                    {"beforeQueue",queueBefore},{"afterQueue",C::state(db,queue)}});
                check(rejectedQueue.isEmpty()&&!L::originalCurrent(db,queue,refreshed)&&!L::grantCurrent(db,queue,refreshed),
                    "same-ID fresh Owner cannot adopt changed byte authority");
                L::Session rejected;auto larger=source;larger.bytes=124;
                check(!rejected.admit(db,queue,refreshed,larger,profileA,gen(db,queue)),"changed size cannot bind old queue");
                auto changedCon=L::consent(policy(),hex('b'),budget(15));
                edited[L::consentField]=changedCon;edited["sourceUnderstandingConsent"]=changedCon["catalogConsent"];
                concurrent.put("chat/P","O1",edited);refreshed.longConsent=changedCon;refreshed.permit.consent=changedCon["catalogConsent"].toObject();
                check(L::outerCurrent(db,refreshed)&&L::create(db,refreshed).isEmpty(),"same ID cannot mint new queue with changed consent");
                concurrent.put("chat/P","O1",ownerBefore);
            }
            check(L::create(db,o)==queue&&C::state(db,queue)==queueBefore&&db.get(L::originalEnvelopeSpace,queue)==originalSeal&&
                db.get(L::ownerGrantSpace,L::ownerKey(o))==ownerSeal&&db.count(C::queueSpace)==1,"exact initial owner idempotency, immutable seal");
            L::Session run;
            auto staleGeneration=gen(db,queue)-1;
            check(!run.admit(db,queue,o,source,profileA,staleGeneration),"stale generation denied");
            auto badSource=source;badSource.bytes=124;
            check(!run.admit(db,queue,o,badSource,profileA,gen(db,queue)),"actual byte qualification mismatch");
            badSource=source;badSource.digest=hex('5');
            check(!run.admit(db,queue,o,badSource,profileA,gen(db,queue)),"actual digest differs from imported source row");
            {
                L::Session prepared;
                check(prepared.admit(db,queue,o,source,profileA,gen(db,queue)),"initial durable plan binding");
            }
            const auto boundState=C::state(db,queue);
            int calls=0;auto lateSource=source;lateSource.current=[&]{return ++calls==1;};
            check(!run.admit(db,queue,o,lateSource,profileA,gen(db,queue))&&run.generation()==-1&&
                run.nextOrdinal()==-1&&C::state(db,queue)==boundState,
                "failed final live resets local grant and preserves durable bind");
            check(run.admit(db,queue,o,source,profileA,gen(db,queue))&&run.nextOrdinal()==0,"all three plans bound before lease");
            int foreign=-2;std::thread offThread([&]{foreign=run.nextOrdinal();});offThread.join();
            check(foreign==-1&&run.nextOrdinal()==0,"Store session cannot move to another thread");
            check(!run.reserve(1)&&!run.reserve(2),"cannot skip first ordinal");
            const auto first=run.reserve(0);check(bool(first)&&C::state(db,queue)["usedRemotePosts"]==4,"debit before first visual");
            check(!run.reserve(1),"one active lease");
            auto peerOwner=longOwner(db,d,"OPEER",con,[]{return true;});
            const auto peerQueue=L::create(db,peerOwner);check(!peerQueue.isEmpty()&&peerQueue!=queue,"independent concurrent owner queue");
            L::Session peer;check(!peer.admit(db,peerQueue,peerOwner,source,profileA,gen(db,peerQueue))&&
                C::state(db,peerQueue)["usedRemotePosts"]==0,"other owner cannot use active same-source catalogue");
            check(!peer.admit(db,queue,peerOwner,source,profileA,gen(db,queue)),"other owner seal cannot adopt original queue");
            commitChunk(db,run,first,o,source,true);
            firstReceipt=chunk(db,queue,"A",0)["receiptId"].toString();
            check(chunk(db,queue,"A",0)["state"]=="partial"&&!firstReceipt.isEmpty()&&
                C::item(C::state(db,queue),"A")["profile"]==profileA,"speech unavailable partial keeps stable profile");
            check(run.nextOrdinal()==1&&!run.reserve(0),"partial committed not replayed");
            interrupted=run.reserve(1);check(bool(interrupted)&&run.phase(interrupted,"visual"),"second actual attempt staged");
            check(C::state(db,queue)["usedRemotePosts"]==8,"second debit");
            // Abrupt process-local session loss; no destructor retry.
        }
        {
            Store db(dir.path());
            check(C::recoverCold(db,queue,gen(db,queue)),"cold recovery");
            check(C::state(db,queue)["usedRemotePosts"]==8&&chunk(db,queue,"A",0)["receiptId"]==firstReceipt,"no budget refund or receipt loss");
            auto o1=longOwner(db,d,"O1",con,[&]{return current;});
            L::Session old;check(!old.admit(db,queue,o1,source,profileA,gen(db,queue)),"no cold auto replay");
            const auto resumeGeneration=gen(db,queue);
            auto o2=longOwner(db,d,"O2",con,[&]{return current;},{{"queueId",queue},{"generation",resumeGeneration}});
            const auto durableOriginal=db.get(L::originalEnvelopeSpace,queue),beforeResume=C::state(db,queue);
            check(L::sealedBody(durableOriginal)&&durableOriginal["byteManifest"]==o2.byteManifest,"cold immutable original exact bytes");
            check(!L::resume(db,queue,o2,resumeGeneration-1)&&db.get(L::ownerGrantSpace,L::ownerKey(o2)).isEmpty(),"stale resume generation");
            // Simulate source authority revoked after atomic resume grant
            // insert but before catalogue COMMIT; old queue stays paused.
            auto late=o2;late.permit.current=[&]{return db.get(L::ownerGrantSpace,L::ownerKey(o2)).isEmpty();};
            bool resumeRolled=false;
            try{L::resume(db,queue,late,resumeGeneration);}catch(const StoreError&){resumeRolled=true;}
            trace("atomic-late-resume-rollback",{{"rolled",resumeRolled},{"beforeQueue",beforeResume},{"afterQueue",C::state(db,queue)},
                {"beforeOriginal",durableOriginal},{"afterOriginal",db.get(L::originalEnvelopeSpace,queue)},
                {"newOwnerGrant",db.get(L::ownerGrantSpace,L::ownerKey(o2))}});
            check(resumeRolled&&C::state(db,queue)==beforeResume&&db.get(L::ownerGrantSpace,L::ownerKey(o2)).isEmpty()&&
                db.get(L::originalEnvelopeSpace,queue)==durableOriginal,"late resume rollback includes new grant");
            auto wrongBytes=o2;wrongBytes.byteManifest={{"A",124}};
            auto row2=db.get("chat/P","O2"),changed2=row2;changed2[L::bytesField]=wrongBytes.byteManifest;db.put("chat/P","O2",changed2);
            check(L::outerCurrent(db,wrongBytes)&&!L::resume(db,queue,wrongBytes,resumeGeneration),"new resume owner cannot alter original bytes");
            db.put("chat/P","O2",row2);
            check(L::resume(db,queue,o2,resumeGeneration)&&L::grantCurrent(db,queue,o2),"explicit fresh owner resume, same original envelope");
            const auto durableResume=db.get(L::ownerGrantSpace,L::ownerKey(o2));
            check(durableResume["originFingerprint"]==durableOriginal["fingerprint"]&&durableResume["resumeGeneration"]==resumeGeneration&&
                db.get(L::originalEnvelopeSpace,queue)==durableOriginal,"resume immutable generation and original fingerprint");
            auto changedResume=row2;changedResume["sourceUnderstandingResume"]=QJsonObject{{"queueId",queue},{"generation",resumeGeneration+1}};
            db.put("chat/P","O2",changedResume);
            L::Session altered;check(!altered.admit(db,queue,o2,source,profileA,gen(db,queue)),"mutable resume generation cannot change sealed grant");
            db.put("chat/P","O2",row2);
            L::Session run;
            auto changed=source;changed.profile["asrFingerprint"]=hex('7');
            check(!run.admit(db,queue,o2,changed,changed.profile,gen(db,queue)),"changed runtime rejects old queue");
            check(run.admit(db,queue,o2,source,profileA,gen(db,queue))&&run.nextOrdinal()==1,"resume only uncommitted exact partition");
            check(!run.reserve(0),"preserve prior partial");
            const auto second=run.reserve(1);check(bool(second)&&second.token!=interrupted.token,"fresh lease after cold");
            check(!run.phase(interrupted,"visual")&&C::state(db,queue)["usedRemotePosts"]==12,"retired lease and no refund");
            current=false;check(!run.phase(second,"visual"),"owner stale");
            current=true;sourceLive=false;check(!run.phase(second,"visual"),"source stale");
            sourceLive=true;
            const auto oldOwner=db.get("chat/P","O1"),before=C::state(db,queue);
            auto modified=oldOwner;modified[L::bytesField]=QJsonObject{{"A",124}};db.put("chat/P","O1",modified);
            check(!run.phase(second,"visual")&&C::state(db,queue)==before,"old recognition manifest owner mutation denies resumed lease");
            db.put("chat/P","O1",oldOwner);
            commitChunk(db,run,second,o2,source,false,&current,&sourceLive);
            check(C::item(C::state(db,queue),"A")["profile"]==profileA&&run.nextOrdinal()==2,"successful speech same configured profile");
            const auto third=run.reserve(2);check(bool(third)&&C::state(db,queue)["usedRemotePosts"]==14,"last exact budget debit");
            commitChunk(db,run,third,o2,source,false);
            check(run.nextOrdinal()==-1&&!run.reserve(2)&&C::item(C::state(db,queue),"A")["state"]=="partial","partial honest after all attempts");
            const auto cat=db.get(C::catalogSpace,key(db,queue,"A"));
            check(cat["pointers"].toArray().size()==3&&C::pointersValid(cat["pointers"].toArray()),"three exact disjoint pointers");
            check(chunk(db,queue,"A",0)["receiptId"]==firstReceipt,"partial preserved");
            // Different project with identical fixture digest cannot discover
            // this private catalogue key.
            const auto other=doc("P2",61000);db.saveDocument(other);
            queryOwner(db,"P2","Q1");
            C::QueryPermit q{"P2","Q1",7,source,{C::span({0,61000})},[]{return true;}};
            check(C::currentReferences(db,q).isEmpty(),"same-byte foreign project no receipt");
            auto otherOwner=longOwner(db,other,"O2",con,[]{return true;},{{"queueId",queue},{"generation",gen(db,queue)}});
            L::Session foreign;check(!L::resume(db,queue,otherOwner,gen(db,queue))&&
                !foreign.admit(db,queue,otherOwner,source,profileA,gen(db,queue)),"foreign owner/project cannot acquire original envelope");
            // Explicit new owner may retry the old partial; verified later
            // complete pointers are reused without charging/replaying.
            const auto oldSecond=chunk(db,queue,"A",1)["receiptId"].toString(),oldThird=chunk(db,queue,"A",2)["receiptId"].toString();
            auto o3=longOwner(db,d,"O3",con,[]{return true;});
            const auto reuse=L::create(db,o3);check(!reuse.isEmpty()&&reuse!=queue,"new explicit reuse queue");
            L::Session reused;check(reused.admit(db,reuse,o3,source,profileA,gen(db,reuse))&&reused.nextOrdinal()==0,"old partial remains uncommitted in fresh queue");
            check(chunk(db,reuse,"A",1)["receiptId"]==oldSecond&&chunk(db,reuse,"A",2)["receiptId"]==oldThird&&
                C::state(db,reuse)["usedRemotePosts"]==0,"verified complete intervals reused no debit");
            const auto r=reused.reserve(0);commitChunk(db,reused,r,o3,source,false);
            check(reused.nextOrdinal()==-1&&C::state(db,reuse)["usedRemotePosts"]==4&&
                chunk(db,reuse,"A",0)["receiptId"]!=firstReceipt,"explicit partial retry refreshes exact pointer only");
            const auto currentCat=db.get(C::catalogSpace,key(db,reuse,"A"));
            check(currentCat["pointers"].toArray().size()==3&&chunk(db,reuse,"A",1)["receiptId"]==oldSecond&&
                chunk(db,reuse,"A",2)["receiptId"]==oldThird,"peer intervals not rewritten");
            L::Session stale;check(!stale.admit(db,queue,o2,source,profileA,gen(db,queue)),"old pointer cannot be reacquired after refresh");
            auto refreshCon=L::consent(policy(),hex('b'),budget(),true,true,true);
            auto o4=longOwner(db,d,"O4",refreshCon,[]{return true;});
            const auto refreshed=L::create(db,o4);check(!refreshed.isEmpty(),"explicit refresh owner");
            L::Session refresh;check(refresh.admit(db,refreshed,o4,source,profileA,gen(db,refreshed))&&refresh.nextOrdinal()==0,
                "refresh does not borrow cached receipts");
            check(chunk(db,refreshed,"A",0)["state"]=="queued"&&chunk(db,refreshed,"A",1)["state"]=="queued"&&
                chunk(db,refreshed,"A",2)["state"]=="queued","fresh long refresh plans all exact ordinals");
        }
        {
            // An explicitly bounded owner budget can cover the planned
            // first attempts, but not an uncertain retry; no refill.
            QTemporaryDir limited;check(limited.isValid(),"budget fixture");
            Store db(limited.path());db.saveDocument(d);
            const auto capped=L::consent(policy(),hex('b'),budget(10));
            const auto cappedProfile=stableProfile(capped);
            const C::SourcePermit src{"A",hex('3'),hex('b'),cappedProfile,123,[]{return true;}};
            auto o=longOwner(db,d,"O1",capped,[]{return true;});
            const auto q=L::create(db,o);check(!q.isEmpty(),"budgeted queue");
            {
                L::Session run;check(run.admit(db,q,o,src,cappedProfile,gen(db,q)),"bounded queue admission");
                const auto a=run.reserve(0);commitChunk(db,run,a,o,src,false);
                const auto lost=run.reserve(1);check(bool(lost)&&run.phase(lost,"visual"),"second budget attempt");
            }
            check(C::recoverCold(db,q,gen(db,q))&&C::state(db,q)["usedRemotePosts"]==8,"uncertain debit retained");
            const auto generation=gen(db,q);
            auto n=longOwner(db,d,"O2",capped,[]{return true;},{{"queueId",q},{"generation",generation}});
            check(L::resume(db,q,n,generation),"explicit owner resume accepted");
            L::Session run;check(run.admit(db,q,n,src,cappedProfile,gen(db,q))&&run.nextOrdinal()==1,"remaining ordinal");
            check(!run.reserve(1)&&!run.reserve(2)&&C::state(db,q)["usedRemotePosts"]==8,
                "retry exceeds remaining budget; no refund or later skip");
        }
        {
            QTemporaryDir two;check(two.isValid(),"two source byte aggregate fixture");
            Store db(two.path());auto d2=doc("P3",61000);auto aa=d2["assets"].toArray();
            auto b=asset("B","video",1000);b["contentId"]=hex('4');aa.append(b);d2["assets"]=aa;db.saveDocument(d2);
            auto o=longOwner(db,d2,"O3",con,[]{return true;});
            const auto update=[&](int bBytes){
                o.byteManifest={{"A",250000},{"B",bBytes}};
                auto row=db.get("chat/P3","O3");row[L::bytesField]=o.byteManifest;db.put("chat/P3","O3",row);
            };
            update(250001);
            check(!L::outerCurrent(db,o)&&L::create(db,o).isEmpty()&&db.count(C::queueSpace)==0,
                "aggregate native catalogue sourceBytes plus one denied before queue");
            update(250000);
            check(L::outerCurrent(db,o),"two exact-limit source bytes allowed");
            const auto q=L::create(db,o);check(!q.isEmpty()&&db.count(C::queueSpace)==1,"two-source exact byte budget accepted");
            const auto before=C::state(db,q);
            auto changed=db.get("chat/P3","O3");changed[L::bytesField]=QJsonObject{{"A",250000},{"B",250001}};db.put("chat/P3","O3",changed);
            auto a=source;a.bytes=250000;
            L::Session denied;check(!denied.admit(db,q,o,a,profileA,gen(db,q))&&C::state(db,q)==before,
                "late persisted byte manifest change denied, no plan mutation");
        }
        {
            // Existing legacy catalogue entry without an independently
            // atomically minted long seal must never become a long queue.
            QTemporaryDir isolated;check(isolated.isValid(),"unsealed fixture");
            Store db(isolated.path());db.saveDocument(d);
            auto unsealed=longOwner(db,d,"UNSEALED",con,[]{return true;});
            const auto q=C::createAllImported(db,unsealed.permit);
            check(!q.isEmpty()&&db.get(L::originalEnvelopeSpace,q).isEmpty(),"legacy catalogue has no long seal");
            L::Session refused;
            check(L::create(db,unsealed).isEmpty()&&!refused.admit(db,q,unsealed,source,profileA,gen(db,q))&&
                db.get(L::originalEnvelopeSpace,q).isEmpty(),"unsealed queue never adopted/resealed");
        }
        {
            QTemporaryDir isolated;check(isolated.isValid(),"atomic create rollback fixture");
            Store db(isolated.path());db.saveDocument(d);
            auto o=longOwner(db,d,"ROLLBACK",con,[]{return true;});
            o.permit.current=[&]{return db.count(L::originalEnvelopeSpace)==0;};
            bool rolled=false;
            try{L::create(db,o);}catch(const StoreError&){rolled=true;}
            trace("atomic-late-create-rollback",{{"rolled",rolled},{"manifestCount",db.count(C::manifestSpace)},
                {"queueCount",db.count(C::queueSpace)},{"originalEnvelopeCount",db.count(L::originalEnvelopeSpace)},
                {"ownerGrantCount",db.count(L::ownerGrantSpace)}});
            check(rolled&&db.count(C::manifestSpace)==0&&db.count(C::queueSpace)==0&&db.count(L::originalEnvelopeSpace)==0&&
                db.count(L::ownerGrantSpace)==0,"late create rollback includes durable seals and actual queue");
        }
        std::puts("long source Store fixture passed");return 0;
    }catch(const std::exception&e){std::fprintf(stderr,"%s\n",e.what());return 1;}
}
