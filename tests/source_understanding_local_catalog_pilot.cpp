// Real Store ledger transactions with synthetic native verifier fixtures.
// Does not claim audio/SRT producer validation or media runtime coverage.
#include "../src/core/sourceunderstandingcatalog.h"
#include <QCoreApplication>
#include <QTemporaryDir>
#include <cstdio>

namespace C=SourceUnderstandingCatalog;
namespace {
void check(bool ok,const char*why){if(!ok)throw StoreError(why);}
QString hex(QChar ch){return QString(64,ch);}
QJsonObject consent(int version){
    QJsonObject c{{"version",version},{"mode","all_imported"},{"remoteVisual",true},{"localSpeech",false},{"refresh",false},
        {"samplingPolicyFingerprint",hex('a')},{"configurationFingerprint",hex('b')},{"chunkMs",2000},
        {"budget",QJsonObject{{"assets",8},{"chunks",3},{"frames",3},{"remotePosts",2},
            {"sourceMs",20000},{"sourceBytes",1048576}}}};
    if(version==2)c["localKinds"]=QJsonArray{"audio_wav","subtitle_srt"};
    return c;
}
QJsonObject asset(QString aid,QString kind,int duration){
    return {{"id",aid},{"kind",kind},{"durationMs",duration},{"imported",true},{"path","/fixture/synthetic"},{"name",aid}};
}
void owner(Store&db,const QJsonObject&doc,QString who,const QJsonObject&c,QJsonObject resume={}){
    QJsonObject row{{"id",who},{"role","user"},{"analysisOnly",true},{"sourceUnderstandingConsent",c},
        {"sourceUnderstandingBasis",C::ownerBasisFor(doc)}};
    if(!resume.isEmpty())row["sourceUnderstandingResume"]=resume;
    db.put("chat/P",who,row);
}
qint64 gen(Store&db,const QString&q){return C::state(db,q)["generation"].toInteger(-1);}
QJsonObject item(Store&db,const QString&q,const QString&a){return C::item(C::state(db,q),a);}
C::LocalVerifier proof(C::LocalDisposition status,qint64 ms,qint64 cues=0,qint64 end=0,bool foreign=false){
    return [=](const QJsonObject&b)->std::optional<C::LocalVerifiedReceipt>{
        auto binding=b;
        if(foreign)binding["owner"]="foreign";
        return C::LocalVerifiedReceipt{binding,status,hex('e'),ms,cues,end};
    };
}
bool finish(Store&db,const C::LocalLease&l,const C::OwnerPermit&o,const C::LocalSourcePermit&s,const C::LocalVerifier&v){
    bool ok=false;
    db.transaction([&]{ok=C::commitLocalInTransaction(db,l,o,l.generation,s,v);});
    return ok;
}
}
int main(int argc,char**argv){
    QCoreApplication app(argc,argv);QTemporaryDir dir;
    try{
        Store db(dir.path());auto d=Edit::newDocument("fixture");
        d["id"]="P";d["revision"]=7;
        d["assets"]=QJsonArray{asset("A","audio",2000),asset("S","subtitle",0),asset("V","video",1000),
            asset("I","image",0),asset("T","text",0),asset("B","audio",2000)};
        db.put("projects","P",{{"id","P"}});db.saveDocument(d);
        const auto original=db.get("documents","P"),project=db.get("projects","P");
        owner(db,d,"v1",consent(1));
        C::OwnerPermit legacy{"P","v1",7,consent(1),[]{return true;}};
        const auto old=C::createAllImported(db,legacy);
        check(!old.isEmpty()&&C::manifest(db,old)["version"]==1&&item(db,old,"S")["state"]=="unsupported_type"&&
              item(db,old,"A")["state"]=="unsupported_type","v1 compatibility");
        auto c=consent(2),bad=c;bad["localKinds"]=QJsonArray{"audio_wav","audio_wav"};
        check(!C::consentValid(bad),"duplicate modality rejected");bad["localKinds"]=QJsonArray{"unknown"};
        check(!C::consentValid(bad),"unapproved modality rejected");
        owner(db,d,"v2",c);
        bool fresh=true;C::OwnerPermit o{"P","v2",7,c,[]{return true;}};
        const auto q=C::createAllImported(db,o);
        check(!q.isEmpty()&&C::manifest(db,q)["version"]==2&&item(db,q,"A")["state"]=="queued"&&
              item(db,q,"S")["state"]=="queued"&&item(db,q,"I")["state"]=="unsupported_type"&&
              item(db,q,"T")["state"]=="unsupported_type","all imported truthful pending states");
        C::LocalSourcePermit a{"A",hex('1'),hex('b'),hex('c'),"audio_wav",8192,2000,0,[&]{return fresh;}};
        C::LocalSourcePermit sub{"S",hex('2'),hex('b'),hex('d'),"subtitle_srt",200,8000,16,[]{return true;}};
        auto wrong=a;wrong.kind="subtitle_srt";wrong.cueLimit=16;
        check(!C::reserveLocal(db,q,o,gen(db,q),wrong),"foreign modality");
        wrong=a;wrong.bytes=1048577;
        check(!C::reserveLocal(db,q,o,gen(db,q),wrong),"source byte budget");
        const auto l=C::reserveLocal(db,q,o,gen(db,q),a);
        check(bool(l)&&l.generation==gen(db,q),"one local reservation");
        check(!C::commitLocalInTransaction(db,l,o,l.generation,a,proof(C::LocalDisposition::Complete,2000))&&
              db.count(C::localReceiptSpace)==0,"active native write transaction required for receipt promotion");
        check(!C::reserveLocal(db,q,o,gen(db,q),sub)&&!C::unsupported(db,q,o,gen(db,q),"S","source_unavailable"),
              "simultaneous mutation forbidden");
        check(!finish(db,l,o,a,proof(C::LocalDisposition::Complete,1000)),"no incomplete audio called complete");
        check(!finish(db,l,o,a,proof(C::LocalDisposition::Complete,2000,0,0,true)),"foreign proof");
        auto stale=l;stale.generation--;
        check(!finish(db,stale,o,a,proof(C::LocalDisposition::Complete,2000)),"stale lease");
        fresh=false;check(!finish(db,l,o,a,proof(C::LocalDisposition::Complete,2000)),"changed bytes");
        fresh=true;
        // Deliberate rollback after a successful atomic pointer promotion.
        try{db.transaction([&]{
            db.put("syntheticProducer","receipt",{{"id","receipt"}});
            check(C::commitLocalInTransaction(db,l,o,l.generation,a,proof(C::LocalDisposition::Complete,2000)),"local transaction");
            throw StoreError("fixture rollback");
        });}catch(const StoreError&){}
        check(db.count("syntheticProducer")==0&&db.count(C::localReceiptSpace)==0&&
              item(db,q,"A")["state"]=="running","atomic rollback");
        check(C::recoverCold(db,q,gen(db,q))&&item(db,q,"A")["state"]=="queued","cold running lease requeued");
        check(!C::reserveLocal(db,q,o,gen(db,q),a)&&!finish(db,l,o,a,proof(C::LocalDisposition::Complete,2000)),"no automatic recovery");
        owner(db,d,"next",c,{{"queueId",q},{"generation",gen(db,q)}});
        C::OwnerPermit next{"P","next",7,c,[]{return true;}};
        check(C::resume(db,q,next,gen(db,q)),"explicit new owner resume");
        auto resumed=C::reserveLocal(db,q,next,gen(db,q),a);
        check(bool(resumed)&&resumed.token!=l.token&&C::state(db,q)["plannedChunks"]==1,"new token no double plan budget");
        check(!finish(db,l,next,a,proof(C::LocalDisposition::Complete,2000)),"old token cannot replay under new owner");
        check(finish(db,resumed,next,a,proof(C::LocalDisposition::Complete,2000))&&
              item(db,q,"A")["state"]=="complete","verified audio");
        check(!finish(db,resumed,next,a,proof(C::LocalDisposition::Complete,2000)),"terminal replay rejected");
        auto text=C::reserveLocal(db,q,next,gen(db,q),sub);
        check(bool(text),"SRT clock independent of media duration");
        // Cues [1000,3000), [2000,4000), [7000,8000):
        // union=4000ms, authored extent=8000ms, three cue rows; gaps unobserved.
        check(!finish(db,text,next,sub,proof(C::LocalDisposition::Complete,8000,3,4000)),"impossible authored coverage");
        check(finish(db,text,next,sub,proof(C::LocalDisposition::Complete,4000,3,8000)),"authored union and clock distinct");
        const auto rid=item(db,q,"S")["localReceiptId"].toString();const auto receipt=db.get(C::localReceiptSpace,rid);
        check(receipt["coverageBasis"]=="authored_cue_union_only"&&receipt["observedMs"]==4000&&
              receipt["authoredClockEndMs"]==8000&&receipt["cues"]==3,"no fabricated speech/gap coverage");
        auto b=a;b.asset="B";b.digest=hex('3');
        auto third=C::reserveLocal(db,q,next,gen(db,q),b);check(bool(third),"third planned slot");
        check(!finish(db,third,next,b,proof(C::LocalDisposition::Unknown,1)),"unknown no fabricated duration");
        check(finish(db,third,next,b,proof(C::LocalDisposition::Unknown,0))&&item(db,q,"B")["state"]=="unknown","truthful negative");
        const auto k=item(db,q,"B")["localCatalogKey"].toString();
        const auto unknownCatalog=db.get(C::localCatalogSpace,k);
        // QJsonObject's non-const operator[] on a temporary materializes a
        // null member even when the stored key is absent. Inspect the actual
        // immutable object, without mutating the key under test.
        check(!unknownCatalog.contains("currentReceiptId")&&
              !item(db,q,"B")["localReceiptId"].toString().isEmpty()&&
              db.get(C::localReceiptSpace,item(db,q,"B")["localReceiptId"].toString())["status"]=="unknown",
              "unknown has a truthful terminal receipt but is not promoted as current evidence");
        const auto s=C::state(db,q);
        check(s["plannedChunks"]==3&&s["plannedFrames"]==0&&s["usedRemotePosts"]==0&&s["plannedMs"]==12000,"exact local budget");
        owner(db,d,"parallel",c);
        C::OwnerPermit parallel{"P","parallel",7,c,[]{return true;}};
        auto q2=C::createAllImported(db,parallel);
        owner(db,d,"other",c);
        C::OwnerPermit other{"P","other",7,c,[]{return true;}};
        auto q3=C::createAllImported(db,other);
        const QJsonObject profile{{"version",1},{"decoderFingerprint",hex('c')},{"samplingFingerprint",hex('a')},
            {"visualFingerprint",hex('d')},{"asrFingerprint",hex('e')},{"asrParamsFingerprint",hex('e')},
            {"diarizerFingerprint",hex('e')},{"resampleFingerprint",hex('e')},{"streamDescriptorFingerprint",hex('f')},
            {"videoStream",0},{"videoTimebaseNumerator",1},{"videoTimebaseDenominator",1000},{"videoStartOffsetMs",0},
            {"audioStream",QJsonValue::Null},{"audioTimebaseNumerator",QJsonValue::Null},
            {"audioTimebaseDenominator",QJsonValue::Null},{"audioStartOffsetMs",QJsonValue::Null}};
        const QJsonObject videoPlan{{"startMs",0},{"endMs",1000},{"audioRequested",false},
            {"sampling",QJsonObject{{"samples",QJsonArray{QJsonObject{{"startMs",0},{"endMs",1000},{"sampleMs",500}}}},
                {"maxEdge",448},{"quality",66},{"workers",1},{"decoderThreads",1}}}};
        C::SourcePermit v{"V",hex('4'),hex('b'),profile,123,[]{return true;}};
        check(C::bindAsset(db,q2,parallel,gen(db,q2),v,{videoPlan}),"video plan");
        check(C::bindAsset(db,q3,other,gen(db,q3),v,{videoPlan}),"other queue video plan");
        auto video=C::reserve(db,q3,other,gen(db,q3),v,0);
        check(bool(video)&&!C::reserveLocal(db,q3,other,gen(db,q3),a),"video excludes local worker");
        check(C::interruptLease(db,video,gen(db,q3),"interrupted"),"release video");
        auto partial=C::reserveLocal(db,q2,parallel,gen(db,q2),sub);
        check(bool(partial),"reserve authored source");
        auto differentCap=sub;differentCap.cueLimit=15;
        check(!C::reserveLocal(db,q3,other,gen(db,q3),differentCap),"cross queue same source lock survives changed cap");
        check(!C::reserve(db,q2,parallel,gen(db,q2),v,0),"local excludes video worker");
        check(finish(db,partial,parallel,sub,proof(C::LocalDisposition::Partial,1000,1,3000))&&
              item(db,q2,"S")["state"]=="partial","partial authored coverage honestly labeled");
        auto failed=C::reserveLocal(db,q2,parallel,gen(db,q2),a);
        check(bool(failed)&&C::interruptLocalLease(db,failed,"verification_failed")&&item(db,q2,"A")["state"]=="failed","failed work releases exact lease");
        check(!C::reserveLocal(db,q2,parallel,gen(db,q2),a),"no blind retry");
        check(!C::reserveLocal(db,q2,parallel,gen(db,q2),b),"fourth planned slot cannot exceed budget");
        check(db.get("documents","P")==original&&db.get("projects","P")==project&&db.history("P").isEmpty(),"zero actual timeline edits");
        std::puts("local catalogue ledger Store fixture passed");return 0;
    }catch(const std::exception&e){std::fprintf(stderr,"%s\n",e.what());return 1;}
}
