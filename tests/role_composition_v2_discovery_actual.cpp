// Independent actual native user journey for additive V2 role schedule.
// No actual online model claim; genuine original-source JPEG/PCM/SRT
// recognition, controlled loopback visual reply, zero edit-provider calls.
#define main role_v2_existing_recognition_fixture_main
#include "source_understanding_host_actual.cpp"
#undef main
#include "rolecompositioncommit.h"
#include "rolecompositiondiscovery.h"
#include "core/sourceunderstandingcatalog.h"
#include "media/sourcemultirolew48proof.h"
#include "native_acceptance_capture.h"
#include <QtEndian>
#include <cmath>

namespace V2C=RoleCompositionCommit;
namespace V2D=SourceUnderstandingMultiRoleDiscovery::RoleV2;
namespace Cat=SourceUnderstandingCatalog;
namespace {
void writeSource(const QString&p,const QByteArray&b){QFile f(p);require(f.open(QIODevice::WriteOnly|QIODevice::NewOnly)&&f.write(b)==b.size()&&f.flush(),"isolated source bytes");}
QByteArray tone(int ms,int hz,int amp,const QList<QPair<int,int>>&windows,int rate){
    const int perMs=rate/1000,n=ms*perMs,len=n*2;QByteArray out;
    auto u32=[&](quint32 v){char b[4];qToLittleEndian(v,b);out.append(b,4);};
    auto u16=[&](quint16 v){char b[2];qToLittleEndian(v,b);out.append(b,2);};
    out.append("RIFF");u32(36+len);out.append("WAVEfmt ");u32(16);u16(1);u16(1);u32(rate);u32(rate*2);u16(2);u16(16);
    out.append("data");u32(len);constexpr double pi=3.14159265358979323846;
    for(int i=0;i<n;++i){bool audible=false;for(const auto&w:windows)audible|=i>=w.first*perMs&&i<w.second*perMs;
        u16(quint16(audible?qint16(std::lround(amp*std::sin(2*pi*hz*i/rate))):0));}
    return out;
}
QString freshJob(Store&db,const QSet<QString>&before,const QString&pid){
    QString id;wait([&]{for(auto v:db.list("jobs")){const auto j=v.toObject();const auto jid=j.value("id").toString();
        if(j.value("projectId")==pid&&!before.contains(jid)){require(id.isEmpty()||id==jid,"unexpected second job");id=jid;}}
        return !id.isEmpty();},"actual owner job",30000);return id;
}
void idle(Endpoint&ep,int posts,int ms=350){
    QElapsedTimer t;t.start();while(t.elapsed()<ms){QCoreApplication::processEvents(QEventLoop::AllEvents,20);QThread::msleep(4);}
    require(!ep.pending&&ep.models.size()==posts,"unexpected edit-provider dispatch");
}

}
int main(int argc,char**argv){
    QGuiApplication app(argc,argv);app.setQuitOnLastWindowClosed(false);
    qputenv("ANTCUT_SOURCE_UNDERSTANDING_ENABLE","1");qputenv("ANTCUT_SOURCE_UNDERSTANDING_LOCAL_KINDS_ENABLE","1");
    qputenv("ANTCUT_SOURCE_UNDERSTANDING_MULTIROLE_ENABLE","1");qputenv("ANTCUT_SOURCE_UNDERSTANDING_PLAN_ENABLE","1");
    qputenv("ANTCUT_SOURCE_UNDERSTANDING_WAV48_ENABLE","1");qputenv("ANTCUT_SOURCE_UNDERSTANDING_WAV48_MULTIROLE_ENABLE","1");
    qputenv("ANTCUT_SOURCE_AUDIO_CACHE_ENABLE","1");
    try{
        require(!Source48QueueProof::configuredFingerprint().isEmpty(),"actual pinned native48 runtime required");
        QTemporaryDir tmp;require(tmp.isValid(),"isolated native fixture");
        const auto cap=NativeAcceptanceCapture::folder("role-composition-v2-discovery-owned-actual");
        const auto root=tmp.filePath("library"),base=QFileInfo(tmp.path()).canonicalFilePath();
        const auto original=base+"/bridge-original.wav",voice=base+"/reading.wav",srt=base+"/original-lines.srt",
            unused=base+"/unselected-lines.srt";
        writeSource(original,tone(6000,640,8000,{{1000,2300}},16000));
        writeSource(voice,tone(5000,1000,12000,{{700,1700},{2600,3900}},48000));
        writeSource(srt,"1\n00:00:00,300 --> 00:00:01,200\nWINDOW VIEW\n\n2\n00:00:03,100 --> 00:00:04,000\nBRIDGE WALK\n");
        writeSource(unused,"1\n00:00:00,050 --> 00:00:00,150\nOUTSIDE-LITERAL\n");
        const auto red=makeVideo(tmp,"red-river","red"),blue=makeVideo(tmp,"blue-bridge","blue",original),
            peer=makeVideo(tmp,"outside-project","yellow");
        QHash<QString,QString> digests;for(const auto&p:{red,blue,peer,voice,srt,unused,original})digests[p]=sha(p);
        Endpoint ep;ep.captureImages=true;QString pid,peerPid,jid;QJsonObject initial,after,receipt,peerBefore;
        {
            MediaEngine media;Studio studio(root,&media);Store db(root);
            require(studio.saveConnection({{"id","v2-vision"},{"name","v2-vision"},{"kind","api"},{"model","image-model"},
                {"vision",true},{"visionModel","image-model"},{"visionAuto",false},{"endpoint",ep.url().section('?',0,0)}}),studio.error());
            studio.newProject("OTHER-PROJECT");peerPid=studio.projectId();studio.importBinUrls({QUrl::fromLocalFile(peer)});
            wait([&]{return db.get("documents",peerPid).value("assets").toArray().size()==1&&!studio.busy();},"peer import");
            peerBefore=db.get("documents",peerPid);studio.newProject("ROLE-V2-CURRENT");pid=studio.projectId();
            studio.setActiveConnectionId("v2-vision");
            studio.importBinUrls({QUrl::fromLocalFile(red),QUrl::fromLocalFile(blue),QUrl::fromLocalFile(voice),QUrl::fromLocalFile(srt),QUrl::fromLocalFile(unused)});
            wait([&]{return db.get("documents",pid).value("assets").toArray().size()==5&&!studio.busy();},"actual current imports");
            initial=db.get("documents",pid);require(initial.value("clips").toArray().isEmpty(),"initial editable draft blank");
            QHash<QString,QString> ids;for(auto v:initial.value("assets").toArray()){
                const auto a=v.toObject();ids[a.value("path").toString()]=a.value("id").toString();}
            require(ids.contains(red)&&ids.contains(blue)&&ids.contains(voice)&&ids.contains(srt)&&ids.contains(unused),"actual source native IDs");
            const auto jobs=jobIds(db);studio.prepareSourceRecognition("start");
            wait([&]{return studio.sourceRecognitionConsent().value("state").toString()=="ready";},"actual recognition consent");
            const auto consent=studio.sourceRecognitionConsent();
            require(consent.value("sourceCount").toInt()==5&&consent.value("videoCount").toInt()==2&&
                consent.value("audioCount").toInt()==1&&consent.value("subtitleCount").toInt()==2&&ep.models.isEmpty(),"actual recognition scope");
            studio.confirmSourceRecognition(consent.value("token").toString());
            const auto recognition=freshJob(db,jobs,pid);
            wait([&]{
                if(ep.pending){
                    require(ep.models.last()=="image-model"&&!ep.lastImages.isEmpty()&&!ep.lastRaw.contains("OUTSIDE-LITERAL")&&
                        !ep.lastRaw.contains("WINDOW VIEW"),"authored/private text sent to visual provider");
                    const auto im=ep.lastImages.first();const auto c=im.pixelColor(im.width()/2,im.height()/2);
                    if(c.blue()>c.red()+65)answerVisual(ep,"blue",digests.value(blue),blue);
                    else answerVisual(ep,"red",digests.value(red),red);
                }
                return terminal(db.get("jobs",recognition));},"real source recognition");
            const auto qjob=db.get("jobs",recognition);require(qjob.value("status")=="completed"&&db.get("documents",pid)==initial&&ep.models.size()==2,
                "recognition must persist without modifying timeline");
            const auto queue=qjob.value("sourceUnderstandingQueue").toString();
            const auto audioItem=Cat::item(Cat::state(db,queue),ids.value(voice)),audioLedger=db.get(Cat::localReceiptSpace,audioItem.value("localReceiptId").toString());
            const auto actual48=db.get(QString::fromLatin1(Source48QueueProof::space),audioLedger.value("producerReceiptId").toString());
            require(audioItem.value("state")=="partial"&&audioLedger.value("modality")=="audio_wav48"&&
                SourceMixedAudio48Proof::recorded(actual48,audioLedger,audioItem.value("localPlan").toObject(),
                    Cat::manifest(db,queue).value("consent").toObject(),Cat::assetRow(initial,ids.value(voice))),
                "actual native48 source evidence retained honestly partial");
            // Direct test-only owner grant, independent of any model or
            // natural language parser. Real native recognition records above
            // must qualify the exact source roles and individual clocks.
            const QString ownerText="Independently authorized exact synthetic schedule";
            auto turn=newId(),job=newId();
            QJsonObject draft{{"version",2},{"project",pid},{"owner",turn},{"job",job},{"epoch","0"},
                {"revision",initial.value("revision")},{"beforeHash",ScopeEvidence::snapshotHash(initial)},
                {"ownerHash",ScopeEvidence::promptHash(ownerText)},{"queue",queue},
                {"routeHash",SourceUnderstanding::hash(QJsonObject{{"kind","local_native_fixture"}})},
                {"pictures",QJsonArray{QJsonObject{{"assetId",ids.value(red)},{"timelineStartMs",0},{"sourceInMs",1000},{"durationMs",2500}},
                    QJsonObject{{"assetId",ids.value(blue)},{"timelineStartMs",2500},{"sourceInMs",500},{"durationMs",3500}}}},
                {"audio",QJsonArray{QJsonObject{{"assetId",ids.value(voice)},{"purpose","voice"},{"track","voice"},
                    {"timelineStartMs",800},{"sourceInMs",500},{"durationMs",4200},{"gain",.4}}}},
                {"captions",QJsonArray{QJsonObject{{"assetId",ids.value(srt)},{"timelineOffsetMs",500},{"preserveAll",true}}}},
                {"canvas",QJsonObject{{"width",320},{"height",180},{"fps",initial.value("fps")},{"resizeDimensions",true},{"fixFPS",false}}},
                {"totalMs",6000},{"protections",QJsonObject{{"preserveSourceAudio",true},{"noGenerated",true},{"noMusic",true},{"noExport",true}}}};
            auto forged=draft;forged["sources"]=QJsonObject{};require(V2D::qualify(db,forged).isEmpty(),"caller cannot provide receipt proof");
            forged=draft;auto wrong=forged.value("audio").toArray().first().toObject();wrong["assetId"]=ids.value(srt);
            forged["audio"]=QJsonArray{wrong};require(V2D::qualify(db,forged).isEmpty(),"wrong native source role");
            forged=draft;forged["queue"]=QString(64,'a');require(V2D::qualify(db,forged).isEmpty(),"foreign queue");
            auto grant=V2D::qualify(db,draft);const auto sources=grant.value("sources").toObject();
            const auto summary=grant.value("captions").toArray().first().toObject();
            require(!grant.isEmpty()&&sources.size()==4&&!sources.contains(ids.value(unused))&&
                summary.value("cueCount")==2&&summary.value("firstCueMs")==300&&summary.value("maxCueEndMs")==4000&&
                sources.value(ids.value(voice)).toObject().value("receipt")==audioItem.value("localReceiptId")&&db.get("documents",pid)==initial,
                "actual current receipt and authored cue facts only selected");
            const auto persist=[&]{db.transaction([&]{
                db.put("chat/"+pid,turn,{{"id",turn},{"role","user"},{"text",ownerText},{"status","running"},{V2C::grantKey,grant}});
                db.put("jobs",job,{{"id",job},{"projectId",pid},{"scope",pid},{"messageId",turn},{"prompt",ownerText},
                    {"stage","role_composition_prepare"},{"status","running"},{"requiresTimelineEdit",true},{"wantsExport",false},
                    {"adviceOnly",false},{"analysisOnly",false},{"commands",QJsonArray{}},{V2C::grantKey,grant}});
            });};
            persist();
            bool active=true;auto monitor=std::make_shared<ProposalSourceProof::Monitor>();
            auto run=V2D::freeze(db,grant,[&]{return active;},monitor);require(bool(run),"actual current V2 freeze");
            V2D::cancel(run);auto cancelled=V2D::verifyAsync(run);cancelled.waitForFinished();
            require(!cancelled.result()&&db.get("documents",pid)==initial&&!db.hasRoundEdits(pid,job),"actual cancelled discovery no write");
            // Persist the cancelled native terminal; a distinct new
            // owner and job (not revival of the old grant) must authorize
            // the subsequent independent positive fixture.
            db.transaction([&]{auto old=db.get("jobs",job),owner=db.get("chat/"+pid,turn);
                old["status"]="cancelled";owner["status"]="done";db.put("jobs",job,old);db.put("chat/"+pid,turn,owner);});
            auto freshMonitor=std::make_shared<ProposalSourceProof::Monitor>();
            require(!V2D::freeze(db,grant,[&]{return active;},freshMonitor),"cancelled stored grant cannot be revived");
            turn=newId();job=newId();draft["owner"]=turn;draft["job"]=job;grant=V2D::qualify(db,draft);
            require(!grant.isEmpty(),"new actual owner grant");persist();
            monitor=std::make_shared<ProposalSourceProof::Monitor>();
            run=V2D::freeze(db,grant,[&]{return active;},monitor);require(bool(run),"actual current independent lease");
            auto future=V2D::verifyAsync(run);wait([&]{return future.isFinished();},"actual held source producer proof");
            const auto verified=future.result();require(bool(verified),"actual V2 full source proof");
            auto proof=V2D::bind(db,run,verified);require(bool(proof.leaseCurrent)&&proof.leaseCurrent(),"actual current bound proof");
            const auto result=V2C::commit(db,grant,proof);require(result.status==V2C::Status::Committed&&
                result.document.value("revision").toInteger()==initial.value("revision").toInteger()+1&&
                result.document.value("assets")==initial.value("assets")&&Edit::filmEnd(result.document)==6000&&
                db.get(V2C::receiptSpace,job)==result.receipt&&db.hasSingleActiveAIRoundEdit(pid,job)&&
                proof.heldCurrent(result.document),"actual source-verified native one round");
            require(V2C::commit(db,grant,proof).status==V2C::Status::Rejected,"real duplicate blocked");
            const auto rows=result.document.value("clips").toArray();require(rows.size()==5&&
                rows.at(0).toObject().value("assetId")==ids.value(red)&&rows.at(1).toObject().value("inMs")==500&&
                rows.at(2).toObject().value("startMs")==800&&rows.at(2).toObject().value("volume")==.4&&
                rows.at(4).toObject().value("text")=="BRIDGE WALK"&&rows.at(4).toObject().value("startMs")==3600,
                "actual native source clocks and authored cue");
            require(ep.models.size()==2&&db.get("documents",peerPid)==peerBefore,"no extra provider or foreign project change");
            for(const auto&p:digests.keys())require(sha(p)==digests.value(p),"actual selected/peer source bytes preserved");
            NativeAcceptanceCapture::json(cap,"source-qualified-v2.json",{{"before",initial},{"after",result.document},{"receipt",result.receipt},
                {"grant",grant},{"actual48",actual48},{"recognitionJob",qjob},{"actualProviderPosts",ep.models.size()}});
            NativeAcceptanceCapture::files(cap,{{red,"red-original.mp4"},{blue,"blue-original.mp4"},{voice,"external-original.wav"},{srt,"authored-original.srt"}});
            V2D::cancel(run);require(!proof.leaseCurrent(),"actual cancellation revokes post-commit verification");
        }
        std::cerr<<"ROLE_COMPOSITION_V2_DISCOVERY_ACTUAL receipt=1 native48_partial=1 held=1 owner_fixture=1 actualStoreRound=1 zeroPlanner=1 cancel=1 duplicate=1; actual Studio owner route and render NOT YET TESTED\n";
        return 0;
    }catch(const std::exception&e){std::cerr<<"ROLE_COMPOSITION_V2_DISCOVERY_ACTUAL failure: "<<e.what()<<"\n";return 1;}
}
