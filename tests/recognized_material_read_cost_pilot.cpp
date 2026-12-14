// Isolated Store contract fixture only. It does NOT decode real media,
// invoke an online model, prove a producer receipt, or touch a timeline.
// The synthetic host callbacks model independent native qualification.
#include "../src/recognizedmaterialread.h"
#include <QCoreApplication>
#include <QTemporaryDir>
#include <cstdio>
#include <QElapsedTimer>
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
namespace R=RecognizedMaterialRead;
int main(int argc,char**argv){
    QCoreApplication app(argc,argv);
    try {
        bool budgetOkay=true;
        for(int count:{1,8,32,128}){
            QTemporaryDir tmp;check(tmp.isValid(),"fixture");
            Store db(tmp.path());auto d=document();auto assets=d["assets"].toArray();
            auto row=assets[0].toObject();row["contentId"]=hex('3');row["durationMs"]=count*1000;assets[0]=row;d["assets"]=assets;
            db.saveDocument(d);db.put("projects","P",{{"id","P"}});
            const QJsonObject connection{{"id","C1"},{"kind","api"},{"endpoint","https://fixture.invalid/v1"},{"vision",true}};
            db.put("connections","C1",connection);auto con=consent();con["configurationFingerprint"]=C::hash(SourceUnderstandingPlanProof::recognitionRoute(connection,"fixture"));
            con["chunkMs"]=1000;con["budget"]=QJsonObject{{"assets",8},{"chunks",128},{"frames",256},{"remotePosts",256},{"sourceMs",128000},{"sourceBytes",1048576}};
            C::OwnerPermit o{"P","O1",7,con,[]{return true;}};
            int calls=0;C::SourcePermit a{"A",hex('3'),con["configurationFingerprint"].toString(),profile(false),123,[&]{++calls;return true;}};
            owner(db,d,"O1",con);const auto q=C::createAllImported(db,o);check(!q.isEmpty(),"queue");
            QJsonArray plans;for(int i=0;i<count;++i)plans.append(plan(i*1000,(i+1)*1000,false));
            check(C::bindAsset(db,q,o,gen(db,q),a,plans),"bind");
            for(int i=0;i<count;++i){
                auto lease=C::reserve(db,q,o,gen(db,q),a,i);check(bool(lease),"fixture reserve");
                phases(db,lease,o,a,false);const auto producer=produced(db,lease,o,a,plans[i].toObject(),QString("Scene %1").arg(i));
                check(C::commit(db,lease,o,gen(db,q),a,producer),"fixture commit");
            }
            auto original=db.get("chat/P","O1");original["status"]="done";original["sourceUnderstandingQueue"]=q;original["connectionId"]="C1";original["requestedModel"]="fixture";db.put("chat/P","O1",original);
            db.put("sourceRecognitionManager/v1/project","P",{{"project","P"},{"queue",q}});
            const QJsonObject job{{"id","J1"},{"projectId","P"},{"messageId","O1"},{"sourceUnderstandingQueue",q},{"analysisOnly",true},{"status","completed"}};
            db.put("jobs","J1",job);db.put("jobHeads","J1",job);
            R::Permit p;p.project="P";p.owner="Q1";p.asset="A";p.revision=7;p.document=d;p.source=a;p.ranges={C::span({0,count*1000})};p.current=[&]{++calls;return true;};
            p.certificate=R::certificate(d,p.owner,p.asset,p.ranges,p.modality);
            db.put("chat/P","Q1",{{"id","Q1"},{"role","user"},{"status","running"},{"recognizedMaterialReadAtSend",p.certificate}});
            // Twenty fresh grants, no warm-session grant or raw-cache
            // bypass. Precommit performance limits are release HOLD gates.
            QList<double> queryMs,finalMs;constexpr int runs=20;
            const double queryBudget=count<=8?50:count==32?100:200;
            const double finalBudget=count<=8?30:count==32?60:120;
            for(int run=0;run<runs;++run){
                calls=0;R::QueryStats stats;QJsonObject sealed;QElapsedTimer timer;timer.start();
                const auto out=R::query(db,p,&sealed,&stats);const auto queryNs=timer.nsecsElapsed();timer.restart();
                const auto recheck=R::snapshot(db,p);const auto finalNs=timer.nsecsElapsed();
                const double qms=double(queryNs)/1000000,fms=double(finalNs)/1000000;
                queryMs.append(qms);finalMs.append(fms);
                std::printf("receiptCount=%d run=%d frames=%lld queryMs=%.3f finalSnapshotMs=%.3f fullSnapshots=%d cheapChecks=%d callbackInvocations=%d\n",count,run,
                    static_cast<long long>(out["frames"].toArray().size()),qms,fms,stats.fullSnapshots+1,stats.cheapChecks,calls);
                std::fflush(stdout);
                check(!sealed.isEmpty()&&recheck==sealed,"posthash equivalent current snapshot");
                check(out["status"]=="observations_only"&&out["frames"].toArray().size()==count*2&&sealed["selected"].toArray().size()==count,"exact bounded observations");
                check(stats.fullSnapshots==2&&stats.cheapChecks>0,"bounded full receipt walks");
            }
            std::sort(queryMs.begin(),queryMs.end());std::sort(finalMs.begin(),finalMs.end());
            const auto q95=queryMs[18],f95=finalMs[18];
            std::printf("p95 receipts=%d runs=%d query=%.3f budget=%.0f final=%.3f budget=%.0f\n",count,runs,q95,queryBudget,f95,finalBudget);std::fflush(stdout);
            budgetOkay&=q95<=queryBudget&&f95<=finalBudget;
        }
        check(budgetOkay,"interactive DB receipt cost exceeds predeclared release budget");
        return 0;
    }catch(const std::exception&e){std::fprintf(stderr,"%s\n",e.what());return 1;}
}
