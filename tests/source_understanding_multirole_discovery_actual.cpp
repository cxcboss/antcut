// Real recognition-manager results then a new explicit isolated native
// composition grant. No helper composition request, no timeline edit.
// Silent PCM exercises decoded interval provenance; it is not ASR text QA.
#define main previous_manual_source_fixture
#include "source_understanding_host_actual.cpp"
#undef main
#include "sourceunderstandingmultirolediscovery.h"
#include "sourceunderstandingrecognitionview.h"
#include <QtEndian>
namespace MD=SourceUnderstandingMultiRoleDiscovery;
namespace MR=SourceUnderstandingMultiRole;
namespace C=SourceUnderstandingCatalog;
namespace V=SourceRecognitionView;
namespace {
void writeExactFixture(const QString&path,const QByteArray&bytes){
    QFile f(path);require(f.open(QIODevice::WriteOnly|QIODevice::NewOnly)&&f.write(bytes)==bytes.size()&&f.flush(),"fixture write");
}
QByteArray pcmFixture(){
    QByteArray bytes;
    const auto u32=[&](quint32 v){char b[4];qToLittleEndian(v,b);bytes.append(b,4);};
    const auto u16=[&](quint16 v){char b[2];qToLittleEndian(v,b);bytes.append(b,2);};
    bytes.append("RIFF");u32(36+64000);bytes.append("WAVEfmt ");u32(16);u16(1);u16(1);u32(16000);
    u32(32000);u16(2);u16(16);bytes.append("data");u32(64000);bytes.append(QByteArray(64000,'\0'));return bytes;
}
}
int main(int argc,char**argv){
    QGuiApplication app(argc,argv);app.setQuitOnLastWindowClosed(false);
    qputenv("ANTCUT_SOURCE_UNDERSTANDING_ENABLE","1");qputenv("ANTCUT_SOURCE_UNDERSTANDING_LOCAL_KINDS_ENABLE","1");
    try{
        QTemporaryDir tmp;require(tmp.isValid(),"fixture unavailable");
        const auto base=QFileInfo(tmp.path()).canonicalFilePath(),video=makeVideo(tmp,"blue","blue"),audio=base+"/silence.wav",
            srt=base+"/authored.srt",omitted=base+"/omitted.srt";
        const QByteArray authored="1\n00:00:00,250 --> 00:00:01,000\nactual-literal\n";
        writeExactFixture(audio,pcmFixture());writeExactFixture(srt,authored);
        writeExactFixture(omitted,"1\n00:00:00,000 --> 00:00:01,000\nomitted-literal\n");
        Endpoint ep;ep.captureImages=true;
        const auto root=tmp.filePath("library");MediaEngine media;Studio studio(root,&media);Store db(root);
        studio.newProject("mixed composition discovery");const auto pid=studio.projectId();
        require(studio.saveConnection({{"id","discovery-loopback"},{"name","loopback fixture"},{"kind","api"},{"model","image-model"},
            {"visionModel","image-model"},{"vision",true},{"visionAuto",false},{"endpoint",ep.url().section('?',0,0)}}),studio.error());
        studio.setActiveConnectionId("discovery-loopback");
        studio.importBinUrls({QUrl::fromLocalFile(video),QUrl::fromLocalFile(audio),QUrl::fromLocalFile(srt),QUrl::fromLocalFile(omitted)});
        wait([&]{return db.get("documents",pid).value("assets").toArray().size()==4;},"actual imports");
        const auto doc=db.get("documents",pid);QHash<QString,QString> ids;
        for(auto v:doc.value("assets").toArray()){
            const auto r=v.toObject();ids[r.value("path").toString()]=r.value("id").toString();
        }
        require(ids.size()==4&&ids.contains(video)&&ids.contains(audio)&&ids.contains(srt)&&ids.contains(omitted),"fixture ids");
        studio.prepareSourceRecognition("start");
        wait([&]{return studio.sourceRecognitionConsent().value("state").toString()=="ready";},"recognition consent");
        studio.confirmSourceRecognition(studio.sourceRecognitionConsent().value("token").toString());
        QString queue;
        wait([&]{
            const auto q=V::currentQueue(db,pid);if(!q.key.isEmpty())queue=q.key;
            if(ep.pending)answerVisual(ep,"blue",sha(video),video);
            return !q.key.isEmpty()&&q.job.value("status")=="completed";
        },"actual mixed recognition complete");
        const auto posts=ep.models.size();
        const auto completedQueue=V::currentQueue(db,pid);
        qInfo()<<"completed queue runAllowed="<<completedQueue.state.value("runAllowed")<<"active="<<completedQueue.active<<"native status="<<completedQueue.job.value("status");
        const auto local=MD::localReceiptIds(db,pid,queue,ids.value(audio),ids.value(srt));
        require(local.value("audioDurationMs")==2000&&local.value("captionMaxCueEndMs")==1000,
            "actual source clock distinct from authored end");
        require(MD::localReceiptIds(db,"wrong-project",queue,ids.value(audio),ids.value(srt)).isEmpty(),
            "foreign project receipt lookup");
        MR::Authority a;
        a.project=pid;a.owner=newId();a.job=newId();a.documentHash=ScopeEvidence::snapshotHash(doc);
        a.epoch=0;a.revision=doc.value("revision").toInteger(-1);
        a.videos.append(MR::Video{ids.value(video),{{0,6000}}});
        a.audio={ids.value(audio),"external_audio",local.value("audioReceipt").toString(),0,0,2000,1.0,{}};
        a.caption={ids.value(srt),"authored_caption",local.value("captionReceipt").toString(),0,0,2000,0.0,{0,2000}};
        const auto grant=MR::identity(a);
        // Fixture native admission seam: explicit separate persisted current
        // editable owner/job, not a model reply and not recognition consent.
        db.put("chat/"+pid,a.owner,{{"id",a.owner},{"role","user"},{"status","running"},{"text","compose selected roles"},
            {"sourceUnderstandingMultiRoleGrant",grant}});
        db.put("jobs",a.job,{{"id",a.job},{"projectId",pid},{"scope",pid},{"messageId",a.owner},{"status","running"},
            {"stage","plan"},{"requiresTimelineEdit",true},{"sourceUnderstandingMultiRoleGrant",grant}});
        bool active=true;MR::CurrentAuthority current=[&]()->std::optional<MR::Authority>{return active?std::optional<MR::Authority>(a):std::nullopt;};
        // Omitted source physical bytes change after recognition; no selected
        // grant can accidentally read/verify/use them.
        require(QFile::remove(omitted),"remove omitted synthetic source");
        auto monitor=std::make_shared<ProposalSourceProof::Monitor>();
        auto run=MD::freeze(db,queue,a,current,monitor);require(bool(run),"actual explicit grant freeze");
        auto future=MD::verifyAsync(run);wait([&]{return future.isFinished();},"actual held byte worker");
        const auto verified=future.result();require(bool(verified)&&MD::nativeHeld(verified)&&MD::srtBytes(verified)==authored&&
            C::fingerprint(MD::proofHash(verified)),"actual native parser/held evidence");
        const auto selectedBytes=QFileInfo(video).size()+QFileInfo(audio).size()+QFileInfo(srt).size();
        require(monitor->bytesRead.load()==selectedBytes,"selected exact byte acquisition; unrelated source read");
        auto proof=MD::bind(db,run,verified);
        require(proof.current&&proof.videoProofs.size()==1&&proof.videoProofs.first().currentActualContentId()==sha(video),"actual video grant");
        // Exercise real native queue receipts all the way into the actual
        // projection, not just hand-authored synthetic records.
        QString projectionFailure;auto frozen=MR::Frozen::freeze(db,current,proof.localFreshness,proof.videoProofs,&projectionFailure);
        if(!frozen.frozen())qWarning()<<"MIXED_ACTUAL_PROJECTION_FAILURE"<<projectionFailure;
        require(frozen.frozen(),"actual held receipts compose the mixed candidate projection");
        const auto captions=frozen.providerProjection().value("roles").toArray().last().toObject().value("evidence").toObject().value("cues").toArray();
        const auto srtItem=C::item(C::state(db,queue),ids.value(srt));
        const auto srtLedger=db.get(C::localReceiptSpace,srtItem.value("localReceiptId").toString());
        const auto persisted=db.get(AuthoredTimedTextStore::receiptSpace,srtLedger.value("producerReceiptId").toString()).value("evidence").toObject().value("cues").toArray();
        require(persisted.size()==1&&persisted.first().toObject().value("ordinal")==1&&captions.size()==1&&
            captions.first().toObject().value("id")==0&&captions.first().toObject().value("text")==persisted.first().toObject().value("literal"),
            "actual authored one-based source ordinal; opaque zero-based response reference");
        for(const auto&id:{ids.value(audio),ids.value(srt)}){
            const auto localItem=C::item(C::state(db,queue),id);
            const auto ledger=db.get(C::localReceiptSpace,localItem.value("localReceiptId").toString());
            const auto rid=ledger.value("producerReceiptId").toString();const auto row=C::assetRow(doc,id);
            const auto space=id==ids.value(audio)?QString("sourceUnderstandingCanonicalAudio/v1/receipts"):AuthoredTimedTextStore::receiptSpace;
            const auto record=db.get(space,rid);
            require(proof.localFreshness(row,record)==rid&&proof.heldGuard(row,record)==rid,"independent local verification");
            auto falseRecord=record;falseRecord["fabricated"]=true;require(proof.localFreshness(row,falseRecord).isEmpty(),"arbitrary record accepted");
        }
        // Same durable receipt but retired in-process authority may not
        // regain access without a new native grant/worker.
        active=false;require(proof.videoProofs.first().currentActualContentId().isEmpty()&&!MD::nativeHeld(verified),
            "retired authority still usable");
        active=true;require(!MD::bind(db,run,verified).current,"cold/stale proof resurrected");
        auto cancelledRun=MD::freeze(db,queue,a,current);require(bool(cancelledRun),"cancel control freeze");
        MD::cancel(cancelledRun);auto cancelled=MD::verifyAsync(cancelledRun);
        wait([&]{return cancelled.isFinished();},"cancel control worker");
        require(!cancelled.result()&&ep.models.size()==posts&&db.get("documents",pid)==doc,
            "cancelled worker, no provider calls or edit side effects");
        std::cout<<"multirole source discovery actual fixture passed\n";return 0;
    }catch(const std::exception&e){std::cerr<<e.what()<<"\n";return 1;}
}
