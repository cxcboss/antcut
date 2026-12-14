// Isolated Store contract fixture only. It does NOT decode real media,
// invoke an online model, prove a producer receipt, or touch a timeline.
// The synthetic host callbacks model independent native qualification.
#include "../src/core/sourceunderstandingcatalog.h"
#include <QCoreApplication>
#include <QTemporaryDir>
#include <cstdio>
#include <stdexcept>

namespace C=SourceUnderstandingCatalog;
namespace U=SourceUnderstanding;
namespace {
void check(bool ok,const char*why){if(!ok)throw std::runtime_error(why);}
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
int main(int argc,char**argv){
    QCoreApplication app(argc,argv);QTemporaryDir dir;check(dir.isValid(),"private fixture db");
    try{
        const auto d=document(),cons=consent();
        auto unknown=raw(plan(0,2000,false),"");
        const auto unknownCoverage=C::coverage(unknown,plan(0,2000,false),profile(false),{});
        check(unknownCoverage["processingStatus"]=="complete"&&
              unknownCoverage["visual"].toObject()["semanticStatus"]=="unknown",
              "actual captured unknown samples do not invent contents");
        bool ownerLive=true,aLive=true,bLive=true;
        const C::OwnerPermit initial{"P","O1",7,cons,[&]{return ownerLive;}};
        C::SourcePermit a{"A",hex('3'),hex('b'),profile(),123,[&]{return aLive;}};
        C::SourcePermit b{"B",hex('4'),hex('b'),profile(false),124,[&]{return bLive;}};
        const auto pa0=plan(0,2000),pa1=plan(2000,4000),pb=plan(0,2000,false);
        QString q,oldReceipt,oldRaw,oldChunk,catA;C::Lease interrupted;
        {
            Store db(dir.path());db.saveDocument(d);db.put("projects","P",{{"id","P"}});
            check(db.count(C::manifestSpace)==0&&C::createAllImported(db,initial).isEmpty(),"import alone no queue");
            owner(db,d,"O1",cons);
            q=C::createAllImported(db,initial);check(!q.isEmpty(),"explicit owner queue");
            check(C::createAllImported(db,initial)==q&&db.count(C::queueSpace)==1,"same owner idempotent");
            const auto m=C::manifest(db,q);
            check(m["assets"].toObject().size()==3&&!m["assets"].toObject().contains("G"),"all imported immutable manifest");
            check(C::item(C::state(db,q),"I")["state"]=="unsupported_type","unsupported type honest");
            auto wrong=a;wrong.profile["samplingFingerprint"]=C::hash(pa0);
            check(!C::bindAsset(db,q,initial,gen(db,q),wrong,{pa0,pa1}),"concrete sampling is not stable policy");
            check(!C::bindAsset(db,q,initial,gen(db,q),a,{pa0,pa0}),"overlapping concrete plan refused");
            check(C::bindAsset(db,q,initial,gen(db,q),a,{pa0,pa1}),"bind multi-chunk source");
            check(C::bindAsset(db,q,initial,gen(db,q),b,{pb}),"bind independent second source");
            catA=key(db,q,"A");
            check(chunk(db,q,"A",0)["planFingerprint"]!=chunk(db,q,"A",1)["planFingerprint"],"concrete plan hashes separate");
            check(C::item(C::state(db,q),"A")["profile"]==a.profile,"stable profile across chunks");
            auto first=C::reserve(db,q,initial,gen(db,q),a,0);check(bool(first),"reserve interval");
            check(!C::reserve(db,q,initial,gen(db,q),a,1),"one active interval in catalogue");
            check(C::state(db,q)["usedRemotePosts"]==2,"worst case attempt budget reserved before network");
            owner(db,d,"O2",cons);
            const C::OwnerPermit parallel{"P","O2",7,cons,[]{return true;}};
            const auto other=C::createAllImported(db,parallel);
            check(!other.isEmpty()&&C::bindAsset(db,other,parallel,gen(db,other),a,{pa0,pa1}),"second owner concurrent catalogue");
            check(!C::reserve(db,other,parallel,gen(db,other),a,0),"cross queue active lock");
            const auto proof=produced(db,first,initial,a,pa0,"first scene");
            check(!C::commit(db,first,initial,gen(db,q),a,proof),"cannot commit before phases");
            phases(db,first,initial,a,true);
            auto forged=proof;forged.leaseToken="wrong";
            check(!C::commit(db,first,initial,gen(db,q),a,forged),"wrong lease rejected");
            auto late=proof;int checks=0;late.current=[&]{return ++checks<3;};
            const auto beforeCat=db.get(C::catalogSpace,catA),beforeState=C::state(db,q);
            bool rolled=false;try{C::commit(db,first,initial,gen(db,q),a,late);}catch(const StoreError&){rolled=true;}
            check(rolled&&db.get(C::catalogSpace,catA)==beforeCat&&C::state(db,q)==beforeState&&
                db.count(C::receiptSpace)==0,"late stale source atomic pointer rollback");
            check(C::commit(db,first,initial,gen(db,q),a,proof),"actual Store receipt and pointer");
            oldReceipt=chunk(db,q,"A",0)["receiptId"].toString();oldRaw=proof.rawRef;oldChunk=proof.chunkId;
            check(chunk(db,q,"A",0)["state"]=="complete","complete processing not continuous semantics");
            interrupted=C::reserve(db,q,initial,gen(db,q),a,1);check(bool(interrupted),"reserve second interval");
            check(C::beginPhase(db,interrupted,initial,gen(db,q),a,"visual"),"attempt began before simulated crash");
            check(C::state(db,q)["usedRemotePosts"]==4,"second reservation durable");
        }
        {
            Store db(dir.path());
            check(C::leaseCurrent(db,interrupted,initial,a),"interrupted state retained on cold open before recovery");
            check(C::recoverCold(db,q,gen(db,q)),"cold recovery pauses not requeues automatically");
            check(!C::recoverCold(db,q,gen(db,q)),"cold recovery idempotent");
            check(!C::leaseCurrent(db,interrupted,initial,a)&&!C::reserve(db,q,initial,gen(db,q),a,1),
                "old lease and automatic second POST rejected");
            check(C::state(db,q)["usedRemotePosts"]==4&&chunk(db,q,"A",0)["receiptId"]==oldReceipt,"budget and committed chunk retained");
            check(!C::resume(db,q,initial,gen(db,q)),"no old owner automatic resume");
            owner(db,d,"O3",cons,{{"queueId",q},{"generation",gen(db,q)}});
            const C::OwnerPermit resumed{"P","O3",7,cons,[]{return true;}};
            check(C::resume(db,q,resumed,gen(db,q)),"explicit new owner resume");
            check(!C::reserve(db,q,resumed,gen(db,q),a,0),"already committed chunk not posted again");
            auto second=C::reserve(db,q,resumed,gen(db,q),a,1);check(bool(second),"resume only missing chunk");
            phases(db,second,resumed,a,true);
            auto partial=produced(db,second,resumed,a,pa1,"second partial scene",true);
            check(C::commit(db,second,resumed,gen(db,q),a,partial),"visual and audio partial receipt committed");
            check(chunk(db,q,"A",1)["state"]=="partial"&&C::item(C::state(db,q),"A")["state"]=="partial","partial not all-source complete");
            auto secondAsset=C::reserve(db,q,resumed,gen(db,q),b,0);check(bool(secondAsset),"peer independently progresses");
            phases(db,secondAsset,resumed,b,false);
            const auto peer=produced(db,secondAsset,resumed,b,pb,"silent video");
            check(C::commit(db,secondAsset,resumed,gen(db,q),b,peer),"no audio track valid independently");
            check(C::item(C::state(db,q),"B")["state"]=="complete"&&C::state(db,q)["usedRemotePosts"]==8,"bounded resume budget");
            check(!C::reserve(db,q,resumed,gen(db,q),a,1),"terminal partial no automatic retry");
            queryOwner(db,"P","Q1");
            C::QueryPermit query{"P","Q1",7,a,{C::span({1000,1500})},[]{return true;}};
            auto refs=C::currentReferences(db,query);
            check(refs.size()==1&&refs[0].receiptId==oldReceipt,"narrow intersection yields private receipt candidate only");
            query.allowedRanges={C::span({0,4000})};refs=C::currentReferences(db,query);
            check(refs.size()==2&&refs[0].observedRange.b==2000&&refs[1].observedRange.a==2000,"nonoverlap current interval pointers");
            check(refs[1].coverage["visual"].toObject()["status"]=="partial_sampled_points"&&
                  refs[1].coverage["audio"].toObject()["decodeStatus"]=="partial_decoded_intervals","separate modality coverage");
            auto other= document("P2");db.saveDocument(other);db.put("projects","P2",{{"id","P2"}});queryOwner(db,"P2","Q2");
            auto cross=query;cross.project="P2";cross.owner="Q2";
            check(C::currentReferences(db,cross).isEmpty(),"same digest/profile other project cannot discover private catalogue");
            auto stale=query;stale.source.digest=hex('5');check(C::currentReferences(db,stale).isEmpty(),"replacement bytes invalidates current refs");
            stale=query;stale.source.configurationFingerprint=hex('6');check(C::currentReferences(db,stale).isEmpty(),"config invalidates current refs");
            stale=query;stale.currentScope=[]{return false;};check(C::currentReferences(db,stale).isEmpty(),"fresh scope required");
            aLive=false;check(C::currentReferences(db,query).isEmpty(),"independent current byte proof required");aLive=true;

            const auto refresh=consent(true);
            owner(db,d,"O4",refresh);
            const C::OwnerPermit re{"P","O4",7,refresh,[]{return true;}};
            const auto rq=C::createAllImported(db,re);
            check(C::bindAsset(db,rq,re,gen(db,rq),a,{pa0,pa1}),"explicit refresh new owner");
            auto rlease=C::reserve(db,rq,re,gen(db,rq),a,0);check(bool(rlease),"refresh exact first interval");
            phases(db,rlease,re,a,true);
            auto changed=produced(db,rlease,re,a,pa0,"updated scene");
            check(C::commit(db,rlease,re,gen(db,rq),a,changed),"atomic exact interval pointer replacement");
            refs=C::currentReferences(db,query);
            check(refs.size()==2&&refs[0].rawRef==changed.rawRef&&refs[0].receiptId!=oldReceipt&&
                db.get(C::receiptSpace,oldReceipt)["rawRef"]==oldRaw&&db.get(U::chunkSpace,oldChunk)["rawRef"]==oldRaw,
                "refresh preserves immutable old raw/receipt and no overlapping current");
            const auto wire=QJsonDocument(db.get(C::catalogSpace,catA)).toJson()+QJsonDocument(db.get(C::receiptSpace,refs[0].receiptId)).toJson()+QJsonDocument(C::manifest(db,q)).toJson();
            check(!wire.contains("PRIVATE_PATH")&&!wire.contains("PRIVATE_RAW_PATH")&&!wire.contains("PRIVATE_TRANSCRIPT")&&!wire.contains("PRIVATE_NAME"),
                "private durable pointer contains no raw paths/transcript");
            auto next=C::reserve(db,rq,re,gen(db,rq),a,1);check(bool(next),"reserve refresh next chunk");
            aLive=false;check(!C::leaseCurrent(db,next,re,a),"source changed revokes active lease");
            check(C::interruptLease(db,next,gen(db,rq),"source_changed"),"local stale release without egress");aLive=true;
            check(!C::reserve(db,rq,re,gen(db,rq),a,1),"interrupted no automatic retry");
            check(C::bindAsset(db,rq,re,gen(db,rq),b,{pb}),"failed source does not block unrelated queued asset");
            auto unrelated=C::reserve(db,rq,re,gen(db,rq),b,0);check(bool(unrelated),"independent asset can run after interrupted source");
            phases(db,unrelated,re,b,false);
            auto unrelatedProof=produced(db,unrelated,re,b,pb,"peer fresh scene");
            check(C::commit(db,unrelated,re,gen(db,rq),b,unrelatedProof),"peer commits despite failed A");
            const auto tiny=consent(false,0);
            owner(db,d,"O5",tiny);const C::OwnerPermit small{"P","O5",7,tiny,[]{return true;}};
            auto sq=C::createAllImported(db,small);check(C::bindAsset(db,sq,small,gen(db,sq),a,{pa0,pa1}),"budget fixture");
            check(!C::reserve(db,sq,small,gen(db,sq),a,1),"budget cannot trigger second POST");
            // Explicit negative audio disposition: an unavailable
            // modality never masquerades as a running/qualified producer.
            auto unavailable=a;unavailable.profile["asrFingerprint"]=hex('f');
            owner(db,d,"O6",refresh);const C::OwnerPermit negative{"P","O6",7,refresh,[]{return true;}};
            const auto nq=C::createAllImported(db,negative);
            check(C::bindAsset(db,nq,negative,gen(db,nq),unavailable,{pa0,pa1}),"negative audio qualified video plans");
            for(int ordinal=0;ordinal<2;++ordinal){
                const auto plan=ordinal==0?pa0:pa1;
                const auto phase=ordinal==0?QString("speech_not_run"):QString("speech_unavailable");
                const auto lease=C::reserve(db,nq,negative,gen(db,nq),unavailable,ordinal);
                check(bool(lease)&&C::beginPhase(db,lease,negative,gen(db,nq),unavailable,phase),"explicit unavailable audio disposition");
                const auto processing=chunk(db,nq,"A",ordinal);
                check(processing["audioDisposition"]==phase&&processing["audioAttempted"].toBool()==(ordinal==1),
                    "disabled ASR is not an actual attempt");
                check(!C::beginPhase(db,lease,negative,gen(db,nq),unavailable,"speech")&&
                    !C::beginPhase(db,lease,negative,gen(db,nq),unavailable,phase),"audio disposition immutable");
                check(C::beginPhase(db,lease,negative,gen(db,nq),unavailable,"visual")&&
                    C::beginPhase(db,lease,negative,gen(db,nq),unavailable,"fusion"),"unavailable speech does not gate visual fusion");
                auto forged=produced(db,lease,negative,unavailable,plan,"cannot certify forged audio");
                check(!C::commit(db,lease,negative,gen(db,nq),unavailable,forged),"negative disposition refuses speech and proof");
                auto visualOnly=raw(plan,"observed independently");
                visualOnly["audio"]=QJsonObject{{"status","unavailable"},{"speech",QJsonArray{}}};
                const QJsonArray ranges{C::span({plan["startMs"].toInteger(),plan["endMs"].toInteger()})};
                const auto ref=SourceAnalysis::save(db,unavailable.digest,ranges,visualOnly,"private-negative/"+lease.token,"fixture",false,false);
                U::Grant grant{negative.project,negative.owner,unavailable.asset,unavailable.digest,unavailable.profile,ranges,{ref},[]{return true;}};
                const auto derived=U::publish(db,grant,ref,ranges.first().toObject());
                C::ProducerProof proof{ref,derived,C::hash(plan),hex('9'),{},lease.token,unavailable.digest,
                    C::hash(unavailable.profile),unavailable.configurationFingerprint,[]{return true;}};
                check(C::commit(db,lease,negative,gen(db,nq),unavailable,proof),"canonical absent speech preserves independently observed vision");
                const auto result=chunk(db,nq,"A",ordinal);
                const auto receipt=db.get(C::receiptSpace,result["receiptId"].toString());
                check(result["state"]=="partial"&&receipt["audioReceiptFingerprint"].toString().isEmpty()&&
                    receipt["coverage"].toObject()["audio"].toObject()["asrStatus"]=="unknown","missing speech is partial/unknown not silence");
            }
            auto mutated=d;mutated["revision"]=8;auto assets=mutated["assets"].toArray();assets.append(asset("NEW","video",1000));mutated["assets"]=assets;
            db.saveDocument(mutated);auto staleOwner=initial;staleOwner.revision=8;
            check(C::createAllImported(db,staleOwner).isEmpty(),"old owner consent cannot cover newly imported source");
            check(C::currentReferences(db,query).isEmpty(),"document revision stale");
            db.saveDocument(d);
            check(db.get("documents","P")==d&&db.history("P").isEmpty(),"recognition queue never mutates timeline or creates edit receipt");
        }
        std::puts("SOURCE_UNDERSTANDING_CATALOG_STORE fixture=1 current_pointer=1 cold_resume=1 budget=1 no_timeline_write=1");
        return 0;
    }catch(const std::exception&e){std::fprintf(stderr,"%s\n",e.what());return 1;}
}
