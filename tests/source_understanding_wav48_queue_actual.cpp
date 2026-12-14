// Native Studio queue, actual independent WAV48 fixture and actual local ASR.
// No mock transcripts/remote calls; exact runtime manifest externally pinned.
#define ANTCUT_LOCAL_QUEUE_FIXTURE_LIBRARY
#include "source_understanding_local_queue_host_actual.cpp"
#undef ANTCUT_LOCAL_QUEUE_FIXTURE_LIBRARY
#include "media/source48queueproof.h"

namespace {
struct Fixture {
    QString voice,sha,phrase,nativeSha,derivedSha,manifest,manifestSha;
    qint64 ms=0;
    Fixture(){
        voice=qEnvironmentVariable("ANTCUT_WAV48_QUEUE_VOICE_WAV");
        sha=qEnvironmentVariable("ANTCUT_WAV48_QUEUE_VOICE_SHA");
        phrase=qEnvironmentVariable("ANTCUT_WAV48_QUEUE_VOICE_PHRASE");
        nativeSha=qEnvironmentVariable("ANTCUT_WAV48_QUEUE_NATIVE_PCM_SHA");
        derivedSha=qEnvironmentVariable("ANTCUT_WAV48_QUEUE_ASR_PCM_SHA");
        manifest=qEnvironmentVariable("ANTCUT_SOURCE_WAV48_RUNTIME_MANIFEST");
        manifestSha=qEnvironmentVariable("ANTCUT_SOURCE_WAV48_RUNTIME_MANIFEST_SHA256");
        ms=qEnvironmentVariableIntValue("ANTCUT_WAV48_QUEUE_DURATION_MS");
        for(const auto&s:{sha,nativeSha,derivedSha,manifestSha})require(C::fingerprint(s),"independent exact SHA required");
        require(ms>=2000&&ms<=60000&&!phrase.isEmpty()&&
            SourceAudioCache::fileDigest(voice)==sha&&SourceAudioCache::fileDigest(manifest)==manifestSha,
            "actual independently prepared voice/runtime fixtures missing");
        const auto clock=SourceNativePcmClock48::observe(voice,sha,[]{return true;});
        require(clock&&clock->durationMs()==ms&&clock->dataSha256()==nativeSha,"independent physical WAV48 oracle");
    }
};
void quietLocal(Endpoint&ep,int posts,int ms){
    QElapsedTimer timer;timer.start();
    while(timer.elapsed()<ms){QCoreApplication::processEvents(QEventLoop::AllEvents,20);QThread::msleep(4);}
    require(ep.models.size()==posts&&!ep.pending,"unexpected late provider POST");
}
void exactCopy(const QString&from,const QString&to){
    require(QFile::copy(from,to)&&SourceAudioCache::fileDigest(from)==SourceAudioCache::fileDigest(to),"fixture copy mismatch");
}
QString detectLocalJob(Store&db,const QSet<QString>&prior,const QString&pid){
    QString jid;
    wait([&]{for(auto v:db.list("jobs")){
        const auto j=v.toObject();
        if(j.value("projectId")==pid&&!prior.contains(j.value("id").toString())&&j.contains("sourceUnderstandingQueue")){
            jid=j.value("id").toString();return true;
        }
    }return false;},"actual consent-created local queue job");
    return jid;
}
QString begin(Studio&studio,Store&db,const QString&pid,const QSet<QString>&prior){
    studio.prepareSourceRecognition("start");
    wait([&]{return studio.sourceRecognitionConsent().value("state").toString()=="ready";},"actual queue consent");
    const auto consent=studio.sourceRecognitionConsent();
    require(jobIds(db)==prior,"creation before approval");
    studio.confirmSourceRecognition(consent.value("token").toString());
    return detectLocalJob(db,prior,pid);
}
QString assetFor(const QJsonObject&doc,const QString&path){
    for(auto v:doc.value("assets").toArray())if(v.toObject().value("path")==path)return v.toObject().value("id").toString();
    throw std::runtime_error("fixture asset not imported");
}
void zeroReceipt(Store&db,const QString&queue,const QString&asset){
    const auto i=C::item(C::state(db,queue),asset);
    require(i.value("localReceiptId").toString().isEmpty(),"unqualified/stale audio published receipt");
    const auto key=i.value("localCatalogKey").toString();
    if(!key.isEmpty())require(db.get(C::localCatalogSpace,key).value("currentReceiptId").toString().isEmpty(),
        "unqualified/stale audio published current catalogue");
}
void verify48(Store&db,const Fixture&f,const QString&queue,const QString&aid){
    const auto r=receipt(db,queue,aid,"audio_wav48"),binding=r.value("binding").toObject(),plan=binding.value("plan").toObject();
    const auto rid=r.value("producerReceiptId").toString();const auto rec=db.get(QString::fromLatin1(Source48QueueProof::space),rid);
    require(C::fingerprint(rid)&&C::hash(rec)==rid&&rec.value("binding")==binding&&r.value("status")=="partial"&&
        r.value("coverageBasis")=="decoded_pcm_interval_only"&&r.value("observedMs")==f.ms&&
        r.value("cues")==0&&r.value("authoredClockEndMs")==0&&
        db.get("sourceUnderstandingCanonicalAudio/v1/receipts",rid).isEmpty(),"separate immutable partial receipt");
    const auto profile=rec.value("profile").toObject(),out=rec.value("canonical48").toObject(),
        c=out.value("nativeClock48").toObject(),local=out.value("localReceipt48").toObject(),
        conv=local.value("conversion").toObject(),e=out.value("evidence").toObject();
    require(C::hash(profile)==plan.value("profileFingerprint")&&profile.value("runtimeManifestSha256")==f.manifestSha&&
        profile.value("localRuntimeIdentity")==local.value("localRuntimeIdentity")&&profile.value("clock")==c&&
        c.value("digest")==f.sha&&c.value("nativeSampleRate")==48000&&c.value("nativeFrameCount")==f.ms*48&&
        c.value("dataSha256")==f.nativeSha&&conv.value("derivedPcmSha256")==f.derivedSha&&
        conv.value("derivedFrameCount")==f.ms*16&&local.value("metricsClock")=="derived_asr_pcm16k"&&
        local.value("speechTiming")=="asr_estimate_on_derived_logical_grid"&&conv.value("phaseStatus")=="unverified"&&
        local.value("dependencyStatus")=="caller_inventory_bytes_verified_loader_completeness_unverified"&&
        out.value("queueQualified")==false,"native/derived independent clocks and honest bounds");
    const QJsonArray nativeWindows{QJsonObject{{"startMs",0},{"endMs",f.ms},{"sha",f.nativeSha}}};
    require(Source48QueueProof::resultValid(out,c,f.manifestSha,profile.value("localRuntimeIdentity").toObject(),
        nativeWindows,plan.value("profileFingerprint").toString()),"persisted clock/ASR window proof");
    QString transcript;
    for(auto v:e.value("speech").toArray()){
        const auto x=v.toObject();
        require(x.value("startMs").toInteger(-1)>=0&&x.value("endMs").toInteger(-1)<=f.ms&&
            x.value("endMs").toInteger(-1)>x.value("startMs").toInteger(-1),"ASR estimate out of derived window");
        transcript+=x.value("text").toString()+" ";
    }
    require(e.value("status")=="transcribed"&&transcript.contains(f.phrase,Qt::CaseInsensitive),"actual local ASR phrase absent");
}
void run(const Fixture&f,const QString&mode){
    QTemporaryDir tmp;require(tmp.isValid(),"fixture scratch");
    const auto base=QFileInfo(tmp.path()).canonicalFilePath(),root=tmp.filePath("library"),
        voice=base+"/native-source48.wav",legacy=base+"/native-source16.wav",peer=base+"/peer.wav";
    exactCopy(f.voice,voice);writeFixture(legacy,wav());writeFixture(peer,wav());
    if(mode=="off")qunsetenv("ANTCUT_SOURCE_UNDERSTANDING_WAV48_ENABLE");
    else qputenv("ANTCUT_SOURCE_UNDERSTANDING_WAV48_ENABLE","1");
    if(mode=="bad_pin")qputenv("ANTCUT_SOURCE_WAV48_RUNTIME_MANIFEST_SHA256",QByteArray(64,'0'));
    else qputenv("ANTCUT_SOURCE_WAV48_RUNTIME_MANIFEST_SHA256",f.manifestSha.toUtf8());
    Endpoint ep;QString pid,peerPid,queue,aid,jid;QJsonObject original,peerOriginal;
    {
        MediaEngine media;Studio studio(root,&media);Store db(root);
        require(studio.saveConnection({{"id","wav48-loopback"},{"name","wav48 local only"},{"kind","api"},
            {"model","image-model"},{"visionModel","image-model"},{"vision",true},{"visionAuto",false},
            {"endpoint",ep.url().section('?',0,0)}}),studio.error());
        studio.newProject("peer wav48");peerPid=studio.projectId();
        studio.importBinUrls({QUrl::fromLocalFile(peer)});
        wait([&]{return db.get("documents",peerPid).value("assets").toArray().size()==1&&!studio.busy();},"peer import");
        peerOriginal=db.get("documents",peerPid);
        studio.newProject("source wav48");pid=studio.projectId();studio.setActiveConnectionId("wav48-loopback");
        studio.importBinUrls({QUrl::fromLocalFile(voice),QUrl::fromLocalFile(legacy)});
        wait([&]{return db.get("documents",pid).value("assets").toArray().size()==2&&!studio.busy();},"current import");
        original=db.get("documents",pid);aid=assetFor(original,voice);const auto legacyAid=assetFor(original,legacy);
        jid=begin(studio,db,pid,jobIds(db));queue=db.get("jobs",jid).value("sourceUnderstandingQueue").toString();
        if(mode=="cancel"||mode=="drift"){
            wait([&]{return C::item(C::state(db,queue),aid).value("state")=="running"||terminal(db.get("jobs",jid));},"48 native lease");
            require(C::item(C::state(db,queue),aid).value("state")=="running","did not exercise in-flight actual 48 lease");
            if(mode=="cancel")studio.cancelJob(jid);
            else {
                QFile source(voice);require(source.open(QIODevice::ReadWrite)&&source.seek(source.size()-2)&&
                    source.write(QByteArray::fromHex("437f"))==2&&source.flush(),"actual same-size source drift");
                source.close();require(SourceAudioCache::fileDigest(voice)!=f.sha,"source drift fixture ineffective");
            }
            wait([&]{return terminal(db.get("jobs",jid));},"actual 48 cancel/stale terminal");
            zeroReceipt(db,queue,aid);quietLocal(ep,0,1200);zeroReceipt(db,queue,aid);
        }else{
            wait([&]{return terminal(db.get("jobs",jid));},"actual local queue recognition complete");
            require(db.get("jobs",jid).value("status")=="completed","queue expected terminal completion");
            const auto m=C::manifest(db,queue),consent=m.value("consent").toObject();
            if(mode=="ok"){
                require(C::localApproved(consent,"audio_wav48")&&consent.value("audio48RuntimeFingerprint")==f.manifestSha,"actual bound 48 consent");
                verify48(db,f,queue,aid);
                const auto view=studio.sourceRecognitionView();bool found=false;
                for(const auto&v:view.value("rows").toList()){
                    const auto row=v.toMap(),obs=row.value("observed").toMap();
                    if(row.value("assetId")!=aid)continue;
                    found=obs.value("freshness")=="recorded_not_rechecked"&&obs.value("nativeSampleRate").toInt()==48000&&
                        obs.value("speechTiming")=="derived_estimate";
                }
                require(found,"48 recorded manager state not honest");
            }else{
                require(C::item(C::state(db,queue),aid).value("state")=="unsupported_stream","48 unsupported without independently approved runtime");
                zeroReceipt(db,queue,aid);
                if(mode=="off")require(!C::localApproved(consent,"audio_wav48"),"default-off approval changed");
            }
            const auto old=receipt(db,queue,legacyAid,"audio_wav");
            require(old.value("observedMs")==2000,"legacy 16k capability regressed");
        }
        require(ep.models.isEmpty()&&db.get("documents",pid)==original&&db.get("documents",peerPid)==peerOriginal&&
            !db.hasRoundEdits(pid,jid),"unexpected provider egress/project edit");
    }
    {
        MediaEngine media;Studio studio(root,&media);Store cold(root);
        studio.openProject(pid);studio.resumeAfterOpen();quietLocal(ep,0,1200);
        require(cold.get("documents",pid)==original&&cold.get("documents",peerPid)==peerOriginal,
            "cold reopen changed draft/peer");
        if(mode=="ok")verify48(cold,f,queue,aid);else zeroReceipt(cold,queue,aid);
    }
    if(mode!="drift")require(SourceAudioCache::fileDigest(voice)==f.sha,"original voice modified");
    require(SourceAudioCache::fileDigest(f.voice)==f.sha,"external fixture source modified");
    std::cout<<"WAV48 queue actual "<<mode.toStdString()<<" no write/no post, dual-clock receipt gate\n";
}
}
int main(int argc,char**argv){
    QGuiApplication app(argc,argv);app.setQuitOnLastWindowClosed(false);
    qputenv("ANTCUT_SOURCE_UNDERSTANDING_ENABLE","1");
    qputenv("ANTCUT_SOURCE_UNDERSTANDING_LOCAL_KINDS_ENABLE","1");
    try{
        const Fixture f;
        const auto mode=app.arguments().value(1);
        require(QStringList{"ok","off","bad_pin","cancel","drift"}.contains(mode),"explicit independent test mode");
        run(f,mode);return 0;
    }catch(const std::exception&e){std::cerr<<e.what()<<"\n";return 1;}
}
