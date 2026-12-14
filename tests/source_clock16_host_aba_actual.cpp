// True native Studio owner/route ABA fixture, W50 synthetic Matroska only.
// Independently pinned fixture/runtime are mandatory. No real user file,
// credential, external provider or model. Existing local ASR and visual
// helper must actually work: unsupported Matroska is a real failure/HOLD.
#define main source_clock16_previous_fixture_main
#include "source_understanding_host_actual.cpp"
#undef main
#include "core/sourceclock16store.h"
#include "core/connectionkeys.h"
namespace C=SourceUnderstandingCatalog;

namespace {
QVariantMap connectionRow(const QString&id,const QString&endpoint,const QString&key){
    return {{"id",id},{"name","clock synthetic loopback"},{"kind","api"},{"model","image-model"},
        {"visionModel","image-model"},{"vision",true},{"visionAuto",false},{"endpoint",endpoint},{"apiKey",key}};
}
bool noClockReceipt(Store&db,const QJsonObject&job,int before){
    return !job.contains(SourceClock16Store::linkKey)&&db.count(SourceClock16Store::receiptSpace)==before&&
        db.count(SourceClock16Store::currentSpace)==0;
}
}

int main(int argc,char**argv){
    QGuiApplication app(argc,argv);app.setQuitOnLastWindowClosed(false);
    qputenv("ANTCUT_SOURCE_UNDERSTANDING_ENABLE","1");
    qputenv("ANTCUT_SOURCE_AUDIO_CACHE_ENABLE","1");
    qputenv("ANTCUT_SOURCE_CLOCK16_ENABLE","1");
    try{
        const auto source=qEnvironmentVariable("ANTCUT_SOURCE_CLOCK16_HOST_SYNTH_MKV"),
            digest=qEnvironmentVariable("ANTCUT_SOURCE_CLOCK16_HOST_SYNTH_SHA");
        require(digest==QStringLiteral("df33f04468ebd265337031beb82f86df9a52004f78d935c672026e1ed062fcfb")&&sha(source)==digest,
            "exact previously reviewed W50 small synthetic source required");
        require(!SourceClock16::configured().isEmpty(),"explicit runtime pin required");
        QTemporaryDir temp;require(temp.isValid(),"isolated fixture");
        const auto selected=temp.filePath("source.mkv");
        require(QFile::copy(source,selected)&&sha(selected)==digest,"actual fixture copy");
        const auto path=QFileInfo(selected).canonicalFilePath(),root=temp.filePath("library");
        const QString cid="clock-source-loopback",keyA="synthetic-clock-fixture-key-a",keyB="synthetic-clock-fixture-key-b";
        QString project,peer,aid,positiveId;QJsonObject original,positive;
        Endpoint ep;ep.captureImages=true;
        ep.privateBodyCheck=[&](const QByteArray&body){
            return !body.contains(keyA.toUtf8())&&!body.contains(keyB.toUtf8())&&
                !body.contains("sourceClock16Receipt")&&!body.contains("native_matroska_pcm16_clock");
        };
        const auto endpointA=ep.url().section('?',0,0);
        Endpoint other;const auto endpointB=other.url().section('?',0,0);
        {
            MediaEngine media;Studio studio(root,&media);Store db(root);
            studio.newProject("clock other project");peer=studio.projectId();
            studio.newProject("clock native actual");project=studio.projectId();
            studio.importUrls({QUrl::fromLocalFile(path)});
            wait([&]{return db.get("documents",project).value("assets").toArray().size()==1;},"actual Matroska import");
            original=db.get("documents",project);
            const auto row=original.value("assets").toArray().first().toObject();
            aid=row.value("id").toString();
            require(!aid.isEmpty()&&row.value("durationMs")==2100&&row.value("contentId")==digest,
                "exact physically admitted 2100ms imported source required");
            require(studio.saveConnection(connectionRow(cid,endpointA,keyA)),studio.error());
            studio.setActiveConnectionId(cid);
            int settingsSignals=0,projectSignals=0;
            QObject::connect(&studio,&Studio::settingsChanged,&studio,[&]{++settingsSignals;},Qt::DirectConnection);
            QObject::connect(&studio,&Studio::projectChanged,&studio,[&]{++projectSignals;},Qt::DirectConnection);

            // Each native A→B→A occurs synchronously on ONE event turn, no
            // wait, no timer and no processEvents between intermediate values.
            // The actual visual request is held after actual local prep.
            for(const QString mode:{"connection_aba","endpoint_aba","credential_aba","project_aba"}){
                const auto before=db.count(SourceClock16Store::receiptSpace);const auto post=ep.models.size();
                const auto id=recognize(studio,db,project,aid);
                wait([&]{return ep.pending!=nullptr||terminal(db.get("jobs",id));},"held actual local recognition");
                require(ep.pending&&ep.models.size()==post+1&&db.get("jobs",id).value("status")=="running",
                    "positive native source path must reach held actual visual request before ABA");
                const int ss=settingsSignals,ps=projectSignals;
                if(mode=="connection_aba"){
                    studio.setActiveConnectionId("local");require(studio.activeConnectionId()=="local","intermediate connection B");
                    studio.setActiveConnectionId(cid);require(studio.activeConnectionId()==cid,"restored connection A");
                    require(settingsSignals>=ss+2,"actual synchronous connection signals missing");
                }else if(mode=="endpoint_aba"){
                    require(studio.saveConnection(connectionRow(cid,endpointB,keyA)),studio.error());
                    require(db.get("connections",cid).value("endpoint")==endpointB,"intermediate endpoint B");
                    require(studio.saveConnection(connectionRow(cid,endpointA,keyA)),studio.error());
                    require(db.get("connections",cid).value("endpoint")==endpointA&&settingsSignals>=ss+2,"restored endpoint A/synchronous signals");
                }else if(mode=="credential_aba"){
                    require(studio.saveConnection(connectionRow(cid,endpointA,keyB)),studio.error());
                    require(ConnectionKeys::read(root,cid)==keyB,"actual synthetic credential B");
                    require(studio.saveConnection(connectionRow(cid,endpointA,keyA)),studio.error());
                    require(ConnectionKeys::read(root,cid)==keyA&&settingsSignals>=ss+2,"restored synthetic credential A/synchronous signals missing");
                }else{
                    studio.openProject(peer);require(studio.projectId()==peer,"intermediate project B");
                    studio.openProject(project);require(studio.projectId()==project,"restored project A");
                    require(projectSignals>=ps+2,"actual synchronous project signals missing");
                }
                // Respond to the original held request on the same event turn;
                // restored state cannot renew the destroyed native lease.
                if(ep.pending)answerVisual(ep,"blue",digest,path);
                wait([&]{return terminal(db.get("jobs",id));},"revoked ABA job terminal");
                const auto job=db.get("jobs",id);
                require(job.value("status")!="completed"&&noClockReceipt(db,job,before)&&ep.models.size()==post+1&&other.models.isEmpty(),
                    "restored state incorrectly published a native clock receipt or replayed wire");
                require(!job.value("messageId").toString().isEmpty(),"actual native owner missing");
                const SourceClock16Store::Permit denied{project,job.value("messageId").toString(),aid,id,original.value("revision").toInteger(),
                    row,job.value("manualSourceUnderstanding").toObject(),[]{return true;}};
                require(SourceClock16Store::readCurrent(db,denied).isEmpty(),"failed native job falsely readable after A restored");
                checkNoWrite(db,project,id,original,path,digest);
            }
            // New explicit owner is required after every revoked lease; real
            // unchanged positive proves the protection isn't deny-all.
            const auto before=db.count(SourceClock16Store::receiptSpace);
            positiveId=recognize(studio,db,project,aid);
            wait([&]{if(ep.pending)answerVisual(ep,"blue",digest,path);positive=db.get("jobs",positiveId);return terminal(positive);},
                "actual unchanged native positive");
            require(positive.value("status")=="completed"&&C::fingerprint(positive.value(SourceClock16Store::linkKey).toString())&&
                db.count(SourceClock16Store::receiptSpace)==before+1&&db.count(SourceClock16Store::currentSpace)==0,
                "actual unchanged native owner did not publish exact terminal link");
            wait([&]{return db.get("chat/"+project,positive.value("messageId").toString()).value("status")=="done";},"positive native owner durably done");
            const auto permit=SourceClock16Store::Permit{project,positive.value("messageId").toString(),aid,positiveId,
                original.value("revision").toInteger(),row,positive.value("manualSourceUnderstanding").toObject(),[&]{return studio.projectId()==project&&studio.activeConnectionId()==cid&&sha(path)==digest;}};
            const auto record=SourceClock16Store::readCurrent(db,permit),ev=record.value("evidence").toObject();
            require(ev.value("decodedSamples")==33600&&ev.value("decodedPcmSha256")=="a83d95df244b8b1cc9d09c34f883de069ebcb7c3e4c3a81b71708ea7b03f5cae"&&
                ev.value("speechTiming")=="not_observed"&&ev.value("coverageBasis")=="observed_pcm_intervals_only"&&
                !db.get("jobHeads",positiveId).contains(SourceClock16Store::linkKey),"actual terminal native PCM or privacy link missing");
            checkNoWrite(db,project,positiveId,original,path,digest);

            // Real persisted stopped owner must not resume from a durable
            // source-clock marker after a cold open.
            studio.goHome();studio.openProject(project);
            const auto stopped=recognize(studio,db,project,aid);
            wait([&]{return ep.pending!=nullptr||terminal(db.get("jobs",stopped));},"held native stop");
            require(ep.pending,"actual held stop source request");
            studio.cancelJob(stopped);
            if(ep.pending)answerVisual(ep,"blue",digest,path);
            wait([&]{return terminal(db.get("jobs",stopped));},"native stop terminal");
            require(noClockReceipt(db,db.get("jobs",stopped),before+1),"stopped native owner published clock");
        }
        const auto before=ep.models.size();
        {
            MediaEngine media;Studio reopened(root,&media);Store cold(root);
            reopened.openProject(project);
            QElapsedTimer settle;settle.start();while(settle.elapsed()<300){QCoreApplication::processEvents(QEventLoop::AllEvents,20);QThread::msleep(4);}
            require(ep.models.size()==before&&cold.count(SourceClock16Store::receiptSpace)==1,
                "cold native owner replayed or minted another receipt");
            const auto row=C::assetRow(cold.get("documents",project),aid);
            const SourceClock16Store::Permit permit{project,positive.value("messageId").toString(),aid,positiveId,
                original.value("revision").toInteger(),row,positive.value("manualSourceUnderstanding").toObject(),
                [&]{return reopened.projectId()==project&&reopened.activeConnectionId()==cid&&sha(path)==digest;}};
            require(!SourceClock16Store::readCurrent(cold,permit).isEmpty(),"current explicit cold read of true completed positive missing");
        }
        require(sha(source)==digest&&sha(path)==digest,"untouched synthetic source bytes");
        std::cout<<"SOURCE_CLOCK16_HOST_ABA_ACTUAL PASS\n";return 0;
    }catch(const std::exception&e){std::cerr<<"SOURCE_CLOCK16_HOST_ABA_ACTUAL failure: "<<e.what()<<"\n";return 1;}
}
