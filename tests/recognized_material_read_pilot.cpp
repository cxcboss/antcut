// Isolated Store contract fixture only. It does NOT decode real media,
// invoke an online model, prove a producer receipt, or touch a timeline.
// The synthetic host callbacks model independent native qualification.
#include "../src/recognizedmaterialread.h"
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
namespace R=RecognizedMaterialRead;
int main(int argc,char**argv){
    QCoreApplication app(argc,argv);QTemporaryDir dir;check(dir.isValid(),"private fixture db");
    try{
        Store db(dir.path());auto d=document();auto assets=d["assets"].toArray();
        auto row=assets[0].toObject();row["contentId"]=hex('3');assets[0]=row;d["assets"]=assets;
        db.saveDocument(d);db.put("projects","P",{{"id","P"}});
        const QJsonObject connection{{"id","C1"},{"kind","api"},{"endpoint","https://fixture.invalid/v1"},{"vision",true}};
        db.put("connections","C1",connection);
        auto con=consent();con["configurationFingerprint"]=C::hash(SourceUnderstandingPlanProof::recognitionRoute(connection,"fixture"));
        C::OwnerPermit o{"P","O1",7,con,[]{return true;}};
        bool physical=true;C::SourcePermit a{"A",hex('3'),con["configurationFingerprint"].toString(),profile(),123,[&]{return physical;}};
        owner(db,d,"O1",con);
        auto q=C::createAllImported(db,o);check(!q.isEmpty(),"queue");
        const auto first=plan(0,2000),second=plan(2000,4000);
        check(C::bindAsset(db,q,o,gen(db,q),a,{first,second}),"bind chunks");
        auto x=C::reserve(db,q,o,gen(db,q),a,0);check(bool(x),"reserve first");phases(db,x,o,a,true);
        auto px=produced(db,x,o,a,first,"first scene");check(C::commit(db,x,o,gen(db,q),a,px),"commit first");
        auto y=C::reserve(db,q,o,gen(db,q),a,1);check(bool(y),"reserve second");phases(db,y,o,a,true);
        auto py=produced(db,y,o,a,second,"second scene",true);check(C::commit(db,y,o,gen(db,q),a,py),"commit second");
        auto recognition=db.get("chat/P","O1");recognition["status"]="done";recognition["sourceUnderstandingQueue"]=q;
        recognition["connectionId"]="C1";recognition["requestedModel"]="fixture";db.put("chat/P","O1",recognition);
        db.put("sourceRecognitionManager/v1/project","P",{{"project","P"},{"queue",q}});
        const QJsonObject job{{"id","J1"},{"projectId","P"},{"messageId","O1"},{"sourceUnderstandingQueue",q},{"analysisOnly",true},{"status","completed"}};
        db.put("jobs","J1",job);db.put("jobHeads","J1",job);
        // Later independent read, after unrelated timeline revision. Actual
        // host held-byte callback is simulated by physical, not real media.
        d["revision"]=8;db.saveDocument(d);
        R::Permit p;p.project="P";p.owner="Q1";p.asset="A";p.revision=8;p.document=d;p.source=a;
        p.ranges={C::span({0,4000})};p.current=[] {return true;};
        const auto bind=[&]{
            p.certificate=R::certificate(p.document,p.owner,p.asset,p.ranges,p.modality,p.occurrence,p.timeline);
            db.put("chat/P","Q1",{{"id","Q1"},{"role","user"},{"status","running"},{"recognizedMaterialReadAtSend",p.certificate}});
        };
        bind();
        const auto before=db.get("documents","P"),queueBefore=C::state(db,q);
        auto result=R::query(db,p);
        check(result["status"]=="observations_only"&&result["frames"].toArray().size()==3&&result["speech"].toArray().isEmpty(),"two chunks, partial sample, scene only");
        check(result["frames"].toArray()[0].toObject()["status"]=="estimate_not_verified","scene not promoted");
        const auto sceneFrame=result["frames"].toArray().at(0).toObject();
        const auto sceneProjection=QJsonDocument(sceneFrame).toJson(QJsonDocument::Compact);
        std::fprintf(stdout,"scene projection (synthetic fixture): %s\n",sceneProjection.constData());
        std::fflush(stdout);
        check(!sceneFrame.contains("visibleText"),"unrequested modality omitted");
        p.modality=R::Modality::Speech;bind();result=R::query(db,p);
        check(result["speech"].toArray().size()==1&&result["frames"].toArray().isEmpty(),"speech estimate only");
        p.ranges={C::span({100,101})};bind();result=R::query(db,p);
        check(result["status"]=="unknown","point cannot widen speech cue");
        p.modality=R::Modality::Scene;bind();result=R::query(db,p);
        check(result["frames"].toArray().size()==1,"exact sample point");
        p.ranges={C::span({101,102})};bind();check(R::query(db,p)["status"]=="unknown","unsampled time unknown");
        physical=false;check(R::query(db,p)["status"]=="unavailable","held source drift");physical=true;
        check(db.get("documents","P")==before&&C::state(db,q)==queueBefore,"no document or queue writes");
        auto wrong=p;wrong.project="Other";check(R::query(db,wrong)["status"]=="unavailable","foreign project");
        auto bad=connection;bad["endpoint"]="https://changed.invalid/v1";db.put("connections","C1",bad);
        check(R::query(db,p)["status"]=="unavailable","route drift");db.put("connections","C1",connection);
        // Explicit current clip with a 2x nominal source mapping and offset.
        d["revision"]=9;d["clips"]=QJsonArray{QJsonObject{{"id","Clip1"},{"assetId","A"},{"track","video"},
            {"startMs",500},{"durationMs",1000},{"inMs",1000},{"sourceDurationMs",2000},{"speed",2}}};
        db.saveDocument(d);p.document=d;p.revision=9;p.occurrence="Clip1";p.timeline={500,1500};p.ranges={C::span({1000,3000})};
        bind();result=R::query(db,p);
        check(result["frames"].toArray().size()==2&&result["frames"].toArray()[0].toObject()["nominalTimelineSample"].toObject()["wholeMs"]==550,
            "trimmed 2x selected occurrence nominal mapping");
        p.ranges={C::span({0,3000})};bind();check(R::query(db,p)["status"]=="unavailable","occurrence cannot widen source scope");
        std::puts("recognized material read fixture passed");return 0;
    }catch(const std::exception&e){std::fprintf(stderr,"%s\n",e.what());return 1;}
}
