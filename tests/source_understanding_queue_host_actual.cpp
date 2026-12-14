// Reuse the existing native manual fixture's local HTTP and media generation
// helpers verbatim; its original main and acceptance oracle remain unchanged.
#define main manual_source_understanding_regression_main
#include "source_understanding_host_actual.cpp"
#undef main
#include "core/sourceunderstandingcatalog.h"
namespace C = SourceUnderstandingCatalog;
namespace {
QString detectQueueJob(Store &db,const QSet<QString> &before,const QString &pid){
    QString result;
    wait([&]{for(auto v:db.list("jobs")){
        const auto j=v.toObject();const auto id=j.value("id").toString();
        if(!before.contains(id)&&j.value("projectId")==pid&&j.value("sourceUnderstandingQueue").isString()){
            result=id;return true;}
    }return false;},"explicit native all-import recognition",30000);
    return result;
}
void quiet(Endpoint &ep,int posts,int ms=500){
    QElapsedTimer timer;timer.start();
    while(timer.elapsed()<ms){QCoreApplication::processEvents(QEventLoop::AllEvents,20);QThread::msleep(4);}
    require(ep.models.size()==posts&&!ep.pending,"unexpected automatic remote POST");
}
void greenVisual(Endpoint &ep,const QString &digest,const QString &path,const QString &peer){
    require(ep.pending&&ep.imageCount>0&&ep.lastImages.size()==ep.imageCount&&ep.textCount==1,"actual green JPEG request missing");
    const auto frames=ep.lastPlan.value("frames").toArray();
    require(ep.lastPlan.size()==1&&frames.size()==ep.imageCount&&!ep.lastRaw.contains(digest.toUtf8())&&
        !ep.lastRaw.contains(path.toUtf8())&&!ep.lastRaw.contains(peer.toUtf8()),"private queue source crossed visual wire");
    QJsonArray rows;
    for(qsizetype i=0;i<frames.size();++i){
        const auto f=frames.at(i).toObject();
        require(f.size()==4&&f.value("startMs").toInteger(-1)>=0&&
            f.value("sampleMs").toInteger(-1)>=f.value("startMs").toInteger()&&
            f.value("sampleMs").toInteger(-1)<f.value("endMs").toInteger()&&f.value("endMs").toInteger()<=6000,
            "green visual window mismatch");
        const auto im=ep.lastImages.at(i);require(!im.isNull(),"green JPEG not decoded");
        const auto p=im.pixelColor(im.width()/2,im.height()/2);
        require(p.green()>p.red()+70&&p.green()>p.blue()+70,"wrong source on resume");
        rows.push_back(QJsonObject{{"frameId",f.value("frameId")},{"scene","green frame"},{"events",QJsonArray{}},{"visibleText",QJsonArray{}}});
    }
    ep.answer(3,0,QString::fromUtf8(QJsonDocument(QJsonObject{{"frames",rows}}).toJson(QJsonDocument::Compact)));
}
QString oneReceipt(Store&db,const QString&q,const QString&asset){
    const auto rows=C::item(C::state(db,q),asset).value("chunks").toArray();
    if(rows.size()!=1)return {};
    return rows.first().toObject().value("receiptId").toString();
}
QJsonObject verified(Store&db,const QString&q,const QString&aid,const QString&digest){
    const auto item=C::item(C::state(db,q),aid);const auto receipt=oneReceipt(db,q,aid);
    const auto cat=db.get(C::catalogSpace,item.value("catalogKey").toString());
    require(cat.value("pointers").toArray().size()==1&&cat.value("pointers").toArray().first().toObject().value("receiptId")==receipt,
        "actual current pointer missing");
    const auto content=C::verifiedReceipt(db,receipt,cat);
    require(!content.isEmpty()&&content.value("digest")==digest,"actual durable receipt did not revalidate");
    return db.get(SourceAnalysis::dataSpace,content.value("rawRef").toString());
}
}
int main(int argc,char **argv){
    QGuiApplication app(argc,argv);app.setQuitOnLastWindowClosed(false);
    qputenv("ANTCUT_SOURCE_UNDERSTANDING_ENABLE","1");qputenv("ANTCUT_SOURCE_AUDIO_CACHE_ENABLE","1");
    try{
        QTemporaryDir tmp;require(tmp.isValid(),"isolated fixture unavailable");
        const auto wav=qEnvironmentVariable("ANTCUT_OPTIONAL_VOICE_SYNTH_WAV"),wavDigest=qEnvironmentVariable("ANTCUT_OPTIONAL_VOICE_SYNTH_SHA");
        require(C::fingerprint(wavDigest)&&sha(wav)==wavDigest,"verified synthetic speech required");
        const auto a=makeVideo(tmp,"A-blue","blue",wav),b=makeVideo(tmp,"B-green","green"),peer=makeVideo(tmp,"peer","red");
        const auto aHash=sha(a),bHash=sha(b),peerHash=sha(peer),image=tmp.filePath("unsupported.png");
        QImage picture(80,60,QImage::Format_RGB32);picture.fill(Qt::yellow);require(picture.save(image),"synthetic image unavailable");
        const auto root=tmp.filePath("library");Endpoint ep;ep.captureImages=true;
        QString pid,peerPid,aid,bid,iid,queue,first,firstReceipt;
        QJsonObject original,peerOriginal;int heldPosts=0; qint64 spent=0;
        {
            MediaEngine media;Studio studio(root,&media);Store db(root);
            require(studio.saveConnection({{"id","source-understanding-loopback"},{"name","isolated queue"},{"kind","api"},
                {"model","image-model"},{"visionModel","image-model"},{"vision",true},{"visionAuto",false},
                {"endpoint",ep.url().section('?',0,0)}}),studio.error());
            studio.setActiveConnectionId("source-understanding-loopback");
            studio.newProject("private peer");peerPid=studio.projectId();
            studio.importUrls({QUrl::fromLocalFile(peer)});
            wait([&]{return db.get("documents",peerPid).value("assets").toArray().size()==1;},"actual peer import");
            peerOriginal=db.get("documents",peerPid);
            studio.newProject("source queue fixture");pid=studio.projectId();
            studio.importUrls({QUrl::fromLocalFile(a),QUrl::fromLocalFile(b),QUrl::fromLocalFile(image)});
            wait([&]{return db.get("documents",pid).value("assets").toArray().size()==3;},"actual owner import");
            original=db.get("documents",pid);
            for(auto v:original.value("assets").toArray()){
                const auto row=v.toObject();const auto path=QFileInfo(row.value("path").toString()).canonicalFilePath();
                if(path==a)aid=row.value("id").toString();if(path==b)bid=row.value("id").toString();
                if(path==image)iid=row.value("id").toString();
            }
            require(!aid.isEmpty()&&!bid.isEmpty()&&!iid.isEmpty(),"imported row identity missing");
            quiet(ep,0);const auto before=jobIds(db);
            studio.reidentifyAllSource(false);quiet(ep,0);require(jobIds(db)==before,"decline created recognition job");
            studio.reidentifyAllSource(true);first=detectQueueJob(db,before,pid);
            queue=db.get("jobs",first).value("sourceUnderstandingQueue").toString();
            const auto manifest=C::manifest(db,queue);
            require(manifest.value("assets").toObject().size()==3&&C::descriptor(manifest,iid).value("kind")=="image"&&
                C::item(C::state(db,queue),iid).value("state")=="unsupported_type","all-import manifest incomplete or unsupported hidden");
            wait([&]{if(ep.pending&&oneReceipt(db,queue,aid).isEmpty())answerVisual(ep,"blue",aHash,a);
                return !oneReceipt(db,queue,aid).isEmpty()&&ep.pending!=nullptr;},"A native speech and vision commit then actual B held");
            const auto raw=verified(db,queue,aid,aHash);
            require(!raw.value("audio").toObject().value("speech").toArray().isEmpty()&&
                !raw.value("segments").toArray().isEmpty(),"A independent actual speech/visual missing");
            firstReceipt=oneReceipt(db,queue,aid);
            require(oneReceipt(db,queue,bid).isEmpty()&&C::item(C::state(db,queue),bid).value("state")=="running","B premature current pointer");
            heldPosts=ep.models.size();spent=C::state(db,queue).value("usedRemotePosts").toInteger();
            studio.cancelJob(first);
            if(ep.pending)greenVisual(ep,bHash,b,peer); // deliberately late reply after native cancellation
            wait([&]{return db.get("jobs",first).value("status")=="cancelled";},"actual B cancellation");
            require(C::state(db,queue).value("runAllowed")==false&&oneReceipt(db,queue,bid).isEmpty()&&
                oneReceipt(db,queue,aid)==firstReceipt,"cancel lost A or published B");
            checkNoWrite(db,pid,first,original,a,aHash);checkNoWrite(db,pid,first,original,b,bHash);quiet(ep,heldPosts);
        }
        {
            MediaEngine media;Studio studio(root,&media);Store db(root);
            studio.openProject(pid);wait([&]{return studio.projectId()==pid;},"cold open owner");
            studio.resumeAfterOpen();
            quiet(ep,heldPosts,1200);
            studio.retryJob(first);quiet(ep,heldPosts);
            studio.resumeSourceUnderstanding(queue,false);quiet(ep,heldPosts);
            const auto before=jobIds(db);
            studio.resumeSourceUnderstanding(queue,true);const auto second=detectQueueJob(db,before,pid);
            require(db.get("jobs",second).value("sourceUnderstandingQueue")==queue,"resume created unrelated queue");
            wait([&]{if(ep.pending)greenVisual(ep,bHash,b,peer);return terminal(db.get("jobs",second));},"only B actual resumed visual");
            require(db.get("jobs",second).value("status")=="completed"&&ep.models.size()>heldPosts&&
                C::state(db,queue).value("usedRemotePosts").toInteger()>spent&&
                oneReceipt(db,queue,aid)==firstReceipt,"cold resume did not retain A/consume B budget");
            const auto raw=verified(db,queue,bid,bHash);
            require(raw.value("audio").toObject().value("status")=="no_audio_track"&&
                raw.value("audio").toObject().value("speech").toArray().isEmpty()&&!raw.value("segments").toArray().isEmpty(),
                "B fabricated speech or lost actual visual");
            checkNoWrite(db,pid,second,original,a,aHash);checkNoWrite(db,pid,second,original,b,bHash);
            require(db.get("documents",peerPid)==peerOriginal&&sha(peer)==peerHash,"peer changed");
        }
        // Distinct owner/project; the same source bytes cannot eliminate
        // this actual visual request by reusing the previous project cache.
        {
            qputenv("ANTCUT_SOURCE_AUDIO_CACHE_ENABLE","0");
            MediaEngine media;Studio studio(root,&media);Store db(root);
            studio.newProject("independent visual when ASR disabled");const auto project=studio.projectId();
            const int posts=ep.models.size();
            studio.importUrls({QUrl::fromLocalFile(a)});
            wait([&]{return db.get("documents",project).value("assets").toArray().size()==1;},"actual audible source import with flag disabled");
            const auto doc=db.get("documents",project);
            const auto asset=doc.value("assets").toArray().first().toObject().value("id").toString();
            quiet(ep,posts);
            const auto before=jobIds(db);
            studio.reidentifyAllSource(true);const auto job=detectQueueJob(db,before,project);
            const auto key=db.get("jobs",job).value("sourceUnderstandingQueue").toString();
            wait([&]{if(ep.pending)answerVisual(ep,"blue",aHash,a);
                return terminal(db.get("jobs",job));},"actual visual independent of disabled ASR");
            const auto j=db.get("jobs",job),item=C::item(C::state(db,key),asset);
            require(j.value("status")=="completed"&&ep.models.size()>posts&&item.value("state")=="partial"&&
                j.value("sourceRecognitionSummary").toObject().value("partial")==1,"visual still gated on unavailable ASR");
            const auto chunk=item.value("chunks").toArray().first().toObject();
            const auto raw=verified(db,key,asset,aHash),receipt=db.get(C::receiptSpace,chunk.value("receiptId").toString());
            const auto coverage=receipt.value("coverage").toObject();
            require(chunk.value("audioDisposition")=="speech_not_run"&&chunk.value("audioAttempted")==false&&
                receipt.value("audioReceiptFingerprint").toString().isEmpty()&&
                raw.value("audio").toObject()==QJsonObject{{"status","unavailable"},{"speech",QJsonArray{}}}&&
                !raw.value("segments").toArray().isEmpty()&&!item.value("profile").toObject().value("audioStream").isNull()&&
                coverage.value("processingStatus")=="partial"&&coverage.value("audio").toObject().value("asrStatus")=="unknown",
                "disabled ASR fabricated silence/rows/receipt or lost visual evidence");
            checkNoWrite(db,project,job,doc,a,aHash);
            // Original native manual mode intentionally retains its hard
            // gate in this version; no remote POST through that legacy path.
            const int after=ep.models.size();
            const auto manual=recognize(studio,db,project,asset);
            wait([&]{return terminal(db.get("jobs",manual));},"existing manual ASR-disabled policy");
            require(db.get("jobs",manual).value("status")=="failed"&&ep.models.size()==after,
                "original manual disabled-ASR behaviour changed");
            checkNoWrite(db,project,manual,doc,a,aHash);
            qputenv("ANTCUT_SOURCE_AUDIO_CACHE_ENABLE","1");
        }
        std::cerr<<"SOURCE_UNDERSTANDING_QUEUE_NATIVE_ACTUAL explicit_scope=1 actual_independent_audio=1 actual_pixels=1 cancel_cold_resume=1 missing_audio_partial=1 no_timeline_write=1\n";
        return 0;
    }catch(const std::exception&e){std::cerr<<e.what()<<"\n";return 1;}
}
